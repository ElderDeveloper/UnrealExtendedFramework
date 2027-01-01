// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDiscordSubsystem.h"

#include "EDiscordConnection.h"
#include "EDiscordLaunch.h"
#include "EDiscordPipe.h"
#include "EDiscordProtocol.h"
#include "EDiscordSettings.h"
#include "Engine/GameInstance.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "NativeGameplayTags.h"
#endif
#include "ExtendedDiscordModule.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CoreMisc.h"
#include "Status/EFServiceStatus.h"
#include "Subsystems/EFSubsystems.h"

namespace EDiscordSubsystemPrivate
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ConnectionChanged, "Extended.Discord.ConnectionChanged");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(JoinRequestReceived, "Extended.Discord.JoinRequestReceived");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(JoinRequested, "Extended.Discord.JoinRequested");
#endif
	const FName Source(TEXT("Discord"));

	/** How often the game looks for news from the connection. */
	constexpr float TickSeconds = 0.1f;

	FString GetApplicationId()
	{
		return UEDiscordSettings::Get()->ApplicationId.TrimStartAndEnd();
	}

	FEFResult NotRunning()
	{
		return FEFResult::Failure(Source, EFResultCodes::NotAvailable, TEXT("The Discord app is not running. The activity shows once it is."));
	}
}

UEDiscordSubsystem* UEDiscordSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEDiscordSubsystem>(WorldContextObject);
}

void UEDiscordSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	Collection.InitializeDependency<UEFMessageSubsystem>();
#endif
	StartedUtc = FDateTime::UtcNow();

	TWeakObjectPtr<UEDiscordSubsystem> WeakThis(this);
	StatusHandle = FEFServiceStatusRegistry::Register(EDiscordSubsystemPrivate::Source, [WeakThis]
	{
		FEFServiceStatus Status;
		const UEDiscordSubsystem* This = WeakThis.Get();
		if (!This)
		{
			return Status;
		}
		switch (This->State)
		{
		case EEDiscordState::Connected:
			Status.State = EEFServiceState::Ready;
			Status.Summary = TEXT("connected");
			Status.Details.Add(TEXT("Activity"), This->bCleared ? TEXT("none") : TEXT("set"));
			break;
		case EEDiscordState::Searching:
			Status.State = EEFServiceState::Starting;
			Status.Summary = TEXT("waiting for the player to start the Discord app");
			break;
		case EEDiscordState::Refused:
			Status.State = EEFServiceState::Error;
			Status.Summary = TEXT("Discord turned the game down");
			break;
		case EEDiscordState::Off:
		default:
			Status.State = EDiscordProtocol::IsId(EDiscordSubsystemPrivate::GetApplicationId()) ? EEFServiceState::Unavailable : EEFServiceState::NotConfigured;
			Status.Summary = This->DescribeOff();
			break;
		}
		// A remote error can echo player-provided fields. Keep the shared report anonymous.
		if (This->bReportedProblem)
		{
			Status.Details.Add(TEXT("Problem since connect"), TEXT("yes"));
		}
		return Status;
	});

	if (UEDiscordSettings::Get()->bConnectOnStart)
	{
		Connect();
	}
}

void UEDiscordSubsystem::Deinitialize()
{
	bStopping = true;
	FEFServiceStatusRegistry::Unregister(StatusHandle);
	StatusHandle = 0;

	// Callers may be tearing down too; answer them, with a clear Cancelled.
	StopWorker();
	AnswerCalls(SentVersion, FEFResult::Cancelled(EDiscordSubsystemPrivate::Source));
	++StateRevision;
	State = EEDiscordState::Off;
	Super::Deinitialize();
}

// Connection

