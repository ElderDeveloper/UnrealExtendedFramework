// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "EEOSSanctionsTestObserver.h"
#include "Engine/GameInstance.h"
#include "Misc/ScopeExit.h"
#include "Sanctions/EEOSSanctionsSubsystem.h"
#include "Shared/EEOSSettings.h"

#if WITH_DEV_AUTOMATION_TESTS
// The answers are supplied by the tests; nothing here asks EOS.

struct FEEOSSanctionsTestAccess
{
	/** What the EOS callback does with its answer. */
	static void Answer(UEEOSSanctionsSubsystem* Subsystem, const FString& Player, bool bWorked, const TArray<FEEOSSanction>& Sanctions,
		bool bMayPass = false, int32 Retries = 0)
	{
		UEEOSSanctionsSubsystem::FCheckRequest Request;
		Request.ProductUserId = Player;
		Request.Retries = Retries;
		Subsystem->HandleCheckAnswer(Request, bWorked, Sanctions, bWorked ? FString() : FString(TEXT("EOS_TimedOut")), bMayPass);
	}
	static void Shutdown(UEEOSSanctionsSubsystem* Subsystem) { Subsystem->BeginEOSShutdown(); }
};

namespace
{
	FEEOSSanction MakeSanction(const TCHAR* Id, const FTimespan& Remaining)
	{
		FEEOSSanction Sanction;
		Sanction.SanctionId = Id;
		Sanction.Action = TEXT("BAN");
		Sanction.TimeExpires = FDateTime::UtcNow() + Remaining;
		return Sanction;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSSanctionsPerPlayerTest,
	"UnrealExtendedEOS.Sanctions.PlayersStayApart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEEOSSanctionsPerPlayerTest::RunTest(const FString&)
{
	using FAccess = FEEOSSanctionsTestAccess;
	UEEOSSanctionsSubsystem* Sanctions = NewObject<UEEOSSanctionsSubsystem>(NewObject<UGameInstance>());
	UEEOSSanctionsTestObserver* Observer = NewObject<UEEOSSanctionsTestObserver>();
	Sanctions->OnSanctionCheckCompleted.AddDynamic(Observer, &UEEOSSanctionsTestObserver::Completed);
	Sanctions->OnSanctionsQueried.AddDynamic(Observer, &UEEOSSanctionsTestObserver::Queried);

	TestTrue(TEXT("nothing is known about a player nobody checked"), Sanctions->GetSanctionCheck(TEXT("0002a")).Status == EEOSSanctionStatus::Unknown);

	FAccess::Answer(Sanctions, TEXT("0002a"), true, { MakeSanction(TEXT("ban"), FTimespan::FromHours(1)) });
	FAccess::Answer(Sanctions, TEXT("0002b"), false, {});
	TestTrue(TEXT("a failed check of another player does not carry the first one's ban"),
		Observer->QueriedPlayers.Num() == 2 && Observer->QueriedPlayers[1] == TEXT("0002b") && !Observer->bLastQueriedSuccess && Observer->LastQueried.IsEmpty());
	TestTrue(TEXT("it is unknown, not clean"), Observer->Checks.Num() == 2 && Observer->Checks[1].Status == EEOSSanctionStatus::Unknown
		&& Observer->Checks[1].Error == TEXT("EOS_TimedOut"));
	TestTrue(TEXT("the first player's result stays"), Sanctions->IsPlayerSanctioned(TEXT("0002a")) && !Sanctions->IsPlayerSanctioned(TEXT("0002b")));
	TestEqual(TEXT("a composite net id finds the same player"), Sanctions->GetPlayerSanctionCount(TEXT("epic|0002a")), 1);

	FAccess::Answer(Sanctions, TEXT("0002a"), false, {});
	TestTrue(TEXT("a failed check does not take a known ban back"), Observer->Checks.Last().Status == EEOSSanctionStatus::Sanctioned
		&& Observer->LastQueried.Num() == 1 && !Observer->bLastQueriedSuccess);
	FAccess::Answer(Sanctions, TEXT("0002a"), true, {});
	TestTrue(TEXT("a check that works does"), Sanctions->GetSanctionCheck(TEXT("0002a")).Status == EEOSSanctionStatus::Clean);
	FAccess::Answer(Sanctions, TEXT("0002a"), false, {});
	TestTrue(TEXT("a player who was clean is unknown once a check fails"), Sanctions->GetSanctionCheck(TEXT("0002a")).Status == EEOSSanctionStatus::Unknown);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSSanctionsExpiryTest,
	"UnrealExtendedEOS.Sanctions.ExpiredOnesDoNotCount",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEEOSSanctionsExpiryTest::RunTest(const FString&)
{
	UEEOSSanctionsSubsystem* Sanctions = NewObject<UEEOSSanctionsSubsystem>(NewObject<UGameInstance>());
	FEEOSSanction Permanent = MakeSanction(TEXT("forever"), FTimespan::FromHours(-5));
	Permanent.bIsPermanent = true;
	FEEOSSanctionsTestAccess::Answer(Sanctions, TEXT("0002a"), true, { MakeSanction(TEXT("over"), FTimespan::FromHours(-1)) });
	TestTrue(TEXT("a sanction that ended since does not ban"), Sanctions->GetSanctionCheck(TEXT("0002a")).Status == EEOSSanctionStatus::Clean);
	FEEOSSanctionsTestAccess::Answer(Sanctions, TEXT("0002a"), true, { MakeSanction(TEXT("over"), FTimespan::FromHours(-1)), Permanent });
	FEEOSSanction Found;
	TestTrue(TEXT("a permanent one does"), Sanctions->IsPlayerSanctioned(TEXT("0002a")) && Sanctions->GetPlayerSanctionCount(TEXT("0002a")) == 1
		&& Sanctions->GetPlayerSanctionById(TEXT("0002a"), TEXT("forever"), Found) && !Sanctions->GetPlayerSanctionById(TEXT("0002a"), TEXT("over"), Found));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSSanctionsAnswerTest,
	"UnrealExtendedEOS.Sanctions.OneAnswerPerCheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEEOSSanctionsAnswerTest::RunTest(const FString&)
{
	UEEOSSettings* Settings = GetMutableDefault<UEEOSSettings>();
	const int32 PreviousRetries = Settings->SanctionCheckRetries;
	ON_SCOPE_EXIT { Settings->SanctionCheckRetries = PreviousRetries; };
	Settings->SanctionCheckRetries = 2; // In-memory only; never SaveConfig.

	UEEOSSanctionsSubsystem* Sanctions = NewObject<UEEOSSanctionsSubsystem>(NewObject<UGameInstance>());
	UEEOSSanctionsTestObserver* Observer = NewObject<UEEOSSanctionsTestObserver>();
	Sanctions->OnSanctionCheckCompleted.AddDynamic(Observer, &UEEOSSanctionsTestObserver::Completed);

	Sanctions->QueryActiveSanctions(FString());
	TestTrue(TEXT("a target without an id is answered at once"), Observer->Checks.Num() == 1 && Observer->Checks[0].Status == EEOSSanctionStatus::Unknown
		&& !Observer->Checks[0].Error.IsEmpty());
	FEEOSSanctionsTestAccess::Answer(Sanctions, TEXT("0002a"), false, {}, /*bMayPass*/ true, /*Retries*/ 2);
	TestEqual(TEXT("the last retry that fails is the answer"), Observer->Checks.Num(), 2);
	FEEOSSanctionsTestAccess::Answer(Sanctions, TEXT("0002a"), false, {}, /*bMayPass*/ false);
	TestEqual(TEXT("a failure that will not pass is answered without a retry"), Observer->Checks.Num(), 3);
	FEEOSSanctionsTestAccess::Answer(Sanctions, TEXT("0002a"), false, {}, /*bMayPass*/ true, /*Retries*/ 1);
	TestEqual(TEXT("a failure that may pass is not the answer yet"), Observer->Checks.Num(), 3);
	FEEOSSanctionsTestAccess::Shutdown(Sanctions); // Also keeps that retry from asking EOS after the test.
	FEEOSSanctionsTestAccess::Answer(Sanctions, TEXT("0002a"), true, {});
	TestEqual(TEXT("nothing is broadcast during shutdown"), Observer->Checks.Num(), 3);
	return true;
}
#endif // WITH_DEV_AUTOMATION_TESTS
