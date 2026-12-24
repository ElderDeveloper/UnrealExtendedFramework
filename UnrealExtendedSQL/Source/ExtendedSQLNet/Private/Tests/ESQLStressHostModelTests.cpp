// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressHostWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Dom/JsonValue.h"
#include "Hash/CityHash.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"

// A random world, random policies, several viewers and a transport that loses connections. The expected view of each
// viewer comes from the rules and the rows below. It shares no code with the policy compiler or the projection.
namespace ESQL::HostModel
{
	using HostStress::Await;

	/** An own small document, so the nested filter is checked against something other than itself. */
	struct FNode
	{
		EJson Type = EJson::Null;
		FString Atom;
		int32 Token = 0;
		TArray<FString> Names;
		TArray<FNode> Items;

		void Add(const FString& Name, FNode Item) { Names.Add(Name); Items.Add(MoveTemp(Item)); }
	};

	/** Where a secret lives. Array members share a place, because their position is not an identity. */
	struct FPlace
	{
		/** The row's names, each with the first commit that uses it. A row can move to another key. */
		TArray<TPair<int32, FString>> Rows;
		FString Path;

		/** A viewer judges a secret by the commit it last published, not by what the world did since. */
		const FString& At(int32 Commit) const
		{
			int32 I = Rows.Num() - 1;
			while (I > 0 && Rows[I].Key > Commit) --I;
			return Rows[I].Value;
		}
	};

	struct FTable
	{
		FString Name;
		TArray<FString> Columns, Types;
		int32 NumKeys = 1;
		FString Json, Owner, Crew, Zone, Flag, Parent, Foreign;
		// The random part of the policy.
		FString Kind;
		TMap<FString, FString> Groups, Grants, Nested;
		bool bFlagged = false;
		TMap<FString, TArray<FESQLValue>> Rows;
		TMap<FString, FNode> Documents;

		int32 Column(const FString& Id) const { return Columns.IndexOfByKey(Id); }
		/** No row and no cell of this table can be out of a viewer's sight. */
		bool IsPublic() const { return Kind == TEXT("everyone") && Owner.IsEmpty() && Groups.IsEmpty() && !bFlagged; }
	};

	/** Unreal's string maps ignore case and SQLite's keys do not. Mark each capital. */
	static FString Exact(const FString& Text)
	{
		FString Out;
		for (const TCHAR Each : Text)
		{
			if (FChar::IsUpper(Each)) Out += TEXT('^');
			Out += Each;
		}
		return Out;
	}

	static FString Show(const FESQLValue& Value)
	{
		switch (Value.Type)
		{
		case EESQLType::Integer: return FString::Printf(TEXT("i%lld"), Value.IntegerValue);
		case EESQLType::Real: return FString::Printf(TEXT("r%.17g"), Value.RealValue);
		case EESQLType::Text: return TEXT("t") + Exact(Value.TextValue);
		case EESQLType::Blob: return TEXT("b") + BytesToHex(Value.BlobValue.GetData(), Value.BlobValue.Num());
		default: return TEXT("n");
		}
	}

	static FString RowId(const FString& Table, TConstArrayView<FESQLValue> Key)
	{
		FString Id = Table;
		for (const auto& Part : Key) Id += TEXT("|") + Show(Part);
		return Id;
	}

	struct FView
	{
		/** Canonical text of each visible row. */
		TMap<FString, FString> Rows;
		TSet<int32> Tokens;
		/** Cells the viewer may read now, whatever they hold. */
		TSet<FString> Places;

		uint64 Digest() const
		{
			uint64 Sum = Rows.Num();
			for (const auto& Row : Rows)
			{
				const FString Text = Row.Key + TEXT("=") + Row.Value;
				Sum += CityHash64(reinterpret_cast<const char*>(*Text), Text.Len() * sizeof(TCHAR));
			}
			return Sum;
		}
	};

	struct FModel
	{
		FRandomStream Random;
		TArray<FTable> Tables;
		TArray<FPlace> Places;
		TArray<FString> Players{TEXT("ada"), TEXT("Ada"), TEXT("bo"), TEXT("cy"), TEXT("npc")};
		int32 NextId = 1, Commit = 0;

		explicit FModel(int32 Seed) : Random(Seed) { Places.Add({{{0, FString()}}, FString()}); }

		bool Chance(float Odds) { return Random.FRand() < Odds; }
		template<class T> const T& Pick(const TArray<T>& From) { return From[Random.RandHelper(From.Num())]; }

		FString Token(const FString& Row, const FString& Path, int32* Out = nullptr)
		{
			const int32 Id = Places.Add({{{Commit, Row}}, Path});
			if (Out) *Out = Id;
			// Longer values make transactions of several fragments. Without them a batch leaves in one piece and no
			// revocation ever finds bytes that are still on the host.
			return FString::Printf(TEXT("zq%06xz"), Id) + FString::ChrN(Chance(.3f) ? Random.RandHelper(1500) : 0, TEXT('p'));
		}

