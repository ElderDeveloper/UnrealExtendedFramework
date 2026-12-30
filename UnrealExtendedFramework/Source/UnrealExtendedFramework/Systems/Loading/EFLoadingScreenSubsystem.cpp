// Copyright Moon Punch Games. All Rights Reserved.

// EFLoadingScreenSubsystem.cpp
#include "EFLoadingScreenSubsystem.h"

#include "Assets/EFAssetLoading.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LevelStreaming.h"
#include "Engine/NetDriver.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/EngineVersionComparison.h"
#include "MoviePlayer.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "UnrealExtendedFramework/Systems/Loading/Data/EFLoadingScreenSettings.h"
#include "UnrealExtendedFramework/Systems/Loading/Widget/SEFLoadingScreenWidget.h"
#include "Widgets/SNullWidget.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

DEFINE_LOG_CATEGORY(LogEFLoadingScreen);

// MoviePlayer is process-wide. Never clear another PIE client's prepared surface.
namespace EFLoadingScreenPrivate
{
	TWeakObjectPtr<UEFLoadingScreenSubsystem> MovieOwner;
}

#if WITH_EDITOR
namespace EFLoadingScreenPrivate
{
	/**
	 * Waits until the given textures have been built for this machine. Null entries are skipped.
	 *
	 * An editor build (PIE and Standalone included) compresses a texture the first time a machine
	 * uses it, on a worker thread, and draws a grey checkerboard in its place until that is done.
	 * The loading screen is often the first thing to use its textures, so without this wait it
	 * shows the checkerboard until the build ends, which for a large texture is the whole load.
	 * A cooked build ships its textures already built, which is why this exists in editor builds only.
	 */
	void FinishTextureCompilation(TConstArrayView<UTexture*> Textures)
	{
		FTextureCompilingManager& TextureCompiler = FTextureCompilingManager::Get();

		TArray<UTexture*> CompilingTextures;
		for (UTexture* Texture : Textures)
		{
			if (Texture && TextureCompiler.IsCompilingTexture(Texture))
			{
				CompilingTextures.Add(Texture);
			}
		}

		if (CompilingTextures.IsEmpty())
		{
			return;
		}

		// Logged before the wait as well as after it: a large texture can take a long time, and the
		// window shows nothing until the wait ends.
		UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: waiting for %d texture(s) to finish compiling, starting with '%s'. This happens once per machine for each version of a texture."),
			CompilingTextures.Num(),
			*CompilingTextures[0]->GetPathName());

		const double StartSeconds = FPlatformTime::Seconds();
		TextureCompiler.FinishCompilation(CompilingTextures);

		UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: texture compilation finished after %.1f s."),
			FPlatformTime::Seconds() - StartSeconds);
	}
}
#endif

void UEFLoadingScreenSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// The context variant carries the owning game instance, which is what lets several PIE
	// instances in one process each answer only their own map loads.
	PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(
		this,
		&UEFLoadingScreenSubsystem::HandlePreLoadMap);

	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(
		this,
		&UEFLoadingScreenSubsystem::HandlePostLoadMap);

	if (GEngine)
	{
		TravelFailureHandle = GEngine->OnTravelFailure().AddWeakLambda(this,
			[this](UWorld* World, ETravelFailure::Type, const FString&) { HandleScopedTravelFailure(World); });
		NetworkFailureHandle = GEngine->OnNetworkFailure().AddWeakLambda(this,
			[this](UWorld* World, UNetDriver* Driver, ENetworkFailure::Type, const FString&)
			{
				// A beacon connection failure does not abort the game's map load.
				if (!Driver || Driver->GetNetDriverDefinition() == FName(TEXT("GameNetDriver")))
				{
					HandleScopedTravelFailure(World);
				}
			});
	}

	PreloadLoadingScreenAssets();
}

void UEFLoadingScreenSubsystem::Deinitialize()
{
	bShuttingDown = true;
	if (PreLoadMapHandle.IsValid())
	{
		FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadMapHandle);
		PreLoadMapHandle.Reset();
	}

	if (PostLoadMapHandle.IsValid())
	{
		FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
		PostLoadMapHandle.Reset();
	}

	if (GEngine)
	{
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
		GEngine->OnNetworkFailure().Remove(NetworkFailureHandle);
	}
	TravelFailureHandle.Reset();
	NetworkFailureHandle.Reset();

	ActiveHolds.Reset();
	HoldOwners.Reset();
	ReadinessQueries.Reset();
	QueryNames.Reset();
	bAwaitingPostLoadMap = false;
	HideLoadingScreen();
	PendingCalls.Reset();
	Waiters.Reset();

	// Lets the preloaded images and font unload with the game instance.
	LoadingScreenAssetsHandle.Reset();

	Super::Deinitialize();
}

bool UEFLoadingScreenSubsystem::CanPresent() const
{
	// A dedicated PIE server shares the editor process with clients. It must not take MoviePlayer.
	UGameInstance* GameInstance = GetGameInstance();
	return !bShuttingDown && GameInstance && !IsRunningDedicatedServer() && !GameInstance->IsDedicatedServerInstance();
}

