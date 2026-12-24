// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPIE.h"

#if WITH_EDITOR

#include "ESQLConnection.h"
#include "ESQLExecution.h"
#include "IncludeSQLite.h"

namespace ESQL::Comparison
{
	/** Closes its statement at the end. */
	struct FCursor
	{
		sqlite3_stmt* Statement = nullptr;
		int32 Width = 0;
		TArray<FESQLValue> Row;
		FESQLResult Error;

		~FCursor() { sqlite3_finalize(Statement); }

		bool Open(sqlite3* Db, const FString& Sql)
		{
			const int Code = sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Statement, nullptr);
			if (Code != SQLITE_OK) Error = Execution::SqlError(Code);
			return Code == SQLITE_OK;
		}

		/** False at the end and after an error. */
		bool Next()
		{
			Row.Reset();
			const int Code = Statement ? sqlite3_step(Statement) : SQLITE_MISUSE;
			if (Code == SQLITE_ROW)
			{
				// The copy is private, so only the size of one row counts.
				int64 Room = MAX_int32;
				Error = Execution::ExtractRow(Statement, MAX_int32, Room, Row);
				return Error.IsSuccess();
			}
			if (Code != SQLITE_DONE) Error = Execution::SqlError(Code);
			return false;
		}
	};

	static FString Quote(const FString& Name) { return TEXT("\"") + Name.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\""); }

	/** SQLite's order: NULL, numbers by value, text and blobs by bytes. */
	static int32 Order(const FESQLValue& A, const FESQLValue& B)
	{
		const auto Rank = [](EESQLType Type) { return Type == EESQLType::Null ? 0 : Type == EESQLType::Integer || Type == EESQLType::Real ? 1 : Type == EESQLType::Text ? 2 : 3; };
		if (const int32 Way = Rank(A.Type) - Rank(B.Type)) return Way;
		const auto Bytes = [](const uint8* Left, int32 LeftSize, const uint8* Right, int32 RightSize)
		{
			const int32 Way = FMemory::Memcmp(Left, Right, FMath::Min(LeftSize, RightSize));
			return Way ? Way : LeftSize - RightSize;
		};
		if (Rank(A.Type) == 1)
		{
			if (A.Type == EESQLType::Integer && B.Type == EESQLType::Integer) return A.IntegerValue < B.IntegerValue ? -1 : A.IntegerValue > B.IntegerValue;
			const double Left = A.Type == EESQLType::Real ? A.RealValue : double(A.IntegerValue), Right = B.Type == EESQLType::Real ? B.RealValue : double(B.IntegerValue);
			return Left < Right ? -1 : Left > Right;
		}
		if (A.Type == EESQLType::Text)
		{
			const FTCHARToUTF8 Left(*A.TextValue), Right(*B.TextValue);
			return Bytes(reinterpret_cast<const uint8*>(Left.Get()), Left.Length(), reinterpret_cast<const uint8*>(Right.Get()), Right.Length());
		}
		return A.Type == EESQLType::Blob ? Bytes(A.BlobValue.GetData(), A.BlobValue.Num(), B.BlobValue.GetData(), B.BlobValue.Num()) : 0;
	}

	static const FESQLInspectedTable* Find(const TArray<FESQLInspectedTable>& Tables, const FString& Name)
	{
		return Tables.FindByPredicate([&Name](const auto& Table) { return Table.Name.Equals(Name, ESearchCase::CaseSensitive); });
	}
}

FESQLResult FESQLInspection::Tables(TArray<FESQLInspectedTable>& Out) const
{
	using namespace ESQL::Comparison;
	check(IsInGameThread());
	Out.Reset();
	FCursor Names;
	if (!Names.Open(Copy->Get(), TEXT("SELECT schema,name FROM pragma_table_list WHERE type='table' AND schema IN ('main','catalog') ")
		TEXT("AND name NOT GLOB 'sqlite_*' AND name NOT GLOB 'esql_*' ORDER BY name COLLATE BINARY,schema DESC"))) return Names.Error;
	while (Names.Next())
	{
		auto& Table = Out.AddDefaulted_GetRef();
		Table.Database = Names.Row[0].TextValue;
		Table.Name = Names.Row[1].TextValue;
		FCursor Fields, Count;
		if (!Fields.Open(Copy->Get(), FString::Printf(TEXT("SELECT name,pk FROM pragma_table_info('%s','%s') ORDER BY cid"), *Table.Name.Replace(TEXT("'"), TEXT("''")), *Table.Database))) return Fields.Error;
		TMap<int64, FString> Keys;
		while (Fields.Next())
		{
			Table.Columns.Add(Fields.Row[0].TextValue);
			if (Fields.Row[1].IntegerValue) Keys.Add(Fields.Row[1].IntegerValue, Fields.Row[0].TextValue);
		}
		Keys.KeySort(TLess<int64>());
		Keys.GenerateValueArray(Table.Keys);
		if (!Fields.Error.IsSuccess()) return Fields.Error;
		if (!Count.Open(Copy->Get(), TEXT("SELECT count(*) FROM ") + Table.Database + TEXT(".") + Quote(Table.Name)) || !Count.Next()) return Count.Error;
		Table.Rows = Count.Row[0].IntegerValue;
	}
	return Names.Error;
}

