// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLExecution.h"
#include "ESQLFileLayer.h"
#include "ESQLContract.h"
#include "ESQLFunctionsInternal.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ESQLFeed.h"
#include "ESQLHistoryInternal.h"
#include "ESQLLedgerInternal.h"
#include "Containers/StringConv.h"
#include "Hash/xxhash.h"
#include "HAL/PlatformTime.h"
#include "IncludeSQLite.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Task.h"

FESQLValue FESQLValue::Integer(int64 InValue)
{
	FESQLValue Value;
	Value.Type = EESQLType::Integer;
	Value.IntegerValue = InValue;
	return Value;
}

FESQLValue FESQLValue::Real(double InValue)
{
	FESQLValue Value;
	Value.Type = EESQLType::Real;
	Value.RealValue = InValue;
	return Value;
}

FESQLValue FESQLValue::Text(FString InValue)
{
	FESQLValue Value;
	Value.Type = EESQLType::Text;
	Value.TextValue = MoveTemp(InValue);
	return Value;
}

FESQLValue FESQLValue::Blob(TArray<uint8> InValue)
{
	FESQLValue Value;
	Value.Type = EESQLType::Blob;
	Value.BlobValue = MoveTemp(InValue);
	return Value;
}

bool FESQLLimits::IsValid() const
{
	return MaxQueueDepth > 0 && MaxQueueDepth <= 65536 && MaxRows > 0 && MaxRows <= 1000000
		&& MaxResultBytes > 0 && MaxResultBytes <= 256 * 1024 * 1024
		&& MaxValueBytes > 0 && MaxValueBytes <= 64 * 1024 * 1024
		&& MaxSqlBytes > 0 && MaxSqlBytes <= 1024 * 1024
		&& MaxReadSteps > 0 && MaxCommandSteps > 0 && ReadTimeoutMs > 0
		&& MaxStatements > 0 && MaxStatements <= 256 && MaxGroupSize > 0 && MaxGroupSize <= 256;
}

bool FESQLResult::IsBudgetRefusal() const
{
	return Status == EESQLStatus::Refused && !bReceiptStored && !bReceiptReplay && SQLiteCode == SQLITE_INTERRUPT;
}

FESQLResult FESQLResult::Error(EESQLStatus InStatus, FString InMessage, int32 InSQLiteCode)
{
	FESQLResult Result;
	Result.Status = InStatus;
	Result.Message = MoveTemp(InMessage);
	Result.SQLiteCode = InSQLiteCode;
	return Result;
}

FEFResult FESQLResult::ToEFResult() const
{
	static const FName Source(TEXT("ExtendedSQL"));
	static constexpr const TCHAR* Codes[] = {
		TEXT("Completed"), TEXT("Refused"), TEXT("Constraint"), TEXT("Busy"), TEXT("Cancelled"),
		TEXT("Closed"), TEXT("TooManyRows"), TEXT("TimedOut"), TEXT("SchemaMismatch"),
		TEXT("StorageFailed"), TEXT("Damaged"), TEXT("NotFound"), TEXT("InUse"), TEXT("TooOld"),
		TEXT("TooNew"), TEXT("PackMissing"), TEXT("UpgradeFailed"), TEXT("OutcomeUnknown"),
		TEXT("InvalidArgument"), TEXT("Unsupported"), TEXT("InvalidProfile"), TEXT("AccessDenied"),
		TEXT("TooLarge"), TEXT("Failed")
	};
	static_assert(UE_ARRAY_COUNT(Codes) == static_cast<int32>(EESQLStatus::Failed) + 1);
	const int32 Index = static_cast<int32>(Status);
	const TCHAR* Code = Index < static_cast<int32>(UE_ARRAY_COUNT(Codes)) ? Codes[Index] : EFResultCodes::Failed;
	return IsSuccess() ? FEFResult::Success(Source) : FEFResult::Failure(Source, Code, Message, Status == EESQLStatus::Busy);
}

