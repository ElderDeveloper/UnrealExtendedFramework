// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "IncludeSQLite.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/SecureHash.h"

// Isolated historical compatibility test. The old SQL, including its refusal
// savepoints, runs on the engine's SQLite version only in private memory. The
// current Items automation exercises the separately versioned shipping rules.
namespace ESQLProbe::ItemArchive
{
constexpr int64 FixtureSize = 97239568;
constexpr const TCHAR* Fingerprint = TEXT("bfc8bc48fd64897931d4351be1a17c5f24131c59");

struct FInput
{
	const uint8* Next;
	const uint8* End;
	bool Valid = true;

	template<typename T> T Read()
	{
		T Out{};
		if (End - Next < int64(sizeof(T))) Valid = false;
		else
		{
			FMemory::Memcpy(&Out, Next, sizeof(T));
			Next += sizeof(T);
		}
		return Out;
	}

	const ANSICHAR* Text(int32 Num)
	{
		if (Num < 0 || End - Next < Num)
		{
			Valid = false;
			return "";
		}
		const ANSICHAR* Value = reinterpret_cast<const ANSICHAR*>(Next);
		Next += Num;
		return Value;
	}
};

struct FValue
{
	int64 Integer = 0;
	double Real = 0;
	const ANSICHAR* Data = nullptr;
	int32 Length = 0;
	uint8 Kind = 0;

	bool Read(FInput& In)
	{
		Kind = In.Read<uint8>();
		switch (Kind)
		{
		case 0: break;
		case 1:
			Length = In.Read<int32>();
			Data = In.Text(Length);
			break;
		case 2: Integer = In.Read<int64>(); break;
		case 3: Real = In.Read<double>(); break;
		default: return false;
		}
		return In.Valid;
	}

	int Bind(sqlite3_stmt* Stmt, int Index) const
	{
		switch (Kind)
		{
		case 0: return sqlite3_bind_null(Stmt, Index);
		case 1: return sqlite3_bind_text(Stmt, Index, Data, Length, SQLITE_STATIC);
		case 2: return sqlite3_bind_int64(Stmt, Index, Integer);
		default: return sqlite3_bind_double(Stmt, Index, Real);
		}
	}

	bool Equal(sqlite3_stmt* Stmt, int Index) const
	{
		const int Actual = sqlite3_column_type(Stmt, Index);
		switch (Kind)
		{
		case 0: return Actual == SQLITE_NULL;
		case 1:
			return Actual == SQLITE_TEXT && sqlite3_column_bytes(Stmt, Index) == Length &&
				(!Length || FMemory::Memcmp(Data, sqlite3_column_text(Stmt, Index), Length) == 0);
		case 2: return Actual == SQLITE_INTEGER && sqlite3_column_int64(Stmt, Index) == Integer;
		default:
			return (Actual == SQLITE_INTEGER || Actual == SQLITE_FLOAT) &&
				FMath::Abs(sqlite3_column_double(Stmt, Index) - Real) <= 1.e-6 * FMath::Max(1., FMath::Abs(Real));
		}
	}
};

struct FReplay
{
	sqlite3* Db = nullptr;
	TArray<TArray<ANSICHAR>> Scripts;
	TArray<sqlite3_stmt*> Cache;
	TArray<FValue> Expected;
	double Now = 0., Deadline = FPlatformTime::Seconds() + 240.;
	int32 Histories = 0, Reopens = 0, Statements = 0, Queries = 0, Rows = 0, Savepoints = 0, Refusals = 0;
	int32 Last = -1, FailureColumn = -1;

	void Close()
	{
		for (sqlite3_stmt*& Stmt : Cache)
		{
			if (Stmt) sqlite3_finalize(Stmt);
			Stmt = nullptr;
		}
		if (Db) sqlite3_close_v2(Db);
		Db = nullptr;
	}
	~FReplay() { Close(); }