		void Describe()
		{
			const auto Add = [&](const TCHAR* Name, TArray<FString> Fields, int32 NumKeys) -> FTable&
			{
				auto& Table = Tables.AddDefaulted_GetRef();
				Table.Name = Name;
				Table.NumKeys = NumKeys;
				for (const auto& Field : Fields)
				{
					FString Column, Type;
					Field.Split(TEXT(":"), &Column, &Type);
					Table.Columns.Add(Column);
					Table.Types.Add(Type);
				}
				return Table;
			};
			Tables.Reserve(8);
			auto& Pilot = Add(TEXT("pilot"), {TEXT("id:TEXT"), TEXT("crew:TEXT"), TEXT("zone:TEXT"), TEXT("credits:INTEGER"),
				TEXT("rating:REAL"), TEXT("badge:BLOB"), TEXT("profile:TEXT"), TEXT("note:TEXT"), TEXT("open:INTEGER")}, 1);
			Pilot.Json = TEXT("profile");
			Pilot.Owner = TEXT("id");
			Pilot.Crew = TEXT("crew");
			Pilot.Zone = TEXT("zone");
			auto& Bag = Add(TEXT("bag"), {TEXT("id:INTEGER"), TEXT("holder:TEXT"), TEXT("crew:TEXT"), TEXT("zone:TEXT"),
				TEXT("label:TEXT"), TEXT("gold:INTEGER"), TEXT("meta:TEXT"), TEXT("open:INTEGER")}, 1);
			Bag.Json = TEXT("meta");
			Bag.Owner = TEXT("holder");
			Bag.Crew = TEXT("crew");
			Bag.Zone = TEXT("zone");
			auto& Item = Add(TEXT("item"), {TEXT("bag:INTEGER"), TEXT("slot:INTEGER"), TEXT("kind:TEXT"), TEXT("amount:INTEGER"),
				TEXT("stamp:TEXT"), TEXT("open:INTEGER")}, 2);
			Item.Parent = TEXT("bag");
			Item.Foreign = TEXT("bag");
			auto& Pouch = Add(TEXT("pouch"), {TEXT("id:TEXT"), TEXT("bag:INTEGER"), TEXT("tag:TEXT"), TEXT("sheet:TEXT"), TEXT("open:INTEGER")}, 1);
			Pouch.Json = TEXT("sheet");
			Pouch.Parent = TEXT("bag");
			Pouch.Foreign = TEXT("bag");
			auto& Gem = Add(TEXT("gem"), {TEXT("id:INTEGER"), TEXT("pouch:TEXT"), TEXT("cut:INTEGER"), TEXT("engraving:TEXT")}, 1);
			Gem.Parent = TEXT("pouch");
			Gem.Foreign = TEXT("pouch");
			auto& Mark = Add(TEXT("mark"), {TEXT("id:ANY"), TEXT("holder:TEXT"), TEXT("value:ANY"), TEXT("memo:TEXT")}, 1);
			Mark.Owner = TEXT("holder");
			Add(TEXT("news"), {TEXT("id:INTEGER"), TEXT("title:TEXT"), TEXT("stage:INTEGER")}, 1);
			for (auto& Table : Tables)
				if (Table.Columns.Contains(TEXT("open"))) Table.Flag = TEXT("open");
			ChooseRules();
		}

		FString Audience(const FTable& Table, bool bPrivate = true)
		{
			TArray<FString> Options{TEXT("everyone"), TEXT("everyone")};
			if (bPrivate) Options.Add(TEXT("server_only"));
			if (Table.Parent.IsEmpty() || Table.Kind != TEXT("same_as"))
			{
				if (!Table.Owner.IsEmpty()) Options.Append({TEXT("owner"), TEXT("owner")});
				for (const auto& Group : Table.Groups) Options.Append({Group.Key, Group.Key});
			}
			return Pick(Options);
		}

		void ChooseRules()
		{
			for (auto& Table : Tables)
			{
				if (!Table.Parent.IsEmpty()) Table.Kind = TEXT("same_as");
				else
				{
					if (!Table.Crew.IsEmpty() && Chance(.8f)) Table.Groups.Add(TEXT("crew"), Chance(.3f) ? TEXT("$owner") : *Table.Crew);
					if (!Table.Zone.IsEmpty() && Chance(.8f)) Table.Groups.Add(TEXT("zone"), Chance(.3f) ? TEXT("$owner") : *Table.Zone);
					TArray<FString> Kinds{TEXT("everyone")};
					if (!Table.Owner.IsEmpty()) Kinds.Append({TEXT("owner"), TEXT("custom")});
					for (const auto& Group : Table.Groups) Kinds.Append({Group.Key, Group.Key});
					Table.Kind = Pick(Kinds);
				}
				if (!Table.Flag.IsEmpty() && Chance(.4f)) Table.bFlagged = true;
				for (int32 I = Table.NumKeys; I < Table.Columns.Num(); ++I)
					Table.Grants.Add(Table.Columns[I], Audience(Table));
				if (Table.Json.IsEmpty()) continue;
				if (Table.Grants[Table.Json] == TEXT("server_only")) Table.Grants[Table.Json] = TEXT("everyone");
				for (const TCHAR* Leaf : {TEXT("rank:string"), TEXT("hp:number"), TEXT("flag:boolean"), TEXT("nil:null"),
					TEXT("tools/[]/id:string"), TEXT("tools/[]/level:number"), TEXT("tools/[]/note:string"), TEXT("perks/{}/on:boolean"),
					TEXT("perks/{}/code:string"), TEXT("stats/mana:number"), TEXT("stats/secret:string"), TEXT("list/[]:string"), TEXT("list/[]:number")})
					if (Chance(.8f)) Table.Nested.Add(Leaf, Audience(Table));
				for (const TCHAR* Branch : {TEXT(":object"), TEXT("tools:array"), TEXT("tools/[]:object"), TEXT("perks:object"),
					TEXT("stats:object"), TEXT("list:array")})
					if (Chance(.25f)) Table.Nested.Add(Branch, Audience(Table, false));
				// At least one leaf keeps the column on the wire.
				Table.Nested.Add(TEXT("rank:string"), TEXT("everyone"));
			}
		}

		static FString Quote(const FString& Text) { return TEXT("\"") + Text + TEXT("\""); }

		FString PolicyJson(const FTable& Table) const
		{
			TArray<FString> Columns, Keys, Grants, Fields, Limits, Groups;
			for (int32 I = 0; I < Table.Columns.Num(); ++I)
			{
				Columns.Add(Quote(Table.Columns[I]));
				if (I < Table.NumKeys) Keys.Add(Quote(Table.Columns[I]));
				else Grants.Add(Quote(Table.Columns[I]) + TEXT(":") + Quote(Table.Grants[Table.Columns[I]]));
			}
			for (const auto& Rule : Table.Nested)
			{
				FString Path, Type;
				Rule.Key.Split(TEXT(":"), &Path, &Type);
				TArray<FString> Parts, Segments;
				Path.ParseIntoArray(Parts, TEXT("/"));
				for (const auto& Part : Parts)
					Segments.Add(Part == TEXT("[]") ? TEXT("null") : Part == TEXT("{}") ? TEXT("{\"any\":\"key\"}") : *Quote(Part));
				(Type == TEXT("object") || Type == TEXT("array") ? Limits : Fields).Add(FString::Printf(
					TEXT("{\"column\":\"%s\",\"path\":[%s],\"type\":\"%s\",\"audience\":\"%s\"}"),
					*Table.Json, *FString::Join(Segments, TEXT(",")), *Type, *Rule.Value));
			}
			FString Scope = TEXT("{\"kind\":") + Quote(Table.Kind);
			if (Table.Kind == TEXT("same_as")) Scope += TEXT(",\"table\":") + Quote(Table.Parent) + TEXT(",\"column\":") + Quote(Table.Foreign);
			else
			{
				if (!Table.Owner.IsEmpty()) Scope += TEXT(",\"owner_column\":") + Quote(Table.Owner);
				for (const auto& Group : Table.Groups) Groups.Add(Quote(Group.Key) + TEXT(":") + Quote(Group.Value));
				if (!Groups.IsEmpty()) Scope += TEXT(",\"group_columns\":{") + FString::Join(Groups, TEXT(",")) + TEXT("}");
				if (Table.Kind == TEXT("custom")) Scope += FString::Printf(
					TEXT(",\"rule\":{\"id\":\"rule_%s\",\"version\":1,\"inputs\":[\"%s\",\"%s\"]}"), *Table.Name, *Table.Columns[0], *Table.Columns[1]);
			}
			return FString::Printf(TEXT("{\"table\":\"%s\",\"version\":1,\"key\":[%s],\"columns\":[%s],\"audience\":%s},")
				TEXT("\"column_audiences\":{%s},\"json_columns\":[%s],\"fields\":[%s],\"branch_limits\":[%s]%s}"),
				*Table.Name, *FString::Join(Keys, TEXT(",")), *FString::Join(Columns, TEXT(",")), *Scope,
				*FString::Join(Grants, TEXT(",")), Table.Json.IsEmpty() ? TEXT("") : *Quote(Table.Json),
				*FString::Join(Fields, TEXT(",")), *FString::Join(Limits, TEXT(",")),
				Table.bFlagged ? TEXT(",\"rows\":\"open = 1\"") : TEXT(""));
		}

