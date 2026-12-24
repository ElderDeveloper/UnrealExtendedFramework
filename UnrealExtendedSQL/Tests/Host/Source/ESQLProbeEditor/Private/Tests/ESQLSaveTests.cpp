// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSaveProbe.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLCheckpoints.h"
#include "ESQLReceipt.h"
#include "ESQLWrites.h"
#include "ESQLSubsystem.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLSaveGamesTest, "UnrealExtendedSQL.Persistence.SaveGamesAndReceipts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLSaveGamesTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Paired-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	auto* Frames = Game.GetSubsystem<UESQLFrameWriter>();
	auto* Saves = Game.GetSubsystem<UESQLCheckpointSubsystem>();
	if (!Owner || !Frames || !Saves) return false;
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("paired");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE awards(id INTEGER PRIMARY KEY,token TEXT NOT NULL) STRICT;");
	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.Path = Root / TEXT("live.db");
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	Profile.Resident.Add({TEXT("awards"), {}, false});
	FESQLUpgradeReport Report;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Prepare"), FESQLWorld::Prepare(Plan, {}, Profile.Path, Report).IsSuccess())) return false;
	auto Open = [&]()
	{
		return Owner->OpenSession(Profile, Session).IsSuccess() &&
			Session->LoadContract(TEXT("SELECT count(*) AS n FROM awards"),
				TEXT(R"({"id":"count_all","mode":"read","version":1,"parameters":[],"cardinality":"one",
					"columns":[{"id":"amount","alias":"n","type":"int64"}]})")).IsSuccess() &&
			Session->LoadContract(TEXT("INSERT INTO awards(token) VALUES(:token) RETURNING id,token,1.25 AS ratio,x'00FF' AS data,NULL AS optional"),
				TEXT(R"({"id":"claim","mode":"write","version":1,"parameters":[{"id":"item","name":"token","type":"text"}],"expect_rows":[1],
				"cardinality":"one","columns":[{"id":"number","alias":"id","type":"int64"},{"id":"label","alias":"token","type":"text"},
				{"id":"part","alias":"ratio","type":"double"},{"id":"bytes","alias":"data","type":"bytes"},{"id":"missing","alias":"optional","type":"text?"}]})")).IsSuccess();
	};
	if (!TestTrue(TEXT("Load contracts"), Open())) return false;
	auto Drain = [&]()
	{
		const double Deadline = FPlatformTime::Seconds() + 8;
		do
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		} while (Session->NumPending() && FPlatformTime::Seconds() < Deadline);
		return !Session->NumPending();
	};
	FESQLReceiptRequest Request;
	if (!TestTrue(TEXT("Blueprint receipt scope matches prepared world"),
		UESQLSubsystem::GetSQLReceiptScope(Game.Get(), Profile.Id, Request.WorldId, Request.Epoch) &&
		Request.WorldId == Report.WorldId && Request.Epoch == Report.Epoch)) return false;
	Request.PlayerId = TEXT("player_1");
	Request.Number = 1;
	Request.Operation = TEXT("add_award");
	FESQLNamedCommand Claim;
	Claim.Command = TEXT("claim");
	Claim.Inputs.Add(TEXT("token"), FESQLValue::Text(TEXT("gem\u2605")));
	auto& Rule = Claim.Preconditions.AddDefaulted_GetRef();
	Rule.Query = TEXT("count_all");
	Rule.Requirement = EESQLRequirement::ScalarEquals;
	Rule.Expected = FESQLValue::Integer(0);
	auto Submit = [&]()
	{
		auto Answer = MakeShared<FESQLResult>();
		Answer->Status = EESQLStatus::Busy;
		UESQLReceipt::Submit(Session.ToSharedRef(), Request, {Claim}, [Answer](FESQLResult R){ *Answer = MoveTemp(R); });
		Drain();
		return *Answer;
	};
	const auto First = Submit();
	if (!TestTrue(TEXT("Commit guarded reply. ") + First.Message,
		First.IsSuccess() && First.bReceiptStored && First.Rows.Num() == 1 && First.Rows[0].Num() == 5)) return false;
	const int64 Revision = Session->GetRevision();
	Owner->CloseSession(Profile.Id);
	Session.Reset();
	if (!TestTrue(TEXT("Reopen for lost reply"), Open())) return false;
	const auto Replay = Submit();
	TestTrue(TEXT("Replay typed result without re-evaluating stale guard. ") + Replay.Message,
		Replay.bReceiptReplay && Replay.Rows == First.Rows && Replay.PinIds == First.PinIds &&
		Replay.Columns == First.Columns && Replay.Changes == 1 && Session->GetRevision() == Revision);
	Rule.Expected = FESQLValue::Integer(1);
	TestTrue(TEXT("Changed guard refused"), Submit().Status == EESQLStatus::Refused);
	Request.Number = 2;
	Claim.Inputs[TEXT("token")] = FESQLValue::Text(FString::ChrN(48000, 'a'));
	TestTrue(TEXT("Oversized response rolls back"), Submit().Status == EESQLStatus::TooLarge && Session->GetRevision() == Revision);
	Claim.Inputs[TEXT("token")] = FESQLValue::Text(TEXT("coin"));
	auto* Node = UESQLReceipt::ExecuteOnce(Game.Get(), Profile.Id, Request, {Claim});
	Node->Activate();
	TestTrue(TEXT("Same request number still available"), Drain() && Node->IsFinished() && Submit().bReceiptReplay);
	Claim.Preconditions.Reset();
	FESQLCheckpointOptions Options;
	Options.Directory = Root / TEXT("slot");
	auto* Object = NewObject<UESQLSaveProbe>();
	Object->Location = TEXT("harbor");
	Options.PairedSaveGame = Object;
	FString Error;
	if (!TestTrue(TEXT("Configure paired checkpoint"), Saves->ConfigureSQLCheckpoints(Profile.Id, Options, Error))) return false;
	bool bFrame = false;
	Frames->Enqueue(Session.ToSharedRef(), TEXT("loot"), {Claim}, [&](FESQLResult R){ bFrame = R.IsSuccess(); });
	Session->OnCollect().AddLambda([](FESQLCommand& Command)
	{
		Command.Statements.AddDefaulted_GetRef().Sql = TEXT("UPDATE awards SET token='collected' WHERE id=3");
	});
	if (!TestTrue(TEXT("Save after pending frame"), Saves->RequestSQLCheckpoint(Profile.Id) && Drain() && bFrame)) return false;
	Object->Location = TEXT("changed");
	FESQLSaveInfo Info;
	auto* Loaded = Cast<UESQLSaveProbe>(Saves->LoadPairedSQLSave(Options.Directory, UESQLSaveProbe::StaticClass(), Info, Error));
	if (!TestTrue(TEXT("Load same generation. ") + Error, Loaded && Loaded->Location == TEXT("harbor") && Info.bHasActors &&
		Info.Metadata.Revision == Session->GetRevision())) return false;
	FESQLProfile Restored;
	Restored.Id = Profile.Id;
	Restored.SnapshotPath = Info.Path;
	Restored.Resident = Profile.Resident;
	Restored.bManagedWorld = true;
	TSharedPtr<FESQLSession> Snapshot;
	if (!TestTrue(TEXT("Reopen SQL partner"), FESQLSession::Open(Restored, Snapshot).IsSuccess())) return false;
	const auto* Row = Snapshot->FindRow(TEXT("awards"), FESQLKey({FESQLValue::Integer(3)}));
	TestTrue(TEXT("Snapshot includes frame group and collector"), Row && (*Row)[1].TextValue == TEXT("collected"));
	Snapshot->Close();
	Owner->CloseSession(Profile.Id);
	return true;
}

#endif
