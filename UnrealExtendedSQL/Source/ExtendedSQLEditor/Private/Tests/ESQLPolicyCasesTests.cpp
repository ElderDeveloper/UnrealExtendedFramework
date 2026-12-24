// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLVisibility.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/** Random rules, rows and viewers, and what the game's own policy makes of them. Tools/test_policy_cases.json holds the answers.
 * The HTML editor has a copy of the rules in JavaScript. Tests/test_policy_parity.py runs it on the same file, so both editors show the same.
 * -ESQLPolicyCases=<file> -ESQLPolicyCount=<n> -ESQLPolicySeed=<n> writes another file instead. */
namespace ESQL::Window
{
namespace
{
	const TCHAR* const LeafTexts[] = {TEXT("1"), TEXT("0"), TEXT("-0"), TEXT("1.0"), TEXT("1e5"), TEXT("1E+05"), TEXT("9007199254740993"), TEXT("-12.50"), TEXT("0.1"), TEXT("123456789012345678901234567890"),
		TEXT("true"), TEXT("false"), TEXT("null"), TEXT("\"scout\""), TEXT("\"\""), TEXT("\"\\u0041\\n\\t\\/\""), TEXT("\"\\\"\\\\\""), TEXT("\"\u00e9\U0001F600\""), TEXT("\"\\ud83d\\ude00\""),
		TEXT("\"\\u0001\\b\\f\\r\""), TEXT("\"\\u007f\\u2028\""), TEXT("\"1\"")};
	const TCHAR* const BrokenTexts[] = {TEXT("{"), TEXT("[1,]"), TEXT("{\"rank\":1,}"), TEXT("01"), TEXT("+1"), TEXT(".5"), TEXT("1."), TEXT("1e"), TEXT("-"), TEXT("tru"), TEXT("True"), TEXT("truE"), TEXT("NULL"), TEXT("falsE"), TEXT("1E"), TEXT("1E5E5"), TEXT("NaN"), TEXT("Infinity"),
		TEXT("'rank'"), TEXT("\"a\tb\""), TEXT("\"a\nb\""), TEXT(""), TEXT(" "), TEXT("1 2"), TEXT("[1 2]"), TEXT("[1,,2]"), TEXT("[,1]"), TEXT("{\"rank\" 1}"), TEXT("{\"rank\":}"), TEXT("{rank:1}"), TEXT("{\"rank\":,\"id\":2}"), TEXT("{,\"rank\":1}"), TEXT("{\"rank\":1,,\"id\":2}"), TEXT("{\"rank\"::1}"), TEXT("{\"rank\"}"), TEXT("[1:2]"), TEXT("{\"rank\":1:2}"), TEXT("[\"rank\":1]"), TEXT("{1}"), TEXT("{\"rank\":[}"), TEXT("[{]"), TEXT("{\"rank\":1 \"id\":2}"),
		TEXT("// x\n1"), TEXT("/* x */1"), TEXT("\"\\x\""), TEXT("\"\\u12\""), TEXT("\"open"), TEXT("{\"rank\":1}x"), TEXT("{\"rank\":1}}"), TEXT("[1]]"), TEXT("1]["), TEXT("],["), TEXT("1,2"), TEXT("{\"\":1}"), TEXT("{\"rank\":\"a\",\"Rank\":\"b\"}"),
		TEXT("{\"rank\":\"a\",\"rank\":\"b\"}"), TEXT("{\"stats\":{\"rank\":1,\"RANK\":2},\"rank\":\"a\"}"), TEXT("\uFEFF1"), TEXT("\u00a01"), TEXT("\f1"), TEXT("0x10"), TEXT("1_000"), TEXT("--1"), TEXT("1-1"), TEXT("1.5.2"), TEXT("null null"), TEXT("nulls"), TEXT("{\"rank\":01}")};

	class FCaseMaker
	{
	public:
		explicit FCaseMaker(int32 Seed) : R(Seed) {}

		FString Make()
		{
			const int32 Count = R.RandRange(1, 3);
			for (int32 I = 0; I < Count; ++I) AddTable(I);
			for (FTable& Table : Tables) if (R.FRand() < .92f) Rules.Add(Rule(Table));
			if (!Rules.IsEmpty() && R.FRand() < .3f) Spoil(Rules[R.RandHelper(Rules.Num())]);
			return Answer();
		}