		/** Depends on the row and on the viewer, so a change of either can admit or revoke it. */
		static bool Custom(const FESQLViewer& Viewer, const FESQLValue& Key, const FESQLValue& Other)
		{
			const FString Zone = Viewer.Groups.FindRef(TEXT("zone"));
			return (GetTypeHash(Show(Key)) + GetTypeHash(Show(Other)) + Zone.Len() + Viewer.Player.Len()) % 3 != 0;
		}

		FESQLResult Compile(FESQLPolicy& Policy) const
		{
			TArray<FString> Documents;
			TArray<FESQLAudienceRule> Rules;
			for (const auto& Table : Tables)
			{
				Documents.Add(PolicyJson(Table));
				if (Table.Kind != TEXT("custom")) continue;
				auto& Rule = Rules.AddDefaulted_GetRef();
				Rule.Id = TEXT("rule_") + Table.Name;
				Rule.Version = 1;
				Rule.Inputs = {Table.Columns[0], Table.Columns[1]};
				Rule.Allows = [](const FESQLViewer& Viewer, TConstArrayView<FESQLValue> Inputs) { return Custom(Viewer, Inputs[0], Inputs[1]); };
			}
			return Policy.Compile(Schema(), Documents, Rules);
		}

		FString Schema() const
		{
			FString Sql;
			for (const auto& Table : Tables)
			{
				TArray<FString> Fields, Keys;
				for (int32 I = 0; I < Table.Columns.Num(); ++I)
				{
					Fields.Add(Table.Columns[I] + TEXT(" ") + Table.Types[I] + (I < Table.NumKeys ? TEXT(" NOT NULL") : TEXT("")));
					if (I < Table.NumKeys) Keys.Add(Table.Columns[I]);
				}
				Sql += FString::Printf(TEXT("CREATE TABLE %s(%s,PRIMARY KEY(%s)) STRICT;"), *Table.Name,
					*FString::Join(Fields, TEXT(",")), *FString::Join(Keys, TEXT(",")));
				for (const FString* Index : {&Table.Owner, &Table.Crew, &Table.Zone, &Table.Foreign})
					if (!Index->IsEmpty() && Table.Column(*Index) >= Table.NumKeys)
						Sql += FString::Printf(TEXT("CREATE INDEX %s_%s ON %s(%s);"), *Table.Name, **Index, *Table.Name, **Index);
			}
			return Sql;
		}

		// ---- Rows ----

		FNode Text(const FString& Row, const FString& Path)
		{
			FNode Node;
			Node.Type = EJson::String;
			Node.Atom = Token(Row, Path, &Node.Token);
			return Node;
		}

		FNode Atom(EJson Type, FString Value)
		{
			FNode Node;
			Node.Type = Type;
			Node.Atom = MoveTemp(Value);
			return Node;
		}

		FNode Document(const FString& Row, const FString& Column)
		{
			const FString Base = Column + TEXT("/");
			FNode Doc;
			Doc.Type = EJson::Object;
			const auto Number = [&]() { return Atom(EJson::Number, Chance(.2f) ? TEXT("9007199254740993") : *LexToString(Random.RandHelper(100))); };
			if (Chance(.8f)) Doc.Add(TEXT("rank"), Chance(.1f) ? Number() : Text(Row, Base + TEXT("rank")));
			if (Chance(.7f)) Doc.Add(TEXT("hp"), Number());
			if (Chance(.5f)) Doc.Add(TEXT("flag"), Atom(EJson::Boolean, Chance(.5f) ? TEXT("true") : TEXT("false")));
			if (Chance(.3f)) Doc.Add(TEXT("nil"), Atom(EJson::Null, TEXT("null")));
			if (Chance(.4f)) Doc.Add(TEXT("unlisted"), Text(Row, Base + TEXT("unlisted")));
			if (Chance(.7f))
			{
				FNode Tools;
				Tools.Type = EJson::Array;
				for (int32 I = Random.RandHelper(4); I > 0; --I)
				{
					FNode Tool;
					Tool.Type = EJson::Object;
					if (Chance(.8f)) Tool.Add(TEXT("id"), Text(Row, Base + TEXT("tools/[]/id")));
					if (Chance(.6f)) Tool.Add(TEXT("level"), Number());
					if (Chance(.6f)) Tool.Add(TEXT("note"), Text(Row, Base + TEXT("tools/[]/note")));
					Tools.Items.Add(MoveTemp(Tool));
				}
				Doc.Add(TEXT("tools"), MoveTemp(Tools));
			}
			if (Chance(.6f))
			{
				FNode Perks;
				Perks.Type = EJson::Object;
				for (const TCHAR* Name : {TEXT("forge"), TEXT("dash"), TEXT("aim")})
				{
					if (Chance(.5f)) continue;
					FNode Perk;
					Perk.Type = EJson::Object;
					if (Chance(.7f)) Perk.Add(TEXT("on"), Atom(EJson::Boolean, TEXT("true")));
					if (Chance(.7f)) Perk.Add(TEXT("code"), Text(Row, Base + TEXT("perks/{}/code")));
					Perks.Add(Name, MoveTemp(Perk));
				}
				Doc.Add(TEXT("perks"), MoveTemp(Perks));
			}
			if (Chance(.6f))
			{
				FNode Stats;
				Stats.Type = EJson::Object;
				if (Chance(.7f)) Stats.Add(TEXT("mana"), Number());
				if (Chance(.7f)) Stats.Add(TEXT("secret"), Text(Row, Base + TEXT("stats/secret")));
				Doc.Add(TEXT("stats"), MoveTemp(Stats));
			}
			if (Chance(.5f))
			{
				FNode List;
				List.Type = EJson::Array;
				for (int32 I = Random.RandHelper(4); I > 0; --I)
					List.Items.Add(Chance(.5f) ? Number() : Text(Row, Base + TEXT("list/[]")));
				Doc.Add(TEXT("list"), MoveTemp(List));
			}
			return Doc;
		}

