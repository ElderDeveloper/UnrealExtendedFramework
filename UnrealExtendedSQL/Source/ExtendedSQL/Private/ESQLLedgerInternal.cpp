// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLLedgerInternal.h"

#include "ESQLExecution.h"
#include "IncludeSQLite.h"
#include "ESQLContract.h"
#include "Misc/Base64.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"

static constexpr const char* DecisionSchema =
	"CREATE TABLE IF NOT EXISTS main.esql_decision(operation TEXT NOT NULL, occurrence TEXT NOT NULL,"
	"fingerprint TEXT NOT NULL, seed INTEGER NOT NULL CHECK(seed BETWEEN -2147483648 AND 2147483647),"
	"PRIMARY KEY(operation,occurrence)) STRICT;";

FString FESQLLedger::Schema()
{
	return TEXT(R"(
CREATE TABLE esql_cursor(log TEXT NOT NULL, reader TEXT NOT NULL, handled INTEGER NOT NULL CHECK(handled>=0),
 PRIMARY KEY(log,reader)) STRICT;
CREATE TABLE esql_request(
 epoch INTEGER NOT NULL, player TEXT NOT NULL, number INTEGER NOT NULL CHECK(number>=0),
 name TEXT NOT NULL DEFAULT '', version INTEGER NOT NULL DEFAULT 0, digest TEXT NOT NULL DEFAULT '',
 status INTEGER NOT NULL DEFAULT 0, reason TEXT NOT NULL DEFAULT '', code INTEGER NOT NULL DEFAULT 0,
 affected INTEGER NOT NULL DEFAULT 0, steps INTEGER NOT NULL DEFAULT 0,
 first_kept INTEGER NOT NULL DEFAULT 1, last_seen INTEGER NOT NULL DEFAULT 0,
 PRIMARY KEY(epoch,player,number)) STRICT;
CREATE TABLE esql_transfer(
 origin TEXT NOT NULL, move_id TEXT NOT NULL, destination TEXT NOT NULL, account TEXT NOT NULL,
 amount INTEGER NOT NULL CHECK(amount>0), phase INTEGER NOT NULL CHECK(phase BETWEEN 0 AND 2),
 PRIMARY KEY(origin,move_id), CHECK(origin<>destination)) STRICT;
CREATE INDEX esql_transfer_open ON esql_transfer(destination) WHERE phase=0;
)") + FString(UTF8_TO_TCHAR(DecisionSchema));
}

namespace ESQL::Ledger
{
namespace
{
	using EKind = FLedgerOp::EKind;
	using FApply = TFunctionRef<FESQLResult()>;

	// Internal metadata SQL only. Project statements still run under the normal authorizer and budgets.
	struct FBound
	{
		FBound(const FString& InText) : Text(&InText) {}
		FBound(int64 InNumber) : Number(InNumber) {}
		const FString* Text = nullptr;
		int64 Number = 0;
	};

	FESQLResult Metadata(sqlite3* Db, const char* Sql, std::initializer_list<FBound> Args = {})
	{
		sqlite3_stmt* Prepared = nullptr;
		int Code = sqlite3_prepare_v2(Db, Sql, -1, &Prepared, nullptr);
		if (Code != SQLITE_OK) return Execution::SqlError(Code);
		FESQLResult Result;
		int Index = 0;
		for (const FBound& Arg : Args)
		{
			++Index;
			Code = Arg.Text ? sqlite3_bind_text(Prepared, Index, TCHAR_TO_UTF8(**Arg.Text), -1, SQLITE_TRANSIENT)
				: sqlite3_bind_int64(Prepared, Index, Arg.Number);
			if (Code != SQLITE_OK) break;
		}
		if (Code == SQLITE_OK)
		{
			Code = sqlite3_step(Prepared);
			if (Code == SQLITE_ROW)
			{
				int64 Remaining = 65536;
				auto Read = Execution::ExtractRow(Prepared, 65536, Remaining, Result.Rows.AddDefaulted_GetRef());
				if (Read.IsSuccess()) Code = sqlite3_step(Prepared);
				else Result = MoveTemp(Read);
			}
		}
		sqlite3_finalize(Prepared);
		if (!Result.IsSuccess()) return Result;
		if (Code == SQLITE_ROW) return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Ambiguous ledger metadata."));
		return Code == SQLITE_DONE ? Result : Execution::SqlError(Code);
	}