bool UEFLoadingScreenSubsystem::ShowLoadingScreen()
{
	if (!CanPresent())
	{
		return false;
	}
	StartImplicitTransition();
	const int64 Id = ActiveTransition.TransitionId;
	// A manual show supersedes a settling world. If it still has holds, preserve their
	// deadline until PreLoadMap actually begins travel, even if Show is called repeatedly.
	if (!HasLoadingScreenHolds() && !bExplicitTransition)
	{
		ClearPolling();
	}
	PrepareLoadingSession();
	if (!IsCurrent(Id)) return false;

	const bool bShowingViewportLoadingScreen = ShowViewportLoadingScreen();
	if (!IsCurrent(Id)) return false;
	EnsureHoldWait();
	if (!IsCurrent(Id))
	{
		return false;
	}
	const bool bMoviePlayerPrepared = SetupMoviePlayerLoadingScreen();
	if (!IsCurrent(Id)) return false;
	if (!bShowingViewportLoadingScreen && !bMoviePlayerPrepared && !bExplicitTransition
		&& !bAwaitingPostLoadMap && !HasLoadingScreenHolds())
	{
		// A failed manual show otherwise leaves the player UI waiting for a transition that cannot close.
		FinishTransition(FEFResult::NotAvailable(TEXT("Loading"), TEXT("Viewport or MoviePlayer")));
		return false;
	}
	SetPhase(ActiveTransition.Phase == EEFLoadingPhase::None ? EEFLoadingPhase::ReadyForTravel : ActiveTransition.Phase);
	return IsCurrent(Id) && (bShowingViewportLoadingScreen || bMoviePlayerPrepared);
}

void UEFLoadingScreenSubsystem::HideLoadingScreen()
{
	FinishTransition(FEFResult::Cancelled(TEXT("Loading")), true);
}

void UEFLoadingScreenSubsystem::StopPresentation()
{
	UE_LOG(LogEFLoadingScreen, Verbose, TEXT("HideLoadingScreen: stopping loading screen."));
	ClearPolling();
	// Releasing a custom surface may invoke project code. Detach every old field before doing so.
	const TSharedPtr<SWidget> PreviousWidget = MoveTemp(ViewportLoadingScreenWidget);
	DefaultViewportWidget.Reset();
	ActiveBackgroundTexture.Reset();
	bBackgroundResolved = false;
	ActiveLoadingTip = FText::GetEmpty();
	bLoadingTipResolved = false;
	ActiveLayerMaterials.Reset();
	bMaterialLayersResolved = false;
	bLoadingScreenRequested = false;
	StopMoviePlayerLoadingScreen();
	RemoveViewportLoadingScreen(PreviousWidget);
}

void UEFLoadingScreenSubsystem::HideAllLoadingScreens()
{
	HideLoadingScreen();
}

bool UEFLoadingScreenSubsystem::IsLoadingScreenVisible() const
{
	if (!bLoadingScreenRequested)
	{
		return false;
	}

	if (ViewportLoadingScreenWidget.IsValid())
	{
		return true;
	}

	return bUsingMoviePlayerLoadingScreen && EFLoadingScreenPrivate::MovieOwner.Get() == this
		&& IsMoviePlayerEnabled() && GetMoviePlayer()->IsMovieCurrentlyPlaying();
}

float UEFLoadingScreenSubsystem::GetMapTravelDelay() const
{
	return GetDefault<UEFLoadingScreenSettings>()->MapTravelDelay;
}

int32 UEFLoadingScreenSubsystem::RequestLoadingScreenHold(FName Reason)
{
	if (bShuttingDown)
	{
		return 0;
	}
	StartImplicitTransition();
	const int64 Id = ActiveTransition.TransitionId;
	const int32 HoldId = NextHoldId++;
	ActiveHolds.Add(HoldId, Reason);
	HoldOwners.Add(HoldId, Id);
	// A hold acquired and released between polls also interrupts the settle delay.
	WorldReadySinceSeconds = -1.0;
	UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: hold %d requested by '%s' (%d active)."),
		HoldId, *Reason.ToString(), ActiveHolds.Num());

	// A hold happens while the world is ticking, so only the viewport overlay applies; MoviePlayer
	// is for blocking loads and a travel that follows prepares it through ShowLoadingScreen.
	if (!IsLoadingScreenVisible() && !bCallingWidgetFactory)
	{
		UGameInstance* GameInstance = GetGameInstance();
		if (CanPresent() && GameInstance->GetGameViewportClient())
		{
			PrepareLoadingSession();
			if (IsCurrent(Id)) ShowViewportLoadingScreen();
		}
		else
		{
			// No viewport (dedicated server, or too early in boot): the hold is still tracked so
			// a readiness test elsewhere respects it, there is just nothing to draw.
			UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: hold %d has no viewport to draw on."), HoldId);
		}
	}

	if (IsCurrent(Id))
	{
		EnsureHoldWait();
	}
	return ActiveHolds.Contains(HoldId) ? HoldId : 0;
}

void UEFLoadingScreenSubsystem::ReleaseLoadingScreenHold(int32 HoldId)
{
	FName Reason;
	if (!ActiveHolds.RemoveAndCopyValue(HoldId, Reason))
	{
		UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: release of unknown hold %d ignored."), HoldId);
		return;
	}

	UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: hold %d released by '%s' (%d remaining)."),
		HoldId, *Reason.ToString(), ActiveHolds.Num());

	HoldOwners.Remove(HoldId);
	if (ActiveHolds.Num() > 0)
	{
		EnsureHoldWait();
		return;
	}

	// A world poll is already checking readiness. A hold-only poll must hand off to
	// BeginWorldReadinessWait so an already-ready world can close in this call.
	if (bAwaitingPostLoadMap || WaitPhase == EWaitPhase::World || WaitPhase == EWaitPhase::Preparation)
	{
		return;
	}
	if (!bLoadingScreenRequested && !bExplicitTransition)
	{
		if (ActiveTransition.TransitionId)
		{
			FinishTransition(FEFResult::Success(TEXT("Loading")));
		}
		return;
	}

	const UGameInstance* GameInstance = GetGameInstance();
	BeginWorldReadinessWait(GameInstance ? GameInstance->GetWorld() : nullptr);
}

FDelegateHandle UEFLoadingScreenSubsystem::RegisterReadinessQuery(FEFLoadingScreenReadinessQuery Query)
{
	return RegisterReadinessQuery(MoveTemp(Query), NAME_None);
}

