// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPageDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Script/ESGPageScript.h"
#include "../Script/ESGScript.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformFileManager.h"
#include "ImageUtils.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SQLiteDatabase.h"
#include "UObject/Package.h"
#include "Widgets/Docking/SDockTab.h"
#include "Windows/WindowsHWrapper.h"

namespace
{
	using namespace ESG::Page;

	constexpr EAutomationTestFlags Kind = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** A folder for one test. It goes away with the test. */
	struct FRoom
	{
		const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/ExtendedSQLGameplay") / FGuid::NewGuid().ToString(EGuidFormats::Short));
		const FString Example = FOutside::Real().Example;

		FRoom() { IFileManager::Get().MakeDirectory(*Folder, true); }
		~FRoom() { IFileManager::Get().DeleteDirectory(*Folder, false, true); }
		FOutside Outside() const { return FDriver::Quiet(Folder / TEXT("Editor"), Example); }
		FString Copy(const TCHAR* Name) const
		{
			const FString To = Folder / Name;
			IFileManager::Get().Copy(*To, *Example);
			return To;
		}
	};

	bool Write(const FString& Path, const TCHAR* Sql)
	{
		FSQLiteDatabase Database;
		const bool bDone = Database.Open(*Path, ESQLiteDatabaseOpenMode::ReadWriteCreate) && Database.Execute(Sql);
		Database.Close();
		return bDone;
	}

	/** Everything that a database says: table and row, with the kind of each value. */
	TSet<FString> Content(const FString& Path)
	{
		TSet<FString> Out;
		FSQLiteDatabase Database;
		if (!Database.Open(*Path, ESQLiteDatabaseOpenMode::ReadOnly)) return Out;
		TArray<FString> Tables;
		Database.Execute(TEXT("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite_%'"), [&](const FSQLitePreparedStatement& Row) { FString Name; Row.GetColumnValueByIndex(0, Name); Tables.Add(Name); return ESQLitePreparedStatementExecuteRowResult::Continue; });
		for (const FString& Table : Tables)
		{
			TArray<FString> Parts;
			Database.Execute(*FString::Printf(TEXT("SELECT name FROM pragma_table_info('%s')"), *Table), [&](const FSQLitePreparedStatement& Row) { FString Name; Row.GetColumnValueByIndex(0, Name); Parts.Add(FString::Printf(TEXT("'%s=' || quote(\"%s\")"), *Name, *Name)); return ESQLitePreparedStatementExecuteRowResult::Continue; });
			Database.Execute(*FString::Printf(TEXT("SELECT %s FROM \"%s\""), *FString::Join(Parts, TEXT(" || ' ' || ")), *Table), [&](const FSQLitePreparedStatement& Row) { FString Text; Row.GetColumnValueByIndex(0, Text); Out.Add(Table + TEXT(": ") + Text); return ESQLitePreparedStatementExecuteRowResult::Continue; });
		}
		Database.Close();
		return Out;
	}

	/** The rows that only one of two databases has, without the notes that the editor keeps for itself. */
	TArray<FString> Apart(const FString& One, const FString& Two)
	{
		const TSet<FString> A = Content(One), B = Content(Two);
		TArray<FString> Out;
		for (const FString& Row : A) if (!B.Contains(Row)) Out.Add(TEXT("- ") + Row);
		for (const FString& Row : B) if (!A.Contains(Row)) Out.Add(TEXT("+ ") + Row);
		return Out;
	}

	FString WordsOf(const FDriver& Driver, const TCHAR* Selector)
	{
		const TArray<FElement*> Found = Driver.All(Selector);
		return Found.Num() ? FDriver::Words(*Found[0]) : FString();
	}

	TArray<TSharedPtr<FJsonValue>> StepsIn(const FString& Text)
	{
		TArray<TSharedPtr<FJsonValue>> Steps;
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Steps);
		return Steps;
	}
}

// The script of the page has one set of variables, so there is one page at a time.
#define ALONE() if (FPage::Get()) { AddError(TEXT("Close the Extended SQL Gameplay window first, then run this test.")); return false; }
#define DO(What) TestTrue(FString(TEXT(#What ". ")) + Driver.Problem, What)
#define SAYS(Text) TestTrue(FString::Printf(TEXT("\"%s\" in \"%s\""), TEXT(Text), *Driver.Message()), Driver.Message().Contains(TEXT(Text)))

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorReviewTest, "UnrealExtendedSQLGameplay.Editor.Review", Kind)

