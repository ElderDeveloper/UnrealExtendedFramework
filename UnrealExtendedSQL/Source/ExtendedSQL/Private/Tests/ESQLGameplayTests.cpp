// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLEvents.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLLedger.h"
#include "ESQLSettings.h"
#include "ESQLSubsystem.h"
#include "ESQLText.h"
#include "Internationalization/Text.h"
#include "Testing/EFTestHelpers.h"

namespace ESQL::GameplayTests
{
	static bool Drain(const TSharedPtr<FESQLSession>& Session)
	{
		const double End = FPlatformTime::Seconds() + 5;
		do
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0);
		} while (Session->NumPending() && FPlatformTime::Seconds() < End);
		return Session->NumPending() == 0;
	}

	static bool Register(const TSharedPtr<FESQLSession>& Session)
	{
		return Session->LoadContract(TEXT("UPDATE sql_config SET value=value+:n WHERE key='a' AND value+:n>=0"),
			TEXT(R"({"id":"add","version":1,"mode":"write","expect_rows":[1],"parameters":[{"id":"p","name":"n","type":"int64"}]})")).IsSuccess();
	}

	static FESQLNamedCommand Add(int64 N)
	{
		FESQLNamedCommand Call;
		Call.Command = TEXT("add");
		Call.Inputs = UESQLRead::BindInteger(TEXT("n"), N);
		return Call;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLConfigTest, "UnrealExtendedSQL.Runtime.ConfigAndBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLConfigTest::RunTest(const FString&)
{
	using namespace ESQL::GameplayTests;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Id = TEXT("preferences");
	Profile.InitialSchema = UESQLSettings::Schema();
	Profile.Resident.Add({TEXT("sql_config"), {}, false});
	TSharedPtr<FESQLSession> Session;
	if (!Owner || !Owner->OpenSession(Profile, Session).IsSuccess() || !Register(Session)) return false;
	int32 Notices = 0;
	Session->WatchRow(TEXT("sql_config"), FESQLKey({ FESQLValue::Text(TEXT("a")) }),
		[&](int64, TConstArrayView<FESQLDelta>){ ++Notices; });
	const auto Value = [&](bool bDefault = false)
	{
		FESQLValue V;
		TestTrue(TEXT("Published value"), UESQLSettings::Lookup(*Session, TEXT("a"), V, bDefault));
		return V.IntegerValue;
	};
	TMap<FString, FESQLValue> Seed = {
		{TEXT("a"), FESQLValue::Integer(10)}, {TEXT("audio.volume"), FESQLValue::Real(.5)}, {TEXT("audio.name"), FESQLValue::Text(TEXT("01"))}};
	for (int32 I = 0; I < 40; ++I) Seed.Add(FString::Printf(TEXT("extra%d"), I), FESQLValue::Integer(I));
	auto* Apply = UESQLExecute::ApplyDefaults(Owner, Profile.Id, Seed);
	Apply->Activate();
	TestTrue(TEXT("Seed"), Drain(Session) && Apply->IsFinished() && Value() == 10);
	const auto Audio = UESQLSettings::ByPrefix(*Session, TEXT("audio."));
	TestTrue(TEXT("Typed prefix"), Audio.Num() == 2 && Audio.FindRef(TEXT("audio.name")).TextValue == TEXT("01"));
	auto* Override = UESQLExecute::SetConfig(Owner, Profile.Id, TEXT("a"), FESQLValue::Integer(7));
	Override->Activate();
	TestTrue(TEXT("Override"), Drain(Session) && Value() == 7);
	Seed[TEXT("a")] = FESQLValue::Integer(14);
	Seed[TEXT("audio.volume")] = FESQLValue::Real(.75);
	UESQLExecute::ApplyDefaults(Owner, Profile.Id, Seed)->Activate();
	TestTrue(TEXT("Patch preserves override and moves untouched default"), Drain(Session) && Value() == 7 && Value(true) == 14 &&
		UESQLSettings::GetSQLConfigFloat(Owner, Profile.Id, TEXT("audio.volume")) == .75);
	UESQLExecute::ResetConfig(Owner, Profile.Id, TEXT("a"))->Activate();
	TestTrue(TEXT("Reset uses updated seed"), Drain(Session) && Value() == 14);
	const int32 Before = Notices;
	auto* Batch = UESQLExecute::ExecuteBatch(Owner, Profile.Id, { Add(-1), Add(5) });
	Batch->Activate();
	TestTrue(TEXT("One publication"), Drain(Session) && Value() == 18 && Notices == Before + 1);
	int32 RolledBack = 0;
	auto Refused = [&](FESQLResult Result){ if (!Result.IsSuccess()) ++RolledBack; };
	Session->WriteBatch({ Add(10), Add(-50) }, Refused);
	Session->WriteBatch({ Add(10), FESQLNamedCommand() }, Refused);
	Seed[TEXT("a")] = FESQLValue::Text(TEXT("18"));
	FESQLCommand Invalid;
	UESQLSettings::Defaults(Seed, Invalid);
	Session->Write(MoveTemp(Invalid), Refused);
	TestTrue(TEXT("No partial writes, type changes or false events"), Drain(Session) && RolledBack == 3 && Value() == 18 && Notices == Before + 1);
	Owner->CloseSession(Profile.Id);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLEventsTest, "UnrealExtendedSQL.Runtime.EventReaders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLEventsTest::RunTest(const FString&)
{
	using namespace ESQL::GameplayTests;
	FESQLProfile Profile;
	Profile.Id = TEXT("readers");
	Profile.InitialSchema = FESQLLedger::Schema() + UESQLSettings::Schema() +
		TEXT("INSERT INTO sql_config VALUES ('a',1,1); CREATE TABLE events(id INTEGER PRIMARY KEY AUTOINCREMENT,type TEXT NOT NULL) STRICT;")
		TEXT("INSERT INTO events(type) VALUES('skip'),('earn'),('skip'),('skip'),('earn');");
	Profile.Resident.Add({TEXT("sql_config"), {}, false});
	TSharedPtr<FESQLSession> Session;
	if (!FESQLSession::Open(Profile, Session).IsSuccess() || !Register(Session)) return false;
	FESQLEventOptions Options;
	Options.Table = TEXT("events");
	Options.Reader = TEXT("rewards");
	Options.Types.Add(TEXT("earn"));
	Options.PageSize = 2;
	Options.bManualConfirmation = true;
	int32 Failures = 0;
	TArray<int64> Pages;
	auto Handler = [&](int64 Last, const TArray<FESQLRecord>& Page)
	{
		Pages.Add(Last);
		FESQLValue V;
		TestTrue(TEXT("Filtered page by column"), Page.Num() == 1 && UESQLRead::ReadField(Page[0], TEXT("type"), V) && V.TextValue == TEXT("earn"));
	};
	auto Error = [&](FESQLResult){ ++Failures; };
	auto Reader = FESQLEventConsumer::Subscribe(Session.ToSharedRef(), Options, Handler, Error);
	if (!TestTrue(TEXT("Manual confirmation blocks next page"), Reader && Drain(Session) && Pages == TArray<int64>{2})) return false;
	TestFalse(TEXT("Cannot skip pages"), Reader->Confirm(5));
	TestTrue(TEXT("Failed effect rolls back cursor"), Reader->Confirm(2, {Add(-5)}) && Drain(Session) && Failures == 1);
	Reader = FESQLEventConsumer::Subscribe(Session.ToSharedRef(), Options, Handler, Error);
	if (!TestTrue(TEXT("Resume unconfirmed page"), Reader && Drain(Session) && Pages == TArray<int64>{2,2})) return false;
	TestTrue(TEXT("Filtered pages advance without delivery"), Reader->Confirm(2, {Add(2)}) && Drain(Session) && Pages == TArray<int64>{2,2,5});
	TestTrue(TEXT("Confirm without effect"), Reader->Confirm(5) && Drain(Session));
	Reader->Stop();
	Options.bManualConfirmation = false;
	Reader = FESQLEventConsumer::Subscribe(Session.ToSharedRef(), Options, Handler, Error);
	FESQLValue Value;
	TestTrue(TEXT("No repeated effects on restart"), Reader && Drain(Session) && Pages.Num() == 3 &&
		UESQLSettings::Lookup(*Session, TEXT("a"), Value) && Value.IntegerValue == 3);
	Options.Reader = TEXT("statistics");
	Options.bStartNow = true;
	auto Second = FESQLEventConsumer::Subscribe(Session.ToSharedRef(), Options, Handler, Error);
	TestTrue(TEXT("Start at live edge"), Second && Drain(Session) && Pages.Num() == 3);
	FESQLCommand Insert;
	Insert.Statements.AddDefaulted_GetRef().Sql = TEXT("INSERT INTO events(type) VALUES('earn')");
	Session->Write(MoveTemp(Insert), [&](FESQLResult Result){ if (!Result.IsSuccess()) ++Failures; });
	TestTrue(TEXT("Independent readers catch up after idle"), Drain(Session) && Pages == TArray<int64>{2,2,5,6,6} && Failures == 1);
	if (Reader) Reader->Stop();
	if (Second) Second->Stop();
	Session->Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLTextTest, "UnrealExtendedSQL.Runtime.LocalizedText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLTextTest::RunTest(const FString&)
{
	FESQLRowRef Row;
	Row.Profile = TEXT("sample");
	Row.Table = TEXT("items");
	Row.Key = TEXT("001");
	FText Text, Decoded;
	const FString Source = TEXT("A \"quoted\" name");
	TestTrue(TEXT("Create localized text"), UESQLText::Localize(FESQLValue::Text(Source), TEXT("Product"), Row, TEXT("name"), Text));
	TestTrue(TEXT("Round trip"), UESQLText::ReadSQLText(UESQLText::SerializeSQLText(Text), Decoded));
	TestEqual(TEXT("Source"), Decoded.ToString(), Source);
	TestEqual(TEXT("Namespace"), FTextInspector::GetNamespace(Decoded).Get(FString()), FString(TEXT("Product")));
	TestEqual(TEXT("Key"), FTextInspector::GetKey(Decoded).Get(FString()), UESQLText::TextKey(Row, TEXT("name")));
	TestFalse(TEXT("Null distinct from empty"), UESQLText::ReadSQLText(FESQLValue::Null(), Decoded));
	TestTrue(TEXT("Plain text"), UESQLText::ReadSQLText(FESQLValue::Text(TEXT("plain")), Decoded) && Decoded.ToString() == TEXT("plain"));
	return true;
}

#endif
