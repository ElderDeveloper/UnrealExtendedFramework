// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorkbench.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLDataTable.h"
#include "ESQLDesign.h"
#include "ESQLPropertyData.h"
#include "ESQLSlateTest.h"
#include "ESQLStressEditor.h"
#include "Misc/AutomationTest.h"
#include "Misc/FeedbackContext.h"
#include "Misc/ScopeExit.h"
#include "SESQLWorkbench.h"
#include "Tests/ESQLTestProperty.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Input/SButton.h"

namespace ESQL::Stress
{
namespace
{
	constexpr EAutomationTestFlags WorkbenchFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	bool SaveNotes(const FScratch& Scratch, int32 Rows, const FString& Script = {})
	{
		FString Text;
		for (int32 I = 0; I < Rows; ++I)
			Text += FString::Printf(TEXT("INSERT INTO \"note\" (\"id\",\"body\") VALUES ('note_%06d','Body of note %d');\n"), I, I);
		return Scratch.Save(TEXT("profile.json"), TEXT(R"({"format":1,"id":"workbench_stress","databases":{"catalog":{"storage":"image","tables":["note"]}}})")) &&
			Scratch.Save(TEXT("schema/note.sql"), TEXT("CREATE TABLE note(id TEXT NOT NULL PRIMARY KEY,body TEXT) STRICT;\n")) &&
			Scratch.Save(TEXT("rows/note.rows.sql"), Text) && (Script.IsEmpty() || Scratch.Save(TEXT("scripts/fill.sql"), Script));
	}

	TSharedRef<FJsonObject> TextCell(const FString& Value)
	{
		const auto Cell = MakeShared<FJsonObject>();
		Cell->SetStringField(TEXT("type"), TEXT("text"));
		Cell->SetStringField(TEXT("value"), Value);
		return Cell;
	}

	TSharedRef<FJsonObject> EditBody(const FString& Id, const FString& Body)
	{
		const auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("table"), TEXT("note"));
		Request->SetStringField(TEXT("column"), TEXT("body"));
		Request->SetArrayField(TEXT("key"), {MakeShared<FJsonValueObject>(TextCell(Id))});
		Request->SetObjectField(TEXT("value"), TextCell(Body));
		Request->SetNumberField(TEXT("limit"), 32);
		return Request;
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPythonTest, "UnrealExtendedSQL.Stress.Workbench.ForeignPython", ESQL::Stress::WorkbenchFlags)

bool FESQLStressPythonTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Python"));
	if (!TestTrue(TEXT("Fixture"), SaveNotes(Scratch, 3))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	// Another installation can set these for every process of the user. The engine's Python has to ignore them.
	const TPair<const TCHAR*, FString> Settings[] = {
		{TEXT("PYTHONPATH"), Scratch.Root / TEXT("Modules")}, {TEXT("PYTHONHOME"), Scratch.Root / TEXT("OtherPython")}};
	if (!TestTrue(TEXT("A module with a common name"), FFileHelper::SaveStringToFile(TEXT("raise RuntimeError('foreign module')\n"),
		*(Scratch.Root / TEXT("Modules/sqlite3.py"))))) return false;
	for (const auto& Pair : Settings)
	{
		const FString Old = FPlatformMisc::GetEnvironmentVariable(Pair.Key);
		FPlatformMisc::SetEnvironmentVar(Pair.Key, *Pair.Value);
		ON_SCOPE_EXIT { FPlatformMisc::SetEnvironmentVar(Pair.Key, *Old); };
		TSharedPtr<FJsonObject> Page;
		FString Error;
		ESQL::FToolHost::Get().Stop(); // The next process inherits the variable.
		TestTrue(FString::Printf(TEXT("The workbench opens with %s set. %s"), Pair.Key, *Error),
			Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error));
		if (!Error.IsEmpty()) AddInfo(Error.Left(600));
	}
	return !HasAnyErrors();
}