FDelegateHandle UEFLoadingScreenSubsystem::RegisterReadinessQuery(FEFLoadingScreenReadinessQuery Query, FName QueryName)
{
	if (!Query.IsBound())
	{
		return FDelegateHandle();
	}

	const FDelegateHandle Handle = Query.GetHandle();
	QueryNames.Add(Handle, QueryName);
	ReadinessQueries.Add(MoveTemp(Query));
	return Handle;
}

void UEFLoadingScreenSubsystem::UnregisterReadinessQuery(FDelegateHandle Handle)
{
	if (!Handle.IsValid())
	{
		return;
	}

	QueryNames.Remove(Handle);
	ReadinessQueries.RemoveAll([&Handle](const FEFLoadingScreenReadinessQuery& Query)
	{
		return Query.GetHandle() == Handle;
	});
}

void UEFLoadingScreenSubsystem::PreloadLoadingScreenAssets()
{
	// A dedicated server never draws the screen, so it does not need the textures in memory.
	if (!CanPresent())
	{
		return;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (!Settings)
	{
		return;
	}

	TArray<FSoftObjectPath> Paths;
	Paths.Reserve(Settings->BackgroundImages.Num() + Settings->MaterialLayers.Num() + 2);
	for (const TSoftObjectPtr<UTexture2D>& Image : Settings->BackgroundImages)
	{
		Paths.AddUnique(Image.ToSoftObjectPath());
	}
	Paths.AddUnique(Settings->BackgroundImage.ToSoftObjectPath());
	Paths.AddUnique(Settings->LoadingTipFont.ToSoftObjectPath());
	for (const FEFLoadingScreenMaterialLayer& Layer : Settings->MaterialLayers)
	{
		Paths.AddUnique(Layer.Material.ToSoftObjectPath());
	}

	LoadingScreenAssetsHandle = EFAssets::Preload(MoveTemp(Paths));
}

void UEFLoadingScreenSubsystem::PrepareLoadingSession()
{
	const double Start = FPlatformTime::Seconds();
	// One texture per loading session so every widget created during this load shows the same image.
	if (!bBackgroundResolved)
	{
		bBackgroundResolved = true;
		if (!ActiveProfile || !ActiveProfile->bHighContrast)
		{
			ActiveBackgroundTexture.Reset(ResolveLoadingScreenTexture());
		}
#if WITH_EDITOR
		if (!IsFastPresentation())
		{
			UTexture* BackgroundTextures[] = { ActiveBackgroundTexture.Get() };
			EFLoadingScreenPrivate::FinishTextureCompilation(BackgroundTextures);
		}
#endif
	}

	// Same for the tip, so the MoviePlayer and viewport widgets never show two different lines.
	if (!bLoadingTipResolved)
	{
		ActiveLoadingTip = ResolveLoadingTip();
		bLoadingTipResolved = true;
	}

	// Loaded here, on the game thread and before the travel, because MoviePlayer draws the layers
	// while the game thread is blocked inside the map load and could not load anything then.
	if (!bMaterialLayersResolved)
	{
		if (!ActiveProfile || (!ActiveProfile->bHighContrast && !ActiveProfile->bReduceMotion))
		{
			ResolveMaterialLayers();
		}
		bMaterialLayersResolved = true;
	}
	ActiveTransition.PresentationSeconds += FPlatformTime::Seconds() - Start;
}

TSharedRef<SWidget> UEFLoadingScreenSubsystem::CreateLoadingScreenWidget(bool bForMoviePlayer)
{
	const double Start = FPlatformTime::Seconds();
	const int64 Id = ActiveTransition.TransitionId;
	if (WidgetFactory && !bCallingWidgetFactory)
	{
		TGuardValue<bool> CallingFactory(bCallingWidgetFactory, true);
		const TSharedPtr<FWidgetFactory> Factory = WidgetFactory;
		const TStrongObjectPtr<UTexture2D> Background(ActiveBackgroundTexture.Get());
		const FText Tip = ActiveLoadingTip;
		TSharedPtr<SWidget> Custom = (*Factory)(Background.Get(), Tip, bForMoviePlayer);
		if (!IsCurrent(Id)) return SNullWidget::NullWidget;
		if (Custom.IsValid())
		{
			ActiveTransition.WidgetCreationSeconds += FPlatformTime::Seconds() - Start;
			return Custom.ToSharedRef();
		}
	}
	TArray<UMaterialInterface*> LayerMaterials;
	LayerMaterials.Reserve(ActiveLayerMaterials.Num());
	for (const TStrongObjectPtr<UMaterialInterface>& Material : ActiveLayerMaterials)
	{
		LayerMaterials.Add(Material.Get());
	}

	TSharedRef<SEFLoadingScreenWidget> Widget = SNew(SEFLoadingScreenWidget)
		.BackgroundTexture(ActiveBackgroundTexture.Get())
		.LoadingTip(ActiveLoadingTip)
		.Profile(ActiveProfile.Get())
		.ProgressText(bExplicitTransition ? ActiveTransition.ProgressText : FText::GetEmpty())
		.LayerMaterials(LayerMaterials);
	if (IsCurrent(Id))
	{
		if (!bForMoviePlayer)
		{
			DefaultViewportWidget = Widget;
		}
		ActiveTransition.WidgetCreationSeconds += FPlatformTime::Seconds() - Start;
	}
	return Widget;
}

void UEFLoadingScreenSubsystem::ResolveMaterialLayers()
{
	ActiveLayerMaterials.Reset();

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (!Settings)
	{
		return;
	}

	// One entry per row, nulls included, so the widget can pair each material with its row's layout by index.
	const TArray<FEFLoadingScreenMaterialLayer>& Rows = ActiveProfile && !ActiveProfile->MaterialLayers.IsEmpty()
		? ActiveProfile->MaterialLayers : Settings->MaterialLayers;
	const bool bFast = IsFastPresentation();
	ActiveLayerMaterials.Reserve(Rows.Num());
	for (int32 LayerIndex = 0; LayerIndex < Rows.Num(); ++LayerIndex)
	{
		const TSoftObjectPtr<UMaterialInterface>& MaterialRef = Rows[LayerIndex].Material;
		UMaterialInterface* Material = bFast ? EFAssets::TryResolve(MaterialRef)
			: EFAssets::Resolve(MaterialRef, TEXT("UEFLoadingScreenSubsystem"));

		if (!bFast && !Material && !MaterialRef.IsNull())
		{
			UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: MaterialLayers[%d] ('%s') failed to load; the layer is skipped."),
				LayerIndex,
				*MaterialRef.ToString());
		}
		else if (Material && !Material->IsUIMaterial())
		{
			// Slate only has shaders for User Interface materials; anything else draws as the default material, if at all.
			UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: MaterialLayers[%d] ('%s') is not a User Interface domain material, so Slate cannot draw it properly. Set its Material Domain to User Interface."),
				LayerIndex,
				*Material->GetPathName());
			Material = nullptr;
		}

		if (Material && !bFast)
		{
			MakeMaterialTexturesResident(Material);
		}

		ActiveLayerMaterials.Emplace(Material);
	}
}

