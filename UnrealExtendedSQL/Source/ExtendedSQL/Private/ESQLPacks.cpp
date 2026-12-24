// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPacks.h"

#include "ESQLConnection.h"
#include "ESQLExecution.h"
#include "ESQLFileLayer.h"
#include "ESQLFormat.h"
#include "ESQLWorldInternal.h"
#include "IncludeSQLite.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/BufferArchive.h"

namespace ESQL::Packs
{
	using namespace World;

	// Serialize only the active storage value. Unreal map iteration order is not a wire format.
	struct FDigest
	{
		FBufferArchive Bytes;

		void Add(FString Text) { Bytes << Text; }
		void Add(int32 Number) { Bytes << Number; }
		void Add(const FESQLValue& Value)
		{
			Add(static_cast<int32>(Value.Type));
			switch (Value.Type)
			{
			case EESQLType::Integer:
				Add(LexToString(Value.IntegerValue));
				break;
			case EESQLType::Real:
			{
				double Number = Value.RealValue;
				Bytes << Number;
				break;
			}
			case EESQLType::Text:
				Add(Value.TextValue);
				break;
			case EESQLType::Blob:
				Add(Value.BlobValue.Num());
				if (!Value.BlobValue.IsEmpty())
					Bytes.Serialize(const_cast<uint8*>(Value.BlobValue.GetData()), Value.BlobValue.Num());
				break;
			default:
				break;
			}
		}

		FString Finish() const { return World::Fingerprint(Bytes.GetData(), Bytes.Num()); }
	};

	FString ContentDigest(const FESQLPack& Pack)
	{
		FDigest Digest;
		Digest.Add(Pack.Id);
		Digest.Add(Pack.Version);
		Digest.Add(Pack.Format);
		Digest.Add(Pack.Order);
		Digest.Add(Pack.Needs.Num());
		for (const auto& Need : Pack.Needs)
		{
			Digest.Add(Need.Id);
			Digest.Add(Need.Min);
			Digest.Add(Need.Max);
		}
		Digest.Add(Pack.Changes.Num());
		for (const auto& Edit : Pack.Changes)
		{
			Digest.Add(Edit.Table);
			Digest.Add(static_cast<int32>(Edit.Edit));
			Digest.Add(Edit.Key.Num());
			for (const auto& Value : Edit.Key) Digest.Add(Value);
			TArray<FString> Fields;
			Edit.Fields.GetKeys(Fields);
			Fields.Sort();
			Digest.Add(Fields.Num());
			for (const FString& FieldName : Fields)
			{
				Digest.Add(FieldName);
				Digest.Add(Edit.Fields[FieldName]);
			}
		}
		Digest.Add(Pack.Renames.Num());
		for (const auto& Entry : Pack.Renames)
		{
			Digest.Add(Entry.CatalogTable);
			Digest.Add(Entry.OldId);
			Digest.Add(Entry.NewId);
		}
		return Digest.Finish();
	}

