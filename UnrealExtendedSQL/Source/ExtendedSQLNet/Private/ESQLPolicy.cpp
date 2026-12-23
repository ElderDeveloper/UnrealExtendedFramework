// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPolicy.h"

#include "ESQLFormat.h"
#include "ESQLFileLayer.h"
#include "Hash/xxhash.h"
#include "IncludeSQLite.h"
#include "Json/EFJsonTypes.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"

namespace ESQL::Visibility
{
	using FValue = TSharedPtr<FJsonValue>;
	using FArray = TArray<FValue>;

	static FESQLResult Invalid(const FString& Reason)
	{
		return FESQLResult::Error(EESQLStatus::SchemaMismatch, Reason);
	}

	// The JSON DOM collapses duplicate and case-colliding keys. Reject them before
	// that can relabel a hidden value with the spelling of an allowed field.
	static bool Unambiguous(const FString& Json)
	{
		if (Json.Len() > 1024 * 1024 || Json.Len() != FCString::Strlen(*Json)) return false;
		struct FFrame { bool bObject = false; TSet<FString> Names; };
		TArray<FFrame> Stack;
		auto Reader = TJsonReaderFactory<>::Create(Json);
		EJsonNotation Token;
		int32 Remaining = 20000;
		while (Reader->ReadNext(Token))
		{
			if (--Remaining < 0 || Token == EJsonNotation::Error) return false;
			if (Token == EJsonNotation::ObjectEnd || Token == EJsonNotation::ArrayEnd)
			{
				if (Stack.IsEmpty()) return false;
				Stack.Pop(EAllowShrinking::No);
				continue;
			}
			if (!Stack.IsEmpty() && Stack.Last().bObject)
			{
				const FString& Key = Reader->GetIdentifier();
				if (Key.IsEmpty() || Key.Len() != FCString::Strlen(*Key) || Stack.Last().Names.Contains(Key)) return false;
				Stack.Last().Names.Add(Key);
			}
			if (Token == EJsonNotation::ObjectStart || Token == EJsonNotation::ArrayStart)
			{
				if (Stack.Num() >= 64) return false;
				Stack.AddDefaulted_GetRef().bObject = Token == EJsonNotation::ObjectStart;
			}
		}
		return Stack.IsEmpty() && Reader->GetErrorMessage().IsEmpty();
	}

	static bool Known(const FJsonObject& Obj, std::initializer_list<const TCHAR*> Names)
	{
		for (const auto& Pair : Obj.Values)
		{
			bool bFound = false;
			for (const TCHAR* Name : Names) if (Pair.Key.Equals(Name)) { bFound = true; break; }
			if (!bFound) return false;
		}
		return true;
	}

	static bool ReadString(const FJsonObject& Obj, const TCHAR* Name, FString& Out)
	{
		return Obj.HasTypedField<EJson::String>(Name) && Obj.TryGetStringField(Name, Out) &&
			!Out.IsEmpty() && Out.Len() == FCString::Strlen(*Out);
	}

	static bool NamesIn(const FJsonObject& Obj, const TCHAR* Name, TArray<FString>& Out)
	{
		const FArray* Entries = nullptr;
		if (!Obj.TryGetArrayField(Name, Entries)) return false;
		for (const auto& Entry : *Entries)
		{
			if (Entry->Type != EJson::String) return false;
			const FString Id = Entry->AsString();
			if (!Format::ValidName(Id) || Out.Contains(Id)) return false;
			Out.Add(Id);
		}
		return true;
	}

	// All names substituted into SQL pass ValidName. Index names from the
	// original schema are used only by SQLite's own metadata query.
	static FString Quoted(const FString& Name) { return TEXT("\"") + Name + TEXT("\""); }