namespace ESQL::Execution
{
bool FStatementPool::FKey::operator==(const FKey& Other) const
{
	return Hash == Other.Hash && bWrite == Other.bWrite &&
		(Sql == Other.Sql || Sql->Equals(*Other.Sql, ESearchCase::CaseSensitive));
}

void FStatementPool::Reset()
{
	check(!ActiveGuard);
	for (const auto& Entry : Entries) sqlite3_finalize(Entry->Statement);
	Entries.Empty(Capacity);
	Count.Store(0);
	if (Connection) sqlite3_set_authorizer(Connection, nullptr, nullptr);
	Connection = nullptr;
}

TSharedRef<FStatementPool::FEntry> FStatementPool::Acquire(const FString& Sql, bool bWrite)
{
	const FKey Key{&Sql, bWrite, static_cast<uint32>(FXxHash64::HashBuffer(*Sql, Sql.NumBytesWithoutNull()).Hash)};
	if (const auto* Found = Entries.FindAndTouch(Key))
	{
		++Hits;
		sqlite3_stmt_status((*Found)->Statement, SQLITE_STMTSTATUS_VM_STEP, 1);
		return Found->ToSharedRef();
	}
	++Misses;
	const auto Entry = MakeShared<FEntry>();
	Entry->Sql = Sql;
	Entry->bWrite = bWrite;
	Entry->Hash = Key.Hash;
	return Entry;
}

void FStatementPool::Release(const TSharedRef<FEntry>& Entry, bool bHit, bool bKeep)
{
	const FKey Key{&Entry->Sql, Entry->bWrite, Entry->Hash};
	if (!bKeep || sqlite3_reset(Entry->Statement) != SQLITE_OK || sqlite3_clear_bindings(Entry->Statement) != SQLITE_OK)
	{
		sqlite3_finalize(Entry->Statement);
		if (bHit) Entries.Remove(Key);
	}
	else if (!bHit)
	{
		if (Entries.Num() >= Capacity)
		{
			sqlite3_finalize(Entries.RemoveLeastRecent()->Statement);
			++Evictions;
		}
		Entries.Add(Key, Entry);
	}
	Count.Store(Entries.Num());
}

FESQLResult SqlError(int Code)
{
	EESQLStatus Status;
	switch (Code & 0xff)
	{
	case SQLITE_BUSY:
	case SQLITE_LOCKED: Status = EESQLStatus::Busy; break;
	case SQLITE_AUTH:
	case SQLITE_PERM:
	case SQLITE_READONLY: Status = EESQLStatus::AccessDenied; break;
	case SQLITE_TOOBIG: Status = EESQLStatus::TooLarge; break;
	case SQLITE_CONSTRAINT: Status = EESQLStatus::Constraint; break;
	case SQLITE_SCHEMA:
	case SQLITE_MISMATCH: Status = EESQLStatus::SchemaMismatch; break;
	case SQLITE_CORRUPT:
	case SQLITE_NOTADB: Status = EESQLStatus::Damaged; break;
	case SQLITE_IOERR:
	case SQLITE_FULL:
	case SQLITE_CANTOPEN: Status = EESQLStatus::StorageFailed; break;
	default: Status = EESQLStatus::Failed; break;
	}
	// sqlite3_errmsg can include paths or bound data. Keep the code and the generic description.
	return FESQLResult::Error(Status, UTF8_TO_TCHAR(sqlite3_errstr(Code)), Code);
}

namespace
{
bool PermittedFunction(const char* Name, bool bWrite)
{
	static constexpr const char* Common[] = {
		"esql_now", "esql_now_us", "esql_call",
		"abs", "avg", "ceil", "ceiling", "char", "coalesce", "concat", "concat_ws", "count", "floor",
		"format", "glob", "group_concat", "hex", "ifnull", "iif", "instr", "length", "like", "likely",
		"likelihood", "lower", "ltrim", "max", "min", "nullif", "octet_length", "pow", "power", "printf",
		"quote", "replace", "round", "rtrim", "sign", "sqrt", "string_agg", "substr", "substring", "sum",
		"total", "trim", "trunc", "typeof", "unicode", "unhex", "unlikely", "upper", "zeroblob",
		"json", "json_array", "json_array_length", "json_error_position", "json_extract", "json_group_array",
		"json_group_object", "json_insert", "json_object", "json_patch", "json_quote", "json_remove",
		"json_replace", "json_set", "json_type", "json_valid", "->", "->>",
		"row_number", "rank", "dense_rank", "percent_rank", "cume_dist", "ntile", "lag", "lead",
		"first_value", "last_value", "nth_value"
	};
	static constexpr const char* Reads[] = {
		"date", "time", "datetime", "julianday", "unixepoch", "strftime", "timediff", "current_date",
		"current_time", "current_timestamp", "random", "randomblob", "sqlite_version", "sqlite_source_id"
	};
	for (const char* Allowed : Common)
	{
		if (sqlite3_stricmp(Allowed, Name) == 0) return true;
	}
	if (!bWrite)
	{
		for (const char* Allowed : Reads)
		{
			if (sqlite3_stricmp(Allowed, Name) == 0) return true;
		}
	}
	return false;
}

struct FExecutionGuard
{
	const TAtomic<bool>* Cancelled;
	int64 StepsLeft;
	double Deadline;
	double Grace = 0;
	EESQLStatus Stop = EESQLStatus::Completed;
	bool bUsesJson = false;
	FLayout* Sources = nullptr;
	bool bUsesCall = false;
	static constexpr int ProgressInterval = 100;

	bool IsWrite() const { return Cancelled == nullptr; }

	static int Authorize(void* Context, int Op, const char* Name, const char* Argument, const char* Schema, const char* Source)
	{
		FExecutionGuard& Guard = *static_cast<FExecutionGuard*>(Context);
		const bool bWrite = Guard.IsWrite();
		if ((Op == SQLITE_READ || Op == SQLITE_INSERT) && Name && sqlite3_strnicmp(Name, "esql_feed_", 10) == 0)
			return bWrite && FFeed::Authorize(Name, Schema, Source) ? SQLITE_OK : SQLITE_DENY;
		switch (Op)
		{
		case SQLITE_SELECT:
		case SQLITE_RECURSIVE:
			return SQLITE_OK;
		case SQLITE_READ:
			if (Name && (sqlite3_stricmp(Name, "json_each") == 0 || sqlite3_stricmp(Name, "json_tree") == 0))
				Guard.bUsesJson = true;
			// SQLite expands views, subqueries and joins here. Never infer dependencies from SQL text.
			if (Guard.Sources && Name && Schema)
			{
				if (sqlite3_stricmp(Schema, "main") == 0) Guard.Sources->WorldReads.AddUnique(UTF8_TO_TCHAR(Name));
				if (sqlite3_stricmp(Schema, "catalog") == 0) Guard.Sources->CatalogReads.AddUnique(UTF8_TO_TCHAR(Name));
			}
			return SQLITE_OK;
		case SQLITE_FUNCTION:
			if (Argument && !sqlite3_stricmp(Argument, "esql_call")) Guard.bUsesCall = true;
			if (Guard.Sources && Argument && (!sqlite3_stricmp(Argument, "esql_now") || !sqlite3_stricmp(Argument, "esql_now_us")))
				Guard.Sources->bUsesClock = true;
			if (Argument && !sqlite3_stricmp(Argument, "esql_feed_touch"))
				return bWrite && Source && !sqlite3_strnicmp(Source, "esql_feed_", 10) ? SQLITE_OK : SQLITE_DENY;
			if (Argument && (sqlite3_strnicmp(Argument, "json", 4) == 0 || sqlite3_strnicmp(Argument, "->", 2) == 0))
				Guard.bUsesJson = true;
			return Argument && PermittedFunction(Argument, bWrite) ? SQLITE_OK : SQLITE_DENY;
		case SQLITE_PRAGMA:
			return !bWrite && Name && !Argument && (sqlite3_stricmp(Name, "quick_check") == 0
				|| sqlite3_stricmp(Name, "integrity_check") == 0 || sqlite3_stricmp(Name, "foreign_key_check") == 0)
				? SQLITE_OK : SQLITE_DENY;
		case SQLITE_INSERT:
		case SQLITE_UPDATE:
		case SQLITE_DELETE:
			return bWrite && Schema && sqlite3_stricmp(Schema, "main") == 0 && Name
				&& sqlite3_strnicmp(Name, "esql_", 5) != 0 && sqlite3_strnicmp(Name, "sqlite_", 7) != 0
				? SQLITE_OK : SQLITE_DENY;
		default:
			return SQLITE_DENY;
		}
	}