		/** Every malformed and every unusual text as a value of its own and inside of others, with a rule that shows all of it. */
		FString MakeGrammar()
		{
			FTable& Table = Tables.AddDefaulted_GetRef();
			Table.Image.Table = TEXT("bag");
			Table.Image.Columns = {TEXT("id"), TEXT("data")};
			Table.Image.Keys = {TEXT("id")};
			Table.Types = {TEXT("INTEGER"), TEXT("TEXT")};
			Table.Structured = {TEXT("data")};
			TArray<FString> Texts, Fields;
			for (const TCHAR* Text : BrokenTexts) Texts.Add(Text);
			for (const TCHAR* Text : LeafTexts) Texts.Add(Text);
			for (int32 Deep = 61; Deep < 66; ++Deep) Texts.Add(FString::ChrN(Deep, '[') + TEXT("1") + FString::ChrN(Deep, ']'));
			for (const FString& Text : TArray<FString>(Texts)) Texts.Append({TEXT("[") + Text + TEXT("]"), TEXT("{\"rank\":") + Text + TEXT("}"), TEXT("{\"rank\":1,\"id\":") + Text + TEXT("}")});
			for (const FString& Text : Texts) Table.Image.Rows.Add({FESQLValue::Integer(Table.Image.Rows.Num()), FESQLValue::Text(Text)});
			for (const TCHAR* Path : {TEXT(""), TEXT("null"), TEXT("\"rank\""), TEXT("\"id\""), TEXT("null,null"), TEXT("\"rank\",null"), TEXT("\"rank\",\"rank\""), TEXT("\"rank\",\"RANKS\"")})
				for (const TCHAR* Type : {TEXT("string"), TEXT("number"), TEXT("boolean"), TEXT("null")})
					Fields.Add(FString::Printf(TEXT("{\"column\":\"data\",\"path\":[%s],\"type\":\"%s\",\"audience\":\"everyone\"}"), Path, Type));
			Rules.Add(TEXT("{\"table\":\"bag\",\"version\":1,\"key\":[\"id\"],\"columns\":[\"id\",\"data\"],\"audience\":{\"kind\":\"everyone\"},\"column_audiences\":{\"data\":\"everyone\"},\"json_columns\":[\"data\"],\"fields\":[") +
				FString::Join(Fields, TEXT(",")) + TEXT("],\"branch_limits\":[]}"));
			return Answer();
		}