	static bool Scan(sqlite3* Db, const FString& Sql, TFunctionRef<bool(sqlite3_stmt*)> Visit)
	{
		sqlite3_stmt* Stmt = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Stmt); };
		int Code = sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Stmt, nullptr);
		if (Code != SQLITE_OK) return false;
		while ((Code = sqlite3_step(Stmt)) == SQLITE_ROW)
			if (!Visit(Stmt)) return false;
		return Code == SQLITE_DONE;
	}

	static FString Cell(sqlite3_stmt* Stmt, int32 Index)
	{
		const auto* Text = reinterpret_cast<const char*>(sqlite3_column_text(Stmt, Index));
		return Text ? FString(UTF8_TO_TCHAR(Text)) : FString();
	}

	struct FSchema
	{
		TMap<FString, FString> Types;
		TArray<FString> Columns;
		TArray<FString> Keys;
		TArray<TArray<FString>> Indexes;

		bool Read(sqlite3* Db, const FString& Name)
		{
			bool bStrict = false;
			if (!Scan(Db, TEXT("PRAGMA main.table_list(") + Quoted(Name) + TEXT(")"), [&](sqlite3_stmt* Stmt)
			{
				bStrict = Cell(Stmt, 1).Equals(Name) && sqlite3_column_int(Stmt, 5) == 1;
				return bStrict;
			}) || !bStrict) return false;

			if (!Scan(Db, TEXT("PRAGMA main.table_xinfo(") + Quoted(Name) + TEXT(")"), [&](sqlite3_stmt* Stmt)
			{
				const FString Column = Cell(Stmt, 1);
				if (!Format::ValidName(Column) || Column == TEXT("esql_shown")) return false;
				Columns.Add(Column);
				Types.Add(Column, Cell(Stmt, 2).ToUpper());
				int32 Order = sqlite3_column_int(Stmt, 5);
				if (Order > Keys.Num()) Keys.SetNum(Order);
				if (Order > 0) Keys[Order - 1] = Column;
				return true;
			}) || Keys.IsEmpty()) return false;

			// Partial and expression indexes have no general guest equivalent.
			return Scan(Db, TEXT("SELECT i.seq, x.name FROM pragma_index_list('") + Name +
				TEXT("') i JOIN pragma_index_info(i.name) x WHERE i.partial=0 AND i.origin<>'pk' ORDER BY i.seq,x.seqno"),
				[&](sqlite3_stmt* Stmt)
			{
				const int32 Seq = sqlite3_column_int(Stmt, 0);
				if (Seq >= Indexes.Num()) Indexes.SetNum(Seq + 1);
				Indexes[Seq].Add(Cell(Stmt, 1));
				return true;
			});
		}

		bool HasColumnOrder(const TArray<FString>& Names) const
		{
			// FString array equality ignores case. Only the exact validated
			// identifiers can bypass name checks on the resident layout.
			if (Names.Num() != Columns.Num()) return false;
			for (int32 I = 0; I < Columns.Num(); ++I)
				if (Names[I].Len() != Columns[I].Len() || !Names[I].Equals(Columns[I])) return false;
			return true;
		}

		bool Indexed(const FString& Column) const
		{
			if (!Types.Contains(Column)) return false;
			if (Keys[0] == Column) return true;
			for (const auto& Index : Indexes)
				if (!Index.IsEmpty() && Index[0] == Column) return true;
			return false;
		}

		enum class EStorage : uint8 { Integer, Real, Blob, Text, Any, Unknown };

		static EStorage Storage(const FString& Type)
		{
			if (Type == TEXT("INTEGER") || Type == TEXT("INT")) return EStorage::Integer;
			if (Type == TEXT("REAL")) return EStorage::Real;
			if (Type == TEXT("BLOB")) return EStorage::Blob;
			if (Type == TEXT("TEXT")) return EStorage::Text;
			if (Type == TEXT("ANY")) return EStorage::Any;
			return EStorage::Unknown;
		}

		static bool Matches(EStorage Type, const FESQLValue& V)
		{
			switch (V.Type)
			{
			case EESQLType::Null: return true;
			case EESQLType::Integer: return Type == EStorage::Integer || Type == EStorage::Any;
			case EESQLType::Real: return (Type == EStorage::Real || Type == EStorage::Any) && FMath::IsFinite(V.RealValue);
			case EESQLType::Blob: return Type == EStorage::Blob || Type == EStorage::Any;
			case EESQLType::Text: return (Type == EStorage::Text || Type == EStorage::Any) &&
				V.TextValue.Len() == FCString::Strlen(*V.TextValue);
			default: return false;
			}
		}

		FString DDL(const FString& Name, const TArray<FString>& Sent) const
		{
			TArray<FString> Defs, Primary;
			for (const FString& Id : Sent) Defs.Add(Quoted(Id) + TEXT(" ") + Types.FindChecked(Id));
			for (const FString& Id : Keys) Primary.Add(Quoted(Id));
			Defs.Add(TEXT("esql_shown INTEGER NOT NULL"));
			Defs.Add(TEXT("PRIMARY KEY(") + FString::Join(Primary, TEXT(",")) + TEXT(")"));
			FString Sql = TEXT("CREATE TABLE ") + Quoted(Name) + TEXT("(") +
				FString::Join(Defs, TEXT(",")) + TEXT(") STRICT, WITHOUT ROWID;\n");
			int32 Number = 0;
			for (const auto& Index : Indexes)
			{
				TArray<FString> Fields;
				for (const auto& Id : Index) if (Sent.Contains(Id)) Fields.Add(Quoted(Id));
				if (Fields.Num() != Index.Num() || Fields.IsEmpty()) continue;
				Sql += FString::Printf(TEXT("CREATE INDEX esql_idx_%s_%d ON %s(%s);\n"), *Name, Number++,
					*Quoted(Name), *FString::Join(Fields, TEXT(",")));
			}
			return Sql;
		}
	};

	// Paths keep literal names separate from array and map wildcards. Literal
	// siblings cannot coexist with a wildcard matching those same keys.
	struct FPath
	{
		FString Literal;
		TMap<FString, TSharedPtr<FPath>> Named;
		TSharedPtr<FPath> ArrayItem, MapItem;
		TMap<EJson, FString> Access;

		bool HasVisibleLeaf() const
		{
			for (const auto& Rule : Access)
				if (Rule.Key != EJson::Array && Rule.Key != EJson::Object && Rule.Value != TEXT("server_only")) return true;
			if (Access.FindRef(EJson::Array) != TEXT("server_only") && ArrayItem && ArrayItem->HasVisibleLeaf()) return true;
			if (Access.FindRef(EJson::Object) == TEXT("server_only")) return false;
			for (const auto& Child : Named)
				if (Child.Value->HasVisibleLeaf()) return true;
			return MapItem && MapItem->HasVisibleLeaf();
		}

		bool Insert(const FArray& Segments, EJson Type, const FString& Audience)
		{
			FPath* Node = this;
			for (const FValue& Part : Segments)
			{
				TSharedPtr<FPath>* Next = nullptr;
				if (Part->Type == EJson::Null) Next = &Node->ArrayItem;
				else if (Part->Type == EJson::String && !Node->MapItem)
				{
					const FString Key = Part->AsString();
					if (Key.IsEmpty() || Key.Len() != FCString::Strlen(*Key)) return false;
					Next = &Node->Named.FindOrAdd(Key);
					if (!*Next)
					{
						*Next = MakeShared<FPath>();
						(*Next)->Literal = Key;
					}
					else if (!(*Next)->Literal.Equals(Key)) return false;
				}
				else if (Part->Type == EJson::Object && Node->Named.IsEmpty())
				{
					const FJsonObject& Any = *Part->AsObject();
					FString Kind;
					if (!Known(Any, {TEXT("any")}) || !ReadString(Any, TEXT("any"), Kind) || !Kind.Equals(TEXT("key"))) return false;
					Next = &Node->MapItem;
				}
				else return false;
				if (!*Next) *Next = MakeShared<FPath>();
				Node = Next->Get();
			}
			if (Node->Access.Contains(Type)) return false;
			Node->Access.Add(Type, Audience);
			return true;
		}

		FValue Filter(const FValue& Input, const TSet<FString>& Granted) const
		{
			const FString* Limit = Access.Find(Input->Type);
			if (Limit && !Granted.Contains(*Limit)) return {};
			if (Input->Type == EJson::Array)
			{
				if (!ArrayItem) return {};
				FArray Items;
				for (const auto& Item : Input->AsArray())
					if (auto Child = ArrayItem->Filter(Item, Granted)) Items.Add(MoveTemp(Child));
				if (Items.IsEmpty()) return {};
				return MakeShared<FJsonValueArray>(Items);
			}
			if (Input->Type == EJson::Object)
			{
				auto Obj = MakeShared<FJsonObject>();
				const auto Object = Input->AsObject();
				for (const auto& Pair : Object->Values)
				{
					const FPath* Rule = MapItem.Get();
					if (!Rule)
					{
						const auto* Found = Named.Find(Pair.Key);
						if (Found && (*Found)->Literal.Equals(Pair.Key)) Rule = Found->Get();
					}
					if (Rule)
						if (auto Child = Rule->Filter(Pair.Value, Granted)) Obj->SetField(Pair.Key, MoveTemp(Child));
				}
				if (Obj->Values.IsEmpty()) return {};
				Obj->Values.KeySort([](const FString& A, const FString& B){ return A.Compare(B) < 0; });
				return MakeShared<FJsonValueObject>(Obj);
			}
			return Limit ? Input : FValue();
		}

		bool Project(const FString& Raw, const TSet<FString>& Granted, FESQLValue& Out) const
		{
			// Wrap scalar roots. Keep number tokens exact, including large integers.
			if (Raw.Len() > 1024 * 1024) return false;
			const FString Wrapper = TEXT("[") + Raw + TEXT("]");
			FArray Root;
			if (!Unambiguous(Wrapper) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Wrapper), Root,
				FJsonSerializer::EFlags::StoreNumbersAsStrings) || Root.Num() != 1) return false;
			if (auto Visible = Filter(Root[0], Granted))
			{
				Out = FESQLValue::Text(EFJson::ValueToString(Visible));
				return !Out.TextValue.IsEmpty();
			}
			return false;
		}
	};

	struct FSourceLayout
	{
		struct FCheck { int32 Offset; FSchema::EStorage Type; };
		struct FColumn { int32 Offset; const FString* Audience; const FPath* Path; };
		TMap<FString, int32> Offsets;
		TArray<FCheck> Checks;
		TArray<int32> KeyOffsets;
		TArray<FColumn> Fields;
		int32 OwnerIndex = INDEX_NONE;
	};

	struct FRelation
	{
		FString Name, Kind, Owner, Parent, ForeignKey, RowFlag;
		bool bFlag = false;
		TMap<FString, FString> Groups, Permissions;
		TMap<FString, FPath> Json;
		FESQLAudienceRule Custom;
		FSchema Schema;
		TArray<FString> Sent;
		FSourceLayout Layout;
		uint64 PublicMask = 0, OwnerMask = 0;
		bool bOwnerOnly = false, bSimple = false;

		FESQLResult Resolve(const TArray<FString>& Names, FSourceLayout& Out) const
		{
			for (int32 I = 0; I < Names.Num(); ++I)
			{
				const FString& Id = Names[I];
				if (!Format::ValidName(Id) || Out.Offsets.Contains(Id)) return Invalid(TEXT("Ambiguous source columns."));
				Out.Offsets.Add(Id, I);
			}
			Out.Checks.Reserve(Schema.Types.Num());
			for (const auto& Field : Schema.Types)
			{
				const auto* Index = Out.Offsets.Find(Field.Key);
				if (!Index) return Invalid(TEXT("Source column missing from ") + Name);
				Out.Checks.Add({*Index, FSchema::Storage(Field.Value)});
			}
			for (const auto& Id : Schema.Keys) Out.KeyOffsets.Add(Out.Offsets.FindChecked(Id));
			for (const auto& Id : Sent)
				Out.Fields.Add({Out.Offsets.FindChecked(Id), &Permissions.FindChecked(Id), Json.Find(Id)});
			if (!Owner.IsEmpty()) Out.OwnerIndex = Out.Offsets.FindChecked(Owner);
			return {};
		}

		bool ValidGrant(const FString& Grant) const
		{
			return Grant.Equals(TEXT("everyone")) || Grant.Equals(TEXT("server_only")) ||
				(Grant.Equals(TEXT("owner")) && !Owner.IsEmpty()) || (Format::ValidName(Grant) && Groups.Contains(Grant));
		}

		bool Audience(const FJsonObject& Obj, const TArray<FESQLAudienceRule>& Rules)
		{
			if (!ReadString(Obj, TEXT("kind"), Kind)) return false;
			if (Kind.Equals(TEXT("same_as")))
			{
				return Known(Obj, {TEXT("kind"), TEXT("table"), TEXT("column")}) &&
					ReadString(Obj, TEXT("table"), Parent) && Format::ValidName(Parent) &&
					ReadString(Obj, TEXT("column"), ForeignKey) && Format::ValidName(ForeignKey) && Schema.Indexed(ForeignKey);
			}
			if (!Known(Obj, {TEXT("kind"), TEXT("owner_column"), TEXT("group_columns"), TEXT("rule")})) return false;
			auto IndexedText = [&](const FString& Id)
			{
				return Format::ValidName(Id) && Schema.Indexed(Id) && Schema.Types.FindChecked(Id) == TEXT("TEXT");
			};
			if (Obj.HasField(TEXT("owner_column")) && !Obj.HasTypedField<EJson::Null>(TEXT("owner_column")) &&
				(!ReadString(Obj, TEXT("owner_column"), Owner) || !IndexedText(Owner))) return false;
			if (Obj.HasField(TEXT("group_columns")))
			{
				const TSharedPtr<FJsonObject>* Mappings = nullptr;
				if (!Obj.TryGetObjectField(TEXT("group_columns"), Mappings)) return false;
				for (const auto& Pair : (*Mappings)->Values)
				{
					const FString& Key = Pair.Key;
					if (!Format::ValidName(Key) || Key == TEXT("everyone") || Key == TEXT("server_only") ||
						Key == TEXT("owner") || Key == TEXT("custom") || Key == TEXT("same_as") ||
						Pair.Value->Type != EJson::String) return false;
					const FString Id = Pair.Value->AsString();
					if (Id.Equals(TEXT("$owner")) ? Owner.IsEmpty() : !IndexedText(Id)) return false;
					Groups.Add(Key, Id);
				}
			}
			if (!Kind.Equals(TEXT("custom"))) return !Obj.HasField(TEXT("rule")) && ValidGrant(Kind);
			const TSharedPtr<FJsonObject>* Spec = nullptr;
			FString Id;
			int32 Version = 0;
			TArray<FString> Inputs;
			if (!Obj.TryGetObjectField(TEXT("rule"), Spec) ||
				!Known(**Spec, {TEXT("id"), TEXT("version"), TEXT("inputs")}) ||
				!ReadString(**Spec, TEXT("id"), Id) || !Format::ReadLimit(**Spec, TEXT("version"), Version) ||
				Version <= 0 || !NamesIn(**Spec, TEXT("inputs"), Inputs)) return false;
			for (const auto& Input : Inputs) if (!Schema.Types.Contains(Input)) return false;
			for (const auto& Rule : Rules)
			{
				if (!Rule.Id.Equals(Id) || Rule.Version != Version) continue;
				if (Custom.Allows || !Rule.Allows || Rule.Inputs != Inputs) return false;
				Custom = Rule;
			}
			return !!Custom.Allows;
		}

		bool Paths(const FJsonObject& Obj, bool bBranch)
		{
			const FArray* Entries = nullptr;
			if (!Obj.TryGetArrayField(bBranch ? TEXT("branch_limits") : TEXT("fields"), Entries)) return false;
			for (const auto& Entry : *Entries)
			{
				const TSharedPtr<FJsonObject>* Spec = nullptr;
				const FArray* Parts = nullptr;
				FString Column, Type, Grant;
				if (!Entry->TryGetObject(Spec) ||
					!Known(**Spec, {TEXT("column"), TEXT("path"), TEXT("type"), TEXT("audience")}) ||
					!ReadString(**Spec, TEXT("column"), Column) || !Format::ValidName(Column) || !Json.Contains(Column) ||
					!ReadString(**Spec, TEXT("type"), Type) || !ReadString(**Spec, TEXT("audience"), Grant) || !ValidGrant(Grant) ||
					!(*Spec)->TryGetArrayField(TEXT("path"), Parts) || Parts->Num() > 60) return false;
				EJson Tag = EJson::None;
				if (Type.Equals(TEXT("object"))) Tag = EJson::Object;
				if (Type.Equals(TEXT("array"))) Tag = EJson::Array;
				if (Type.Equals(TEXT("string"))) Tag = EJson::String;
				if (Type.Equals(TEXT("number"))) Tag = EJson::Number;
				if (Type.Equals(TEXT("boolean"))) Tag = EJson::Boolean;
				if (Type.Equals(TEXT("null"))) Tag = EJson::Null;
				if (Tag == EJson::None || bBranch != (Tag == EJson::Object || Tag == EJson::Array) ||
					!Json.FindChecked(Column).Insert(*Parts, Tag, Grant)) return false;
			}
			return true;
		}

		bool Compile(sqlite3* Db, const FJsonObject& Obj, const TArray<FESQLAudienceRule>& Rules)
		{
			const TSharedPtr<FJsonObject>* Scope = nullptr;
			const TSharedPtr<FJsonObject>* Fields = nullptr;
			int32 Version = 0;
			TArray<FString> Keys, Columns, JsonColumns;
			if (!Known(Obj, {TEXT("table"), TEXT("version"), TEXT("key"), TEXT("columns"), TEXT("audience"),
				TEXT("column_audiences"), TEXT("json_columns"), TEXT("fields"), TEXT("branch_limits"), TEXT("rows")}) ||
				!Format::ReadLimit(Obj, TEXT("version"), Version) || Version <= 0 ||
				!Format::ValidName(Name) || Name.StartsWith(TEXT("esql_")) || !Schema.Read(Db, Name) ||
				!NamesIn(Obj, TEXT("key"), Keys) || Keys != Schema.Keys || !NamesIn(Obj, TEXT("columns"), Columns) ||
				!NamesIn(Obj, TEXT("json_columns"), JsonColumns) || !Obj.TryGetObjectField(TEXT("audience"), Scope) ||
				!Audience(**Scope, Rules) || !Obj.TryGetObjectField(TEXT("column_audiences"), Fields)) return false;

			if (Obj.HasField(TEXT("rows")))
			{
				FString Predicate, Compare;
				if (!ReadString(Obj, TEXT("rows"), Predicate) || !Predicate.Split(TEXT("="), &RowFlag, &Compare)) return false;
				RowFlag.TrimStartAndEndInline();
				Compare.TrimStartAndEndInline();
				bFlag = Compare == TEXT("1");
				const FString Type = Schema.Types.FindRef(RowFlag);
				if (!Format::ValidName(RowFlag) || (Type != TEXT("INT") && Type != TEXT("INTEGER")) ||
					(!bFlag && Compare != TEXT("0"))) return false;
			}

			for (const auto& Key : Keys) if (!Columns.Contains(Key)) return false;
			for (const FString& Field : JsonColumns)
			{
				if (Keys.Contains(Field) || !Columns.Contains(Field) || Schema.Types.FindRef(Field) != TEXT("TEXT")) return false;
				Json.Add(Field);
			}
			if (!Paths(Obj, false) || !Paths(Obj, true)) return false;
			for (const auto& Pair : (*Fields)->Values)
			{
				if (!Format::ValidName(Pair.Key) || !Columns.Contains(Pair.Key) || Keys.Contains(Pair.Key) ||
					Pair.Value->Type != EJson::String || !ValidGrant(Pair.Value->AsString())) return false;
				Permissions.Add(Pair.Key, Pair.Value->AsString());
			}
			for (const FString& Field : Columns)
			{
				if (!Schema.Types.Contains(Field)) return false;
				if (Keys.Contains(Field)) Permissions.Add(Field, TEXT("everyone"));
				const FString* Grant = Permissions.Find(Field);
				if (!Grant) return false;
				const FPath* Path = Json.Find(Field);
				if (*Grant != TEXT("server_only") && Kind != TEXT("server_only") && (!Path || Path->HasVisibleLeaf()))
					Sent.Add(Field);
			}
			if (Sent.Num() > 63) return false;
			// Public and owner grants need only two masks. Nested, group
			// and custom rules still evaluate their complete grant sets.
			bOwnerOnly = Kind.Equals(TEXT("owner"));
			bSimple = (bOwnerOnly || Kind.Equals(TEXT("everyone"))) &&
				Json.IsEmpty() && Groups.IsEmpty() && RowFlag.IsEmpty();
			if (bSimple)
				for (int32 I = 0; I < Sent.Num(); ++I)
				{
					const FString& Grant = Permissions.FindChecked(Sent[I]);
					if (Grant.Equals(TEXT("everyone"))) PublicMask |= uint64(1) << I;
					if (Grant.Equals(TEXT("owner"))) OwnerMask |= uint64(1) << I;
				}
			return true;
		}
	};

	struct FPlan
	{
		struct FGuestLayout
		{
			TArray<FSchema::EStorage> Types;
			TArray<int32> KeyOffsets;
		};
		TMap<FString, FGuestLayout> Guests;
		FString GuestSchema;
		TSet<FString> Parents;
		TArray<FRelation> Tables;
	};

	static bool AllowsRow(const FRelation& Rel, const FESQLViewer& Viewer, const TMap<FString, int32>& Offsets,
		const TArray<FESQLValue>& Row, const TMap<FString, TSet<FESQLKey>>& Visible, TSet<FString>& Grants)
	{
		const auto Get = [&](const FString& Id) -> const FESQLValue& { return Row[Offsets.FindChecked(Id)]; };
		if (!Rel.RowFlag.IsEmpty())
		{
			const auto& Flag = Get(Rel.RowFlag);
			if (Flag.Type != EESQLType::Integer || Flag.IntegerValue != int64(Rel.bFlag)) return false;
		}
		Grants.Add(TEXT("everyone"));
		if (!Rel.Parent.IsEmpty())
		{
			const auto& Id = Get(Rel.ForeignKey);
			return Id.Type != EESQLType::Null && Visible.FindChecked(Rel.Parent).Contains(FESQLKey(TArray<FESQLValue>{Id}));
		}
		if (Rel.Custom.Allows)
		{
			TArray<FESQLValue> Inputs;
			for (const auto& Id : Rel.Custom.Inputs) Inputs.Add(Get(Id));
			if (!Rel.Custom.Allows(Viewer, Inputs)) return false;
		}
		const auto Identity = [&](const FString& Id) -> FString
		{
			if (Id.IsEmpty()) return {};
			const auto& Val = Get(Id);
			return Val.Type == EESQLType::Text ? Val.TextValue : FString();
		};
		const FString Owner = Identity(Rel.Owner);
		if (!Owner.IsEmpty() && Owner.Equals(Viewer.Player)) Grants.Add(TEXT("owner"));
		for (const auto& Pair : Rel.Groups)
		{
			const FString* Group = Viewer.Groups.Find(Pair.Key);
			if (!Group || Group->IsEmpty()) continue;
			if (Pair.Value == TEXT("$owner"))
			{
				if (Owner.IsEmpty()) continue;
				const auto* Membership = Viewer.OwnerGroups.Find(FESQLKey(TArray<FESQLValue>{FESQLValue::Text(Owner)}));
				if (Membership && Group->Equals(Membership->FindRef(Pair.Key))) Grants.Add(Pair.Key);
			}
			else if (Group->Equals(Identity(Pair.Value))) Grants.Add(Pair.Key);
		}
		return Rel.Custom.Allows || Grants.Contains(Rel.Kind);
	}

	static bool Same(const TMap<FString, FString>& A, const TMap<FString, FString>& B)
	{
		if (A.Num() != B.Num()) return false;
		for (const auto& Pair : A)
		{
			const FString* Other = B.Find(Pair.Key);
			if (!Other || !Other->Equals(Pair.Value)) return false;
		}
		return true;
	}

	static bool Same(const FESQLViewer& A, const FESQLViewer& B)
	{
		if (!A.Player.Equals(B.Player) || !Same(A.Groups, B.Groups) || A.OwnerGroups.Num() != B.OwnerGroups.Num()) return false;
		for (const auto& Pair : A.OwnerGroups)
		{
			const auto* Other = B.OwnerGroups.Find(Pair.Key);
			if (!Other || !Same(Pair.Value, *Other)) return false;
		}
		return true;
	}

	// The slots of a bucket remember every row that came and went, also rows that this viewer may not see. The number
	// of buckets follows the size of the whole table. Order the rows of a block by their keys alone, so equal views
	// always give equal bytes.
	struct FOrdered
	{
		uint32 Hash;
		const TPair<FESQLKey, TArray<FESQLValue>>* Item;

		static uint32 Mix(uint32 Hash) { return Hash * 2654435769u; }

		bool operator<(const FOrdered& Other) const
		{
			if (Hash != Other.Hash) return Hash < Other.Hash;
			const auto& A = Item->Key.Parts;
			const auto& B = Other.Item->Key.Parts;
			for (int32 I = 0; I < FMath::Min(A.Num(), B.Num()); ++I)
			{
				if (A[I] == B[I]) continue;
				if (A[I].Type != B[I].Type) return A[I].Type < B[I].Type;
				if (A[I].Type == EESQLType::Integer) return A[I].IntegerValue < B[I].IntegerValue;
				if (A[I].Type == EESQLType::Real) return A[I].RealValue < B[I].RealValue;
				if (A[I].Type == EESQLType::Text) return A[I].TextValue.Compare(B[I].TextValue, ESearchCase::CaseSensitive) < 0;
				const auto& X = A[I].BlobValue;
				const auto& Y = B[I].BlobValue;
				const int32 Size = FMath::Min(X.Num(), Y.Num());
				const int32 Order = Size ? FMemory::Memcmp(X.GetData(), Y.GetData(), Size) : 0;
				return Order ? Order < 0 : X.Num() < Y.Num();
			}
			return A.Num() < B.Num();
		}
	};
}