namespace ESQL::Stress
{
	/** The editor's progress window with somebody pressing Cancel after a moment. */
	struct FCancelContext final : FFeedbackContext
	{
		int32 Asked = 0, Windows = 0, Buttons = 0;
		virtual void StartSlowTask(const FText& Task, bool bShowCancelButton) override
		{
			++Windows;
			Buttons += bShowCancelButton;
			FFeedbackContext::StartSlowTask(Task, bShowCancelButton);
		}
		virtual void FinalizeSlowTask() override
		{
			FFeedbackContext::FinalizeSlowTask();
			if (Windows == 1 && AfterFirst) AfterFirst();
		}
		virtual void Serialize(const TCHAR* Text, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Previous) Previous->Serialize(Text, Verbosity, Category);
		}
		virtual bool ReceivedUserCancel() override { return ++Asked > 3; }
		FFeedbackContext* Previous = nullptr;
		TFunction<void()> AfterFirst;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCancelTest, "UnrealExtendedSQL.Stress.Workbench.StopARunawayScript", ESQL::Stress::WorkbenchFlags)

bool FESQLStressCancelTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Cancel"));
	// A recursive query with a mistake in its end condition. Bounded here, so the original code still finishes.
	const auto Slow = [](int32 Steps)
	{
		return FString::Printf(TEXT("DELETE FROM note WHERE id IN (WITH RECURSIVE step(n) AS ")
			TEXT("(SELECT 1 UNION ALL SELECT n+1 FROM step WHERE n<%d) SELECT 'x'||n FROM step WHERE n<0);\n"), Steps);
	};
	if (!TestTrue(TEXT("Fixture"), SaveNotes(Scratch, 3, Slow(12000000)))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	FCancelContext Context;
	Context.Previous = GWarn;
	TSharedPtr<FJsonObject> Page;
	FString Error;
	bool bOpened = false;
	{
		TGuardValue<FFeedbackContext*> Guard(GWarn, &Context);
		bOpened = Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error);
	}
	AddInfo(FString::Printf(TEXT("The editor asked %d times whether to stop, in %d windows with %d cancel buttons. %s"),
		Context.Asked, Context.Windows, Context.Buttons, *Error));
	TestTrue(TEXT("A running tool can be stopped"), Context.Asked > 3 && !bOpened);
	TestTrue(TEXT("The progress window offers to cancel"), Context.Buttons == 1);
	// Stopping must leave nothing behind that blocks the next attempt.
	if (!TestTrue(TEXT("Repair"), Scratch.Save(TEXT("scripts/fill.sql"), TEXT("DELETE FROM note WHERE id='note_000002';\n")))) return false;
	TestTrue(TEXT("The repaired project opens. ") + Error, Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error));

	// A slow publication is not interrupted between two files, however often somebody asks for it.
	if (!TestTrue(TEXT("Slow script"), Scratch.Save(TEXT("scripts/fill.sql"), Slow(3000000)))) return false;
	TestTrue(TEXT("Edit. ") + Error, Bench.Run(TEXT("edit"), EditBody(TEXT("note_000001"), TEXT("Published")), Page, Error));
	FCancelContext Never;
	Never.Previous = GWarn;
	Never.Asked = MIN_int32; // The preview before the publication may still be cancelled, so do not press the button.
	Never.AfterFirst = [] { ESQL::FToolHost::Get().Kill(); }; // A new process compiles again. This one would be done before a window opens.
	{
		TGuardValue<FFeedbackContext*> Guard(GWarn, &Never);
		TestTrue(TEXT("Publish. ") + Error, Bench.Run(TEXT("sync"), MakeShared<FJsonObject>(), Page, Error));
	}
	AddInfo(FString::Printf(TEXT("Publishing opened %d windows, %d of them with a cancel button"), Never.Windows, Never.Buttons));
	FString Rows;
	TestTrue(TEXT("The edit is published"), FFileHelper::LoadFileToString(Rows, *(Scratch.Source / TEXT("rows/note.rows.sql"))) && Rows.Contains(TEXT("Published")));
	TestTrue(TEXT("Only the preview of a publication can be cancelled"), Never.Buttons < FMath::Max(1, Never.Windows));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressEditCostTest, "UnrealExtendedSQL.Stress.Workbench.OneEditOneRun", ESQL::Stress::WorkbenchFlags)

