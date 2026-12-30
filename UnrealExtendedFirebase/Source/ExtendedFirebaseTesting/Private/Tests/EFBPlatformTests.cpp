// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "EFBAppSubsystem.h"
#include "EFBAuthSubsystem.h"
#include "EFBCodecs.h"
#include "EFBPlatformProvider.h"
#include "EFBSettings.h"
#include "EFBTestHarness.h"
#include "Http/EFHttpMock.h"
#include "Platform/EFPlatformSettings.h"
#include "Platform/EFPlatformSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace EFBPlatformTestPrivate
{
	struct FScopedPlatformSettings
	{
		bool bOrigEnableProvider = false;
		bool bOrigCloud = false;
		bool bOrigStats = false;
		bool bOrigBoards = false;
		bool bOrigAch = false;
		bool bOrigPresence = false;
		bool bOrigPersistSession = true;
		EEFBLeaderboardWritePath OrigBoardWritePath = EEFBLeaderboardWritePath::Callable;
		EEFBLeaderboardWritePath OrigStatsWritePath = EEFBLeaderboardWritePath::Direct;
		float OrigHeartbeat = 60.f;
		float OrigTimeout = 30.f;
		TMap<FString, FEFBLeaderboardBoardConfig> OrigBoards;
		bool bOrigLocalFallback = true;

		FScopedPlatformSettings()
		{
			if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
			{
				bOrigEnableProvider = S->bEnablePlatformProvider;
				bOrigCloud = S->bEnableCloudStorageFeature;
				bOrigStats = S->bEnableStatsFeature;
				bOrigBoards = S->bEnableLeaderboardsFeature;
				bOrigAch = S->bEnableAchievementsFeature;
				bOrigPresence = S->bEnablePresenceFeature;
				bOrigPersistSession = S->bPersistRestSession;
				S->bPersistRestSession = false;
				OrigBoardWritePath = S->LeaderboardWritePath;
				OrigStatsWritePath = S->StatsWritePath;
				OrigHeartbeat = S->PresenceHeartbeatSeconds;
				OrigTimeout = S->PlatformCallTimeoutSeconds;
				OrigBoards = S->LeaderboardBoards;
			}
			if (UEFPlatformSettings* PS = GetMutableDefault<UEFPlatformSettings>())
			{
				bOrigLocalFallback = PS->bLocalFallbackInEditor;
			}
		}

		void EnableAll(EEFBLeaderboardWritePath BoardPath = EEFBLeaderboardWritePath::Direct, EEFBLeaderboardWritePath StatsPath = EEFBLeaderboardWritePath::Direct)
		{
			if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
			{
				S->bEnablePlatformProvider = true;
				S->bEnableCloudStorageFeature = true;
				S->bEnableStatsFeature = true;
				S->bEnableLeaderboardsFeature = true;
				S->bEnableAchievementsFeature = true;
				S->bEnablePresenceFeature = true;
				S->LeaderboardWritePath = BoardPath;
				S->StatsWritePath = StatsPath;
			}
			if (UEFPlatformSettings* PS = GetMutableDefault<UEFPlatformSettings>())
			{
				PS->bLocalFallbackInEditor = false;
			}
		}

		~FScopedPlatformSettings()
		{
			if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
			{
				S->bEnablePlatformProvider = bOrigEnableProvider;
				S->bEnableCloudStorageFeature = bOrigCloud;
				S->bEnableStatsFeature = bOrigStats;
				S->bEnableLeaderboardsFeature = bOrigBoards;
				S->bEnableAchievementsFeature = bOrigAch;
				S->bEnablePresenceFeature = bOrigPresence;
				S->bPersistRestSession = bOrigPersistSession;
				S->LeaderboardWritePath = OrigBoardWritePath;
				S->StatsWritePath = OrigStatsWritePath;
				S->PresenceHeartbeatSeconds = OrigHeartbeat;
				S->PlatformCallTimeoutSeconds = OrigTimeout;
				S->LeaderboardBoards = OrigBoards;
			}
			if (UEFPlatformSettings* PS = GetMutableDefault<UEFPlatformSettings>())
			{
				PS->bLocalFallbackInEditor = bOrigLocalFallback;
			}
		}
	};

	static void SignInMockUser(FEFBTestGameInstance& Env, FEFScopedHttpMock& Mock, const FString& Uid = TEXT("uid_plat_1"), const FString& DisplayName = TEXT("HeroPlayer"))
	{
		if (UEFBAuthSubsystem* Auth = Env.Get<UEFBAuthSubsystem>())
		{
			if (Auth->IsSignedIn())
			{
				Auth->SignOut();
				Env.PumpTicks(4);
			}
		}
		const FString SignUpBody = FString::Printf(
			TEXT("{\"idToken\":\"mock-id-tok\",\"refreshToken\":\"mock-ref-tok\",\"expiresIn\":\"3600\",\"localId\":\"%s\"}"),
			*Uid);
		const FString LookupBody = FString::Printf(
			TEXT("{\"users\":[{\"localId\":\"%s\",\"displayName\":\"%s\"}]}"),
			*Uid, *DisplayName);

		Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:signUp"), 200, SignUpBody, {}, true);
		Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:lookup"), 200, LookupBody, {}, true);

		bool bDone = false;
		Env.Get<UEFBAuthSubsystem>()->SignInAnonymously([&bDone](const FEFBError&, const FEFBUser&) { bDone = true; });
		Env.PumpTicks(8);

		// Also update displayName locally if needed via ReloadUser
		if (bDone)
		{
			bool bReloaded = false;
			Env.Get<UEFBAuthSubsystem>()->ReloadUser([&bReloaded](const FEFBError&, const FEFBUser&) { bReloaded = true; });
			Env.PumpTicks(8);
		}
	}

	static FString MakeFirestoreEntryDocJson(const FString& BoardId, const FString& Uid, const FString& Name, int64 Score, const FString& UpdatedAtRfc)
	{
		return FString::Printf(
			TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/leaderboards/%s/entries/%s\","
			     "\"fields\":{\"uid\":{\"stringValue\":\"%s\"},\"displayName\":{\"stringValue\":\"%s\"},"
			     "\"score\":{\"integerValue\":\"%lld\"},\"updatedAt\":{\"timestampValue\":\"%s\"}},"
			     "\"updateTime\":\"%s\"}"),
			*BoardId, *Uid, *Uid, *Name, Score, *UpdatedAtRfc, *UpdatedAtRfc);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformGatingTest,
	"UnrealExtendedFirebase.Platform.GatingAndProviderOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformGatingTest::RunTest(const FString&)
{
	EFBPlatformTestPrivate::FScopedPlatformSettings ScopedSettings;
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;

	UEFPlatformSubsystem* Platform = Env.Get<UEFPlatformSubsystem>();
	UEFBPlatformProvider* Provider = Env.Get<UEFBPlatformProvider>();
	TestNotNull(TEXT("Platform subsystem exists"), Platform);
	TestNotNull(TEXT("Firebase platform provider registered"), Provider);
	if (!Platform || !Provider) return false;

	// Disabled by default -> SupportsFeature false, Local takes over
	if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
	{
		S->bEnablePlatformProvider = false;
	}
	TestFalse(TEXT("SupportsFeature false when provider disabled"), Provider->SupportsFeature(EEFPlatformFeature::Stats));
	TestEqual(TEXT("Local serves feature when Firebase disabled"), Platform->GetProviderName(EEFPlatformFeature::Stats), FName(TEXT("Local")));

	// Enable provider + features, signed out -> SupportsFeature true, IsFeatureAvailable false
	ScopedSettings.EnableAll();
	TestTrue(TEXT("SupportsFeature true when enabled"), Provider->SupportsFeature(EEFPlatformFeature::Stats));
	TestFalse(TEXT("IsFeatureAvailable false before sign-in"), Provider->IsFeatureAvailable(EEFPlatformFeature::Stats));
	TestFalse(TEXT("GetLocalUser not signed in"), Provider->GetLocalUser().bSignedIn);
	TestEqual(TEXT("Local does NOT take over when Firebase supports feature"), Platform->GetProviderName(EEFPlatformFeature::Stats), NAME_None);

	// Queue a stat write while unsigned -> held by UEFPlatformSubsystem
	bool bQueuedDone = false;
	FEFResult QueuedRes;
	Platform->UpdateStat(TEXT("kills"), 5, EEFStatUpdateMode::Set, [&](const FEFResult& R) { bQueuedDone = true; QueuedRes = R; });
	TestEqual(TEXT("Write queued while Firebase unavailable"), Platform->GetQueuedWriteCount(), 1);
	TestFalse(TEXT("Queued write not yet delivered"), bQueuedDone);

	// Sign in -> Firebase becomes active provider (before Local in Foundation 1.4 default ProviderOrder!) and flushes queue
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":commit"), 200, TEXT("{\"writeResults\":[{}]}"), {}, true);
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("uid_gate"), TEXT("GateHero"));
	Env.PumpTicks(10);

	TestTrue(TEXT("IsFeatureAvailable true after sign-in"), Provider->IsFeatureAvailable(EEFPlatformFeature::Stats));
	TestEqual(TEXT("Firebase beats Local in default ProviderOrder"), Platform->GetProviderName(EEFPlatformFeature::Stats), FName(TEXT("Firebase")));
	TestTrue(TEXT("GetLocalUser signed in"), Provider->GetLocalUser().bSignedIn);
	TestEqual(TEXT("GetLocalUser Provider"), Provider->GetLocalUser().Provider, FName(TEXT("Firebase")));
	TestEqual(TEXT("GetLocalUser UserId"), Provider->GetLocalUser().UserId, TEXT("uid_gate"));
	TestEqual(TEXT("GetLocalUser DisplayName"), Provider->GetLocalUser().DisplayName, TEXT("GateHero"));
	TestTrue(TEXT("Queued stat write flushed after sign-in"), bQueuedDone && QueuedRes.IsSuccess());

	// Sign-out cancels queued writes owned by this Firebase user.
	Env.Get<UEFBAppSubsystem>()->SetStateForTesting(EEFServiceState::Starting);
	bool bDiscardedDone = false;
	FEFResult DiscardedRes;
	Platform->UpdateStat(TEXT("deaths"), 1, EEFStatUpdateMode::Set, [&](const FEFResult& R) { bDiscardedDone = true; DiscardedRes = R; });
	TestEqual(TEXT("Second write queued while Starting"), Platform->GetQueuedWriteCount(), 1);

	Env.Get<UEFBAuthSubsystem>()->SignOut();
	Env.PumpTicks(10);
	TestEqual(TEXT("SignOut discarded previous user's queued writes"), Platform->GetQueuedWriteCount(), 0);
	TestTrue(TEXT("Discarded write answered with Cancelled"), bDiscardedDone && DiscardedRes.HasCode(EFResultCodes::Cancelled));

	// Missing bucket / database URL gates CloudStorage / Presence cleanly
	FEFBAppOptions PartialOpts;
	PartialOpts.ProjectId = TEXT("demo-efb-test");
	PartialOpts.ApiKey = TEXT("AIzaTest");
	Env.Get<UEFBAppSubsystem>()->ConfigureForTesting(PartialOpts, nullptr, EEFBActiveBackend::Rest);
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("uid_partial"), TEXT("Partial"));
	TestTrue(TEXT("Firestore stats available without bucket/db"), Provider->IsFeatureAvailable(EEFPlatformFeature::Stats));
	TestFalse(TEXT("CloudStorage unavailable without StorageBucket"), Provider->IsFeatureAvailable(EEFPlatformFeature::CloudStorage));
	TestFalse(TEXT("Presence unavailable without DatabaseUrl"), Provider->IsFeatureAvailable(EEFPlatformFeature::Presence));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformCloudStorageTest,
	"UnrealExtendedFirebase.Platform.CloudStorage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformCloudStorageTest::RunTest(const FString&)
{
	EFBPlatformTestPrivate::FScopedPlatformSettings ScopedSettings;
	ScopedSettings.EnableAll();

	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("uid_cloud"), TEXT("CloudUser"));

	UEFPlatformSubsystem* Platform = Env.Get<UEFPlatformSubsystem>();
	TestEqual(TEXT("Firebase serves CloudStorage"), Platform->GetProviderName(EEFPlatformFeature::CloudStorage), FName(TEXT("Firebase")));

	// WriteCloudFile -> Storage PutBytes under cloudFiles/uid_cloud/slot1.sav
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("/o"), 200, TEXT("{\"name\":\"cloudFiles/uid_cloud/slot1.sav\",\"size\":\"4\",\"updated\":\"2026-12-10T10:00:00Z\"}"), {}, true);
	bool bWriteDone = false;
	FEFResult WriteRes;
	const TArray<uint8> Payload = { 0x53, 0x41, 0x56, 0x31 };
	Platform->WriteCloudFile(TEXT("slot1.sav"), Payload, [&](const FEFResult& R) { bWriteDone = true; WriteRes = R; });
	Env.PumpTicks(10);
	TestTrue(TEXT("WriteCloudFile succeeded"), bWriteDone && WriteRes.IsSuccess());

	// ReadCloudFile -> success
	Mock->AddBinaryResponse(EEFHttpVerb::Get, TEXT("cloudFiles%2Fuid_cloud%2Fslot1%2Esav"), 200, Payload, TEXT("application/octet-stream"), true);
	bool bReadDone = false;
	FEFResult ReadRes;
	TArray<uint8> ReadBytes;
	Platform->ReadCloudFile(TEXT("slot1.sav"), [&](const FEFResult& R, const TArray<uint8>& Bytes) { bReadDone = true; ReadRes = R; ReadBytes = Bytes; });
	Env.PumpTicks(10);
	TestTrue(TEXT("ReadCloudFile succeeded"), bReadDone && ReadRes.IsSuccess());
	TestEqual(TEXT("ReadCloudFile bytes match"), ReadBytes, Payload);

	// ReadCloudFile missing -> EFPlatformResultCodes::NotFound
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("missing%2Esav"), 404, TEXT("{\"error\":{\"code\":404,\"message\":\"Not Found\"}}"), {}, true);
	bool bMissingDone = false;
	FEFResult MissingRes;
	Platform->ReadCloudFile(TEXT("missing.sav"), [&](const FEFResult& R, const TArray<uint8>&) { bMissingDone = true; MissingRes = R; });
	Env.PumpTicks(10);
	TestTrue(TEXT("ReadCloudFile missing maps to NotFound"), bMissingDone && MissingRes.HasCode(EFPlatformResultCodes::NotFound));

	// ListCloudFiles -> includes metadata & strips prefix
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("prefix=cloudFiles"), 200,
		TEXT("{\"items\":[{\"name\":\"cloudFiles/uid_cloud/slot1.sav\",\"bucket\":\"demo-efb-test.firebasestorage.app\"}]}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("cloudFiles%2Fuid_cloud%2Fslot1%2Esav"), 200,
		TEXT("{\"name\":\"cloudFiles/uid_cloud/slot1.sav\",\"size\":\"4\",\"updated\":\"2026-12-10T10:00:00Z\"}"), {}, true);
	bool bListDone = false;
	FEFResult ListRes;
	TArray<FEFCloudFileInfo> Files;
	Platform->ListCloudFiles([&](const FEFResult& R, const TArray<FEFCloudFileInfo>& InFiles) { bListDone = true; ListRes = R; Files = InFiles; });
	Env.PumpTicks(12);
	TestTrue(TEXT("ListCloudFiles succeeded"), bListDone && ListRes.IsSuccess());
	TestEqual(TEXT("ListCloudFiles count"), Files.Num(), 1);
	if (Files.Num() == 1)
	{
		TestEqual(TEXT("ListCloudFiles stripped prefix"), Files[0].Name, TEXT("slot1.sav"));
		TestEqual(TEXT("ListCloudFiles SizeBytes"), Files[0].SizeBytes, int64(4));
	}

	// DeleteCloudFile on missing object (404) still succeeds per foundation contract
	Mock->AddResponse(EEFHttpVerb::Delete, TEXT("gone%2Esav"), 404, TEXT("{\"error\":{\"code\":404}}"), {}, true);
	bool bDelDone = false;
	FEFResult DelRes;
	Platform->DeleteCloudFile(TEXT("gone.sav"), [&](const FEFResult& R) { bDelDone = true; DelRes = R; });
	Env.PumpTicks(10);
	TestTrue(TEXT("DeleteCloudFile succeeds on missing file"), bDelDone && DelRes.IsSuccess());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformRepeatedStatsTest,
	"UnrealExtendedFirebase.Platform.RepeatedStats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformRepeatedStatsTest::RunTest(const FString&)
{
	EFBPlatformTestPrivate::FScopedPlatformSettings Settings;
	Settings.EnableAll();
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock);
	UEFBPlatformProvider* Provider = Env.Get<UEFBPlatformProvider>();
	if (!TestNotNull(TEXT("Firebase provider"), Provider)) return false;

	using Mode = EEFStatUpdateMode;
	auto Stat = [](const TCHAR* Key, Mode Operation, int64 Value)
	{
		FEFStatUpdate Update;
		Update.ProviderId = Key;
		Update.Mode = Operation;
		Update.Value = Value;
		return Update;
	};
	const TArray<FEFStatUpdate> Updates = {
		Stat(TEXT("player.xp"), Mode::Increment, 10), Stat(TEXT("level"), Mode::Set, 50), Stat(TEXT("coins"), Mode::Increment, 5),
		Stat(TEXT("player.xp"), Mode::Increment, 20), Stat(TEXT("level"), Mode::Increment, 5), Stat(TEXT("coins"), Mode::Set, 50)
	};
	auto Submit = [&](const TArray<FEFStatUpdate>& Batch, bool bExpectSuccess)
	{
		const TSharedRef<TArray<FEFResult>> Results = MakeShared<TArray<FEFResult>>();
		Provider->UpdateStats(Batch, [Results](const FEFResult& Result) { Results->Add(Result); });
		Env.PumpTicks(10);
		TestTrue(TEXT("One expected update result"), Results->Num() == 1 && (bExpectSuccess
			? (*Results)[0].IsSuccess() : (*Results)[0].HasCode(EFBResultCodes::InvalidArgument)));
	};
	auto Body = [&](const TCHAR* Url)
	{
		const FEFHttpMockRecordedRequest* Request = Mock->GetRequests().FindByPredicate(
			[Url](const FEFHttpMockRecordedRequest& R) { return R.Url.Contains(Url); });
		FEFBValue Root;
		TestTrue(TEXT("One JSON request"), Mock->CountRequests(Url) == 1 && Request
			&& EFBCodecs::DatabaseJsonStringToValue(Request->Body, Root));
		return Root;
	};

	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":commit"), 200, TEXT("{\"writeResults\":[{}]}"), {}, true);
	Submit(Updates, true);
	Submit({Stat(TEXT("level"), Mode::Set, MAX_int64), Stat(TEXT("level"), Mode::Increment, 1)}, false);
	Submit({Stat(TEXT("level"), Mode::Increment, MIN_int64), Stat(TEXT("level"), Mode::Increment, -1)}, false);
	const FEFBValue Writes = Body(TEXT(":commit")).AsMap().FindRef(TEXT("writes"));
	if (!TestEqual(TEXT("One direct write"), Writes.AsArray().Num(), 1)) return false;
	const auto& Write = Writes.AsArray()[0].AsMap();
	const FEFBValue Fields = Write.FindRef(TEXT("update")).AsMap().FindRef(TEXT("fields"));
	TestEqual(TEXT("Direct set then increment"), Fields.AsMap().FindRef(TEXT("level")).AsMap().FindRef(TEXT("integerValue")).AsString(), TEXT("55"));
	TestEqual(TEXT("Direct increment then set"), Fields.AsMap().FindRef(TEXT("coins")).AsMap().FindRef(TEXT("integerValue")).AsString(), TEXT("50"));
	const FEFBValue Transforms = Write.FindRef(TEXT("updateTransforms"));
	if (!TestEqual(TEXT("One increment transform"), Transforms.AsArray().Num(), 1)) return false;
	const auto& Transform = Transforms.AsArray()[0].AsMap();
	TestEqual(TEXT("Literal field name"), Transform.FindRef(TEXT("fieldPath")).AsString(), TEXT("`player.xp`"));
	TestEqual(TEXT("Direct increments combine"), Transform.FindRef(TEXT("increment")).AsMap().FindRef(TEXT("integerValue")).AsString(), TEXT("30"));

	GetMutableDefault<UEFBSettings>()->StatsWritePath = EEFBLeaderboardWritePath::Callable;
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("updatePlayerStats"), 200, TEXT("{\"result\":{\"updated\":3}}"), {}, true);
	Submit(Updates, true);
	Submit({Stat(TEXT("level"), Mode::Set, 9007199254740991LL), Stat(TEXT("level"), Mode::Increment, 1)}, false);
	const FEFBValue Payload = Body(TEXT("updatePlayerStats")).AsMap().FindRef(TEXT("data"));
	FGuid OperationId;
	TestTrue(TEXT("Callable batch has a receipt key"), FGuid::ParseExact(
		Payload.AsMap().FindRef(TEXT("operationId")).AsString(), EGuidFormats::Digits, OperationId) && OperationId.IsValid());
	const FEFBValue Items = Payload.AsMap().FindRef(TEXT("updates"));
	TestEqual(TEXT("One callable update per key"), Items.AsArray().Num(), 3);
	auto HasUpdate = [&](const TCHAR* Key, const TCHAR* Operation, int64 Value)
	{
		return Items.AsArray().ContainsByPredicate([&](const FEFBValue& Item)
		{
			return Item.AsMap().FindRef(TEXT("statId")).AsString() == Key
				&& Item.AsMap().FindRef(TEXT("mode")).AsString() == Operation
				&& Item.AsMap().FindRef(TEXT("value")).AsInt64() == Value;
		});
	};
	TestTrue(TEXT("Callable increments combine"), HasUpdate(TEXT("player.xp"), TEXT("increment"), 30));
	TestTrue(TEXT("Callable set then increment"), HasUpdate(TEXT("level"), TEXT("set"), 55));
	TestTrue(TEXT("Callable increment then set"), HasUpdate(TEXT("coins"), TEXT("set"), 50));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformLostStatsResponseTest,
	"UnrealExtendedFirebase.Platform.LostStatsResponse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformLostStatsResponseTest::RunTest(const FString&)
{
	EFBPlatformTestPrivate::FScopedPlatformSettings Settings;
	Settings.EnableAll();
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock);
	auto* Provider = Env.Get<UEFBPlatformProvider>();
	if (!TestNotNull(TEXT("Firebase provider"), Provider)) return false;
	Env.Get<UEFBAppSubsystem>()->GetRestClient()->SetDefaultMaxRetries(2);
	FEFStatUpdate AddXp;
	AddXp.ProviderId = TEXT("xp");
	AddXp.Value = 10;
	AddXp.Mode = EEFStatUpdateMode::Increment;
	for (const auto Path : { EEFBLeaderboardWritePath::Direct, EEFBLeaderboardWritePath::Callable })
	{
		GetMutableDefault<UEFBSettings>()->StatsWritePath = Path;
		const TCHAR* Url = Path == EEFBLeaderboardWritePath::Direct ? TEXT(":commit") : TEXT("updatePlayerStats");
		for (const bool bTimeout : { false, true })
		{
			Mock->Reset();
			Mock->AddFailure(EEFHttpVerb::Post, Url, bTimeout);
			const auto Results = MakeShared<TArray<FEFResult>>();
			Provider->UpdateStats({ AddXp }, [Results](const FEFResult& Result) { Results->Add(Result); });
			Env.PumpTicks(32, 0.25f);
			TestEqual(TEXT("Ambiguous increment was sent once"), Mock->CountRequests(Url), 1);
			TestTrue(TEXT("One failure without a retry hint"), Results->Num() == 1
				&& !(*Results)[0].IsSuccess() && !(*Results)[0].bRetryable);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformStatsAndAchievementsTest,
	"UnrealExtendedFirebase.Platform.StatsAndAchievements",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformStatsAndAchievementsTest::RunTest(const FString&)
{
	EFBPlatformTestPrivate::FScopedPlatformSettings ScopedSettings;
	ScopedSettings.EnableAll(EEFBLeaderboardWritePath::Direct, EEFBLeaderboardWritePath::Direct);

	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("uid_sa"), TEXT("StatHero"));

	UEFBPlatformProvider* Provider = Env.Get<UEFBPlatformProvider>();

	// UpdateStats Direct: combines Set + Increment in one atomic commit
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":commit"), 200, TEXT("{\"writeResults\":[{}]}"), {}, true);
	TArray<FEFStatUpdate> Updates;
	FEFStatUpdate U1; U1.ProviderId = TEXT("level"); U1.Value = 12; U1.Mode = EEFStatUpdateMode::Set; Updates.Add(U1);
	FEFStatUpdate U2; U2.ProviderId = TEXT("xp"); U2.Value = 250; U2.Mode = EEFStatUpdateMode::Increment; Updates.Add(U2);

	bool bUpdDone = false;
	FEFResult UpdRes;
	Provider->UpdateStats(Updates, [&](const FEFResult& R) { bUpdDone = true; UpdRes = R; });
	Env.PumpTicks(10);
	TestTrue(TEXT("UpdateStats Direct succeeded"), bUpdDone && UpdRes.IsSuccess());
	const TArray<FEFHttpMockRecordedRequest>& Reqs = Mock->GetRequests();
	TestTrue(TEXT("Commit body includes increment transform"), Reqs.Num() > 0 && Reqs.Last().Body.Contains(TEXT("\"increment\"")));

	// UpdateStats Callable path
	GetMutableDefault<UEFBSettings>()->StatsWritePath = EEFBLeaderboardWritePath::Callable;
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("updatePlayerStats"), 200, TEXT("{\"result\":{\"updated\":2}}"), {}, true);
	bool bCallUpdDone = false;
	FEFResult CallUpdRes;
	Provider->UpdateStats(Updates, [&](const FEFResult& R) { bCallUpdDone = true; CallUpdRes = R; });
	Env.PumpTicks(10);
	TestTrue(TEXT("UpdateStats Callable succeeded"), bCallUpdDone && CallUpdRes.IsSuccess());

	// QueryStats: written field returns value, unwritten field returns 0
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("documents/stats/uid_sa"), 200,
		TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/stats/uid_sa\",\"fields\":{\"level\":{\"integerValue\":\"12\"}}}"), {}, true);
	bool bQueryStatsDone = false;
	TArray<FEFStatValue> StatVals;
	Provider->QueryStats({ TEXT("level"), TEXT("never_written") }, [&](const FEFResult& R, const TArray<FEFStatValue>& Vals)
	{
		bQueryStatsDone = R.IsSuccess();
		StatVals = Vals;
	});
	Env.PumpTicks(10);
	TestTrue(TEXT("QueryStats succeeded"), bQueryStatsDone);
	TestEqual(TEXT("QueryStats count"), StatVals.Num(), 2);
	if (StatVals.Num() == 2)
	{
		TestEqual(TEXT("level == 12"), StatVals[0].Value, int64(12));
		TestEqual(TEXT("never_written == 0"), StatVals[1].Value, int64(0));
	}

	// Achievements: monotonic progress (existing 0.6 -> setting 0.4 costs 1 read, 0 writes!)
	const int32 CommitCountBefore = Mock->CountRequests(TEXT(":commit"));
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("achievements/uid_sa/items/ach_run"), 200,
		TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/achievements/uid_sa/items/ach_run\","
		     "\"fields\":{\"progress\":{\"doubleValue\":0.6},\"unlocked\":{\"booleanValue\":false}},\"updateTime\":\"2026-12-10T10:00:00Z\"}"), {}, true);
	bool bLowerDone = false;
	Provider->SetAchievementProgress(TEXT("ach_run"), 0.4f, [&](const FEFResult& R) { bLowerDone = R.IsSuccess(); });
	Env.PumpTicks(10);
	TestTrue(TEXT("Lower progress succeeds cleanly"), bLowerDone);
	TestEqual(TEXT("Lower progress performed zero writes"), Mock->CountRequests(TEXT(":commit")), CommitCountBefore);

	// Unlocking at 1.0 retries once on FAILED_PRECONDITION and succeeds
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("achievements/uid_sa/items/ach_run"), 200,
		TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/achievements/uid_sa/items/ach_run\","
		     "\"fields\":{\"progress\":{\"doubleValue\":0.6},\"unlocked\":{\"booleanValue\":false}},\"updateTime\":\"2026-12-10T10:00:00Z\"}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":commit"), 400,
		TEXT("{\"error\":{\"code\":400,\"status\":\"FAILED_PRECONDITION\",\"message\":\"updateTime mismatch\"}}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("achievements/uid_sa/items/ach_run"), 200,
		TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/achievements/uid_sa/items/ach_run\","
		     "\"fields\":{\"progress\":{\"doubleValue\":0.7},\"unlocked\":{\"booleanValue\":false}},\"updateTime\":\"2026-12-10T10:01:00Z\"}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":commit"), 200, TEXT("{\"writeResults\":[{}]}"), {}, true);

	bool bUnlockDone = false;
	Provider->UnlockAchievement(TEXT("ach_run"), [&](const FEFResult& R) { bUnlockDone = R.IsSuccess(); });
	Env.PumpTicks(16);
	TestTrue(TEXT("UnlockAchievement retried precondition and succeeded"), bUnlockDone);

	// QueryAchievements parses items
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200,
		TEXT("[{\"document\":{\"name\":\"projects/demo-efb-test/databases/(default)/documents/achievements/uid_sa/items/ach_run\","
		     "\"fields\":{\"progress\":{\"doubleValue\":1.0},\"unlocked\":{\"booleanValue\":true},\"unlockedAt\":{\"timestampValue\":\"2026-12-10T10:02:00Z\"}}}}]"), {}, true);
	bool bQueryAchDone = false;
	TArray<FEFAchievementState> Achs;
	Provider->QueryAchievements([&](const FEFResult& R, const TArray<FEFAchievementState>& Out) { bQueryAchDone = R.IsSuccess(); Achs = Out; });
	Env.PumpTicks(10);
	TestTrue(TEXT("QueryAchievements succeeded"), bQueryAchDone);
	TestEqual(TEXT("QueryAchievements count"), Achs.Num(), 1);
	if (Achs.Num() == 1)
	{
		TestEqual(TEXT("Achievement ProviderId"), Achs[0].ProviderId, TEXT("ach_run"));
		TestTrue(TEXT("Achievement unlocked"), Achs[0].bUnlocked);
		TestEqual(TEXT("Achievement progress 1.0"), Achs[0].Progress, 1.0f);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformLeaderboardsTest,
	"UnrealExtendedFirebase.Platform.LeaderboardsAndWindowMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformLeaderboardsTest::RunTest(const FString&)
{
	// 1. Pure window math verification at top, middle, bottom, and small boards (§10.1, §16.1)
	auto MakeEntry = [](const FString& Uid, int64 Score, bool bLocal = false)
	{
		FEFLeaderboardEntry E;
		E.UserId = Uid;
		E.Score = Score;
		E.bIsLocalUser = bLocal;
		return E;
	};

	// User at rank 1 (near top): 0 above, 4 below, Count=5 -> ranks 1..5
	{
		const TArray<FEFLeaderboardEntry> Above;
		const TArray<FEFLeaderboardEntry> Below = { MakeEntry(TEXT("u2"), 90), MakeEntry(TEXT("u3"), 80), MakeEntry(TEXT("u4"), 70), MakeEntry(TEXT("u5"), 60) };
		const TArray<FEFLeaderboardEntry> Win = UEFBPlatformProvider::BuildAroundUserWindow(Above, MakeEntry(TEXT("me"), 100, true), 1, Below, 5);
		TestEqual(TEXT("Top window count"), Win.Num(), 5);
		TestEqual(TEXT("Top window rank 1 is user"), Win[0].Rank, 1);
		TestTrue(TEXT("Top window[0] is local"), Win[0].bIsLocalUser);
		TestEqual(TEXT("Top window last rank"), Win[4].Rank, 5);
	}

	// User at rank 5 (middle): 4 above, 4 below, Count=5 -> ranks 3..7
	{
		const TArray<FEFLeaderboardEntry> Above = { MakeEntry(TEXT("u1"), 100), MakeEntry(TEXT("u2"), 90), MakeEntry(TEXT("u3"), 80), MakeEntry(TEXT("u4"), 70) };
		const TArray<FEFLeaderboardEntry> Below = { MakeEntry(TEXT("u6"), 50), MakeEntry(TEXT("u7"), 40), MakeEntry(TEXT("u8"), 30), MakeEntry(TEXT("u9"), 20) };
		const TArray<FEFLeaderboardEntry> Win = UEFBPlatformProvider::BuildAroundUserWindow(Above, MakeEntry(TEXT("me"), 60, true), 5, Below, 5);
		TestEqual(TEXT("Middle window count"), Win.Num(), 5);
		TestEqual(TEXT("Middle window starts at rank 3"), Win[0].Rank, 3);
		TestEqual(TEXT("Middle window user at idx 2 rank 5"), Win[2].Rank, 5);
		TestTrue(TEXT("Middle window[2] is local"), Win[2].bIsLocalUser);
		TestEqual(TEXT("Middle window ends at rank 7"), Win[4].Rank, 7);
	}

	// User at rank 10 (bottom): 4 above, 0 below, Count=5 -> ranks 6..10
	{
		const TArray<FEFLeaderboardEntry> Above = { MakeEntry(TEXT("u6"), 50), MakeEntry(TEXT("u7"), 40), MakeEntry(TEXT("u8"), 30), MakeEntry(TEXT("u9"), 20) };
		const TArray<FEFLeaderboardEntry> Below;
		const TArray<FEFLeaderboardEntry> Win = UEFBPlatformProvider::BuildAroundUserWindow(Above, MakeEntry(TEXT("me"), 10, true), 10, Below, 5);
		TestEqual(TEXT("Bottom window count"), Win.Num(), 5);
		TestEqual(TEXT("Bottom window starts at rank 6"), Win[0].Rank, 6);
		TestEqual(TEXT("Bottom window user at idx 4 rank 10"), Win[4].Rank, 10);
		TestTrue(TEXT("Bottom window[4] is local"), Win[4].bIsLocalUser);
	}

	// 2. End-to-end provider SubmitScore (KeepBest, Latest, Callable) & QueryLeaderboard (Top, AroundUser, Friends)
	EFBPlatformTestPrivate::FScopedPlatformSettings ScopedSettings;
	ScopedSettings.EnableAll(EEFBLeaderboardWritePath::Direct);

	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("uid_lb"), TEXT("BoardChamp"));

	UEFBPlatformProvider* Provider = Env.Get<UEFBPlatformProvider>();

	// Direct KeepBest: existing 500 -> submitting 300 performs 0 writes!
	const int32 CommitsBefore = Mock->CountRequests(TEXT(":commit"));
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("leaderboards/high/entries/uid_lb"), 200,
		EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("high"), TEXT("uid_lb"), TEXT("BoardChamp"), 500, TEXT("2026-12-10T10:00:00Z")), {}, true);
	bool bLowDone = false;
	Provider->SubmitScore(TEXT("high"), 300, [&](const FEFResult& R) { bLowDone = R.IsSuccess(); });
	Env.PumpTicks(10);
	TestTrue(TEXT("KeepBest non-improving score succeeds"), bLowDone);
	TestEqual(TEXT("KeepBest non-improving score skips write"), Mock->CountRequests(TEXT(":commit")), CommitsBefore);

	// Callable path
	FEFBLeaderboardBoardConfig CallCfg;
	CallCfg.WritePath = EEFBLeaderboardWritePath::Callable;
	GetMutableDefault<UEFBSettings>()->LeaderboardBoards.Add(TEXT("ranked"), CallCfg);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("submitLeaderboardScore"), 200, TEXT("{\"result\":{\"accepted\":true,\"updated\":true}}"), {}, true);
	bool bCallScoreDone = false;
	Provider->SubmitScore(TEXT("ranked"), 9999, [&](const FEFResult& R) { bCallScoreDone = R.IsSuccess(); });
	Env.PumpTicks(10);
	TestTrue(TEXT("Callable SubmitScore succeeded"), bCallScoreDone);

	// AroundUser with missing user -> empty list
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("leaderboards/high/entries/uid_lb"), 404,
		TEXT("{\"error\":{\"code\":404,\"status\":\"NOT_FOUND\"}}"), {}, true);
	bool bAroundEmptyDone = false;
	TArray<FEFLeaderboardEntry> AroundEmpty;
	Provider->QueryLeaderboard(TEXT("high"), EEFLeaderboardRange::AroundUser, 5, [&](const FEFResult& R, const TArray<FEFLeaderboardEntry>& Entries)
	{
		bAroundEmptyDone = R.IsSuccess();
		AroundEmpty = Entries;
	});
	Env.PumpTicks(10);
	TestTrue(TEXT("AroundUser missing user succeeds"), bAroundEmptyDone);
	TestEqual(TEXT("AroundUser missing user returns empty"), AroundEmpty.Num(), 0);

	// AroundUser with existing user (rank 3 via aggregation count=2 + 1 above + 1 below)
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("leaderboards/high/entries/uid_lb"), 200,
		EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("high"), TEXT("uid_lb"), TEXT("BoardChamp"), 500, TEXT("2026-12-10T10:05:00Z")), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runAggregationQuery"), 200,
		TEXT("[{\"result\":{\"aggregateFields\":{\"ahead\":{\"integerValue\":\"2\"}}}}]"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200,
		TEXT("[{\"document\":") + EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("high"), TEXT("u2"), TEXT("RunnerUp"), 600, TEXT("2026-12-10T10:00:00Z")) + TEXT("}]"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200,
		TEXT("[{\"document\":") + EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("high"), TEXT("u4"), TEXT("Fourth"), 400, TEXT("2026-12-10T10:00:00Z")) + TEXT("}]"), {}, true);
	bool bAroundDone = false;
	TArray<FEFLeaderboardEntry> AroundEntries;
	Provider->QueryLeaderboard(TEXT("high"), EEFLeaderboardRange::AroundUser, 3, [&](const FEFResult& R, const TArray<FEFLeaderboardEntry>& Entries)
	{
		bAroundDone = R.IsSuccess();
		AroundEntries = Entries;
	});
	Env.PumpTicks(16);
	TestTrue(TEXT("AroundUser succeeded"), bAroundDone);
	TestEqual(TEXT("AroundUser returned 3 entries"), AroundEntries.Num(), 3);
	if (AroundEntries.Num() == 3)
	{
		TestEqual(TEXT("Entry 0 rank 2"), AroundEntries[0].Rank, 2);
		TestEqual(TEXT("Entry 1 rank 3 (local user)"), AroundEntries[1].Rank, 3);
		TestTrue(TEXT("Entry 1 is local user"), AroundEntries[1].bIsLocalUser);
		TestEqual(TEXT("Entry 2 rank 4"), AroundEntries[2].Rank, 4);
	}

	// Friends without provider -> NotAvailable
	bool bNoFriendsDone = false;
	FEFResult NoFriendsRes;
	Provider->QueryLeaderboard(TEXT("high"), EEFLeaderboardRange::Friends, 10, [&](const FEFResult& R, const TArray<FEFLeaderboardEntry>&)
	{
		bNoFriendsDone = true;
		NoFriendsRes = R;
	});
	Env.PumpTicks(8);
	TestTrue(TEXT("Friends without provider answers NotAvailable"), bNoFriendsDone && NoFriendsRes.HasCode(EFResultCodes::NotAvailable));

	// Friends with 35 friends -> 2 batched IN queries (30 + 6 including self), tie-break on earlier updatedAt!
	Provider->SetFriendsProvider([]()
	{
		TArray<FString> Friends;
		for (int32 i = 1; i <= 35; ++i)
		{
			Friends.Add(FString::Printf(TEXT("friend_%d"), i));
		}
		return Friends;
	});

	const int32 RunQueryBefore = Mock->CountRequests(TEXT(":runQuery"));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200,
		TEXT("[{\"document\":") + EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("high"), TEXT("friend_1"), TEXT("TieLater"), 500, TEXT("2026-12-10T10:10:00Z")) + TEXT("},"
		     "{\"document\":") + EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("high"), TEXT("uid_lb"), TEXT("TieEarlier"), 500, TEXT("2026-12-10T10:00:00Z")) + TEXT("}]"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200,
		TEXT("[{\"document\":") + EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("high"), TEXT("friend_35"), TEXT("TopFriend"), 900, TEXT("2026-12-10T10:20:00Z")) + TEXT("}]"), {}, true);

	bool bFriendsDone = false;
	TArray<FEFLeaderboardEntry> FriendEntries;
	Provider->QueryLeaderboard(TEXT("high"), EEFLeaderboardRange::Friends, 10, [&](const FEFResult& R, const TArray<FEFLeaderboardEntry>& Entries)
	{
		bFriendsDone = R.IsSuccess();
		FriendEntries = Entries;
	});
	Env.PumpTicks(16);
	TestTrue(TEXT("Friends batched query succeeded"), bFriendsDone);
	TestEqual(TEXT("Friends issued 2 batched IN queries for 36 UIDs"), Mock->CountRequests(TEXT(":runQuery")) - RunQueryBefore, 2);
	TestEqual(TEXT("Friends entry count"), FriendEntries.Num(), 3);
	if (FriendEntries.Num() == 3)
	{
		TestEqual(TEXT("Rank 1 highest score"), FriendEntries[0].UserId, TEXT("friend_35"));
		TestEqual(TEXT("Rank 2 tie-breaker earlier updatedAt"), FriendEntries[1].UserId, TEXT("uid_lb"));
		TestEqual(TEXT("Rank 3 tie-breaker later updatedAt"), FriendEntries[2].UserId, TEXT("friend_1"));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformLeaderboardTiesTest,
	"UnrealExtendedFirebase.Platform.LeaderboardTies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformLeaderboardTiesTest::RunTest(const FString&)
{
	EFBPlatformTestPrivate::FScopedPlatformSettings Settings;
	Settings.EnableAll();
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("a"));
	auto* Provider = Env.Get<UEFBPlatformProvider>();
	if (!TestNotNull(TEXT("Firebase provider"), Provider)) return false;

	const FString Time = TEXT("2026-12-10T10:05:00.123456Z");
	auto Doc = [&Time](const TCHAR* Id)
	{
		return EFBPlatformTestPrivate::MakeFirestoreEntryDocJson(TEXT("ties"), Id, Id, 500, Time);
	};
	auto Row = [&Doc](const TCHAR* Id) { return TEXT("{\"document\":") + Doc(Id) + TEXT("}"); };
	auto Query = [&](EEFLeaderboardRange Range)
	{
		const auto Results = MakeShared<TArray<FEFLeaderboardEntry>>();
		Provider->QueryLeaderboard(TEXT("ties"), Range, 3, [Results](const FEFResult& Result, const TArray<FEFLeaderboardEntry>& Entries)
		{
			if (Result.IsSuccess()) Results->Append(Entries);
		});
		Env.PumpTicks(16);
		if (!TestEqual(TEXT("Whole tied window"), Results->Num(), 3)) return;
		const TCHAR* Expected[] = { TEXT("A"), TEXT("a"), TEXT("b") };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const FEFLeaderboardEntry& Entry = (*Results)[Index];
			TestTrue(TEXT("Case-sensitive UID order"), Entry.UserId.Equals(Expected[Index], ESearchCase::CaseSensitive));
			TestEqual(TEXT("Rank within tie"), Entry.Rank, Index + 1);
			TestEqual(TEXT("Only exact UID is local"), Entry.bIsLocalUser, Index == 1);
		}
	};

	for (const auto Direction : { EEFBLeaderboardSortOrder::Descending, EEFBLeaderboardSortOrder::Ascending })
	{
		FEFBLeaderboardBoardConfig Board;
		Board.SortOrder = Direction;
		GetMutableDefault<UEFBSettings>()->LeaderboardBoards.Add(TEXT("ties"), Board);
		Mock->Reset();
		Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200,
			TEXT("[") + Row(TEXT("A")) + TEXT(",") + Row(TEXT("a")) + TEXT(",") + Row(TEXT("b")) + TEXT("]"), {}, true);
		Query(EEFLeaderboardRange::Top);
		Mock->AddResponse(EEFHttpVerb::Get, TEXT("leaderboards/ties/entries/a"), 200, Doc(TEXT("a")), {}, true);
		Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runAggregationQuery"), 200,
			TEXT("[{\"result\":{\"aggregateFields\":{\"ahead\":{\"integerValue\":\"1\"}}}}]"), {}, true);
		Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200, TEXT("[") + Row(TEXT("A")) + TEXT("]"), {}, true);
		Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200, TEXT("[") + Row(TEXT("b")) + TEXT("]"), {}, true);
		Query(EEFLeaderboardRange::AroundUser);

		// Mock responses cannot validate a cursor. Inspect the actual serialized requests too.
		int32 Checked = 0;
		for (const FEFHttpMockRecordedRequest& Request : Mock->GetRequests())
		{
			const bool bCount = Request.Url.Contains(TEXT(":runAggregationQuery"));
			if (!bCount && !Request.Url.Contains(TEXT(":runQuery"))) continue;
			FEFBValue Body;
			if (!TestTrue(TEXT("Valid Firestore JSON"), EFBCodecs::DatabaseJsonStringToValue(Request.Body, Body))) return false;
			const FEFBValue Parent = bCount ? Body.AsMap().FindRef(TEXT("structuredAggregationQuery")) : Body;
			const FEFBValue Spec = Parent.AsMap().FindRef(TEXT("structuredQuery"));
			const FEFBValue Order = Spec.AsMap().FindRef(TEXT("orderBy"));
			if (!TestEqual(TEXT("Three sort keys"), Order.AsArray().Num(), 3)) return false;
			const bool bAbove = Checked == 2;
			const TCHAR* Keys[] = { TEXT("score"), TEXT("updatedAt"), TEXT("uid") };
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const auto& Sort = Order.AsArray()[Index].AsMap();
				const bool bDescending = (Index == 0 && Direction == EEFBLeaderboardSortOrder::Descending) != bAbove;
				TestEqual(TEXT("Ordering key"), Sort.FindRef(TEXT("field")).AsMap().FindRef(TEXT("fieldPath")).AsString(), Keys[Index]);
				TestEqual(TEXT("Ordering direction"), Sort.FindRef(TEXT("direction")).AsString(), bDescending ? TEXT("DESCENDING") : TEXT("ASCENDING"));
			}
			if (++Checked == 1) continue; // Top
			const FEFBValue Cursor = Spec.AsMap().FindRef(bCount ? TEXT("endAt") : TEXT("startAt"));
			const FEFBValue Values = Cursor.AsMap().FindRef(TEXT("values"));
			if (!TestEqual(TEXT("Full cursor"), Values.AsArray().Num(), 3)) return false;
			TestTrue(TEXT("Exclusive boundary"), Cursor.AsMap().FindRef(TEXT("before")).AsBool(!bCount) == bCount);
			TestEqual(TEXT("Cursor score"), Values.AsArray()[0].AsMap().FindRef(TEXT("integerValue")).AsString(), TEXT("500"));
			TestEqual(TEXT("Cursor timestamp"), Values.AsArray()[1].AsMap().FindRef(TEXT("timestampValue")).AsString(), Time);
			TestTrue(TEXT("Cursor uid"), Values.AsArray()[2].AsMap().FindRef(TEXT("stringValue")).AsString().Equals(TEXT("a"), ESearchCase::CaseSensitive));
			if (!bCount) TestEqual(TEXT("No fixed headroom for ties"), Spec.AsMap().FindRef(TEXT("limit")).AsInt64(), int64(2));
		}
		TestEqual(TEXT("Top, count and two neighbors"), Checked, 4);
	}

	Provider->SetFriendsProvider([]() { return TArray<FString>{ TEXT("b"), TEXT("A") }; });
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200,
		TEXT("[") + Row(TEXT("b")) + TEXT(",") + Row(TEXT("a")) + TEXT(",") + Row(TEXT("A")) + TEXT("]"), {}, true);
	Query(EEFLeaderboardRange::Friends);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPlatformPresenceErasureTimeoutTest,
	"UnrealExtendedFirebase.Platform.PresenceErasureAndTimeouts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBPlatformPresenceErasureTimeoutTest::RunTest(const FString&)
{
	EFBPlatformTestPrivate::FScopedPlatformSettings ScopedSettings;
	ScopedSettings.EnableAll();
	GetMutableDefault<UEFBSettings>()->PresenceHeartbeatSeconds = 30.f;
	GetMutableDefault<UEFBSettings>()->PlatformCallTimeoutSeconds = 5.f;

	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Env;
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("uid_pres"), TEXT("PresHero"));

	UEFBPlatformProvider* Provider = Env.Get<UEFBPlatformProvider>();

	// Presence write + REST heartbeat on injected clock advance
	Mock->AddResponse(EEFHttpVerb::Put, TEXT("/presence/uid_pres.json"), 200, TEXT("{\"online\":true}"), {}, false);
	bool bPresDone = false;
	Provider->SetPresence(TEXT("InLobby"), {{ TEXT("map"), TEXT("Arena") }}, [&](const FEFResult& R) { bPresDone = R.IsSuccess(); });
	Env.PumpTicks(8);
	TestTrue(TEXT("SetPresence succeeded"), bPresDone);
	const int32 PresPutsAfterSet = Mock->CountRequests(TEXT("/presence/uid_pres.json"));
	TestEqual(TEXT("Initial presence PUT sent"), PresPutsAfterSet, 1);

	// Advance injected monotonic clock past 30s heartbeat interval -> sends heartbeat
	Env.Clock->AdvanceSeconds(31.0);
	Env.PumpTicks(4, 1.1f);
	TestTrue(TEXT("Heartbeat PUT fired after interval"), Mock->CountRequests(TEXT("/presence/uid_pres.json")) >= 2);

	// IsPresenceEntryOnline checks 2x heartbeat against FEFBServerClock
	const int64 ServerNowMs = Env.Get<UEFBAppSubsystem>()->GetServerClock()->NowServerUnixSeconds() * 1000;
	FEFBDatabaseSnapshot FreshSnap;
	FreshSnap.bExists = true;
	TMap<FString, FEFBValue> FreshMap;
	FreshMap.Add(TEXT("online"), FEFBValue::MakeBool(true));
	FreshMap.Add(TEXT("updatedAt"), FEFBValue::MakeInt64(ServerNowMs - 20000)); // 20s old (< 60s)
	FreshSnap.Value = FEFBValue::MakeMap(FreshMap);
	TestTrue(TEXT("Fresh presence snapshot is online"), UEFBPlatformProvider::IsPresenceEntryOnline(FreshSnap, *Env.Get<UEFBAppSubsystem>()->GetServerClock(), 30.f));

	FEFBDatabaseSnapshot StaleSnap = FreshSnap;
	TMap<FString, FEFBValue> StaleMap;
	StaleMap.Add(TEXT("online"), FEFBValue::MakeBool(true));
	StaleMap.Add(TEXT("updatedAt"), FEFBValue::MakeInt64(ServerNowMs - 90000)); // 90s old (> 2x30s)
	StaleSnap.Value = FEFBValue::MakeMap(StaleMap);
	TestFalse(TEXT("Stale presence snapshot is offline"), UEFBPlatformProvider::IsPresenceEntryOnline(StaleSnap, *Env.Get<UEFBAppSubsystem>()->GetServerClock(), 30.f));

	// SignOut triggers OnSignOutFinalize offline presence write (online=false) before tokens clear (§10.1)
	const int32 PresPutsBeforeSignOut = Mock->CountRequests(TEXT("/presence/uid_pres.json"));
	Env.Get<UEFBAuthSubsystem>()->SignOut();
	Env.PumpTicks(8);
	TestTrue(TEXT("SignOut wrote offline presence to RTDB"), Mock->CountRequests(TEXT("/presence/uid_pres.json")) > PresPutsBeforeSignOut);
	bool bSawOfflineWrite = false;
	for (const FEFHttpMockRecordedRequest& R : Mock->GetRequests())
	{
		if (R.Url.Contains(TEXT("/presence/uid_pres.json")) && R.Body.Contains(TEXT("\"online\":false")))
		{
			bSawOfflineWrite = true;
		}
	}
	TestTrue(TEXT("Offline presence body contains online:false"), bSawOfflineWrite);

	// Re-sign-in for DeleteUserAndData test
	EFBPlatformTestPrivate::SignInMockUser(Env, Mock, TEXT("uid_pres"), TEXT("PresHero"));

	// DeleteUserAndData executes full erasure chain and reports RequiresRecentLogin cleanly on auth step
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("prefix=cloudFiles"), 200, TEXT("{\"items\":[]}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Delete, TEXT("documents/stats/uid_pres"), 200, TEXT("{}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":runQuery"), 200, TEXT("[{}]"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Delete, TEXT("leaderboards/season1/entries/uid_pres"), 200, TEXT("{}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Delete, TEXT("/presence/uid_pres.json"), 200, TEXT("null"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:delete"), 400,
		TEXT("{\"error\":{\"code\":400,\"message\":\"CREDENTIAL_TOO_OLD_LOGIN_AGAIN\"}}"), {}, true);

	bool bEraseDone = false;
	FEFBBatchResult EraseRes;
	Provider->DeleteUserAndData([&](const FEFBBatchResult& R) { bEraseDone = true; EraseRes = R; }, { TEXT("season1") });
	Env.PumpTicks(20);
	TestTrue(TEXT("DeleteUserAndData completed"), bEraseDone);
	TestTrue(TEXT("DeleteUserAndData reported multiple erasure steps"), EraseRes.Items.Num() >= 5);
	bool bSawAuthRequiresRecent = false;
	for (const FEFBBatchItemResult& Item : EraseRes.Items)
	{
		if (Item.ItemId == TEXT("auth") && Item.Error.HasCode(EFBResultCodes::RequiresRecentLogin))
		{
			bSawAuthRequiresRecent = true;
		}
	}
	TestTrue(TEXT("Auth erasure step surfaced RequiresRecentLogin"), bSawAuthRequiresRecent);

	// Deinitialize cancels pending calls cleanly with Cancelled
	bool bCancelledOnDeinit = false;
	FEFResult DeinitRes;
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("documents/stats/uid_pres"), 200, TEXT("{}"), {}, true);
	Provider->QueryStats({ TEXT("xp") }, [&](const FEFResult& R, const TArray<FEFStatValue>&)
	{
		bCancelledOnDeinit = true;
		DeinitRes = R;
	});
	// Shutdown before pumping HTTP response -> Deinitialize cancels pending call synchronously!
	Env.Shutdown();
	TestTrue(TEXT("Pending platform call cancelled on Deinitialize"), bCancelledOnDeinit && DeinitRes.HasCode(EFResultCodes::Cancelled));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