	// The clock also runs while the worker waits for a core. The last tenth of the time therefore starts at the first look
	// past the rest. A short read then still ends, and a long one stops when it always did.
	bool IsLate()
	{
		const double Now = FPlatformTime::Seconds();
		if (Now < Deadline) return false;
		if (!Grace) return true;
		Deadline = Now + Grace;
		Grace = 0;
		return false;
	}

	// Leave the clock alone before a statement begins and once it has finished. It cannot be late then.
	bool Stopped(bool bRunning = true)
	{
		if (Cancelled && Cancelled->Load()) Stop = EESQLStatus::Cancelled;
		else if (StepsLeft < 0 || (bRunning && !IsWrite() && IsLate()))
			Stop = IsWrite() ? EESQLStatus::Refused : EESQLStatus::TimedOut;
		return Stop != EESQLStatus::Completed;
	}

	static int Progress(void* Context)
	{
		FExecutionGuard& Guard = *static_cast<FExecutionGuard*>(Context);
		Guard.StepsLeft -= ProgressInterval;
		return Guard.Stopped() ? 1 : 0;
	}

	FESQLResult Failure() const
	{
		return FESQLResult::Error(Stop, Stop == EESQLStatus::Cancelled ? TEXT("Read cancelled.")
			: TEXT("SQL execution budget exhausted."), SQLITE_INTERRUPT);
	}
};

}

// Reuse the caller's result across all bindings. Only a failed cell needs a
// diagnostic, even when a single prepared statement binds thousands of rows.
static bool BindValue(sqlite3_stmt* Prepared, int Index, const FESQLValue& Value,
	const FESQLLimits& Limits, FESQLResult& Result)
{
	const auto Reject = [&](EESQLStatus Status, const TCHAR* Message)
	{
		Result = FESQLResult::Error(Status, Message);
		return false;
	};
	int Code;
	switch (Value.Type)
	{
	case EESQLType::Null:
		Code = sqlite3_bind_null(Prepared, Index);
		break;
	case EESQLType::Integer:
		Code = sqlite3_bind_int64(Prepared, Index, Value.IntegerValue);
		break;
	case EESQLType::Real:
		if (!FMath::IsFinite(Value.RealValue))
			return Reject(EESQLStatus::InvalidArgument, TEXT("SQL requires finite numbers."));
		Code = sqlite3_bind_double(Prepared, Index, Value.RealValue);
		break;
	case EESQLType::Text:
	{
		if (Value.TextValue.Len() > Limits.MaxValueBytes)
			return Reject(EESQLStatus::TooLarge, TEXT("Text exceeds the value limit."));
		if (FCString::Strlen(*Value.TextValue) != Value.TextValue.Len())
			return Reject(EESQLStatus::InvalidArgument, TEXT("Use a blob for embedded zeros."));
		// The length check above already found the terminator.
		const FTCHARToUTF8 Utf8(*Value.TextValue, Value.TextValue.Len() + 1);
		if (Utf8.Length() > Limits.MaxValueBytes)
			return Reject(EESQLStatus::TooLarge, TEXT("Text exceeds the value limit."));
		Code = sqlite3_bind_text(Prepared, Index, Utf8.Get(), Utf8.Length(), SQLITE_TRANSIENT);
		break;
	}
	case EESQLType::Blob:
		if (Value.BlobValue.Num() > Limits.MaxValueBytes)
			return Reject(EESQLStatus::TooLarge, TEXT("Blob exceeds the value limit."));
		Code = Value.BlobValue.IsEmpty() ? sqlite3_bind_zeroblob(Prepared, Index, 0)
			: sqlite3_bind_blob(Prepared, Index, Value.BlobValue.GetData(), Value.BlobValue.Num(), SQLITE_TRANSIENT);
		break;
	default:
		return Reject(EESQLStatus::InvalidArgument, TEXT("Unknown input type."));
	}
	if (Code == SQLITE_OK) return true;
	Result = SqlError(Code);
	return false;
}

static FESQLResult BindParameters(sqlite3_stmt* Prepared, const FESQLStatement& Statement, const FESQLLimits& Limits,
	TMap<FString, int32>* Bindings, bool bHit)
{
	if (sqlite3_bind_parameter_count(Prepared) != Statement.Parameters.Num())
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Supply every named parameter exactly once."));
	FESQLResult Result;
	for (const auto& Pair : Statement.Parameters)
	{
		int Index = 0;
		if (bHit)
		{
			const auto Id = Bindings->FindIdByHash(GetTypeHash(Pair.Key), Pair.Key);
			if (Id.IsValidId() && Bindings->Get(Id).Key.Equals(Pair.Key, ESearchCase::CaseSensitive))
				Index = Bindings->Get(Id).Value;
		}
		else
		{
			const FString Name = TEXT(":") + Pair.Key;
			Index = sqlite3_bind_parameter_index(Prepared, TCHAR_TO_UTF8(*Name));
			if (Bindings) Bindings->Add(Pair.Key, Index);
		}
		if (!Index || FCString::Strlen(*Pair.Key) != Pair.Key.Len())
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected a matching :name placeholder."));
		if (!BindValue(Prepared, Index, Pair.Value, Limits, Result)) break;
	}
	return Result;
}

FESQLResult Bind(sqlite3_stmt* Prepared, const FESQLStatement& Statement, const FESQLLimits& Limits)
{
	return BindParameters(Prepared, Statement, Limits, nullptr, false);
}

FESQLResult ExtractRow(sqlite3_stmt* Prepared, int32 MaxValueBytes, int64& Remaining, TArray<FESQLValue>& Row)
{
	const int Count = sqlite3_column_count(Prepared);
	Row.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const int Type = sqlite3_column_type(Prepared, Index);
		const int Size = (Type == SQLITE_TEXT || Type == SQLITE_BLOB) ? sqlite3_column_bytes(Prepared, Index)
			: (Type == SQLITE_NULL ? 0 : 8);
		Remaining -= FMath::Max(1, Size);
		if (Remaining < 0 || (Size > MaxValueBytes && (Type == SQLITE_TEXT || Type == SQLITE_BLOB)))
			return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Query exceeded its byte limit."));
		switch (Type)
		{
		case SQLITE_NULL:
			Row.AddDefaulted();
			break;
		case SQLITE_INTEGER:
		{
			auto& Cell = Row.AddDefaulted_GetRef();
			Cell.Type = EESQLType::Integer;
			Cell.IntegerValue = sqlite3_column_int64(Prepared, Index);
			break;
		}
		case SQLITE_FLOAT:
		{
			const double Number = sqlite3_column_double(Prepared, Index);
			if (!FMath::IsFinite(Number))
				return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Non-finite SQL result."));
			auto& Cell = Row.AddDefaulted_GetRef();
			Cell.Type = EESQLType::Real;
			Cell.RealValue = Number;
			break;
		}
		case SQLITE_TEXT:
		{
			const char* Bytes = reinterpret_cast<const char*>(sqlite3_column_text(Prepared, Index));
			if (!Bytes) return SqlError(SQLITE_NOMEM);
			// Nonzero ASCII is already canonical UTF-8. Identifiers, JSON and
			// empty cells need neither a temporary decode nor a second encoding.
			int32 Plain = 0;
			while (Plain < Size && Bytes[Plain] != 0 && uint8(Bytes[Plain]) < 128) ++Plain;
			if (Plain == Size)
			{
				auto& Cell = Row.AddDefaulted_GetRef();
				Cell.Type = EESQLType::Text;
				if (Size) Cell.TextValue = FString::ConstructFromPtrSize(Bytes, Size);
				break;
			}
			// Validate all other input by exact round trip, including malformed
			// encodings and zero bytes anywhere in the original SQLite value.
			const FUTF8ToTCHAR Decoded(Bytes, Size);
			FString Text = FString::ConstructFromPtrSize(Decoded.Get(), Decoded.Length());
			const FTCHARToUTF8 Encoded(*Text);
			if (Encoded.Length() != Size || FMemory::Memcmp(Encoded.Get(), Bytes, Size) != 0)
				return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Text cannot round-trip through FString."));
			auto& Cell = Row.AddDefaulted_GetRef();
			Cell.Type = EESQLType::Text;
			Cell.TextValue = MoveTemp(Text);
			break;
		}
		case SQLITE_BLOB:
		{
			const uint8* Bytes = static_cast<const uint8*>(sqlite3_column_blob(Prepared, Index));
			if (!Bytes && Size != 0) return SqlError(SQLITE_NOMEM);
			auto& Cell = Row.AddDefaulted_GetRef();
			Cell.Type = EESQLType::Blob;
			if (Size) Cell.BlobValue.Append(Bytes, Size);
			break;
		}
		}
	}
	return {};
}