	private:
		FString Answer()
		{
			FString Sql, Out = TEXT("{\"tables\":[");
			TArray<FESQLTableImage> Images;
			for (const FTable& Table : Tables)
			{
				Sql += Ddl(Table);
				Out += (&Table == &Tables[0] ? TEXT("") : TEXT(",")) + Describe(Table);
				Images.Add(Table.Image);
			}
			Out += TEXT("],\"policies\":[");
			TArray<FESQLAudienceRule> Known;
			for (int32 I = 0; I < Rules.Num(); ++I) Out += (I ? TEXT(",") : TEXT("")) + Quote(Rules[I]);
			Known.Add({TEXT("Never"), 1, {TEXT("id")}, [](const FESQLViewer&, TConstArrayView<FESQLValue>) { return false; }});
			FESQLPolicy Policy;
			FESQLPolicyIssue Issue;
			const auto Status = Policy.Compile(Sql, Rules, Known, &Issue);
			if (!Status.IsSuccess())
				return Out + FString::Printf(TEXT("],\"issue\":[%s,%s,%s]}"), *Quote(Issue.Table), *Quote(Issue.Field), *Quote(Issue.Reason));
			Out += TEXT("],\"columns\":{");
			for (const FTable& Table : Tables)
			{
				const auto* Sent = Policy.Columns.Find(Table.Image.Table);
				if (Sent) Out += (Out.EndsWith(TEXT("{")) ? TEXT("") : TEXT(",")) + Quote(Table.Image.Table) + TEXT(":\"") + FString::Join(*Sent, TEXT(",")) + TEXT("\"");
			}
			Out += TEXT("},\"viewers\":[");
			const TArray<FString> Players = {TEXT("ada"), TEXT("bo"), TEXT("ADA"), FString(), TEXT("\u00e9")};
			for (int32 I = 0; I < 3; ++I)
			{
				FESQLViewer Viewer;
				Viewer.Player = Players[R.RandHelper(Players.Num())];
				FString Groups, Owners;
				for (const TCHAR* Name : {TEXT("crew"), TEXT("guild")})
				{
					const FString Id = GroupId();
					if (R.FRand() < .25f) continue;
					Viewer.Groups.Add(Name, Id);
					Groups += (Groups.IsEmpty() ? TEXT("") : TEXT(",")) + Quote(Name) + TEXT(":") + Quote(Id);
				}
				for (const FString& Player : Players)
				{
					const FString Id = GroupId();
					if (Player.IsEmpty() || R.FRand() < .3f) continue;
					Viewer.OwnerGroups.Add(FESQLKey(TArray<FESQLValue>{FESQLValue::Text(Player)}), {{TEXT("crew"), Id}});
					Owners += (Owners.IsEmpty() ? TEXT("") : TEXT(",")) + Quote(Player) + TEXT(":{\"crew\":") + Quote(Id) + TEXT("}");
				}
				FESQLProjection Rows;
				const auto Projected = Policy.Project(Images, Viewer, Rows);
				Out += FString::Printf(TEXT("%s{\"player\":%s,\"groups\":{%s},\"owners\":{%s},\"seen\":{"), I ? TEXT(",") : TEXT(""), *Quote(Viewer.Player), *Groups, *Owners);
				if (!Projected.IsSuccess()) return TEXT("PROJECTION FAILED ") + Projected.Message;
				bool bFirst = true;
				for (const FTable& Table : Tables)
				{
					if (!Policy.Columns.Contains(Table.Image.Table)) continue;
					FSeen Seen;
					Seen.Columns = Policy.Columns.FindChecked(Table.Image.Table);
					for (const FString& Column : Seen.Columns) Seen.Json.Add(Table.Structured.Contains(Column));
					for (const auto& Row : Rows) if (Row.Table == Table.Image.Table) Seen.Rows.Add(Row);
					Out += (bFirst ? TEXT("") : TEXT(",")) + Quote(Table.Image.Table) + TEXT(":[");
					for (int32 Line = 0; Line < Seen.Rows.Num(); ++Line) Out += (Line ? TEXT(",") : TEXT("")) + Quote(Seen.Line(Line));
					Out += TEXT("]");
					bFirst = false;
				}
				Out += TEXT("}}");
			}
			return Out + TEXT("]}");
		}

		struct FTable
		{
			FESQLTableImage Image;
			TArray<FString> Types, Lookups, Structured;
		};
		FRandomStream R;
		TArray<FTable> Tables;
		TArray<FString> Rules;

		template <int32 N> const TCHAR* Pick(const TCHAR* const (&From)[N]) { return From[R.RandHelper(N)]; }
		FString GroupId() { static const TCHAR* const Ids[] = {TEXT("orion"), TEXT("zenith"), TEXT("Orion"), TEXT("")}; return Pick(Ids); }

		void AddTable(int32 Index)
		{
			static const TCHAR* const Names[] = {TEXT("bag"), TEXT("item"), TEXT("note")};
			FTable& Table = Tables.AddDefaulted_GetRef();
			Table.Image.Table = Names[Index];
			const auto Add = [&](const TCHAR* Name, const TCHAR* Type, bool bLookup = false)
			{
				Table.Image.Columns.Add(Name);
				Table.Types.Add(Type);
				if (bLookup) Table.Lookups.Add(Name);
			};
			const bool bPair = R.FRand() < .25f;
			Add(TEXT("id"), R.FRand() < .5f ? TEXT("TEXT") : TEXT("INTEGER"));
			Table.Image.Keys = {TEXT("id")};
			if (bPair) { Add(TEXT("slot"), TEXT("INTEGER")); Table.Image.Keys.Add(TEXT("slot")); }
			if (R.FRand() < .85f) Add(TEXT("owner"), R.FRand() < .95f ? TEXT("TEXT") : TEXT("INTEGER"), R.FRand() < .93f);
			if (R.FRand() < .8f) Add(TEXT("crew_id"), TEXT("TEXT"), R.FRand() < .93f);
			if (R.FRand() < .3f) Add(TEXT("guild_id"), TEXT("TEXT"), true);
			if (Index) Add(TEXT("parent_id"), R.FRand() < .9f ? *Tables[R.RandHelper(Index)].Types[0] : TEXT("BLOB"), R.FRand() < .95f);
			if (R.FRand() < .5f) Add(TEXT("open"), TEXT("INTEGER"));
			if (R.FRand() < .4f) Add(TEXT("weight"), TEXT("REAL"));
			if (R.FRand() < .5f) Add(TEXT("label"), TEXT("TEXT"));
			if (R.FRand() < .2f) Add(TEXT("photo"), TEXT("BLOB"));
			if (R.FRand() < .8f) { Add(TEXT("data"), TEXT("TEXT")); Table.Structured.Add(TEXT("data")); }
			if (R.FRand() < .2f) { Add(TEXT("extra"), TEXT("TEXT")); Table.Structured.Add(TEXT("extra")); }
			for (int32 Row = R.RandRange(0, 6); Row > 0; --Row)
			{
				auto& Values = Table.Image.Rows.AddDefaulted_GetRef();
				for (int32 I = 0; I < Table.Types.Num(); ++I) Values.Add(Value(Table, I, Row));
			}
		}