	FESQLResult Conflict(const TCHAR* Message)
	{
		return FESQLResult::Error(EESQLStatus::Refused, Message);
	}

	FESQLResult Replay(FESQLResult Result = {})
	{
		Result.bReceiptReplay = true;
		return Result;
	}

	FESQLResult Decide(sqlite3* Db, const FLedgerOp& Op)
	{
		// Older managed worlds can reopen directly without a release upgrade.
		if (sqlite3_table_column_metadata(Db, "main", "esql_decision", "seed", nullptr, nullptr, nullptr, nullptr, nullptr) != SQLITE_OK)
		{
			auto Created = Metadata(Db, DecisionSchema);
			if (!Created.IsSuccess()) return Created;
		}
		auto Stored = Metadata(Db, "SELECT seed,fingerprint FROM main.esql_decision WHERE operation=? AND occurrence=?",
			{Op.Name, Op.Occurrence});
		if (!Stored.IsSuccess()) return Stored;
		if (!Stored.Rows.IsEmpty())
		{
			const auto& Seed = Stored.Rows[0][0];
			if (Seed.Type != EESQLType::Integer || Seed.IntegerValue < MIN_int32 || Seed.IntegerValue > MAX_int32 ||
				Stored.Rows[0][1].Type != EESQLType::Text)
				return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Invalid stored random decision."));
			if (!Stored.Rows[0][1].TextValue.Equals(Op.Digest, ESearchCase::CaseSensitive))
				return Conflict(TEXT("Random decision already recorded with different inputs."));
			Stored.Rows[0].SetNum(1);
			return Replay(MoveTemp(Stored));
		}
		auto Result = Metadata(Db, "INSERT INTO main.esql_decision(operation,occurrence,fingerprint,seed) VALUES(?,?,?,?)",
			{Op.Name, Op.Occurrence, Op.Digest, int64(Op.Seed)});
		if (Result.IsSuccess()) Result.Rows.Add({ FESQLValue::Integer(Op.Seed) });
		return Result;
	}

	FESQLResult ProcessEvent(sqlite3* Db, const FLedgerOp& Op, FApply Apply)
	{
		if (Op.Kind == EKind::Register)
		{
			// Ask SQLite for the actual key flags. DDL text can contain misleading comments.
			int Primary = 0, Increment = 0;
			const int Code = sqlite3_table_column_metadata(Db, "main", TCHAR_TO_UTF8(*Op.Table), "id",
				nullptr, nullptr, nullptr, &Primary, &Increment);
			if (Code != SQLITE_OK) return Execution::SqlError(Code);
			if (!Primary || !Increment) return Conflict(TEXT("Event tables require id INTEGER PRIMARY KEY AUTOINCREMENT."));
			return Metadata(Db, "INSERT INTO main.esql_cursor(log,reader,handled) SELECT ?1,?2,"
				"CASE WHEN ?3 THEN coalesce((SELECT seq FROM main.sqlite_sequence WHERE name=?1),0) ELSE 0 END "
				"ON CONFLICT(log,reader) DO NOTHING", {Op.Table, Op.Reader, int64(Op.bStartNow)});
		}

		// Confirm only the next contiguous page in the append-only stream. Stale requests cannot repeat their effect.
		const FString Update = FString::Printf(TEXT("UPDATE main.esql_cursor SET handled=?3 WHERE log=?1 AND reader=?2 ")
			TEXT("AND ?3=(SELECT id FROM main.\"%s\" WHERE id>esql_cursor.handled ORDER BY id LIMIT 1 OFFSET ?4)"), *Op.Table);
		FESQLResult Advance = Metadata(Db, TCHAR_TO_UTF8(*Update), {Op.Table, Op.Reader, Op.Event, int64(Op.PageCount - 1)});
		if (!Advance.IsSuccess()) return Advance;
		if (sqlite3_changes64(Db) != 1) return Conflict(TEXT("The reader or next event changed."));
		return Op.bCursorOnly ? Advance : Apply();
	}

