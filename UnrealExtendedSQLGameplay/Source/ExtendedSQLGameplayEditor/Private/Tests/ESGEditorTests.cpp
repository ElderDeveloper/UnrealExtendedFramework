// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPageDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Host/ESGProfileDocument.h"
#include "../Page/ESGPage.gen.h"
#include "../Script/ESGPageScript.h"
#include "../Script/ESGScript.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SQLiteDatabase.h"

namespace
{
	using ESG::Page::FDriver;
	using ESG::Page::FElement;
	using ESG::Page::FOutside;
	using ESG::Page::FPage;
	using ESG::Page::PageErrors;
	using ESG::Page::SeedRandom;

	constexpr EAutomationTestFlags Kind = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter;

	/** A folder for one test. It goes away with the test. */
	struct FRoom
	{
		const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/ExtendedSQLGameplay") / FGuid::NewGuid().ToString(EGuidFormats::Short));

		FRoom() { IFileManager::Get().MakeDirectory(*Folder, true); }
		~FRoom() { IFileManager::Get().DeleteDirectory(*Folder, false, true); }
		FOutside Outside() const { return FDriver::Quiet(Folder / TEXT("Editor")); }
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGProfileDocumentTest, "UnrealExtendedSQLGameplay.Editor.ProfileDocument", Kind)

bool FESGProfileDocumentTest::RunTest(const FString&)
{
	using namespace ESG::Page;
	ALONE();
	struct FMockDocument final : IProfileDocument
	{
		FString Id = TEXT("first_profile");
		TArray<uint8> Saved;
		bool bOpen = true, bWritable = false;
		int32 Loads = 0, Saves = 0;

		virtual FString Name() const override { return Id; }
		virtual bool Load(const TArray<uint8>& Blank, TArray<uint8>& Data, FString& Error) override
		{
			++Loads;
			if (!bOpen) { Error = TEXT("Profile unavailable"); return false; }
			Data = Saved.IsEmpty() ? Blank : Saved;
			return true;
		}
		virtual bool Save(const TArray<uint8>& Data, FString& Error) override
		{
			++Saves;
			if (!bWritable) { Error = TEXT("Revision changed"); return false; }
			Saved = Data;
			return true;
		}
	};
	const FRoom Room;
	const auto Profile = MakeShared<FMockDocument>();
	FOutside Outside = Room.Outside();
	Outside.Profile = Profile;
	int32 Pickers = 0;
	Outside.Open = [&](const FString&, const FString&) { ++Pickers; return FString(); };
	Outside.Save = [&](const FString&, const FString&, const FString&) { ++Pickers; return FString(); };
	FDriver Driver(Outside, FIntPoint(1600, 960));
	if (!WordsOf(Driver, TEXT("#database")).Contains(Profile->Id))
	{
		AddError(TEXT("Profile did not open. ") + WordsOf(Driver, TEXT("#app")).Left(350));
		return false;
	}
	TestFalse(TEXT("No standalone Open button"), Driver.Find(TEXT("#homeOpen")) != nullptr);
	DO(Driver.Key(TEXT("Ctrl+O")));
	DO(Driver.Key(TEXT("Ctrl+Shift+S")));
	Driver.Page().DropFile(Room.Folder / TEXT("missing.db"), FVector2f(100, 100));
	Driver.Page().Guard([&] { Do(F_newDatabase, {}); });
	TestEqual(TEXT("No alternate file pickers"), Pickers, 0);
	TestTrue(TEXT("New and drop leave the profile open"), WordsOf(Driver, TEXT("#database")).Contains(Profile->Id));
	FString Key;
	Driver.Page().Guard([&]
	{
		const FVal Item = Do(F_createRecord, {Text(TEXT("item")), Text(TEXT("Sample"))});
		if (Truthy(Item)) Key = ToFString(Get(Item, FStr::Intern(TEXT("id"))));
	});
	if (!TestFalse(TEXT("Created a record"), Key.IsEmpty())) return false;
	const auto HasItem = [&]
	{
		bool bFound = false;
		Driver.Page().Guard([&] { bFound = Truthy(Do(F_rec, {Text(TEXT("item")), Text(Key)})); });
		return bFound;
	};
	DO(Driver.Key(TEXT("Ctrl+S")));
	Driver.Settle(500);
	SAYS("Revision changed");
	TestTrue(TEXT("Refusal keeps the edit"), HasItem() && Profile->Saved.IsEmpty());
	TestEqual(TEXT("No script errors during refusal"), PageErrors().Num(), 0);
	Profile->Id = TEXT("second_profile");
	Driver.Reopen();
	TestFalse(TEXT("Another profile has its own draft"), HasItem());
	Profile->Id = TEXT("first_profile");
	Profile->bWritable = true;
	Driver.Reopen();
	TestTrue(TEXT("Unsaved draft survives a reopen"), HasItem());
	DO(Driver.Key(TEXT("Ctrl+S")));
	Driver.Settle(100);
	SAYS("Saved to SQL Workbench");
	TestEqual(TEXT("Load once per open, including save verification"), Profile->Loads, 3);
	TestEqual(TEXT("Both saves reached the document"), Profile->Saves, 2);
	TestTrue(TEXT("No standalone database or recent files"), !FPaths::FileExists(Driver.Page().Outside.Folder / TEXT("Recent.json")) &&
		!FPaths::DirectoryExists(Driver.Page().Outside.Folder / TEXT("Files")));
	TestEqual(TEXT("No script errors during save"), PageErrors().Num(), 0);
	Driver.Reopen();
	TestTrue(TEXT("Reopened the accepted image without a draft"), HasItem() && WordsOf(Driver, TEXT("#draftState")).Contains(TEXT("unchanged")));
	Profile->bOpen = false;
	Driver.Reopen();
	TestTrue(TEXT("Load failure shows the reason instead of opening a blank file"),
		WordsOf(Driver, TEXT("#app")).Contains(TEXT("Profile unavailable")) && !Driver.Find(TEXT("#database")));
	TestEqual(TEXT("No script errors on load failure"), PageErrors().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEditorOddFilesTest, "UnrealExtendedSQLGameplay.Editor.OddFiles", Kind)

/** Files that are no gameplay databases, dropped files, files that are gone and a database without rows. */
bool FESGEditorOddFilesTest::RunTest(const FString&)
{
	ALONE();
	const FRoom Room;
	const FString Note = Room.Folder / TEXT("Note.db"), Other = Room.Folder / TEXT("Other.db"), Good = Room.Folder / TEXT("Good.db"), Fresh = Room.Folder / TEXT("Fresh"), Cut = Room.Folder / TEXT("Cut.db");
	FFileHelper::SaveStringToFile(TEXT("This is no database at all, only a note that somebody has named so."), *Note);
	TestTrue(TEXT("Another database"), Write(Other, TEXT("CREATE TABLE note (id INTEGER PRIMARY KEY, text TEXT)")));
	FString Path;
	FDriver Driver(Room.Outside(), FIntPoint(1600, 960));
	Driver.Outside.Open = [&](const FString&, const FString&) { return Path; };
	const auto IsUntitled = [&] { return WordsOf(Driver, TEXT("#database")).Contains(TEXT("Untitled.db")); };
	TestTrue(TEXT("A fresh session opens a blank database"), IsUntitled());
	Driver.Outside.Save = [&](const FString&, const FString&, const FString&) { return Good; };
	Driver.Reopen();
	DO(Driver.Key(TEXT("Ctrl+S")));
	Driver.Settle(100);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Save the original blank database"), FFileHelper::LoadFileToArray(Bytes, *Good) && Bytes.Num() > 100)) return false;
	TestEqual(TEXT("A fresh database has no content"), Content(Good).Num(), 0);
	Bytes.SetNum(Bytes.Num() / 3);
	FFileHelper::SaveArrayToFile(Bytes, *Cut);
	DO(Driver.Click(TEXT("#database")));
	DO(Driver.Click(TEXT("#newDb")));
	Driver.Settle(100);
	Driver.Outside.Save = [&](const FString&, const FString&, const FString&) { return Fresh; };
	Driver.Reopen();

	DO(Driver.Key(TEXT("Ctrl+O")));
	TestTrue(TEXT("Nothing was chosen, nothing happens"), IsUntitled() && Driver.Message().IsEmpty());
	for (const FString& Bad : {Note, Other, Cut, Room.Folder / TEXT("Gone.db")})
	{
		Path = Bad;
		DO(Driver.Key(TEXT("Ctrl+O")));
		Driver.Settle(100);
		TestFalse(FPaths::GetCleanFilename(Bad) + TEXT(" is refused with a reason"), Driver.Message().IsEmpty());
		TestTrue(FPaths::GetCleanFilename(Bad) + TEXT(" does not take the place of the open one"), IsUntitled());
	}
	Path = Other;
	DO(Driver.Key(TEXT("Ctrl+O")));
	Driver.Settle(100);
	SAYS("no gameplay tables");

	Driver.Page().DropFile(Good, FVector2f(800, 480));
	Driver.Settle(100);
	SAYS("Good.db is open. 0 records");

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
