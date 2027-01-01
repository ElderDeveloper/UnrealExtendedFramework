// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL::StressReleaseChain
{
	/** One column of the model. Every value is an SQL literal, so NULL, text, numbers and blobs stay apart. */
	struct FColumn
	{
		FString Name, Type, Extra;
		FString Default = TEXT("NULL");
	};
	struct FTable
	{
		FString Name;
		bool bCounts = false;
		TArray<FColumn> Columns; // The first one is the key.
		TArray<FString> Tail; // Generated columns and table checks.
		TArray<FString> Objects; // Indexes, triggers and views. %s is the table name.
		TMap<FString, TArray<FString>> Rows;
		int64 Sequence = 0;

		FString Sql() const
		{
			TArray<FString> Parts;
			for (const auto& Column : Columns) Parts.Add(FString::Printf(TEXT("\"%s\" %s%s"), *Column.Name, *Column.Type, *Column.Extra));
			Parts.Append(Tail);
			FString Out = FString::Printf(TEXT("CREATE TABLE \"%s\"(%s) STRICT;\n"), *Name, *FString::Join(Parts, TEXT(",")));
			for (const FString& Object : Objects) Out += Object.Replace(TEXT("%s"), *Name) + TEXT(";\n");
			return Out;
		}
	};
	using FModel = TArray<FTable>;

	struct FFixture
	{
		const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Chain-") + FGuid::NewGuid().ToString());
		const bool bReady = IFileManager::Get().MakeDirectory(*Root) && FileLayer::Register();
		int32 Files = 0;
		~FFixture() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
		FString Next() { return Root / FString::Printf(TEXT("%d.db"), ++Files); }
		static bool Change(const FString& Path, const FString& Sql, FString& Error)
		{
			sqlite3* Db = nullptr;
			char* Message = nullptr;
			ON_SCOPE_EXIT { sqlite3_free(Message); sqlite3_close_v2(Db); };
			const bool bDone = sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READWRITE, FileLayer::Name()) == SQLITE_OK &&
				sqlite3_exec(Db, TCHAR_TO_UTF8(*Sql), nullptr, nullptr, &Message) == SQLITE_OK;
			if (Message) Error = UTF8_TO_TCHAR(Message);
			return bDone;
		}
		static TArray<FString> Rows(const FString& Path, const FString& Sql)
		{
			TArray<FString> Out;
			sqlite3* Db = nullptr;
			sqlite3_stmt* Stmt = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Stmt); sqlite3_close_v2(Db); };
			if (sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &Db, SQLITE_OPEN_READONLY, FileLayer::Name()) != SQLITE_OK ||
				sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr) != SQLITE_OK) return {FString(TEXT("unreadable ")) + UTF8_TO_TCHAR(sqlite3_errmsg(Db))};
			while (sqlite3_step(Stmt) == SQLITE_ROW)
			{
				FString Line;
				for (int I = 0; I < sqlite3_column_count(Stmt); ++I)
					Line += FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(sqlite3_column_text(Stmt, I)))) + TEXT("|");
				Out.Add(MoveTemp(Line));
			}
			return Out;
		}
	};

	static void SortExact(TArray<FString>& Lines)
	{
		Lines.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
	}

	struct FGenerator
	{
		FRandomStream Random;
		int32 Names = 0;
		FModel Model;
		explicit FGenerator(int32 Seed) : Random(Seed) {}

		// SQL keywords and the runner's own schema names are ordinary names for a project. Each occurs once per world.
		TArray<FString> Words = {TEXT("order"), TEXT("group"), TEXT("index"), TEXT("select"), TEXT("values"), TEXT("table"), TEXT("default"),
			TEXT("old"), TEXT("old_row"), TEXT("main"), TEXT("temp"), TEXT("catalog"), TEXT("rowid_of"), TEXT("a"), TEXT("b"), TEXT("w"), TEXT("c")};
		FString Fresh(const TCHAR* Stem)
		{
			if (Words.Num() && Random.FRand() < 0.25f)
			{
				const int32 Index = Random.RandHelper(Words.Num());
				const FString Word = Words[Index];
				Words.RemoveAt(Index);
				return Word;
			}
			return FString::Printf(TEXT("%s_%d"), Stem, ++Names);
		}
		FString Value(const FString& Type)
		{
			if (Type == TEXT("INTEGER"))
			{
				const int32 Kind = Random.RandHelper(6);
				return Kind == 0 ? FString(TEXT("9223372036854775807")) : Kind == 1 ? FString(TEXT("-9223372036854775808")) : FString::FromInt(Random.RandRange(-50, 50));
			}
			if (Type == TEXT("REAL")) return FString::Printf(TEXT("%d.5"), Random.RandRange(-99, 99));
			if (Type == TEXT("BLOB")) return Random.FRand() < 0.2f ? FString(TEXT("X''")) : FString::Printf(TEXT("X'%02X00%02X'"), Random.RandHelper(256), Random.RandHelper(256));
			if (Type == TEXT("ANY")) return Value(TArray<FString>{TEXT("INTEGER"), TEXT("TEXT"), TEXT("BLOB"), TEXT("REAL")}[Random.RandHelper(4)]);
			static const TCHAR* Texts[] = {TEXT("''"), TEXT("'o''neil'"), TEXT("'12'"), TEXT("'\u540d\u524d'"), TEXT("'a|b\";--'"), TEXT("'NULL'"), TEXT("'Sword'"), TEXT("'sword'")};
			return Texts[Random.RandHelper(UE_ARRAY_COUNT(Texts))];
		}
		FColumn Column()
		{
			FColumn Out;
			Out.Name = Fresh(TEXT("c"));
			Out.Type = TArray<FString>{TEXT("INTEGER"), TEXT("TEXT"), TEXT("REAL"), TEXT("BLOB"), TEXT("ANY")}[Random.RandHelper(5)];
			if (Random.FRand() < 0.4f)
			{
				Out.Default = Value(Out.Type);
				Out.Extra = TEXT(" NOT NULL DEFAULT ") + (Out.Default.StartsWith(TEXT("-")) ? TEXT("(") + Out.Default + TEXT(")") : Out.Default);
			}
			return Out;
		}
		void Decorate(FTable& Table)
		{
			const FString Field = TEXT("\"") + Table.Columns[Random.RandHelper(Table.Columns.Num())].Name + TEXT("\"");
			const FString Tag = FString::FromInt(++Names);
			switch (Random.RandHelper(6))
			{
			case 0: Table.Objects.Add(TEXT("CREATE INDEX index_") + Tag + TEXT(" ON \"%s\"(") + Field + TEXT(")")); break;
			case 1: Table.Objects.Add(TEXT("CREATE INDEX part_") + Tag + TEXT(" ON \"%s\"(") + Field + TEXT(") WHERE ") + Field + TEXT(" IS NOT NULL")); break;
			case 2: Table.Tail.Add(FString::Printf(TEXT("virtual_%s TEXT GENERATED ALWAYS AS (typeof(%s)) VIRTUAL"), *Tag, *Field)); break;
			case 3: Table.Tail.Add(FString::Printf(TEXT("stored_%s INTEGER GENERATED ALWAYS AS (length(quote(%s))) STORED"), *Tag, *Field)); break;
			// It would empty the table during a copy if triggers were not suspended.
			case 4: Table.Objects.Add(TEXT("CREATE TRIGGER trigger_") + Tag + TEXT(" AFTER INSERT ON \"%s\" BEGIN DELETE FROM \"%s\"; END")); break;
			default: Table.Objects.Add(TEXT("CREATE VIEW view_") + Tag + TEXT(" AS SELECT * FROM \"%s\"")); break;
			}
			if (Table.Tail.Num() > 2) Table.Tail.RemoveAt(0);
			if (Table.Objects.Num() > 3) Table.Objects.RemoveAt(0);
		}
		FTable Table()
		{
			FTable Out;
			Out.Name = Fresh(TEXT("t"));
			Out.bCounts = Random.FRand() < 0.4f;
			FColumn Key;
			Key.Name = Fresh(TEXT("k"));
			Key.Type = Out.bCounts || Random.FRand() < 0.5f ? TEXT("INTEGER") : TEXT("TEXT");
			Key.Extra = Out.bCounts ? TEXT(" PRIMARY KEY AUTOINCREMENT") : TEXT(" PRIMARY KEY NOT NULL");
			Out.Columns.Add(Key);
			for (int32 I = Random.RandRange(1, 4); I > 0; --I) Out.Columns.Add(Column());
			for (int32 I = Random.RandHelper(3); I > 0; --I) Decorate(Out);
			return Out;
		}

		/** Random play, applied to the model and returned as SQL. Triggers would hide what the copy does, so play drops around them. */
		FString Play()
		{
			FString Sql = TEXT("PRAGMA recursive_triggers=OFF;");
			for (FTable& Each : Model)
			{
				FString Triggers;
				for (const FString& Object : Each.Objects)
					if (Object.StartsWith(TEXT("CREATE TRIGGER ")))
					{
						FString Name = Object.RightChop(15);
						Name.LeftInline(Name.Find(TEXT(" ")));
						Sql += TEXT("DROP TRIGGER ") + Name + TEXT(";");
						Triggers += Object.Replace(TEXT("%s"), *Each.Name) + TEXT(";");
					}
				for (int32 I = Random.RandHelper(9); I > 0; --I)
				{
					const FString& KeyType = Each.Columns[0].Type;
					const FString Key = KeyType == TEXT("TEXT") ? FString::Printf(TEXT("'key %d'"), Random.RandHelper(40)) : FString::FromInt(Random.RandRange(1, 400));
					const FString Name = TEXT("\"") + Each.Name + TEXT("\"");
					Sql += FString::Printf(TEXT("DELETE FROM %s WHERE \"%s\"=%s;"), *Name, *Each.Columns[0].Name, *Key);
					Each.Rows.Remove(Key);
					if (Random.FRand() < 0.2f) continue;
					TArray<FString> Fields, Row = {Key};
					for (const auto& Each2 : Each.Columns) Fields.Add(TEXT("\"") + Each2.Name + TEXT("\""));
					for (int32 C = 1; C < Each.Columns.Num(); ++C)
						Row.Add(Each.Columns[C].Extra.IsEmpty() && Random.FRand() < 0.2f ? FString(TEXT("NULL")) : Value(Each.Columns[C].Type));
					Sql += FString::Printf(TEXT("INSERT INTO %s(%s) VALUES(%s);"), *Name, *FString::Join(Fields, TEXT(",")), *FString::Join(Row, TEXT(",")));
					Each.Rows.Add(Key, Row);
					if (Each.bCounts) Each.Sequence = FMath::Max(Each.Sequence, FCString::Atoi64(*Key));
				}
				Sql += Triggers;
			}
			return Sql;
		}

		/** The next release: new, renamed and split tables, new, renamed, computed and dropped columns, filtered rows. */
		void Evolve(FESQLRelease& Release)
		{
			const FModel Before = Model;
			FString Migration;
			for (FTable& Each : Model)
			{
				FESQLCopyRule Rule;
				Rule.Table = Each.Name;
				bool bRule = false;
				const FString OldName = Each.Name;
				if (Random.FRand() < 0.2f)
				{
					Each.Name = Fresh(TEXT("t"));
					Rule.Table = Each.Name;
					Rule.SourceTable = OldName;
					bRule = true;
				}
				if (Random.FRand() < 0.35f)
				{
					const FColumn Added = Column();
					Each.Columns.Add(Added);
					for (auto& Row : Each.Rows) Row.Value.Add(Added.Default);
				}
				if (Each.Columns.Num() > 2 && Random.FRand() < 0.25f)
				{
					const int32 Index = Random.RandRange(1, Each.Columns.Num() - 1);
					const FString Name = TEXT("\"") + Each.Columns[Index].Name + TEXT("\"");
					const auto Uses = [&](const FString& Text) { return Text.Contains(Name); };
					Each.Tail.RemoveAll(Uses);
					Each.Objects.RemoveAll(Uses);
					Each.Columns.RemoveAt(Index);
					for (auto& Row : Each.Rows) Row.Value.RemoveAt(Index);
				}
				if (Random.FRand() < 0.3f)
				{
					const int32 Index = Random.RandRange(1, Each.Columns.Num() - 1);
					const auto* Old = Before.FindByPredicate([&](const FTable& T) { return T.Name == OldName; });
					if (Old->Columns.ContainsByPredicate([&](const FColumn& C) { return C.Name == Each.Columns[Index].Name; }))
					{
						const FString From = Each.Columns[Index].Name;
						Each.Columns[Index].Name = Fresh(TEXT("c"));
						for (auto* List : {&Each.Tail, &Each.Objects})
							for (FString& Text : *List) Text.ReplaceInline(*(TEXT("\"") + From + TEXT("\"")), *(TEXT("\"") + Each.Columns[Index].Name + TEXT("\"")));
						Rule.Aliases.Add(Each.Columns[Index].Name, From);
						bRule = true;
					}
				}
				if (Random.FRand() < 0.3f)
				{
					FColumn Computed;
					Computed.Name = Fresh(TEXT("c"));
					Computed.Type = TEXT("TEXT");
					Computed.Extra = TEXT(" NOT NULL");
					Each.Columns.Add(Computed);
					const FString Key = Each.Columns[0].Name;
					Rule.Fills.Add(Computed.Name, FString::Printf(TEXT("'made of '||old_row.\"%s\""), *Key));
					for (auto& Row : Each.Rows)
						Row.Value.Add(TEXT("'made of ") + Row.Key.Replace(TEXT("'"), TEXT("")) + TEXT("'"));
					bRule = true;
				}
				if (Each.Columns[0].Type == TEXT("INTEGER") && Random.FRand() < 0.2f)
				{
					Rule.KeepWhere = FString::Printf(TEXT("old_row.\"%s\" %% 5 <> 0"), *Each.Columns[0].Name);
					for (auto It = Each.Rows.CreateIterator(); It; ++It)
						if (FCString::Atoi64(*It.Key()) % 5 == 0) It.RemoveCurrent();
					bRule = true;
				}
				if (Random.FRand() < 0.4f) Decorate(Each);
				if (Random.FRand() < 0.4f) for (int32 I = Each.Columns.Num() - 1; I > 1; --I) // Order never matters.
				{
					const int32 J = Random.RandRange(1, I);
					Each.Columns.Swap(I, J);
					for (auto& Row : Each.Rows) Row.Value.Swap(I, J);
				}
				if (bRule) Release.CopyRules.Add(Rule);
			}
			if (Random.FRand() < 0.4f)
			{
				// Split: a new table takes the keys and one value of an old one.
				const FTable& Source = Before[Random.RandHelper(Before.Num())];
				const FColumn& Picked = Source.Columns.Last();
				FTable Part;
				Part.Name = Fresh(TEXT("part"));
				Part.Columns = {{TEXT("source"), TEXT("ANY"), TEXT(" PRIMARY KEY NOT NULL")}, {TEXT("picked"), TEXT("ANY"), {}}};
				for (const auto& Row : Source.Rows) Part.Rows.Add(Row.Key, {Row.Key, Row.Value.Last()});
				Migration += FString::Printf(TEXT("INSERT INTO \"%s\"(source,picked) SELECT \"%s\",\"%s\" FROM old.\"%s\";"),
					*Part.Name, *Source.Columns[0].Name, *Picked.Name, *Source.Name);
				Model.Add(Part);
			}
			if (Random.FRand() < 0.3f) Model.Add(Table());
			Release.Migration = Migration;
		}
		FString Schema() const
		{
			FString Out;
			for (const auto& Each : Model) Out += Each.Sql();
			return Out;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressReleaseChainTest, "UnrealExtendedSQL.Stress.Upgrade.ReleaseChains",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

/**
 * Random release histories with random saves. Every save takes the direct path and every stepwise path to the newest release.
 * Its schema must equal a new world's and its rows an independent model. The source file never changes.
 */
bool FESQLStressReleaseChainTest::RunTest(const FString&)
{
	using namespace ESQL::StressReleaseChain;
	FFixture Files;
	if (!TestTrue(TEXT("Private fixture"), Files.bReady)) return false;
	int32 Base = 20261223, Scale = 1, Upgrades = 0, Compared = 0;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Base);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	const FString Objects = TEXT("SELECT type,name,tbl_name,coalesce(sql,'') FROM sqlite_schema ORDER BY type,name");
	for (int32 Round = 0; Round < 30 * Scale; ++Round)
	{
		const int32 Seed = Base + Round;
		FGenerator Make(Seed);
		for (int32 I = Make.Random.RandRange(1, 3); I > 0; --I) Make.Model.Add(Make.Table());
		FESQLWorldPlan Plan;
		Plan.ProfileId = TEXT("chain");
		auto& First = Plan.Releases.AddDefaulted_GetRef();
		First.Version = 1;
		First.Schema = Make.Schema();
		FString Where = FString::Printf(TEXT("Seed %d. "), Seed), Error;
		FESQLUpgradeReport Report;
		// Paths of one save. The first entry upgrades once at the end, later ones step through some releases.
		TArray<FString> Saves = {Files.Next()};
		auto Result = FESQLWorld::Prepare(Plan, {}, Saves[0], Report);
		if (!TestTrue(Where + TEXT("Create. ") + Result.Message, Result.IsSuccess())) return false;
		const FString World = Report.WorldId;
		if (!TestTrue(Where + TEXT("Play. ") + Error, Files.Change(Saves[0], Make.Play(), Error))) { AddError(Error); return false; }
		const int32 Releases = Make.Random.RandRange(2, 5);
		for (int32 Version = 2; Version <= Releases; ++Version)
		{
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = Version;
			Make.Evolve(Release);
			Release.Schema = Make.Schema();
			// Someone opens the game in every version, someone else skips them. Both start from the same save.
			TArray<uint8> Before, After;
			FFileHelper::LoadFileToArray(Before, *Saves.Last());
			const FString Stepped = Files.Next();
			Result = FESQLWorld::Prepare(Plan, Saves.Last(), Stepped, Report);
			++Upgrades;
			if (!TestTrue(Where + FString::Printf(TEXT("Step to release %d. "), Version) + Result.Message, Result.IsSuccess())) return false;
			FFileHelper::LoadFileToArray(After, *Saves.Last());
			if (!TestTrue(Where + TEXT("The source is unchanged"), Before == After)) return false;
			Saves.Add(Stepped);
		}
		const FString Fresh = Files.Next();
		if (!TestTrue(Where + TEXT("New world"), FESQLWorld::Prepare(Plan, {}, Fresh, Report).IsSuccess())) return false;
		const auto Schema = Files.Rows(Fresh, Objects);
		for (int32 From = 0; From < Saves.Num(); ++From)
		{
			const FString Final = Files.Next();
			Result = FESQLWorld::Prepare(Plan, Saves[From], Final, Report);
			++Upgrades;
			const FString Path = Where + FString::Printf(TEXT("Release %d to %d. "), From + 1, Releases);
			if (!TestTrue(Path + Result.Message, Result.IsSuccess()) || !TestTrue(Path + TEXT("Same world"), Report.WorldId == World)) return false;
			const auto Actual = Files.Rows(Final, Objects);
			if (!TestEqualSensitive(Path + TEXT("Same tables, checks, indexes, triggers and views as a new world"), FString::Join(Actual, TEXT("\n")),
				FString::Join(Schema, TEXT("\n")))) return false;
			for (const auto& Table : Make.Model)
			{
				TArray<FString> Expected, Fields;
				for (const auto& Column : Table.Columns) Fields.Add(TEXT("quote(\"") + Column.Name + TEXT("\")"));
				for (const auto& Row : Table.Rows) Expected.Add(FString::Join(Row.Value, TEXT("|")) + TEXT("|"));
				auto Rows = Files.Rows(Final, FString::Printf(TEXT("SELECT %s FROM \"%s\""), *FString::Join(Fields, TEXT(",")), *Table.Name));
				SortExact(Rows);
				SortExact(Expected);
				Compared += Rows.Num();
				if (!TestEqualSensitive(Path + TEXT("Rows of ") + Table.Name, FString::Join(Rows, TEXT("\n")), FString::Join(Expected, TEXT("\n")))) return false;
				if (!Table.bCounts || !Table.Sequence) continue;
				const auto Sequence = Files.Rows(Final, FString::Printf(TEXT("SELECT seq FROM sqlite_sequence WHERE name='%s'"), *Table.Name));
				if (!TestEqual(Path + TEXT("Next ID of ") + Table.Name, FString::Join(Sequence, TEXT(",")), FString::Printf(TEXT("%lld|"), Table.Sequence))) return false;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("%d upgrades, %d rows compared"), Upgrades, Compared));
	return TestTrue(TEXT("Rows were compared"), Compared > 500);
}

#endif