bool FESQLStressEditCostTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	auto& Files = FFileCounter::Get();
	const FScratch Scratch(TEXT("Edit"));
	if (!TestTrue(TEXT("Fixture"), SaveNotes(Scratch, 2000))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	TSharedPtr<FJsonObject> Page;
	FString Error;
	if (!Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return false; }
	Files.Reset();
	if (!Bench.Run(TEXT("edit"), EditBody(TEXT("note_000007"), TEXT("Changed")), Page, Error)) { AddError(Error); return false; }
	AddInfo(FString::Printf(TEXT("One cell of 2000 rows: %d tool runs, %lld bytes returned"), Files.ToolRuns(), Files.ReplyBytes()));
	TestEqual(TEXT("Tool runs for one cell without a project extension"), Files.ToolRuns(), 1);
	TestTrue(TEXT("The edit is in the draft"), Page->GetBoolField(TEXT("can_undo")) && Page->GetStringField(TEXT("sql")).Contains(TEXT("Changed")));
	Files.Reset();
	if (!Bench.Run(TEXT("undo"), MakeShared<FJsonObject>(), Page, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("Tool runs for one undo"), Files.ToolRuns(), 1);
	TestTrue(TEXT("The undo restores the draft"), !Page->GetBoolField(TEXT("can_undo")) && Page->GetStringField(TEXT("sql")).IsEmpty());

	// A declared project extension still sees the candidate before the draft changes.
	if (!TestTrue(TEXT("Extension"), Scratch.Save(TEXT("columns/note.json"),
		TEXT(R"({"table":"note","columns":{"body":{"type":"extension","id":"missing_codec","version":1}}})")))) return false;
	const FESQLWorkbench Other(Scratch.Source, Scratch.Root / TEXT("Other"));
	Other.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error);
	TestFalse(TEXT("A missing extension blocks the edit"), Other.Run(TEXT("edit"), EditBody(TEXT("note_000007"), TEXT("Changed")), Page, Error));
	TestTrue(TEXT("It names the extension. ") + Error, Error.Contains(TEXT("missing_codec")));
	TestFalse(TEXT("Nothing reached the draft"), FPaths::FileExists(Other.GetWorkDirectory() / TEXT("drafts/changes.json")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressPathsTest, "UnrealExtendedSQL.Stress.Workbench.AwkwardFolders", ESQL::Stress::WorkbenchFlags)

bool FESQLStressPathsTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Paths"));
	if (!TestTrue(TEXT("Fixture"), SaveNotes(Scratch, 3))) return false;
	int32 Index = 0;
	for (const TCHAR* Name : {TEXT("two  spaces & (more) 100% %TEMP% ^caret"), TEXT("O'Brien's; İstanbul ığüş 雪の国"), TEXT("--work -B dot.d")})
	{
		const FString Source = Scratch.Root / Name / TEXT("Catalog"), Work = Scratch.Root / Name / TEXT("Work dir");
		if (!TestTrue(TEXT("Copy fixture"), FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*Source) &&
			FPlatformFileManager::Get().GetPlatformFile().CopyDirectoryTree(*Source, *Scratch.Source, true))) return false;
		const FESQLWorkbench Bench(Source, Work);
		TSharedPtr<FJsonObject> Page;
		FString Error;
		const FString Body = FString(TEXT("Value from ")) + Name;
		const bool bOpened = Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error);
		TestTrue(FString::Printf(TEXT("Open '%s'. %s"), Name, *Error), bOpened);
		if (!bOpened) continue;
		TestTrue(FString::Printf(TEXT("Edit in '%s'. %s"), Name, *Error), Bench.Run(TEXT("edit"), EditBody(TEXT("note_000001"), Body), Page, Error) &&
			Page->GetArrayField(TEXT("rows"))[1]->AsArray()[1]->AsObject()->GetStringField(TEXT("value")).Equals(Body));
		++Index;
	}
	AddInfo(FString::Printf(TEXT("%d folder names"), Index));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressExchangeTest, "UnrealExtendedSQL.Stress.Workbench.RandomDataTables", ESQL::Stress::WorkbenchFlags)