/** The acceptance run that the page itself carries, through all thirteen studios. */
bool FESGEditorReviewTest::RunTest(const FString&)
{
	ALONE();
	const int32 Before = LiveBoxes();
	{
		const FRoom Room;
		FDriver Driver(Room.Outside(), FIntPoint(1600, 960));
		FString Text;
		Driver.Page().Guard([&] { Text = ToFString(JsonText(Call(GlobalOf(TEXT("reviewSteps")), {}))); });
		const TArray<TSharedPtr<FJsonValue>> Steps = StepsIn(Text);
		TestTrue(TEXT("The page has a review"), Steps.Num() > 90);
		for (int32 At = 0; At < Steps.Num(); ++At)
		{
			const TSharedRef<FJsonObject> Result = Driver.Step(*Steps[At]->AsObject(), Room.Folder, FString());
			FString Wrong;
			if (Result->TryGetStringField(TEXT("error"), Wrong)) AddError(FString::Printf(TEXT("Step %d: %s"), At + 1, *Wrong));
			if (Result->HasField(TEXT("exceptions"))) AddError(FString::Printf(TEXT("Step %d: the script failed"), At + 1));
		}
		TestTrue(TEXT("Nothing differs from the file"), WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("unchanged")));
	}
	TestEqual(TEXT("Nothing is left in memory"), LiveBoxes(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorFilesTest, "UnrealExtendedSQLGameplay.Editor.Files", Kind)

/** A database is opened, changed, saved, saved under another name, and changed by somebody else meanwhile. */
bool FESGEditorFilesTest::RunTest(const FString&)
{
	ALONE();
	const FRoom Room;
	const FString First = Room.Copy(TEXT("Harbour.db")), Second = Room.Folder / TEXT("Second.db");
	FDriver Driver(Room.Outside(), FIntPoint(1600, 960));
	Driver.Outside.Open = [&](const FString&, const FString&) { return First; };
	Driver.Outside.Save = [&](const FString&, const FString&, const FString&) { return Second; };
	Driver.Reopen();
	const auto Rename = [&](const TCHAR* Title) { return Driver.Click(TEXT("#open-items")) && Driver.Click(TEXT("row:item:field_tonic")) && Driver.Type(TEXT("#title"), Title); };
	const auto Press = [&](const TCHAR* Keys) { const bool bDone = Driver.Key(Keys); Driver.Settle(100); return bDone; };

	DO(Driver.Click(TEXT("#homeOpen")));
	SAYS("Harbour.db is open. 172");

	// One change, one row.
	DO(Rename(TEXT("Field draught")));
	DO(Press(TEXT("Ctrl+S")));
	SAYS("Saved to Harbour.db.");
	TArray<FString> Rows = Apart(Room.Example, First);
	TestEqual(TEXT("A new title changes one row"), Rows.Num(), 2);
	for (const FString& Row : Rows) TestTrue(Row.Left(160), Row.Contains(TEXT("item_def: item_id='field_tonic'")));
	TestTrue(TEXT("The new title is in the file"), Rows.Num() == 2 && Rows[1].Contains(TEXT("title='Field draught'")));

	// Undo reaches back over a save.
	DO(Driver.Click(TEXT("#undo")));
	DO(Press(TEXT("Ctrl+S")));
	Rows = Apart(Room.Example, First);
	TestEqual(TEXT("Undone and saved, the file says what it said"), Rows.Num(), 0);

	// A draft outlives the window.
	DO(Rename(TEXT("Night draught")));
	Driver.Reopen();
	TestTrue(TEXT("The same file is open again"), WordsOf(Driver, TEXT("#database")).Contains(TEXT("Harbour.db")));
	TestTrue(TEXT("The draft is there again"), WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("1 change")));
	TestEqual(TEXT("A draft does not touch the file"), Apart(Room.Example, First).Num(), 0);

	// Under another name. Later saves go there.
	DO(Press(TEXT("Ctrl+Shift+S")));
	SAYS("Saved to Second.db. Later saves go there.");
	TestEqual(TEXT("The first file stays"), Apart(Room.Example, First).Num(), 0);
	TestEqual(TEXT("The second one has the draft"), Apart(Room.Example, Second).Num(), 2);

	// Somebody else changes another record.
	TestTrue(TEXT("Another program writes"), Write(Second, TEXT("UPDATE item_def SET title = 'Hemp rope' WHERE item_id = 'rope'")));
	DO(Rename(TEXT("Dawn draught")));
	DO(Press(TEXT("Ctrl+S")));
	TestTrue(TEXT("The editor asks before it goes on"), WordsOf(Driver, TEXT("#modal")).Contains(TEXT("changed on disk")));
	DO(Driver.Click(TEXT("#mergeAll")));
	Driver.Settle(200);
	Rows = Apart(Room.Example, Second);
	TestEqual(TEXT("Both changes are in the file"), Rows.Num(), 4);
	TestTrue(TEXT("Theirs"), Rows.ContainsByPredicate([](const FString& R) { return R.StartsWith(TEXT("+")) && R.Contains(TEXT("title='Hemp rope'")); }));
	TestTrue(TEXT("Mine"), Rows.ContainsByPredicate([](const FString& R) { return R.StartsWith(TEXT("+")) && R.Contains(TEXT("title='Dawn draught'")); }));

	// A file that source control holds.
	IPlatformFile& Disk = FPlatformFileManager::Get().GetPlatformFile();
	Disk.SetReadOnly(*Second, true);
	DO(Rename(TEXT("Dusk draught")));
	DO(Press(TEXT("Ctrl+S")));
	SAYS("is read-only");
	TestTrue(TEXT("The draft is kept"), WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("1 change")));
	Driver.Page().Outside.CheckOut = [&](const FString& Path) { return Disk.SetReadOnly(*Path, false); };
	DO(Press(TEXT("Ctrl+S")));
	SAYS("Saved to Second.db.");

	// A file that another program holds.
	{
		const TUniquePtr<IFileHandle> Held(Disk.OpenRead(*Second, false));
		DO(Rename(TEXT("Noon draught")));
		DO(Press(TEXT("Ctrl+S")));
		SAYS("Not saved.");
	}
	DO(Press(TEXT("Ctrl+S")));
	SAYS("Saved to Second.db.");

	// The same for a program that would let others take the file away. Whatever happens, there is a whole file at the end.
	{
		const HANDLE Held = ::CreateFileW(*Second.Replace(TEXT("/"), TEXT("\\")), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
		TestTrue(TEXT("The file is held"), Held != INVALID_HANDLE_VALUE);
		DO(Rename(TEXT("Late draught")));
		DO(Press(TEXT("Ctrl+S")));
		::CloseHandle(Held);
	}
	TestTrue(TEXT("The file is whole"), Content(Second).Num() > 500);
	DO(Press(TEXT("Ctrl+S")));
	TestTrue(TEXT("The last title is in it"), Apart(Room.Example, Second).ContainsByPredicate([](const FString& R) { return R.Contains(TEXT("title='Late draught'")); }));

	// Changes that another program left in a log. They belong to the file as it is.
	FFileHelper::SaveStringToFile(TEXT("frames"), *(Second + TEXT("-wal")));
	DO(Rename(TEXT("Last draught")));
	DO(Press(TEXT("Ctrl+S")));
	SAYS("Second.db-wal still holds changes");
	IFileManager::Get().Delete(*(Second + TEXT("-wal")));
	DO(Press(TEXT("Ctrl+S")));
	SAYS("Saved to Second.db.");
	TArray<FString> Left;
	IFileManager::Get().FindFiles(Left, *(Room.Folder / TEXT("*")), true, false);
	TestEqual(TEXT("Nothing is left beside the files"), Left.Num(), 2);
	TestEqual(TEXT("The script had no errors"), PageErrors().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorNamesTest, "UnrealExtendedSQLGameplay.Editor.Names", Kind)

/** A saved world finds a record again by the IDs that the file has had for it. */
bool FESGEditorNamesTest::RunTest(const FString&)
{
	ALONE();
	const FRoom Room;
	const FString File = Room.Copy(TEXT("Harbour.db"));
	FDriver Driver(Room.Outside(), FIntPoint(1600, 960));
	Driver.Outside.Open = [&](const FString&, const FString&) { return File; };
	Driver.Reopen();
	const auto Press = [&](const TCHAR* Keys) { const bool bDone = Driver.Key(Keys); Driver.Settle(100); return bDone; };
	const auto Rename = [&](const TCHAR* Id) { return Driver.Click(TEXT("#rename")) && Driver.Type(TEXT("#newId"), Id) && Driver.Click(TEXT("#applyId")); };
	const auto Was = [&](const TCHAR* Id)
	{
		FString Out = TEXT("no such item");
		FSQLiteDatabase Database;
		if (Database.Open(*File, ESQLiteDatabaseOpenMode::ReadOnly))
			Database.Execute(*FString::Printf(TEXT("SELECT was FROM item_def WHERE item_id = '%s'"), Id), [&](const FSQLitePreparedStatement& Row) { Row.GetColumnValueByIndex(0, Out); return ESQLitePreparedStatementExecuteRowResult::Continue; });
		Database.Close();
		return Out;
	};

	DO(Driver.Click(TEXT("#homeOpen")));
	DO(Driver.Click(TEXT("#open-items")) && Driver.Click(TEXT("row:item:field_tonic")));
	// Two names in one sitting. No save has ever seen the first one.
	DO(Rename(TEXT("tonic_draft")));
	DO(Rename(TEXT("harbour_tonic")));
	DO(Press(TEXT("Ctrl+S")));
	SAYS("Saved to Harbour.db.");
	TestEqual(TEXT("The file remembers the name that it had"), Was(TEXT("harbour_tonic")), FString(TEXT("[\"field_tonic\"]")));
	TestEqual(TEXT("The old name has gone"), Was(TEXT("field_tonic")), FString(TEXT("no such item")));

	// There and back without a save is no change at all.
	DO(Rename(TEXT("brew")));
	DO(Rename(TEXT("harbour_tonic")));
	TestTrue(TEXT("Nothing differs"), WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("unchanged")) || WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("Saved")));

	// Back to the first name after a save. Both have been in files, in this order.
	DO(Rename(TEXT("field_tonic")));
	DO(Press(TEXT("Ctrl+S")));
	TestEqual(TEXT("Both names in their order"), Was(TEXT("field_tonic")), FString(TEXT("[\"field_tonic\",\"harbour_tonic\"]")));

	// Another item takes over a name that is free now. The first one still knows it.
	DO(Rename(TEXT("quay_tonic")));
	DO(Driver.Click(TEXT("row:item:rope")));
	DO(Rename(TEXT("field_tonic")));
	DO(Press(TEXT("Ctrl+S")));
	TestEqual(TEXT("The one that gave the name away"), Was(TEXT("quay_tonic")), FString(TEXT("[\"field_tonic\",\"harbour_tonic\",\"field_tonic\"]")));
	TestEqual(TEXT("The one that took it over"), Was(TEXT("field_tonic")), FString(TEXT("[\"rope\"]")));

	// A copy is something new.
	DO(Press(TEXT("Ctrl+D")));
	DO(Press(TEXT("Ctrl+S")));
	TestEqual(TEXT("A copy was never called anything else"), Was(TEXT("field_tonic_copy")), FString(TEXT("[]")));
	TestEqual(TEXT("The script had no errors"), PageErrors().Num(), 0);

	// A file from before this column gets it with the first rename.
	const FString Older = Room.Copy(TEXT("Older.db"));
	TestTrue(TEXT("An older file"), Write(Older, TEXT("ALTER TABLE item_def DROP COLUMN was")));
	Driver.Outside.Open = [&](const FString&, const FString&) { return Older; };
	Driver.Reopen();
	DO(Press(TEXT("Ctrl+O")));
	SAYS("Older.db is open.");
	DO(Driver.Click(TEXT("#open-items")) && Driver.Click(TEXT("row:item:field_tonic")));
	DO(Rename(TEXT("harbour_tonic")));
	DO(Press(TEXT("Ctrl+S")));
	SAYS("Saved to Older.db.");
	TestTrue(TEXT("It has the column and the name"), Content(Older).Array().ContainsByPredicate([](const FString& R) { return R.Contains(TEXT("item_id='harbour_tonic'")) && R.Contains(TEXT("was='[\"field_tonic\"]'")); }));
	TestEqual(TEXT("The script had no errors"), PageErrors().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorOddFilesTest, "UnrealExtendedSQLGameplay.Editor.OddFiles", Kind)