		FESQLValue Value(const FTable& Table, int32 Column, int32 Row)
		{
			const FString &Name = Table.Image.Columns[Column], &Type = Table.Types[Column];
			if (Name == TEXT("id") || Name == TEXT("parent_id"))
				return Type == TEXT("TEXT") ? FESQLValue::Text(FString::Printf(TEXT("%s%d"), Row % 2 ? TEXT("k") : TEXT("\u00e9"), Row)) : Type == TEXT("BLOB") ? FESQLValue::Null()
					: FESQLValue::Integer(Row == 5 ? MAX_int64 : Row - 2);
			if (Name == TEXT("slot")) return FESQLValue::Integer(Row);
			if (R.FRand() < .12f) return FESQLValue::Null();
			if (Table.Structured.Contains(Name)) return FESQLValue::Text(R.FRand() < .12f ? Broken() : Json(0));
			if (Type == TEXT("INTEGER")) return FESQLValue::Integer(R.RandRange(0, 2));
			if (Type == TEXT("REAL"))
			{
				static const double Numbers[] = {0, 1, -13.75, .1, 1e22, 1e-7, 123456789012345680.0, 1e15, 9999999999999998.0, .0001, 5e-324, 1.7976931348623157e308};
				return FESQLValue::Real(Numbers[R.RandHelper(UE_ARRAY_COUNT(Numbers))]);
			}
			if (Type == TEXT("BLOB")) return FESQLValue::Blob({0, 255, uint8(R.RandHelper(256))});
			static const TCHAR* const Owners[] = {TEXT("ada"), TEXT("bo"), TEXT("ADA"), TEXT(""), TEXT("\u00e9"), TEXT("ada ")};
			static const TCHAR* const Words[] = {TEXT("plain"), TEXT("say \"hi\"\\"), TEXT("two\nlines\t\r"), TEXT("\u00e9\U0001F600"), TEXT(""), TEXT("\x01\x1f\x7f"), TEXT("{\"a\":1}"), TEXT("</script>")};
			return FESQLValue::Text(Name == TEXT("owner") ? FString(Pick(Owners)) : Name.EndsWith(TEXT("_id")) ? GroupId() : FString(Pick(Words)));
		}

		FString Key()
		{
			static const TCHAR* const Names[] = {TEXT("rank"), TEXT("rank"), TEXT("tools"), TEXT("tools"), TEXT("id"), TEXT("id"), TEXT("level"), TEXT("level"), TEXT("stats"), TEXT("stats"), TEXT("Rank"),
				TEXT("a.b"), TEXT("\u00e9"), TEXT("\u00c9"), TEXT("x y"), TEXT("10"), TEXT("9"), TEXT("__proto__"), TEXT("constructor")};
			return Pick(Names);
		}

		FString Space() { return R.FRand() < .9f ? FString() : FString(TEXT(" \n")); }

