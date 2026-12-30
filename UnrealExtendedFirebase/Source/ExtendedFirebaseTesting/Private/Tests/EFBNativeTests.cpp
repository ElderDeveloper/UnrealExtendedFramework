// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFBAppSubsystem.h"
#include "EFBDatabaseSubsystem.h"
#include "EFBFirestoreSubsystem.h"
#include "EFBLog.h"
#include "EFBStorageSubsystem.h"
#include "EFBTestHarness.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBNativeRegistryAndPieReuseTest,
	"UnrealExtendedFirebase.Native.RegistryAndPieReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBNativeRegistryAndPieReuseTest::RunTest(const FString& Parameters)
{
	if (!EFBLog::IsNativeSdkCompiledIn())
	{
		// No-SDK build: requesting Native must gracefully fall back to Rest without crashing (§4.3)
		FEFBTestGameInstance Harness(nullptr, EEFBActiveBackend::Native);
		UEFBAppSubsystem* App = Harness.Get<UEFBAppSubsystem>();
		TestNotNull(TEXT("App exists"), App);
		if (App)
		{
			TestEqual(TEXT("No-SDK build falls back to Rest"), App->GetActiveBackend(), EEFBActiveBackend::Rest);
		}
		return true;
	}

	TestTrue(TEXT("Compiled SDK version >= 14.2.0 (140200)"), EFBLog::GetCompiledSdkVersion() >= 140200);

	// Two consecutive GameInstance lifecycles simulate PIE restart reusing the native firebase::App (§4.5)
	for (int32 Cycle = 0; Cycle < 2; ++Cycle)
	{
		FEFBTestGameInstance Harness(nullptr, EEFBActiveBackend::Native);
		UEFBAppSubsystem* App = Harness.Get<UEFBAppSubsystem>();
		UEFBFirestoreSubsystem* Fs = Harness.Get<UEFBFirestoreSubsystem>();
		UEFBDatabaseSubsystem* Db = Harness.Get<UEFBDatabaseSubsystem>();
		UEFBStorageSubsystem* Storage = Harness.Get<UEFBStorageSubsystem>();
		TestNotNull(TEXT("App"), App);
		TestNotNull(TEXT("Firestore"), Fs);
		TestNotNull(TEXT("Database"), Db);
		TestNotNull(TEXT("Storage"), Storage);
		if (!App || !Fs || !Db || !Storage) return false;

		TestEqual(TEXT("Active back end is Native"), App->GetActiveBackend(), EEFBActiveBackend::Native);

		// Force lazy native backend creation through capabilities or harmless validation path
		FEFBError PathErr;
		Fs->GetDocument(TEXT("invalid_odd_path"), [&](const FEFBError& E, const FEFBDocument&) { PathErr = E; });
		Harness.PumpTicks(4);
		TestEqual(TEXT("Validation runs before native SDK"), PathErr.Result.Code, FString(EFBResultCodes::InvalidArgument));

		FEFBAppOptions Mismatch = App->GetActiveOptions();
		Mismatch.ProjectId = TEXT("demo-other-project");
		App->ConfigureForTesting(Mismatch, nullptr, EEFBActiveBackend::Native);
		TestEqual(TEXT("A cached app cannot serve another project"), App->GetActiveBackend(), EEFBActiveBackend::Rest);

		Harness.Shutdown();
		Harness.PumpTicks(4);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBNativeMisuseChecksBeforeSdkTest,
	"UnrealExtendedFirebase.Native.MisuseChecksBeforeSdk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBNativeMisuseChecksBeforeSdkTest::RunTest(const FString& Parameters)
{
	const EEFBActiveBackend TargetBackend = EFBLog::IsNativeSdkCompiledIn() ? EEFBActiveBackend::Native : EEFBActiveBackend::Rest;
	FEFBTestGameInstance Harness(nullptr, TargetBackend);
	UEFBFirestoreSubsystem* Fs = Harness.Get<UEFBFirestoreSubsystem>();
	UEFBDatabaseSubsystem* Db = Harness.Get<UEFBDatabaseSubsystem>();
	UEFBStorageSubsystem* Storage = Harness.Get<UEFBStorageSubsystem>();
	if (!Fs || !Db || !Storage) return false;

	auto ExpectInvalidArg = [this, &Harness](const TCHAR* Label, const FEFBError& Err)
	{
		TestEqual(Label, Err.Result.Code, FString(EFBResultCodes::InvalidArgument));
	};

	// 1. Firestore odd document path & reserved id (__name__)
	FEFBError Err1, Err2, Err3, Err4, Err5, Err6;
	Fs->GetDocument(TEXT("players"), [&](const FEFBError& E, const FEFBDocument&) { Err1 = E; });
	Fs->GetDocument(TEXT("players/__reserved__"), [&](const FEFBError& E, const FEFBDocument&) { Err2 = E; });

	// 2. Nested array directly inside array (§6.5)
	TMap<FString, FEFBValue> NestedArrFields;
	NestedArrFields.Add(TEXT("bad"), FEFBValue::MakeArray({ FEFBValue::MakeArray({ FEFBValue::MakeInt64(1) }) }));
	Fs->SetDocument(TEXT("players/u1"), NestedArrFields, [&](const FEFBError& E) { Err3 = E; });

	// 3. Cursor longer than OrderByFields (§6.5, SDK throws std::invalid_argument if not caught first!)
	FEFBFirestoreQuery BadCursorQ = FEFBFirestoreQuery::Collection(TEXT("players"))
		.OrderBy(TEXT("score"))
		.StartAt({ FEFBValue::MakeInt64(10), FEFBValue::MakeInt64(20) });
	Fs->RunQuery(BadCursorQ, [&](const FEFBError& E, const FEFBQueryResult&) { Err4 = E; });

	// 4. In filter with > 30 values & NotIn with > 10 values
	TArray<FEFBValue> TooManyIn;
	for (int32 i = 0; i < 31; ++i) TooManyIn.Add(FEFBValue::MakeInt64(i));
	Fs->RunQuery(FEFBFirestoreQuery::Collection(TEXT("players")).WhereField(TEXT("id"), EEFBFilterOp::In, FEFBValue::MakeArray(TooManyIn)),
		[&](const FEFBError& E, const FEFBQueryResult&) { Err5 = E; });

	TArray<FEFBValue> TooManyNotIn;
	for (int32 i = 0; i < 11; ++i) TooManyNotIn.Add(FEFBValue::MakeInt64(i));
	Fs->RunQuery(FEFBFirestoreQuery::Collection(TEXT("players")).WhereField(TEXT("id"), EEFBFilterOp::NotIn, FEFBValue::MakeArray(TooManyNotIn)),
		[&](const FEFBError& E, const FEFBQueryResult&) { Err6 = E; });

	// 5. RTDB forbidden key chars & shallow+limit conflict
	FEFBError DbErr1, DbErr2;
	Db->GetValue(TEXT("bad.key$path"), [&](const FEFBError& E, const FEFBDatabaseSnapshot&) { DbErr1 = E; });
	FEFBDatabaseQuery BadDbQ;
	BadDbQ.bShallow = true;
	BadDbQ.LimitToFirst = 5;
	Db->Query(TEXT("scores"), BadDbQ, [&](const FEFBError& E, const FEFBDatabaseSnapshot&) { DbErr2 = E; });

	// 6. Storage forbidden object names
	FEFBError StErr1, StErr2;
	Storage->DeleteObject(TEXT(".well-known/acme-challenge/token"), [&](const FEFBError& E) { StErr1 = E; });
	Storage->DeleteObject(TEXT("saves/bad:name.bin"), [&](const FEFBError& E) { StErr2 = E; });

	Harness.PumpTicks(8);

	ExpectInvalidArg(TEXT("Firestore odd path"), Err1);
	ExpectInvalidArg(TEXT("Firestore reserved doc id"), Err2);
	ExpectInvalidArg(TEXT("Firestore nested array"), Err3);
	ExpectInvalidArg(TEXT("Firestore cursor longer than orderBy"), Err4);
	ExpectInvalidArg(TEXT("Firestore IN > 30 values"), Err5);
	ExpectInvalidArg(TEXT("Firestore NOT_IN > 10 values"), Err6);
	ExpectInvalidArg(TEXT("RTDB forbidden key chars"), DbErr1);
	ExpectInvalidArg(TEXT("RTDB shallow + limit conflict"), DbErr2);
	ExpectInvalidArg(TEXT("Storage .well-known/acme-challenge"), StErr1);
	ExpectInvalidArg(TEXT("Storage Windows reserved char"), StErr2);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