bool FESQLStressExchangeTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const int32 Start = Seed();
	FRandomStream Random(Start);
	const TCHAR* Alphabet[] = { TEXT("a"), TEXT("Z"), TEXT("0"), TEXT(" "), TEXT("\""), TEXT("'"), TEXT("\\"), TEXT("\n"), TEXT("\r"), TEXT("\t"),
		TEXT(","), TEXT("("), TEXT(")"), TEXT("="), TEXT("|"), TEXT("{"), TEXT("}"), TEXT("é"), TEXT("İ"), TEXT("ı"), TEXT("雪"), TEXT("😀"), TEXT("\x01"), TEXT("None"), TEXT("NULL") };
	const auto RandomText = [&]
	{
		FString Text;
		for (int32 I = Random.RandHelper(9); I > 0; --I) Text += Alphabet[Random.RandHelper(UE_ARRAY_COUNT(Alphabet))];
		return Text;
	};
	for (int32 Round = 0; Round < 400 * Scale(); ++Round)
	{
		// Typed cells through a Data Table and back.
		const int32 Width = Random.RandRange(1, 7), Rows = Random.RandHelper(30);
		TArray<TSharedPtr<FJsonValue>> Names, Lines;
		TArray<FString> Columns;
		for (int32 I = 0; I < Width; ++I)
		{
			Columns.Add(FString::Printf(TEXT("c%d"), I));
			Names.Add(MakeShared<FJsonValueString>(Columns.Last()));
		}
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			TArray<TSharedPtr<FJsonValue>> Cells;
			for (int32 I = 0; I < Width; ++I)
			{
				FString Type, Value;
				switch (Random.RandHelper(5))
				{
				case 0: Type = TEXT("null"); break;
				case 1:
				{
					Type = TEXT("integer");
					const int64 Numbers[] = { 0, 1, -1, MAX_int32, MIN_int32, MAX_int64, MIN_int64, 9007199254740993ll };
					Value = LexToString(Numbers[Random.RandHelper(8)]);
					break;
				}
				case 2:
				{
					Type = TEXT("real");
					const double Numbers[] = { 0., 1., .1, -2.5, 1e-7, 1.7976931348623157e308, 2.2250738585072014e-308, 123456789.123456789, 1. / 3 };
					Value = FString::Printf(TEXT("%.17g"), Numbers[Random.RandHelper(9)]);
					break;
				}
				case 3: Type = TEXT("text"); Value = RandomText(); break;
				default:
					Type = TEXT("blob");
					for (int32 Byte = Random.RandHelper(6); Byte > 0; --Byte) Value += FString::Printf(TEXT("%02x"), Random.RandHelper(256));
					break;
				}
				const auto Cell = MakeShared<FJsonObject>();
				Cell->SetStringField(TEXT("type"), Type);
				Cell->SetStringField(TEXT("value"), Value);
				Cells.Add(MakeShared<FJsonValueObject>(Cell));
			}
			Lines.Add(MakeShared<FJsonValueArray>(Cells));
		}
		FJsonObject Export, Import;
		Export.SetArrayField(TEXT("columns"), Names);
		Export.SetArrayField(TEXT("rows"), Lines);
		auto* Table = NewObject<UDataTable>();
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("Seed %d round %d: export. %s"), Start, Round, *Error), ESQL::FillDataTable(Export, *Table, Error) &&
			ESQL::ReadDataTable(*Table, Columns, Import, Error))) return false;
		const auto& Back = Import.GetArrayField(TEXT("rows"));
		if (!TestEqual(TEXT("Rows"), Back.Num(), Rows)) return false;
		for (int32 Row = 0; Row < Rows; ++Row)
			for (int32 I = 0; I < Width; ++I)
			{
				const auto Sent = Lines[Row]->AsArray()[I]->AsObject(), Got = Back[Row]->AsArray()[I]->AsObject();
				const FString Type = Sent->GetStringField(TEXT("type")), A = Sent->GetStringField(TEXT("value")), B = Got->GetStringField(TEXT("value"));
				const bool bSame = Type.Equals(Got->GetStringField(TEXT("type"))) &&
					(Type == TEXT("real") ? FCString::Atod(*A) == FCString::Atod(*B) : A.Equals(B, ESearchCase::CaseSensitive));
				if (!bSame)
				{
					AddError(FString::Printf(TEXT("Seed %d round %d row %d: %s '%s' came back as '%s'"), Start, Round, Row, *Type, *A, *B));
					return false;
				}
			}
		// A row reference keeps its exact key through the text that pins and properties store.
		FESQLRowRef Ref, Copy;
		Ref.Profile = TEXT("exchange_stress");
		Ref.Table = TEXT("note");
		Ref.Key = RandomText();
		Ref.bHasKey = true;
		const FString Text = ESQL::Properties::ExportReference(Ref);
		if (!ESQL::Properties::ReadReference(Text, Copy) || !ESQL::Properties::Exact(Copy.Key, Ref.Key) || Copy.bHasKey != Ref.bHasKey)
		{
			AddError(FString::Printf(TEXT("Seed %d round %d: key '%s' stored as %s came back as '%s'"), Start, Round, *Ref.Key.ReplaceCharWithEscapedChar(), *Text, *Copy.Key.ReplaceCharWithEscapedChar()));
			return false;
		}
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressWideTest, "UnrealExtendedSQL.Stress.Workbench.WideDataTable", ESQL::Stress::WorkbenchFlags)

