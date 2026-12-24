// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenMigrations.h"

#include "Misc/FileHelper.h"
#include "Window/ESQLWindowStyle.h"
#include "Window/Screens/ESQLScreenChanges.h"

namespace ESQL::Window
{
void FMigrationsScreen::Opened() { Forget(); }

void FMigrationsScreen::Reset()
{
	Id.Reset();
	Saved.Reset();
	Known.Reset();
	Typed.Reset();
	State.Reset();
	Proposal = {};
	Forget();
}

/** The window remembers which migration is open, because the explorer opens one too. */
void FMigrationsScreen::Load()
{
	const TArray<FString>& All = W.Project.Migrations;
	FString Wanted = W.Recall(TEXT("migration"));
	if (!All.Contains(Wanted)) Wanted = All.IsEmpty() ? FString() : All.Last();
	if (Wanted == Id && Known == W.Project.Revision) return;
	const FString Old = Saved;
	if (Wanted != Id) { Typed.Reset(); Forget(); }
	Id = Wanted;
	Known = W.Project.Revision;
	W.Remember(TEXT("migration"), Id, false);
	Saved.Reset();
	State = TEXT("Published");
	if (Id.IsEmpty()) return;
	if (const auto Reply = W.Call(TEXT("file_read"), Json({{TEXT("folder"), TEXT("migrations")}})))
		if (const auto Files = Member(*Reply, TEXT("files"))) Saved = Str(*Files, *Path());
	FString Published;
	if (!FFileHelper::LoadFileToString(Published, *(W.Bench.GetSourceDirectory() / Path()))) State = TEXT("New");
	else if (!Published.Replace(TEXT("\r\n"), TEXT("\n")).Equals(Saved, ESearchCase::CaseSensitive)) State = TEXT("Edited");
	// A rehearsal belongs to its text and to the data it ran on.
	if (!Saved.Equals(Old, ESearchCase::CaseSensitive)) Forget();
}

FItems FMigrationsScreen::Tools()
{
	Load();
	if (Id.IsEmpty())
		return {Ic(TEXT("history"), TEXT("gold")), Text(TEXT("Migrations"), TEXT("h3")), Grow(), Btn(TEXT("newMigration"), TEXT("New migration"), TEXT("plus"), TEXT("primary"))};
	return {Ic(TEXT("history"), TEXT("gold")), Clip(Text(Id, TEXT("h3"))), State == TEXT("Published") ? None() : Tag(State, TEXT("warn")),
		Btn(TEXT("newMigration"), TEXT("New migration"), TEXT("plus")), Grow(),
		Btn(TEXT("rehearse"), TEXT("Run rehearsal"), TEXT("play"), TEXT("primary"), TEXT("Run on a scratch copy · Ctrl+Enter"))};
}

FWidget FMigrationsScreen::Body()
{
	Load();
	if (Id.IsEmpty()) return Blank(TEXT("This project has no migration drafts."), {Btn(TEXT("newMigration"), TEXT("New migration"), TEXT("plus"), TEXT(""))});
	FInput Look;
	Look.Class = TEXT("sql");
	Look.Label = TEXT("Migration SQL");
	int32 Lines = 1;
	for (const TCHAR Letter : Current()) Lines += Letter == '\n';
	return Page(TEXT("migration ") + Id, {
		Card({Text(TEXT("Migration SQL"), TEXT("h3")), Row({Btn(TEXT("migrationRename"), TEXT("Rename"), TEXT("edit")),
				Btn(TEXT("migrationReset"), TEXT("Reset"), TEXT("undo"), TEXT("clear"), TEXT("Back to the published text"), State != TEXT("Edited")),
				Btn(TEXT("migrationDelete"), TEXT("Delete"), TEXT("trash"))})},
			{TextArea(TEXT("#migrationText"), Current(), FMath::Clamp(Lines + 2, 6, 24), Look)}),
		P(TEXT("The runner owns the transaction. Omit BEGIN and COMMIT. Each run starts from a fresh copy of the current draft."), TEXT("small mute")),
		W.Live(TEXT("migrationReport"), [this] { return ReportView(); })});
}

FWidget FMigrationsScreen::ReportView() const
{
	if (!Failure.IsEmpty()) return Notice(TEXT("Rehearsal failed\n") + Failure + TEXT("\nScratch copy discarded. Correct the SQL and run again."), TEXT("warn"));
	TArray<TArray<FCell>> Lines;
	for (const TCHAR* Step : {TEXT("Apply SQL on copy"), TEXT("Foreign key check"), TEXT("Integrity check")}) Lines.Add({Step, Report ? TEXT("Passed") : TEXT("Pending")});
	const FWidget Checks = Card({Text(TEXT("Migration checks"), TEXT("h3"))}, {SimpleGrid({TEXT("Step"), TEXT("Result")}, Lines)});
	if (!Report) return Checks;
	const auto Before = Member(*Report, TEXT("before")), After = Member(*Report, TEXT("after"));
	const auto Objects = [](const FJsonObject& Side)
	{
		TMap<FString, FString> Result;
		for (const auto& Item : Items(Side, TEXT("objects")))
			Result.Add(Item->AsArray()[0]->AsString() + TEXT(" ") + Item->AsArray()[1]->AsString(), Item->AsArray()[2]->AsString());
		return Result;
	};
	const auto Old = Objects(*Before), New = Objects(*After);
	TArray<FString> Changed;
	for (const auto& Item : Old) if (const FString* Now = New.Find(Item.Key); !Now || !Now->Equals(Item.Value, ESearchCase::CaseSensitive)) Changed.Add(Item.Key);
	for (const auto& Item : New) if (!Old.Contains(Item.Key)) Changed.Add(Item.Key);
	FItems Sections;
	for (const FString& Key : Changed)
	{
		const FString *Was = Old.Find(Key), *Now = New.Find(Key);
		Sections.Add(Section(Key + TEXT(" · ") + (!Was ? TEXT("Added") : !Now ? TEXT("Removed") : TEXT("Changed")),
			{Panes({{TEXT("Before"), TEXT("h4 mute"), Was ? *Was : FString(TEXT("Absent"))}, {TEXT("After"), TEXT("h4 mute"), Now ? *Now : FString(TEXT("Absent"))}})},
			Sections.IsEmpty(), TEXT("migration ") + Key));
	}
	FFlex Passed;
	Passed.bColumn = true;
	Passed.Align = EAlign::Stretch;
	Passed.Gap = 1;
	Passed.Pad = FMargin(13, 11);
	Passed.Ink = Style::Color(TEXT("#bfdafa"));
	Passed.Back = Style::Box(TEXT("#222e3c"), TEXT("#304258"), 5);
	return Col({Flex({Wrap({Text(TEXT("The candidate passed SQLite checks."), TEXT("small bold green")), Text(TEXT("The original database is unchanged."), TEXT("small"))}, 4),
			P(FString::Printf(TEXT("Schema revision %d → %d · %s · %d row writes"), Int(*Before, TEXT("revision")), Int(*After, TEXT("revision")),
				*Plural(Changed.Num(), TEXT("schema change")), Int(*After, TEXT("writes")) - Int(*Before, TEXT("writes"))), TEXT("small"))}, Passed),
		Sections.IsEmpty() ? None() : Card({}, Sections), Checks}, 12);
}

FItems FMigrationsScreen::Foot()
{
	if (Id.IsEmpty()) return {};
	return {Clip(Small(TEXT("Disposable rehearsal"))), Grow(), Btn(TEXT("migrationFile"), TEXT("Export SQL"), TEXT("download"))};
}

FPanel FMigrationsScreen::Details()
{
	const FWidget Release = Section(TEXT("Release"), {P(TEXT("Compare the world's tables with the last release of the game, and run the upgrade on archived saves."), TEXT("mute small")),
		Btn(TEXT("releasePropose"), TEXT("Propose a release…"), TEXT("rocket"), TEXT("")), Btn(TEXT("releaseCheck"), TEXT("Check archived saves…"), TEXT("valid"), TEXT(""))});
	if (Id.IsEmpty())
		return {TEXT("Migration details"), {Section(TEXT("Script"), {P(TEXT("A migration changes an existing save. Test it here on a private copy of the draft."), TEXT("mute small"))}), Release}};
	return {TEXT("Migration details"), {Section(TEXT("Script"), {Field(TEXT("Owner"), Tag(TEXT("Manual SQL"))), Field(TEXT("Input"), Text(TEXT("Draft snapshot"))),
			Field(TEXT("File"), P(Path(), TEXT("mono small"))),
			P(TEXT("Set PRAGMA user_version explicitly to test a new schema revision. Export downloads only the SQL in this editor."), TEXT("mute small"))}),
		Section(TEXT("Safety"), {P(TEXT("SQLite checks cover structure and foreign keys. Review data loss, game rules, crash recovery and release compatibility separately."), TEXT("mute small"))}), Release}};
}

/** Several files are one undo step. Without a text the file goes. */
bool FMigrationsScreen::Write(const TArray<TPair<FString, TOptional<FString>>>& Files, const FString& Open)
{
	FCells List;
	for (const auto& File : Files)
	{
		const auto Item = Json({{TEXT("path"), TEXT("migrations/") + File.Key + TEXT(".sql")}});
		if (File.Value) Item->SetStringField(TEXT("text"), File.Value.GetValue());
		else Item->SetField(TEXT("text"), MakeShared<FJsonValueNull>());
		List.Add(MakeShared<FJsonValueObject>(Item));
	}
	if (!W.Call(TEXT("file_save"), Json({{TEXT("files"), List}}))) return false;
	Typed.Reset();
	W.Remember(TEXT("migration"), Open, false);
	return true;
}

bool FMigrationsScreen::Save()
{
	if (!Typed) return true;
	const FString Text = Typed->TrimEnd() + TEXT("\n");
	if (Text.Equals(Saved, ESearchCase::CaseSensitive)) { Typed.Reset(); return true; }
	if (!Write({{Id, Text}}, Id)) return false;
	Saved = Text;
	return true;
}

void FMigrationsScreen::OnInput(const FString& Control, const FString& Value)
{
	if (Control != TEXT("#migrationText")) return;
	Typed = Value;
	Forget();
	W.RedrawPart(TEXT("migrationReport"));
}

void FMigrationsScreen::OnChange(const FString& Control, const FString& Value)
{
	if (Control != TEXT("#migrationText") || Id.IsEmpty() || W.Tab != TEXT("migration")) return;
	Typed = Value;
	if (Save()) W.Redraw();
}

bool FMigrationsScreen::OnKey(const FKeyEvent& Event, const FString& Control)
{
	if (Control != TEXT("#migrationText") || Event.GetKey() != EKeys::Enter || !(Event.IsControlDown() || Event.IsCommandDown())) return false;
	Typed = W.Value(Control);
	W.Dispatch(TEXT("rehearse"));
	return true;
}

bool FMigrationsScreen::CanLeave(const FString&) { return Save(); }

void FMigrationsScreen::Rehearse()
{
	Forget();
	Report = W.Call(TEXT("migration_run"), Json({{TEXT("sql"), Current()}}), &Failure);
	W.Redraw();
	if (Report) W.Tell(TEXT("Scratch migration passed foreign key and integrity checks."));
}

/** The name without its number. Empty after telling what is wrong with it. */
FString FMigrationsScreen::NameFrom(const TCHAR* Control)
{
	const FString Name = W.Value(Control).TrimStartAndEnd();
	bool bValid = !Name.IsEmpty() && Name.Len() <= 50 && Name[0] >= 'a' && Name[0] <= 'z';
	for (const TCHAR Letter : Name) bValid &= (Letter >= 'a' && Letter <= 'z') || (Letter >= '0' && Letter <= '9') || Letter == '_';
	if (!bValid) W.Fail(TEXT("Enter a lower_case name beginning with a letter."));
	return bValid ? Name : FString();
}

bool FMigrationsScreen::Act(const FString& Name, const FString& Key, const FString&)
{
	FInput Look;
	Look.Hint = TEXT("add_priority");
	Look.MaxLength = 50;
	if (Name == TEXT("newMigration"))
	{
		if (W.Tab == TEXT("migration") && !Save()) return true;
		W.Modal(TEXT("New migration"), {Field(TEXT("Name"), Input(TEXT("#migrationName"), {}, Look)),
			P(TEXT("The number counts on by itself. The file is written when you publish."), TEXT("mute small")), ModalBtns(TEXT("newMigrationOk"), TEXT("Create migration"))});
		return true;
	}
	if (Name == TEXT("newMigrationOk"))
	{
		const FString Title = NameFrom(TEXT("#migrationName"));
		if (Title.IsEmpty()) return true;
		int32 Number = 0;
		for (const FString& Item : W.Project.Migrations) Number = FMath::Max(Number, FCString::Atoi(*Item.Left(4)));
		const FString New = FString::Printf(TEXT("%04d_%s"), Number + 1, *Title);
		const FString Table = W.Project.Tables.IsEmpty() ? FString(TEXT("items")) : W.Project.Tables[0].Name;
		if (!Write({{New, FString(TEXT("ALTER TABLE \"") + Table + TEXT("\" ADD COLUMN priority INTEGER NOT NULL DEFAULT 0;\n"))}}, New)) return true;
		W.CloseModal();
		W.Refresh();
		W.Go(TEXT("migration"));
		return true;
	}
	if (Name.StartsWith(TEXT("release")))
	{
		if (Name == TEXT("releasePropose") || Name == TEXT("releaseCheck")) { if (W.Tab != TEXT("migration") || Save()) ShowRelease(Name == TEXT("releasePropose")); return true; }
		if (Name == TEXT("releasePlan"))
		{
			if (W.Outside.PickFile(TEXT("Choose the release plan"), PlanFile.IsEmpty() ? FPaths::ProjectDir() : FPaths::GetPath(PlanFile), TEXT("Release plan|*.json"), PlanFile)) ShowRelease(bPropose);
			return true;
		}
		if (Name == TEXT("releaseFolder"))
		{
			if (W.Outside.PickFolder(TEXT("Choose the folder with archived saves"), Archive.IsEmpty() ? FPaths::ProjectDir() : Archive, Archive)) ShowRelease(bPropose);
			return true;
		}
		if (Name == TEXT("releaseRun"))
		{
			const bool bWith = W.Checked(TEXT("#releaseWith"));
			W.Remember(TEXT("release with"), bWith ? TEXT("true") : TEXT("false"), false);
			if (bPropose) W.Busy(TEXT("Comparing with the last release"), [this] { ShowProposal(); });
			else W.Busy(TEXT("Upgrading private copies of the saves"), [this] { CheckSaves(INDEX_NONE); });
			return true;
		}
		if (Name == TEXT("releaseSuite")) { W.Busy(TEXT("Running the release checks"), [this, Index = FCString::Atoi(*Key)] { CheckSaves(Index); }); return true; }
		if (Name == TEXT("releaseSave")) { SaveProposal(); return true; }
	}
	if (W.Tab != TEXT("migration") || Id.IsEmpty()) return false;
	if (Name == TEXT("rehearse"))
	{
		if (Save()) W.Busy(TEXT("Running on a temporary copy"), [this] { Rehearse(); });
		return true;
	}
	if (Name == TEXT("migrationReset"))
	{
		W.Modal(TEXT("Replace migration SQL?"), {P(TEXT("Go back to the published text of ") + Id + TEXT("? You can undo this action.")), ModalBtns(TEXT("replaceMigration"), TEXT("Replace SQL"))});
		return true;
	}
	if (Name == TEXT("replaceMigration"))
	{
		Typed.Reset();
		if (!W.Call(TEXT("change_revert"), Json({{TEXT("id"), TEXT("file:") + Path()}}))) return true;
		W.CloseModal();
		W.Redraw();
		return true;
	}
	if (Name == TEXT("migrationRename"))
	{
		if (!Save()) return true;
		W.Modal(TEXT("Rename ") + Id, {Field(TEXT("Name"), Input(TEXT("#migrationName"), Id.RightChop(5), Look)), P(TEXT("Its number ") + Id.Left(4) + TEXT(" stays."), TEXT("mute small")),
			ModalBtns(TEXT("migrationRenameOk"), TEXT("Rename migration"))});
		return true;
	}
	if (Name == TEXT("migrationRenameOk"))
	{
		const FString Title = NameFrom(TEXT("#migrationName"));
		if (Title.IsEmpty()) return true;
		const FString New = Id.Left(5) + Title;
		if (New != Id && !Write({{Id, TOptional<FString>()}, {New, Saved}}, New)) return true;
		W.CloseModal();
		W.Redraw();
		return true;
	}
	if (Name == TEXT("migrationDelete"))
	{
		W.Modal(TEXT("Delete ") + Id + TEXT("?"), {P(TEXT("Remove this migration from the draft? You can undo this action.")),
			Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("migrationDeleteOk"), TEXT("Delete migration"), TEXT("trash"), TEXT("danger"))})});
		return true;
	}
	if (Name == TEXT("migrationDeleteOk"))
	{
		if (!Write({{Id, TOptional<FString>()}}, FString())) return true;
		W.CloseModal();
		W.Redraw();
		return true;
	}
	if (Name == TEXT("migrationFile"))
	{
		if (Current().TrimStartAndEnd().IsEmpty()) { W.Fail(TEXT("Enter SQL before exporting.")); return true; }
		FString File;
		if (!W.Outside.SaveFile(TEXT("Export migration"), W.Recall(TEXT("exchange folder"), FPaths::ProjectDir()), Id + TEXT(".sql"), TEXT("SQL files|*.sql"), File)) return true;
		if (!FFileHelper::SaveStringToFile(Current(), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) W.Fail(TEXT("The file could not be written: ") + File);
		else W.Tell(TEXT("Exported ") + FPaths::GetCleanFilename(File) + TEXT("."));
		return true;
	}
	return false;
}

namespace
{
	const FScreenEntry MigrationsEntry(TEXT("migration"), [](FWindow& W) { return MakeShared<FMigrationsScreen>(W); });
}
}