	bool Query(sqlite3* Db, const FString& Sql, TFunctionRef<bool(sqlite3_stmt*)> Inspect)
	{
		sqlite3_stmt* Stmt = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Stmt); };
		if (sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr) != SQLITE_OK || !Stmt) return false;
		int Code;
		while ((Code = sqlite3_step(Stmt)) == SQLITE_ROW)
			if (!Inspect(Stmt)) return false;
		return Code == SQLITE_DONE;
	}

	bool Execute(sqlite3* Db, const FESQLStatement& Request)
	{
		sqlite3_stmt* Stmt = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Stmt); };
		return sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Request.Sql), -1, &Stmt, nullptr) == SQLITE_OK && Stmt &&
			Execution::Bind(Stmt, Request, FESQLLimits{}).IsSuccess() && sqlite3_step(Stmt) == SQLITE_DONE;
	}

	bool Consistent(sqlite3* Db)
	{
		return Query(Db, TEXT("PRAGMA foreign_key_check"), [](sqlite3_stmt*) { return false; }) &&
			Query(Db, TEXT("PRAGMA quick_check(1)"), [](sqlite3_stmt* Row) { return Field(Row, 0).Equals(TEXT("ok")); });
	}

	struct FTable
	{
		TArray<FString> Keys;
		TSet<FString> Columns, Required;
		TMap<FString, FString> References;

		bool Read(sqlite3* Db, const FString& Name)
		{
			if (!Format::ValidName(Name) || Name.StartsWith(TEXT("esql_")) || Name.StartsWith(TEXT("sqlite_"))) return false;
			if (!Query(Db, TEXT("PRAGMA table_xinfo(") + Quote(Name) + TEXT(")"), [&](sqlite3_stmt* Row)
			{
				if (sqlite3_column_int(Row, 6) != 0) return true;
				const FString Column = Field(Row, 1);
				if (!Format::ValidName(Column)) return false;
				Columns.Add(Column);
				const int Index = sqlite3_column_int(Row, 5);
				if (Index > 0)
				{
					if (Keys.Num() < Index) Keys.SetNum(Index);
					Keys[Index - 1] = Column;
					if (Index == 1 && !Field(Row, 2).Equals(TEXT("TEXT"), ESearchCase::IgnoreCase)) return false;
				}
				else if (sqlite3_column_type(Row, 4) == SQLITE_NULL) Required.Add(Column);
				return true;
			}) || Keys.IsEmpty()) return false;
			return Query(Db, TEXT("PRAGMA foreign_key_list(") + Quote(Name) + TEXT(")"), [&](sqlite3_stmt* Row)
			{
				if (sqlite3_column_int(Row, 1) == 0)
				{
					const FString Column = Field(Row, 3);
					if (References.Contains(Column)) return false;
					References.Add(Column, Field(Row, 2));
				}
				return true;
			});
		}
	};

	const FString* Answer(const FRenames& Maps, const FString& Name, const FESQLValue& Value)
	{
		if (Value.Type != EESQLType::Text) return nullptr;
		const FAnswers* Entries = Maps.Find(Name);
		return Entries ? Entries->Find(Value.TextValue) : nullptr;
	}

	struct FWrite
	{
		FString Pack;
		FESQLValue Value;
	};
	using FFields = TMap<FString, FWrite>;
	using FRows = TMap<FESQLKey, FFields>;

	struct FBuilder
	{
		sqlite3* Db;
		FRenames Maps;
		TMap<FString, FTable> Tables;
		TMap<FString, FRows> Writes;
		TArray<TPair<FString, FString>> Links; // Every table with a foreign key and the table it names.

		explicit FBuilder(sqlite3* InDb) : Db(InDb) {}

		bool ReadLinks()
		{
			return Query(Db, TEXT("SELECT DISTINCT t.name,f.\"table\" FROM sqlite_schema AS t,pragma_foreign_key_list(t.name) AS f WHERE t.type='table'"),
				[&](sqlite3_stmt* Row) { Links.Emplace(Field(Row, 0), Field(Row, 1)); return true; });
		}

		// SQLite enforced types and constraints while the changes ran. Triggers and foreign key actions are off, so only
		// references can be open now, and only in tables that this pack touched or that point at one it touched.
		bool Resolved(const TArray<FESQLPackChange>& Applied)
		{
			TSet<FString> Touched, Checked;
			for (const auto& Change : Applied) Touched.Add(Change.Table);
			for (const auto& Link : Links)
			{
				if ((!Touched.Contains(Link.Key) && !Touched.Contains(Link.Value)) || Checked.Contains(Link.Key)) continue;
				Checked.Add(Link.Key);
				if (!Query(Db, TEXT("PRAGMA foreign_key_check(") + Quote(Link.Key) + TEXT(")"), [](sqlite3_stmt*) { return false; })) return false;
			}
			return true;
		}

		const FTable* Table(const FString& Name)
		{
			if (const auto* Found = Tables.Find(Name)) return Found;
			FTable Schema;
			if (!Schema.Read(Db, Name)) return nullptr;
			return &Tables.Add(Name, MoveTemp(Schema));
		}

		bool Apply(const FString& Pack, FESQLPackChange& Change, TArray<FString>& Skipped)
		{
			const FTable* Schema = Table(Change.Table);
			if (!Schema || Change.Key.Num() != Schema->Keys.Num() || Change.Key[0].Type != EESQLType::Text ||
				(Change.Edit == EESQLPackEdit::Set && Change.Fields.IsEmpty()) ||
				(Change.Edit == EESQLPackEdit::Remove && !Change.Fields.IsEmpty())) return false;
			FString Owner;
			const bool bAdding = Change.Edit == EESQLPackEdit::Add;
			const FString& Id = Change.Key[0].TextValue;
			const bool bScoped = PackKey(Id, Owner);
			if (bAdding ? (!bScoped || !Owner.Equals(Pack)) : (!bScoped && !Format::ValidName(Id))) return false;
			for (const auto& Pair : Change.Fields)
				if (!Schema->Columns.Contains(Pair.Key) || Schema->Keys.Contains(Pair.Key)) return false;
			if (bAdding)
				for (const auto& Column : Schema->Required)
					if (!Change.Fields.Contains(Column)) return false;

			auto Removed = [&]()
			{
				Skipped.Add(Pack + TEXT(" ") + Change.Table + TEXT("=") + Id);
				return true;
			};
			if (const auto* NewId = Answer(Maps, Change.Table, Change.Key[0]))
			{
				if (bAdding) return false;
				if (NewId->IsEmpty()) return Removed();
				Change.Key[0].TextValue = *NewId;
			}

			FESQLStatement Request;
			TArray<FString> Names, Values, Where, Assign;
			auto Bind = [&](const FString& Column, FESQLValue& Value, bool bKey)
			{
				if (const FString* Parent = Schema->References.Find(Column))
				{
					if (const FString* NewId = Answer(Maps, *Parent, Value))
					{
						if (NewId->IsEmpty()) return false;
						Value.TextValue = *NewId;
					}
				}
				const FString Name = Quote(Column);
				const FString Param = TEXT(":") + Column;
				Names.Add(Name);
				Values.Add(Param);
				if (bKey) Where.Add(Name + TEXT(" COLLATE BINARY=") + Param);
				else Assign.Add(Name + TEXT("=") + Param);
				Request.Parameters.Add(Column, Value);
				return true;
			};
			for (int32 I = 0; I < Change.Key.Num(); ++I)
				if (Change.Key[I].Type == EESQLType::Null || !Bind(Schema->Keys[I], Change.Key[I], true)) return false;
			TArray<FString> Fields;
			Change.Fields.GetKeys(Fields);
			Fields.Sort();
			for (const auto& FieldName : Fields)
				if (!Bind(FieldName, Change.Fields[FieldName], false)) return false;

			const FString Target = TEXT("main.") + Quote(Change.Table);
			switch (Change.Edit)
			{
			case EESQLPackEdit::Add:
				Request.Sql = TEXT("INSERT OR ABORT INTO ") + Target + TEXT("(") + FString::Join(Names, TEXT(",")) +
					TEXT(") VALUES(") + FString::Join(Values, TEXT(",")) + TEXT(")");
				break;
			case EESQLPackEdit::Set:
				Request.Sql = TEXT("UPDATE OR ABORT ") + Target + TEXT(" SET ") + FString::Join(Assign, TEXT(",")) +
					TEXT(" WHERE ") + FString::Join(Where, TEXT(" AND "));
				break;
			case EESQLPackEdit::Remove:
				Request.Sql = TEXT("DELETE FROM ") + Target + TEXT(" WHERE ") + FString::Join(Where, TEXT(" AND "));
				break;
			default:
				return false;
			}
			if (!Execute(Db, Request)) return false;
			if (sqlite3_changes(Db) == 0 && !bAdding) return Removed();
			return sqlite3_changes(Db) == 1;
		}

		bool Register(const FESQLPack& Pack, const FESQLAppliedPack& Entry, int32 Ordinal, const FRenames& Updated)
		{
			FESQLStatement Record;
			Record.Sql = TEXT("INSERT INTO esql_catalog_pack VALUES(:ordinal,:pack,:version,:digest)");
			Record.Parameters = {
				{TEXT("ordinal"), FESQLValue::Integer(Ordinal)}, {TEXT("pack"), FESQLValue::Text(Pack.Id)},
				{TEXT("version"), FESQLValue::Integer(Pack.Version)}, {TEXT("digest"), FESQLValue::Text(Entry.Digest)}};
			if (!Execute(Db, Record)) return false;
			for (const auto& Rename : Pack.Renames)
			{
				const FTable* Schema = Table(Rename.CatalogTable);
				if (!Schema || Schema->Keys.Num() != 1) return false;
				const FString& NewId = Updated[Rename.CatalogTable][Rename.OldId];
				FESQLStatement Add;
				const FString Source = TEXT(" FROM main.") + Quote(Rename.CatalogTable) + TEXT(" WHERE ") + Quote(Schema->Keys[0]) +
					TEXT(" COLLATE BINARY=");
				Add.Sql = TEXT("INSERT INTO esql_catalog_rename SELECT :pack,:name,:old,:new WHERE NOT EXISTS(SELECT 1") +
					Source + TEXT(":old) AND (:new='' OR EXISTS(SELECT 1") + Source + TEXT(":new))");
				Add.Parameters = {
					{TEXT("pack"), FESQLValue::Text(Pack.Id)}, {TEXT("name"), FESQLValue::Text(Rename.CatalogTable)},
					{TEXT("old"), FESQLValue::Text(Rename.OldId)}, {TEXT("new"), FESQLValue::Text(Rename.NewId)}};
				if (!Execute(Db, Add) || sqlite3_changes(Db) != 1) return false;
			}
			return true;
		}

		void Track(const FString& Pack, const FESQLPackChange& Change, FESQLPackReport& Report)
		{
			auto& Rows = Writes.FindOrAdd(Change.Table);
			const FESQLKey Key(Change.Key);
			if (Change.Edit == EESQLPackEdit::Remove)
			{
				Rows.Remove(Key);
				return;
			}
			auto& Values = Rows.FindOrAdd(Key);
			for (const auto& Pair : Change.Fields)
			{
				const FWrite* Before = Values.Find(Pair.Key);
				if (Before && !Before->Pack.Equals(Pack))
					Report.Conflicts.Add(FESQLPackConflict{Change.Table, Pair.Key, Change.Key, Before->Pack,
						Pack, Before->Value, Pair.Value});
				Values.Add(Pair.Key, FWrite{Pack, Pair.Value});
			}
		}

		bool TryPack(const FESQLPack& Pack, FESQLPackReport& Report)
		{
			if (sqlite3_exec(Db, "SAVEPOINT applying", nullptr, nullptr, nullptr) != SQLITE_OK) return false;
			// Each checkpoint is the base plus the complete valid prefix. Never publish tentative rows or diagnostics.
			FRenames Updated = Maps;
			TArray<FESQLPackChange> Applied;
			TArray<FString> Skipped;
			FString Reason;
			if (!Pack.Renames.IsEmpty() && !AddRenames(Pack.Renames, Updated, Pack.Id))
				Reason = TEXT("Invalid pack rename graph.");
			else
			{
				for (const auto& Input : Pack.Changes)
				{
					FESQLPackChange Change = Input;
					const int32 Before = Skipped.Num();
					if (!Apply(Pack.Id, Change, Skipped))
					{
						Reason = TEXT("Invalid key, column, value or constraint in ") + Input.Table;
						break;
					}
					if (Skipped.Num() == Before) Applied.Add(MoveTemp(Change));
				}
			}
			const FESQLAppliedPack Entry{Pack.Id, Pack.Version, Reason.IsEmpty() ? ContentDigest(Pack) : FString()};
			if (Reason.IsEmpty() && (!Register(Pack, Entry, Report.Applied.Num(), Updated) || !Resolved(Applied)))
				Reason = TEXT("Invalid references, retired IDs or catalog constraints.");
			if (!Reason.IsEmpty())
			{
				if (sqlite3_exec(Db, "ROLLBACK TO applying; RELEASE applying", nullptr, nullptr, nullptr) != SQLITE_OK) return false;
				Report.Excluded.Add(Pack.Id, MoveTemp(Reason));
				return true;
			}
			if (sqlite3_exec(Db, "RELEASE applying", nullptr, nullptr, nullptr) != SQLITE_OK) return false;
			Report.Applied.Add(Entry);
			Report.Skipped.Append(MoveTemp(Skipped));
			Maps = MoveTemp(Updated);
			for (const auto& Change : Applied) Track(Pack.Id, Change, Report);
			return true;
		}
	};

	FESQLResult Invalid(const TCHAR* Reason)
	{
		return FESQLResult::Error(EESQLStatus::InvalidArgument, Reason);
	}
}

