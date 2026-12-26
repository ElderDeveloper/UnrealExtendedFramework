// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLLedger.h"

#include "ESQLFormat.h"
#include "ESQLContract.h"
#include "ESQLLedgerInternal.h"
#include "Hash/Blake3.h"
#include "IncludeSQLite.h"
#include "Serialization/MemoryWriter.h"

namespace ESQL::Ledger
{
	using FCallback = FESQLSession::FCallback;
	using FSession = FESQLLedger::FSession;
	using EKind = FLedgerOp::EKind;

	static bool Valid(const FString& Value)
	{
		return !Value.IsEmpty() && Value.Len() <= 256 && Value.Len() == FCString::Strlen(*Value);
	}

	static int64 Fail(FCallback& Reply, EESQLStatus Status = EESQLStatus::InvalidArgument)
	{
		if (Reply) Reply(FESQLResult::Error(Status, TEXT("Invalid or conflicting ledger request.")));
		return 0;
	}

	static bool Stream(const FString& Table)
	{
		return Format::ValidName(Table) && !Table.StartsWith(TEXT("esql_")) && !Table.StartsWith(TEXT("sqlite_"));
	}

	static void WriteValue(FMemoryWriter& Writer, FESQLValue Value)
	{
		uint8 Tag = static_cast<uint8>(Value.Type);
		Writer << Tag;
		switch (Value.Type)
		{
		case EESQLType::Integer: Writer << Value.IntegerValue; break;
		case EESQLType::Real: Writer << Value.RealValue; break;
		case EESQLType::Text: Writer << Value.TextValue; break;
		case EESQLType::Blob: Writer << Value.BlobValue; break;
		default: break;
		}
	}