FESQLResult FESQLPolicy::Compile(const FString& WorldSchema, const TArray<FString>& PolicyJson,
	const TArray<FESQLAudienceRule>& Rules)
{
	using namespace ESQL::Visibility;
	*this = {};
	sqlite3* Db = nullptr;
	ON_SCOPE_EXIT { if (Db) sqlite3_close_v2(Db); };
	if (WorldSchema.IsEmpty() || WorldSchema.Len() != FCString::Strlen(*WorldSchema) ||
		sqlite3_open_v2(":memory:", &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_PRIVATECACHE,
			ESQL::FileLayer::Name()) != SQLITE_OK || !ESQL::FileLayer::Configure(Db) ||
		sqlite3_exec(Db, "PRAGMA temp_store=MEMORY", nullptr, nullptr, nullptr) != SQLITE_OK ||
		sqlite3_exec(Db, TCHAR_TO_UTF8(*WorldSchema), nullptr, nullptr, nullptr) != SQLITE_OK)
		return Invalid(TEXT("Cannot prepare the trusted world schema."));

	FESQLPolicy Built;
	auto Compiled = MakeShared<FPlan>();
	TMap<FString, FRelation> ByName;
	TArray<FString> Sorted = PolicyJson;
	Sorted.Sort([](const FString& A, const FString& B){ return A.Compare(B) < 0; });
	FXxHash128Builder Signature;
	for (const FString& Text : Sorted)
	{
		FRelation Rule;
		TSharedPtr<FJsonObject> Root;
		if (!Unambiguous(Text) || !EFJson::ParseObject(Text, Root) || !ReadString(*Root, TEXT("table"), Rule.Name) ||
			ByName.Contains(Rule.Name) || !Rule.Compile(Db, *Root, Rules))
			return Invalid(TEXT("Invalid replication policy or schema for ") + Rule.Name);
		FTCHARToUTF8 Bytes(*Text);
		Signature.Update(Bytes.Get(), Bytes.Length() + 1);
		const FString Name = Rule.Name;
		ByName.Add(Name, MoveTemp(Rule));
	}

	// Parents precede their dependents. Only single-component keys have an
	// unambiguous mapping from the single foreign column in a same_as rule.
	TArray<FString> Remaining;
	ByName.GetKeys(Remaining);
	Remaining.Sort();
	while (!Remaining.IsEmpty())
	{
		const int32 Position = Remaining.IndexOfByPredicate([&](const FString& Id)
		{
			const FString& Parent = ByName.FindChecked(Id).Parent;
			return Parent.IsEmpty() || Built.Keys.Contains(Parent);
		});
		if (Position == INDEX_NONE) return Invalid(TEXT("Missing, private or cyclic policy parent."));
		const FString Name = Remaining[Position];
		Remaining.RemoveAt(Position);
		const FRelation& Rule = ByName.FindChecked(Name);
		if (Rule.Sent.IsEmpty()) continue;
		if (!Rule.Parent.IsEmpty())
		{
			const auto& Parent = ByName.FindChecked(Rule.Parent).Schema;
			if (Parent.Keys.Num() != 1 || Parent.Types.FindChecked(Parent.Keys[0]) != Rule.Schema.Types.FindChecked(Rule.ForeignKey))
				return Invalid(TEXT("Incompatible parent key for ") + Name);
			Compiled->Parents.Add(Rule.Parent);
		}
		Built.GuestSchema += Rule.Schema.DDL(Name, Rule.Sent);
		Built.Columns.Add(Name, Rule.Sent);
		Built.Keys.Add(Name, Rule.Schema.Keys);
		auto& Guest = Compiled->Guests.Add(Name);
		for (const auto& Id : Rule.Sent) Guest.Types.Add(FSchema::Storage(Rule.Schema.Types.FindChecked(Id)));
		for (const auto& Key : Rule.Schema.Keys) Guest.KeyOffsets.Add(Rule.Sent.IndexOfByKey(Key));
		Compiled->Tables.Add(Rule);
	}
	// Bind field references only after the tables are in their final storage.
	// The published plan and its permission and JSON maps are immutable.
	for (auto& Rule : Compiled->Tables)
		if (auto Status = Rule.Resolve(Rule.Schema.Columns, Rule.Layout); !Status.IsSuccess()) return Status;
	FTCHARToUTF8 Layout(*Built.GuestSchema);
	Signature.Update(Layout.Get(), Layout.Length());
	uint8 Hash[16];
	Signature.Finalize().ToByteArray(Hash);
	Built.Fingerprint = BytesToHex(Hash, UE_ARRAY_COUNT(Hash));
	Compiled->GuestSchema = Built.GuestSchema;
	Built.Plan = Compiled;
	*this = MoveTemp(Built);
	return {};
}