		FString Json(int32 Depth)
		{
			if (Depth > 3 || R.FRand() < (Depth ? .5f : .08f)) return Space() + Pick(LeafTexts) + Space();
			const bool bList = R.FRand() < .35f;
			FString Out = bList ? TEXT("[") : TEXT("{");
			TSet<FString> Names;
			for (int32 I = R.RandRange(0, 4); I > 0; --I)
			{
				const FString Name = Key();
				// One in twenty objects names a key twice.
				if (!bList && Names.Contains(Name) && R.FRand() < .95f) continue;
				if (Out.Len() > 1) Out += TEXT(",");
				if (!bList) Out += Space() + Quote(Name) + Space() + TEXT(":");
				Names.Add(Name);
				Out += Json(Depth + 1);
			}
			return Space() + Out + (bList ? TEXT("]") : TEXT("}")) + Space();
		}

		FString Broken()
		{
			if (R.FRand() < .1f)
			{
				const int32 Deep = R.RandRange(61, 65);
				return FString::ChrN(Deep, '[') + TEXT("1") + FString::ChrN(Deep, ']');
			}
			return Pick(BrokenTexts);
		}

		/** A place in one of the rows, down to a leaf or to an object or array on the way. */
		bool RealPlace(const FTable& Table, int32 Column, TArray<FString>& Path, FString& Type)
		{
			TArray<TSharedPtr<FJsonValue>> Root;
			if (Table.Image.Rows.IsEmpty()) return false;
			const FString& Text = Table.Image.Rows[R.RandHelper(Table.Image.Rows.Num())][Column].TextValue;
			if (Text.IsEmpty() || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("[") + Text + TEXT("]")), Root) || Root.Num() != 1) return false;
			for (TSharedPtr<FJsonValue> At = Root[0]; At;)
			{
				Type = At->Type == EJson::Object ? TEXT("object") : At->Type == EJson::Array ? TEXT("array") : At->Type == EJson::Number ? TEXT("number") :
					At->Type == EJson::Boolean ? TEXT("boolean") : At->Type == EJson::Null ? TEXT("null") : TEXT("string");
				const bool bStop = R.FRand() < .2f;
				if (At->Type == EJson::Array)
				{
					if (bStop || At->AsArray().IsEmpty()) return true;
					const auto Items = At->AsArray();
					Path.Add(TEXT("null"));
					At = Items[R.RandHelper(Items.Num())];
				}
				else if (At->Type == EJson::Object)
				{
					const auto Object = At->AsObject();
					if (bStop || Object->Values.IsEmpty()) return true;
					TArray<FString> Names;
					for (const auto& Pair : Object->Values) Names.Add(FString(Pair.Key));
					const FString Name = Names[R.RandHelper(Names.Num())];
					Path.Add(R.FRand() < .15f ? FString(TEXT("{\"any\":\"key\"}")) : Quote(Name));
					At = Object->TryGetField(Name);
				}
				else return true;
			}
			return false;
		}

		FString Audience(const TArray<FString>& Usable) { return Usable[R.RandHelper(Usable.Num())]; }