		static FString Write(const FNode& Node, bool bSort)
		{
			if (Node.Type == EJson::String) return Quote(Node.Atom);
			if (Node.Type != EJson::Object && Node.Type != EJson::Array) return Node.Atom;
			TArray<FString> Parts;
			TArray<int32> Order;
			for (int32 I = 0; I < Node.Items.Num(); ++I) Order.Add(I);
			const bool bObject = Node.Type == EJson::Object;
			if (bObject && bSort) Order.Sort([&](int32 A, int32 B) { return Node.Names[A].Compare(Node.Names[B]) < 0; });
			for (int32 I : Order) Parts.Add((bObject ? Quote(Node.Names[I]) + (bSort ? TEXT(":") : TEXT(" : ")) : FString()) + Write(Node.Items[I], bSort));
			return (bObject ? TEXT("{") : TEXT("[")) + FString::Join(Parts, bSort ? TEXT(",") : TEXT(" , ")) + (bObject ? TEXT("}") : TEXT("]"));
		}

		static const TCHAR* TypeName(EJson Type)
		{
			switch (Type)
			{
			case EJson::String: return TEXT("string");
			case EJson::Number: return TEXT("number");
			case EJson::Boolean: return TEXT("boolean");
			case EJson::Array: return TEXT("array");
			case EJson::Object: return TEXT("object");
			default: return TEXT("null");
			}
		}

		static bool Filter(const FTable& Table, const FNode& In, const FString& Path, const TSet<FString>& Grants, FNode& Out, FView& View)
		{
			const FString* Limit = Table.Nested.Find(Path + TEXT(":") + TypeName(In.Type));
			if (Limit && !Grants.Contains(*Limit)) return false;
			if (In.Type != EJson::Object && In.Type != EJson::Array)
			{
				if (!Limit) return false;
				Out = In;
				if (In.Token) View.Tokens.Add(In.Token);
				return true;
			}
			Out.Type = In.Type;
			for (int32 I = 0; I < In.Items.Num(); ++I)
			{
				const FString Step = In.Type == EJson::Array ? TEXT("[]") : Path == TEXT("perks") ? TEXT("{}") : *In.Names[I];
				FNode Child;
				if (!Filter(Table, In.Items[I], Path.IsEmpty() ? Step : Path + TEXT("/") + Step, Grants, Child, View)) continue;
				if (In.Type == EJson::Object) Out.Names.Add(In.Names[I]);
				Out.Items.Add(MoveTemp(Child));
			}
			return !Out.Items.IsEmpty();
		}

		/** Every nested path of a type the viewer may read, with all of its limits. */
		static bool MayRead(const FTable& Table, const FString& Path, const TSet<FString>& Grants)
		{
			const FString* Leaf = Table.Nested.Find(Path + TEXT(":string"));
			if (!Leaf || !Grants.Contains(*Leaf)) return false;
			FString Rest = Path;
			for (;;)
			{
				int32 Slash = INDEX_NONE;
				Rest.FindLastChar(TEXT('/'), Slash);
				const FString Child = Rest;
				Rest = Slash == INDEX_NONE ? FString() : Rest.Left(Slash);
				const bool bArray = Child.EndsWith(TEXT("[]"));
				const FString* Limit = Table.Nested.Find(Rest + (bArray ? TEXT(":array") : TEXT(":object")));
				if (Limit && !Grants.Contains(*Limit)) return false;
				if (Rest.IsEmpty()) return true;
			}
		}

		FView Expect(const FESQLViewer& Viewer, const FESQLPolicy& Policy) const
		{
			FView View;
			TMap<FString, TSet<FString>> Seen;
			// Parents are declared before their dependents.
			for (const auto& Table : Tables)
			{
				auto& Visible = Seen.Add(Table.Name);
				const auto* Sent = Policy.Columns.Find(Table.Name);
				for (const auto& Pair : Table.Rows)
				{
					const auto& Row = Pair.Value;
					const auto Cell = [&](const FString& Id) -> const FESQLValue& { return Row[Table.Column(Id)]; };
					if (Table.bFlagged && !(Cell(Table.Flag) == FESQLValue::Integer(1))) continue;
					TSet<FString> Grants{TEXT("everyone")};
					if (Table.Kind == TEXT("same_as"))
					{
						if (Cell(Table.Foreign).Type == EESQLType::Null || !Seen[Table.Parent].Contains(Show(Cell(Table.Foreign)))) continue;
					}
					else
					{
						const FString Owner = Table.Owner.IsEmpty() ? FString() : Cell(Table.Owner).TextValue;
						if (!Owner.IsEmpty() && Owner.Equals(Viewer.Player, ESearchCase::CaseSensitive)) Grants.Add(TEXT("owner"));
						for (const auto& Group : Table.Groups)
						{
							const FString Mine = Viewer.Groups.FindRef(Group.Key);
							FString Row_;
							if (Group.Value != TEXT("$owner")) Row_ = Cell(Group.Value).TextValue;
							else if (const auto* Of = Viewer.OwnerGroups.Find(FESQLKey({FESQLValue::Text(Owner)}))) Row_ = Of->FindRef(Group.Key);
							if (!Mine.IsEmpty() && Mine.Equals(Row_, ESearchCase::CaseSensitive)) Grants.Add(Group.Key);
						}
						if (Table.Kind == TEXT("custom") ? !Custom(Viewer, Row[0], Row[1]) : !Grants.Contains(Table.Kind)) continue;
					}
					Visible.Add(Show(Row[0]));
					FString Text;
					for (const FString& Id : *Sent)
					{
						const int32 At = Table.Column(Id);
						if (At >= Table.NumKeys && !Grants.Contains(Table.Grants[Id])) { Text += TEXT(",-"); continue; }
						if (Id != Table.Json)
						{
							Text += TEXT(",") + Show(Row[At]);
							View.Places.Add(Pair.Key + TEXT(">") + Id);
							continue;
						}
						for (const auto& Rule : Table.Nested)
						{
							FString Path, Type;
							Rule.Key.Split(TEXT(":"), &Path, &Type);
							if (Type == TEXT("string") && MayRead(Table, Path, Grants)) View.Places.Add(Pair.Key + TEXT(">") + Id + TEXT("/") + Path);
						}
						FNode Shown;
						const auto* Source = Table.Documents.Find(Pair.Key);
						if (Source && Filter(Table, *Source, FString(), Grants, Shown, View)) Text += TEXT(",t") + Exact(Write(Shown, true));
						else Text += TEXT(",-");
					}
					View.Rows.Add(Pair.Key, MoveTemp(Text));
				}
			}
			return View;
		}