namespace
{
bool MatchesMode(sqlite3_stmt* Prepared, bool bWrite, bool bReturning)
{
	const bool bReadOnly = sqlite3_stmt_readonly(Prepared) != 0;
	const bool bReturnsRows = sqlite3_column_count(Prepared) > 0;
	return bWrite ? !bReadOnly && bReturning == bReturnsRows && !sqlite3_stmt_isexplain(Prepared) : bReadOnly && bReturnsRows;
}

// sqlite3_reset retains bindings. The adapter supplies immutable, fixed-width
// chunks, so an identical integer at the same position is already bound.
FESQLResult RunReplicaBatch(sqlite3* Db, sqlite3_stmt* Prepared, const FReplicaBatch& Batch, int32 Count,
	const FESQLLimits& Limits, FExecutionGuard& Guard, int64 StepBudget)
{
	FESQLResult Result;
	const int Parameters = sqlite3_bind_parameter_count(Prepared);
	const bool bInsert = Batch.Rows[0].Shown != 0;
	const int32 Cells = Parameters / Count - int32(bInsert);
	for (int32 Start = 0; Start < Batch.Rows.Num(); Start += Count)
	{
		int Index = 0;
		for (int32 I = Start; I < Start + Count; ++I)
		{
			const auto& Row = Batch.Rows[I];
			if (Row.Cells.Num() != Cells || (Row.Shown != 0) != bInsert)
				return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Replica row width mismatch."));
			const auto* Previous = Start ? &Batch.Rows[I - Count] : nullptr;
			for (int32 Column = 0; Column < Cells; ++Column)
			{
				++Index;
				const auto& Cell = Row.Cells[Column];
				if (Previous && Cell.Type == EESQLType::Integer &&
					Previous->Cells[Column].Type == EESQLType::Integer &&
					Previous->Cells[Column].IntegerValue == Cell.IntegerValue) continue;
				if (!BindValue(Prepared, Index, Cell, Limits, Result)) return Result;
			}
			if (bInsert)
			{
				++Index;
				if (!Previous || Previous->Shown != Row.Shown)
				{
					const int Code = sqlite3_bind_int64(Prepared, Index, int64(Row.Shown));
					if (Code != SQLITE_OK) return SqlError(Code);
				}
			}
		}
		if (Index != Parameters)
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Replica row width mismatch."));
		const int Code = sqlite3_step(Prepared);
		Result.Steps += sqlite3_stmt_status(Prepared, SQLITE_STMTSTATUS_VM_STEP, 1);
		if (Result.Steps > StepBudget) Guard.StepsLeft = -1;
		if (Guard.Stopped()) return Guard.Failure();
		if (Code != SQLITE_DONE) return SqlError(Code);
		if (sqlite3_changes64(Db) != Count)
			return FESQLResult::Error(EESQLStatus::Refused, TEXT("Replica affected-row check failed."));
		Result.Changes += Count;
		const int Reset = sqlite3_reset(Prepared);
		if (Reset != SQLITE_OK) return SqlError(Reset);
	}
	return Result;
}

FESQLResult RunStatement(sqlite3* Db, const FESQLStatement& Statement, const FESQLLimits& Limits,
	const TAtomic<bool>* Cancelled, int64 StepBudget, const FReplicaBatch* Batch = nullptr, FStatementPool* Pool = nullptr)
{
	const double Grace = Limits.ReadTimeoutMs / 10000.0;
	FExecutionGuard Guard{ Cancelled, StepBudget, FPlatformTime::Seconds() + 9 * Grace, Grace };
	if (Statement.Calculations) Functions::SetCalculations(Db, Statement.Calculations.Get());
	ON_SCOPE_EXIT { if (Statement.Calculations) Functions::SetCalculations(Db, nullptr); };
	if (Guard.Stopped(false)) return Guard.Failure();
	if (Statement.Sql.Len() > Limits.MaxSqlBytes)
		return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Statement exceeds its SQL length limit."));
	if (Statement.Sql.Len() != FCString::Strlen(*Statement.Sql) || Statement.ExpectedChanges < -1
		|| (Statement.bAtLeast && Statement.ExpectedChanges < 0)
		|| (!Guard.IsWrite() && Statement.ExpectedChanges != -1))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid SQL text or affected-row check."));
	// The statement pool compares exact TCHAR text. A cache hit doesn't need
	// SQL bytes unless the current limit could be exceeded (UTF-8 uses at most
	// four bytes per input code unit). Still reject oversized SQL before lookup.
	TOptional<FTCHARToUTF8> Sql;
	if (Statement.Sql.Len() > Limits.MaxSqlBytes / 4)
	{
		Sql.Emplace(*Statement.Sql, Statement.Sql.Len() + 1);
		if (Sql->Length() > Limits.MaxSqlBytes)
			return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Statement exceeds its SQL length limit."));
	}

	// The policy must remain active through sqlite3_step, which can transparently reprepare.
	// Installing a new authorizer expires SQLite's prepared programs. Keep one per
	// pooled connection and scope its policy to each untrusted prepare and step.
	if (Pool && !Pool->Capacity) Pool = nullptr;
	int Code = SQLITE_OK;
	if (!Pool) Code = sqlite3_set_authorizer(Db, &FExecutionGuard::Authorize, &Guard);
	else if (!Pool->Connection)
	{
		Code = sqlite3_set_authorizer(Db, [](void* Context, int Op, const char* Name, const char* Arg,
			const char* Schema, const char* Source)
		{
			void* Active = static_cast<FStatementPool*>(Context)->ActiveGuard;
			return Active ? FExecutionGuard::Authorize(Active, Op, Name, Arg, Schema, Source) : SQLITE_OK;
		}, Pool);
		if (Code == SQLITE_OK) Pool->Connection = Db;
	}
	if (Code != SQLITE_OK) return SqlError(Code);
	if (Pool)
	{
		check(Pool->Connection == Db && !Pool->ActiveGuard);
		Pool->ActiveGuard = &Guard;
	}
	sqlite3_progress_handler(Db, FExecutionGuard::ProgressInterval, &FExecutionGuard::Progress, &Guard);
	const int OldLimit = sqlite3_limit(Db, SQLITE_LIMIT_LENGTH, -1);
	sqlite3_limit(Db, SQLITE_LIMIT_LENGTH, FMath::Min(OldLimit, FMath::Max(4096, Limits.MaxValueBytes)));
	FStatementPool::FEntry Own;
	const TSharedPtr<FStatementPool::FEntry> Pooled = Pool ? Pool->Acquire(Statement.Sql, Guard.IsWrite()).ToSharedPtr() : nullptr;
	auto& Entry = Pooled ? *Pooled : Own;
	sqlite3_stmt*& Prepared = Entry.Statement;
	const bool bHit = Prepared != nullptr;
	bool bKeep = false;
	ON_SCOPE_EXIT
	{
		if (Pool) Pool->Release(Pooled.ToSharedRef(), bHit, bKeep);
		else sqlite3_finalize(Prepared);
		sqlite3_limit(Db, SQLITE_LIMIT_LENGTH, OldLimit);
		sqlite3_progress_handler(Db, 0, nullptr, nullptr);
		if (Pool) Pool->ActiveGuard = nullptr;
		else sqlite3_set_authorizer(Db, nullptr, nullptr);
	};

	const char* Tail = nullptr;
	if (!bHit)
	{
		if (!Sql.IsSet()) Sql.Emplace(*Statement.Sql, Statement.Sql.Len() + 1);
		Code = sqlite3_prepare_v3(Db, Sql->Get(), Sql->Length(), Pool ? SQLITE_PREPARE_PERSISTENT : 0, &Prepared, &Tail);
	}
	if (Guard.Stopped(false)) return Guard.Failure();
	if (Code != SQLITE_OK) return SqlError(Code);
	if (!Prepared) return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Supply one SQL statement."));
	if (Tail && *Tail)
	{
		// A second prepare distinguishes comments and whitespace from another statement.
		sqlite3_stmt* Extra = nullptr;
		Code = sqlite3_prepare_v3(Db, Tail, -1, 0, &Extra, nullptr);
		const bool bExtraStatement = Extra != nullptr;
		sqlite3_finalize(Extra);
		if (Code != SQLITE_OK || bExtraStatement)
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Use one statement per request."));
	}
	const int Count = sqlite3_column_count(Prepared);
	if (!MatchesMode(Prepared, Guard.IsWrite(), Statement.Returning.IsValid()))
		return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("SQL does not match the requested access mode."));

