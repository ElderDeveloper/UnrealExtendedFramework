// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLGenerationsTest, "UnrealExtendedSQL.Persistence.Generations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLGenerationsTest::RunTest(const FString&)
{
	const FString Dir = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Slots-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Dir, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Dir, false, true); };
	const FESQLSlot Slot{Dir / TEXT("mission")};
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("travel");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE pilot(id INTEGER PRIMARY KEY,x INTEGER NOT NULL) STRICT;");
	Release.WorldSeed = TEXT("INSERT INTO pilot VALUES(1,0) ON CONFLICT(id) DO NOTHING;");
	FESQLGeneration Original, Good, Recent;
	auto Status = Slot.Prepare(Plan, Original);
	if (!TestTrue(TEXT("Prepare first generation. ") + Status.Message, Status.IsSuccess() && Original.Number == 1)) return false;
	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.SnapshotPath = Original.Path;
	Profile.bManagedWorld = true;
	Profile.Limits.MaxQueueDepth = 1;
	TSharedPtr<FESQLSession> Session;
	Status = FESQLSession::Open(Profile, Session);
	if (!TestTrue(TEXT("Open managed snapshot. ") + Status.Message, Status.IsSuccess())) return false;
	int32 Collected = 0;
	int32 Position = 52;
	bool bFailCollection = false;
	Session->OnCollect().AddLambda([&](FESQLCommand& Command)
	{
		TestTrue(TEXT("Game thread collection"), IsInGameThread());
		++Collected;
		auto& Update = Command.Statements.AddDefaulted_GetRef();
		Update.Sql = TEXT("UPDATE pilot SET x=:position WHERE id=1");
		Update.Parameters.Add(TEXT("position"), FESQLValue::Integer(Position));
		Update.ExpectedChanges = bFailCollection ? 2 : 1;
	});
	ON_SCOPE_EXIT { if (Session) Session->Close(); };
	const auto Copy = [&](TOptional<FESQLActorSnapshot> Actor = {})
	{
		int32 Replies = 0;
		FESQLResult Answer;
		Session->SaveSlot(Slot, MoveTemp(Actor), [&](FESQLResult R, FESQLGeneration File)
		{
			++Replies;
			Answer = MoveTemp(R);
			Recent = MoveTemp(File);
		});
		const double End = FPlatformTime::Seconds() + 15;
		while (!Replies && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0.001f);
		}
		if (!Replies) Session->Close();
		TestEqual(TEXT("One copy reply"), Replies, 1);
		return Answer;
	};

	FESQLStatement Read;
	Read.Sql = TEXT("SELECT x FROM pilot");
	Session->Read(Read, [](FESQLResult){});
	Status = Copy();
	if (!TestTrue(TEXT("Collection has reserved capacity. ") + Status.Message, Status.IsSuccess() &&
		Recent.Number == 2 && Recent.Meta.Revision == Session->GetRevision() && Collected == 1)) return false;
	Good = Recent;
	const FESQLActorSnapshot Stale{Session->GetWorldId(), Session->GetRevision(), {3, 5, 8}};
	TestTrue(TEXT("Refuse different actor revision"), Copy(Stale).Status == EESQLStatus::Refused);
	TestTrue(TEXT("Unpublished copy ignored"), Slot.Latest(Recent).IsSuccess() && Recent.Path == Good.Path);
	bFailCollection = true;
	const int64 Prior = Session->GetRevision();
	TestTrue(TEXT("A rejected collection cannot replace or advance a copy"), !Copy().IsSuccess() &&
		Session->GetRevision() == Prior && Slot.Latest(Recent).IsSuccess() && Recent.Path == Good.Path);
	bFailCollection = false;
	Position = 75;
	FESQLActorSnapshot Paired = Stale;
	Paired.Revision = Prior + 1;
	Status = Copy(Paired);
	if (!TestTrue(TEXT("Matching actor and verified SQL. ") + Status.Message, Status.IsSuccess() &&
		Recent.Actors && Recent.Actors->Bytes == Paired.Bytes && Recent.Actors->Revision == Recent.Meta.Revision)) return false;
	const FString PairedPath = Recent.Path;
	TestTrue(TEXT("Prune only after verifying successors"), Slot.Prune(2).IsSuccess() &&
		!FPaths::FileExists(Original.Path) && FPaths::FileExists(Good.Path));
	TestTrue(TEXT("Change one byte of the actor copy"), FFileHelper::SaveArrayToFile(TArray<uint8>{3, 5, 9},
		*FPaths::ChangeExtension(PairedPath, TEXT("actor"))));
	TestTrue(TEXT("Recover prior copy without removing evidence"), Slot.Latest(Recent).IsSuccess() &&
		Recent.Path == Good.Path && FPaths::FileExists(PairedPath));
	Status = Slot.Prepare(Plan, Recent, true);
	TestTrue(TEXT("Restore as a new generation and advance epoch. ") + Status.Message,
		Status.IsSuccess() && Recent.Number == 4 && Recent.Meta.Epoch == Good.Meta.Epoch + 1 && FPaths::FileExists(Good.Path));
	TestTrue(TEXT("An old writer cannot overtake a restore"), Copy().Status == EESQLStatus::Refused &&
		Slot.Latest(Recent).IsSuccess() && Recent.Number == 4);
	const int32 Before = Collected;
	TestTrue(TEXT("Collect on suspend"), Session->Suspend().IsSuccess() && Collected == Before + 1);
	TestTrue(TEXT("Collect on close"), Session->Close().IsSuccess() && Collected == Before + 2);
	Session.Reset();
	Profile.SnapshotPath = Recent.Path;
	Profile.Limits.MaxQueueDepth = 8;
	if (!TestTrue(TEXT("Reopen restored generation"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	bool bValue = false;
	Session->Read(Read, [&](FESQLResult R)
	{
		bValue = R.IsSuccess() && R.Revision == Recent.Meta.Revision && R.Rows.Num() == 1 &&
			R.Rows[0].Num() == 1 && R.Rows[0][0].IntegerValue == 52;
	});
	Session->Close();
	TestTrue(TEXT("Restored last healthy value and durable revision"), bValue);
	const FString WorldId = Recent.Meta.WorldId;
	TestTrue(TEXT("Delete and reuse with fresh identity"), Slot.Delete().IsSuccess() &&
		Slot.Latest(Recent).Status == EESQLStatus::NotFound && Slot.Prepare(Plan, Recent).IsSuccess() &&
		Recent.Meta.WorldId != WorldId && Recent.Path != Original.Path);
	return true;
}
#endif