void UEFLoadingScreenSubsystem::MakeMaterialTexturesResident(UMaterialInterface* Material)
{
	TArray<UTexture*> Textures;
#if UE_VERSION_OLDER_THAN(5, 7, 0)
	// Every quality level and feature level, which is what the UE 5.7 overload does by default.
	Material->GetUsedTextures(Textures, EMaterialQualityLevel::Num, true, ERHIFeatureLevel::Num, true);
#else
	Material->GetUsedTextures(Textures);
#endif

#if WITH_EDITOR
	// Before the streaming requests: a texture that is still compiling is not streamed at all.
	EFLoadingScreenPrivate::FinishTextureCompilation(Textures);
#endif

	// Ask for every texture first and wait afterwards, so the streaming requests run side by side.
	// 30 seconds matches the background image, which is forced resident the same way.
	for (UTexture* Texture : Textures)
	{
		if (Texture)
		{
			Texture->SetForceMipLevelsToBeResident(30.0f);
		}
	}

	for (UTexture* Texture : Textures)
	{
		if (Texture)
		{
			Texture->WaitForStreaming();
		}
	}
}

UTexture2D* UEFLoadingScreenSubsystem::ResolveLoadingScreenTexture() const
{
	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (!Settings)
	{
		return nullptr;
	}

	const bool bFast = IsFastPresentation();
	const auto Resolve = [bFast](const TSoftObjectPtr<UTexture2D>& Image) -> UTexture2D*
	{
		if (!bFast)
		{
			return EFAssets::Resolve(Image, TEXT("UEFLoadingScreenSubsystem"));
		}
		UTexture2D* Texture = EFAssets::TryResolve(Image);
#if WITH_EDITOR
		if (Texture && FTextureCompilingManager::Get().IsCompilingTexture(Texture))
		{
			return nullptr;
		}
#endif
		return Texture && Texture->GetResource() ? Texture : nullptr;
	};
	if (ActiveProfile && !ActiveProfile->BackgroundImage.IsNull())
	{
		return Resolve(ActiveProfile->BackgroundImage);
	}

	// Try candidates in random order so a broken entry falls back to the other images instead of always BG fallback.
	TArray<int32> RemainingIndices;
	RemainingIndices.Reserve(Settings->BackgroundImages.Num());
	for (int32 Index = 0; Index < Settings->BackgroundImages.Num(); ++Index)
	{
		RemainingIndices.Add(Index);
	}

	while (RemainingIndices.Num() > 0)
	{
		const int32 Pick = FMath::RandRange(0, RemainingIndices.Num() - 1);
		const int32 ImageIndex = RemainingIndices[Pick];
		RemainingIndices.RemoveAtSwap(Pick);

		if (UTexture2D* Texture = Resolve(Settings->BackgroundImages[ImageIndex]))
		{
			return Texture;
		}

		UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: BackgroundImages[%d] ('%s') failed to load; trying another image."),
			ImageIndex,
			*Settings->BackgroundImages[ImageIndex].ToString());
	}

	return Resolve(Settings->BackgroundImage);
}

FText UEFLoadingScreenSubsystem::ResolveLoadingTip() const
{
	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (!Settings || !Settings->bShowLoadingTip)
	{
		return FText::GetEmpty();
	}

	// Collect non-blank entries first so a half-filled row in the settings array never shows as an empty line.
	TArray<int32> CandidateIndices;
	CandidateIndices.Reserve(Settings->LoadingTips.Num());
	for (int32 Index = 0; Index < Settings->LoadingTips.Num(); ++Index)
	{
		if (!Settings->LoadingTips[Index].IsEmptyOrWhitespace())
		{
			CandidateIndices.Add(Index);
		}
	}

	if (CandidateIndices.Num() == 0)
	{
		UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: no usable entries in LoadingTips; the tip line is hidden."));
		return FText::GetEmpty();
	}

	const int32 TipIndex = CandidateIndices[FMath::RandRange(0, CandidateIndices.Num() - 1)];
	return Settings->LoadingTips[TipIndex];
}

