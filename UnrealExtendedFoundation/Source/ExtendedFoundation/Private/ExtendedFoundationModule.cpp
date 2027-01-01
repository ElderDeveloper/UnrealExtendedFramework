// Copyright Moon Punch Games. All Rights Reserved.

#include "ExtendedFoundationModule.h"

#include "Assets/EFAssetLoading.h"
#include "Assets/EFAssetLoadTypes.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFPlayerNoticeComponent.h"
#include "Platform/EFPlatformMessages.h"
#include "UObject/UObjectGlobals.h"
#include "Assets/EFAssetDiagnosticsInternal.h"
#include "Http/EFHttpClient.h"
#include "Modules/ModuleManager.h"
#include "Status/EFServiceStatus.h"
#include "Status/EFStatusOverlay.h"

DEFINE_LOG_CATEGORY(LogExtendedFoundation);

void FExtendedFoundationModule::StartupModule()
{
	// PostConfigInit can run before native tags or UObjects are ready. Resolve types lazily.
	const FName Module(TEXT("ExtendedFoundation"));
	EFMessages::RegisterSignal(TEXT("Extended.Analytics.ConsentChanged"), Module);
	EFMessages::Register<FEFPlayerNotice>(TEXT("Extended.Message.PlayerNotice"), Module);
	EFMessages::Register<FEFGameplayAction>(TEXT("Extended.Message.GameplayAction"), Module, true,
		{TEXT("ActionTag"), TEXT("Magnitude")});
	EFMessages::Register<FEFAssetCompletedMessage>(TEXT("Extended.Assets.Completed"), Module, false,
		{TEXT("bSuccess"), TEXT("OptionalFailures")});
	EFMessages::Register<FEFPlatformProviderMessage>(TEXT("Extended.Platform.ProvidersChanged"), Module);
	EFMessages::Register<FEFPlatformMatchFoundMessage>(TEXT("Extended.Platform.MatchFound"), Module);
	EFMessages::Register<FEFPlatformOverlayMessage>(TEXT("Extended.Platform.OverlayChanged"), Module);
	EFMessages::Register<FEFStatsSubmittedMessage>(TEXT("Extended.Platform.StatsSubmitted"), Module);
	EFMessages::Register<FEFAchievementProgressMessage>(TEXT("Extended.Platform.AchievementProgressSubmitted"), Module);
	EFMessages::Register<FEFLobbyMemberMessage>(TEXT("Extended.Platform.Lobby.OwnerChanged"), Module);
	EFMessages::Register<FEFLobbyMemberMessage>(TEXT("Extended.Platform.Lobby.MemberUpdated"), Module);
	EFMessages::Register<FEFLobbyUpdatedMessage>(TEXT("Extended.Platform.Lobby.Updated"), Module);
	EFMessages::Register<FEFLobbyInviteMessage>(TEXT("Extended.Platform.Lobby.InviteReceived"), Module);
	EFMessages::Register<FEFAchievementUnlockedMessage>(TEXT("Extended.Platform.AchievementUnlocked"), Module, false, {TEXT("Provider")});
	EFMessages::Register<FEFScoreSubmittedMessage>(TEXT("Extended.Platform.ScoreSubmitted"), Module, false, {TEXT("Provider"), TEXT("Score")});
	EFMessages::Register<FEFLobbyEnteredMessage>(TEXT("Extended.Platform.Lobby.Entered"), Module);
	EFMessages::Register<FEFLobbyLeftMessage>(TEXT("Extended.Platform.Lobby.Left"), Module);
	EFMessages::Register<FEFLobbyMemberMessage>(TEXT("Extended.Platform.Lobby.MemberJoined"), Module);
	EFMessages::Register<FEFLobbyMemberMessage>(TEXT("Extended.Platform.Lobby.MemberLeft"), Module);
	EFMessages::Register<FEFLobbyServerMessage>(TEXT("Extended.Platform.Lobby.ServerAnnounced"), Module);
	EFMessages::Register<FEFLobbyInviteMessage>(TEXT("Extended.Platform.Lobby.InviteAccepted"), Module);

	// Existing Save binaries own their tags. No module dependency, class load or slot disclosure.
	FEFMessageContract Save;
	Save.Owner = TEXT("ExtendedSave");
	Save.Resolve = []() { return FindObject<UScriptStruct>(nullptr, TEXT("/Script/ExtendedSave.ESaveMessage")); };
	Save.AnalyticsFields = {TEXT("bSuccess"), TEXT("bRestoredFromBackup")};
	for (const TCHAR* Tag : { TEXT("Extended.Save.Saving"), TEXT("Extended.Save.Saved"),
		TEXT("Extended.Save.Loaded"), TEXT("Extended.Save.SlotsChanged") })
		EFMessages::RegisterContract(Tag, Save);

#if !UE_BUILD_SHIPPING
	EFAssetMetricsPrivate::Start();
	AssetStatusHandle = FEFServiceStatusRegistry::Register(TEXT("Assets.Process"), []
	{
		const FEFAssetSyncStats Stats = EFAssets::GetSyncStats();
		FEFServiceStatus Status;
		Status.State = EEFServiceState::Ready;
		Status.Summary = FString::Printf(TEXT("%lld synchronous fallbacks (%lld succeeded, %lld failed), %.3f ms"),
			Stats.Attempts, Stats.Successes, Stats.Failures, Stats.TotalMs);
		EFAssetMetricsPrivate::AppendStatus(FGuid(), Status.Details);
		return Status;
	});
#endif
	HttpStatusHandle = FEFServiceStatusRegistry::Register(TEXT("Http"), []
	{
		FEFServiceStatus Status;
		Status.State = EEFServiceState::Ready;
		const int32 Active = FEFHttpOperation::GetActiveCount();
		Status.Summary = FString::Printf(TEXT("%d request%s in flight"), Active, Active == 1 ? TEXT("") : TEXT("s"));
		if (EFHttp::GetTransportOverride().IsValid())
		{
			Status.State = EEFServiceState::Degraded;
			Status.Details.Add(TEXT("Transport"), TEXT("override installed (mock or test): requests do not reach the network"));
		}
		return Status;
	});
}

void FExtendedFoundationModule::ShutdownModule()
{
	EFMessages::UnregisterOwner(TEXT("ExtendedSave"));
	EFMessages::UnregisterOwner(TEXT("ExtendedFoundation"));
	EFStatusOverlay::Shutdown();
#if !UE_BUILD_SHIPPING
	EFAssetMetricsPrivate::Stop();
	FEFServiceStatusRegistry::Unregister(AssetStatusHandle);
	AssetStatusHandle = 0;
#endif
	FEFServiceStatusRegistry::Unregister(HttpStatusHandle);
	HttpStatusHandle = 0;
}

IMPLEMENT_MODULE(FExtendedFoundationModule, ExtendedFoundation)