FString UEDiscordSubsystem::FindObstacle() const
{
	const UEDiscordSettings* Settings = UEDiscordSettings::Get();
	if (IsRunningDedicatedServer() || (GetGameInstance() && GetGameInstance()->IsDedicatedServerInstance()))
	{
		return TEXT("a dedicated server has no player");
	}
	if (!EDiscordPipe::IsSupported())
	{
		return TEXT("this platform has no Discord app that games can talk to");
	}
	if (!EDiscordProtocol::IsId(EDiscordSubsystemPrivate::GetApplicationId()))
	{
		return TEXT("Project Settings > Extended Framework > Extended Discord needs the Application ID, a long number");
	}
	if (EDiscordPipe::IsTesting())
	{
		return FString();
	}
	if (GIsEditor && !Settings->bConnectInEditor)
	{
		return TEXT("Connect In Editor is off in the project settings");
	}
	if (FApp::IsUnattended() || !FPlatformProcess::SupportsMultithreading())
	{
		return TEXT("the game runs unattended or without threads");
	}
	return FString();
}

FString UEDiscordSubsystem::DescribeOff() const
{
	const FString Obstacle = FindObstacle();
	return Obstacle.IsEmpty() ? FString(TEXT("off until Connect is called")) : TEXT("off: ") + Obstacle;
}

void UEDiscordSubsystem::Connect()
{
	if (bStopping || Worker.IsValid())
	{
		return;
	}
	if (!CanConnect())
	{
		UE_LOG(LogExtendedDiscord, Log, TEXT("Discord is %s."), *DescribeOff());
		return;
	}

	bReportedProblem = false;
	const UEDiscordSettings* Settings = UEDiscordSettings::Get();
	if (Settings->bRegisterLaunchCommand && !GIsEditor)
	{
		RegisterLaunchCommand(Settings->SteamAppId);
	}

	Worker = MakeShared<FEDiscordWorker>(EDiscordSubsystemPrivate::GetApplicationId(), EDiscordPipe::Create());
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEDiscordSubsystem::Tick), EDiscordSubsystemPrivate::TickSeconds);
	// A Searching listener may already send the first activity or close this connection.
	SentActivity.Reset();
	SetState(EEDiscordState::Searching);
	if (Worker.IsValid()) SendActivity();
}

void UEDiscordSubsystem::Disconnect()
{
	StopWorker();
	AnswerCalls(SentVersion, FEFResult::Cancelled(EDiscordSubsystemPrivate::Source));
	// A completion can reconnect synchronously.
	if (!Worker.IsValid() && !bStopping) SetState(EEDiscordState::Off);
}

void UEDiscordSubsystem::StopWorker()
{
	Worker.Reset();
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
}

void UEDiscordSubsystem::SetState(EEDiscordState NewState)
{
	if (State == NewState)
	{
		return;
	}
	const bool bWasConnected = IsConnected();
	State = NewState;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const uint64 Revision = ++StateRevision;
#endif
	if (IsConnected()) OnConnected.Broadcast(User);
	else
	{
		User = FEDiscordUser();
		if (bWasConnected) OnDisconnected.Broadcast();
	}
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	// A legacy listener may already have disconnected, reconnected or torn down this instance.
	if (Revision != StateRevision) return;
	if (auto* Messages = UEFMessageSubsystem::Get(this))
	{
		FEDiscordConnectionChangedMessage Change;
		Change.State = NewState;
		Messages->PublishFrom(this, EDiscordSubsystemPrivate::ConnectionChanged, Change);
	}
#endif
}

bool UEDiscordSubsystem::Tick(float DeltaSeconds)
{
	FEDiscordNews Item;
	while (Worker.IsValid() && Worker->GetNews(Item))
	{
		HandleNews(Item);
	}

	const double NowSeconds = FPlatformTime::Seconds();
	while (PendingCalls.Num() > 0 && NowSeconds >= PendingCalls[0].DeadlineSeconds)
	{
		const FPendingCall Call = MoveTemp(PendingCalls[0]);
		PendingCalls.RemoveAt(0);
		Call.OnDone(FEFResult::TimedOut(EDiscordSubsystemPrivate::Source, CallTimeoutSeconds));
	}
	return TickHandle.IsValid();
}

