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
#include "UnrealExtendedFramework/Systems/Loading/Data/EFLoadingScreenSettings.h"
#include "UnrealExtendedFramework/Systems/Loading/Widget/SEFLoadingScreenWidget.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

#if WITH_EDITOR
#include "TextureCompiler.h"
#endif

DEFINE_LOG_CATEGORY(LogEFLoadingScreen);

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
	ReadinessQueries.Reset();
	bAwaitingPostLoadMap = false;
	HideLoadingScreen();

	// Lets the preloaded images and font unload with the game instance.
	LoadingScreenAssetsHandle.Reset();

	Super::Deinitialize();
}

bool UEFLoadingScreenSubsystem::ShowLoadingScreen()
{
	// A manual show supersedes a settling world. If it still has holds, preserve their
	// deadline until PreLoadMap actually begins travel, even if Show is called repeatedly.
	if (!HasLoadingScreenHolds())
	{
		ClearPolling();
	}
	PrepareLoadingSession();

	const bool bShowingViewportLoadingScreen = ShowViewportLoadingScreen();
	EnsureHoldWait();
	const bool bMoviePlayerPrepared = SetupMoviePlayerLoadingScreen();
	return bShowingViewportLoadingScreen || bMoviePlayerPrepared;
}

void UEFLoadingScreenSubsystem::HideLoadingScreen()
{
	UE_LOG(LogEFLoadingScreen, Verbose, TEXT("HideLoadingScreen: stopping loading screen."));
	ClearPolling();
	StopMoviePlayerLoadingScreen();
	HideViewportLoadingScreen();

	ActiveBackgroundTexture.Reset();
	ActiveLoadingTip = FText::GetEmpty();
	bLoadingTipResolved = false;
	ActiveLayerMaterials.Reset();
	bMaterialLayersResolved = false;
	bLoadingScreenRequested = false;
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

	return bUsingMoviePlayerLoadingScreen && IsMoviePlayerEnabled() && GetMoviePlayer()->IsMovieCurrentlyPlaying();
}

float UEFLoadingScreenSubsystem::GetMapTravelDelay() const
{
	return GetDefault<UEFLoadingScreenSettings>()->MapTravelDelay;
}

int32 UEFLoadingScreenSubsystem::RequestLoadingScreenHold(FName Reason)
{
	const int32 HoldId = NextHoldId++;
	ActiveHolds.Add(HoldId, Reason);
	// A hold acquired and released between polls also interrupts the settle delay.
	WorldReadySinceSeconds = -1.0;
	UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: hold %d requested by '%s' (%d active)."),
		HoldId, *Reason.ToString(), ActiveHolds.Num());

	// A hold happens while the world is ticking, so only the viewport overlay applies; MoviePlayer
	// is for blocking loads and a travel that follows prepares it through ShowLoadingScreen.
	if (!IsLoadingScreenVisible())
	{
		UGameInstance* GameInstance = GetGameInstance();
		if (GameInstance && GameInstance->GetGameViewportClient())
		{
			PrepareLoadingSession();
			ShowViewportLoadingScreen();
		}
		else
		{
			// No viewport (dedicated server, or too early in boot): the hold is still tracked so
			// a readiness test elsewhere respects it, there is just nothing to draw.
			UE_LOG(LogEFLoadingScreen, Verbose, TEXT("Loading screen: hold %d has no viewport to draw on."), HoldId);
		}
	}

	EnsureHoldWait();
	return HoldId;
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

	if (ActiveHolds.Num() > 0 || !bLoadingScreenRequested)
	{
		return;
	}

	// A world poll is already checking readiness. A hold-only poll must hand off to
	// BeginWorldReadinessWait so an already-ready world can close in this call.
	if (bAwaitingPostLoadMap || WaitPhase == EWaitPhase::World)
	{
		return;
	}

	const UGameInstance* GameInstance = GetGameInstance();
	BeginWorldReadinessWait(GameInstance ? GameInstance->GetWorld() : nullptr);
}

