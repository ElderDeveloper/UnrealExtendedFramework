// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsSources.h"

#include "Blueprint/UserWidget.h"
#include "Components/EFPlayerSettingsComponent.h"
#include "Components/EFWorldSettingsComponent.h"
#include "EFModularSettingsSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Settings/EFModularSettingsBase.h"

namespace
{
	UEFPlayerSettingsComponent* PlayerSettingsForController(const APlayerController* Controller)
	{
		const APlayerState* Player = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
		return Player ? Player->FindComponentByClass<UEFPlayerSettingsComponent>() : nullptr;
	}

	UEFPlayerSettingsComponent* SettingsForListener(UWorld& World, UObject* Context)
	{
		const auto* Widget = Cast<UUserWidget>(Context);
		return PlayerSettingsForController(Widget ? Widget->GetOwningPlayer() : World.GetFirstPlayerController());
	}
}

namespace EFSettingsSources
{
	static FSimpleMulticastDelegate Watchers;
	static FTSTicker::FDelegateHandle Poll;
	static bool bPolling = false;

	FDelegateHandle Watch(FSimpleMulticastDelegate::FDelegate Refresh)
	{
		if (!Poll.IsValid())
		{
			Poll = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
			{
				TGuardValue<bool> Polling(bPolling, true);
				Watchers.Broadcast();
				if (Watchers.IsBound()) return true;
				Poll.Reset();
				return false;
			}), 0.5f);
		}
		return Watchers.Add(MoveTemp(Refresh));
	}

	void StopWatching(FDelegateHandle& Handle)
	{
		if (!Handle.IsValid()) return;
		Watchers.Remove(Handle);
		Handle.Reset();
		if (!bPolling && !Watchers.IsBound() && Poll.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Poll);
			Poll.Reset();
		}
	}
}

void UEFSettingsListener::Activate()
{
	if (ListeningWorld.IsValid()) return;
	Super::Activate();
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject.Get(), EGetWorldErrorMode::ReturnNull) : nullptr;
	UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	LocalSettings = Game ? Game->GetSubsystem<UEFModularSettingsSubsystem>() : nullptr;
	if (!LocalSettings.IsValid())
	{
		SetReadyToDestroy();
		return;
	}

	// Both timers and dynamic multicast delegates hold weak references to their listeners.
	RegisterWithGameInstance(Game);
	ListeningWorld = World;
	LocalSettings->OnSettingsChanged.AddUniqueDynamic(this, &ThisClass::OnSettingChanged);
	CleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &ThisClass::OnWorldCleanup);

	// Controllers and replicated components may arrive late or be replaced. The menu
	// can pause the world, so retry on the core ticker. Ordinary edits are event-driven.
	RefreshHandle = EFSettingsSources::Watch(FSimpleMulticastDelegate::FDelegate::CreateWeakLambda(this, [this]()
	{
		if (!ListeningWorld.IsValid() || !WorldContextObject.IsValid() || !LocalSettings.IsValid())
		{
			SetReadyToDestroy();
			return;
		}
		RefreshSources();
	}));
	RefreshSources(/*bInitial*/ true);
}

void UEFSettingsListener::RefreshSources(bool bInitial)
{
	UWorld* World = ListeningWorld.Get();
	const AGameStateBase* State = World->GetGameState();
	auto* NextWorld = State ? State->FindComponentByClass<UEFWorldSettingsComponent>() : nullptr;
	bool bChanged = WorldSettings.Get() != NextWorld || WorldSettings.IsStale();
	if (bChanged)
	{
		if (WorldSettings.IsValid()) WorldSettings->OnSettingChanged.RemoveDynamic(this, &ThisClass::OnSettingChanged);
		WorldSettings = NextWorld;
		if (WorldSettings.IsValid()) WorldSettings->OnSettingChanged.AddUniqueDynamic(this, &ThisClass::OnSettingChanged);
	}

	decltype(PlayerSettings) NextPlayers;
	if (bWatchAllPlayers)
	{
		if (const UGameInstance* Game = World->GetGameInstance())
		{
			for (const ULocalPlayer* Player : Game->GetLocalPlayers())
			{
				if (auto* Component = PlayerSettingsForController(Player ? Player->GetPlayerController(World) : nullptr))
					NextPlayers.AddUnique(Component);
			}
		}
	}
	else if (auto* Component = SettingsForListener(*World, WorldContextObject.Get()))
	{
		NextPlayers.AddUnique(Component);
	}

	if (PlayerSettings != NextPlayers)
	{
		for (auto& Component : PlayerSettings)
			if (Component.IsValid()) Component->OnSettingChanged.RemoveDynamic(this, &ThisClass::OnSettingChanged);
		PlayerSettings = MoveTemp(NextPlayers);
		for (auto& Component : PlayerSettings)
			Component->OnSettingChanged.AddUniqueDynamic(this, &ThisClass::OnSettingChanged);
		bChanged = true;
	}
	if (bInitial || bChanged) ReceiveChange(nullptr);
}

void UEFSettingsListener::OnSettingChanged(UEFModularSettingsBase* ChangedSetting)
{
	if (!WorldContextObject.IsValid() || !ListeningWorld.IsValid() || !LocalSettings.IsValid())
	{
		SetReadyToDestroy();
		return;
	}
	// A split-screen widget can change owner between two source refreshes.
	if (ChangedSetting && !bWatchAllPlayers)
	{
		const auto* Source = ChangedSetting->GetTypedOuter<UEFPlayerSettingsComponent>();
		if (Source && Source != SettingsForListener(*ListeningWorld.Get(), WorldContextObject.Get())) return;
	}
	ReceiveChange(ChangedSetting);
}

void UEFSettingsListener::OnWorldCleanup(UWorld* World, bool, bool)
{
	if (World == ListeningWorld.Get()) SetReadyToDestroy();
}

void UEFSettingsListener::SetReadyToDestroy()
{
	EFSettingsSources::StopWatching(RefreshHandle);
	FWorldDelegates::OnWorldCleanup.Remove(CleanupHandle);
	CleanupHandle.Reset();
	if (LocalSettings.IsValid()) LocalSettings->OnSettingsChanged.RemoveDynamic(this, &ThisClass::OnSettingChanged);
	if (WorldSettings.IsValid()) WorldSettings->OnSettingChanged.RemoveDynamic(this, &ThisClass::OnSettingChanged);
	for (auto& Component : PlayerSettings)
		if (Component.IsValid()) Component->OnSettingChanged.RemoveDynamic(this, &ThisClass::OnSettingChanged);
	PlayerSettings.Reset();
	WorldSettings.Reset();
	LocalSettings.Reset();
	ListeningWorld.Reset();
	WorldContextObject.Reset();
	Super::SetReadyToDestroy();
}