bool FESQLPolicy::HasGeneratedGuestSchema() const
{
	return Plan && !GuestSchema.IsEmpty() && GuestSchema.Len() == Plan->GuestSchema.Len() &&
		FMemory::Memcmp(*GuestSchema, *Plan->GuestSchema, GuestSchema.Len() * sizeof(TCHAR)) == 0;
}

FESQLResult FESQLPolicy::CheckQuery(const FString& Sql, const FString& ContractJson, const FString& CatalogPath) const
{
	if (!Plan) return ESQL::Visibility::Invalid(TEXT("Compile guest policies first."));
	FESQLProfile Profile;
	Profile.Id = TEXT("guest_check");
	Profile.Role = EESQLRole::Replica;
	Profile.InitialSchema = GuestSchema;
	Profile.CatalogPath = CatalogPath;
	TSharedPtr<FESQLSession> Session;
	FESQLResult Opened = FESQLSession::Open(Profile, Session);
	if (!Opened.IsSuccess()) return Opened;
	FESQLResult Checked = Session->LoadContract(Sql, ContractJson);
	Session->Close();
	return Checked;
}

bool FESQLPolicy::GroupGuestRows(const FESQLProjection& Rows, TMap<FString, TArray<const FESQLProjectedRow*>>& Tables,
	bool& bExactStorage) const
{
	using namespace ESQL::Visibility;
	if (!Plan) return false;
	const FPlan::FGuestLayout* Guest = nullptr;
	const FString* Last = nullptr;
	TArray<const FESQLProjectedRow*>* Group = nullptr;
	for (const auto& Row : Rows)
	{
		// The wire normally groups by table. Reacquire the group after any
		// switch since FindOrAdd can relocate the map, even on a later run.
		if (!Last || Last->Len() != Row.Table.Len() || !Last->Equals(Row.Table, ESearchCase::CaseSensitive))
		{
			if (!ESQL::Format::ValidName(Row.Table) || !Columns.Contains(Row.Table)) return false;
			Guest = Plan->Guests.Find(Row.Table);
			if (!Guest) return false;
			Last = &Row.Table;
			Group = &Tables.FindOrAdd(Row.Table);
			if (Plan->Guests.Num() == 1) Group->Reserve(Rows.Num());
		}
		if (Row.Values.Num() != Guest->Types.Num() || Row.Values.Num() > 63 ||
			Row.Key.Parts.Num() != Guest->KeyOffsets.Num() || Row.Shown >> Row.Values.Num()) return false;
		// STRICT tables can still coerce numeric strings. Check every row
		// before allowing SQLite to change a decoded storage class.
		for (int32 I = 0; I < Row.Values.Num(); ++I)
		{
			const auto& Value = Row.Values[I];
			if (!Row.IsShown(I) && Value.Type != EESQLType::Null) return false;
			if (!FSchema::Matches(Guest->Types[I], Value)) return false;
			// SQLite may store a REAL negative zero as integer zero and
			// restore it as positive zero. Read back the actual stored sign.
			if (Value.Type == EESQLType::Real && Value.RealValue == 0 && FMath::IsNegativeOrNegativeZero(Value.RealValue))
				bExactStorage = false;
		}
		for (int32 K = 0; K < Row.Key.Parts.Num(); ++K)
		{
			const int32 I = Guest->KeyOffsets[K];
			if (!Row.IsShown(I) || Row.Values[I].Type == EESQLType::Null || !(Row.Key.Parts[K] == Row.Values[I])) return false;
		}
		Group->Add(&Row);
	}
	return true;
}