FDelegateHandle UEFLoadingScreenSubsystem::RegisterReadinessQuery(FEFLoadingScreenReadinessQuery Query)
{
	if (!Query.IsBound())
	{
		return FDelegateHandle();
	}

	const FDelegateHandle Handle = Query.GetHandle();
	ReadinessQueries.Add(MoveTemp(Query));
	return Handle;
}

void UEFLoadingScreenSubsystem::UnregisterReadinessQuery(FDelegateHandle Handle)
{
	if (!Handle.IsValid())
	{
		return;
	}

	ReadinessQueries.RemoveAll([&Handle](const FEFLoadingScreenReadinessQuery& Query)
	{
		return Query.GetHandle() == Handle;
	});
}

void UEFLoadingScreenSubsystem::PreloadLoadingScreenAssets()
{
	// A dedicated server never draws the screen, so it does not need the textures in memory.
	if (IsRunningDedicatedServer())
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
		Paths.Add(Image.ToSoftObjectPath());
	}
	Paths.Add(Settings->BackgroundImage.ToSoftObjectPath());
	Paths.Add(Settings->LoadingTipFont.ToSoftObjectPath());
	for (const FEFLoadingScreenMaterialLayer& Layer : Settings->MaterialLayers)
	{
		Paths.Add(Layer.Material.ToSoftObjectPath());
	}

	LoadingScreenAssetsHandle = EFAssets::Preload(MoveTemp(Paths));
}

void UEFLoadingScreenSubsystem::PrepareLoadingSession()
{
	// One texture per loading session so every widget created during this load shows the same image.
	if (!ActiveBackgroundTexture.IsValid())
	{
		ActiveBackgroundTexture.Reset(ResolveLoadingScreenTexture());

#if WITH_EDITOR
		UTexture* BackgroundTextures[] = { ActiveBackgroundTexture.Get() };
		EFLoadingScreenPrivate::FinishTextureCompilation(BackgroundTextures);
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
		ResolveMaterialLayers();
		bMaterialLayersResolved = true;
	}
}

TSharedRef<SWidget> UEFLoadingScreenSubsystem::CreateLoadingScreenWidget(bool bForMoviePlayer) const
{
	if(WidgetFactory)
	{
		if(TSharedPtr<SWidget> Custom=WidgetFactory(ActiveBackgroundTexture.Get(),ActiveLoadingTip,bForMoviePlayer)) return Custom.ToSharedRef();
	}
	TArray<UMaterialInterface*> LayerMaterials;
	LayerMaterials.Reserve(ActiveLayerMaterials.Num());
	for (const TStrongObjectPtr<UMaterialInterface>& Material : ActiveLayerMaterials)
	{
		LayerMaterials.Add(Material.Get());
	}

	return SNew(SEFLoadingScreenWidget)
		.BackgroundTexture(ActiveBackgroundTexture.Get())
		.LoadingTip(ActiveLoadingTip)
		.LayerMaterials(LayerMaterials);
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
	ActiveLayerMaterials.Reserve(Settings->MaterialLayers.Num());
	for (int32 LayerIndex = 0; LayerIndex < Settings->MaterialLayers.Num(); ++LayerIndex)
	{
		const TSoftObjectPtr<UMaterialInterface>& MaterialRef = Settings->MaterialLayers[LayerIndex].Material;
		UMaterialInterface* Material = MaterialRef.IsNull() ? nullptr : MaterialRef.LoadSynchronous();

		if (!Material && !MaterialRef.IsNull())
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
		}

		if (Material)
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

		if (UTexture2D* Texture = EFAssets::Resolve(Settings->BackgroundImages[ImageIndex], TEXT("UEFLoadingScreenSubsystem")))
		{
			return Texture;
		}

		UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: BackgroundImages[%d] ('%s') failed to load; trying another image."),
			ImageIndex,
			*Settings->BackgroundImages[ImageIndex].ToString());
	}

	return EFAssets::Resolve(Settings->BackgroundImage, TEXT("UEFLoadingScreenSubsystem"));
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

	ViewportLoadingScreenWidget = CreateLoadingScreenWidget();
	GameViewportClient->AddViewportWidgetContent(ViewportLoadingScreenWidget.ToSharedRef(), 10000);
	bLoadingScreenRequested = true;
	return true;
}

