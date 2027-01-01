// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Analytics/EPFAnalyticsSubsystem.h"
#include "Auth/EPFAuthSubsystem.h"
#include "EFFoundationVersion.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EPFMessagesSubsystem.h"
#include "Matchmaking/EPFMatchmakingSubsystem.h"
#endif
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFPlatformSettings.h"
#endif
#include "Leaderboards/EPFLeaderboardSubsystem.h"
#include "Tests/EPFTestAsyncListener.h"
#include "Http/EFHttpMock.h"
#include "Platform/EPFPlatformProvider.h"
#include "Serialization/JsonSerializer.h"
#include "Stats/EPFStatsSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "Tests/EPFSharedAuthTestScope.h"
#include "TimerManager.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEPFMessageRoutingTest,
	"UnrealExtendedPlayFab.Messages.Routing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEPFMessageRoutingTest::RunTest(const FString&)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	TGuardValue<bool> Enabled(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true);
#endif
	FEPFSharedAuthTestScope Title;
	Title.ConfigureTitle(TEXT("EPFTEST"), TEXT("https://epf.test"));
	FEFScopedHttpMock Mock;
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	auto* Inbox = Game.GetSubsystem<UEPFMessagesSubsystem>();
	auto* Matches = Game.GetSubsystem<UEPFMatchmakingSubsystem>();
	if (!Bus || !Inbox || !Matches) return false;
	Title.SignIn(Game, TEXT("ticket-A"), TEXT("A"), TEXT("token-A"), TEXT("entity-A"));
	// Hold provider requests locally to deliver duplicate and out-of-order responses deterministically.
	Inbox->RequestsThisSecond = Matches->RequestsThisSecond = UEPFSubsystem::MaxRequestsPerSecond;
	const auto Channel = FGameplayTag::RequestGameplayTag(TEXT("Extended.PlayFab.NewMessagesAvailable"));
	const auto* Contract = EFMessages::Find(Channel.GetTagName());
	TestTrue(TEXT("No inbox fields forwarded to analytics"), Contract && Contract->AnalyticsFields.IsEmpty());
	TArray<int32> Alerts;
	auto Listener = Bus->RegisterListener<FEPFNewMessagesAvailableMessage>(Channel,
		[&Alerts](FGameplayTag, const FEPFNewMessagesAvailableMessage& Notice) { Alerts.Add(Notice.UnreadCount); });
	FEFHttpResponse Response;
	Response.Result = EEFHttpResult::Success;
	Response.StatusCode = 200;
	const FString Unread = TEXT(R"({"code":200,"data":{"Data":{"msg_1":{"Value":"{\"subject\":\"private\",\"body\":\"content\",\"sender\":\"hidden\",\"timestamp\":\"1\",\"read\":false}"}}}})");
	Inbox->FetchMessages();
	Inbox->FetchMessages();
	if (!TestEqual(TEXT("Two simultaneous polls"), Inbox->PendingRequestQueue.Num(), 2)) return false;
	Response.Body = Unread;
	Inbox->HandleHttpResponse(Response, Inbox->PendingRequestQueue.Pop(), 0);
	Response.Body = TEXT(R"({"code":200,"data":{"Data":{}}})");
	Inbox->HandleHttpResponse(Response, Inbox->PendingRequestQueue.Pop(), 0);
	TestEqual(TEXT("Stale poll cannot clear the latest inbox"), Inbox->GetUnreadCount(), 1);
	Response.Body = Unread;
	Inbox->FetchMessages();
	if (Inbox->PendingRequestQueue.IsEmpty()) return false;
	Inbox->HandleHttpResponse(Response, Inbox->PendingRequestQueue.Pop(), 0);
	TestTrue(TEXT("One alert for repeated identical polls"), Alerts == TArray<int32>({1}));

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	int32 Found = 0;
	auto MatchListener = Bus->RegisterListener<FEFPlatformMatchFoundMessage>(EFPlatformMessages::MatchFound,
		[&Found](FGameplayTag, const FEFPlatformMatchFoundMessage& Notice)
		{
			if (Notice.Provider == TEXT("PlayFab")) ++Found;
		});
	const auto Reply = [Matches, &Response](const TCHAR* Ticket)
	{
		Matches->GetTicketStatus(TEXT("queue"), Ticket);
		if (Matches->PendingRequestQueue.IsEmpty()) return false;
		Response.Body = TEXT(R"({"code":200,"data":{"TicketId":"t1","Status":"Matched","MatchId":"private-match"}})");
		Matches->HandleHttpResponse(Response, Matches->PendingRequestQueue.Pop(), 0);
		return true;
	};
	if (!Reply(TEXT("wrong")) || !Reply(TEXT("t1")) || !Reply(TEXT("t1"))) return false;
	TestEqual(TEXT("Only one valid ticket produces an offer"), Found, 1);