	if (Batch && !Batch->Rows.IsEmpty())
		return RunReplicaBatch(Db, Prepared, *Batch, int32(Statement.ExpectedChanges), Limits, Guard, StepBudget);
	FESQLResult Result = BindParameters(Prepared, Statement, Limits, Pool ? &Entry.Bindings : nullptr, bHit);
	if (!Result.IsSuccess()) return Result;
	if (bHit) Result.Columns = Entry.Columns;
	TSet<FString> Labels;
	for (int Column = 0; !bHit && Column < Count; ++Column)
	{
		const char* Name = sqlite3_column_name(Prepared, Column);
		if (!Name) return SqlError(SQLITE_NOMEM);
		FString Label = UTF8_TO_TCHAR(Name);
		if (Labels.Contains(Label))
			return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Duplicate column label. Supply unique aliases."));
		Labels.Add(Label);
		Result.Columns.Add(MoveTemp(Label));
	}
	if (Pool && !bHit) Entry.Columns = Result.Columns;
	int64 Remaining = Limits.MaxResultBytes;
	while (true)
	{
		Code = sqlite3_step(Prepared);
		Result.Steps = sqlite3_stmt_status(Prepared, SQLITE_STMTSTATUS_VM_STEP, 0);
		if (Result.Steps > StepBudget) Guard.StepsLeft = -1;
		if (Guard.Stopped(Code != SQLITE_DONE))
		{
			FESQLResult Failure = Guard.Failure();
			Failure.Steps = Result.Steps;
			return Failure;
		}
		if (Code == SQLITE_DONE) break;
		if (Code != SQLITE_ROW) return SqlError(Code);
		if (Result.Rows.Num() >= Limits.MaxRows)
			return FESQLResult::Error(EESQLStatus::TooManyRows, TEXT("Query exceeded its row limit."));
		FESQLResult RowStatus = ExtractRow(Prepared, Limits.MaxValueBytes, Remaining, Result.Rows.AddDefaulted_GetRef());
		if (!RowStatus.IsSuccess()) return RowStatus;
	}
	if (Guard.IsWrite())
	{
		Result.Changes = sqlite3_changes64(Db);
		if (Statement.ExpectedChanges >= 0 && (Statement.bAtLeast
			? Result.Changes < Statement.ExpectedChanges : Result.Changes != Statement.ExpectedChanges))
			return FESQLResult::Error(EESQLStatus::Refused, Statement.RefusalReason.IsEmpty()
				? FString(TEXT("Affected-row check failed.")) : Statement.RefusalReason);
	}
	bKeep = true;
	return Result;
}