bool UEFLoadingScreenSubsystem::ShowViewportLoadingScreen()
{
	if (ViewportLoadingScreenWidget.IsValid())
	{
		bLoadingScreenRequested = true;
		return true;
	}

	UGameInstance* GameInstance = GetGameInstance();
	UGameViewportClient* GameViewportClient = GameInstance ? GameInstance->GetGameViewportClient() : nullptr;
	if (!GameViewportClient)
	{
		return false;
	}

	const int64 Id = ActiveTransition.TransitionId;
	const TSharedRef<SWidget> Widget = CreateLoadingScreenWidget();
	if (ActiveTransition.TransitionId != Id)
	{
		return false;
	}
	if (ViewportLoadingScreenWidget.IsValid()) return true;
	ViewportLoadingScreenWidget = Widget;
	bLoadingScreenRequested = true;
	GameViewportClient->AddViewportWidgetContent(Widget, 10000);
	return ActiveTransition.TransitionId == Id && ViewportLoadingScreenWidget.IsValid();
}

bool UEFLoadingScreenSubsystem::SetupMoviePlayerLoadingScreen()
{
	if (!IsMoviePlayerEnabled())
	{
		UE_LOG(LogEFLoadingScreen, Warning, TEXT("ShowLoadingScreen: MoviePlayer is not enabled."));
		return false;
	}

	IGameMoviePlayer* MoviePlayer = GetMoviePlayer();
	if (EFLoadingScreenPrivate::MovieOwner.IsValid() && EFLoadingScreenPrivate::MovieOwner.Get() != this)
	{
		return false;
	}

	// Reuse our prepared surface. Leave an unrelated startup movie or another provider alone.
	if (MoviePlayer->IsMovieCurrentlyPlaying() || MoviePlayer->LoadingScreenIsPrepared())
	{
		return bUsingMoviePlayerLoadingScreen;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	const bool bAllowEngineTick = Settings && Settings->bAllowEngineTickDuringMoviePlayerLoadingScreen;
	const bool bWaitForWorldReadiness = Settings && Settings->bWaitForWorldPartitionBeforeHiding;
	const bool bManualMoviePlayerStop = (Settings && Settings->bWaitForManualStop)
		|| (bWaitForWorldReadiness && bAllowEngineTick);

	if (bWaitForWorldReadiness && !bAllowEngineTick)
	{
		UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: MoviePlayer engine tick is disabled; MoviePlayer will auto-complete and the viewport overlay will handle post-load world-readiness wait."));
	}

	FLoadingScreenAttributes LoadingScreenAttributes;
	const int64 Id = ActiveTransition.TransitionId;
	LoadingScreenAttributes.WidgetLoadingScreen = CreateLoadingScreenWidget(true);
	if (ActiveTransition.TransitionId != Id || (EFLoadingScreenPrivate::MovieOwner.IsValid()
		&& EFLoadingScreenPrivate::MovieOwner.Get() != this))
	{
		return false;
	}
	LoadingScreenAttributes.MinimumLoadingScreenDisplayTime = Settings ? Settings->MinimumLoadingScreenDisplayTime : -1.0f;
	LoadingScreenAttributes.bAutoCompleteWhenLoadingCompletes = !bManualMoviePlayerStop && (!Settings || Settings->bAutoCompleteWhenLoadingCompletes);
	LoadingScreenAttributes.bWaitForManualStop = bManualMoviePlayerStop;
	LoadingScreenAttributes.bMoviesAreSkippable = false;
	LoadingScreenAttributes.bAllowEngineTick = bAllowEngineTick;

	EFLoadingScreenPrivate::MovieOwner = this;
	bLoadingScreenRequested = true;
	bUsingMoviePlayerLoadingScreen = true;
	MoviePlayer->SetupLoadingScreen(LoadingScreenAttributes);
	return IsCurrent(Id) && bUsingMoviePlayerLoadingScreen;
}

void UEFLoadingScreenSubsystem::StopMoviePlayerLoadingScreen()
{
	const bool bOwnsMovie = bUsingMoviePlayerLoadingScreen && EFLoadingScreenPrivate::MovieOwner.Get() == this;
	bUsingMoviePlayerLoadingScreen = false;
	if (bOwnsMovie)
	{
		EFLoadingScreenPrivate::MovieOwner.Reset();
		if (IsMoviePlayerEnabled())
		{
			IGameMoviePlayer* Player = GetMoviePlayer();
			if (Player->IsMovieCurrentlyPlaying())
			{
				Player->StopMovie();
			}
			else if (Player->LoadingScreenIsPrepared())
			{
				// A cancelled pre-travel screen must not appear on the next unrelated load.
				Player->SetupLoadingScreen(FLoadingScreenAttributes());
			}
		}
	}
}

void UEFLoadingScreenSubsystem::RemoveViewportLoadingScreen(const TSharedPtr<SWidget>& Widget)
{
	if (!Widget.IsValid())
	{
		return;
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UGameViewportClient* GameViewportClient = GameInstance->GetGameViewportClient())
		{
			GameViewportClient->RemoveViewportWidgetContent(Widget.ToSharedRef());
		}
	}
}