FESQLResult FESQLPolicy::Project(const TArray<FESQLTableImage>& Images, const FESQLViewer& Viewer, FESQLProjection& Out) const
{
	return ProjectImpl(Images, nullptr, Viewer, Out);
}

FESQLResult FESQLPolicy::ProjectPinned(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, FESQLProjection& Out) const
{
	return ProjectImpl(Cut.Images, &Cut.Pinned, Viewer, Out);
}

void FESQLPolicy::FView::Charge(const FESQLProjection& Block, int32 Sign)
{
	Count += Sign * Block.Num();
	for (const auto& Row : Block)
	{
		Cells += Sign * (Row.Values.Num() + Row.Key.Parts.Num());
		Bytes += Sign * (ESQL::RowCost(Row.Values, 0, 0) + ESQL::RowCost(Row.Key.Parts, 0, 0));
	}
}

bool FESQLPolicy::IsCurrent(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, const FView& View) const
{
	if (!Plan || View.Plan != Plan) return false;
	for (int32 Table = 0; Table < Plan->Tables.Num(); ++Table)
	{
		const auto* Pin = Cut.Pinned.Find(Plan->Tables[Table].Name);
		if (!Pin || !*Pin || !(*Pin)->Version || (*Pin)->Version != View.TableVersions[Table]) return false;
	}
	return ESQL::Visibility::Same(View.Viewer, Viewer);
}