		FString Rule(FTable& Table)
		{
			const auto& Columns = Table.Image.Columns;
			// Now and then a column without an index or of another type, which the compiler must refuse.
			const auto Fits = [&](const TCHAR* Name) { if (Columns.Contains(Name) && R.FRand() < .04f) return true; return Table.Lookups.Contains(Name) && Table.Types[Columns.IndexOfByKey(Name)] == TEXT("TEXT"); };
			const bool bOwner = Fits(TEXT("owner")) && R.FRand() < .85f;
			TArray<FString> Usable = {TEXT("everyone"), TEXT("everyone"), TEXT("everyone"), TEXT("server_only")}, Groups;
			if (bOwner) Usable.Append({TEXT("owner"), TEXT("owner")});
			if (Fits(TEXT("crew_id")) && R.FRand() < .7f) Groups.Add(TEXT("\"crew\":\"crew_id\""));
			else if (bOwner && R.FRand() < .7f) Groups.Add(TEXT("\"crew\":\"$owner\""));
			if (!Groups.IsEmpty()) Usable.Append({TEXT("crew"), TEXT("crew")});
			if (Fits(TEXT("guild_id"))) { Groups.Add(TEXT("\"guild\":\"guild_id\"")); Usable.Add(TEXT("guild")); }
			FString Scope;
			if (Table.Lookups.Contains(TEXT("parent_id")) && R.FRand() < .5f)
			{
				Scope = FString::Printf(TEXT("{\"kind\":\"same_as\",\"table\":\"%s\",\"column\":\"parent_id\"}"), *Tables[R.RandHelper(Tables.Num())].Image.Table);
				Usable = {TEXT("everyone"), TEXT("everyone"), TEXT("server_only")};
			}
			else
			{
				const bool bCustom = R.FRand() < .04f;
				Scope = TEXT("{\"kind\":") + Quote(bCustom ? FString(TEXT("custom")) : Audience(Usable));
				if (bOwner) Scope += TEXT(",\"owner_column\":\"owner\"");
				else if (R.FRand() < .5f) Scope += TEXT(",\"owner_column\":null");
				if (!Groups.IsEmpty() || R.FRand() < .5f) Scope += TEXT(",\"group_columns\":{") + FString::Join(Groups, TEXT(",")) + TEXT("}");
				if (bCustom) Scope += TEXT(",\"rule\":{\"id\":\"Never\",\"version\":1,\"inputs\":[\"id\"]}");
				Scope += TEXT("}");
			}
			TArray<FString> Sent, Gates, Structured, Fields, Limits;
			for (const FString& Column : Columns)
			{
				const bool bKey = Table.Image.Keys.Contains(Column);
				if (!bKey && R.FRand() < .25f) continue;
				Sent.Insert(Quote(Column), R.FRand() < .8f ? Sent.Num() : 0);
				if (bKey) continue;
				Gates.Add(Quote(Column) + TEXT(":") + Quote(Audience(Usable)));
				if (!Table.Structured.Contains(Column)) continue;
				Structured.Add(Quote(Column));
				for (int32 I = R.RandRange(0, 9); I > 0; --I)
				{
					TArray<FString> Path;
					static const TCHAR* const Types[] = {TEXT("string"), TEXT("string"), TEXT("number"), TEXT("number"), TEXT("boolean"), TEXT("null"), TEXT("object"), TEXT("array")};
					FString Type = Pick(Types);
					// A rule means something only where the rows have a value. Most of them name such a place.
					if (R.FRand() < .2f || !RealPlace(Table, Columns.IndexOfByKey(Column), Path, Type))
						for (int32 Part = R.RandRange(0, 3); Part > 0; --Part)
							Path.Add(R.FRand() < .25f ? FString(TEXT("null")) : R.FRand() < .08f ? FString(TEXT("{\"any\":\"key\"}")) : Quote(Key()));
					const FString Entry = FString::Printf(TEXT("{\"column\":\"%s\",\"path\":[%s],\"type\":\"%s\",\"audience\":\"%s\"}"),
						*Column, *FString::Join(Path, TEXT(",")), *Type, *Audience(Usable));
					// A path that is there twice or mixes a name with any key spoils the whole rule. Keep a few of them.
					const FString Place = Entry.Left(Entry.Find(TEXT(",\"audience\"")));
					auto& List = Type == TEXT("object") || Type == TEXT("array") ? Limits : Fields;
					const bool bClash = List.ContainsByPredicate([&](const FString& Other) { return Other.StartsWith(Place + TEXT(",")); }) || Clashes(Column, Path);
					if (bClash && R.FRand() < .985f) continue;
					Used.Add({Column, Path});
					List.Add(Entry);
				}
			}
			Used.Reset();
			TArray<FString> Keys;
			for (const FString& Each : Table.Image.Keys) Keys.Add(Quote(Each));
			FString Rows;
			if (Columns.Contains(TEXT("open")) && R.FRand() < .4f)
			{
				static const TCHAR* const Conditions[] = {TEXT("open = 1"), TEXT("open = 0"), TEXT("open=1"), TEXT(" open =  0 ")};
				Rows = FString(TEXT(",\"rows\":")) + Quote(Pick(Conditions));
			}
			return FString::Printf(TEXT("{\"table\":\"%s\",\"version\":%d,\"key\":[%s],\"columns\":[%s],\"audience\":%s,\"column_audiences\":{%s},\"json_columns\":[%s],\"fields\":[%s],\"branch_limits\":[%s]%s}"),
				*Table.Image.Table, R.RandRange(1, 9), *FString::Join(Keys, TEXT(",")), *FString::Join(Sent, TEXT(",")), *Scope, *FString::Join(Gates, TEXT(",")),
				*FString::Join(Structured, TEXT(",")), *FString::Join(Fields, TEXT(",")), *FString::Join(Limits, TEXT(",")), *Rows);
		}