		static FView Read(const FESQLProjection& Rows)
		{
			FView View;
			for (const auto& Row : Rows)
			{
				FString Text;
				for (int32 I = 0; I < Row.Values.Num(); ++I)
					Text += TEXT(",") + (Row.IsShown(I) ? Show(Row.Values[I]) : Row.Values[I].Type == EESQLType::Null ? FString(TEXT("-")) : TEXT("leak"));
				View.Rows.Add(RowId(Row.Table, Row.Key.Parts), MoveTemp(Text));
			}
			return View;
		}

		FESQLValue Value(FTable& Table, int32 Column, const FString& Row)
		{
			const FString& Name = Table.Columns[Column];
			const FString& Type = Table.Types[Column];
			if (Name == TEXT("open")) return FESQLValue::Integer(Chance(.75f));
			if (Name == TEXT("crew") || Name == TEXT("zone"))
			{
				if (Chance(.1f)) return FESQLValue::Null();
				static const TArray<FString> Teams{TEXT("orion"), TEXT("Orion"), TEXT("ursa"), TEXT("")};
				return FESQLValue::Text(Pick(Teams));
			}
			if (Name == TEXT("holder")) return Chance(.1f) ? FESQLValue::Null() : FESQLValue::Text(Chance(.05f) ? FString() : Pick(Players));
			if (Name == Table.Foreign)
			{
				const auto& Parent = *Tables.FindByPredicate([&](const FTable& Each) { return Each.Name == Table.Parent; });
				if (Parent.Rows.IsEmpty() || Chance(.05f)) return Type == TEXT("TEXT") ? FESQLValue::Text(TEXT("none")) : FESQLValue::Integer(0);
				TArray<FString> Ids;
				Parent.Rows.GetKeys(Ids);
				return Parent.Rows[Pick(Ids)][0];
			}
			if (Name == Table.Json)
			{
				if (Chance(.05f)) { Table.Documents.Remove(Row); return FESQLValue::Null(); }
				if (Chance(.05f)) { Table.Documents.Remove(Row); return FESQLValue::Text(TEXT("{\"rank\":\"broken\"")); }
				const auto& Doc = Table.Documents.Add(Row, Document(Row, Name));
				return FESQLValue::Text(Write(Doc, false));
			}
			if (Chance(.1f)) return FESQLValue::Null();
			if (Type == TEXT("REAL")) return FESQLValue::Real(Random.RandHelper(1000) / 8.);
			if (Type == TEXT("BLOB"))
			{
				const FString Marker = Token(Row, Name);
				const FTCHARToUTF8 Bytes(*Marker);
				return FESQLValue::Blob(TArray<uint8>(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length()));
			}
			if (Type == TEXT("INTEGER") || (Type == TEXT("ANY") && Chance(.5f)))
			{
				if (Chance(.1f)) return FESQLValue::Integer(Chance(.5f) ? MAX_int64 : MIN_int64);
				return FESQLValue::Integer(Random.RandRange(-70, 70));
			}
			return FESQLValue::Text(Token(Row, Name));
		}

		FESQLValue NewKey(const FTable& Table)
		{
			if (Table.Types[0] == TEXT("TEXT")) return FESQLValue::Text(FString::Printf(TEXT("k_%d"), NextId++));
			if (Table.Types[0] == TEXT("INTEGER") || Chance(.3f)) return FESQLValue::Integer(NextId++);
			return Chance(.5f) ? FESQLValue::Real(NextId++ + .5) : FESQLValue::Text(FString::Printf(TEXT("m_%d"), NextId++));
		}

		void Put(FTable& Table, TArray<FESQLValue> Row, FESQLCommand& Command)
		{
			const FString Id = RowId(Table.Name, MakeArrayView(Row.GetData(), Table.NumKeys));
			auto& Statement = Command.Statements.AddDefaulted_GetRef();
			TArray<FString> Slots;
			for (int32 I = 0; I < Row.Num(); ++I)
			{
				Slots.Add(TEXT(":") + Table.Columns[I]);
				Statement.Parameters.Add(Table.Columns[I], Row[I]);
			}
			Statement.Sql = TEXT("INSERT OR REPLACE INTO ") + Table.Name + TEXT(" VALUES(") + FString::Join(Slots, TEXT(",")) + TEXT(")");
			Table.Rows.Add(Id, MoveTemp(Row));
		}

		void Remove(FTable& Table, const FString& Id, FESQLCommand& Command)
		{
			auto& Statement = Command.Statements.AddDefaulted_GetRef();
			TArray<FString> Where;
			for (int32 I = 0; I < Table.NumKeys; ++I)
			{
				Where.Add(Table.Columns[I] + TEXT("=:") + Table.Columns[I]);
				Statement.Parameters.Add(Table.Columns[I], Table.Rows[Id][I]);
			}
			Statement.Sql = TEXT("DELETE FROM ") + Table.Name + TEXT(" WHERE ") + FString::Join(Where, TEXT(" AND "));
			Table.Rows.Remove(Id);
			Table.Documents.Remove(Id);
		}

		void Insert(FTable& Table, FESQLCommand& Command, const FString* Player = nullptr)
		{
			TArray<FESQLValue> Row;
			for (int32 I = 0; I < Table.NumKeys; ++I)
			{
				if (Table.Columns[I] == Table.Foreign) Row.Add(Value(Table, I, FString()));
				else if (I) Row.Add(FESQLValue::Integer(NextId++));
				else Row.Add(Player ? FESQLValue::Text(*Player) : NewKey(Table));
			}
			const FString Id = RowId(Table.Name, Row);
			for (int32 I = Table.NumKeys; I < Table.Columns.Num(); ++I) Row.Add(Value(Table, I, Id));
			Put(Table, MoveTemp(Row), Command);
		}