FESQLResult FESQLPolicy::Update(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, FView& View) const
{
	FESQLProjection Unused;
	return ProjectImpl(Cut.Images, &Cut.Pinned, Viewer, Unused, nullptr, &View);
}

void FESQLPolicy::Adopt(FESQLProjection&& Rows, FView& View)
{
	using namespace ESQL::Visibility;
	int32 Next = 0;
	for (int32 Table = 0; Table < View.Rows.Num(); ++Table)
	{
		// The rows come table by table, in the order of the plan.
		const FString& Name = View.Plan->Tables[Table].Name;
		TArray<TSharedPtr<FESQLProjection>> Blocks;
		Blocks.SetNum(FView::BlockCount);
		auto* Visible = View.Plan->Parents.Contains(Name) ? &View.Visible.FindOrAdd(Name) : nullptr;
		for (; Next < Rows.Num() && Rows[Next].Table.Equals(Name); ++Next)
		{
			if (Visible) Visible->Add(Rows[Next].Key);
			auto& Block = Blocks[ESQL::FReplicaRows::BucketFor(Rows[Next].Key)];
			if (!Block) Block = MakeShared<FESQLProjection>();
			Block->Add(MoveTemp(Rows[Next]));
		}
		for (const auto& Block : Blocks) if (Block) View.Charge(*Block, 1);
		View.Rows[Table] = MakeShared<FBlocks>(Blocks);
	}
	check(Next == Rows.Num());
}