bool FESQLStressWideTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	// A Data Table over a Blueprint struct, with ordinary properties instead of the generated exchange rows.
	const int32 Widths[2] = { 8, 128 }, Rows = 200;
	uint64 Cost[2] = {};
	for (int32 Case = 0; Case < 2; ++Case)
	{
		auto* Struct = NewObject<UScriptStruct>(GetTransientPackage(), *(TEXT("StressRow_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		TArray<FString> Columns;
		for (int32 I = Widths[Case] - 1; I >= 0; --I)
			Struct->AddCppProperty(ESQL::NewTestProperty<FInt64Property>(Struct, *FString::Printf(TEXT("column_%dx"), I)));
		for (int32 I = 0; I < Widths[Case]; ++I) Columns.Add(FString::Printf(TEXT("column_%dx"), I));
		Struct->Bind();
		Struct->StaticLink(true);
		auto* Table = NewObject<UDataTable>();
		Table->RowStruct = Struct;
		TArray<uint8> Row;
		Row.SetNumZeroed(Struct->GetStructureSize());
		Struct->InitializeStruct(Row.GetData());
		for (int32 I = 0; I < Widths[Case]; ++I)
			*Struct->FindPropertyByName(*Columns[I])->ContainerPtrToValuePtr<int64>(Row.GetData()) = I * 1000;
		for (int32 I = 0; I < Rows; ++I) Table->AddRow(*FString::Printf(TEXT("Row_%dx"), I), *reinterpret_cast<const FTableRowBase*>(Row.GetData()));
		FJsonObject Import;
		FString Error;
		uint64 Least = MAX_uint64;
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			const uint64 Start = Cycles();
			if (!TestTrue(TEXT("Read a plain table. ") + Error, ESQL::ReadDataTable(*Table, Columns, Import, Error))) return false;
			Least = FMath::Min(Least, Cycles() - Start);
		}
		Cost[Case] = Least / (Rows * Widths[Case]);
		const auto& Last = Import.GetArrayField(TEXT("rows")).Last()->AsArray();
		TestTrue(TEXT("Every column keeps its own value"), Last.Num() == Widths[Case] &&
			Last.Last()->AsObject()->GetStringField(TEXT("value")) == LexToString((Widths[Case] - 1) * 1000));
		TestFalse(TEXT("A missing column is refused"), ESQL::ReadDataTable(*Table, {TEXT("absent")}, Import, Error));
		Table->EmptyTable();
		Table->RowStruct = nullptr;
		Struct->MarkAsGarbage();
	}
	const double Growth = double(Cost[1]) / Cost[0];
	AddInfo(FString::Printf(TEXT("One cell costs %llu cycles among %d columns and %llu among %d"), Cost[0], Widths[0], Cost[1], Widths[1]));
	return TestTrue(FString::Printf(TEXT("One cell among %d columns costs %.1f times one among %d"), Widths[1], Growth, Widths[0]), Growth < 1.8);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressStaleTest, "UnrealExtendedSQL.Stress.Workbench.StaleDataTable", ESQL::Stress::WorkbenchFlags)

bool FESQLStressStaleTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	const FScratch Scratch(TEXT("Stale"));
	if (!TestTrue(TEXT("Fixture"), SaveNotes(Scratch, 6))) return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	TSharedPtr<FJsonObject> Reply;
	FString Error;
	const auto Named = []{ const auto Request = MakeShared<FJsonObject>(); Request->SetStringField(TEXT("table"), TEXT("note")); return Request; };
	auto* Table = NewObject<UDataTable>();
	TArray<FString> Columns;
	if (!Bench.Run(TEXT("init"), Named(), Reply, Error) || !Bench.Run(TEXT("export"), Named(), Reply, Error) ||
		!ESQL::FillDataTable(*Reply, *Table, Error) || !Reply->TryGetStringArrayField(TEXT("columns"), Columns)) { AddError(Error); return false; }
	const auto InTable = [&](int32 Row, const TCHAR* Text)
	{
		TArray<FName> Names = Table->GetRowNames();
		Names.Sort(FNameLexicalLess());
		Table->FindRow<FESQLExchangeRow>(Names[Row], TEXT("Stale"))->Cells[1].Value = FESQLValue::Text(Text);
	};
	const auto Import = [&]
	{
		const auto Request = Named();
		return ESQL::ReadDataTable(*Table, Columns, *Request, Error) && Bench.Run(TEXT("import"), Request, Reply, Error);
	};
	const auto Body = [&](int32 Row)
	{
		return Bench.Run(TEXT("page"), Named(), Reply, Error) ? Reply->GetArrayField(TEXT("rows"))[Row]->AsArray()[1]->AsObject()->GetStringField(TEXT("value")) : Error;
	};
	// The table can be moved in the Content Browser before anybody imports it.
	if (!TestTrue(TEXT("Move the table"), Table->Rename(TEXT("Moved"), CreatePackage(*(TEXT("/Temp/Moved_") + FGuid::NewGuid().ToString(EGuidFormats::Digits))),
		REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty))) return false;
	// One person corrects a row in the workbench while another row changes in the exported table.
	if (!Bench.Run(TEXT("edit"), EditBody(TEXT("note_000001"), TEXT("Newer edit")), Reply, Error)) { AddError(Error); return false; }
	InTable(2, TEXT("From the table"));
	TestTrue(TEXT("Import independent changes. ") + Error, Import());
	TestEqual(TEXT("A later edit survives the import of an older table"), Body(1), FString(TEXT("Newer edit")));
	TestEqual(TEXT("The table's own change arrives"), Body(2), FString(TEXT("From the table")));
	// Both sides changed the same cell. Neither may win silently.
	InTable(1, TEXT("Also the table"));
	TestFalse(TEXT("A conflicting import stops"), Import());
	TestTrue(TEXT("It names the cell. ") + Error, Error.Contains(TEXT("the draft")) && Error.Contains(TEXT("note_000001")));
	TestEqual(TEXT("The draft keeps the newer edit"), Body(1), FString(TEXT("Newer edit")));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCloseTest, "UnrealExtendedSQL.Stress.Workbench.ClosedTabKeepsNothing", ESQL::Stress::WorkbenchFlags)