		void Edit(FESQLCommand& Command)
		{
			auto& Table = Tables[Random.RandHelper(Tables.Num())];
			const float Odds = Random.FRand();
			if (Table.Rows.Num() < 6 || (Odds < .2f && Table.Rows.Num() < 40)) return Insert(Table, Command);
			TArray<FString> Ids;
			Table.Rows.GetKeys(Ids);
			const FString Id = Pick(Ids);
			const bool bPlayer = Table.Name == TEXT("pilot") && Players.Contains(Table.Rows[Id][0].TextValue);
			if (Odds < .3f && !bPlayer) return Remove(Table, Id, Command);
			auto Row = Table.Rows[Id];
			if (Odds < .4f && !bPlayer)
			{
				// The same contents under another key, for example an item that moves to somebody else's bag.
				const auto Document = Table.Documents.Contains(Id) ? TOptional<FNode>(Table.Documents[Id]) : TOptional<FNode>();
				Remove(Table, Id, Command);
				Row[0] = Table.Columns[0] == Table.Foreign ? Value(Table, 0, FString()) : NewKey(Table);
				if (Table.NumKeys > 1) Row[1] = FESQLValue::Integer(NextId++);
				const FString Moved = RowId(Table.Name, MakeArrayView(Row.GetData(), Table.NumKeys));
				for (auto& Place : Places) if (Place.Rows.Last().Value == Id) Place.Rows.Add({Commit, Moved});
				if (Document) Table.Documents.Add(Moved, *Document);
				return Put(Table, MoveTemp(Row), Command);
			}
			const int32 Column = Random.RandRange(Table.NumKeys, Table.Columns.Num() - 1);
			Row[Column] = Value(Table, Column, Id);
			Put(Table, MoveTemp(Row), Command);
		}

		FESQLViewer Viewer(const FString& Player, const FString& Zone) const
		{
			FESQLViewer Result;
			Result.Player = Player;
			const auto& Pilots = Tables[0];
			for (const auto& Pair : Pilots.Rows)
			{
				const auto& Row = Pair.Value;
				auto& Of = Result.OwnerGroups.Add(FESQLKey({Row[0]}));
				Of.Add(TEXT("crew"), Row[1].TextValue);
				Of.Add(TEXT("zone"), Row[2].TextValue);
				if (!Player.IsEmpty() && Row[0].TextValue.Equals(Player, ESearchCase::CaseSensitive)) Result.Groups.Add(TEXT("crew"), Row[1].TextValue);
			}
			// Set by code, without a commit.
			if (!Zone.IsEmpty()) Result.Groups.Add(TEXT("zone"), Zone);
			return Result;
		}
	};