FESQLResult RunCommand(sqlite3* Db, const FESQLCommand& Command, const FESQLLimits& Limits,
	TConstArrayView<FReplicaBatch> Replica, FStatementPool* Pool)
{
	// The replica adapter has already counted its executions against the compiled tables.
	const int32 MaxStatements = Replica.IsEmpty() ? Limits.MaxStatements : MAX_int32;
	if (Command.Statements.IsEmpty() || Command.Statements.Num() > MaxStatements || Command.MaxSteps < 0 ||
		(!Replica.IsEmpty() && Replica.Num() != Command.Statements.Num()))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid command length or step limit."));
	const int64 MaxSteps = Command.MaxSteps > 0 ? FMath::Min(Command.MaxSteps, Limits.MaxCommandSteps) : Limits.MaxCommandSteps;
	int64 StepLimit = MaxSteps;
	ESQL::Functions::SetClock(Db, Command.ClockUs);
	FESQLResult Result;
	int32 Remaining = MaxStatements;
	for (int32 I = 0; I < Command.Statements.Num(); ++I)
	{
		const FESQLStatement& Statement = Command.Statements[I];
		const FReplicaBatch* Batch = Replica.IsEmpty() ? nullptr : &Replica[I];
		if (Batch && !Batch->Rows.IsEmpty())
		{
			const int64 Count = Statement.ExpectedChanges;
			if (Count < 1 || Batch->Rows.Num() % Count || !Statement.Parameters.IsEmpty())
				return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid replica batch."));
			Remaining -= Batch->Rows.Num() / int32(Count);
		}
		else --Remaining;
		if (Remaining < 0)
			return FESQLResult::Error(EESQLStatus::Refused, TEXT("Command statement budget exhausted."));
		if (Statement.BeginCommandBudget > 0)
			StepLimit = FMath::Min(MaxSteps, Result.Steps + Statement.BeginCommandBudget);
		if (Result.Steps >= StepLimit)
		{
			FESQLResult Failure = FESQLResult::Error(EESQLStatus::Refused, TEXT("Command step budget exhausted."), SQLITE_INTERRUPT);
			Failure.Steps = Result.Steps;
			return Failure;
		}
		const auto& Check = Statement.Guard;
		const auto* Contract = Check ? Check->Read.Get() : Statement.Returning.Get();
		const TAtomic<bool> Reading{false};
		FESQLLimits Budget = Limits;
		if (Contract) Budget.MaxRows = FMath::Min(Budget.MaxRows, Contract->MaxRows);
		int64 Steps = StepLimit - Result.Steps;
		if (Check) Steps = FMath::Min<int64>(Steps, Check->Read->MaxSteps);
		auto Part = RunStatement(Db, Statement, Budget, Check ? &Reading : nullptr, Steps, Batch, Pool);
		if (Part.IsSuccess() && Contract)
		{
			if (Check)
			{
				const bool bPass = Check->Requirement == EESQLRequirement::Exists ? !Part.Rows.IsEmpty() :
					Check->Requirement == EESQLRequirement::Missing ? Part.Rows.IsEmpty() :
					Part.Rows.Num() == 1 && Part.Rows[0].Num() == 1 && Part.Rows[0][0] == Check->Expected;
				if (!bPass) return FESQLResult::Error(EESQLStatus::Refused, Statement.RefusalReason.IsEmpty()
					? FString(TEXT("Precondition failed.")) : Statement.RefusalReason);
			}
			auto Shape = Contract->ValidateRows(Part);
			if (!Shape.IsSuccess()) return Shape;
			if (!Check && I == Command.Statements.Num() - 1)
			{
				Result.Columns = MoveTemp(Part.Columns);
				Result.Rows = MoveTemp(Part.Rows);
				for (const auto& Field : Contract->Columns) Result.PinIds.Add(Field.PinId);
			}
		}
		if (!Part.IsSuccess())
		{
			Part.Steps += Result.Steps;
			return Part;
		}
		Result.Steps += Part.Steps;
		Result.Changes += Part.Changes;
	}
	// SQLite otherwise waits for the outer COMMIT and blames the whole group.
	int Pending = 0;
	int Peak = 0;
	const int Code = sqlite3_db_status(Db, SQLITE_DBSTATUS_DEFERRED_FKS, &Pending, &Peak, 0);
	if (Code != SQLITE_OK) return SqlError(Code);
	if (Pending != 0) return SqlError(SQLITE_CONSTRAINT_FOREIGNKEY);
	return Result;
}
}