void UEFLoadingScreenSubsystem::HandlePreLoadMap(const FWorldContext& WorldContext, const FString& MapName)
{
	// The delegate is global; in PIE several game instances hear every load. Only ours matters.
	if (WorldContext.OwningGameInstance != GetGameInstance())
	{
		return;
	}

	const FString Target = MapPackage(MapName);
	if (!DetachedOpenTarget.IsEmpty())
	{
		const bool bDetached = !bOpenDispatched && MatchesMap(DetachedOpenTarget, Target);
		DetachedOpenTarget.Reset();
		if (bDetached)
		{
			return;
		}
	}
	const bool bMatches = ActiveTransition.TargetMap.IsEmpty() || MatchesMap(ActiveTransition.TargetMap, Target);
	if (ActiveTransition.TransitionId && (!bMatches || (bExplicitTransition && WaitPhase == EWaitPhase::World)))
	{
		const int64 Previous = LastTransitionId;
		FinishTransition(FEFResult::Cancelled(TEXT("Loading")));
		if (Previous != LastTransitionId || bShuttingDown)
		{
			return;
		}
	}
	StartImplicitTransition();
	const int64 Id = ActiveTransition.TransitionId;
	ActiveTransition.TargetMap = Target;
	ActiveTransition.bWorldReady = false;
	ActiveTransition.ReadinessStartedAtSeconds = 0.0;
	ActiveTransition.Blockers.Reset();
	ActiveTransition.Queries.Reset();
	ClearPolling();
	bAwaitingPostLoadMap = true;
	bOpenWhenPrepared = false;
	bOpenDispatched = false;
	bOtherInstanceFailedDuringTravel = false;
	UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: transition %lld PreLoadMap '%s'."), Id, *Target);
	SetPhase(EEFLoadingPhase::LoadingMap);

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (IsCurrent(Id) && bAwaitingPostLoadMap && CanPresent()
		&& ((bExplicitTransition && GetGameInstance()->GetGameViewportClient()) || (Settings && Settings->bShowAutomaticallyOnMapTravel)))
	{
		ShowLoadingScreen();
	}
	if (IsCurrent(Id) && bAwaitingPostLoadMap)
	{
		MapStartedAtSeconds = FPlatformTime::Seconds();
	}
}

void UEFLoadingScreenSubsystem::HandleScopedTravelFailure(UWorld* FailedWorld)
{
	if (!bAwaitingPostLoadMap || !FailedWorld || !FailedWorld->GetGameInstance())
	{
		return;
	}
	if (FailedWorld->GetGameInstance() != GetGameInstance())
	{
		bOtherInstanceFailedDuringTravel = true;
		return;
	}
	AbortPendingTravel();
}

bool UEFLoadingScreenSubsystem::IsOnlyGameInstance() const
{
	if (!GEngine)
	{
		return false;
	}
	// Count owners, not pending loads. The failed client may have already cleared its wait.
	bool bFoundOwner = false;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		const UGameInstance* Owner = Context.OwningGameInstance;
		if (!Owner)
		{
			continue;
		}
		if (Owner != GetGameInstance())
		{
			return false;
		}
		bFoundOwner = true;
	}
	return bFoundOwner;
}

void UEFLoadingScreenSubsystem::AbortPendingTravel()
{
	bAwaitingPostLoadMap = false;
	UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: map travel failed, discarding %d holds."), ActiveHolds.Num());
	ActiveTransition.Blockers.Reset();
	AppendHoldReasons(ActiveTransition.Blockers);
	FinishTransition(FEFResult::Failure(TEXT("Loading"), TEXT("TravelFailed"), TEXT("Map travel failed."), true));
}

void UEFLoadingScreenSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (!bAwaitingPostLoadMap || HandlingPostLoadId == ActiveTransition.TransitionId
		|| (LoadedWorld && LoadedWorld->GetGameInstance() != GetGameInstance()))
	{
		return;
	}

	if (!LoadedWorld)
	{
		// Null conveys no owner. In multi-PIE only a scoped failure can identify our travel.
		if (!bOtherInstanceFailedDuringTravel && IsOnlyGameInstance())
		{
			AbortPendingTravel();
		}
		return;
	}

	if (bExplicitTransition && !ActiveTransition.TargetMap.IsEmpty()
		&& !MatchesMap(ActiveTransition.TargetMap, LoadedWorld->GetOutermost()->GetName()))
	{
		// A late post from a superseded trip cannot finish an explicit request for a different map.
		return;
	}
	const int64 Id = ActiveTransition.TransitionId;
	TGuardValue<int64> Handling(HandlingPostLoadId, Id);
	if (MapStartedAtSeconds >= 0.0)
	{
		ActiveTransition.MapLoadingSeconds = FPlatformTime::Seconds() - MapStartedAtSeconds;
		MapStartedAtSeconds = -1.0;
		UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: transition %lld PostLoadMap '%s' after %.3fs."),
			Id, *ActiveTransition.TargetMap, ActiveTransition.MapLoadingSeconds);
	}
	bOpenDispatched = false;
	// A phase listener can release the last hold synchronously. Keep it from starting a second world check.
	SetPhase(EEFLoadingPhase::WaitingForWorld);
	if (!IsCurrent(Id) || !bAwaitingPostLoadMap || ActiveTransition.Phase != EEFLoadingPhase::WaitingForWorld)
	{
		return;
	}
	bAwaitingPostLoadMap = false;
	if (!bLoadingScreenRequested && !bExplicitTransition && !HasLoadingScreenHolds())
	{
		FinishTransition(FEFResult::Success(TEXT("Loading")));
		return;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (bUsingMoviePlayerLoadingScreen && !(Settings && Settings->bAllowEngineTickDuringMoviePlayerLoadingScreen))
	{
		// MoviePlayer has done its part (or is about to auto-complete); the overlay carries the
		// rest. Re-created rather than reused so it is a fresh, fully constructed widget on top.
		StopMoviePlayerLoadingScreen();
		if (!IsCurrent(Id)) return;
		DefaultViewportWidget.Reset();
		{
			const TSharedPtr<SWidget> PreviousWidget = MoveTemp(ViewportLoadingScreenWidget);
			RemoveViewportLoadingScreen(PreviousWidget);
		}
		if (!IsCurrent(Id)) return;
		ShowViewportLoadingScreen();
		if (!IsCurrent(Id))
		{
			return;
		}
		bLoadingScreenRequested = ViewportLoadingScreenWidget.IsValid();
	}

	BeginWorldReadinessWait(LoadedWorld);
}