	// Number zero survives pruning. Write its new floor and the new high-water mark in the same transaction.
	FESQLResult Retain(sqlite3* Db, const FESQLRequestId& Id, int64 Latest, int32 Keep)
	{
		if (Latest < 1) return {};
		const int64 Floor = FMath::Max<int64>(1, Latest - Keep + 1);
		FESQLResult Result = Metadata(Db,
			"INSERT INTO main.esql_request(epoch,player,number,last_seen,first_kept) VALUES(?1,?2,0,?3,?4) "
			"ON CONFLICT(epoch,player,number) DO UPDATE SET last_seen=excluded.last_seen,first_kept=max(first_kept,excluded.first_kept)",
			{Id.Epoch, Id.Player, Latest, Floor});
		if (!Result.IsSuccess()) return Result;
		return Metadata(Db, "DELETE FROM main.esql_request WHERE epoch=?1 AND player=?2 AND number>0 AND number<?3",
			{Id.Epoch, Id.Player, Floor});
	}

	// The existing receipt text is unused on successful DML. Reuse it so older worlds and
	// their pruning rules need no migration. The digest binds the original output layout.
	constexpr int32 MaxReplyBytes = 44 * 1024;

	bool StoreRows(const FESQLResult& Reply, FString& Encoded)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes, true);
		int32 Count = Reply.Rows.Num();
		Writer << Count;
		for (const auto& Row : Reply.Rows)
		{
			for (const auto& Value : Row)
			{
				uint8 Tag = static_cast<uint8>(Value.Type);
				Writer << Tag;
				switch (Value.Type)
				{
				case EESQLType::Integer: { int64 N = Value.IntegerValue; Writer << N; break; }
				case EESQLType::Real: { double N = Value.RealValue; Writer << N; break; }
				case EESQLType::Text:
				{
					if (Value.TextValue.Len() > MaxReplyBytes) return false;
					const FTCHARToUTF8 Utf8(*Value.TextValue);
					int32 Size = Utf8.Length();
					if (Size > MaxReplyBytes) return false;
					Writer << Size;
					if (Size) Writer.Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Size);
					break;
				}
				case EESQLType::Blob:
				{
					int32 Size = Value.BlobValue.Num();
					if (Size > MaxReplyBytes) return false;
					Writer << Size;
					if (Size) Writer.Serialize(const_cast<uint8*>(Value.BlobValue.GetData()), Size);
					break;
				}
				case EESQLType::Null: break;
				default: return false;
				}
				if (Writer.IsError() || Bytes.Num() > MaxReplyBytes) return false;
			}
		}
		Encoded = TEXT("rows1.") + FBase64::Encode(Bytes);
		return true;
	}

	bool LoadRows(const FContract& Contract, FESQLResult& Reply)
	{
		TArray<uint8> Bytes;
		if (!Reply.Message.StartsWith(TEXT("rows1."), ESearchCase::CaseSensitive) ||
			!FBase64::Decode(Reply.Message.Mid(6), Bytes) || Bytes.Num() > MaxReplyBytes) return false;
		FMemoryReader Reader(Bytes, true);
		int32 Count = 0;
		Reader << Count;
		if (Reader.IsError() || Count < Contract.MinRows || Count > Contract.MaxRows ||
			int64(Count) * Contract.Columns.Num() > Bytes.Num()) return false;
		for (const auto& Field : Contract.Columns)
		{
			Reply.Columns.Add(Field.Name);
			Reply.PinIds.Add(Field.PinId);
		}
		for (int32 I = 0; I < Count; ++I)
		{
			auto& Row = Reply.Rows.AddDefaulted_GetRef();
			for (const auto& Field : Contract.Columns)
			{
				auto& Value = Row.AddDefaulted_GetRef();
				uint8 Tag = 0;
				Reader << Tag;
				Value.Type = static_cast<EESQLType>(Tag);
				switch (Value.Type)
				{
				case EESQLType::Integer: Reader << Value.IntegerValue; break;
				case EESQLType::Real: Reader << Value.RealValue; break;
				case EESQLType::Text:
				case EESQLType::Blob:
				{
					int32 Size = 0;
					Reader << Size;
					if (Reader.IsError() || Size < 0 || Size > Reader.TotalSize() - Reader.Tell()) return false;
					if (Size)
					{
						const auto* Start = Bytes.GetData() + Reader.Tell();
						if (Value.Type == EESQLType::Text)
						{
							const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Start), Size);
							Value.TextValue = FString(Text.Length(), Text.Get());
						}
						else Value.BlobValue.Append(Start, Size);
						Reader.Seek(Reader.Tell() + Size);
					}
					break;
				}
				case EESQLType::Null: break;
				default: return false;
				}
				if (Reader.IsError() || !Field.Accepts(Value)) return false;
			}
		}
		Reply.Message.Reset();
		return Reader.AtEnd() && !Reader.IsError();
	}

	FESQLResult Request(sqlite3* Db, const FLedgerOp& Op, FApply Apply)
	{
		const auto& Id = Op.Request;
		auto Bounds = Metadata(Db,
			"SELECT m.epoch,coalesce(r.first_kept,1),coalesce(r.last_seen,0) FROM main.esql_meta AS m "
			"LEFT JOIN main.esql_request AS r ON r.epoch=m.epoch AND r.player=?1 AND r.number=0 "
			"WHERE m.id=1 AND m.world_id=?2", {Id.Player, Id.World});
		if (!Bounds.IsSuccess()) return Bounds;
		if (Bounds.Rows.IsEmpty()) return Conflict(TEXT("Request addressed to a different world."));
		const auto& Scope = Bounds.Rows[0];
		if (Scope[0].IntegerValue != Id.Epoch || (Op.Kind == EKind::Submit && Id.Number < Scope[1].IntegerValue))
			return Replay(FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Request predates the active retry window.")));
		const int64 Latest = Scope[2].IntegerValue;
		if (Op.Kind == EKind::Prune) return Retain(Db, Id, Latest, Op.Keep);
		if (Id.Number <= Latest)
		{
			auto Stored = Metadata(Db,
				"SELECT name,version,digest,status,reason,code,affected,steps FROM main.esql_request WHERE epoch=?1 AND player=?2 AND number=?3",
				{Id.Epoch, Id.Player, Id.Number});
			if (!Stored.IsSuccess()) return Stored;
			if (Stored.Rows.IsEmpty()) return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Missing unpruned receipt."));
			const auto& Row = Stored.Rows[0];
			if (!Row[0].TextValue.Equals(Op.Name) || Row[1].IntegerValue != Op.Version || !Row[2].TextValue.Equals(Op.Digest))
				return Conflict(TEXT("Request number already used with different inputs."));
			FESQLResult Reply;
			Reply.Status = static_cast<EESQLStatus>(Row[3].IntegerValue);
			Reply.Message = Row[4].TextValue;
			Reply.SQLiteCode = static_cast<int32>(Row[5].IntegerValue);
			Reply.Changes = Row[6].IntegerValue;
			Reply.Steps = Row[7].IntegerValue;
			if (Reply.IsSuccess() && Op.Returning && !LoadRows(*Op.Returning, Reply))
				return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Malformed typed receipt."));
			return Replay(MoveTemp(Reply));
		}
		if (Id.Number != Latest + 1) return Conflict(TEXT("Expected the next request number."));

		const int Code = sqlite3_exec(Db, "SAVEPOINT esql_effect", nullptr, nullptr, nullptr);
		if (Code != SQLITE_OK) return Execution::SqlError(Code);
		auto Reply = Apply();
		if (sqlite3_get_autocommit(Db)) return Reply;
		if (!Reply.IsSuccess())
		{
			if (Reply.Status != EESQLStatus::Refused && Reply.Status != EESQLStatus::Constraint) return Reply;
			const int Undo = sqlite3_exec(Db, "ROLLBACK TO esql_effect", nullptr, nullptr, nullptr);
			if (Undo != SQLITE_OK) return Execution::SqlError(Undo);
		}
		const int Release = sqlite3_exec(Db, "RELEASE esql_effect", nullptr, nullptr, nullptr);
		if (Release != SQLITE_OK) return Execution::SqlError(Release);
		FString Payload = Reply.Message;
		if (Reply.IsSuccess() && Op.Returning && !StoreRows(Reply, Payload))
			return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("Typed receipt exceeds 44 KiB. Return fewer fields or rows."));
		auto Recorded = Metadata(Db,
			"INSERT INTO main.esql_request(epoch,player,number,name,version,digest,status,reason,code,affected,steps) "
			"VALUES(?,?,?,?,?,?,?,?,?,?,?)", {Id.Epoch, Id.Player, Id.Number, Op.Name, Op.Version, Op.Digest,
				static_cast<int64>(Reply.Status), Payload, Reply.SQLiteCode, Reply.Changes, Reply.Steps});
		if (!Recorded.IsSuccess()) return Recorded;
		auto Pruned = Retain(Db, Id, Id.Number, 128);
		if (!Pruned.IsSuccess()) return Pruned;
		Reply.bReceiptStored = true;
		return Reply;
	}

	FESQLResult Transfer(sqlite3* Db, const FLedgerOp& Op, FApply Apply)
	{
		const auto& M = Op.Move;
		const bool bDestination = Op.Kind == EKind::Credit;
		auto Here = Metadata(Db, "SELECT 1 FROM main.esql_meta WHERE id=1 AND world_id=?", {bDestination ? M.Destination : M.Origin});
		if (!Here.IsSuccess()) return Here;
		if (Here.Rows.IsEmpty()) return Conflict(TEXT("Incorrect transfer endpoint."));
		auto Current = Metadata(Db, "SELECT destination,account,amount,phase FROM main.esql_transfer WHERE origin=? AND move_id=?",
			{M.Origin, M.Id});
		if (!Current.IsSuccess()) return Current;
		if (!Current.Rows.IsEmpty())
		{
			const auto& Row = Current.Rows[0];
			if (!Row[0].TextValue.Equals(M.Destination) || !Row[1].TextValue.Equals(M.Account) || Row[2].IntegerValue != M.Amount
				|| (Row[3].IntegerValue == 1) != bDestination)
				return Conflict(TEXT("Transfer ID reused with different inputs."));
			if (Op.Kind != EKind::Settle || Row[3].IntegerValue == 2) return Replay();
			return Metadata(Db, "UPDATE main.esql_transfer SET phase=2 WHERE origin=? AND move_id=? AND phase=0", {M.Origin, M.Id});
		}
		if (Op.Kind == EKind::Settle) return Conflict(TEXT("No matching debit."));
		FESQLResult Applied = Apply();
		if (!Applied.IsSuccess()) return Applied;
		auto Mark = Metadata(Db, "INSERT INTO main.esql_transfer(origin,move_id,destination,account,amount,phase) VALUES(?,?,?,?,?,?)",
			{M.Origin, M.Id, M.Destination, M.Account, M.Amount, int64(bDestination)});
		return Mark.IsSuccess() ? Applied : Mark;
	}
}

FESQLResult Run(sqlite3* Db, const FLedgerOp& Op, bool bDurable, FApply Apply)
{
	switch (Op.Kind)
	{
	case EKind::Decision:
		if (!bDurable) return Conflict(TEXT("Random decisions require durable sessions."));
		return Decide(Db, Op);
	case EKind::Register:
	case EKind::Consume:
		return ProcessEvent(Db, Op, Apply);
	case EKind::Prune:
	case EKind::Submit:
		return Request(Db, Op, Apply);
	default:
		if (!bDurable) return Conflict(TEXT("Transfers require durable sessions."));
		return Transfer(Db, Op, Apply);
	}
}
}