FESQLResult FESQLPacks::Compose(const FESQLWorldPlan& Base, TConstArrayView<FESQLPack> Packs,
	const FString& Destination, FESQLPackReport& Out)
{
	using namespace ESQL;
	using namespace ESQL::Packs;
	Out = {};
	if (Base.CatalogPath.IsEmpty() || FPaths::IsRelative(Base.CatalogPath) || Destination.IsEmpty() ||
		FPaths::IsRelative(Destination) || Base.CatalogPath.Len() != FCString::Strlen(*Base.CatalogPath) ||
		FPaths::IsSamePath(Base.CatalogPath, Destination) || Base.MaxImageMB < 1 || Base.MaxImageMB > 1024 ||
		Packs.Num() > 256) return Invalid(TEXT("Expected a base catalog, a fresh destination and up to 256 packs."));

	TMap<FString, const FESQLPack*> Pending;
	for (const auto& Pack : Packs)
	{
		if (!Format::ValidName(Pack.Id) || Pending.Contains(Pack.Id)) return Invalid(TEXT("Invalid or duplicate pack ID."));
		Pending.Add(Pack.Id, &Pack);
	}
	if (!FileLayer::IsSupported() || !FileLayer::Register())
		return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQLite file layer unavailable."));
	FConnection Connection;
	ON_SCOPE_EXIT { Connection.Close(); };
	auto Status = Connection.OpenCatalogCopy(Base.CatalogPath, Base.MaxImageMB);
	if (!Status.IsSuccess()) return Status;
	sqlite3* Db = Connection.Get();
	FBuilder Builder(Db);
	for (const auto& Release : Base.Releases)
		if (!World::AddRenames(Release.Renames, Builder.Maps)) return Invalid(TEXT("Invalid base rename graph."));

	// Foreign keys are checked as a set, including forward references within a single pack.
	// Never let cascade actions or catalog triggers silently change unrelated rows.
	const char* Setup =
		"PRAGMA foreign_keys=OFF;"
		"CREATE TABLE esql_catalog_pack(ordinal INTEGER PRIMARY KEY,id TEXT NOT NULL UNIQUE,version INTEGER NOT NULL,"
		"digest TEXT NOT NULL) STRICT;"
		"CREATE TABLE esql_catalog_rename(pack TEXT NOT NULL REFERENCES esql_catalog_pack(id),table_name TEXT NOT NULL,"
		"old_id TEXT NOT NULL,new_id TEXT NOT NULL,PRIMARY KEY(table_name,old_id)) STRICT;";
	int64 MaxPages = 0;
	if (!Query(Db, TEXT("PRAGMA page_size"), [&](sqlite3_stmt* Row)
		{
			const int Size = sqlite3_column_int(Row, 0);
			if (Size <= 0) return false;
			MaxPages = int64(Base.MaxImageMB) * 1024 * 1024 / Size;
			return true;
		}) || MaxPages < 1 || !Query(Db, FString::Printf(TEXT("PRAGMA max_page_count=%lld"), MaxPages),
			[MaxPages](sqlite3_stmt* Row) { return sqlite3_column_int64(Row, 0) == MaxPages; }) ||
		sqlite3_db_config(Db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, nullptr) != SQLITE_OK ||
		sqlite3_exec(Db, Setup, nullptr, nullptr, nullptr) != SQLITE_OK || !Consistent(Db) || !Builder.ReadLinks())
		return Invalid(TEXT("Expected a valid uncomposed catalog within the image budget."));

	FESQLPackReport Report;
	TMap<FString, int32> Active;
	while (!Pending.IsEmpty())
	{
		const FESQLPack* Ready = nullptr;
		for (auto It = Pending.CreateIterator(); It; ++It)
		{
			const FESQLPack& Pack = *It.Value();
			bool bWait = false;
			FString Reason;
			if (Pack.Format != 1 || Pack.Version < 1 || Pack.Needs.Num() > 255 || Pack.Changes.Num() > 100000 ||
				Pack.Renames.Num() > 100000) Reason = TEXT("Unsupported version, format or size.");
			else
			{
				TSet<FString> Seen;
				for (const auto& Need : Pack.Needs)
				{
					if (Seen.Contains(Need.Id) || Need.Min < 1 || Need.Max < Need.Min ||
						(!Pending.Contains(Need.Id) && !Active.Contains(Need.Id)))
					{
						Reason = TEXT("Invalid or missing prerequisite ") + Need.Id;
						break;
					}
					Seen.Add(Need.Id);
					if (Pending.Contains(Need.Id)) bWait = true;
					else if (Active[Need.Id] < Need.Min || Active[Need.Id] > Need.Max)
					{
						Reason = TEXT("Incompatible prerequisite ") + Need.Id;
						break;
					}
				}
			}
			if (!Reason.IsEmpty())
			{
				Report.Excluded.Add(Pack.Id, MoveTemp(Reason));
				It.RemoveCurrent();
			}
			else if (!bWait && (!Ready || Pack.Order < Ready->Order ||
				(Pack.Order == Ready->Order && Pack.Id.Compare(Ready->Id, ESearchCase::CaseSensitive) < 0))) Ready = &Pack;
		}
		if (!Ready)
		{
			for (const auto& Pair : Pending) Report.Excluded.Add(Pair.Key, TEXT("Cyclic or excluded prerequisite."));
			break;
		}
		Pending.Remove(Ready->Id);
		if (!Builder.TryPack(*Ready, Report))
			return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Could not isolate a catalog pack."));
		if (!Report.Excluded.Contains(Ready->Id)) Active.Add(Ready->Id, Ready->Version);
	}
	FDigest Sequence;
	Sequence.Add(Report.Applied.Num());
	for (const auto& Pack : Report.Applied)
	{
		Sequence.Add(Pack.Id);
		Sequence.Add(Pack.Version);
		Sequence.Add(Pack.Digest);
	}
	Report.Fingerprint = Sequence.Finish();
	Status = Connection.CopyTo(Destination);
	if (Status.IsSuccess()) Out = MoveTemp(Report);
	return Status;
}