FESQLResult Describe(sqlite3* Db, const FString& Sql, bool bWrite, const FESQLLimits& Limits, TArray<FLayout>& Out)
{
	if (!Db || Sql.Len() != FCString::Strlen(*Sql) || Sql.Len() > Limits.MaxSqlBytes)
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid contract SQL text."));
	const FTCHARToUTF8 Bytes(*Sql);
	if (Bytes.Length() > Limits.MaxSqlBytes)
		return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Contract SQL exceeds the profile limit."));
	const TAtomic<bool> Cancelled{false};
	FExecutionGuard Guard{bWrite ? nullptr : &Cancelled, Limits.MaxReadSteps, 0};
	int Code = sqlite3_set_authorizer(Db, &FExecutionGuard::Authorize, &Guard);
	if (Code != SQLITE_OK) return SqlError(Code);
	ON_SCOPE_EXIT { sqlite3_set_authorizer(Db, nullptr, nullptr); };

	// Let SQLite split the command. Quoted strings, comments and triggers can contain semicolons.
	const char* Cursor = Bytes.Get();
	while (*Cursor)
	{
		const char* Start = Cursor;
		Guard.bUsesJson = false;
		Guard.bUsesCall = false;
		FLayout Sources;
		Guard.Sources = bWrite ? nullptr : &Sources;
		sqlite3_stmt* Statement = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Statement); };
		Code = sqlite3_prepare_v3(Db, Start, -1, 0, &Statement, &Cursor);
		if (Code != SQLITE_OK) return SqlError(Code);
		if (!Statement) break;
		if (!MatchesMode(Statement, bWrite, sqlite3_column_count(Statement) > 0))
			return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("SQL does not match the contract mode."));
		if (Out.Num() >= (bWrite ? Limits.MaxStatements : 1))
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Too many SQL statements for this contract."));
		Guard.Sources = nullptr;
		// Keep the physical sources of a view rather than requiring the view itself to be tracked.
		auto Physical = [Db](const char* Schema, TArray<FString>& Names)
		{
			Names.RemoveAll([Db, Schema](const FString& Name)
			{
				return sqlite3_table_column_metadata(Db, Schema, TCHAR_TO_UTF8(*Name), nullptr,
					nullptr, nullptr, nullptr, nullptr, nullptr) != SQLITE_OK;
			});
			Names.Sort();
		};
		Physical("main", Sources.WorldReads);
		Physical("catalog", Sources.CatalogReads);
		FLayout& Layout = Out.Add_GetRef(MoveTemp(Sources));
		Layout.bUsesJson = Guard.bUsesJson;
		const FUTF8ToTCHAR Text(Start, static_cast<int32>(Cursor - Start));
		Layout.Sql = FString(Text.Length(), Text.Get());
		Layout.bUsesCall = Guard.bUsesCall;
		for (int Index = 1; Index <= sqlite3_bind_parameter_count(Statement); ++Index)
		{
			const char* Name = sqlite3_bind_parameter_name(Statement, Index);
			if (!Name || Name[0] != ':')
				return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Contracts require :name parameters."));
			Layout.Parameters.Emplace(UTF8_TO_TCHAR(Name + 1));
		}
		for (int Index = 0; Index < sqlite3_column_count(Statement); ++Index)
		{
			const char* Label = sqlite3_column_name(Statement, Index);
			if (!Label) return SqlError(SQLITE_NOMEM);
			Layout.Columns.Emplace(UTF8_TO_TCHAR(Label));
		}
	}
	if (Out.IsEmpty()) return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("A contract requires SQL."));
	return {};
}

FESQLResult Read(sqlite3* Db, const FESQLStatement& Statement, const FESQLLimits& Limits,
	const TAtomic<bool>& Cancelled, FStatementPool* Pool)
{
	if (!Db) return FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed."));
	if (!Limits.IsValid()) return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid execution limits."));
	if (!sqlite3_get_autocommit(Db))
		return FESQLResult::Error(EESQLStatus::Busy, TEXT("Reads require a committed view."));
	return RunStatement(Db, Statement, Limits, &Cancelled, Limits.MaxReadSteps, nullptr, Pool);
}