	bool Open(bool Reopen)
	{
		sqlite3* Prior = nullptr;
		if (Reopen)
		{
			if (!Db || !sqlite3_get_autocommit(Db)) return false;
			Swap(Prior, Db);
		}
		Close();
		bool Success = sqlite3_open_v2(":memory:", &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_PRIVATECACHE, nullptr) == SQLITE_OK &&
			sqlite3_exec(Db, "PRAGMA temp_store=MEMORY; ATTACH ':memory:' AS catalog;", nullptr, nullptr, nullptr) == SQLITE_OK;
		if (Prior)
		{
			// Copy both databases into a fresh connection without an external
			// file. Prepared statements and the old connection must die here.
			for (const auto* Schema : {"main", "catalog"})
			{
				if (!Success) break;
				sqlite3_backup* Copy = sqlite3_backup_init(Db, Schema, Prior, Schema);
				if (!Copy) { Success = false; break; }
				const int Result = sqlite3_backup_step(Copy, -1);
				Success = sqlite3_backup_finish(Copy) == SQLITE_OK && Result == SQLITE_DONE;
			}
			sqlite3_close_v2(Prior);
			++Reopens;
		}
		else ++Histories;
		if (!Success) return false;
		sqlite3_progress_handler(Db, 10000, [](void* Ptr) -> int
		{
			return FPlatformTime::Seconds() >= *static_cast<double*>(Ptr);
		}, &Deadline);
		return sqlite3_create_function_v2(Db, "esql_now", 0, SQLITE_UTF8, &Now,
			[](sqlite3_context* Context, int, sqlite3_value**)
			{
				sqlite3_result_double(Context, *static_cast<double*>(sqlite3_user_data(Context)));
			}, nullptr, nullptr, nullptr) == SQLITE_OK;
	}

	bool Execute(FInput& In)
	{
		++Statements;
		const auto* Sql = Scripts[Last].GetData();
		if (FCStringAnsi::Strcmp(Sql, "SAVEPOINT work") == 0) ++Savepoints;
		if (FCStringAnsi::Strcmp(Sql, "ROLLBACK TO work") == 0) ++Refusals;
		sqlite3_stmt*& Stmt = Cache[Last];
		if (!Stmt && sqlite3_prepare_v2(Db, Sql, -1, &Stmt, nullptr) != SQLITE_OK) return false;
		if (!Stmt || sqlite3_clear_bindings(Stmt) != SQLITE_OK) return false;
		Now = In.Read<double>();
		const int Num = In.Read<uint8>();
		int Bound = 0;
		for (int I = 0; I < Num; ++I)
		{
			const int N = In.Read<uint8>();
			int Index = I+1;
			if (N)
			{
				ANSICHAR Name[256];
				const auto* Source = In.Text(N);
				if (!In.Valid) return false;
				FMemory::Memcpy(Name, Source, N);
				Name[N] = 0;
				Index = sqlite3_bind_parameter_index(Stmt, Name);
			}
			FValue Value;
			if (!Value.Read(In)) return false;
			// The archive binds one dictionary across several SQL lines.
			if (!Index) continue;
			if (Value.Bind(Stmt, Index) != SQLITE_OK) return false;
			++Bound;
		}
		const int Changes = In.Read<int32>();
		const int Count = In.Read<uint16>();
		const int Columns = In.Read<uint8>();
		if (!In.Valid || Bound != sqlite3_bind_parameter_count(Stmt) || Columns != sqlite3_column_count(Stmt)) return false;
		if (Columns) ++Queries;
		Expected.SetNum(Count*Columns, EAllowShrinking::No);
		for (auto& Cell : Expected) if (!Cell.Read(In)) return false;

		// The model compares maps and counters. SQLite versions can scan
		// unordered tables in different orders. Consume each row only once.
		for (int Remaining = Count; Remaining > 0; --Remaining)
		{
			if (sqlite3_step(Stmt) != SQLITE_ROW) return false;
			++Rows;
			int Found = INDEX_NONE;
			for (int Row = 0; Row < Remaining; ++Row)
			{
				int C = 0;
				while (C < Columns && Expected[Row*Columns+C].Equal(Stmt,C)) ++C;
				if (C == Columns) { Found = Row; break; }
				FailureColumn = FMath::Max(FailureColumn, C);
			}
			if (Found == INDEX_NONE) return false;
			FailureColumn = -1;
			if (Found != Remaining-1)
				for (int C=0; C<Columns; ++C) Expected[Found*Columns+C] = Expected[(Remaining-1)*Columns+C];
		}
		return sqlite3_step(Stmt) == SQLITE_DONE && (Changes < 0 || sqlite3_changes(Db) == Changes) &&
			sqlite3_reset(Stmt) == SQLITE_OK;
	}

