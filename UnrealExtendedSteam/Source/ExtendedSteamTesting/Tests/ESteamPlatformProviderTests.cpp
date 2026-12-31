// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "ExtendedSteamSharedModule.h"
#include "Platform/EFPlatformProvider.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Platform/ESteamPlatformLobbies.h"
#include "Platform/ESteamPlatformProvider.h"
#include "Result/EFResult.h"
#include "Testing/EFTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESteamPlatformUploadExpiryTest,
	"UnrealExtendedSteam.Platform.ScoreDispatchDeadline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESteamPlatformUploadExpiryTest::RunTest(const FString& Parameters)
{
	// Keep this independent of both the client and the ticker. The upload FIFO can
	// drain before the timeout tick, after it or during a reentrant shutdown.
	UESteamPlatformProvider* Provider = NewObject<UESteamPlatformProvider>(NewObject<UGameInstance>());
	auto First = Provider->MakeCall(UESteamPlatformProvider::EWait::UploadScore, TEXT("A"));
	auto Next = Provider->MakeCall(UESteamPlatformProvider::EWait::UploadScore, TEXT("A"));
	const int64 FirstId = First.Id;
	const int64 NextId = Next.Id;
	int32 TimeoutCount = 0;
	First.OnResult = [&TimeoutCount](const FEFResult& Result) { TimeoutCount += Result.IsTimedOut() ? 1 : 0; };
	Provider->PendingCalls.Add(MoveTemp(First));
	Provider->PendingCalls.Add(MoveTemp(Next));
	TestTrue(TEXT("a pending score can be sent"), Provider->CanDispatchScore(FirstId));
	Provider->PendingCalls[0].DeadlineSeconds = 0.0;
	TestFalse(TEXT("an expired score cannot start before the ticker runs"), Provider->CanDispatchScore(FirstId));
	Provider->TickTimeouts(0.f);
	TestEqual(TEXT("the provider answers the expired score once"), TimeoutCount, 1);
	TestFalse(TEXT("the removed call cannot start later"), Provider->CanDispatchScore(FirstId));
	TestTrue(TEXT("a different score on the same board remains live"), Provider->CanDispatchScore(NextId));
	Provider->bShuttingDown = true;
	TestFalse(TEXT("shutdown blocks unsent writes"), Provider->CanDispatchScore(NextId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESteamPlatformProviderOfflineTest,
	"UnrealExtendedSteam.Platform.OfflineProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESteamPlatformProviderOfflineTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UESteamPlatformProvider* Provider = Game.GetSubsystem<UESteamPlatformProvider>();
	if (!TestNotNull(TEXT("The Steam platform provider exists in a game instance"), Provider))
	{
		return false;
	}

	TestEqual(TEXT("The provider is named Steam"), Provider->GetProviderName().ToString(), FString(TEXT("Steam")));
	if (UEFPlatformSubsystem* Platform = Game.GetSubsystem<UEFPlatformSubsystem>())
	{
		TestTrue(TEXT("The provider registered with the platform subsystem"), Platform->FindProvider(UESteamPlatformProvider::ProviderName) == Provider);
	}
	else
	{
		AddError(TEXT("The platform subsystem does not exist in the test game instance"));
	}

	const bool bSteamUp = FExtendedSteamSharedModule::IsModuleAvailable()
		&& FExtendedSteamSharedModule::Get().IsSteamClientInitialized();
	if (bSteamUp)
	{
		// Steam is live on this machine: only check what holds either way, and touch nothing on the account.
		TestEqual(TEXT("The local user reports the Steam provider"), Provider->GetLocalUser().Provider.ToString(), FString(TEXT("Steam")));
		return true;
	}

	for (const EEFPlatformFeature Feature : EFPlatform::AllFeatures())
	{
		TestFalse(*FString::Printf(TEXT("%s is unavailable without the Steam client"), EFPlatform::FeatureToString(Feature)),
			Provider->IsFeatureAvailable(Feature));
	}

	const FEFPlatformUser User = Provider->GetLocalUser();
	TestEqual(TEXT("The local user reports the Steam provider"), User.Provider.ToString(), FString(TEXT("Steam")));
	TestFalse(TEXT("No Steam user is signed in"), User.bSignedIn);
	TestTrue(TEXT("No Steam user id is reported"), User.UserId.IsEmpty());

	// Every call answers exactly once, before it returns, with NotAvailable from Steam.
	TArray<FEFResult> Results;
	const auto OnResult = [&Results](const FEFResult& Result) { Results.Add(Result); };

	Provider->UnlockAchievement(TEXT("ACH_ESTEST"), OnResult);
	Provider->SetAchievementProgress(TEXT("ACH_ESTEST"), 0.5f, OnResult);
	Provider->QueryAchievements([&Results](const FEFResult& Result, const TArray<FEFAchievementState>&) { Results.Add(Result); });

	FEFStatUpdate Update;
	Update.ProviderId = TEXT("estest_stat");
	Update.Value = 1;
	Update.Mode = EEFStatUpdateMode::Increment;
	Provider->UpdateStats(TArray<FEFStatUpdate>{ Update }, OnResult);
	Provider->QueryStats(TArray<FString>{ FString(TEXT("estest_stat")) }, [&Results](const FEFResult& Result, const TArray<FEFStatValue>&) { Results.Add(Result); });

	Provider->SubmitScore(TEXT("estest_board"), 42, OnResult);
	Provider->QueryLeaderboard(TEXT("estest_board"), EEFLeaderboardRange::Top, 10,
		[&Results](const FEFResult& Result, const TArray<FEFLeaderboardEntry>&) { Results.Add(Result); });

	Provider->WriteCloudFile(TEXT("estest_file.bin"), TArray<uint8>{ 1, 2, 3 }, OnResult);
	OnResult(Provider->WriteCloudFileNow(TEXT("estest_file.bin"), TArray<uint8>{ 1, 2, 3 }));
	Provider->ReadCloudFile(TEXT("estest_file.bin"), [&Results](const FEFResult& Result, const TArray<uint8>&) { Results.Add(Result); });
	Provider->DeleteCloudFile(TEXT("estest_file.bin"), OnResult);
	Provider->ListCloudFiles([&Results](const FEFResult& Result, const TArray<FEFCloudFileInfo>&) { Results.Add(Result); });

	TMap<FString, FString> Properties;
	Properties.Add(TEXT("estest_key"), TEXT("value"));
	Provider->SetPresence(TEXT("Testing"), Properties, OnResult);

	const FString LobbyId(TEXT("109775240917826312"));
	const FString UserId(TEXT("76561198000000000"));
	const auto OnLobby = [&Results](const FEFResult& Result, const FEFLobbyInfo&) { Results.Add(Result); };
	Provider->CreateLobby(FEFLobbySettings(), OnLobby);
	Provider->FindLobbies(FEFLobbySearch(), [&Results](const FEFResult& Result, const TArray<FEFLobbyInfo>&) { Results.Add(Result); });
	Provider->QueryLobby(LobbyId, OnLobby);
	Provider->JoinLobby(LobbyId, OnLobby);
	Provider->UpdateLobby(LobbyId, FEFLobbyUpdate(), OnResult);
	Provider->SetLobbyMemberAttributes(LobbyId, Properties, OnResult);
	Provider->KickLobbyMember(LobbyId, UserId, OnResult);
	Provider->PromoteLobbyMember(LobbyId, UserId, OnResult);
	Provider->InviteToLobby(LobbyId, UserId, OnResult);
	Provider->ShowLobbyInviteUI(LobbyId, OnResult);

	// 23 calls above: three achievement, two stat, two leaderboard, five cloud, one presence, ten lobby.
	TestEqual(TEXT("Every call answered exactly once"), Results.Num(), 23);
	for (int32 Index = 0; Index < Results.Num(); ++Index)
	{
		const FEFResult& Result = Results[Index];
		TestFalse(*FString::Printf(TEXT("Call %d failed without Steam"), Index), Result.IsSuccess());
		TestEqual(*FString::Printf(TEXT("Call %d is answered by Steam"), Index), Result.Source.ToString(), FString(TEXT("Steam")));
		TestTrue(*FString::Printf(TEXT("Call %d reports NotAvailable (%s)"), Index, *Result.ToString()), Result.HasCode(EFResultCodes::NotAvailable));
	}
	TestEqual(TEXT("No call is left waiting for Steam"), Provider->GetPendingCallCount(), 0);

	// Without Steam the user is in no lobby, so leaving one has nothing left to do.
	TOptional<FEFResult> Left;
	Provider->LeaveLobby(LobbyId, [&Left](const FEFResult& Result) { Left = Result; });
	TestTrue(TEXT("Leaving a lobby succeeds"), Left.IsSet() && Left->IsSuccess());
	FEFLobbyInfo Lobby;
	TestFalse(TEXT("The user is in no lobby"), Provider->GetLobby(LobbyId, Lobby));
	TestTrue(TEXT("A game without Steam has no Steam address"), Provider->GetListenServerAddress().IsEmpty());
	TestEqual(TEXT("Steam lobbies hold up to 250 players"), Provider->GetMaxLobbyMembers(), 250);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESteamPlatformLobbyRulesTest,
	"UnrealExtendedSteam.Platform.LobbyRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESteamPlatformLobbyRulesTest::RunTest(const FString& Parameters)
{
	// The command line of a game that Steam starts because the user accepted an invite.
	const FString LobbyId(TEXT("109775240917826312"));
	TestEqual(TEXT("The lobby on the command line is found"),
		UESteamPlatformLobbies::FindLobbyOnCommandLine(TEXT("MyGame.exe -windowed +connect_lobby 109775240917826312 -log")).ToString(), LobbyId);
	TestEqual(TEXT("Also at the end"), UESteamPlatformLobbies::FindLobbyOnCommandLine(TEXT("+connect_lobby 109775240917826312")).ToString(), LobbyId);
	TestFalse(TEXT("Other command lines name no lobby"), UESteamPlatformLobbies::FindLobbyOnCommandLine(TEXT("MyGame.exe -log")).IsValid());
	TestFalse(TEXT("Neither does an empty one"), UESteamPlatformLobbies::FindLobbyOnCommandLine(TEXT("")).IsValid());
	TestFalse(TEXT("A server address is not a lobby"), UESteamPlatformLobbies::FindLobbyOnCommandLine(TEXT("+connect 127.0.0.1:7777")).IsValid());
	TestFalse(TEXT("Text is not a lobby id"), UESteamPlatformLobbies::FindLobbyOnCommandLine(TEXT("+connect_lobby soon")).IsValid());

	// Why a join failed, in the platform layer's codes.
	const auto TestProblem = [this](EESteamLobbyEnterResponse Response, const TCHAR* Code)
	{
		const FEFResult Problem = UESteamPlatformLobbies::MakeEnterProblem(Response);
		TestFalse(*FString::Printf(TEXT("Response %d is a failure"), static_cast<int32>(Response)), Problem.IsSuccess());
		TestTrue(*FString::Printf(TEXT("Response %d means %s (%s)"), static_cast<int32>(Response), Code, *Problem.ToString()), Problem.HasCode(Code));
		TestEqual(TEXT("Steam is named as the source"), Problem.Source.ToString(), FString(TEXT("Steam")));
	};
	TestProblem(EESteamLobbyEnterResponse::DoesntExist, EFPlatformResultCodes::NotFound);
	TestProblem(EESteamLobbyEnterResponse::NotAllowed, EFPlatformResultCodes::LobbyLocked);
	TestProblem(EESteamLobbyEnterResponse::Full, EFPlatformResultCodes::LobbyFull);
	TestProblem(EESteamLobbyEnterResponse::Banned, EFPlatformResultCodes::LobbyKicked);
	TestProblem(EESteamLobbyEnterResponse::Limited, EFResultCodes::Failed);
	TestProblem(EESteamLobbyEnterResponse::Error, EFResultCodes::Failed);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