/** Files that are no gameplay databases, dropped files, files that are gone and a database without rows. */
bool FESGEditorOddFilesTest::RunTest(const FString&)
{
	ALONE();
	const FRoom Room;
	const FString Note = Room.Folder / TEXT("Note.db"), Other = Room.Folder / TEXT("Other.db"), Good = Room.Copy(TEXT("Good.db")), Fresh = Room.Folder / TEXT("Fresh"), Cut = Room.Folder / TEXT("Cut.db");
	FFileHelper::SaveStringToFile(TEXT("This is no database at all, only a note that somebody has named so."), *Note);
	TestTrue(TEXT("Another database"), Write(Other, TEXT("CREATE TABLE note (id INTEGER PRIMARY KEY, text TEXT)")));
	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *Good);
	Bytes.SetNum(Bytes.Num() / 3);
	FFileHelper::SaveArrayToFile(Bytes, *Cut);
	FString Path;
	FDriver Driver(Room.Outside(), FIntPoint(1600, 960));
	Driver.Outside.Open = [&](const FString&, const FString&) { return Path; };
	Driver.Outside.Save = [&](const FString&, const FString&, const FString&) { return Fresh; };
	Driver.Reopen();
	const auto IsExample = [&] { return WordsOf(Driver, TEXT("#database")).Contains(TEXT("Saltmere.db example")); };

	DO(Driver.Key(TEXT("Ctrl+O")));
	TestTrue(TEXT("Nothing was chosen, nothing happens"), IsExample() && Driver.Message().IsEmpty());
	for (const FString& Bad : {Note, Other, Cut, Room.Folder / TEXT("Gone.db")})
	{
		Path = Bad;
		DO(Driver.Key(TEXT("Ctrl+O")));
		Driver.Settle(100);
		TestFalse(FPaths::GetCleanFilename(Bad) + TEXT(" is refused with a reason"), Driver.Message().IsEmpty());
		TestTrue(FPaths::GetCleanFilename(Bad) + TEXT(" does not take the place of the open one"), IsExample());
	}
	Path = Other;
	DO(Driver.Key(TEXT("Ctrl+O")));
	Driver.Settle(100);
	SAYS("no gameplay tables");

	Driver.Page().DropFile(Good, FVector2f(800, 480));
	Driver.Settle(100);
	SAYS("Good.db is open. 172");

	// From the list of files that were open before.
	DO(Driver.Click(TEXT("#database")));
	DO(Driver.Click(TEXT("#newDb")));
	Driver.Settle(100);
	SAYS("An empty database");
	DO(Driver.Key(TEXT("Ctrl+S")));
	Driver.Settle(100);
	SAYS("Saved to Fresh.db.");
	TestTrue(TEXT("The new file has all tables"), Content(Fresh + TEXT(".db")).Num() == 0 && IFileManager::Get().FileSize(*(Fresh + TEXT(".db"))) > 100000);
	DO(Driver.Click(TEXT("#database")));
	TestTrue(TEXT("The menu names the files"), WordsOf(Driver, TEXT(".pop")).Contains(TEXT("Good.db")));
	TestEqual(TEXT("The script had no errors"), PageErrors().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorTypingTest, "UnrealExtendedSQLGameplay.Editor.Typing", Kind)