void UEDiscordSubsystem::HandleNews(const FEDiscordNews& Item)
{
	switch (Item.Kind)
	{
	case FEDiscordNews::EKind::Connected:
		UE_LOG(LogExtendedDiscord, Log, TEXT("Connected to Discord."));
		User = Item.User;
		SetState(EEDiscordState::Connected);
		break;

	case FEDiscordNews::EKind::Disconnected:
		if (IsConnected())
		{
			UE_LOG(LogExtendedDiscord, Log, TEXT("The connection to Discord is gone: %s."), *Item.Text);
			const int64 LostVersion = SentVersion;
			SetState(EEDiscordState::Searching);
			AnswerCalls(LostVersion, EDiscordSubsystemPrivate::NotRunning());
		}
		else
		{
			Report(TEXT("Cannot connect to Discord: ") + Item.Text);
		}
		break;

	case FEDiscordNews::EKind::Refused:
		Report(FString::Printf(TEXT("Discord turned the game down: %s. Is the Application ID in the project settings right?"), *Item.Text));
		StopWorker();
		SetState(EEDiscordState::Refused);
		break;

	case FEDiscordNews::EKind::ActivityAnswered:
		AnsweredVersion = Item.Version;
		LastAnswer = FEFResult::Success(EDiscordSubsystemPrivate::Source);
		if (Item.bRefused)
		{
			LastAnswer = FEFResult::Failure(EDiscordSubsystemPrivate::Source, EFResultCodes::Failed, Item.Text);
			Report(TEXT("Discord did not take the activity: ") + Item.Text);
		}
		AnswerCalls(AnsweredVersion, LastAnswer);
		break;

	case FEDiscordNews::EKind::Join:
	{
		// A repeated notification for the pending invite cannot also be delivered directly.
		if (Item.Text.IsEmpty() || PendingJoin.Equals(Item.Text, ESearchCase::CaseSensitive)) break;
		UE_LOG(LogExtendedDiscord, Log, TEXT("The player has accepted an invite on Discord."));
		const bool bPending = !OnJoin.IsBound();
		if (bPending) PendingJoin = Item.Text;
		else OnJoin.Broadcast(Item.Text);

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		// Announce the intent once, at receipt. Consuming the secret must not publish again.
		if (auto* Messages = UEFMessageSubsystem::Get(this))
		{
			FEDiscordJoinRequestedMessage Notice;
			Notice.bPending = bPending;
			Messages->PublishFrom(this, EDiscordSubsystemPrivate::JoinRequested, Notice);
		}
#endif
		break;
	}

	case FEDiscordNews::EKind::JoinRequest:
		UE_LOG(LogExtendedDiscord, Log, TEXT("A player asks to join through Discord."));
		OnJoinRequest.Broadcast(Item.User);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		// Someone else asks to join. This is separate from accepting an invitation (ACTIVITY_JOIN).
		if (auto* Messages = UEFMessageSubsystem::Get(this))
			Messages->PublishFrom(this, EDiscordSubsystemPrivate::JoinRequestReceived, FInstancedStruct());
#endif
		break;
	}
}

void UEDiscordSubsystem::Report(const FString& Problem)
{
	bReportedProblem = true;
	bool bKnown = false;
	ReportedProblems.Add(Problem, &bKnown);
	if (!bKnown)
	{
		UE_LOG(LogExtendedDiscord, Warning, TEXT("%s"), *Problem);
	}
}

// Activity

void UEDiscordSubsystem::SetActivity(const FEDiscordActivity& NewActivity)
{
	SetActivity(NewActivity, nullptr);
}

void UEDiscordSubsystem::SetActivity(const FEDiscordActivity& NewActivity, FOnResult OnDone)
{
	Activity = NewActivity;
	bCleared = false;
	SendActivity(MoveTemp(OnDone));
}

void UEDiscordSubsystem::SetActivityText(const FString& Details, const FString& ActivityState)
{
	Activity.Details = Details;
	Activity.State = ActivityState;
	bCleared = false;
	SendActivity();
}

void UEDiscordSubsystem::SetActivityImages(const FEDiscordImage& LargeImage, const FEDiscordImage& SmallImage)
{
	Activity.LargeImage = LargeImage;
	Activity.SmallImage = SmallImage;
	bCleared = false;
	SendActivity();
}

void UEDiscordSubsystem::SetActivityParty(const FEDiscordParty& Party)
{
	Activity.Party = Party;
	bCleared = false;
	SendActivity();
}