TArray<FESQLResult> WriteGroup(sqlite3* Db, TConstArrayView<FESQLCommand> Commands,
	const FESQLLimits& Limits, bool bDurable, FFeed* Feed, TArray<FESQLDelta>* Out, bool bManagedWorld,
	TConstArrayView<FReplicaBatch> Replica, FHistoryBatch* History, FStatementPool* Pool, bool bEndEarly)
{
	if (History) History->bCommitted = false;
	if (Out) Out->Reset();
	TArray<FESQLResult> Results;
	if (Commands.IsEmpty()) return Results;
	int32 Count = Commands.Num();
	auto FailAll = [&Count](FESQLResult Failure)
	{
		TArray<FESQLResult> Failed;
		Failed.Init(Failure, Count);
		return Failed;
	};
	if (!Db) return FailAll(FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed.")));
	if (!Limits.IsValid() || Commands.Num() > Limits.MaxGroupSize)
		return FailAll(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid execution limits or group size.")));
	if (!Replica.IsEmpty() && (!Feed || Commands.Num() != 1 || Commands[0].Ledger || bManagedWorld || bDurable))
		return FailAll(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected one local replica transaction.")));
	if (!sqlite3_get_autocommit(Db))
		return FailAll(FESQLResult::Error(EESQLStatus::Busy, TEXT("A transaction is already active.")));

	const auto Control = [Db](const char* Sql) { return sqlite3_exec(Db, Sql, nullptr, nullptr, nullptr); };
	const bool bFullSync = bDurable && Commands.ContainsByPredicate([](const FESQLCommand& Cmd) { return Cmd.bFullSync; });
	if (bFullSync)
	{
		const int Code = Control("PRAGMA main.synchronous=FULL");
		if (Code != SQLITE_OK) return FailAll(SqlError(Code));
	}
	bool bCommitting = false;
	sqlite3_commit_hook(Db, [](void* Context) -> int { return *static_cast<bool*>(Context) ? 0 : 1; }, &bCommitting);
	ON_SCOPE_EXIT
	{
		if (!sqlite3_get_autocommit(Db)) Control("ROLLBACK");
		sqlite3_commit_hook(Db, nullptr, nullptr);
		if (bFullSync) Control("PRAGMA main.synchronous=NORMAL");
	};

	Results.SetNum(Count);
	// A single ordinary command owns the transaction. Its outer rollback
	// already protects all statements and the staged feed. A nested savepoint
	// would also journal each dirty page. Keep per-command isolation for a
	// group, a replica replacement or a ledger that can store a refusal.
	const bool bOwnTransaction = Count == 1 && !Commands[0].Ledger && Replica.IsEmpty();
	// Nobody in a group is answered before its commit. A step can hide any amount of work, so watch the clock.
	const double Deadline = bEndEarly ? FPlatformTime::Seconds() + 0.002 : MAX_dbl;
	int32 Required = 1;
	bool bRestart;
	do
	{
		bRestart = false;
		if (Feed) Feed->BeginGroup();
		if (History) History->Log.Clear();
		// An outermost SAVEPOINT starts a transaction in SQLite. End it with
		// the same COMMIT (including FULL sync) or ROLLBACK as a group.
		int Code = Control(bOwnTransaction ? "SAVEPOINT esql_command" : "BEGIN");
		if (Code != SQLITE_OK) return FailAll(SqlError(Code));
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Index >= Required && FPlatformTime::Seconds() >= Deadline)
			{
				Count = Index;
				break;
			}
			if (!Results[Index].IsSuccess() && !Results[Index].bReceiptStored && !Results[Index].bReceiptReplay) continue;
			if (!bOwnTransaction)
			{
				Code = Control("SAVEPOINT esql_command");
				if (Code != SQLITE_OK) return FailAll(SqlError(Code));
			}
			FESQLResult& Result = Results[Index];
			const auto Apply = [&]
			{
				if (!Replica.IsEmpty())
				{
					auto Prepared = Feed->PrepareReplacements(Db, Replica);
					if (!Prepared.IsSuccess()) return Prepared;
					// At most one extra worker across all guests. Only the SQL
					// worker can join this task, including on statement failure.
					// Both paths borrow the same immutable rows through the join.
					static TAtomic<bool> ImageInFlight{false};
					bool Expected = false;
					if (Feed->MatchedDestination && Replica[0].NumMatched() >= 2048 &&
						!IsInGameThread() && ImageInFlight.CompareExchange(Expected, true))
					{
						ON_SCOPE_EXIT { ImageInFlight.Store(false); };
						auto Image = UE::Tasks::Launch(UE_SOURCE_LOCATION, [Feed, Replica]()
						{
							return Feed->PrepareMatchedImage(Replica);
						}, UE::Tasks::ETaskPriority::Normal);
						auto Applied = RunCommand(Db, Commands[Index], Limits, Replica, Pool);
						Image.Wait();
						if (Applied.IsSuccess() && !Image.GetResult().IsSuccess()) return MoveTemp(Image.GetResult());
						return Applied;
					}
				}
				return RunCommand(Db, Commands[Index], Limits, Replica, Pool);
			};
			if (Commands[Index].bPreview && (Commands[Index].Ledger || !Replica.IsEmpty()))
				Result = FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Preview requires an ordinary command."));
			else
				Result = Commands[Index].Ledger ? Ledger::Run(Db, *Commands[Index].Ledger, bDurable, Apply) : Apply();
			Result.bPreview = Commands[Index].bPreview;
			if (Result.AdvancesRevision() && Feed)
			{
				// Read the net effects while this command can still be rolled back.
				FESQLResult Check = Feed->Stage(Db, Replica, History, Index);
				if (!Check.IsSuccess()) Result = MoveTemp(Check);
			}
			if (Result.Status == EESQLStatus::StorageFailed || Result.Status == EESQLStatus::Damaged)
				return FailAll(Result);
			if (sqlite3_get_autocommit(Db))
			{
				// RAISE(ROLLBACK) and interrupts can undo earlier commands too. Each retry
				// permanently drops the offending command and reruns only its survivors.
				if (Result.IsSuccess())
					return FailAll(FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Unexpected transaction end.")));
				bRestart = true;
				Required = Index + 1;
				break;
			}
			if (bOwnTransaction) continue;
			if (Result.bPreview || (!Result.IsSuccess() && !Result.bReceiptStored))
			{
				Code = Control("ROLLBACK TO esql_command");
				if (Code != SQLITE_OK) return FailAll(SqlError(Code));
			}
			Code = Control("RELEASE esql_command");
			if (Code != SQLITE_OK) return FailAll(SqlError(Code));
		}
	}
	while (bRestart);
	Results.SetNum(Count);
	if (bManagedWorld && Results.ContainsByPredicate([](const FESQLResult& R){ return R.AdvancesRevision(); }))
	{
		// A preview, a replay or a rejected trailing command cannot advance the saved clock.
		int64 Stamp = 0;
		for (int32 I = 0; I < Count; ++I)
			if (Results[I].AdvancesRevision()) Stamp = FMath::Max(Stamp, Commands[I].ClockUs);
		const int Code = Stamp == 0
			? Control("UPDATE main.esql_meta SET revision=revision+1 WHERE id=1 AND revision<9223372036854775807")
			: Control(TCHAR_TO_UTF8(*FString::Printf(TEXT("UPDATE main.esql_meta SET revision=revision+1,clock=max(clock,%lld) WHERE id=1 AND revision<9223372036854775807"), Stamp)));
		if (Code != SQLITE_OK) return FailAll(SqlError(Code));
		if (sqlite3_changes(Db) != 1)
			return FailAll(FESQLResult::Error(EESQLStatus::Damaged, TEXT("Missing or exhausted world revision.")));
	}
	bCommitting = true;
	const int CommitCode = [&]()
	{
		// ROLLBACK TO can leave restored pages dirty. Committing them
		// would grow the WAL for a group that never changed any rows.
		if ((bOwnTransaction && !Results[0].IsSuccess()) ||
			!Results.ContainsByPredicate([](const FESQLResult& R) { return !R.bPreview; }))
			return Control("ROLLBACK");
		TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedSQL_Commit);
		return bFullSync ? FileLayer::CommitFull(Db) : Control("COMMIT");
	}();
	bCommitting = false;
	if (CommitCode != SQLITE_OK)
	{
		FESQLResult Failure = SqlError(CommitCode);
		if (Failure.Status == EESQLStatus::StorageFailed)
			Failure = FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Commit requires recovery before retry."), CommitCode);
		return FailAll(Failure);
	}
	if (Feed) Feed->Committed(Out);
	if (History) History->bCommitted = true;
	return Results;
}
}