/** Letters, the caret, choosing with keys and pointer, and undo in a field, all through Slate. */
bool FESGEditorTypingTest::RunTest(const FString&)
{
	ALONE();
	const FRoom Room;
	FDriver Driver(Room.Outside(), FIntPoint(1600, 960));
	FPage& Page = Driver.Page();
	const auto Title = [&] { const FElement* const E = Driver.Find(TEXT("#title")); return E ? E->Value : FString(); };
	const auto Chosen = [&] { return FIntPoint(FMath::Min(Page.Caret.From, Page.Caret.To), FMath::Max(Page.Caret.From, Page.Caret.To)); };
	DO(Driver.Click(TEXT("#open-items")));
	DO(Driver.Type(TEXT("#title"), TEXT("Tide lamp")));
	TestEqual(TEXT("Typed"), Title(), FString(TEXT("Tide lamp")));
	TestTrue(TEXT("The library follows"), WordsOf(Driver, TEXT(".lrow[aria-current=true]")).Contains(TEXT("Tide lamp")));
	TestEqual(TEXT("The caret is behind the last letter"), Chosen(), FIntPoint(9, 9));
	for (int32 I = 0; I < 4; ++I) Driver.Key(TEXT("ArrowLeft"));
	Driver.Letters(TEXT("s "));
	TestEqual(TEXT("In the middle"), Title(), FString(TEXT("Tide s lamp")));
	Driver.Key(TEXT("Backspace"));
	Driver.Key(TEXT("Backspace"));
	TestEqual(TEXT("And away again"), Title(), FString(TEXT("Tide lamp")));
	Driver.Key(TEXT("Shift+End"));
	TestEqual(TEXT("Chosen to the end"), Chosen(), FIntPoint(5, 9));
	Driver.Letters(TEXT("bell"));
	TestEqual(TEXT("Typing replaces what is chosen"), Title(), FString(TEXT("Tide bell")));

	Driver.Key(TEXT("Shift+Home"));
	Driver.Key(TEXT("Shift+ArrowRight"));
	TestEqual(TEXT("Back to the start, one letter less"), Chosen(), FIntPoint(1, 9));
	Driver.Key(TEXT("Backspace"));
	TestEqual(TEXT("Backspace takes what is chosen and no more"), Title(), FString(TEXT("T")));
	Driver.Letters(TEXT("ide bell"));

	// The pointer: a press between two letters, a double press on a word, and a drag.
	const FElement& Field = *Driver.Find(TEXT("#title"));
	const auto At = [&](int32 Letter) { const FBox2f Box = Page.CaretBox(Field, Letter); return Page.ToScreen(Field).TransformPoint(FVector2f(Box.Min.X + 1, Box.GetCenter().Y)); };
	Driver.ClickAt(At(2));
	TestEqual(TEXT("A press puts the caret there"), Chosen(), FIntPoint(2, 2));
	Driver.Frame(30);
	Driver.ClickAt(At(7), 2);
	TestEqual(TEXT("Two choose the word"), Chosen(), FIntPoint(5, 9));
	Driver.Frame(30);
	Driver.DragAt(At(1), At(6) - At(1));
	TestEqual(TEXT("A drag chooses what it passes"), Chosen(), FIntPoint(1, 6));

	// Undo: in the field what was typed, outside of it the whole change.
	Driver.Frame(60);
	Driver.Key(TEXT("Ctrl+A"));
	Driver.Letters(TEXT("Nothing"));
	Driver.Key(TEXT("Ctrl+Z"));
	Driver.Frame(2);
	TestEqual(TEXT("Taken back"), Title(), FString(TEXT("Tide bell")));
	Driver.Key(TEXT("Ctrl+Y"));
	Driver.Frame(2);
	TestEqual(TEXT("And again"), Title(), FString(TEXT("Nothing")));
	Driver.Key(TEXT("Enter"));
	for (int32 I = 0; I < 12 && WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("change ")); ++I) { Driver.Key(TEXT("Ctrl+Z")); Driver.Settle(500); }
	TestEqual(TEXT("Everything undone"), Title(), FString(TEXT("Field tonic")));

	// Lines of a text area as the page has broken them.
	DO(Driver.Click(TEXT("#f-description")));
	Driver.Key(TEXT("Ctrl+A"));
	Driver.Key(TEXT("ArrowUp"));
	Driver.Key(TEXT("Home"));
	TestEqual(TEXT("The start of the first line"), Chosen(), FIntPoint(0, 0));
	Driver.Key(TEXT("ArrowDown"));
	const int32 Second = Chosen().X;
	TestTrue(TEXT("The start of the second line"), Second > 10 && Driver.Find(TEXT("#f-description"))->Value[Second - 1] == ' ');
	Driver.Key(TEXT("Shift+ArrowUp"));
	TestEqual(TEXT("One line chosen"), Chosen(), FIntPoint(0, Second));

	// The Tab key goes from field to field.
	Driver.Key(TEXT("Tab"));
	TestTrue(TEXT("Tab leaves the text area"), Page.Active && Page.Active != Driver.Find(TEXT("#f-description")));
	TestEqual(TEXT("The script had no errors"), PageErrors().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorScrollTest, "UnrealExtendedSQLGameplay.Editor.Scroll", Kind)

