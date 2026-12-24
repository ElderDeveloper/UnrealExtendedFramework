// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLExpedition.h"

namespace
{
	FESQLKey PilotKey(const FString& Mission)
	{
		return FESQLKey({FESQLValue::Text(TEXT("ada")), FESQLValue::Text(Mission)});
	}
}

void AESQLExpedition::StartLive()
{
	Expected.Add({TEXT("beacon"), {}, 0});
	Expected.Add({TEXT("relay"), {}, 0});
	const TWeakObjectPtr<AESQLExpedition> Weak(this);
	const auto Table = Session->WatchTable(TEXT("progress"), [Weak](int64 Revision, TConstArrayView<FESQLDelta> Batch)
	{
		if (!Weak.IsValid() || Weak->bDone) return;
		if (Batch.Num() != 1 || !Batch[0].Mask || Revision != Weak->Session->GetRevision() || !Weak->CheckLists())
			return Weak->Finish(TEXT("Watcher saw incomplete publication"));
		++Weak->TableCalls;
	});
	const auto Row = Session->WatchRow(TEXT("progress"), PilotKey(TEXT("beacon")),
		[Weak](int64, TConstArrayView<FESQLDelta> Batch)
	{
		if (!Weak.IsValid() || Weak->bDone) return;
		if (Batch.Num() != 1 || !(FESQLKey(Batch[0].Key) == PilotKey(TEXT("beacon"))))
			return Weak->Finish(TEXT("Row watcher received wrong key"));
		++Weak->RowCalls;
	});
	const auto List = Session->WatchList(TEXT("progress"), TEXT("lane"), FESQLValue::Text(TEXT("active")),
		[Weak](int64, TConstArrayView<FESQLDelta> Batch)
	{
		if (!Weak.IsValid() || Weak->bDone) return;
		if (Batch.Num() != 1) return Weak->Finish(TEXT("Unexpected list batch"));
		const auto& Delta = Batch[0];
		if ((!Delta.Before.IsEmpty() && Delta.Before[2].TextValue != TEXT("active")) ||
			(!Delta.After.IsEmpty() && Delta.After[2].TextValue != TEXT("active")))
			return Weak->Finish(TEXT("List membership was not projected"));
		++Weak->ListCalls;
	});
	if (!Table || !Row || !List) return Finish(TEXT("Watcher registration failed"));
	ReadLive();
}

bool AESQLExpedition::CheckLists() const
{
	for (const TCHAR* Lane : {TEXT("active"), TEXT("done")})
	{
		TArray<FESQLKey> Keys, Wanted;
		for (const auto& Row : Expected) if (Row.Lane == Lane) Wanted.Add(PilotKey(Row.Mission));
		if (!Session->ListKeys(TEXT("progress"), TEXT("lane"), FESQLValue::Text(Lane), Keys) || Keys != Wanted) return false;
	}
	return true;
}

void AESQLExpedition::ReadLive()
{
	Session->ReadNamed(TEXT("mission_progress"), UESQLRead::BindInteger(TEXT("minimum"), 0),
		[Weak = TWeakObjectPtr<AESQLExpedition>(this)](FESQLResult Result)
	{
		if (!Weak.IsValid() || Weak->bDone) return;
		if (!Result.IsSuccess() || Result.Revision != Weak->Session->GetRevision() || Result.Rows.Num() != 2 ||
			Result.Steps <= 0 || Result.Steps > 1500 || Result.PinIds.Num() != 3)
			return Weak->Finish(TEXT("Named query revision, budget or shape mismatch. ") + Result.Message);
		Weak->NativeRows = MoveTemp(Result.Rows);
		Weak->ListMissions(0, TEXT("mission_progress"));
	});
}