		TArray<TPair<FString, TArray<FString>>> Used;

		bool Clashes(const FString& Column, const TArray<FString>& Path) const
		{
			for (const auto& Other : Used)
			{
				if (Other.Key != Column) continue;
				for (int32 I = 0; I < FMath::Min(Path.Num(), Other.Value.Num()); ++I)
				{
					const FString &A = Path[I], &B = Other.Value[I];
					if (A.Equals(B, ESearchCase::CaseSensitive)) continue;
					if (A != TEXT("null") && B != TEXT("null") && (A.StartsWith(TEXT("{")) || B.StartsWith(TEXT("{")) || A.Equals(B, ESearchCase::IgnoreCase))) return true;
					break;
				}
			}
			return false;
		}

		/** One mistake, as a person or a merge makes it. */
		void Spoil(FString& Text)
		{
			struct FFault { const TCHAR *From, *To; };
			static const FFault Faults[] = {{TEXT("\"version\":"), TEXT("\"version\":0")}, {TEXT("\"version\":"), TEXT("\"version\":-")}, {TEXT("\"version\":"), TEXT("\"version\":1.5,\"x\":")},
				{TEXT("\"table\":\"bag\""), TEXT("\"table\":\"Bag\"")}, {TEXT("\"key\":[\"id\""), TEXT("\"key\":[\"slot\",\"id\"")}, {TEXT("\"columns\":["), TEXT("\"columns\":[\"bogus\",")},
				{TEXT("\"columns\":["), TEXT("\"columns\":[\"id\",")}, {TEXT("\"json_columns\":["), TEXT("\"json_columns\":[\"id\"],\"y\":[")}, {TEXT("\"fields\":["), TEXT("\"fields\":[{\"column\":\"label\",\"path\":[],\"type\":\"string\",\"audience\":\"everyone\"},")},
				{TEXT("\"fields\":["), TEXT("\"fields\":[7,")}, {TEXT("\"fields\":"), TEXT("\"fields\":null,\"fields2\":")}, {TEXT("\"branch_limits\":["), TEXT("\"branch_limits\":[{\"column\":\"data\",\"path\":[],\"type\":\"string\",\"audience\":\"everyone\"},")},
				{TEXT("\"kind\":\"everyone\""), TEXT("\"kind\":\"guests\"")}, {TEXT("\"kind\":"), TEXT("\"kind\":\"\",\"was\":")}, {TEXT("\"owner_column\":\"owner\""), TEXT("\"owner_column\":\"label\"")}, {TEXT("\"owner_column\":\"owner\""), TEXT("\"owner_column\":null")},
				{TEXT("\"group_columns\":{"), TEXT("\"group_columns\":{\"owner\":\"crew_id\"")}, {TEXT("\"group_columns\":{\"crew\""), TEXT("\"group_columns\":{\"Crew\"")}, {TEXT("\"column_audiences\":{"), TEXT("\"column_audiences\":{\"id\":\"everyone\"")},
				{TEXT("\"audience\":\"everyone\"}"), TEXT("\"audience\":\"pilot:ada\"}")}, {TEXT("\"rows\":\"open"), TEXT("\"rows\":\"label")}, {TEXT("open = 1"), TEXT("open = 2")}, {TEXT("open = 0"), TEXT("open")}, {TEXT("\"any\":\"key\""), TEXT("\"any\":\"item\"")},
				{TEXT("{\"table\""), TEXT("{\"preview_only\":true,\"table\"")}, {TEXT("{\"table\""), TEXT("{\"Table\":\"x\",\"table\"")}, {TEXT("]}"), TEXT("]")}, {TEXT("\"same_as\",\"table\":\"bag\""), TEXT("\"same_as\",\"table\":\"missing\"")}, {TEXT("\"version\":1,\"inputs\":[\"id\"]"), TEXT("\"version\":1,\"inputs\":[\"bogus\"]")}};
			for (int32 Try = 0; Try < 12; ++Try)
			{
				const FFault& Fault = Faults[R.RandHelper(UE_ARRAY_COUNT(Faults))];
				const int32 At = Text.Find(Fault.From, ESearchCase::CaseSensitive);
				if (At == INDEX_NONE) continue;
				Text = Text.Left(At) + Fault.To + Text.Mid(At + FCString::Strlen(Fault.From));
				return;
			}
		}