/** What a list shows stays where it is when a row above it goes or comes, as in a browser. */
bool FESGEditorScrollTest::RunTest(const FString&)
{
	ALONE();
	const FRoom Room;
	FDriver Driver(Room.Outside(), FIntPoint(1600, 480));
	FPage& Page = Driver.Page();
	DO(Driver.Click(TEXT("#open-items")));
	const TArray<FElement*> Lists = Driver.All(TEXT(".liblist")), Rows = Driver.All(TEXT(".lrow"));
	if (!TestTrue(TEXT("A library with many rows"), Lists.Num() == 1 && Rows.Num() > 20)) return false;
	const FElement& List = *Lists[0];
	Driver.WheelAt(Page.RectOf(List).GetCenter(), -4);
	Driver.Settle(200);
	const FElement* const* const Row = Rows.FindByPredicate([&](const FElement* E) { return Page.RectOf(*E).Min.Y > Page.RectOf(List).Min.Y; });
	if (!TestTrue(TEXT("The library is scrolled"), Row && List.ScrollY > 100)) return false;
	const float Scroll = List.ScrollY, Place = Page.RectOf(**Row).Min.Y, High = Rows[0]->H;

	const TRef<FElement> First(Rows[0]);
	FElement& Group = *First->Parent;
	FNode* const Next = First->Next;
	Page.Guard([&] { First->Detach(); });
	Driver.Frame();
	TestEqual(TEXT("A row above goes, and what is shown stays"), Page.RectOf(**Row).Min.Y, Place, 1.f);
	TestEqual(TEXT("The scroll has followed"), List.ScrollY, Scroll - High, 1.f);
	Page.Guard([&] { Group.Insert(First.Get(), Next); });
	Driver.Frame();
	TestEqual(TEXT("It comes again, and what is shown stays"), Page.RectOf(**Row).Min.Y, Place, 1.f);
	TestEqual(TEXT("The scroll is as before"), List.ScrollY, Scroll, 1.f);

	// At the start nothing is above, so the list shows what comes there.
	Driver.WheelAt(Page.RectOf(List).GetCenter(), 40);
	Page.Guard([&] { First->Detach(); });
	Driver.Frame();
	Page.Guard([&] { Group.Insert(First.Get(), Next); });
	Driver.Frame();
	TestEqual(TEXT("The start stays the start"), List.ScrollY, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorAssetsTest, "UnrealExtendedSQLGameplay.Editor.Assets", Kind)

/** Icons of the project: picked, shown in place of the drawn picture, and named when the project lacks them. */
bool FESGEditorAssetsTest::RunTest(const FString&)
{
	ALONE();
	const FRoom Room;
	const FString Known = TEXT("/Game/Icons/T_Tonic");
	TSet<FString> Has = {Known};
	FString Shown;
	FOutside Outside = Room.Outside();
	Outside.Engine = TEXT("Unreal 5.6");
	Outside.Project = TEXT("Harbour");
	Outside.HasAsset = [&](const FString& Path) { return Has.Contains(Path); };
	FDriver* Behind = nullptr;
	double Before = 0, Stood = 0;
	// The dialog of the editor draws the windows behind it while the script waits for the answer.
	Outside.PickAsset = [&](const FString&) { Before = Behind->Page().Now; Behind->Frame(5); Stood = Behind->Page().Now; return Known; };
	Outside.ShowAsset = [&](const FString& Path) { Shown = Path; };
	Outside.Picture = [](const FString&, int32 Size, TArray<FColor>& Pixels) { Pixels.Init(FColor::Red, Size * Size); return true; };
	FDriver Driver(Outside, FIntPoint(1600, 960));
	Behind = &Driver;
	const auto Pictures = [&] { return Driver.All(TEXT("img.art")).Num(); };
	TestTrue(TEXT("The status bar names the engine"), WordsOf(Driver, TEXT("footer")).Contains(TEXT("Unreal 5.6")));
	DO(Driver.Click(TEXT("#open-items")));
	TestTrue(TEXT("The example names assets that this project lacks"), WordsOf(Driver, TEXT(".insp")).Contains(TEXT("no such asset")));
	TestEqual(TEXT("So the drawn pictures stay"), Pictures(), 0);
	DO(Driver.Click(TEXT("#pickIcon")));
	TestTrue(TEXT("The page stood still behind the dialog"), Before > 0 && FMath::IsNearlyEqual(Stood, Before));
	TestTrue(TEXT("The picked asset shows"), Pictures() > 0);
	DO(Driver.Click(TEXT("#showIcon")));
	TestEqual(TEXT("Shown in the content browser"), Shown, Known);
	DO(Driver.Click(TEXT("#undo")));
	TestEqual(TEXT("Undone"), Pictures(), 0);
	// At the start of the editor the window is there sooner than the assets of the project.
	Has.Add(TEXT("/Game/Items/T_Fieldtonic"));
	Driver.Widget().AssetsChanged();
	Driver.Frame(2);
	TestTrue(TEXT("An asset that comes later shows by itself"), Pictures() > 0);
	Has.Remove(TEXT("/Game/Items/T_Fieldtonic"));
	Driver.Widget().AssetsChanged();
	Driver.Frame(2);
	TestEqual(TEXT("And goes by itself"), Pictures(), 0);

	// Letters and icons share one texture. A window that needs more than it holds gets a larger one.
	FSheetOfArt Sheet(256);
	FPageCanvas Canvas(Sheet);
	FPainter(Driver.Page(), &Canvas).Paint(2);
	const int32 Era = Sheet.Era;
	TestTrue(TEXT("The texture grew"), Sheet.Size > 256);
	FPainter(Driver.Page(), &Canvas).Paint(2);
	TestEqual(TEXT("And now it holds the whole window"), Sheet.Era, Era);
	TestEqual(TEXT("The script had no errors"), PageErrors().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorWindowTest, "UnrealExtendedSQLGameplay.Editor.Window", Kind)

/** The tab itself: it opens and draws in a window of the editor, only one page lives at a time, and closing it keeps the draft. */
bool FESGEditorWindowTest::RunTest(const FString&)
{
	ALONE();
	if (!FApp::CanEverRender() && !FParse::Param(FCommandLine::Get(), TEXT("RenderOffScreen"))) { AddInfo(TEXT("There are no windows here. Run it with -RenderOffScreen.")); return true; }
	const FRoom Room;
	IConsoleVariable* const Skip = IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.SkipWidgetDrawingInHeadlessMode"));
	const bool bSkip = Skip && Skip->GetBool();
	if (Skip) Skip->Set(false, ECVF_SetByCode);
	int32 Asked = 0;
	FOutside::Source() = [&]
	{
		FOutside Outside = FOutside::Real();
		Outside.Folder = Room.Folder / TEXT("Editor");
		Outside.Picture = [&Asked, Real = Outside.Picture](const FString& Path, int32 Size, TArray<FColor>& Pixels) { ++Asked; return Real(Path, Size, Pixels); };
		return Outside;
	};
	ON_SCOPE_EXIT { FOutside::Source() = [] { return FOutside::Real(); }; if (Skip) Skip->Set(bSkip, ECVF_SetByCode); };
	const auto Open = [] { return FGlobalTabmanager::Get()->TryInvokeTab(FTabId(FName(TEXT("ExtendedSQLGameplay")))); };
	const auto Tick = [](int32 Count) { while (Count--) { FPlatformProcess::Sleep(.02f); FSlateApplication::Get().Tick(); } };
	const auto Say = [](const TCHAR* Selector) { const TArray<FElement*> Found = FDriver::All(*FPage::Get(), Selector); return Found.Num() ? FDriver::Words(*Found[0]) : FString(); };
	const auto Rename = [](const TCHAR* Item, const TCHAR* Title) { FPage::Get()->Guard([&] { Call(GlobalOf(TEXT("setField")), {Text(TEXT("item")), Text(FString(Item)), Text(TEXT("title")), Text(FString(Title)), Text(TEXT("Change the title"))}); }); };
	for (int32 Session = 0; Session < 2; ++Session)
	{
		const TSharedPtr<SDockTab> Tab = Open();
		if (!TestTrue(TEXT("The tab opens"), Tab.IsValid() && FPage::Get())) return false;
		Tick(30);
		TestTrue(TEXT("A second call shows the same tab"), Open() == Tab);
		const FVector2f Space = FVector2f(Tab->GetContent()->GetCachedGeometry().GetLocalSize());
		TestTrue(FString::Printf(TEXT("The page of %.0f x %.0f fills the tab of %.0f x %.0f"), FPage::Get()->View.Width, FPage::Get()->View.Height, Space.X, Space.Y), Space.X > 300 && FMath::Abs(FPage::Get()->View.Width - Space.X) < 1 && FMath::Abs(FPage::Get()->View.Height - Space.Y) < 1);
		TestTrue(TEXT("The example is open"), Say(TEXT("#database")).Contains(TEXT("Saltmere.db")));
		TestTrue(TEXT("The status bar names the engine"), Say(TEXT("footer")).Contains(FOutside::Real().Engine));
		TestEqual(TEXT("The draft of the last time"), Say(TEXT("#draftState")).Contains(TEXT("1 change")), Session == 1);
		if (!Session)
		{
			// While nobody touches anything, Slate only draws again when a widget has asked for it. A quiet page lets it rest.
			const SESGPage& Widget = static_cast<const SESGPage&>(*Tab->GetContent());
			for (int32 I = 0; I < 300 && Widget.IsAwake(); ++I) Tick(1);
			TestFalse(TEXT("A quiet page lets Slate rest"), Widget.IsAwake());
			// After a change it wakes Slate until the draft is kept.
			const FString Drafts = FPage::Get()->Outside.Folder / TEXT("Store/esg-draft*");
			TArray<FString> Kept;
			Rename(TEXT("field_tonic"), TEXT("Tide draught"));
			Tick(1);
			for (int32 I = 0; I < 100 && !Kept.Num(); ++I) { if (Widget.IsAwake()) Tick(1); IFileManager::Get().FindFiles(Kept, *Drafts, true, false); }
			TestEqual(TEXT("The draft is written by itself"), Kept.Num(), 1);
			// The same in a tab that is not drawn, because another one lies in front of it.
			const FString Path = FPage::Get()->Outside.Folder / TEXT("Store") / (Kept.Num() ? Kept[0] : FString());
			const auto Holds = [&](const TCHAR* Words) { FString Text; return FFileHelper::LoadFileToString(Text, *Path) && Text.Contains(Words); };
			TestTrue(TEXT("It holds the change"), Holds(TEXT("Tide draught")));
			Rename(TEXT("field_tonic"), TEXT("Ebb draught"));
			for (int32 I = 0; I < 60 && !Holds(TEXT("Ebb draught")); ++I) { FPlatformProcess::Sleep(.05f); FTSTicker::GetCoreTicker().Tick(.05f); }
			TestTrue(TEXT("And also behind another tab"), Holds(TEXT("Ebb draught")));
			// The keyboard belongs to the page without a click.
			FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::K, FModifierKeysState(false, false, true, false, false, false, false, false, false), 0, false, 'K', 0));
			Tick(3);
			TestTrue(TEXT("Ctrl+K opens the search"), FDriver::All(*FPage::Get(), TEXT("#findQuery")).Num() == 1);
			FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 27, 0));
		}
		else
		{
			// An asset that every project has. Its thumbnail comes a little later than the page.
			FPage::Get()->Guard([] { Call(GlobalOf(TEXT("go")), {Text(TEXT("item")), Text(TEXT("rope"))}); });
			TestEqual(TEXT("The rope has a drawn picture"), FDriver::All(*FPage::Get(), TEXT("img.art")).Num(), 0);
			FPage::Get()->Guard([] { Call(GlobalOf(TEXT("setField")), {Text(TEXT("item")), Text(TEXT("rope")), Text(TEXT("icon")), Text(TEXT("/Engine/EngineResources/DefaultTexture")), Text(TEXT("Change the icon"))}); });
			Tick(3);
			TestTrue(TEXT("Now it has the one of the asset"), FDriver::All(*FPage::Get(), TEXT("img.art")).Num() > 0);
			for (int32 I = 0; I < 100 && FPage::Get()->Wishes.Num(); ++I) { FTSTicker::GetCoreTicker().Tick(.02f); Tick(1); }
			TestEqual(TEXT("All thumbnails are there"), FPage::Get()->Wishes.Num(), 0);
			// A texture that the project gets later. It shows as it is: half of it is see-through.
			const FString Late = TEXT("/Temp/ESGEditorWindow/T_Late");
			FPage::Get()->Guard([&] { Call(GlobalOf(TEXT("setField")), {Text(TEXT("item")), Text(TEXT("rope")), Text(TEXT("icon")), Text(Late), Text(TEXT("Change the icon"))}); });
			Tick(3);
			TestEqual(TEXT("There is no such asset yet"), FDriver::All(*FPage::Get(), TEXT("img.art")).Num(), 0);
			UTexture2D* const Texture = NewObject<UTexture2D>(CreatePackage(*Late), TEXT("T_Late"), RF_Public | RF_Standalone);
			const FColor Halves[] = {FColor::Red, FColor(0, 0, 0, 0)};
			Texture->Source.Init(2, 1, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Halves));
			FAssetRegistryModule::AssetCreated(Texture);
			const auto Shows = [&](bool bWanted) { for (int32 I = 0; I < 100 && FDriver::All(*FPage::Get(), TEXT("img.art")).Num() > 0 != bWanted; ++I) { FTSTicker::GetCoreTicker().Tick(.02f); Tick(1); } return FDriver::All(*FPage::Get(), TEXT("img.art")).Num() > 0 == bWanted; };
			TestTrue(TEXT("It shows as soon as it is there"), Shows(true));
			TArray<FColor> Seen;
			if (TestTrue(TEXT("Its picture"), FOutside::Real().Picture(Late, 8, Seen) && Seen.Num() == 64))
			{
				TestTrue(TEXT("Red on the left"), Seen[4 * 8].R > 250 && Seen[4 * 8].G < 5 && Seen[4 * 8].A > 250);
				TestTrue(TEXT("Nothing on the right"), Seen[4 * 8 + 7].A < 5);
				TestTrue(TEXT("It keeps its shape"), Seen[0].A == 0 && Seen[63].A == 0);
			}
			const int32 Before = Asked;
			IAssetRegistry::GetChecked().OnAssetUpdatedOnDisk().Broadcast(FAssetData(Texture));
			for (int32 I = 0; I < 100 && Asked == Before; ++I) { FTSTicker::GetCoreTicker().Tick(.02f); Tick(1); }
			TestTrue(TEXT("Saved again, it is looked at again"), Asked > Before);
			// As the content browser deletes it. The object is still in memory after that.
			FAssetRegistryModule::AssetDeleted(Texture);
			Texture->ClearFlags(RF_Public | RF_Standalone);
			TestTrue(TEXT("The drawn picture is back when it is gone"), Shows(false));
		}
		Tick(3);
		FString Out;
		if (FParse::Value(FCommandLine::Get(), TEXT("-ESGOut="), Out))
		{
			TArray<FColor> Pixels;
			FIntVector Size;
			TArray64<uint8> Png;
			if (FSlateApplication::Get().TakeScreenshot(Tab->GetParentWindow().ToSharedRef(), Pixels, Size)) FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Png), FFileHelper::SaveArrayToFile(Png, *(Out / FString::Printf(TEXT("tab%d.png"), Session + 1)));
		}
		if (Session && FApp::IsUnattended())
		{
			// A draft that cannot be kept holds the tab open: a file stands where its folder should be. Nobody is here to answer, so the answer is no.
			const FString Folder = FPage::Get()->Outside.Folder;
			FFileHelper::SaveStringToFile(TEXT("-"), *(Room.Folder / TEXT("Wall")));
			FPage::Get()->Outside.Folder = Room.Folder / TEXT("Wall");
			Rename(TEXT("rope"), TEXT("Long rope"));
			TestFalse(TEXT("The tab stays when the draft would be lost"), Tab->RequestCloseTab());
			TestNotNull(TEXT("And so does the page"), FPage::Get());
			if (!FPage::Get()) return false;
			FPage::Get()->Outside.Folder = Folder;
		}
		TestEqual(TEXT("The script had no errors"), PageErrors().Num(), 0);
		TestTrue(TEXT("The tab closes"), Tab->RequestCloseTab());
		TestNull(TEXT("The page is gone with it"), FPage::Get());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorWanderTest, "UnrealExtendedSQLGameplay.Editor.Wander", Kind)