FESQLResult FESQLInspection::Compare(const FESQLInspection& A, const FESQLInspection& B, const FString& Name,
	int64 Offset, int32 Limit, FESQLTableDifference& Out)
{
	using namespace ESQL::Comparison;
	Out = {};
	Out.Name = Name;
	TArray<FESQLInspectedTable> Known[2];
	for (int32 I = 0; I < 2; ++I)
		if (auto Result = (I ? B : A).Tables(Known[I]); !Result.IsSuccess()) return Result;
	const auto *Left = Find(Known[0], Name), *Right = Find(Known[1], Name);
	if (!Left && !Right) return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Neither side has the table ") + Name + TEXT("."));
	if (Left) Out.RowsA = Left->Rows;
	if (Right) Out.RowsB = Right->Rows;
	const auto& First = Left ? *Left : *Right;
	const auto& Second = Right ? *Right : *Left;
	for (const FString& Column : First.Columns)
		if (Second.Columns.Contains(Column)) Out.Columns.Add(Column);
		else Out.OnlyA.Add(Column);
	for (const FString& Column : Second.Columns)
		if (!First.Columns.Contains(Column)) Out.OnlyB.Add(Column);
	if (First.Keys == Second.Keys) Out.Keys = First.Keys;
	if (Out.Columns.IsEmpty()) return {};

	// Both sides in the order of the key. Then one pass finds every difference.
	const auto& Keys = Out.Keys.IsEmpty() ? Out.Columns : Out.Keys;
	TArray<int32> Places;
	TArray<FString> Fields, Sort;
	for (const FString& Column : Out.Columns) Fields.Add(Quote(Column));
	for (const FString& Key : Keys)
	{
		Places.Add(Out.Columns.IndexOfByKey(Key));
		Sort.Add(Quote(Key) + TEXT(" COLLATE BINARY"));
	}
	const auto Open = [&](FCursor& Cursor, const FESQLInspection& Side, const FESQLInspectedTable* Table)
	{
		return !Table || Cursor.Open(Side.Copy->Get(), TEXT("SELECT ") + FString::Join(Fields, TEXT(",")) + TEXT(" FROM ") + Table->Database + TEXT(".") + Quote(Name) + TEXT(" ORDER BY ") + FString::Join(Sort, TEXT(",")));
	};
	FCursor Old, New;
	if (!Open(Old, A, Left)) return Old.Error;
	if (!Open(New, B, Right)) return New.Error;
	bool bOld = Left && Old.Next(), bNew = Right && New.Next();
	const auto Add = [&](EESQLRowChange Kind)
	{
		const int64 At = Out.Total();
		(Kind == EESQLRowChange::Added ? Out.Added : Kind == EESQLRowChange::Removed ? Out.Removed : Out.Changed)++;
		if (At < Offset || Out.Rows.Num() >= Limit) return;
		auto& Row = Out.Rows.AddDefaulted_GetRef();
		Row.Kind = Kind;
		if (Kind != EESQLRowChange::Added) Row.Before = Old.Row;
		if (Kind != EESQLRowChange::Removed) Row.After = New.Row;
	};
	while (bOld || bNew)
	{
		int32 Way = !bNew ? -1 : !bOld ? 1 : 0;
		for (int32 I = 0; !Way && bOld && bNew && I < Places.Num(); ++I) Way = Order(Old.Row[Places[I]], New.Row[Places[I]]);
		if (Way < 0) Add(EESQLRowChange::Removed);
		else if (Way > 0) Add(EESQLRowChange::Added);
		else if (Old.Row != New.Row) Add(EESQLRowChange::Changed);
		if (Way <= 0) bOld = Old.Next();
		if (Way >= 0) bNew = New.Next();
	}
	return !Old.Error.IsSuccess() ? Old.Error : New.Error;
}

#endif
