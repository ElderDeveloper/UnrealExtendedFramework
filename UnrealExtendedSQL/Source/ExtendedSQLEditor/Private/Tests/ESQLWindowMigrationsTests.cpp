// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLArchivePlan.h"
#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowMigrationsTest, "UnrealExtendedSQL.Window.Migrations.Drafts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowMigrationsTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	const FProjectCopy Project;
	FDriver D(Project);
	const TCHAR* Published = TEXT("migrations/0008_schema_update.sql");
	TestTrue(TEXT("Open. ") + D.Error(), D.Click(TEXT("tab:migration")) && D.Value(TEXT("#migrationText")) == Project.Read(Published) && D.IsDisabled(TEXT("migrationReset")) && D.Words(TEXT("work")).Contains(TEXT("Pending")));
	TestTrue(TEXT("Rehearse. ") + D.Error(), D.Click(TEXT("rehearse")));
	FString Words = D.Words(TEXT("work"));
	TestTrue(TEXT("The report has the differences"), Words.Contains(TEXT("Schema revision 0 → 8 · 1 schema change · 0 row writes")) && Words.Contains(TEXT("table mission · Changed")) && !Words.Contains(TEXT("Pending")));

	// Typing makes the report old. Leaving the field saves the text, and the click that took the keyboard still counts.
	TestTrue(TEXT("Type. ") + D.Error(), D.Write(TEXT("#migrationText"), TEXT("UPDATE mission SET reward = 1;")) && D.Words(TEXT("work")).Contains(TEXT("Pending")) && D.Window().Project.Changes == 0);
	TestTrue(TEXT("Ctrl+Enter runs the text on the screen. ") + D.Error(), D.Key(TEXT("Ctrl+Enter")) && D.Words(TEXT("work")).Contains(TEXT("0 schema changes · 16 row writes")) && D.Window().Project.Changes == 1);
	TestTrue(TEXT("Type and click elsewhere. ") + D.Error(), D.Write(TEXT("#migrationText"), TEXT("ALTER TABLE nowhere ADD COLUMN x;")) && D.Click(TEXT("rehearse")) && D.Words(TEXT("work")).Contains(TEXT("Rehearsal failed")) && D.Words(TEXT("work")).Contains(TEXT("no such table: nowhere")));
	TestTrue(TEXT("BEGIN is refused with a hint. ") + D.Error(), D.Write(TEXT("#migrationText"), TEXT("BEGIN;")) && D.Click(TEXT("rehearse")) && D.Words(TEXT("work")).Contains(TEXT("The runner owns the transaction")));
	TestTrue(TEXT("Leaving the tab keeps the text. ") + D.Error(), D.Write(TEXT("#migrationText"), TEXT("SELECT 1;")) && D.Click(TEXT("tab:data")) && D.Click(TEXT("tab:migration")) && D.Value(TEXT("#migrationText")).Contains(TEXT("SELECT 1;")));
	TestTrue(TEXT("An empty text cannot be saved, so the tab stays. ") + D.Error(), D.Write(TEXT("#migrationText"), TEXT("")) && D.Click(TEXT("tab:data")) && D.Window().Tab == TEXT("migration") && !D.Window().Message().IsEmpty());
	TestTrue(TEXT("Back to the published text. ") + D.Error(), D.Click(TEXT("migrationReset")) && D.Click(TEXT("replaceMigration")) && D.Value(TEXT("#migrationText")) == Project.Read(Published) && D.Window().Project.Changes == 0);

	TestTrue(TEXT("A wrong name. ") + D.Error(), D.Click(TEXT("newMigration")) && D.Type(TEXT("#migrationName"), TEXT("Add Stuff")) && D.Click(TEXT("newMigrationOk")) && D.Window().HasModal());
	TestTrue(TEXT("New. ") + D.Error(), D.Type(TEXT("#migrationName"), TEXT("add_rank")) && D.Click(TEXT("newMigrationOk")) && D.Has(TEXT("open:0009_add_rank")) && D.Value(TEXT("#migrationText")).Contains(TEXT("ALTER TABLE")));
	TestTrue(TEXT("Rename. ") + D.Error(), D.Click(TEXT("migrationRename")) && D.Type(TEXT("#migrationName"), TEXT("add_tier")) && D.Click(TEXT("migrationRenameOk")) && D.Has(TEXT("open:0009_add_tier")) && !D.Has(TEXT("open:0009_add_rank")));
	TestTrue(TEXT("The explorer opens the other one. ") + D.Error(), D.Click(TEXT("open:0008_schema_update")) && D.Value(TEXT("#migrationText")) == Project.Read(Published));
	FString File;
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString& Name, const FString&, FString& Path) { Path = File = Project.Root / Name; return true; };
	FString Text;
	TestTrue(TEXT("Export. ") + D.Error(), D.Click(TEXT("migrationFile")) && FFileHelper::LoadFileToString(Text, *File) && Text == Project.Read(Published) && File.EndsWith(TEXT("0008_schema_update.sql")));
	TestTrue(TEXT("Delete the new one. ") + D.Error(), D.Click(TEXT("open:0009_add_tier")) && D.Click(TEXT("migrationDelete")) && D.Click(TEXT("migrationDeleteOk")) && !D.Has(TEXT("open:0009_add_tier")) && D.Window().Project.Changes == 0);
	TestTrue(TEXT("Delete the last one. ") + D.Error(), D.Click(TEXT("migrationDelete")) && D.Click(TEXT("migrationDeleteOk")) && D.Words(TEXT("work")).Contains(TEXT("no migration drafts")) && !Project.Read(Published).IsEmpty());
	TestTrue(TEXT("Undo. ") + D.Error(), D.Key(TEXT("Ctrl+Z")) && D.Has(TEXT("#migrationText")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLWindowReleaseTest, "UnrealExtendedSQL.Window.Migrations.Release", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLWindowReleaseTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	const FProjectCopy Project;
	FDriver D(Project);
	const auto World = D.Window().Call(TEXT("release_info"));
	if (!TestTrue(TEXT("The world's SQL"), World && Str(*World, TEXT("schema")).Contains(TEXT("CREATE TABLE \"pilot\"")))) return false;

	// The game has shipped one release, and a player has a save of it.
	const FString PlanFile = Project.Root / TEXT("plan.json"), Saves = Project.Root / TEXT("Saves");
	const auto Release = Json({{TEXT("Version"), 1}, {TEXT("Schema"), Str(*World, TEXT("schema"))}, {TEXT("WorldSeed"), Str(*World, TEXT("seed"))}});
	const auto PlanJson = Json({{TEXT("ProfileId"), TEXT("expedition")}, {TEXT("Releases"), FCells{MakeShared<FJsonValueObject>(Release)}}});
	FString Text;
	FJsonSerializer::Serialize(PlanJson, TJsonWriterFactory<>::Create(&Text));
	FESQLWorldPlan Plan;
	FESQLUpgradeReport Report;
	IFileManager::Get().MakeDirectory(*Saves, true);
	if (!TestTrue(TEXT("Write the plan"), FFileHelper::SaveStringToFile(Text, *PlanFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) && ESQL::Archive::ReadPlan(PlanFile, Plan))) return false;
	const FESQLResult Made = FESQLWorld::Prepare(Plan, {}, Saves / TEXT("slot.db"), Report);
	if (!TestTrue(TEXT("Make a save. ") + Made.Message, Made.IsSuccess())) return false;
	D.Window().Outside.PickFile = [&](const FString&, const FString&, const FString&, FString& Path) { Path = PlanFile; return true; };
	D.Window().Outside.PickFolder = [&](const FString&, const FString&, FString& Path) { Path = Saves; return true; };

	TestTrue(TEXT("No plan yet. ") + D.Error(), D.Click(TEXT("tab:migration")) && D.Click(TEXT("releasePropose")) && D.IsDisabled(TEXT("releaseRun")));
	TestTrue(TEXT("The same tables need no release. ") + D.Error(), D.Click(TEXT("releasePlan")) && D.Click(TEXT("releaseRun")) && D.Words(TEXT("modal")).Contains(TEXT("same tables as release 1")) && D.Click(TEXT("dismiss")));

	// A new world table makes the next release. The open migration is about the catalog, so it stays out.
	const auto Design = Json({{TEXT("table"), TEXT("badge")}, {TEXT("keys"), TArray<FString>{TEXT("id")}}, {TEXT("columns"), FCells{MakeShared<FJsonValueObject>(Json({{TEXT("name"), TEXT("id")}, {TEXT("type"), TEXT("TEXT")}}))}}});
	const auto Request = Json({{TEXT("design"), Design}, {TEXT("storage"), TEXT("world")}});
	const auto Preview = D.Window().Call(TEXT("schema_preview"), Request);
	if (!TestNotNull(TEXT("Preview the table"), Preview.Get())) return false;
	Request->SetStringField(TEXT("expected_revision"), Str(*Preview, TEXT("revision")));
	if (!TestTrue(TEXT("Add a table"), D.Window().Call(TEXT("schema_apply"), Request).IsValid())) return false;
	D.Window().Redraw();
	TestTrue(TEXT("Propose. ") + D.Error(), D.Click(TEXT("releasePropose")) && D.Click(TEXT("#releaseWith")) && D.Click(TEXT("releaseRun")) && D.Words(TEXT("modal")).Contains(TEXT("differ from release 1")) && D.Words(TEXT("modal")).Contains(TEXT("badge")));
	const FString Proposed = Project.Root / TEXT("proposed.json");
	D.Window().Outside.SaveFile = [&](const FString&, const FString&, const FString&, const FString&, FString& Path) { Path = Proposed; return true; };
	FESQLWorldPlan Next;
	TestTrue(TEXT("The saved plan can be read again. ") + D.Error(), D.Click(TEXT("releaseSave")) && ESQL::Archive::ReadPlan(Proposed, Next) && Next.Releases.Num() == 2 && Next.Releases[1].Schema.Contains(TEXT("badge")));
	TestTrue(TEXT("Archived saves upgrade. ") + D.Error(), D.Click(TEXT("releaseCheck")) && D.Click(TEXT("releaseFolder")) && D.Click(TEXT("releaseRun")) && D.Words(TEXT("modal")).Contains(TEXT("slot.db")) && D.Words(TEXT("modal")).Contains(TEXT("1 → 2")) && D.Words(TEXT("modal")).Contains(TEXT("Passed")));
	FFileHelper::SaveStringToFile(TEXT("not a database"), *(Saves / TEXT("broken.db")));
	TestTrue(TEXT("A broken save is named. ") + D.Error(), D.Click(TEXT("dismiss")) && D.Click(TEXT("releaseCheck")) && D.Click(TEXT("releaseRun")) && D.Words(TEXT("modal")).Contains(TEXT("1 save cannot be upgraded")) && D.Words(TEXT("modal")).Contains(TEXT("broken.db: ")));
	return !HasAnyErrors();
}

#endif