/** Someone who presses, drags and types whatever comes. The script may refuse, but it never fails, and undo leads back to the file.
 * -ESGSeed=<number> -ESGCount=<steps> take another walk. */
bool FESGEditorWanderTest::RunTest(const FString&)
{
	ALONE();
	int32 Seed = 0, Steps = 120;
	FParse::Value(FCommandLine::Get(), TEXT("-ESGSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("-ESGCount="), Steps);
	for (const int32 Start : Seed ? TArray<int32>{Seed} : TArray<int32>{1, 2})
	{
		const FRoom Room;
		FDriver Driver(Room.Outside(), Start % 2 ? FIntPoint(1600, 960) : FIntPoint(1100, 760));
		FRandomStream Dice(Start);
		SeedRandom(Start);
		for (int32 At = 0; At < Steps && !PageErrors().Num(); ++At)
		{
			const TSharedRef<FJsonObject> Next = Driver.Idea(Dice);
			Driver.Step(*Next, Room.Folder, FString());
			FString Text;
			if (PageErrors().Num()) { FJsonSerializer::Serialize(Next, TJsonWriterFactory<>::Create(&Text)); AddError(FString::Printf(TEXT("Seed %d, step %d, %s: %s"), Start, At + 1, *Text, *PageErrors()[0])); }
		}
		// Whatever is open is closed, then everything is undone.
		for (int32 I = 0; I < 6; ++I) Driver.Key(TEXT("Escape"));
		Driver.Page().Guard([&] { Driver.Page().Focus(nullptr, false); });
		for (int32 I = 0; I < 400 && !Driver.Find(TEXT("#undo"))->bDisabled; ++I) { Driver.Click(TEXT("#undo")); Driver.Key(TEXT("Escape")); }
		Driver.Settle(600);
		TestTrue(FString::Printf(TEXT("Seed %d: undone, the draft is the file (%s)"), Start, *WordsOf(Driver, TEXT("#draftState"))), WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("unchanged")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorStepsTest, "UnrealExtendedSQLGameplay.Editor.Steps", Kind)

/** Runs a step file and writes what html.mjs writes for the page, for Tests/Editor/compare.
 * -ESGSteps=<file> -ESGOut=<folder> -ESGSize=1600x960 -ESGScale=1. Without a file there is nothing to do.
 * With -ESGProject it shows the icons of the project, as the real tab does. */
bool FESGEditorStepsTest::RunTest(const FString&)
{
	ALONE();
	const TCHAR* const Line = FCommandLine::Get();
	FString File, Out, Size = TEXT("1600x960"), W, H, Text;
	float Scale = 1;
	if (!FParse::Value(Line, TEXT("-ESGSteps="), File)) return true;
	FParse::Value(Line, TEXT("-ESGOut="), Out);
	FParse::Value(Line, TEXT("-ESGSize="), Size);
	FParse::Value(Line, TEXT("-ESGScale="), Scale);
	Size.Split(TEXT("x"), &W, &H);
	const TArray<TSharedPtr<FJsonValue>> Steps = FFileHelper::LoadFileToString(Text, *File) ? StepsIn(Text) : TArray<TSharedPtr<FJsonValue>>();
	if (!TestTrue(TEXT("The step file can be read: ") + File, Steps.Num() > 0) || !TestFalse(TEXT("-ESGOut= names a folder"), Out.IsEmpty())) return false;
	IFileManager::Get().DeleteDirectory(*(Out / TEXT("exports")), false, true);
	IFileManager::Get().MakeDirectory(*(Out / TEXT("exports")), true);
	const FRoom Room;
	FOutside Outside = Room.Outside();
	if (FParse::Param(Line, TEXT("ESGProject")))
	{
		const FOutside Real = FOutside::Real();
		Outside.Engine = Real.Engine;
		Outside.Project = Real.Project;
		Outside.HasAsset = Real.HasAsset;
		Outside.Picture = Real.Picture;
		Outside.PickAsset = [](const FString&) { return FString(); };
		Outside.ShowAsset = [](const FString&) {};
	}
	FDriver Driver(Outside, FIntPoint(FCString::Atoi(*W), FCString::Atoi(*H)), Scale);
	TArray<TSharedPtr<FJsonValue>> Results;
	for (int32 At = 0; At < Steps.Num(); ++At)
	{
		const TSharedRef<FJsonObject> Result = Driver.Step(*Steps[At]->AsObject(), FPaths::GetPath(File), Out);
		FString Wrong;
		if (Result->TryGetStringField(TEXT("error"), Wrong)) AddError(FString::Printf(TEXT("Step %d: %s"), At + 1, *Wrong));
		Results.Add(MakeShared<FJsonValueObject>(Result));
	}
	FString Json;
	FJsonSerializer::Serialize(Results, TJsonWriterFactory<>::Create(&Json));
	return TestTrue(TEXT("The result is written"), FFileHelper::SaveStringToFile(Json, *(Out / TEXT("result.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
}

#undef DO
#undef SAYS

#endif