void UEDiscordSubsystem::RestartActivityTime()
{
	Activity.StartTimeUtc = FDateTime::UtcNow();
	Activity.EndTimeUtc = FDateTime();
	bCleared = false;
	SendActivity();
}

void UEDiscordSubsystem::ClearActivity()
{
	Activity = FEDiscordActivity();
	bCleared = true;
	SendActivity();
}

void UEDiscordSubsystem::SendActivity(FOnResult OnDone)
{
	if (!Worker.IsValid())
	{
		AnswerLater(MoveTemp(OnDone), FEFResult::Failure(EDiscordSubsystemPrivate::Source, EFResultCodes::NotAvailable,
			FString::Printf(TEXT("Discord is %s."), *DescribeOff())));
		return;
	}

	FString Json;
	if (!bCleared)
	{
		const UEDiscordSettings* Settings = UEDiscordSettings::Get();
		FEDiscordActivity Shown = Activity;
		if (Shown.LargeImage.Image.IsEmpty())
		{
			Shown.LargeImage.Image = Settings->DefaultImage;
			Shown.LargeImage.Text = Settings->DefaultImageText;
		}
		if (Settings->bShowPlayTime && Shown.StartTimeUtc.GetTicks() == 0 && Shown.EndTimeUtc.GetTicks() == 0)
		{
			Shown.StartTimeUtc = StartedUtc;
		}
		TArray<FString> Problems;
		Json = EDiscordProtocol::ActivityToJson(Shown, Problems);
		for (const FString& Problem : Problems)
		{
			Report(TEXT("Discord activity: ") + Problem);
		}
	}

	// A game may well set the same text every frame. FString's == would also ignore a change of case.
	if (!SentActivity.IsSet() || !SentActivity->Equals(Json, ESearchCase::CaseSensitive))
	{
		SentActivity = Json;
		++SentVersion;
		Worker->SetActivity(Json, SentVersion);
	}

	if (!OnDone)
	{
		return;
	}
	if (!IsConnected())
	{
		AnswerLater(MoveTemp(OnDone), EDiscordSubsystemPrivate::NotRunning());
	}
	else if (AnsweredVersion == SentVersion)
	{
		AnswerLater(MoveTemp(OnDone), LastAnswer);
	}
	else
	{
		PendingCalls.Add(FPendingCall{ SentVersion, FPlatformTime::Seconds() + CallTimeoutSeconds, MoveTemp(OnDone) });
	}
}

void UEDiscordSubsystem::AnswerCalls(int64 UpToVersion, const FEFResult& Result)
{
	// Later calls wait for later versions, so the answered ones are at the front. Each may make another call.
	while (PendingCalls.Num() > 0 && PendingCalls[0].Version <= UpToVersion)
	{
		const FPendingCall Call = MoveTemp(PendingCalls[0]);
		PendingCalls.RemoveAt(0);
		Call.OnDone(Result);
	}
}

void UEDiscordSubsystem::AnswerLater(FOnResult OnDone, const FEFResult& Result)
{
	if (OnDone)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([OnDone = MoveTemp(OnDone), Result](float)
		{
			OnDone(Result);
			return false;
		}));
	}
}

// Invites

void UEDiscordSubsystem::AnswerJoinRequest(const FEDiscordUser& Requester, bool bAccept)
{
	if (Worker.IsValid() && EDiscordProtocol::IsId(Requester.Id))
	{
		Worker->AnswerJoinRequest(Requester.Id, bAccept);
	}
}

bool UEDiscordSubsystem::TakePendingJoin(FString& OutJoinSecret)
{
	OutJoinSecret = MoveTemp(PendingJoin);
	PendingJoin.Reset();
	return !OutJoinSecret.IsEmpty();
}

bool UEDiscordSubsystem::RegisterLaunchCommand(int32 SteamAppId)
{
	const FString ApplicationId = EDiscordSubsystemPrivate::GetApplicationId();
	FString Problem = TEXT("the Application ID is not set");
	if (EDiscordProtocol::IsId(ApplicationId) && EDiscordLaunch::Register(ApplicationId, SteamAppId, Problem))
	{
		return true;
	}
	Report(FString::Printf(TEXT("Discord cannot start the game for an invite: %s"), *Problem));
	return false;
}
