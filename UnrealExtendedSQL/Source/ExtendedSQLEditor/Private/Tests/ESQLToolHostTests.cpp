// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLToolHost.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLStressEditor.h"
#include "ESQLSubsystem.h"
#include "ESQLWorkbench.h"
#include "ESQLWorld.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace
{
	using FObject = TSharedRef<FJsonObject>;

	FObject ToolCell(const TCHAR* Type, const FString& Value)
	{
		auto Cell = MakeShared<FJsonObject>();
		Cell->SetStringField(TEXT("type"), Type);
		Cell->SetStringField(TEXT("value"), Value);
		return Cell;
	}

	/** A catalog table, a query that ends only when somebody stops it, and two world tables that refer to each other. */
	bool MakeToolProject(const ESQL::Stress::FScratch& Scratch)
	{
		return Scratch.Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"tool_host","databases":{"catalog":{"storage":"image","tables":["item"]},)")
				TEXT(R"("world":{"storage":"durable","tables":["crew","pilot"],"attach":["catalog"]}},"budgets":{"read_steps":2147483647}})")) &&
			Scratch.Save(TEXT("schema/item.sql"), TEXT("CREATE TABLE item(id TEXT PRIMARY KEY NOT NULL) STRICT;\n")) &&
			Scratch.Save(TEXT("rows/item.rows.sql"), TEXT("INSERT INTO \"item\" (\"id\") VALUES ('lamp');\n")) &&
			Scratch.Save(TEXT("schema/crew.sql"), TEXT("CREATE TABLE crew(id TEXT PRIMARY KEY NOT NULL, leader TEXT REFERENCES pilot(id), wins INTEGER NOT NULL) STRICT;\n")) &&
			Scratch.Save(TEXT("schema/pilot.sql"), TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY NOT NULL, crew TEXT REFERENCES crew(id)) STRICT;\n")) &&
			Scratch.Save(TEXT("seeds/crew.rows.sql"), TEXT("INSERT INTO \"crew\" (\"id\",\"leader\",\"wins\") VALUES ('orion','ada',6);\n")) &&
			Scratch.Save(TEXT("seeds/pilot.rows.sql"), TEXT("INSERT INTO \"pilot\" (\"id\",\"crew\") VALUES ('ada','orion');\n")) &&
			Scratch.Save(TEXT("queries/wins.sql"), TEXT("SELECT id, leader, wins FROM crew ORDER BY id;\n")) &&
			Scratch.Save(TEXT("queries/wins.contract.json"), TEXT(R"({"id":"wins","version":2,"mode":"read","cardinality":"many","parameters":[],"columns":[)")
				TEXT(R"({"id":"a","alias":"id","type":"text","pin":"localized"},{"id":"b","alias":"leader","type":"text?"},{"id":"c","alias":"wins","type":"int64"}]})")) &&
			Scratch.Save(TEXT("queries/slow.sql"), TEXT("WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n) SELECT count(*) AS total FROM n;\n")) &&
			Scratch.Save(TEXT("queries/slow.contract.json"), TEXT(R"({"id":"slow","version":1,"mode":"read","cardinality":"many","parameters":[],)")
				TEXT(R"("columns":[{"id":"a","alias":"total","type":"int64"}]})"));
	}

	bool WaitFor(FESQLCall& Call, double Seconds = 20)
	{
		const double End = FPlatformTime::Seconds() + Seconds;
		while (!Call.Poll() && FPlatformTime::Seconds() < End) FPlatformProcess::SleepNoStats(.001f);
		return Call.Poll();
	}

	bool IsAlive(uint32 Id)
	{
		return Id && FPlatformProcess::IsApplicationRunning(Id);
	}

	void EndProcess(uint32 Id)
	{
		FProcHandle Handle = FPlatformProcess::OpenProcess(Id);
		FPlatformProcess::TerminateProc(Handle);
		FPlatformProcess::WaitForProc(Handle);
		FPlatformProcess::CloseProc(Handle);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLToolHostTest, "UnrealExtendedSQL.Editor.ToolHost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLToolHostTest::RunTest(const FString&)
{
	auto& Host = ESQL::FToolHost::Get();
	const ESQL::Stress::FScratch Scratch(TEXT("ToolHost"));
	if (!TestTrue(TEXT("Fixture"), MakeToolProject(Scratch))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	TSharedPtr<FJsonObject> Reply;
	FString Error;
	const auto Run = [&](const TCHAR* Action, FObject Request = MakeShared<FJsonObject>())
	{
		const bool bDone = Bench.Run(Action, Request, Reply, Error);
		if (!bDone) AddError(FString(Action) + TEXT(" failed. ") + Error);
		return bDone;
	};
	const auto Named = [](const TCHAR* Id)
	{
		auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("id"), Id);
		return Request;
	};

	if (!Run(TEXT("overview"))) return false;
	const uint32 First = Host.ProcessId;
	const int32 Starts = Host.NumStarts;
	TestTrue(TEXT("The tool goes on after a request"), IsAlive(First));
	double Best = 1e9;
	for (int32 I = 0; I < 20; ++I)
	{
		const double Begin = FPlatformTime::Seconds();
		if (!Run(TEXT("page"))) return false;
		Best = FMath::Min(Best, FPlatformTime::Seconds() - Begin);
	}
	AddInfo(FString::Printf(TEXT("The fastest of 20 pages took %.1f ms"), Best * 1000));
	TestFalse(TEXT("A refused request"), Bench.Run(TEXT("nothing"), MakeShared<FJsonObject>(), Reply, Error));
	TestTrue(TEXT("Its reason"), Error.Contains(TEXT("Unknown action")));
	TestFalse(TEXT("A name that is no action"), Bench.Run(TEXT("page --work x"), MakeShared<FJsonObject>(), Reply, Error));
	TestEqual(TEXT("One process for all of them"), Host.NumStarts, Starts);

	// A long text arrives complete, whatever the size of a pipe's buffer.
	auto Row = MakeShared<FJsonObject>();
	auto Values = MakeShared<FJsonObject>();
	FString Long = TEXT("İ雪😀\r\n\"");
	while (Long.Len() < 3000000) Long = Long + Long;
	Values->SetObjectField(TEXT("id"), ToolCell(TEXT("text"), Long));
	Row->SetStringField(TEXT("table"), TEXT("item"));
	Row->SetStringField(TEXT("op"), TEXT("insert"));
	Row->SetObjectField(TEXT("values"), Values);
	if (!Run(TEXT("row_apply"), Row)) return false;
	TestTrue(TEXT("Three million characters there and back"),
		Reply->GetArrayField(TEXT("key"))[0]->AsObject()->GetStringField(TEXT("value")).Equals(Long));
	if (!Run(TEXT("undo"))) return false;

	{
		// A slow read leaves the editor alone, and cancelling it costs nothing else.
		const auto Slow = Bench.Start(TEXT("query_run"), Named(TEXT("slow")));
		TestFalse(TEXT("The slow query runs"), WaitFor(*Slow, .3));
		TestTrue(TEXT("Another action meanwhile"), Run(TEXT("page")));
		Slow->Cancel();
		TestTrue(TEXT("Cancelled"), WaitFor(*Slow) && !Slow->Result.IsValid() == false && Slow->Error == TEXT("Cancelled"));
		const auto Fast = Bench.Start(TEXT("query_run"), Named(TEXT("wins")));
		TestTrue(TEXT("A read that ends"), WaitFor(*Fast) && Fast->Error.IsEmpty() && Fast->Result->GetIntegerField(TEXT("count")) == 1);
		Bench.Start(TEXT("query_run"), Named(TEXT("slow"))); // Nobody keeps this one.
		TestTrue(TEXT("After a dropped call"), Run(TEXT("page")));
		TestEqual(TEXT("Still the same process"), Host.ProcessId, First);
	}
	{
		// Somebody ends the process while it works.
		const auto Lost = Bench.Start(TEXT("query_run"), Named(TEXT("slow")));
		TestFalse(TEXT("The slow query runs again"), WaitFor(*Lost, .2));
		EndProcess(First);
		TestTrue(TEXT("The call says so"), WaitFor(*Lost) && !Lost->Result.IsValid() && Lost->Error.Contains(TEXT("tool stopped")));
		TestTrue(TEXT("The next request starts a new one"), Run(TEXT("page")) && Host.ProcessId != First && Host.NumStarts == Starts + 1);
		EndProcess(Host.ProcessId);
		TestTrue(TEXT("Also when it ended between two requests"), Run(TEXT("page")) && Host.NumStarts == Starts + 2);
	}
	{
		// A script that never ends blocks the tool itself. Then only the end of the process helps.
		if (!Scratch.Save(TEXT("scripts/stuck.sql"), TEXT("INSERT INTO item WITH RECURSIVE n(x) AS (SELECT 1 UNION ALL SELECT x+1 FROM n) SELECT 'x' FROM n WHERE x<0;\n"))) return false;
		const FESQLWorkbench Other(Scratch.Source, Scratch.Root / TEXT("Other"));
		const uint32 Id = Host.ProcessId;
		const auto Stuck = Other.Start(TEXT("overview"), MakeShared<FJsonObject>());
		TestFalse(TEXT("The script does not end"), WaitFor(*Stuck, .5));
		Stuck->Cancel();
		TestTrue(TEXT("Stopped"), WaitFor(*Stuck) && Stuck->Error.Contains(TEXT("never ends")));
		TestFalse(TEXT("Nothing is left of it"), IsAlive(Id));
		IFileManager::Get().Delete(*(Scratch.Source / TEXT("scripts/stuck.sql")));
		TestTrue(TEXT("The next request"), Run(TEXT("page")));
	}
	{
		// The process has loaded its modules. After an update of the plugin it must not go on with the old ones.
		const FString Probe = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"))->GetBaseDir() / TEXT("Tools/esql_probe_") + FGuid::NewGuid().ToString() + TEXT(".py");
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Probe); };
		const uint32 Id = Host.ProcessId;
		if (!FFileHelper::SaveStringToFile(TEXT("# Only a test\n"), *Probe)) return false;
		TestTrue(TEXT("New files, new process"), Run(TEXT("page")) && Host.ProcessId != Id && !IsAlive(Id));
	}
	const uint32 Last = Host.ProcessId;
	Host.Stop();
	TestTrue(TEXT("Closing its input ends it"), !IsAlive(Last) && !Host.ProcessId);
	TestTrue(TEXT("And it can start again"), Run(TEXT("page")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWorldRowsTest, "UnrealExtendedSQL.Editor.WorldRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWorldRowsTest::RunTest(const FString&)
{
	// From an edit in the draft to the rows of a world that the game creates.
	const ESQL::Stress::FScratch Scratch(TEXT("WorldRows"));
	if (!TestTrue(TEXT("Fixture"), MakeToolProject(Scratch))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	TSharedPtr<FJsonObject> Reply;
	FString Error;
	const auto Run = [&](const TCHAR* Action, FObject Request = MakeShared<FJsonObject>())
	{
		const bool bDone = Bench.Run(Action, Request, Reply, Error);
		if (!bDone) AddError(FString(Action) + TEXT(" failed. ") + Error);
		return bDone;
	};
	const auto Row = [&](const TCHAR* Table, const TCHAR* Op, const TCHAR* Key, const TMap<FString, TSharedPtr<FJsonValue>>& Cells)
	{
		auto Request = MakeShared<FJsonObject>();
		auto Values = MakeShared<FJsonObject>();
		for (const auto& Cell : Cells) Values->SetField(Cell.Key, Cell.Value);
		Request->SetStringField(TEXT("table"), Table);
		Request->SetStringField(TEXT("op"), Op);
		Request->SetArrayField(TEXT("key"), { MakeShared<FJsonValueObject>(ToolCell(TEXT("text"), Key)) });
		Request->SetObjectField(TEXT("values"), Values);
		return Run(TEXT("row_apply"), Request);
	};
	const auto Value = [](const TCHAR* Type, const TCHAR* Text) { return MakeShared<FJsonValueObject>(ToolCell(Type, Text)); };
	if (!Run(TEXT("init")) || !Row(TEXT("crew"), TEXT("update"), TEXT("orion"), {{TEXT("wins"), Value(TEXT("integer"), TEXT("41"))}}) ||
		!Row(TEXT("pilot"), TEXT("insert"), TEXT(""), {{TEXT("id"), Value(TEXT("text"), TEXT("zoe"))}, {TEXT("crew"), Value(TEXT("text"), TEXT("orion"))}}) ||
		!Row(TEXT("crew"), TEXT("insert"), TEXT(""), {{TEXT("id"), Value(TEXT("text"), TEXT("atlas"))}, {TEXT("leader"), Value(TEXT("text"), TEXT("zoe"))},
			{TEXT("wins"), Value(TEXT("integer"), TEXT("3"))}}) || !Run(TEXT("sync")) || !Run(TEXT("overview"))) return false;
	auto Stage = MakeShared<FJsonObject>();
	Stage->SetStringField(TEXT("source_revision"), Reply->GetStringField(TEXT("source_revision")));
	Stage->SetStringField(TEXT("content"), Scratch.Root / TEXT("Content"));
	if (!Run(TEXT("stage_catalog"), Stage)) return false;
	const FString Content = FPaths::GetPath(Reply->GetStringField(TEXT("directory"))), Slots = Scratch.Root / TEXT("Slots"), Id = TEXT("tool_host");

	EFTest::FScopedGameInstance Game;
	auto* SQL = Game.GetSubsystem<UESQLSubsystem>();
	if (!TestNotNull(TEXT("SQL subsystem"), SQL)) return false;
	const auto Read = [&](const TCHAR* Label, const FESQLResult& Opened)
	{
		if (!TestTrue(FString(Label) + TEXT(" opens. ") + Opened.Message, Opened.IsSuccess())) return;
		const auto Session = SQL->FindSession(Id);
		const auto Result = MakeShared<FESQLResult>();
		Session->ReadNamed(TEXT("wins"), {}, [Result](FESQLResult Value){ *Result = MoveTemp(Value); });
		const double End = FPlatformTime::Seconds() + 5;
		while (Session->NumPending() && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		FString Found = Result->Message;
		for (const auto& Cells : Result->Rows)
			Found += FString::Printf(TEXT("%s %s %lld;"), *Cells[0].TextValue, *Cells[1].TextValue, Cells[2].IntegerValue);
		TestEqual(FString(Label) + TEXT(" has the edited rows"), Found, FString(TEXT("atlas zoe 3;orion ada 41;")));
		TestTrue(TEXT("Closed"), SQL->CloseProfile(Id, Error));
	};
	Read(TEXT("A new durable world"), SQL->OpenBundle(Id, TEXT("main"), true, Content, Slots));
	Read(TEXT("The same world again"), SQL->OpenBundle(Id, TEXT("main"), false, Content, Slots));

	// The rows refer to each other in a circle, so a memory world has to check them together as well.
	if (!Run(TEXT("page"))) return false;
	FString Profile;
	if (!FFileHelper::LoadFileToString(Profile, *(Scratch.Source / TEXT("profile.json"))) ||
		!Scratch.Save(TEXT("profile.json"), Profile.Replace(TEXT("durable"), TEXT("memory"))) || !Run(TEXT("sync")) || !Run(TEXT("overview"))) return false;
	Stage->SetStringField(TEXT("source_revision"), Reply->GetStringField(TEXT("source_revision")));
	if (!Run(TEXT("stage_catalog"), Stage)) return false;
	Read(TEXT("A memory world"), SQL->OpenBundle(Id, {}, false, Content, {}));

	// Preparing a world runs the seed again. It must neither fail nor touch what is there.
	const FString Generated = Content / Id;
	FESQLWorldPlan Plan;
	Plan.ProfileId = Id;
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	TArray<FString> Found;
	IFileManager::Get().FindFilesRecursive(Found, *Generated, TEXT("World.sql"), true, false);
	if (!TestTrue(TEXT("Generated world"), Found.Num() == 1 && FFileHelper::LoadFileToString(Release.Schema, *Found[0]) &&
		FFileHelper::LoadFileToString(Release.WorldSeed, *(FPaths::GetPath(Found[0]) / TEXT("seed.sql"))))) return false;
	Plan.CatalogPath = FPaths::GetPath(Found[0]) / TEXT("Catalog.db");
	const FString Old = Scratch.Root / TEXT("old.db"), New = Scratch.Root / TEXT("new.db");
	FESQLUpgradeReport Report;
	const auto Created = FESQLWorld::Prepare(Plan, {}, Old, Report);
	TestTrue(TEXT("Prepared. ") + Created.Message, Created.IsSuccess());
	const auto Again = FESQLWorld::Prepare(Plan, Old, New, Report);
	TestTrue(TEXT("Prepared again. ") + Again.Message, Again.IsSuccess());
	return !HasAnyErrors();
}

#endif