	struct FPeer
	{
		FString Player, Zone, Scope;
		TUniquePtr<FESQLHostStream> Host = MakeUnique<FESQLHostStream>();
		FESQLStreamClient Guest;
		TArray<TArray<uint8>> Down, Up, Old;
		TArray<uint8> Tail;
		/** Expected views in publication order. A guest may skip some and never goes back. */
		TArray<TPair<int32, uint64>> Cuts;
		FView Latest;
		int32 Published = 0, Reached = 0, Applied = 0, Packets = 0, Baselines = 0, Commit = 0;
		uint64 LastStream = 0;
		bool bConnected = false, bRecovered = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressHostModelTest, "UnrealExtendedSQL.Stress.HostStream.Model",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressHostModelTest::RunTest(const FString&)
{
	using namespace ESQL::HostModel;
	const int32 FirstSeed = ESQL::HostStress::Option(TEXT("-ESQLSeed="), 1);
	const int32 Scale = FMath::Max(1, ESQL::HostStress::Option(TEXT("-ESQLScale="), 1));
	int64 Applies = 0, Packets = 0, Restarts = 0, Reconnects = 0, Interrupted = 0;
	for (int32 Seed = FirstSeed; Seed < FirstSeed + 6 * Scale; ++Seed)
	{
		FModel Model(Seed);
		Model.Describe();
		auto Policy = MakeShared<FESQLPolicy>();
		const auto Compiled = Model.Compile(*Policy);
		if (!TestTrue(FString::Printf(TEXT("Seed %d. Compile random rules. %s"), Seed, *Compiled.Message), Compiled.IsSuccess())) return false;
		ESQL::HostStress::FWorld World;
		TArray<FString> Names;
		for (const auto& Table : Model.Tables) Names.Add(Table.Name);
		const FString Opened = World.Open(Model.Schema(), Names);
		if (!TestTrue(FString::Printf(TEXT("Seed %d. %s"), Seed, *Opened), Opened.IsEmpty())) return false;
		{
			FESQLCommand Command;
			for (const auto& Player : Model.Players) Model.Insert(Model.Tables[0], Command, &Player);
			for (int32 I = 0; I < 60; ++I) Model.Edit(Command);
			const FString Error = World.Commit(MoveTemp(Command));
			if (!TestTrue(FString::Printf(TEXT("Seed %d. Seed rows. %s"), Seed, *Error), Error.IsEmpty())) return false;
		}
		TArray<FPeer> Peers;
		for (const TCHAR* Player : {TEXT("ada"), TEXT("Ada"), TEXT("bo"), TEXT("")}) Peers.AddDefaulted_GetRef().Player = Player;
		int32 Step = 0;
		FString Failure;
		const auto Fail = [&](const FPeer& Peer, const FString& What)
		{
			if (Failure.IsEmpty()) Failure = FString::Printf(TEXT("Seed %d, step %d, viewer '%s', stream %lld. %s"), Seed, Step, *Peer.Player, Peer.Host->Stream(), *What);
			return false;
		};

		const auto Differences = [](const FView& Got, const FView& Want)
		{
			FString Detail;
			for (const auto& Row : Got.Rows)
			{
				const auto* Other = Want.Rows.Find(Row.Key);
				if ((!Other || *Other != Row.Value) && Detail.Len() < 1500)
					Detail += FString::Printf(TEXT(" Got %s=%s, want %s."), *Row.Key, *Row.Value.Left(300), Other ? *Other->Left(300) : TEXT("none"));
			}
			for (const auto& Row : Want.Rows)
				if (!Got.Rows.Contains(Row.Key) && Detail.Len() < 1500) Detail += TEXT(" Missing ") + Row.Key + TEXT(".");
			return Detail;
		};
		// Most tables come pinned. Now and then one comes as a copied image, which the host has to split in another way.
		const auto Capture = [&]() -> TSharedRef<const FESQLResidentCut>
		{
			const auto Pinned = World.Pin();
			if (!Model.Chance(.2f)) return Pinned;
			auto Mixed = MakeShared<FESQLResidentCut>(*Pinned);
			for (auto& Image : Mixed->Images)
			{
				if (!Model.Chance(.4f)) continue;
				for (const auto& Bucket : Mixed->Pinned.FindChecked(Image.Table)->Buckets)
					if (Bucket) for (const auto& Item : *Bucket) Image.Rows.Add(Item.Value);
				Mixed->Pinned.Remove(Image.Table);
			}
			return Mixed;
		};
		const auto Publish = [&](FPeer& Peer, bool bBegin, double Away = 0)
		{
			const auto Cut = Capture();
			const auto Viewer = Model.Viewer(Peer.Player, Peer.Zone);
			Peer.Latest = Model.Expect(Viewer, *Policy);
			Peer.Commit = Model.Commit;
			Peer.Cuts.Add({++Peer.Published, Peer.Latest.Digest()});
			if (Peer.Cuts.Num() > 400) Peer.Cuts.RemoveAt(0, 200);
			FESQLProjection Direct;
			const auto Projected = Policy->ProjectPinned(*Cut, Viewer, Direct);
			const auto Read = FModel::Read(Direct);
			if (!Projected.IsSuccess() || Read.Digest() != Peer.Latest.Digest())
				return Fail(Peer, TEXT("The projection breaks its rules. ") + Projected.Message + Differences(Read, Peer.Latest));
			if (!bBegin)
			{
				const int64 Stream = Peer.Host->Stream();
				const bool bSent = Peer.Host->UnansweredCount() > 0;
				if (!Peer.Host->Publish(Policy, Cut, Viewer)) return Fail(Peer, TEXT("Publish refused"));
				// Leave some requests queued, so that a later one replaces them.
				if (!bSent || Model.Chance(.5f)) return true;
				if (!Await(*Peer.Host)) return Fail(Peer, TEXT("The projection failed"));
				Interrupted += Peer.Host->Stream() != Stream;
				return true;
			}
			Peer.bConnected = true;
			Peer.Tail.Reset();
			return Peer.Host->Begin(Peer.Scope, Policy, Cut, Viewer, Peer.Guest.Stream(), Peer.Guest.Applied(), Away) || Fail(Peer, TEXT("Begin refused"));
		};
		// No text that left the host after a publication may belong to a cell the viewer cannot read any more.
		const auto Inspect = [&](FPeer& Peer, const TArray<uint8>& Packet)
		{
			int32 At = 0;
			FMemory::Memcpy(&At, Packet.GetData() + 17, sizeof(At));
			if (!At) Peer.Tail.Reset();
			const uint64 Stream = ESQL::HostStress::PacketStream(Packet);
			if (Packet[0] == 0x71 && Stream != Peer.LastStream) ++Peer.Baselines;
			Peer.LastStream = Stream;
			TArray<uint8> Text = Peer.Tail;
			Text.Append(Packet.GetData() + 29, Packet.Num() - 29);
			for (int32 I = 0; I + 9 <= Text.Num(); ++I)
			{
				if (Text[I] != 'z' || Text[I + 1] != 'q' || Text[I + 8] != 'z') continue;
				const int32 Token = FParse::HexNumber(*FString::ConstructFromPtrSize(reinterpret_cast<const ANSICHAR*>(Text.GetData() + I + 2), 6));
				if (!Model.Places.IsValidIndex(Token)) return Fail(Peer, TEXT("Unknown token"));
				const auto& Place = Model.Places[Token];
				const FString& Row = Place.At(Peer.Commit);
				const auto* Table = Model.Tables.FindByPredicate([&](const FTable& Each) { return Row.StartsWith(Each.Name + TEXT("|")); });
				if (!Table->IsPublic() && !Peer.Latest.Tokens.Contains(Token) && !Peer.Latest.Places.Contains(Row + TEXT(">") + Place.Path))
					return Fail(Peer, FString::Printf(TEXT("Sent hidden text of %s at %s"), *Row, *Place.Path));
			}
			Peer.Tail = TArray<uint8>(Text.GetData() + FMath::Max(0, Text.Num() - 8), FMath::Min(8, Text.Num()));
			return true;
		};
		const auto Apply = [&](FPeer& Peer, const FESQLProjection& Rows)
		{
			const auto Read = FModel::Read(Rows);
			const uint64 Digest = Read.Digest();
			for (const auto& Cut : Peer.Cuts)
			{
				if (Cut.Key < Peer.Reached || Cut.Value != Digest) continue;
				Peer.Reached = Cut.Key;
				++Peer.Applied;
				return true;
			}
			return Fail(Peer, TEXT("The replica equals no published view.") + Differences(Read, Peer.Latest));
		};
		const auto DeliverDown = [&](FPeer& Peer, int32 Count, bool bReplies = true)
		{
			for (; Count > 0 && !Peer.Down.IsEmpty(); --Count)
			{
				const auto Packet = MoveTemp(Peer.Down[0]);
				Peer.Down.RemoveAt(0);
				TArray<uint8> Receipt, Confirmation;
				const bool bOk = Peer.Guest.Receive(Packet, [&](const FESQLProjection& Rows) { return Apply(Peer, Rows); }, Receipt, Confirmation);
				if (!Failure.IsEmpty()) return false;
				if (!bOk && Confirmation.IsEmpty()) return Fail(Peer, TEXT("The guest refused a packet"));
				if (Peer.Old.Num() < 64) Peer.Old.Add(Packet);
				else Peer.Old[Model.Random.RandHelper(64)] = Packet;
				if (!bReplies) continue;
				if (!Receipt.IsEmpty()) Peer.Up.Add(MoveTemp(Receipt));
				if (!Confirmation.IsEmpty()) Peer.Up.Add(MoveTemp(Confirmation));
			}
			return true;
		};
		const auto DeliverUp = [&](FPeer& Peer, int32 Count)
		{
			for (; Count > 0 && !Peer.Up.IsEmpty(); --Count)
			{
				const auto Reply = MoveTemp(Peer.Up[0]);
				Peer.Up.RemoveAt(0);
				if (!Peer.Host->Acknowledge(Reply)) return Fail(Peer, FString::Printf(TEXT("The host refused reply %d"), Reply[0]));
			}
			return true;
		};
		const auto Pop = [&](FPeer& Peer, int32 Count)
		{
			if (!Await(*Peer.Host)) return Fail(Peer, TEXT("The projection failed"));
			TArray<uint8> Packet;
			for (; Count > 0 && Peer.Host->Pop(Packet); --Count)
			{
				++Peer.Packets;
				if (!Inspect(Peer, Packet)) return false;
				Peer.Down.Add(Packet);
			}
			return true;
		};
		const auto Drain = [&](FPeer& Peer)
		{
			for (int32 Turn = 0; Turn < 4000; ++Turn)
			{
				if (!Pop(Peer, MAX_int32) || !DeliverDown(Peer, MAX_int32) || !DeliverUp(Peer, MAX_int32) || !Await(*Peer.Host)) return Fail(Peer, TEXT("Drain"));
				if (Peer.Down.IsEmpty() && Peer.Up.IsEmpty() && Peer.Host->Idle()) break;
			}
			if (Peer.Guest.Stale() || !Peer.Host->Idle() || Peer.Host->UnansweredCount() || Peer.Host->UnansweredBytes() ||
				Peer.Host->Confirmed() != Peer.Guest.Applied()) return Fail(Peer, FString::Printf(TEXT("The stream does not settle. Stale %d, idle %d, %d messages of %d bytes unanswered, confirmed %lld, applied %lld, guest stream %lld"),
					Peer.Guest.Stale(), Peer.Host->Idle(), Peer.Host->UnansweredCount(), Peer.Host->UnansweredBytes(), Peer.Host->Confirmed(), Peer.Guest.Applied(), Peer.Guest.Stream()));
			if (FModel::Read(Peer.Guest.Rows()).Digest() != Peer.Latest.Digest()) return Fail(Peer, TEXT("The settled replica differs from the projection"));
			return true;
		};
		const auto Disconnect = [&](FPeer& Peer)
		{
			// Some messages were still on their way in each direction.
			DeliverDown(Peer, Model.Random.RandHelper(Peer.Down.Num() + 1), Model.Chance(.5f));
			if (Failure.IsEmpty() && Model.Chance(.5f)) DeliverUp(Peer, Model.Random.RandHelper(Peer.Up.Num() + 1));
			Peer.Down.Reset();
			Peer.Up.Reset();
			Peer.Guest.Disconnect();
			Peer.bConnected = false;
			++Reconnects;
		};

		const int32 Steps = 260;
		for (Step = 0; Step < Steps && Failure.IsEmpty(); ++Step)
		{
			if (Model.Chance(.6f))
			{
				FESQLCommand Command;
				++Model.Commit;
				for (int32 I = Model.Random.RandRange(1, 5); I > 0; --I) Model.Edit(Command);
				if (const FString Error = World.Commit(MoveTemp(Command)); !Error.IsEmpty()) Failure = FString::Printf(TEXT("Seed %d, step %d. %s"), Seed, Step, *Error);
			}
			for (auto& Peer : Peers)
			{
				if (!Failure.IsEmpty()) break;
				if (Model.Chance(.1f)) Peer.Zone = Model.Pick(TArray<FString>{TEXT("orion"), TEXT("Orion"), TEXT("ursa"), TEXT("")});
				if (!Peer.bConnected)
				{
					if (Model.Chance(.3f)) continue;
					if (Peer.Scope.IsEmpty()) Peer.Scope = TEXT("world");
					if (Model.Chance(.1f)) Peer.Host = MakeUnique<FESQLHostStream>();
					if (Model.Chance(.1f)) { Peer.Guest = FESQLStreamClient(); Peer.Old.Reset(); }
					if (Model.Chance(.1f)) { Peer.Scope += TEXT("x"); Peer.Guest.Disconnect(true); }
					// A new session may show an older view until its first publication.
					Publish(Peer, true, Model.Chance(.1f) ? 61 : 1);
					continue;
				}
				for (int32 Turn = Model.Random.RandRange(1, 4); Turn > 0 && Peer.bConnected && Failure.IsEmpty(); --Turn)
				{
					const bool bQuiet = Peer.Host->Idle() && Peer.Down.IsEmpty() && Peer.Up.IsEmpty() && !Peer.Guest.Stale();
					const uint64 Before = Peer.Cuts.Last().Value;
					switch (Model.Random.RandHelper(10))
					{
					case 0: case 1: case 2:
						Publish(Peer, false);
						if (Failure.IsEmpty() && bQuiet && Before == Peer.Latest.Digest())
						{
							TArray<uint8> Packet;
							if (!Await(*Peer.Host) || Peer.Host->Pop(Packet) || !Peer.Host->Idle()) Fail(Peer, TEXT("An unchanged view sends a message"));
						}
						break;
					case 3: case 4: Pop(Peer, Model.Random.RandRange(1, 3)); break;
					case 5: case 6: DeliverDown(Peer, Model.Random.RandRange(1, 12)); break;
					case 7: case 8: DeliverUp(Peer, Model.Random.RandRange(1, 12)); break;
					case 9:
						if (Model.Chance(.25f)) Disconnect(Peer);
						else if (Model.Chance(.3f) && !Peer.Old.IsEmpty())
						{
							// A late copy of anything sent before. The guest ignores it or repeats its answer.
							const auto Copy = Model.Pick(Peer.Old);
							TArray<uint8> Receipt, Confirmation;
							if (Peer.Guest.Receive(Copy, [&](const FESQLProjection&) { return Fail(Peer, TEXT("A stale packet was applied")); }, Receipt, Confirmation))
								for (auto* Reply : {&Receipt, &Confirmation})
									if (!Reply->IsEmpty()) Peer.Up.Add(MoveTemp(*Reply));
						}
						else if (Model.Chance(.2f)) Drain(Peer);
						break;
					}
				}
			}
		}
		for (auto& Peer : Peers)
		{
			if (!Failure.IsEmpty()) break;
			if (!Peer.bConnected) Publish(Peer, true, 1);
			else Publish(Peer, false);
			if (Failure.IsEmpty()) Drain(Peer);
			Applies += Peer.Applied;
			Packets += Peer.Packets;
			Restarts += Peer.Baselines;
		}
		if (!TestTrue(Failure, Failure.IsEmpty())) return false;
	}
	AddInfo(FString::Printf(TEXT("%lld views applied from %lld packets, %lld baselines, %lld reconnects, %lld half sent batches revoked"),
		Applies, Packets, Restarts, Reconnects, Interrupted));
	return true;
}

#endif