void AESQLExpedition::VerifyLive(const TArray<FESQLRecord>& Rows)
{
	if (Rows.Num() != Expected.Num() || !CheckLists()) return Finish(TEXT("Row count or list membership mismatch"));
	for (int32 I = 0; I < Rows.Num(); ++I)
	{
		const auto& Truth = Expected[I];
		const auto& SQL = NativeRows[I];
		FESQLValue ById;
		if (SQL.Num() != 3 || SQL != Rows[I].Values || !UESQLRead::ReadField(Rows[I], TEXT("score_03"), ById) ||
			!(ById == SQL[2]) || !(SQL[0] == FESQLValue::Text(Truth.Mission)))
			return Finish(TEXT("Ordered Blueprint and C++ outputs differ"));
		const auto* Mission = Session->FindRow(TEXT("mission"), FESQLKey({SQL[0]}));
		if (!Mission || !((*Mission)[0] == SQL[0])) return Finish(TEXT("Catalog key mismatch"));
		FESQLRecord Local;
		int64 Revision = -1;
		const bool bFound = UESQLRead::FindResident(this, TEXT("expedition"), TEXT("progress"), PilotKey(Truth.Mission), Local, Revision);
		if (Revision != Session->GetRevision() || bFound == Truth.Lane.IsEmpty())
			return Finish(TEXT("Resident row at wrong revision"));
		if (!bFound)
		{
			if (SQL[1].Type != EESQLType::Null || SQL[2].Type != EESQLType::Null)
				return Finish(TEXT("Missing LEFT JOIN match did not produce NULL"));
			Nulls += 2;
		}
		else if (Local.Values.Num() != 4 || !(Local.Values[2] == SQL[1]) || !(Local.Values[3] == SQL[2]) ||
			!(SQL[1] == FESQLValue::Text(Truth.Lane)) || !(SQL[2] == FESQLValue::Integer(Truth.Score)))
			return Finish(TEXT("Resident, SQL and independent expected values differ"));
	}
	++PassedReads;
	if (Attempt == 24)
	{
		if (Nulls < 6 || !TableCalls || !ListCalls || !RowCalls || Refused != 3) return Finish(TEXT("Incomplete seeded coverage"));
		return Finish();
	}
	WriteLive();
}

void AESQLExpedition::WriteLive()
{
	++Attempt;
	const int32 Which = Attempt < 3 ? Attempt - 1 : Sequence.RandRange(0, 1);
	auto& State = Expected[Which];
	const bool bRejected = Attempt % 7 == 0;
	const bool bSame = !bRejected && Attempt % 5 == 0;
	const FString Lane = bSame ? State.Lane : (Sequence.RandRange(0, 1) ? TEXT("active") : TEXT("done"));
	const int64 Score = bRejected ? -1 : bSame ? State.Score : Attempt;
	if (!bRejected && !bSame)
	{
		++ExpectedTable;
		if (Which == 0) ++ExpectedRow;
		if (State.Lane == TEXT("active") || Lane == TEXT("active")) ++ExpectedList;
		State.Lane = Lane;
		State.Score = Score;
	}
	const int64 Prior = Session->GetRevision();
	Session->WriteNamed(TEXT("set_progress"), {
		{TEXT("pilot"), FESQLValue::Text(TEXT("ada"))}, {TEXT("mission"), FESQLValue::Text(State.Mission)},
		{TEXT("lane"), FESQLValue::Text(Lane)}, {TEXT("score"), FESQLValue::Integer(Score)}},
		[Weak = TWeakObjectPtr<AESQLExpedition>(this), bRejected, Prior](FESQLResult Result)
	{
		if (!Weak.IsValid() || Weak->bDone) return;
		if (Result.Status != (bRejected ? EESQLStatus::Constraint : EESQLStatus::Completed) ||
			Result.Revision != Prior + (bRejected ? 0 : 1) || Result.Revision != Weak->Session->GetRevision())
			return Weak->Finish(TEXT("Unexpected command outcome. ") + Result.Message);
		if (bRejected) ++Weak->Refused;
		if (Weak->TableCalls != Weak->ExpectedTable || Weak->RowCalls != Weak->ExpectedRow ||
			Weak->ListCalls != Weak->ExpectedList || !Weak->CheckLists())
			return Weak->Finish(TEXT("Watcher counts or order differ at completion"));
		Weak->ReadLive();
	});
}