bool FESQLPolicy::Withholds(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, const FESQLProjectedRow& Before,
	const FESQLProjectedRow* After) const
{
	using namespace ESQL::Visibility;
	if (After && (Before.Shown & ~After->Shown)) return true;
	const auto* Rule = Plan->Tables.FindByPredicate([&](const FRelation& Each) { return Each.Name.Equals(Before.Table); });
	const auto* Source = Cut.Images.FindByPredicate([&](const FESQLTableImage& Each) { return Each.Table.Equals(Before.Table); });
	const auto Pin = Cut.Pinned.FindRef(Before.Table);
	// Stay on the safe side for copied images and for a layout that the plan did not compile.
	if (!Rule || !Source || !Pin || !Rule->Schema.HasColumnOrder(Source->Columns)) return true;
	// A row that is gone was deleted or moved to another key. Only a public table has no key that hides it.
	if (!After) return !Rule->Kind.Equals(TEXT("everyone")) || !Rule->Owner.IsEmpty() || !Rule->Groups.IsEmpty() || !Rule->RowFlag.IsEmpty();
	// Only an owner or a group can lose a nested field of a visible row. Filter the older text by today's grants.
	if (Rule->Json.IsEmpty() || !Rule->Parent.IsEmpty()) return false;
	const auto* Row = Pin->Find(Before.Key);
	TSet<FString> Grants;
	if (!Row || !AllowsRow(*Rule, Viewer, Rule->Layout.Offsets, *Row, {}, Grants)) return true;
	for (int32 I = 0; I < Rule->Layout.Fields.Num(); ++I)
	{
		const auto* Path = Rule->Layout.Fields[I].Path;
		if (!Path || !Before.IsShown(I) || Before.Values[I] == After->Values[I]) continue;
		FESQLValue Allowed;
		if (!Path->Project(Before.Values[I].TextValue, Grants, Allowed) || !(Allowed == Before.Values[I])) return true;
	}
	return false;
}