void UEFLoadingScreenSubsystem::EnsureHoldWait()
{
	if (bAwaitingPostLoadMap || !HasLoadingScreenHolds())
	{
		return;
	}
	if (WaitPhase == EWaitPhase::Idle && ViewportLoadingScreenWidget.IsValid())
	{
		StartImplicitTransition();
		StartPolling(EWaitPhase::Holds);
	}
	if (ActiveTransition.TransitionId)
	{
		ActiveTransition.bWorldReady = false;
		ActiveTransition.Blockers.Reset();
		AppendHoldReasons(ActiveTransition.Blockers);
		ActiveTransition.Queries.Reset();
		for (const FEFLoadingScreenReadinessQuery& Query : ReadinessQueries)
		{
			ActiveTransition.Queries.AddDefaulted_GetRef().Name = QueryNames.FindRef(Query.GetHandle());
		}
		if (WaitPhase != EWaitPhase::Preparation)
		{
			SetPhase(WaitPhase == EWaitPhase::World ? EEFLoadingPhase::WaitingForWorld : EEFLoadingPhase::WaitingForHolds);
		}
	}
}

void UEFLoadingScreenSubsystem::BeginWorldReadinessWait(UWorld* World)
{
	StartImplicitTransition();
	ClearPolling();

	if (!World)
	{
		UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: no world to wait on; hiding."));
		FinishTransition(FEFResult::NotAvailable(TEXT("Loading"), TEXT("World")));
		return;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	const float HideDelay = Settings ? Settings->HideDelayAfterWorldReady : 0.0f;
	const uint64 Generation = WaitGeneration;
	TArray<FString> Blockers;
	TArray<FEFLoadingQueryCheck> Checks;
	const bool bReady = CheckWorldReadiness(World, &Blockers, &Checks);
	if (Generation != WaitGeneration)
	{
		// A readiness callback started a new load or explicitly hid the screen.
		return;
	}
	if (HideDelay <= 0.0f && bReady)
	{
		UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: world '%s' is already ready; hiding."), *World->GetName());
		ActiveTransition.bWorldReady = true;
		ActiveTransition.Blockers.Reset();
		ActiveTransition.Queries = MoveTemp(Checks);
		FinishTransition(FEFResult::Success(TEXT("Loading")));
		return;
	}

	PendingLoadedWorld = World;
	StartPolling(EWaitPhase::World);
	if (bReady) WorldReadySinceSeconds = WaitStartedAtSeconds;

	UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: waiting for world '%s' readiness (%s)."),
		*World->GetName(), bReady ? TEXT("hide delay") : *FString::Join(Blockers, TEXT(", ")));
	SetReadiness(bReady, MoveTemp(Blockers), MoveTemp(Checks));
}

void UEFLoadingScreenSubsystem::StartPolling(EWaitPhase Phase)
{
	check(WaitPhase == EWaitPhase::Idle);
	++WaitGeneration;
	WaitPhase = Phase;
	WaitStartedAtSeconds = FPlatformTime::Seconds();
	if (Phase == EWaitPhase::Holds || Phase == EWaitPhase::World)
	{
		ActiveTransition.ReadinessStartedAtSeconds = WaitStartedAtSeconds;
	}

	// The core ticker rather than the world's timer manager: it runs on real time, so a paused
	// world can neither freeze the poll nor keep the timeout from ever firing.
	WaitTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateUObject(this, &UEFLoadingScreenSubsystem::TickWait),
		GetDefault<UEFLoadingScreenSettings>()->WorldReadinessPollInterval);
}

bool UEFLoadingScreenSubsystem::TickWait(float /*DeltaTime*/)
{
	return PollWait(FPlatformTime::Seconds());
}

bool UEFLoadingScreenSubsystem::PollWait(double Now)
{
	if (WaitPhase == EWaitPhase::Idle)
	{
		return false;
	}

	if (WaitPhase == EWaitPhase::Preparation)
	{
		return PollPreparation(Now);
	}
	UWorld* LoadedWorld = PendingLoadedWorld.Get();
	if (WaitPhase == EWaitPhase::World && !LoadedWorld)
	{
		// PreLoadMap clears our poll before a normal hand-off. An expired weak world here
		// belongs to the failed wait, whose holds must not block the next session.
		UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: the world being waited on is gone; discarding %d holds."), ActiveHolds.Num());
		FinishTransition(FEFResult::Failure(TEXT("Loading"), TEXT("WorldLost"), TEXT("The loading world was destroyed."), true));
		return false;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	const double MaxWaitTime = Settings ? Settings->WorldReadinessMaxWaitTime : 60.0;
	const double HideDelay = Settings ? Settings->HideDelayAfterWorldReady : 0.0;
	const double ElapsedSeconds = Now - WaitStartedAtSeconds;
	const bool bTimedOut = MaxWaitTime > 0.0 && ElapsedSeconds >= MaxWaitTime;
	TArray<FString> Blockers;
	if (WaitPhase == EWaitPhase::Holds)
	{
		if (!bTimedOut)
		{
			return true;
		}
		AppendHoldReasons(Blockers);
	}
	const uint64 Generation = WaitGeneration;
	TArray<FEFLoadingQueryCheck> Checks;
	bool bWorldReady = WaitPhase == EWaitPhase::World && CheckWorldReadiness(LoadedWorld, &Blockers, &Checks);
	if (Generation != WaitGeneration)
	{
		return false;
	}
	if (WaitPhase == EWaitPhase::World)
	{
		SetReadiness(bWorldReady, Blockers, MoveTemp(Checks));
		if (Generation != WaitGeneration) return false;
		if (bWorldReady && !ActiveTransition.bWorldReady)
		{
			// A settling listener acquired a hold, possibly releasing it before it returned.
			bWorldReady = false;
			Blockers = ActiveTransition.Blockers;
		}
	}

	if (bWorldReady)
	{
		if (WorldReadySinceSeconds < 0.0)
		{
			WorldReadySinceSeconds = Now;
			if (HideDelay > 0.0)
			{
				UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: world ready after %.2fs; holding for %.2fs hide delay."), ElapsedSeconds, HideDelay);
			}
		}
	}
	else
	{
		WorldReadySinceSeconds = -1.0;
	}

	const bool bHideDelayElapsed = WorldReadySinceSeconds >= 0.0 && Now - WorldReadySinceSeconds >= HideDelay;
	if (!(bWorldReady && bHideDelayElapsed) && !bTimedOut)
	{
		return true;
	}

	if (bTimedOut && !bWorldReady)
	{
		UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: %s wait timed out after %.1fs — hiding anyway. Still blocking: %s."),
			WaitPhase == EWaitPhase::Holds ? TEXT("hold") : TEXT("readiness"), ElapsedSeconds, *FString::Join(Blockers, TEXT(", ")));

		ActiveTransition.Blockers = MoveTemp(Blockers);
		ActiveHolds.Reset();
		HoldOwners.Reset();
		FinishTransition(FEFResult::TimedOut(TEXT("Loading"), static_cast<float>(MaxWaitTime)));
	}
	else
	{
		UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: world ready after %.2fs; hiding."), ElapsedSeconds);
		FinishTransition(FEFResult::Success(TEXT("Loading")));
	}

	return false;
}