bool FESQLStressCloseTest::RunTest(const FString&)
{
	using namespace ESQL::Stress;
	using ESQL::Authoring::FindControl;
	const FScratch Scratch(TEXT("Close"));
	if (!TestTrue(TEXT("Fixture"), SaveNotes(Scratch, 5) &&
		Scratch.Save(TEXT("queries/all_notes.sql"), TEXT("SELECT id FROM catalog.note ORDER BY id;\n")) &&
		Scratch.Save(TEXT("queries/all_notes.contract.json"), TEXT(R"({"id":"all_notes","version":1,"mode":"read","cardinality":"many","parameters":[],"columns":[{"id":"out_01","alias":"id","type":"text"}]})"))))
		return false;
	const FESQLWorkbench Bench(Scratch.Source, Scratch.Work);
	const auto Snapshots = []
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		int32 Count = 0;
		for (TObjectIterator<UESQLDesignSnapshot> It; It; ++It) ++Count;
		return Count;
	};
	const int32 Before = Snapshots();
	TArray<TPair<FString, TWeakPtr<SWidget>>> Seen;
	TFunction<void(const FString&, const TSharedRef<SWidget>&)> Remember = [&](const FString& Pane, const TSharedRef<SWidget>& Widget)
	{
		if (Widget == SNullWidget::NullWidget) return;
		Seen.Emplace(Pane, Widget);
		if (FChildren* Children = Widget->GetChildren())
			for (int32 I = 0; I < Children->Num(); ++I) Remember(Pane, Children->GetChildAt(I));
	};
	ESQL::Properties::WithIsolatedWorkbenches([&]
	{
		TSharedPtr<SWidget> Tab = ESQL::MakeWorkbench(Bench);
		for (const TCHAR* Pane : {TEXT("Design query"), TEXT("Run named SQL"), TEXT("Simulate / validate"), TEXT("PIE inspector"), TEXT("Profile / suggest types"),
			TEXT("Schema"), TEXT("New row"), TEXT("New table"), TEXT("Preview SQL"), TEXT("Body of note 3")})
		{
			const auto Button = StaticCastSharedPtr<SButton>(FindControl(Tab.ToSharedRef(), TEXT("SButton"), Pane));
			if (!TestTrue(FString(TEXT("Open ")) + Pane, Button.IsValid())) return;
			Button->SimulateClick();
			Remember(Pane, Tab.ToSharedRef());
		}
		Tab.Reset();
	});
	TMap<FString, int32> Alive;
	for (const auto& Item : Seen) if (Item.Value.IsValid()) ++Alive.FindOrAdd(Item.Key + TEXT(" / ") + Item.Value.Pin()->GetTypeAsString());
	AddInfo(FString::Printf(TEXT("%d widgets of 10 panes were watched"), Seen.Num()));
	for (const auto& Item : Alive) AddError(FString::Printf(TEXT("%d x %s outlived the closed tab"), Item.Value, *Item.Key));
	TestEqual(TEXT("Design snapshots left in memory"), Snapshots(), Before);
	return !HasAnyErrors();
}
#endif