FESQLResult FESQLPolicy::ProjectImpl(const TArray<FESQLTableImage>& Images, const ESQL::FReplicaView* Pinned,
	const FESQLViewer& Viewer, FESQLProjection& Out, TFunctionRef<bool(const FESQLProjectedRow&)>* Emit, FView* View) const
{
	using namespace ESQL::Visibility;
	constexpr int32 BlockCount = FView::BlockCount;
	Out.Reset();
	if (!Plan) return Invalid(TEXT("Compile guest policies first."));
	FESQLProjection Result;
	TMap<FString, TSet<FESQLKey>> Local;
	auto& Visible = View ? View->Visible : Local;
	// Parents that show other keys than in the last update. Their dependents need a new decision for every row.
	TSet<FString> Moved;
	bool bReuse = false;
	if (View)
	{
		View->bNewLayout = View->Plan && View->Plan != Plan && !View->Plan->GuestSchema.Equals(Plan->GuestSchema);
		if (View->Plan != Plan)
		{
			const bool bNewLayout = View->bNewLayout;
			*View = {};
			View->bNewLayout = bNewLayout;
			View->Plan = Plan;
			View->TableVersions.SetNumZeroed(Plan->Tables.Num());
			View->BlockVersions.SetNumZeroed(Plan->Tables.Num() * BlockCount);
			FBlocks Empty;
			Empty.SetNum(BlockCount);
			View->Rows.Init(MakeShared<FBlocks>(MoveTemp(Empty)), Plan->Tables.Num());
		}
		// Another identity or group can admit any row. Visit them all then, but keep the blocks that stay equal.
		else bReuse = Same(View->Viewer, Viewer);
		if (!bReuse) View->Viewer = Viewer;
	}
	for (int32 Table = 0; Table < Plan->Tables.Num(); ++Table)
	{
		const auto& Rule = Plan->Tables[Table];
		const bool bParentMoved = Moved.Contains(Rule.Parent);
		if (View)
		{
			const auto* Pin = Pinned->Find(Rule.Name);
			const uint64 Newest = Pin && *Pin ? (*Pin)->Version : 0;
			const bool bSame = bReuse && Newest && View->TableVersions[Table] == Newest && !bParentMoved;
			View->TableVersions[Table] = Newest;
			if (bSame) continue;
		}
		const FESQLTableImage* Source = nullptr;
		for (const auto& Image : Images)
		{
			if (!Image.Table.Equals(Rule.Name)) continue;
			if (Source) return Invalid(TEXT("Repeated image for ") + Rule.Name);
			Source = &Image;
		}
		if (!Source || (!Source->Keys.IsEmpty() && Source->Keys != Rule.Schema.Keys))
			return Invalid(TEXT("Missing image or wrong key for ") + Rule.Name);
		TOptional<FSourceLayout> Alternate;
		if (!Rule.Schema.HasColumnOrder(Source->Columns))
		{
			// Public images may reorder columns or include additional private ones.
			if (auto Status = Rule.Resolve(Source->Columns, Alternate.Emplace()); !Status.IsSuccess()) return Status;
		}
		const auto& Layout = Alternate.IsSet() ? Alternate.GetValue() : Rule.Layout;
		const auto& Fields = Layout.Fields;
		const int32 OwnerIndex = Layout.OwnerIndex;
		const auto* Pin = Pinned ? Pinned->Find(Rule.Name) : nullptr;
		if (Pin && (!Pin->IsValid() || !Source->Rows.IsEmpty())) return Invalid(TEXT("Invalid pinned image."));
		const auto* Rows = Pin ? Pin->Get() : nullptr;
		int64 Count = Source->Rows.Num();
		if (Rows)
		{
			// An update visits few buckets. Do not touch all of them just to count.
			if (bReuse) Count = Rows->Count;
			else
				for (const auto& Bucket : Rows->Buckets)
					if (Bucket) Count += Bucket->Num();
			if (Count != Rows->Count) return Invalid(TEXT("Mismatched pinned row count."));
		}
		if (Count > MAX_int32 - Result.Num()) return Invalid(TEXT("Invalid source row count."));
		if (!Emit && !View && Rule.bSimple && !Rule.bOwnerOnly) Result.Reserve(Result.Num() + int32(Count));
		FESQLProjectedRow Scratch;
		if (Emit) Scratch.Table = Rule.Name;
		// Pinned buckets already index every key uniquely. Only parents need a
		// second set to distinguish visible keys from withheld ones for same_as.
		auto* Seen = !Rows || Plan->Parents.Contains(Rule.Name) ? &Visible.FindOrAdd(Rule.Name) : nullptr;
		if (Seen) Seen->Reserve(int32(Count));
		TSet<FString> Grants;
		FString Error;
		const auto Reject = [&](FString Reason) { Error = MoveTemp(Reason); return false; };
		const auto Append = [&](const TArray<FESQLValue>& Row, const FESQLKey* IndexedKey) -> bool
		{
			if (Row.Num() != Source->Columns.Num()) return Reject(TEXT("Incomplete source row."));
			for (const auto& Field : Layout.Checks)
				if (!FSchema::Matches(Field.Type, Row[Field.Offset]))
					return Reject(TEXT("Source type mismatch in ") + Rule.Name + TEXT(".") + Source->Columns[Field.Offset]);
			uint64 Mask = Rule.PublicMask;
			if (Rule.bSimple)
			{
				const bool bOwner = OwnerIndex != INDEX_NONE && !Viewer.Player.IsEmpty() &&
					Row[OwnerIndex].Type == EESQLType::Text && Row[OwnerIndex].TextValue.Equals(Viewer.Player);
				if (Rule.bOwnerOnly && !bOwner) return true;
				if (bOwner) Mask |= Rule.OwnerMask;
			}
			else
			{
				Grants.Reset();
				if (!AllowsRow(Rule, Viewer, Layout.Offsets, Row, Visible, Grants)) return true;
			}
			// A synchronous wire sink consumes this row before the next one.
			// Reset all slots, including previously visible private cells.
			auto& Projected = Emit ? Scratch : Result.AddDefaulted_GetRef();
			if (Emit)
			{
				Projected.Key.Parts.Reset();
				Projected.Values.Reset();
				Projected.Shown = 0;
			}
			else Projected.Table = Rule.Name;
			Projected.Key.Parts.Reserve(Layout.KeyOffsets.Num());
			for (int32 Offset : Layout.KeyOffsets)
			{
				const auto& Key = Row[Offset];
				if (Key.Type == EESQLType::Null) return Reject(TEXT("Empty key for ") + Rule.Name);
				Projected.Key.Parts.AddDefaulted_GetRef().InitFromCell(Key);
			}
			if (IndexedKey && !(*IndexedKey == Projected.Key)) return Reject(TEXT("Mismatched pinned key for ") + Rule.Name);
			if (Seen)
			{
				bool bDuplicate = false;
				Seen->Add(Projected.Key, &bDuplicate);
				if (bDuplicate) return Reject(TEXT("Ambiguous key for ") + Rule.Name);
			}
			if (Rule.bSimple)
			{
				Projected.Shown = Mask;
				Projected.Values.Reserve(Fields.Num());
				Projected.Values.AddDefaulted(Fields.Num());
				for (int32 I = 0; I < Fields.Num(); ++I)
					if (Mask & (uint64(1) << I)) Projected.Values[I].InitFromCell(Row[Fields[I].Offset]);
				return !Emit || (*Emit)(Projected) || Reject(TEXT("Invalid projected baseline."));
			}
			Projected.Values.SetNum(Fields.Num());
			for (int32 I = 0; I < Fields.Num(); ++I)
			{
				const auto& Field = Fields[I];
				const uint64 Bit = uint64(1) << I;
				if (!Grants.Contains(*Field.Audience)) continue;
				const auto& Value = Row[Field.Offset];
				if (const auto* Path = Field.Path)
				{
					if (Value.Type != EESQLType::Text || !Path->Project(Value.TextValue, Grants, Projected.Values[I])) continue;
				}
				else Projected.Values[I].InitFromCell(Value);
				Projected.Shown |= Bit;
			}
			return !Emit || (*Emit)(Projected) || Reject(TEXT("Invalid projected baseline."));
		};
		// Keep the earlier block if this viewer sees no difference. Two cuts that share it need no comparison.
		TSharedPtr<FBlocks> Edited;
		const auto Replace = [&](int32 Index, FESQLProjection& Fresh)
		{
			const auto& Known = Edited ? *Edited : *View->Rows[Table];
			const auto Block = Known[Index];
			bool bKeys = (Block ? Block->Num() : 0) == Fresh.Num();
			bool bEqual = bKeys;
			for (int32 I = 0; bKeys && I < Fresh.Num(); ++I)
			{
				const auto& Old = (*Block)[I];
				bKeys = Old.Key == Fresh[I].Key;
				bEqual = bEqual && bKeys && Old.Shown == Fresh[I].Shown && Old.Key.Parts == Fresh[I].Key.Parts &&
					!ESQLChangedColumns(Old.Values, Fresh[I].Values);
			}
			if (Seen && !bKeys) Moved.Add(Rule.Name);
			if (!bEqual)
			{
				if (Block) View->Charge(*Block, -1);
				View->Charge(Fresh, 1);
				if (!Edited) Edited = MakeShared<FBlocks>(Known);
				auto& Target = (*Edited)[Index];
				Target.Reset();
				if (!Fresh.IsEmpty()) Target = MakeShared<FESQLProjection>(MoveTemp(Fresh));
			}
			Fresh.Reset();
		};
		const bool bBlocks = View && !Emit;
		if (Rows)
		{
			// A block is every bucket with the same index modulo the number of blocks.
			const int32 NumBuckets = Rows->Buckets.Num();
			TArray<FOrdered> Items;
			for (int32 Index = 0; Index < BlockCount; ++Index)
			{
				if (View)
				{
					// Numbers only grow, so the newest one of a block stands for all of its buckets.
					uint64 Newest = 0;
					for (int32 I = Index; Rows->Version && I < NumBuckets; I += BlockCount) Newest = FMath::Max(Newest, Rows->Versions[I]);
					auto& Version = View->BlockVersions[Table * BlockCount + Index];
					const bool bSame = bReuse && Rows->Version && Version == Newest && !bParentMoved;
					Version = Newest;
					if (bSame) continue;
					if (bBlocks && Seen)
						if (const auto& Block = (*View->Rows[Table])[Index])
							for (const auto& Row : *Block) Seen->Remove(Row.Key);
				}
				Items.Reset();
				for (int32 I = Index; I < NumBuckets; I += BlockCount)
				{
					if (!Rows->Buckets[I]) continue;
					for (const auto& Item : *Rows->Buckets[I])
					{
						const uint32 Hash = GetTypeHash(Item.Key);
						if (Rows->IndexOf(Hash) != I) return Invalid(TEXT("Misplaced pinned key for ") + Rule.Name);
						Items.Add({FOrdered::Mix(Hash), &Item});
					}
				}
				Items.Sort();
				if (bBlocks && Rule.bSimple && !Rule.bOwnerOnly) Result.Reserve(Items.Num());
				for (const auto& Item : Items)
					if (!Append(Item.Item->Value, &Item.Item->Key)) return Invalid(Error);
				if (bBlocks) Replace(Index, Result);
			}
		}
		else
		{
			if (bBlocks) Seen->Reset();
			for (const auto& Row : Source->Rows)
				if (!Append(Row, nullptr)) return Invalid(Error);
			if (bBlocks)
			{
				// Copied images have no numbers. Visit every row, and still share the blocks that stay equal.
				TArray<FESQLProjection> Blocks;
				Blocks.SetNum(BlockCount);
				for (auto& Row : Result) Blocks[ESQL::FReplicaRows::BucketFor(Row.Key)].Add(MoveTemp(Row));
				Result.Reset();
				for (int32 Index = 0; Index < BlockCount; ++Index)
				{
					View->BlockVersions[Table * BlockCount + Index] = 0;
					Replace(Index, Blocks[Index]);
				}
			}
		}
		if (Edited) View->Rows[Table] = Edited;
	}
	Out = MoveTemp(Result);
	return {};
}
