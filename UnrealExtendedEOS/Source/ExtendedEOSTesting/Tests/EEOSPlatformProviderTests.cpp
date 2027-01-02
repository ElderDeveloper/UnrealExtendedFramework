// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Reverse.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Leaderboards/EEOSLeaderboardSubsystem.h"
#include "Platform/EEOSPlatformLobbies.h"
#include "Platform/EEOSPlatformProvider.h"
#include "Platform/EFLobbyTypes.h"
#include "Platform/EFPlatformProvider.h"
#include "Platform/EFPlatformTypes.h"
#include "Result/EFResult.h"
#include "Shared/EEOSSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSPlatformReadTimeoutTest,
	"UnrealExtendedEOS.Platform.Provider.OverdueLeaderboardRead",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEEOSPlatformReadTimeoutTest::RunTest(const FString& Parameters)
{
	UGameInstance* Game = NewObject<UGameInstance>();
	UEEOSPlatformProvider* Provider = NewObject<UEEOSPlatformProvider>(Game);
	UEEOSLeaderboardSubsystem* Boards = NewObject<UEEOSLeaderboardSubsystem>(Game);
	Provider->LeaderboardSubsystem = Boards;
	constexpr float Timeout = UEEOSPlatformProvider::CallTimeoutSeconds;

	// Model a native read whose caller has already timed out. No real OSS is needed.
	Boards->CachedLeaderboardRead = Boards->MakeLeaderboardReadObject(TEXT("A"));
	Boards->CachedLeaderboardRead->ReadState = EOnlineAsyncTaskState::InProgress;
	Boards->ReadStartedSeconds = FPlatformTime::Seconds();
	TestFalse(TEXT("a fresh read is allowed to complete"), Boards->HasOverdueRead(Timeout));
	Boards->ReadStartedSeconds -= Timeout + 1.0;

	TArray<FEFResult> Results;
	EEOSPlatform::FCall Waiting;
	Waiting.Kind = EEOSPlatform::ECallKind::QueryLeaderboard;
	Waiting.Key = TEXT("B");
	Waiting.bWaitingToStart = true;
	Waiting.OnLeaderboard = [&Results](const FEFResult& R, const TArray<FEFLeaderboardEntry>&) { Results.Add(R); };
	Provider->AddCall(MoveTemp(Waiting));
	Provider->TickCalls(0.f);
	TestTrue(TEXT("a waiting board fails fast with retryable Busy"),
		Results.Num() == 1 && Results[0].HasCode(TEXT("Busy")) && Results[0].bRetryable);
	TestEqual(TEXT("no provider call keeps retrying"), Provider->GetPendingCallCount(), 0);
	Boards->HandleLeaderboardReadComplete(false);
	if (!TestTrue(TEXT("unrelated completions cannot release an in-progress read"), Boards->HasOverdueRead(Timeout)))
	{
		return false;
	}
	Boards->CachedLeaderboardRead->ReadState = EOnlineAsyncTaskState::Failed;
	Boards->HandleLeaderboardReadComplete(false);
	TestFalse(TEXT("the late native completion releases the read"), Boards->CachedLeaderboardRead.IsValid());
	TestFalse(TEXT("new requests are no longer blocked"), Boards->HasOverdueRead(Timeout));
	TestEqual(TEXT("the failed call is answered only once"), Results.Num(), 1);
	// The OSS may deliver a deferred failure (e.g. zero friends) without entering InProgress.
	Boards->CachedLeaderboardRead = Boards->MakeLeaderboardReadObject(TEXT("Friends"));
	Boards->CachedLeaderboardRead->ReadState = EOnlineAsyncTaskState::NotStarted;
	Boards->HandleLeaderboardReadComplete(false);
	TestFalse(TEXT("deferred failures also release the read"), Boards->CachedLeaderboardRead.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSPlatformUnlistedFilesTest,
	"UnrealExtendedEOS.Platform.Provider.UnlistedFiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEEOSPlatformUnlistedFilesTest::RunTest(const FString& Parameters)
{
	UEEOSPlatformProvider* Provider = NewObject<UEEOSPlatformProvider>(NewObject<UGameInstance>());

	// A read, a delete and a listing that wait for the file list: the first two failed and ask whether the file exists.
	FEFResult Read, Delete, List;
	const auto AddWaitingCalls = [&]()
	{
		const auto AddWaiting = [Provider](EEOSPlatform::ECallKind Kind, TFunctionRef<void(EEOSPlatform::FCall&)> SetAnswer)
		{
			EEOSPlatform::FCall Call;
			Call.Kind = Kind;
			Call.Key = TEXT("Slot.sav");
			Call.Step = 1;
			Call.bStarted = true;
			SetAnswer(Call);
			Provider->AddCall(MoveTemp(Call));
		};
		AddWaiting(EEOSPlatform::ECallKind::ReadFile, [&Read](EEOSPlatform::FCall& Call) { Call.OnCloudFile = [&Read](const FEFResult& Result, const TArray<uint8>&) { Read = Result; }; });
		AddWaiting(EEOSPlatform::ECallKind::DeleteFile, [&Delete](EEOSPlatform::FCall& Call) { Call.OnResult = [&Delete](const FEFResult& Result) { Delete = Result; }; });
		AddWaiting(EEOSPlatform::ECallKind::ListFiles, [&List](EEOSPlatform::FCall& Call) { Call.OnCloudFiles = [&List](const FEFResult& Result, const TArray<FEFCloudFileInfo>&) { List = Result; }; });
	};

	AddWaitingCalls();
	Provider->HandlePlayerFilesListed(false, {});
	TestTrue(TEXT("an unknown file is not reported as missing, or a save would be uploaded over it"),
		!Read.IsSuccess() && !Read.HasCode(EFPlatformResultCodes::NotFound) && Read.bRetryable);
	TestTrue(TEXT("nor as deleted"), !Delete.IsSuccess() && Delete.bRetryable);
	TestTrue(TEXT("nor the cloud as empty"), !List.IsSuccess() && List.bRetryable);
	TestEqual(TEXT("every call is answered"), Provider->GetPendingCallCount(), 0);

	AddWaitingCalls();
	Provider->HandlePlayerFilesListed(true, { TEXT("Other.sav") });
	TestTrue(TEXT("a listing without the file says that it is missing"), Read.HasCode(EFPlatformResultCodes::NotFound));
	TestTrue(TEXT("deleting a missing file succeeds"), Delete.IsSuccess());
	TestTrue(TEXT("the listing succeeds"), List.IsSuccess());

	AddWaitingCalls();
	Provider->HandlePlayerFilesListed(true, { TEXT("Slot.sav") });
	TestTrue(TEXT("a file that is there could not be read or deleted"),
		!Read.IsSuccess() && !Read.HasCode(EFPlatformResultCodes::NotFound) && !Delete.IsSuccess());
	return true;
}

// ═══════════════════════════════════════════════════════════════════════════
// The EOS platform provider without a running EOS platform
// ═══════════════════════════════════════════════════════════════════════════
//
// The provider is constructed without Initialize, like the other EOS initial-state tests: no EOS
// subsystem starts and no EOS platform is created, so this runs without credentials and shows
// what the platform layer gets from EOS before it has started or anyone has logged in.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSPlatformProviderWithoutEOSTest,
	"UnrealExtendedEOS.Platform.Provider.WithoutEOS",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSPlatformProviderWithoutEOSTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>();
	UEEOSPlatformProvider* Provider = NewObject<UEEOSPlatformProvider>(GameInstance);
	if (!TestNotNull(TEXT("the provider can be created"), Provider))
	{
		return false;
	}

	TestEqual(TEXT("the provider is named EOS"), Provider->GetProviderName(), FName(TEXT("EOS")));

	for (const EEFPlatformFeature Feature : EFPlatform::AllFeatures())
	{
		TestFalse(*FString::Printf(TEXT("%s is unavailable while EOS is not running"), EFPlatform::FeatureToString(Feature)), Provider->IsFeatureAvailable(Feature));
		TestFalse(*FString::Printf(TEXT("CheckFeature(%s) fails"), EFPlatform::FeatureToString(Feature)), Provider->CheckFeature(Feature).IsSuccess());
	}

	// Supported means "served once EOS is up", so the Local provider does not take the feature over.
	const UEEOSSettings* Settings = GetDefault<UEEOSSettings>();
	TestTrue(TEXT("stats are supported"), Provider->SupportsFeature(EEFPlatformFeature::Stats));
	TestTrue(TEXT("cloud storage is supported"), Provider->SupportsFeature(EEFPlatformFeature::CloudStorage));
	TestTrue(TEXT("presence is supported"), Provider->SupportsFeature(EEFPlatformFeature::Presence));
	TestTrue(TEXT("lobbies are supported"), Provider->SupportsFeature(EEFPlatformFeature::Lobbies));
	TestEqual(TEXT("an EOS lobby holds up to 64 players"), Provider->GetMaxLobbyMembers(), 64);
	TestTrue(TEXT("achievements are supported while enabled in the settings"), Provider->SupportsFeature(EEFPlatformFeature::Achievements) == Settings->bEnableAchievements);
	TestTrue(TEXT("leaderboards are supported while enabled in the settings"), Provider->SupportsFeature(EEFPlatformFeature::Leaderboards) == Settings->bEnableLeaderboards);

	const FEFPlatformUser User = Provider->GetLocalUser();
	TestEqual(TEXT("the user is reported by EOS"), User.Provider, FName(TEXT("EOS")));
	TestFalse(TEXT("nobody is signed in"), User.bSignedIn);
	TestTrue(TEXT("there is no Product User ID"), User.UserId.IsEmpty());

	// Every call answers exactly once, from EOS, with a failure that says why.
	TArray<FEFResult> Results;
	const auto Record = [&Results](const FEFResult& Result) { Results.Add(Result); };
	int32 Calls = 0;

	Provider->UnlockAchievement(TEXT("ACH_TEST"), Record); ++Calls;
	Provider->SetAchievementProgress(TEXT("ACH_TEST"), 0.5f, Record); ++Calls;
	Provider->SetAchievementProgress(TEXT("ACH_TEST"), 1.f, Record); ++Calls;
	Provider->QueryAchievements([&Results](const FEFResult& Result, const TArray<FEFAchievementState>&) { Results.Add(Result); }); ++Calls;

	FEFStatUpdate Update;
	Update.Id = TEXT("Kills");
	Update.ProviderId = TEXT("KILLS");
	Update.Value = 1;
	Provider->UpdateStats(TArray<FEFStatUpdate>{ Update }, Record); ++Calls;
	Provider->QueryStats(TArray<FString>{ FString(TEXT("KILLS")) }, [&Results](const FEFResult& Result, const TArray<FEFStatValue>&) { Results.Add(Result); }); ++Calls;

	Provider->SubmitScore(TEXT("HIGHSCORE"), 10, Record); ++Calls;
	const EEFLeaderboardRange Ranges[] = { EEFLeaderboardRange::Top, EEFLeaderboardRange::AroundUser, EEFLeaderboardRange::Friends };
	for (const EEFLeaderboardRange Range : Ranges)
	{
		Provider->QueryLeaderboard(TEXT("HIGHSCORE"), Range, 10, [&Results](const FEFResult& Result, const TArray<FEFLeaderboardEntry>&) { Results.Add(Result); }); ++Calls;
	}

	Provider->WriteCloudFile(TEXT("Save.bin"), TArray<uint8>{ 1, 2, 3 }, Record); ++Calls;
	Provider->ReadCloudFile(TEXT("Save.bin"), [&Results](const FEFResult& Result, const TArray<uint8>&) { Results.Add(Result); }); ++Calls;
	Provider->DeleteCloudFile(TEXT("Save.bin"), Record); ++Calls;
	Provider->ListCloudFiles([&Results](const FEFResult& Result, const TArray<FEFCloudFileInfo>&) { Results.Add(Result); }); ++Calls;

	Provider->SetPresence(TEXT("In the menu"), TMap<FString, FString>(), Record); ++Calls;

	const FString LobbyId(TEXT("0123456789abcdef0123456789abcdef"));
	const FString UserId(TEXT("0002c6a1d2e34f5a9b8c7d6e5f4a3b2c"));
	const auto RecordLobby = [&Results](const FEFResult& Result, const FEFLobbyInfo&) { Results.Add(Result); };
	Provider->CreateLobby(FEFLobbySettings(), RecordLobby); ++Calls;
	Provider->FindLobbies(FEFLobbySearch(), [&Results](const FEFResult& Result, const TArray<FEFLobbyInfo>&) { Results.Add(Result); }); ++Calls;
	Provider->QueryLobby(LobbyId, RecordLobby); ++Calls;
	Provider->JoinLobby(LobbyId, RecordLobby); ++Calls;
	Provider->UpdateLobby(LobbyId, FEFLobbyUpdate(), Record); ++Calls;
	Provider->SetLobbyMemberAttributes(LobbyId, TMap<FString, FString>(), Record); ++Calls;
	Provider->KickLobbyMember(LobbyId, UserId, Record); ++Calls;
	Provider->PromoteLobbyMember(LobbyId, UserId, Record); ++Calls;
	Provider->InviteToLobby(LobbyId, UserId, Record); ++Calls;
	Provider->ShowLobbyInviteUI(LobbyId, Record); ++Calls;

	TestEqual(TEXT("every call answered exactly once"), Results.Num(), Calls);
	for (const FEFResult& Result : Results)
	{
		TestFalse(*FString::Printf(TEXT("'%s' is a failure"), *Result.ToString()), Result.IsSuccess());
		TestEqual(*FString::Printf(TEXT("'%s' comes from EOS"), *Result.ToString()), Result.Source, FName(TEXT("EOS")));
		TestTrue(*FString::Printf(TEXT("'%s' says EOS is not available or nobody is signed in"), *Result.ToString()),
			Result.HasCode(EFResultCodes::NotAvailable) || Result.HasCode(EFPlatformResultCodes::NotSignedIn));
	}

	// Leaving answers too, although there is nothing to leave.
	int32 LeaveAnswers = 0;
	Provider->LeaveLobby(LobbyId, [&LeaveAnswers](const FEFResult&) { ++LeaveAnswers; });
	TestEqual(TEXT("leaving answers once"), LeaveAnswers, 1);
	FEFLobbyInfo Lobby;
	TestFalse(TEXT("the user is in no lobby"), Provider->GetLobby(LobbyId, Lobby));
	TestTrue(TEXT("nobody can travel to a user who is not signed in"), Provider->GetListenServerAddress().IsEmpty());
	TestEqual(TEXT("an address that is not from EOS stays as it is"), Provider->ResolveListenServerAddress(UserId, TEXT("203.0.113.5:7777")), FString(TEXT("203.0.113.5:7777")));
	TestEqual(TEXT("no call is left waiting"), Provider->GetPendingCallCount(), 0);

	return true;
}

// ═══════════════════════════════════════════════════════════════════════════
// Lobbies
// ═══════════════════════════════════════════════════════════════════════════

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSPlatformTravelAddressTest,
	"UnrealExtendedEOS.Platform.Lobbies.TravelAddress",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSPlatformTravelAddressTest::RunTest(const FString& Parameters)
{
	const FString Before(TEXT("0002c6a1d2e34f5a9b8c7d6e5f4a3b2c"));
	const FString Host(TEXT("0002000011112222333344445555aaaa"));
	const int32 DefaultPort = FURL::UrlConfig.DefaultPort;
	const int32 OtherPort = DefaultPort + 13;
	const auto Old = [](const FString& UserId, int32 Port) { return FString::Printf(TEXT("EOS:%s:GameNetDriver:%d"), *UserId, Port % 256); };

	// The engine's form up to 5.6. The session may still name the previous owner.
	TestEqual(TEXT("the host replaces the previous owner"), UEEOSPlatformLobbies::MakeTravelAddress(Old(Before, DefaultPort), Host, DefaultPort), Old(Host, DefaultPort));
	TestEqual(TEXT("another port is another channel"), UEEOSPlatformLobbies::MakeTravelAddress(Old(Before, DefaultPort), Host, OtherPort), Old(Host, OtherPort));

	// The form since 5.7
	const FString Bracketed = TEXT("[EOS:") + Host + TEXT("]");
	TestEqual(TEXT("brackets stay"), UEEOSPlatformLobbies::MakeTravelAddress(TEXT("[EOS:") + Before + TEXT("]"), Host, DefaultPort), Bracketed);
	TestEqual(TEXT("another port follows the brackets"), UEEOSPlatformLobbies::MakeTravelAddress(TEXT("[EOS:") + Before + TEXT("]"), Host, OtherPort), FString::Printf(TEXT("%s:%d"), *Bracketed, OtherPort));
	TestEqual(TEXT("without brackets the engine would take EOS for a protocol"), UEEOSPlatformLobbies::MakeTravelAddress(TEXT("EOS:") + Before, Host, DefaultPort), Bracketed);

	// When the engine does not resolve the lobby, the engine version decides about the form.
	TestTrue(TEXT("the host is in it in any case"), UEEOSPlatformLobbies::MakeTravelAddress(FString(), Host, DefaultPort).Contains(TEXT("EOS:") + Host));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSPlatformLobbyProblemsTest,
	"UnrealExtendedEOS.Platform.Lobbies.Problems",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSPlatformLobbyProblemsTest::RunTest(const FString& Parameters)
{
	const auto TestProblem = [this](EEOSOperationCode Code, const TCHAR* NativeResult, const TCHAR* SDKResult, const TCHAR* Expected)
	{
		FEEOSOperationOutcome Outcome;
		Outcome.Operation = TEXT("JoinLobby");
		Outcome.Code = Code;
		Outcome.NativeResult = NativeResult;
		Outcome.SDKResult = SDKResult;
		const FEFResult Problem = UEEOSPlatformLobbies::MakeProblem(Outcome);
		TestTrue(*FString::Printf(TEXT("'%s', '%s' means %s (%s)"), NativeResult, SDKResult, Expected, *Problem.ToString()), !Problem.IsSuccess() && Problem.HasCode(Expected));
		TestFalse(TEXT("there is always a message"), Problem.Message.IsEmpty());
	};

	// What the plugin found out itself
	TestProblem(EEOSOperationCode::Busy, TEXT(""), TEXT(""), EFPlatformResultCodes::Busy);
	TestProblem(EEOSOperationCode::LobbyFull, TEXT(""), TEXT(""), EFPlatformResultCodes::LobbyFull);
	TestProblem(EEOSOperationCode::IdentityUnavailable, TEXT(""), TEXT(""), EFPlatformResultCodes::NotSignedIn);
	TestProblem(EEOSOperationCode::Canceled, TEXT(""), TEXT(""), EFResultCodes::Cancelled);
	// What the online subsystem's join says
	TestProblem(EEOSOperationCode::NativeFailure, TEXT("SessionIsFull"), TEXT(""), EFPlatformResultCodes::LobbyFull);
	TestProblem(EEOSOperationCode::NativeFailure, TEXT("SessionDoesNotExist"), TEXT(""), EFPlatformResultCodes::NotFound);
	TestProblem(EEOSOperationCode::NativeFailure, TEXT("UnknownError"), TEXT(""), EFResultCodes::Failed);
	// What the SDK says
	TestProblem(EEOSOperationCode::NativeFailure, TEXT(""), TEXT("EOS_Lobby_TooManyPlayers"), EFPlatformResultCodes::LobbyFull);
	TestProblem(EEOSOperationCode::NativeFailure, TEXT(""), TEXT("EOS_NotFound"), EFPlatformResultCodes::NotFound);
	TestProblem(EEOSOperationCode::NativeFailure, TEXT(""), TEXT("EOS_Lobby_NotOwner"), EFPlatformResultCodes::NotLobbyOwner);
	TestProblem(EEOSOperationCode::NativeFailure, TEXT(""), TEXT("EOS_Lobby_NoPermission"), EFPlatformResultCodes::LobbyLocked);

	FEEOSOperationOutcome Fine;
	Fine.Code = EEOSOperationCode::Succeeded;
	TestTrue(TEXT("a success is none"), UEEOSPlatformLobbies::MakeProblem(Fine).IsSuccess());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSLobbyChangesTest,
	"UnrealExtendedEOS.Lobbies.Changes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSLobbyChangesTest::RunTest(const FString& Parameters)
{
	FEEOSLobbyChanges Changes;
	TestTrue(TEXT("nothing to change"), Changes.IsEmpty());
	Changes.Permission = EEOSLobbyPermission::Public;
	Changes.Attributes.Add(TEXT("MAP"), TEXT("Harbor"));
	Changes.Attributes.Add(TEXT("MODE"), TEXT("Duel"));

	FEEOSLobbyChanges Later;
	Later.MaxMembers = 8;
	Later.Attributes.Add(TEXT("MAP"), TEXT("Desert"));
	Later.Attributes.Add(TEXT("MODE"), FString());
	Later.MemberAttributes.Add(TEXT("READY"), TEXT("yes"));
	Changes.Append(Later);

	TestTrue(TEXT("what only the earlier ones change stays"), Changes.Permission.IsSet() && Changes.Permission.GetValue() == EEOSLobbyPermission::Public);
	TestTrue(TEXT("what only the later ones change is added"), Changes.MaxMembers.Get(0) == 8 && Changes.MemberAttributes.FindRef(TEXT("READY")) == TEXT("yes"));
	TestEqual(TEXT("the later value wins"), Changes.Attributes.FindRef(TEXT("MAP")), FString(TEXT("Desert")));
	TestTrue(TEXT("a removal stays one"), Changes.Attributes.Contains(TEXT("MODE")) && Changes.Attributes.FindRef(TEXT("MODE")).IsEmpty());

	FEEOSLobbyChanges OnlyRemoval;
	OnlyRemoval.Attributes.Add(TEXT("MAP"), FString());
	TestFalse(TEXT("removing something is a change"), OnlyRemoval.IsEmpty());
	return true;
}

// ═══════════════════════════════════════════════════════════════════════════
// Mapping helpers
// ═══════════════════════════════════════════════════════════════════════════

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSPlatformIngestAmountsTest,
	"UnrealExtendedEOS.Platform.Helpers.IngestAmounts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSPlatformIngestAmountsTest::RunTest(const FString& Parameters)
{
	TArray<FEFStatUpdate> Updates;
	const auto Add = [&Updates](const TCHAR* Id, const TCHAR* ProviderId, int64 Value, EEFStatUpdateMode Mode)
	{
		FEFStatUpdate& Update = Updates.AddDefaulted_GetRef();
		Update.Id = FName(Id);
		Update.ProviderId = ProviderId;
		Update.Value = Value;
		Update.Mode = Mode;
	};

	Add(TEXT("Kills"), TEXT("kills"), 5, EEFStatUpdateMode::Set);
	Add(TEXT("Kills"), TEXT("KILLS"), 3, EEFStatUpdateMode::Increment);
	Add(TEXT("Wins"), TEXT(""), 2, EEFStatUpdateMode::Increment);
	Add(TEXT("Gold"), TEXT("GOLD"), 10000000000LL, EEFStatUpdateMode::Set);
	Add(TEXT("Debt"), TEXT("DEBT"), -10000000000LL, EEFStatUpdateMode::Increment);
	Add(TEXT("Debt"), TEXT("DEBT"), -10000000000LL, EEFStatUpdateMode::Increment);
	Add(TEXT("Best"), TEXT("BEST"), 7, EEFStatUpdateMode::Increment);
	Add(TEXT("Best"), TEXT("BEST"), 4, EEFStatUpdateMode::Set);

	const TMap<FString, int32> Amounts = EEOSPlatform::ToIngestAmounts(Updates);
	TestEqual(TEXT("one amount per stat"), Amounts.Num(), 5);
	TestEqual(TEXT("an increment adds to an earlier set of the same stat, whatever its case"), Amounts.FindRef(TEXT("KILLS")), 8);
	TestEqual(TEXT("the game id is used when there is no provider id"), Amounts.FindRef(TEXT("WINS")), 2);
	TestEqual(TEXT("large values clamp to int32"), Amounts.FindRef(TEXT("GOLD")), TNumericLimits<int32>::Max());
	TestEqual(TEXT("large negative sums clamp to int32"), Amounts.FindRef(TEXT("DEBT")), TNumericLimits<int32>::Min());
	TestEqual(TEXT("a later set replaces an earlier increment"), Amounts.FindRef(TEXT("BEST")), 4);
	for (const TPair<FString, int32>& Pair : Amounts)
	{
		TestTrue(*FString::Printf(TEXT("%s is upper case, as EOS stat names are"), *Pair.Key), Pair.Key.Equals(Pair.Key.ToUpper(), ESearchCase::CaseSensitive));
	}

	TestEqual(TEXT("ClampToInt32 keeps small values"), EEOSPlatform::ClampToInt32(-42), -42);
	TestEqual(TEXT("ClampToInt32 clamps large values"), EEOSPlatform::ClampToInt32(TNumericLimits<int64>::Max()), TNumericLimits<int32>::Max());
	return true;
}

namespace EEOSPlatformTests
{
	/** Ranks 1..Num with scores Num*10 down to 10; the entry at LocalIndex is the local user (INDEX_NONE for nobody). */
	TArray<FEFLeaderboardEntry> MakeBoard(int32 Num, int32 LocalIndex)
	{
		TArray<FEFLeaderboardEntry> Board;
		for (int32 Index = 0; Index < Num; ++Index)
		{
			FEFLeaderboardEntry& Entry = Board.AddDefaulted_GetRef();
			Entry.Rank = Index + 1;
			Entry.UserId = FString::Printf(TEXT("user%d"), Index);
			Entry.Score = (Num - Index) * 10;
			Entry.bIsLocalUser = Index == LocalIndex;
		}
		return Board;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEEOSPlatformLeaderboardHelpersTest,
	"UnrealExtendedEOS.Platform.Helpers.Leaderboards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
)

bool FEEOSPlatformLeaderboardHelpersTest::RunTest(const FString& Parameters)
{
	using EEOSPlatformTests::MakeBoard;

	// SliceAroundUser
	{
		const TArray<FEFLeaderboardEntry> Middle = EEOSPlatform::SliceAroundUser(MakeBoard(20, 10), 5);
		if (TestEqual(TEXT("a window around a user in the middle has Count entries"), Middle.Num(), 5))
		{
			TestEqual(TEXT("the window is centred on the user"), Middle[2].Rank, 11);
			TestTrue(TEXT("the user is in the window"), Middle[2].bIsLocalUser);
		}

		const TArray<FEFLeaderboardEntry> Top = EEOSPlatform::SliceAroundUser(MakeBoard(20, 0), 5);
		if (TestEqual(TEXT("a window around the leader has Count entries"), Top.Num(), 5))
		{
			TestEqual(TEXT("the window starts at rank 1"), Top[0].Rank, 1);
		}

		const TArray<FEFLeaderboardEntry> Bottom = EEOSPlatform::SliceAroundUser(MakeBoard(20, 19), 5);
		if (TestEqual(TEXT("a window around the last entry has Count entries"), Bottom.Num(), 5))
		{
			TestEqual(TEXT("the window ends at the last rank"), Bottom.Last().Rank, 20);
		}

		TestEqual(TEXT("a short board is returned whole"), EEOSPlatform::SliceAroundUser(MakeBoard(3, 1), 10).Num(), 3);
		TestEqual(TEXT("no window without the user"), EEOSPlatform::SliceAroundUser(MakeBoard(20, INDEX_NONE), 5).Num(), 0);
	}

	// RankByScore
	{
		TArray<FEFLeaderboardEntry> Friends = MakeBoard(6, 5);
		Algo::Reverse(Friends);
		EEOSPlatform::RankByScore(Friends, 3);
		if (TestEqual(TEXT("at most Count entries are kept"), Friends.Num(), 3))
		{
			TestEqual(TEXT("the best score ranks first"), Friends[0].Score, int64(60));
			TestEqual(TEXT("ranks are numbered from 1"), Friends[0].Rank, 1);
			TestEqual(TEXT("ranks follow the scores"), Friends[1].Rank, 2);
			TestTrue(TEXT("the local user replaces the last entry kept"), Friends[2].bIsLocalUser);
			TestEqual(TEXT("the local user keeps their rank"), Friends[2].Rank, 6);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