bool UEFLoadingScreenSubsystem::IsWorldReadyToHideLoadingScreen(UWorld* World) const
{
	return CheckWorldReadiness(World, nullptr);
}

bool UEFLoadingScreenSubsystem::CheckWorldReadiness(const UWorld* World, TArray<FString>* Blockers, TArray<FEFLoadingQueryCheck>* Checks) const
{
	if (Checks)
	{
		Checks->Reset(ReadinessQueries.Num());
		for (const FEFLoadingScreenReadinessQuery& Query : ReadinessQueries)
		{
			Checks->AddDefaulted_GetRef().Name = QueryNames.FindRef(Query.GetHandle());
		}
	}
	if (bExplicitTransition && !ActiveTransition.bAssetsPrepared)
	{
		if (Blockers)
		{
			Blockers->Add(TEXT("required assets"));
			AppendHoldReasons(*Blockers);
		}
		return false;
	}
	if (!World || !World->AreActorsInitialized())
	{
		if (Blockers)
		{
			Blockers->Add(TEXT("actors not initialized"));
			AppendHoldReasons(*Blockers);
		}
		return false;
	}

	if (HasLoadingScreenHolds())
	{
		if (Blockers)
		{
			AppendHoldReasons(*Blockers);
		}
		return false;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if ((!Settings || Settings->bWaitForWorldPartitionBeforeHiding) && !IsWorldStreamingSettled(World))
	{
		if (Blockers)
		{
			Blockers->Add(TEXT("level streaming"));
		}
		return false;
	}

	// A callback may trigger a travel that tears down the current world's registrations.
	const uint64 Generation = WaitGeneration;
	// Preserve the registration handle separately from the delegate copy. A prior callback may
	// unregister the next owner and destroy it while the snapshot is still in scope.
	TArray<TPair<FDelegateHandle, FEFLoadingScreenReadinessQuery>> Queries;
	Queries.Reserve(ReadinessQueries.Num());
	for (const FEFLoadingScreenReadinessQuery& Query : ReadinessQueries)
	{
		Queries.Emplace(Query.GetHandle(), Query);
	}
	for (int32 Index = 0; Index < Queries.Num(); ++Index)
	{
		const FEFLoadingScreenReadinessQuery& Query = Queries[Index].Value;
		if (!QueryNames.Contains(Queries[Index].Key) || !Query.IsBound())
		{
			continue;
		}
		const bool bAccepted = Query.Execute(World);
		if (Checks)
		{
			(*Checks)[Index].State = bAccepted ? EEFLoadingQueryState::Ready : EEFLoadingQueryState::Blocked;
		}
		if (Generation != WaitGeneration)
		{
			return false;
		}
		if (HasLoadingScreenHolds())
		{
			if (Blockers)
			{
				AppendHoldReasons(*Blockers);
			}
			return false;
		}
		if (!bAccepted)
		{
			if (Blockers)
			{
				const FName Name = Checks ? (*Checks)[Index].Name : NAME_None;
				Blockers->Add(Name.IsNone() ? FString(TEXT("readiness query veto"))
					: FString::Printf(TEXT("readiness query '%s' veto"), *Name.ToString()));
			}
			return false;
		}
	}

	return true;
}

bool UEFLoadingScreenSubsystem::IsWorldStreamingSettled(const UWorld* World) const
{
	for (const ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
	{
		if (!StreamingLevel)
		{
			continue;
		}

		if (StreamingLevel->ShouldBeLoaded() && !StreamingLevel->IsLevelLoaded())
		{
			return false;
		}

		if (StreamingLevel->ShouldBeVisible() && !StreamingLevel->IsLevelVisible())
		{
			return false;
		}
	}

	if (UWorldPartitionSubsystem* WorldPartitionSubsystem = World->GetSubsystem<UWorldPartitionSubsystem>())
	{
		if (!WorldPartitionSubsystem->IsAllStreamingCompleted())
		{
			return false;
		}
	}

	return true;
}

void UEFLoadingScreenSubsystem::AppendHoldReasons(TArray<FString>& Blockers) const
{
	for (const TPair<int32, FName>& Hold : ActiveHolds)
	{
		Blockers.Add(FString::Printf(TEXT("hold %d '%s'"), Hold.Key, *Hold.Value.ToString()));
	}
}

void UEFLoadingScreenSubsystem::ClearPolling()
{
	++WaitGeneration;
	if (WaitTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(WaitTickerHandle);
		WaitTickerHandle.Reset();
	}

	PendingLoadedWorld.Reset();
	WaitPhase = EWaitPhase::Idle;
	WaitStartedAtSeconds = 0.0;
	WorldReadySinceSeconds = -1.0;
}