bool UEFLoadingScreenSubsystem::SetupMoviePlayerLoadingScreen()
{
	if (!IsMoviePlayerEnabled())
	{
		UE_LOG(LogEFLoadingScreen, Warning, TEXT("ShowLoadingScreen: MoviePlayer is not enabled."));
		return false;
	}

	IGameMoviePlayer* MoviePlayer = GetMoviePlayer();

	// Already handed over for this session and MoviePlayer still holds it: nothing to redo. The
	// second half of the test matters — MoviePlayer drops its attributes when a movie finishes,
	// so a flag left over from the last travel must not stop the next one being prepared.
	if (bUsingMoviePlayerLoadingScreen && MoviePlayer->LoadingScreenIsPrepared())
	{
		return true;
	}

	if (MoviePlayer->IsMovieCurrentlyPlaying())
	{
		if (bUsingMoviePlayerLoadingScreen)
		{
			return true;
		}

		MoviePlayer->StopMovie();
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
	LoadingScreenAttributes.WidgetLoadingScreen = CreateLoadingScreenWidget(true);
	LoadingScreenAttributes.MinimumLoadingScreenDisplayTime = Settings ? Settings->MinimumLoadingScreenDisplayTime : -1.0f;
	LoadingScreenAttributes.bAutoCompleteWhenLoadingCompletes = !bManualMoviePlayerStop && (!Settings || Settings->bAutoCompleteWhenLoadingCompletes);
	LoadingScreenAttributes.bWaitForManualStop = bManualMoviePlayerStop;
	LoadingScreenAttributes.bMoviesAreSkippable = false;
	LoadingScreenAttributes.bAllowEngineTick = bAllowEngineTick;

	MoviePlayer->SetupLoadingScreen(LoadingScreenAttributes);
	bLoadingScreenRequested = true;
	bUsingMoviePlayerLoadingScreen = true;
	return true;
}

void UEFLoadingScreenSubsystem::StopMoviePlayerLoadingScreen()
{
	if (IsMoviePlayerEnabled() && bUsingMoviePlayerLoadingScreen && GetMoviePlayer()->IsMovieCurrentlyPlaying())
	{
		GetMoviePlayer()->StopMovie();
	}

	bUsingMoviePlayerLoadingScreen = false;
}

void UEFLoadingScreenSubsystem::HideViewportLoadingScreen()
{
	if (!ViewportLoadingScreenWidget.IsValid())
	{
		return;
	}

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UGameViewportClient* GameViewportClient = GameInstance->GetGameViewportClient())
		{
			GameViewportClient->RemoveViewportWidgetContent(ViewportLoadingScreenWidget.ToSharedRef());
		}
	}

	ViewportLoadingScreenWidget.Reset();
}