	bool Run(const TArray<uint8>& Bytes)
	{
		FInput In{Bytes.GetData(), Bytes.GetData()+Bytes.Num()};
		if (FMemory::Memcmp(In.Text(8), "ESGITEM4", 8) != 0) return false;
		const int Num = In.Read<uint16>();
		Scripts.SetNum(Num);
		Cache.SetNumZeroed(Num);
		for (auto& Script : Scripts)
		{
			const auto Length = In.Read<int32>();
			const auto* Data = In.Text(Length);
			if (!In.Valid) return false;
			Script.Append(Data, Length);
			Script.Add(0);
		}
		while (In.Valid && In.Next < In.End && FPlatformTime::Seconds() < Deadline)
		{
			const int Code = In.Read<uint8>();
			if (!Code)
				return In.Next == In.End && Db && sqlite3_get_autocommit(Db) && Histories == 160 &&
					Reopens == 629 && Statements == 782529 && Rows == 1095483 && Savepoints == 32739 && Refusals == 17283;
			if (Code == 1)
			{
				if ((Db && !sqlite3_get_autocommit(Db)) || In.Read<uint16>() != Histories || !Open(false)) return false;
			}
			else if (Code == 2)
			{
				if (!Open(true)) return false;
			}
			else
			{
				Last = In.Read<uint16>();
				if (!Db || !Scripts.IsValidIndex(Last)) return false;
				if (Code == 3)
				{
					if (sqlite3_exec(Db, Scripts[Last].GetData(), nullptr, nullptr, nullptr) != SQLITE_OK) return false;
				}
				else if (Code != 4 || !Execute(In)) return false;
			}
		}
		return false;
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemArchiveReplay, "UnrealExtendedSQLGameplay.Items.Edition4Replay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemArchiveReplay::RunTest(const FString&)
{
	using namespace ESQLProbe::ItemArchive;
	FString Path;
	if (!ESG::IsFeatureLoaded(TEXT("items")) || !FParse::Value(FCommandLine::Get(), TEXT("ESGItemArchive="), Path))
	{
		AddInfo(TEXT("Skipped historical replay. Supply -ESGItemArchive=<generated file> with Items enabled."));
		return true;
	}
	TArray<uint8> Bytes;
	if (IFileManager::Get().FileSize(*Path) != FixtureSize || !FFileHelper::LoadFileToArray(Bytes, *Path) ||
		Bytes.Num() != FixtureSize || !FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num()).ToString().Equals(Fingerprint, ESearchCase::IgnoreCase))
	{
		AddError(TEXT("Missing or changed Edition 4 witness. Regenerate with Tools/convert_item_archive.py."));
		return false;
	}
	const double Start = FPlatformTime::Seconds();
	FReplay Replay;
	if (!Replay.Run(Bytes))
	{
		AddError(FString::Printf(TEXT("Edition 4 diverged at seed=%d statement=%d script=%d row=%d column=%d sqlite=%s"),
			Replay.Histories-1, Replay.Statements, Replay.Last, Replay.Rows, Replay.FailureColumn,
			Replay.Db ? UTF8_TO_TCHAR(sqlite3_errmsg(Replay.Db)) : TEXT("no connection")));
		return false;
	}
	AddInfo(FString::Printf(TEXT("ESGItemArchive sqlite=%s histories=%d steps=32000 statements=%d savepoints=%d rollbacks=%d reopens=%d queries=%d rows=%d seconds=%.2f"),
		UTF8_TO_TCHAR(sqlite3_libversion()), Replay.Histories, Replay.Statements, Replay.Savepoints, Replay.Refusals,
		Replay.Reopens, Replay.Queries, Replay.Rows, FPlatformTime::Seconds()-Start));
	return true;
}
#endif