	// Use a fixed field order, length-delimited strings, explicit storage tags and sorted parameter names.
	static FString Fingerprint(FString& Name, int32 Version, FESQLCommand& Body)
	{
		TArray<uint8> Data;
		FMemoryWriter Writer(Data, true);
		Writer << Name << Version;
		const bool bTyped = Body.Statements.ContainsByPredicate([](const auto& S){ return S.Guard || S.Returning; });
		if (bTyped)
		{
			int32 Marker = -1, Length = Body.Statements.Num();
			Writer << Marker << Length << Body.MaxSteps;
		}
		for (FESQLStatement& Statement : Body.Statements)
		{
			if (bTyped)
			{
				uint8 Mode = Statement.Guard ? 1 : Statement.Returning ? 2 : 0;
				Writer << Mode << Statement.BeginCommandBudget;
				if (Statement.Guard)
				{
					uint8 Test = static_cast<uint8>(Statement.Guard->Requirement);
					Writer << Test;
					WriteValue(Writer, Statement.Guard->Expected);
				}
				if (const auto Contract = Statement.Guard ? Statement.Guard->Read : Statement.Returning)
				{
					FString Id = Contract->Id;
					int32 Min = Contract->MinRows, Max = Contract->MaxRows, Size = Contract->Columns.Num();
					Writer << Id << Min << Max << Size;
					for (auto Field : Contract->Columns)
						Writer << Field.Name << Field.PinId << Field.Type << Field.bNullable << Field.MaxBytes;
				}
			}
			// Preserve existing exact-count request fingerprints. Negative values below -1 were invalid.
			int64 Encoded = Statement.bAtLeast ? (-2 - FMath::Clamp<int64>(Statement.ExpectedChanges, 0, MAX_int64 - 1)) : Statement.ExpectedChanges;
			Writer << Statement.Sql << Encoded << Statement.RefusalReason;
			TArray<FString> Keys;
			Statement.Parameters.GetKeys(Keys);
			Keys.Sort([](const FString& A, const FString& B){ return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
			int32 Count = Keys.Num();
			Writer << Count;
			for (FString& Key : Keys)
			{
				Writer << Key;
				WriteValue(Writer, Statement.Parameters.FindChecked(Key));
			}
		}
		return LexToString(FBlake3::HashBuffer(Data.GetData(), Data.Num()));
	}

	static FString Reservation(FESQLRequestId& Id)
	{
		TArray<uint8> Data;
		FMemoryWriter Writer(Data, true);
		Writer << Id.World << Id.Epoch << Id.Player << Id.Number;
		return LexToString(FBlake3::HashBuffer(Data.GetData(), Data.Num()));
	}
}

struct FESQLLedger::FPending
{
	struct FEntry
	{
		int64 Ticket;
		FString Digest;
		TArray<FCallback> Callers;
	};
	TMap<FString, FEntry> Entries;
};

FESQLLedger::FESQLLedger(FSession InSession) : Session(InSession), Pending(MakeShared<FPending>()) {}

int64 FESQLLedger::Submit(FESQLRequestId Request, FString Name, int32 Version, FESQLCommand Body, FCallback Reply)
{
	check(IsInGameThread());
	using namespace ESQL::Ledger;
	if (!Valid(Request.World) || !Valid(Request.Player) || Request.Epoch <= 0 || Request.Number <= 0 ||
		Request.Number == MAX_int64 || !ESQL::Format::ValidName(Name) || Version < 1 || Body.bPreview || Body.Ledger || Body.Statements.IsEmpty())
		return Fail(Reply);
	for (const auto& Step : Body.Statements)
		if (Step.RefusalReason.Len() > 4096 || Step.RefusalReason.Len() != FCString::Strlen(*Step.RefusalReason))
			return Fail(Reply);
	const FString Key = Reservation(Request);
	const FString Digest = Fingerprint(Name, Version, Body);
	if (auto* Existing = Pending->Entries.Find(Key))
	{
		if (Existing->Digest != Digest) return Fail(Reply, EESQLStatus::Refused);
		if (Existing->Callers.Num() >= 128) return Fail(Reply, EESQLStatus::Busy);
		Existing->Callers.Add(MoveTemp(Reply));
		return Existing->Ticket;
	}
	auto Op = MakeShared<ESQL::FLedgerOp>(EKind::Submit);
	Op->Name = MoveTemp(Name);
	Op->Version = Version;
	Op->Request = MoveTemp(Request);
	Op->Digest = Digest;
	Op->Returning = Body.Statements.Last().Returning;
	Body.Ledger = Op;
	auto Registry = Pending;
	auto& Entry = Registry->Entries.Add(Key);
	Entry.Digest = Digest;
	Entry.Callers.Add(MoveTemp(Reply));
	const int64 Ticket = Session->Write(MoveTemp(Body), [Registry, Key](FESQLResult Result)
	{
		auto Callers = MoveTemp(Registry->Entries.FindChecked(Key).Callers);
		Registry->Entries.Remove(Key);
		for (auto& Caller : Callers) if (Caller) Caller(Result);
	});
	// A synchronous queue refusal removes the entry and can invoke new requests.
	if (Ticket) Registry->Entries.FindChecked(Key).Ticket = Ticket;
	return Ticket;
}

void FESQLLedger::Prune(const FESQLRequestId& Scope, int32 Keep, FCallback Reply)
{
	using namespace ESQL::Ledger;
	if (Keep < 0 || Keep > 128 || !Valid(Scope.World) || !Valid(Scope.Player) || Scope.Epoch < 1)
	{
		Fail(Reply);
		return;
	}
	auto Op = MakeShared<ESQL::FLedgerOp>(EKind::Prune);
	Op->Request = Scope;
	Op->Keep = Keep;
	FESQLCommand Command;
	Command.Ledger = Op;
	Command.bFullSync = true;
	Session->Write(MoveTemp(Command), MoveTemp(Reply));
}

void FESQLLedger::RegisterReader(FString Table, FString Reader, bool bStartNow, FCallback Reply)
{
	using namespace ESQL::Ledger;
	if (!Stream(Table) || !ESQL::Format::ValidName(Reader)) { Fail(Reply); return; }
	auto Op = MakeShared<ESQL::FLedgerOp>(EKind::Register);
	Op->Table = MoveTemp(Table);
	Op->Reader = MoveTemp(Reader);
	Op->bStartNow = bStartNow;
	FESQLCommand Command;
	Command.Ledger = Op;
	Session->Write(MoveTemp(Command), MoveTemp(Reply));
}

void FESQLLedger::ReadNext(FString Table, FString Reader, FCallback Reply)
{
	ReadPage(MoveTemp(Table), MoveTemp(Reader), 1, MoveTemp(Reply));
}

void FESQLLedger::ReadPage(FString Table, FString Reader, int32 Limit, FCallback Reply)
{
	using namespace ESQL::Ledger;
	if (!Stream(Table) || !ESQL::Format::ValidName(Reader) || Limit < 1 || Limit > 128) { Fail(Reply); return; }
	FESQLStatement Query;
	Query.Sql = FString::Printf(TEXT("SELECT * FROM main.\"%s\" WHERE id>(SELECT handled FROM main.esql_cursor ")
		TEXT("WHERE log=:log AND reader=:reader) ORDER BY id LIMIT :count"), *Table);
	Query.Parameters.Add(TEXT("count"), FESQLValue::Integer(Limit));
	Query.Parameters.Add(TEXT("log"), FESQLValue::Text(MoveTemp(Table)));
	Query.Parameters.Add(TEXT("reader"), FESQLValue::Text(MoveTemp(Reader)));
	Session->Read(MoveTemp(Query), MoveTemp(Reply));
}

void FESQLLedger::Consume(FString Table, FString Reader, int64 EventId, FESQLCommand Effect, FCallback Reply)
{
	if (Effect.Statements.IsEmpty()) { ESQL::Ledger::Fail(Reply); return; }
	ConfirmPage(MoveTemp(Table), MoveTemp(Reader), EventId, 1, MoveTemp(Effect), MoveTemp(Reply));
}

void FESQLLedger::ConfirmPage(FString Table, FString Reader, int64 LastId, int32 Count, FESQLCommand Effect, FCallback Reply)
{
	using namespace ESQL::Ledger;
	if (!Stream(Table) || !ESQL::Format::ValidName(Reader) || LastId < 1 || Effect.Ledger || Count < 1 || Count > 128)
	{
		Fail(Reply);
		return;
	}
	auto Op = MakeShared<ESQL::FLedgerOp>(EKind::Consume);
	Op->Table = MoveTemp(Table);
	Op->Reader = MoveTemp(Reader);
	Op->Event = LastId;
	Op->PageCount = Count;
	Op->bCursorOnly = Effect.Statements.IsEmpty();
	Effect.Ledger = Op;
	Session->Write(MoveTemp(Effect), MoveTemp(Reply));
}

namespace ESQL::Ledger
{
	// A command has a step budget, and a log that waited for a slow reader does not fit in it. Remove the handled prefix in
	// slices, so other work passes between them. A slice grows until the session refuses one.
	struct FTrimJob : TSharedFromThis<FTrimJob>
	{
		TWeakPtr<FESQLSession> Session;
		FString Table;
		FCallback Reply;
		int64 Removed = 0;
		int32 Slice = 256;
		bool bGrow = true;

		void Finish(FESQLResult Result)
		{
			Result.Changes = Removed;
			const auto Complete = MoveTemp(Reply);
			if (Complete) Complete(MoveTemp(Result));
		}

		void Next()
		{
			const auto Active = Session.Pin();
			if (!Active) return Finish(FESQLResult::Error(EESQLStatus::Closed, TEXT("Session is closed.")));
			FESQLCommand Command;
			auto& Delete = Command.Statements.AddDefaulted_GetRef();
			Delete.Sql = FString::Printf(TEXT("DELETE FROM main.\"%s\" WHERE id<=(SELECT max(id) FROM (SELECT id FROM main.\"%s\" ")
				TEXT("WHERE id<=(SELECT min(handled) FROM main.esql_cursor WHERE log=:log) ORDER BY id LIMIT :slice))"), *Table, *Table);
			Delete.Parameters.Add(TEXT("log"), FESQLValue::Text(Table));
			Delete.Parameters.Add(TEXT("slice"), FESQLValue::Integer(Slice));
			Active->Write(MoveTemp(Command), [Self = AsShared()](FESQLResult Result)
			{
				if (Result.IsBudgetRefusal() && Self->Slice > 1)
				{
					Self->Slice /= 2;
					Self->bGrow = false;
					return Self->Next();
				}
				Self->Removed += Result.Changes;
				if (!Result.IsSuccess() || Result.Changes < Self->Slice) return Self->Finish(MoveTemp(Result));
				if (Self->bGrow && Self->Slice < 65536) Self->Slice *= 2;
				Self->Next();
			});
		}
	};
}

void FESQLLedger::Trim(FString Table, FCallback Reply)
{
	if (!ESQL::Ledger::Stream(Table)) { ESQL::Ledger::Fail(Reply); return; }
	auto Job = MakeShared<ESQL::Ledger::FTrimJob>();
	Job->Session = Session;
	Job->Table = MoveTemp(Table);
	Job->Reply = MoveTemp(Reply);
	Job->Next();
}

namespace ESQL::Ledger
{
	static bool ValidMove(const FESQLTransfer& M)
	{
		return Valid(M.Id) && Valid(M.Account) && Valid(M.Origin) && Valid(M.Destination) &&
			!M.Origin.Equals(M.Destination) && M.Amount > 0;
	}

	struct FTransferJob : TSharedFromThis<FTransferJob>
	{
		FTransferJob(FSession A, FSession B) : Source(A), Target(B) {}
		FSession Source, Target;
		FESQLTransfer Move;
		FESQLLedger::FAdjust Adjust;
		FCallback Reply;
		FESQLLedger::FObserver Observer;
		bool bRecovery = false;
		int64 Position = 0;
		FESQLResult Refusal;

		void Finish(FESQLResult Result)
		{
			auto Complete = MoveTemp(Reply);
			if (Complete) Complete(MoveTemp(Result));
		}

		void Next()
		{
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT origin,move_id,account,amount,rowid AS position FROM main.esql_transfer ")
				TEXT("WHERE phase=0 AND destination=:world AND rowid>:position");
			Query.Parameters.Add(TEXT("world"), FESQLValue::Text(Move.Destination));
			Query.Parameters.Add(TEXT("position"), FESQLValue::Integer(Position));
			if (!bRecovery)
			{
				Query.Sql += TEXT(" AND origin=:origin AND move_id=:move");
				Query.Parameters.Add(TEXT("origin"), FESQLValue::Text(Move.Origin));
				Query.Parameters.Add(TEXT("move"), FESQLValue::Text(Move.Id));
			}
			Query.Sql += TEXT(" ORDER BY rowid LIMIT 1");
			Source->Read(MoveTemp(Query), [Self = AsShared()](FESQLResult Result)
			{
				if (!Result.IsSuccess()) return Self->Finish(MoveTemp(Result));
				if (Result.Rows.IsEmpty()) return Self->Finish(Self->Refusal.IsSuccess() ? MoveTemp(Result) : MoveTemp(Self->Refusal));
				const auto& Row = Result.Rows[0];
				Self->Move.Origin = Row[0].TextValue;
				Self->Move.Id = Row[1].TextValue;
				Self->Move.Account = Row[2].TextValue;
				Self->Move.Amount = Row[3].IntegerValue;
				Self->Position = Row[4].IntegerValue;
				if (!ValidMove(Self->Move) || !Self->Move.Origin.Equals(Self->Source->GetWorldId()))
					return Self->Finish(FESQLResult::Error(EESQLStatus::Damaged, TEXT("Invalid pending transfer.")));
				Self->Write(EKind::Credit);
			});
		}

		void Write(EKind Kind)
		{
			const bool bCredit = Kind == EKind::Credit;
			FESQLCommand Command;
			if (Kind != EKind::Settle)
			{
				Command = Adjust(Move.Account, bCredit ? Move.Amount : -Move.Amount);
				if (Command.Ledger || Command.Statements.Num() != 1 || Command.Statements[0].bAtLeast || Command.Statements[0].ExpectedChanges != 1)
					return Finish(FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Supply one checked balance adjustment.")));
			}
			auto Op = MakeShared<FLedgerOp>(Kind);
			Op->Move = Move;
			Command.Ledger = Op;
			Command.bFullSync = true;
			(bCredit ? Target : Source)->Write(MoveTemp(Command), [Self = AsShared(), Kind](FESQLResult Result)
			{
				if (Self->bRecovery && Kind == EKind::Credit &&
					(Result.Status == EESQLStatus::Refused || Result.Status == EESQLStatus::Constraint))
				{
					// This account cannot receive money now. Its debit stays open, the accounts behind it are paid.
					if (Self->Refusal.IsSuccess()) Self->Refusal = MoveTemp(Result);
					return Self->Next();
				}
				if (!Result.IsSuccess()) return Self->Finish(MoveTemp(Result));
				if (Self->Observer)
					Self->Observer(Kind == EKind::Debit ? EESQLTransferPhase::Debited :
						Kind == EKind::Credit ? EESQLTransferPhase::Credited : EESQLTransferPhase::Settled);
				if (Kind == EKind::Debit) Self->Next();
				else if (Kind == EKind::Credit) Self->Write(EKind::Settle);
				else if (Self->bRecovery) Self->Next();
				else Self->Finish(MoveTemp(Result));
			});
		}
	};
}

void FESQLLedger::Transfer(FSession Destination, FESQLTransfer Move, FAdjust Adjust, FCallback Reply, FObserver Observer)
{
	using namespace ESQL::Ledger;
	if (!ValidMove(Move) || !Adjust || !Session->IsDurableAuthority() || !Destination->IsDurableAuthority() ||
		!Session->GetWorldId().Equals(Move.Origin) || !Destination->GetWorldId().Equals(Move.Destination))
	{
		Fail(Reply);
		return;
	}
	auto Job = MakeShared<FTransferJob>(Session, Destination);
	Job->Move = MoveTemp(Move);
	Job->Adjust = MoveTemp(Adjust);
	Job->Reply = MoveTemp(Reply);
	Job->Observer = MoveTemp(Observer);
	Job->Write(EKind::Debit);
}

void FESQLLedger::RecoverTransfers(FSession Destination, FString DestinationId, FAdjust Adjust, FCallback Reply)
{
	using namespace ESQL::Ledger;
	if (!Valid(DestinationId) || !Adjust || !Session->IsDurableAuthority() || !Destination->IsDurableAuthority() ||
		Session->GetWorldId().Equals(DestinationId) || !Destination->GetWorldId().Equals(DestinationId))
	{
		Fail(Reply);
		return;
	}
	auto Job = MakeShared<FTransferJob>(Session, Destination);
	Job->Move.Destination = MoveTemp(DestinationId);
	Job->Adjust = MoveTemp(Adjust);
	Job->Reply = MoveTemp(Reply);
	Job->bRecovery = true;
	Job->Next();
}