void UEFLoadingScreenSubsystem::HandlePreLoadMap(const FWorldContext& WorldContext, const FString& MapName)
{
	// The delegate is global; in PIE several game instances hear every load. Only ours matters.
	if (WorldContext.OwningGameInstance != GetGameInstance())
	{
		return;
	}

	// Our world is about to be torn down, so any readiness wait on it is moot — whether or not
	// the screen is raised automatically, the matching PostLoadMap is ours to handle.
	ClearPolling();
	bAwaitingPostLoadMap = true;
	bOtherInstanceFailedDuringTravel = false;

	// A dedicated server has no viewport and no MoviePlayer; raising the screen there is pure waste.
	if (IsRunningDedicatedServer())
	{
		return;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (!Settings || !Settings->bShowAutomaticallyOnMapTravel)
	{
		return;
	}

	UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: raising automatically for map travel to '%s'."), *MapName);
	ShowLoadingScreen();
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
	ActiveHolds.Reset();
	HideLoadingScreen();
}

void UEFLoadingScreenSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (!bAwaitingPostLoadMap || (LoadedWorld && LoadedWorld->GetGameInstance() != GetGameInstance()))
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

	bAwaitingPostLoadMap = false;
	if (!bLoadingScreenRequested)
	{
		return;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (bUsingMoviePlayerLoadingScreen && !(Settings && Settings->bAllowEngineTickDuringMoviePlayerLoadingScreen))
	{
		// MoviePlayer has done its part (or is about to auto-complete); the overlay carries the
		// rest. Re-created rather than reused so it is a fresh, fully constructed widget on top.
		StopMoviePlayerLoadingScreen();
		HideViewportLoadingScreen();
		ShowViewportLoadingScreen();
		bLoadingScreenRequested = ViewportLoadingScreenWidget.IsValid();
		if (!bLoadingScreenRequested)
		{
			return;
		}
	}

	BeginWorldReadinessWait(LoadedWorld);
}

void UEFLoadingScreenSubsystem::EnsureHoldWait()
{
	if (WaitPhase == EWaitPhase::Idle && !bAwaitingPostLoadMap && HasLoadingScreenHolds() && ViewportLoadingScreenWidget.IsValid())
	{
		StartPolling(EWaitPhase::Holds);
	}
}

void UEFLoadingScreenSubsystem::BeginWorldReadinessWait(UWorld* World)
{
	ClearPolling();

	if (!World)
	{
		UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: no world to wait on; hiding."));
		HideLoadingScreen();
		return;
	}

	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	const float HideDelay = Settings ? Settings->HideDelayAfterWorldReady : 0.0f;
	const uint64 Generation = WaitGeneration;
	TArray<FString> Blockers;
	const bool bReady = CheckWorldReadiness(World, &Blockers);
	if (Generation != WaitGeneration)
	{
		// A readiness callback started a new load or explicitly hid the screen.
		return;
	}
	if (HideDelay <= 0.0f && bReady)
	{
		UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: world '%s' is already ready; hiding."), *World->GetName());
		HideLoadingScreen();
		return;
	}

	PendingLoadedWorld = World;
	StartPolling(EWaitPhase::World);

	UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: waiting for world '%s' readiness (%s)."),
		*World->GetName(), bReady ? TEXT("hide delay") : *FString::Join(Blockers, TEXT(", ")));
}

void UEFLoadingScreenSubsystem::StartPolling(EWaitPhase Phase)
{
	check(WaitPhase == EWaitPhase::Idle);
	++WaitGeneration;
	WaitPhase = Phase;
	WaitStartedAtSeconds = FPlatformTime::Seconds();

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

	UWorld* LoadedWorld = PendingLoadedWorld.Get();
	if (WaitPhase == EWaitPhase::World && !LoadedWorld)
	{
		// PreLoadMap clears our poll before a normal hand-off. An expired weak world here
		// belongs to the failed wait, whose holds must not block the next session.
		UE_LOG(LogEFLoadingScreen, Warning, TEXT("Loading screen: the world being waited on is gone; discarding %d holds."), ActiveHolds.Num());
		ActiveHolds.Reset();
		HideLoadingScreen();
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
	const bool bWorldReady = WaitPhase == EWaitPhase::World && CheckWorldReadiness(LoadedWorld, bTimedOut ? &Blockers : nullptr);
	if (Generation != WaitGeneration)
	{
		return false;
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

		// Holds are discarded on purpose: one forgotten release must not keep the screen up
		// forever, or block the next travel's wait after this one gave up.
		ActiveHolds.Reset();
	}
	else
	{
		UE_LOG(LogEFLoadingScreen, Log, TEXT("Loading screen: world ready after %.2fs; hiding."), ElapsedSeconds);
	}

	HideLoadingScreen();
	return false;
}

bool UEFLoadingScreenSubsystem::IsWorldReadyToHideLoadingScreen(UWorld* World) const
{
	return CheckWorldReadiness(World, nullptr);
}

bool UEFLoadingScreenSubsystem::CheckWorldReadiness(const UWorld* World, TArray<FString>* Blockers) const
{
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
	const TArray<FEFLoadingScreenReadinessQuery> Queries = ReadinessQueries;
	for (const FEFLoadingScreenReadinessQuery& Query : Queries)
	{
		if (!Query.IsBound())
		{
			continue;
		}
		const bool bAccepted = Query.Execute(World);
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
				Blockers->Add(TEXT("readiness query veto"));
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