		static FString Ddl(const FTable& Table)
		{
			TArray<FString> Fields;
			for (int32 I = 0; I < Table.Types.Num(); ++I) Fields.Add(Table.Image.Columns[I] + TEXT(" ") + Table.Types[I]);
			FString Sql = FString::Printf(TEXT("CREATE TABLE %s(%s,PRIMARY KEY(%s)) STRICT;"), *Table.Image.Table, *FString::Join(Fields, TEXT(",")), *FString::Join(Table.Image.Keys, TEXT(",")));
			for (const FString& Column : Table.Lookups) Sql += FString::Printf(TEXT("CREATE INDEX %s_%s ON %s(%s);"), *Table.Image.Table, *Column, *Table.Image.Table, *Column);
			return Sql;
		}

		static FString Describe(const FTable& Table)
		{
			const auto List = [](const TArray<FString>& Names) { TArray<FString> Result; for (const FString& Name : Names) Result.Add(Quote(Name)); return TEXT("[") + FString::Join(Result, TEXT(",")) + TEXT("]"); };
			FString Out = FString::Printf(TEXT("{\"name\":%s,\"columns\":%s,\"types\":%s,\"keys\":%s,\"lookups\":%s,\"rows\":["), *Quote(Table.Image.Table), *List(Table.Image.Columns), *List(Table.Types), *List(Table.Image.Keys), *List(Table.Lookups));
			for (const auto& Row : Table.Image.Rows)
			{
				Out += &Row == &Table.Image.Rows[0] ? TEXT("[") : TEXT(",[");
				for (const auto& Value : Row)
				{
					static const TCHAR* const Types[] = {TEXT("null"), TEXT("integer"), TEXT("real"), TEXT("text"), TEXT("blob")};
					const FString Text = Value.Type == EESQLType::Null ? FString() : Value.Type == EESQLType::Blob ? BytesToHexLower(Value.BlobValue.GetData(), Value.BlobValue.Num()) : Plain(Value);
					Out += FString::Printf(TEXT("%s[\"%s\",%s]"), &Value == &Row[0] ? TEXT("") : TEXT(","), Types[int32(Value.Type)], *Quote(Text));
				}
				Out += TEXT("]");
			}
			return Out + TEXT("]}");
		}
	};

	FString MakeCases(int32 Seed, int32 Count, FString& Problem)
	{
		FString Out = TEXT("[\n");
		for (int32 I = 0; I < Count; ++I)
		{
			const FString Case = I ? FCaseMaker(Seed + I).Make() : FCaseMaker(Seed).MakeGrammar();
			if (Case.StartsWith(TEXT("PROJECTION"))) Problem = Case;
			Out += (I ? TEXT(",\n") : TEXT("")) + Case;
		}
		return Out + TEXT("\n]\n");
	}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLPolicyCasesTest, "UnrealExtendedSQL.Window.Replication.PolicyCases", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLPolicyCasesTest::RunTest(const FString&)
{
	using namespace ESQL::Window;
	FString Path, Problem, Saved;
	int32 Count = 150, Seed = 1;
	const bool bWrite = FParse::Value(FCommandLine::Get(), TEXT("ESQLPolicyCases="), Path);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLPolicyCount="), Count);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLPolicySeed="), Seed);
	const FString Cases = MakeCases(Seed, Count, Problem);
	TestTrue(TEXT("Every compiled case can be projected. ") + Problem, Problem.IsEmpty());
	if (bWrite) return TestTrue(TEXT("Written"), FFileHelper::SaveStringToFile(Cases, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
	if (!TestTrue(TEXT("Read the saved answers"), Plugin && FFileHelper::LoadFileToString(Saved, *(Plugin->GetBaseDir() / TEXT("Tools/test_policy_cases.json"))))) return false;
	TestTrue(TEXT("The runtime still answers as Tools/test_policy_cases.json says. After a wanted change write the file again with -ESQLPolicyCases=<file> and run test_policy_parity.py"),
		Saved.Replace(TEXT("\r\n"), TEXT("\n")).Equals(Cases, ESearchCase::CaseSensitive));
	return !HasAnyErrors();
}

#endif