#endif
	Title.SignIn(Game, TEXT("ticket-B"), TEXT("B"), TEXT("token-B"), TEXT("entity-B"));
	Response.Body = Unread;
	Inbox->FetchMessages();
	if (Inbox->PendingRequestQueue.IsEmpty()) return false;
	Inbox->HandleHttpResponse(Response, Inbox->PendingRequestQueue.Pop(), 0);
	Listener.Unregister();
	TestTrue(TEXT("Another account starts a new baseline"), Alerts == TArray<int32>({1, 1}));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
	if (!Reply(TEXT("t1"))) return false;
	MatchListener.Unregister();
	TestEqual(TEXT("Match suppression is account-local"), Found, 2);
#endif
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEPFSessionOwnershipTest,
	"UnrealExtendedPlayFab.Session.Ownership", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEPFSessionOwnershipTest::RunTest(const FString& Parameters)
{
	FEPFSharedAuthTestScope Title;
	Title.ConfigureTitle(TEXT("EPFTEST"), TEXT("https://epf.test"));
	FEFScopedHttpMock Mock;
	EFTest::FScopedGameInstance First;
	EFTest::FScopedGameInstance Second;
	UEPFAuthSubsystem* Auth = First.GetSubsystem<UEPFAuthSubsystem>();
	UEPFStatsSubsystem* Stats = First.GetSubsystem<UEPFStatsSubsystem>();
	UEPFPlatformProvider* Provider = First.GetSubsystem<UEPFPlatformProvider>();
	if (!TestNotNull(TEXT("auth"), Auth) || !TestNotNull(TEXT("stats"), Stats) ||
		!TestNotNull(TEXT("provider"), Provider) || !TestNotNull(TEXT("second auth"), Second.GetSubsystem<UEPFAuthSubsystem>()))
	{
		return false;
	}

	Title.SignIn(First, TEXT("ticket-A"), TEXT("A"), TEXT("token-A"), TEXT("entity-A"));
	Title.SignIn(Second, TEXT("ticket-B"), TEXT("B"), TEXT("token-B"), TEXT("entity-B"));
	TestEqual(TEXT("stats read only their own session"), Stats->GetPlayFabId(), FString(TEXT("A")));
	Title.SignOut(Second);
	TestTrue(TEXT("another game instance can log out independently"), Auth->IsLoggedIn());

	// Fill the current rate window without sending ten unrelated HTTP calls.
	Stats->RequestsThisSecond = UEPFSubsystem::MaxRequestsPerSecond;
	const TSharedRef<TArray<FEFResult>> Answers = MakeShared<TArray<FEFResult>>();
	Provider->SubmitScore(TEXT("Kills"), 1, [Answers](const FEFResult& Result) { Answers->Add(Result); });
	if (!TestEqual(TEXT("write is queued"), Stats->PendingRequestQueue.Num(), 1)) return false;
	TestFalse(TEXT("ambiguous stat writes cannot retry"), Stats->PendingRequestQueue[0].bCanRetryTransport);
	const uint64 OriginalGeneration = Stats->PendingRequestQueue[0].Generation;
	Title.SignIn(First, TEXT("ticket-B"), TEXT("B"), TEXT("token-B"), TEXT("entity-B"));
	Stats->ResetRateLimitCounter();
	if (TestEqual(TEXT("stale write settles once"), Answers->Num(), 1))
	{
		TestTrue(TEXT("stale write cancelled"), (*Answers)[0].IsCancelled());
	}
	TestEqual(TEXT("no write under B"), Mock->CountRequests(TEXT("/Statistic/UpdateStatistics")), 0);

	// Simulate the result of a lost reply deterministically. The request should
	// complete on this call rather than scheduling another additive write.
	Stats->RequestsThisSecond = UEPFSubsystem::MaxRequestsPerSecond;
	Provider->SubmitScore(TEXT("Kills"), 1, [Answers](const FEFResult& Result) { Answers->Add(Result); });
	if (!TestEqual(TEXT("second write queued"), Stats->PendingRequestQueue.Num(), 1)) return false;
	const auto TimedOut = Stats->PendingRequestQueue.Pop();
	FEFHttpResponse Timeout;
	Timeout.Result = EEFHttpResult::TimedOut;
	Stats->HandleHttpResponse(Timeout, TimedOut, 0);
	if (TestEqual(TEXT("lost reply is final"), Answers->Num(), 2))
	{
		TestFalse(TEXT("no success on timeout"), (*Answers)[1].IsSuccess());
		TestFalse(TEXT("a fresh write would get a new transaction ID"), (*Answers)[1].bRetryable);
	}
	Stats->UpdateStat(TEXT("Coins"), 2, TEXT("caller-receipt"));
	if (!TestEqual(TEXT("direct write queued"), Stats->PendingRequestQueue.Num(), 1)) return false;
	TestTrue(TEXT("caller ID preserved"), Stats->PendingRequestQueue.Pop().RequestBodyString.Contains(TEXT("caller-receipt")));
	Provider->SubmitScore(TEXT("Kills"), 2, [Answers](const FEFResult& Result) { Answers->Add(Result); });
	if (!TestEqual(TEXT("one delayed score"), Stats->PendingRequestQueue.Num(), 1)) return false;
	const int64 DelayedId = Stats->PendingRequestQueue[0].PlatformCall;
	if (!TestTrue(TEXT("call belongs to the provider"), Provider->OwnsCall(DelayedId))) return false;
	Provider->Calls.FindChecked(DelayedId).Deadline = 0.;
	Stats->ResetRateLimitCounter();
	TestEqual(TEXT("deadline blocks dispatch before timeout tick"), Mock->CountRequests(TEXT("/Statistic/UpdateStatistics")), 0);
	Provider->TimeOutCall(DelayedId);
	TestTrue(TEXT("the timeout answers once"), Answers->Num() == 3 && Answers->Last().IsTimedOut() && !Answers->Last().bRetryable);

	const uint64 Before = Stats->GetSessionGeneration();
	Title.SignIn(First, TEXT("ticket-B2"), TEXT("B"), TEXT("token-B2"), TEXT("entity-B"));
	TestEqual(TEXT("same-account token rotation preserves queued work"), Stats->GetSessionGeneration(), Before);
	Auth->LastLoginMethod = LM_CustomId;
	Auth->SavedCredential1 = TEXT("custom-B");
	Auth->StartSessionRefreshTimer();
	FTimerManager& Timers = First.Get()->GetTimerManager();
	TestTrue(TEXT("refresh scheduled"), Timers.TimerExists(Auth->SessionRefreshTimer));
	Auth->Logout();
	TestFalse(TEXT("logout stops refresh"), Timers.TimerExists(Auth->SessionRefreshTimer));
	TestFalse(TEXT("logout forgets reusable credentials"), Auth->CanReauthenticate());
	Title.SignIn(First, TEXT("ticket-A2"), TEXT("A"), TEXT("token-A2"), TEXT("entity-A"));
	TestTrue(TEXT("returning to A creates a new session"), OriginalGeneration != Stats->GetSessionGeneration());

	// An expired provider callback must not consume a subsequent provider request.
	TArray<FEPFCredentialsReady> Replies;
	Auth->SetCredentialProvider(FEPFCredentialProvider::CreateLambda(
		[&Replies](FEPFCredentialsReady Done) { Replies.Add(MoveTemp(Done)); }));
	Auth->TryAutoLogin();
	Auth->Logout();
	Auth->TryAutoLogin();
	if (!TestEqual(TEXT("new provider request after logout"), Replies.Num(), 2)) return false;
	const FEPFLoginCredentials Old{ LM_CustomId, TEXT("old"), FString() };
	Replies[0].ExecuteIfBound(true, Old);
	TestTrue(TEXT("new attempt still waiting"), Auth->bCredentialRequestInFlight);
	TestEqual(TEXT("no stale sign-in"), Mock->CountRequests(TEXT("/Client/LoginWithCustomID")), 0);
	Auth->Logout();
	Title.SignIn(First, TEXT("ticket-A3"), TEXT("A"), TEXT("token-A3"), TEXT("entity-A"));
	Auth->NotifySessionRejected();
	TestTrue(TEXT("refresh is waiting for credentials"), Auth->IsReauthenticating() && Auth->bCredentialRequestInFlight);
	const uint64 ReplacementAttempt = Auth->BeginLogin();
	Auth->OnReauthTimeout();
	TestFalse(TEXT("old rejection settled"), Auth->IsReauthenticating());
	TestTrue(TEXT("replacement still waiting"), Auth->bLoginInFlight);
	TestEqual(TEXT("old timeout cannot invalidate the replacement"), Auth->PlayFabSession->LoginAttempt, ReplacementAttempt);
	Auth->Logout();
	Auth->ClearCredentialProvider();

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const auto Sessions = MakeShared<TArray<FEPFSessionChangedMessage>>();
	auto* Messages = First.GetSubsystem<UEFMessageSubsystem>();
	if (!Messages) return false;
	Messages->RegisterListener<FEPFSessionChangedMessage>(FGameplayTag::RequestGameplayTag(TEXT("Extended.PlayFab.SessionChanged")),
		[Sessions](FGameplayTag, const FEPFSessionChangedMessage& Change) { Sessions->Add(Change); });
	const auto Login = [Auth](const TCHAR* Player, const TCHAR* Ticket)
	{
		auto Response = MakeShared<FJsonObject>();
		Response->SetStringField(TEXT("SessionTicket"), Ticket);
		Response->SetStringField(TEXT("PlayFabId"), Player);
		Response->SetBoolField(TEXT("NewlyCreated"), false);
		const uint64 Attempt = Auth->BeginLogin();
		Auth->HandleLoginResponse(FEPFResult::Success(), Response, FEPFLoginCredentials{}, Attempt);
	};
	Login(TEXT("A"), TEXT("first"));
	Login(TEXT("A"), TEXT("rotated"));
	Login(TEXT("B"), TEXT("replacement"));
	Auth->Logout();
	Auth->Logout();
	if (TestEqual(TEXT("Login, replacement, logout without token refresh or duplicate logout"), Sessions->Num(), 3))
	{
		TestTrue(TEXT("One initial login"), (*Sessions)[0].bAuthenticated && !(*Sessions)[0].bReplacedAccount);
		TestTrue(TEXT("Direct switch"), (*Sessions)[1].bAuthenticated && (*Sessions)[1].bReplacedAccount);
		TestFalse(TEXT("Signed out"), (*Sessions)[2].bAuthenticated);
	}
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEPFLateSessionResponseTest,
	"UnrealExtendedPlayFab.Session.LateResponses", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEPFLateSessionResponseTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		FEPFSharedAuthTestScope Title;
		FEFScopedHttpMock Mock;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		int32 Calls = 0;
		FEFResult Result;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Title.ConfigureTitle(TEXT("EPFTEST"), TEXT("https://epf.test"));
	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	State->Title.SignIn(*State->Game, TEXT("ticket-A"), TEXT("A"), TEXT("token-A"), TEXT("entity-A"));
	State->Mock->AddResponse(EEFHttpVerb::Post, TEXT("/Client/LoginWithCustomID"), 200,
		TEXT(R"({"code":200,"data":{"SessionTicket":"new","PlayFabId":"A","NewlyCreated":false}})"));
	State->Mock->AddResponse(EEFHttpVerb::Post, TEXT("/Statistic/GetStatistics"), 200,
		TEXT(R"({"code":200,"data":{"Statistics":{"Coins":{"Scores":["42"]}}}})"));

	UEPFAuthSubsystem* Auth = State->Game->GetSubsystem<UEPFAuthSubsystem>();
	UEPFPlatformProvider* Provider = State->Game->GetSubsystem<UEPFPlatformProvider>();
	if (!TestNotNull(TEXT("auth"), Auth) || !TestNotNull(TEXT("provider"), Provider)) return false;
	Auth->LoginWithCustomId(TEXT("custom-A"));
	Provider->QueryStats({ TEXT("Coins") }, [State](const FEFResult& Result, const TArray<FEFStatValue>&)
	{
		++State->Calls;
		State->Result = Result;
	});
	Auth->Logout();

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("old stats callback"), [State]() { return State->Calls > 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestEqual(TEXT("one cancellation"), State->Calls, 1);
		TestTrue(TEXT("late success becomes cancellation"), State->Result.IsCancelled());
		TestFalse(TEXT("late login cannot revive a session"), State->Game->GetSubsystem<UEPFAuthSubsystem>()->IsLoggedIn());
		TestFalse(TEXT("stale values never reach the cache"), State->Game->GetSubsystem<UEPFStatsSubsystem>()->HasStat(TEXT("Coins")));
		State->Game.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEPFStatReplayTest,
	"UnrealExtendedPlayFab.Session.StatReplay", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEPFStatReplayTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		FEPFSharedAuthTestScope Title;
		FEFScopedHttpMock Mock;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		int32 Calls = 0;
		FEFResult Result;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Title.ConfigureTitle(TEXT("EPFTEST"), TEXT("https://epf.test"));
	GetMutableDefault<UEPFSettings>()->bReauthenticateOnSessionRejected = true;
	State->Game = MakeShared<EFTest::FScopedGameInstance>();
	State->Title.SignIn(*State->Game, TEXT("ticket-A"), TEXT("A"), TEXT("token-A"), TEXT("entity-A"));
	State->Mock->AddResponse(EEFHttpVerb::Post, TEXT("/Statistic/UpdateStatistics"), 200,
		TEXT(R"({"code":401,"error":"InvalidEntityToken"})"), {}, true);
	State->Mock->AddResponse(EEFHttpVerb::Post, TEXT("/Client/LoginWithCustomID"), 200,
		TEXT(R"({"code":200,"data":{"SessionTicket":"new","PlayFabId":"A","NewlyCreated":false,"EntityToken":{"EntityToken":"new-token","Entity":{"Id":"entity-A","Type":"title_player_account"}}}})"));
	State->Mock->AddResponse(EEFHttpVerb::Post, TEXT("/Statistic/UpdateStatistics"), 200, TEXT(R"({"code":200,"data":{}})"));

	UEPFAuthSubsystem* Auth = State->Game->GetSubsystem<UEPFAuthSubsystem>();
	UEPFPlatformProvider* Provider = State->Game->GetSubsystem<UEPFPlatformProvider>();
	if (!TestNotNull(TEXT("auth"), Auth) || !TestNotNull(TEXT("provider"), Provider)) return false;
	Auth->SetCredentialProvider(FEPFCredentialProvider::CreateLambda([](FEPFCredentialsReady Reply)
	{
		const FEPFLoginCredentials Fresh{ LM_CustomId, TEXT("custom-A"), FString() };
		Reply.ExecuteIfBound(true, Fresh);
	}));
	FEFStatUpdate Increment;
	Increment.Id = FName(TEXT("Coins"));
	Increment.ProviderId = TEXT("Coins");
	Increment.Mode = EEFStatUpdateMode::Increment;
	Increment.Value = 1;
	Provider->UpdateStats({ Increment }, [State](const FEFResult& Result) { ++State->Calls; State->Result = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("reauth replay"), [State]() { return State->Calls > 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestEqual(TEXT("one completion"), State->Calls, 1);
		TestTrue(TEXT("refresh and replay succeeded"), State->Result.IsSuccess());
		const auto Writes = State->Mock->GetRequests().FilterByPredicate([](const FEFHttpMockRecordedRequest& Record)
		{
			return Record.Url.Contains(TEXT("/Statistic/UpdateStatistics"));
		});
		if (TestEqual(TEXT("one explicit rejection then one replay"), Writes.Num(), 2))
		{
			TSharedPtr<FJsonObject> Parsed;
			FString TransactionId;
			TestTrue(TEXT("nonempty transaction ID"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Writes[0].Body), Parsed)
				&& Parsed.IsValid() && Parsed->TryGetStringField(TEXT("TransactionId"), TransactionId) && !TransactionId.IsEmpty());
			TestEqual(TEXT("replay preserves the logical transaction"), Writes[0].Body, Writes[1].Body);
			TestEqual(TEXT("replay uses the fresh entity token"), Writes[1].Headers.FindRef(TEXT("X-EntityToken")), FString(TEXT("new-token")));
		}
		State->Game.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEPFAccountCacheTest,
	"UnrealExtendedPlayFab.Session.AccountCaches", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEPFAccountCacheTest::RunTest(const FString& Parameters)
{
	FEPFSharedAuthTestScope Title;
	Title.ConfigureTitle(TEXT("EPFTEST"), TEXT("https://epf.test"));
	FEFScopedHttpMock Mock;
	EFTest::FScopedGameInstance Game;
	UEPFStatsSubsystem* Stats = Game.GetSubsystem<UEPFStatsSubsystem>();
	UEPFLeaderboardSubsystem* Board = Game.GetSubsystem<UEPFLeaderboardSubsystem>();
	UEPFAnalyticsSubsystem* Events = Game.GetSubsystem<UEPFAnalyticsSubsystem>();
	if (!TestNotNull(TEXT("stats"), Stats) || !TestNotNull(TEXT("board"), Board) || !TestNotNull(TEXT("events"), Events))
	{
		return false;
	}
	const TStrongObjectPtr<UEPFTestAsyncListener> Pins(NewObject<UEPFTestAsyncListener>());
	Stats->OnStatsReceived.AddDynamic(Pins.Get(), &UEPFTestAsyncListener::HandleStats);
	Board->OnLeaderboardReceived.AddDynamic(Pins.Get(), &UEPFTestAsyncListener::HandleBoard);
	TestTrue(TEXT("anonymous events have no disk queue"), Events->GetQueueFilePath().IsEmpty());
	{
		TGuardValue<bool> Levels(GetMutableDefault<UEPFSettings>()->AutoAnalyticsConfig.bTrackLevelChange, true);
		EFTest::FScopedGameInstance Other;
		const auto* OtherContext = GEngine->GetWorldContextFromWorld(Other.GetWorld());
		const auto* OwnContext = GEngine->GetWorldContextFromWorld(Game.GetWorld());
		if (!TestNotNull(TEXT("Other context"), OtherContext) || !TestNotNull(TEXT("Own context"), OwnContext)) return false;
		Events->OnPreLoadMap(*OtherContext, TEXT("/Game/Other"));
		Events->OnPostLoadMap(Other.GetWorld());
		TestEqual(TEXT("No travel telemetry from another game instance"), Events->GetOfflineQueueCount(), 0);
		Events->OnPreLoadMap(*OwnContext, TEXT("/Game/Own?private-option"));
		if (!TestEqual(TEXT("One local travel event"), Events->GetOfflineQueueCount(), 1)) return false;
		TestEqual(TEXT("Travel options stay local"), Events->OfflineQueue[0].Body.FindRef(TEXT("MapName")), FString(TEXT("/Game/Own")));
	}
	Events->DispatchOrQueue(TEXT("startup"), {});
	Title.SignIn(Game, TEXT("ticket-A"), TEXT("A"), TEXT("token-A"), TEXT("entity-A"));
	const FString FirstQueue = Events->GetQueueFilePath();
	TestFalse(TEXT("signed-in player has a queue path"), FirstQueue.IsEmpty());
	TestTrue(TEXT("first login retains this instance's startup event"), Events->GetOfflineQueueCount() > 0);

	// Hold A's second requests while B fills both caches, then deliver A's replies last.
	Stats->RequestsThisSecond = Board->RequestsThisSecond = UEPFSubsystem::MaxRequestsPerSecond;
	FEFHttpResponse StatReply;
	StatReply.Result = EEFHttpResult::Success;
	StatReply.StatusCode = 200;
	StatReply.Body = TEXT(R"({"code":200,"data":{"Statistics":{"Coins":{"Scores":["42"]}}}})");
	FEFHttpResponse BoardReply;
	BoardReply.Result = EEFHttpResult::Success;
	BoardReply.StatusCode = 200;
	BoardReply.Body = TEXT(R"({"code":200,"data":{"Rankings":[{"Rank":5,"Entity":{"Id":"entity-A"}}]}})");
	Stats->GetAllStats();
	Board->GetFriendsLeaderboard(TEXT("Coins"));
	if (!TestEqual(TEXT("stat queued"), Stats->PendingRequestQueue.Num(), 1) ||
		!TestEqual(TEXT("board queued"), Board->PendingRequestQueue.Num(), 1)) return false;
	Stats->HandleHttpResponse(StatReply, Stats->PendingRequestQueue.Pop(), 0);
	Board->HandleHttpResponse(BoardReply, Board->PendingRequestQueue.Pop(), 0);
	TestEqual(TEXT("A stats"), Stats->GetCachedStatValue(TEXT("Coins")), 42);
	TestEqual(TEXT("A rank"), Board->GetLocalPlayerPosition(), 5);
	Stats->GetAllStats();
	Board->GetFriendsLeaderboard(TEXT("Coins"));
	const auto OldStats = Stats->PendingRequestQueue.Pop();
	const auto OldBoard = Board->PendingRequestQueue.Pop();

	Title.SignIn(Game, TEXT("ticket-B"), TEXT("B"), TEXT("token-B"), TEXT("entity-B"));
	TestTrue(TEXT("different queue for B"), FirstQueue != Events->GetQueueFilePath());
	TestTrue(TEXT("B cannot read A stats"), Stats->GetCachedStats().IsEmpty());
	TestTrue(TEXT("B cannot read A friends"), Board->GetCachedEntries().IsEmpty());
	TestEqual(TEXT("no previous entry count"), Board->GetEntryCount(), 0);
	TestEqual(TEXT("no previous rank"), Board->GetLocalPlayerPosition(), -1);

	Stats->GetAllStats();
	Board->GetFriendsLeaderboard(TEXT("Coins"));
	StatReply.Body = TEXT(R"({"code":200,"data":{"Statistics":{"Coins":{"Scores":["7"]}}}})");
	BoardReply.Body = TEXT(R"({"code":200,"data":{"Rankings":[{"Rank":3,"Entity":{"Id":"entity-B"}}]}})");
	Stats->HandleHttpResponse(StatReply, Stats->PendingRequestQueue.Pop(), 0);
	Board->HandleHttpResponse(BoardReply, Board->PendingRequestQueue.Pop(), 0);
	Stats->HandleHttpResponse(StatReply, OldStats, 0);
	Board->HandleHttpResponse(BoardReply, OldBoard, 0);
	TestEqual(TEXT("cancelled A stats contain no B values"), Pins->CancelledStats, 0);
	TestEqual(TEXT("cancelled A board contains no B entries"), Pins->CancelledEntries, 0);
	TestEqual(TEXT("B stats preserved"), Stats->GetCachedStatValue(TEXT("Coins")), 7);
	TestEqual(TEXT("B rank preserved"), Board->GetLocalPlayerPosition(), 3);
	Title.SignOut(Game);
	Events->DispatchOrQueue(TEXT("signed_out"), {});
	TestEqual(TEXT("signed-out events do not transfer to a new account"), Events->GetOfflineQueueCount(), 0);
	TestTrue(TEXT("logout clears the board"), Board->GetCachedEntries().IsEmpty());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
