// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGWorld.h"
#include "Algo/Count.h"

// Loot tables of the Gameplay editor. Tables name each other in any order, so what is new or has changed goes into one
// publication.
namespace ESG::Content::Loot
{
	static TSharedPtr<FRow> Open(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("loot_roll"));
		Out->SetStringField(TEXT("roll"),TEXT("@new"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("loot>table level"));
		return Out;
	}
	static TSharedPtr<FRow> Times(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("loot_openings"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("loot>table"));
		return Out;
	}

	/** What differs from a level on, with the runtime's names. */
	static void Levels(const FRow& Row, FRow& D, const TCHAR* Fields)
	{
		const auto* All = Obj(Row,TEXT("by_level"));
		if (!All || All->Values.IsEmpty()) return;
		FRow& Out = Ensure(D,TEXT("by_level"));
		for (const auto& Pair : All->Values)
			if (Pair.Value->Type == EJson::Object) Copy(*Pair.Value->AsObject(),Ensure(Out,FString(*Pair.Key)),Fields);
	}
	/** From a level on the least can be more than the most was before. Then it is the most as well. */
	static void Spread(FRow& D, const TCHAR* Least, const TCHAR* Most)
	{
		TArray<int32> Steps;
		if (const auto* All = Obj(D,TEXT("by_level"))) for (const auto& Pair : All->Values) if (int32 Level; LexTryParseString(Level,*Pair.Key)) Steps.Add(Level);
		Steps.Sort();
		double Low = Num(D,Least,1), High = Num(D,Most,Low);
		for (const int32 Step : Steps)
		{
			FRow& Row = Ensure(Ensure(D,TEXT("by_level")),LexToString(Step));
			Low = Num(Row,Least,Low);
			High = Num(Row,Most,High);
			if (High >= Low) continue;
			High = Low;
			Row.SetNumberField(Most,High);
		}
	}
	/** Worth and limits are whole numbers. Nothing that is worth one fits into a rest of a half. */
	static void Floor(FRow& D, const TCHAR* Field)
	{
		if (D.HasField(Field)) D.SetNumberField(Field,FMath::FloorToDouble(Num(D,Field)));
		if (const auto* All = Obj(D,TEXT("by_level")))
			for (const FString& Level : World::SortedKeys(*All)) if (FRow& Row = Ensure(Ensure(D,TEXT("by_level")),Level); Row.HasField(Field)) Row.SetNumberField(Field,FMath::FloorToDouble(Num(Row,Field)));
	}

	static bool Opens(const FValue& V) { return V && V->Type == EJson::Object && Str(*V->AsObject(),TEXT("do")) == TEXT("loot_roll") && Str(*V->AsObject(),TEXT("of"),TEXT("me")) == TEXT("me"); }
	/** The amount of a reward says how many things there are. Whatever else happens with them happens once. */
	static void Amounts(FList& Steps)
	{
		for (auto& V : Steps)
		{
			auto Step = Clone(*V->AsObject());
			for (const TCHAR* Arm : {TEXT("then"),TEXT("else"),TEXT("steps")})
				if (Step->HasTypedField<EJson::Array>(Arm)) { FList Inner = Arr(*Step,Arm); Amounts(Inner); Step->SetArrayField(Arm,Inner); }
			const FString Do = Str(*Step,TEXT("do"));
			if (Do == TEXT("item_take")) Step->SetBoolField(TEXT("use_count"),true);
			else if (!Do.IsEmpty() && Do != TEXT("item_give") && Do != TEXT("rule_each") && !Do.StartsWith(TEXT("loot_"))) Step->SetBoolField(TEXT("use_count"),false);
			V = MakeShared<FJsonValueObject>(Step);
		}
	}

	/** The attribute of a player that bends the chances: the one called fortune, or the first with this tag. */
	static FString Fortune(FScribe& S)
	{
		if (S.Find(TEXT("attribute_def"),TEXT("attribute_id"),TEXT("fortune"))) return TEXT("fortune");
		for (const auto& Row : S.Rows(TEXT("attribute_def")))
			for (const auto& Tag : Arr(*Row,TEXT("tags"))) if (Tag->AsString() == TEXT("fortune")) return Str(*Row,TEXT("attribute_id"));
		return {};
	}

	static void Read(FScribe& S)
	{
		static const FVoice Winning = {{TEXT("me"),TEXT("@issuer")}};
		static const TCHAR* Quantity = TEXT("count_min>min count_max>max count_rolls");
		const FString Luck = Fortune(S);
		const bool bParty = S.Rows(TEXT("loot_entry")).ContainsByPredicate([](const auto& Row) { return Num(*Row,TEXT("party_step")) > 0; });
		// An entry that opens a table beside its other steps gets one of its own, in which all of it comes for certain.
		struct FPart { FString Id, Entry; const FRow* Row; TSharedRef<FRow> Table; };
		TArray<FPart> Parts;
		for (const auto& Row : S.Rows(TEXT("loot_table")))
		{
			const FString Id = Str(*Row,TEXT("loot_table_id"));
			S.At(TEXT("loot_table"),Id);
			FRow& D = S.Define(TEXT("loot_table"),Id,*Row);
			Copy(*Row,D,TEXT("title chance>gate picks_min>picks picks_max>max_picks qualities choose most_value"));
			// Whoever opens it, also from a plan of the game: luck and party are those of the player.
			if (!Luck.IsEmpty()) D.SetStringField(TEXT("fortune_by"),Luck);
			if (bParty) D.SetStringField(TEXT("party_by"),TEXT("party"));
			Levels(*Row,D,TEXT("chance>gate quality_bias times>multiplier picks_min>picks picks_max>max_picks most_value"));
			Spread(D,TEXT("picks"),TEXT("max_picks"));
			Floor(D,TEXT("most_value"));
			if (!IsEmpty(*Row,TEXT("tags"))) S.Miss(TEXT("only_in_the_file"),TEXT("tags"));
			FList Entries;
			TSet<int32> Grades;
			for (const FRow* Entry : S.Of(TEXT("loot_entry"),TEXT("loot_table_id"),Id))
			{
				const FString Name = Str(*Entry,TEXT("loot_entry_id"));
				S.At(TEXT("loot_entry"),Name);
				S.Part(FString::Printf(TEXT("entries[%d]"),Entries.Num()));
				S.Part(TEXT("entries.") + Name);
				auto E = MakeShared<FRow>();
				E->SetStringField(TEXT("id"),Name);
				Copy(*Entry,*E,TEXT("chance weight help_step help_after party_step most_times sort counter>group"));
				if (Num(*Entry,TEXT("party_step")) == 0) E->RemoveField(TEXT("party_step"));
				if (Entry->HasField(TEXT("most_times")) && Str(*Entry,TEXT("times_by")) == TEXT("world")) E->SetStringField(TEXT("scope"),TEXT("world"));
				if (Num(*Row,TEXT("again")) != 0 && Entry->HasField(TEXT("weight"))) E->SetBoolField(TEXT("again"),true);
				if (const auto When = S.WhenIn(*Entry,TEXT("only_when"),Winning)) E->SetObjectField(TEXT("only_when"),When);
				/** What the reward of an entry is, how much of it and what it is worth. */
				auto Reward = [&](FRow& Out, FList Steps)
				{
					Copy(*Entry,Out,Quantity);
					Copy(*Entry,Out,TEXT("quality_min quality_max"));
					if (Num(*Entry,TEXT("count_rolls"),1) == 1) Out.RemoveField(TEXT("count_rolls"));
					if (Num(*Entry,TEXT("value")) > 0) Copy(*Entry,Out,TEXT("value"));
					if (FMath::Frac(Num(*Entry,TEXT("value"))) != 0) S.Refuse(TEXT("whole_number"),TEXT("value"));
					// What is worth too much in all is cut, and not left out.
					Out.SetBoolField(TEXT("divisible"),true);
					Levels(*Entry,Out,&Out == &*E ? TEXT("chance weight count_min>min count_max>max quality_min quality_max value") : TEXT("count_min>min count_max>max quality_min quality_max value"));
					Spread(Out,TEXT("min"),TEXT("max"));
					if (Out.HasField(TEXT("quality_min"))) Spread(Out,TEXT("quality_min"),TEXT("quality_max"));
					Amounts(Steps);
					Out.SetArrayField(TEXT("actions"),Steps);
				};
				auto Nested = [&](FRow& Out, const FRow& Step)
				{
					// A table inside a table belongs to the same opening: one budget, one receipt.
					Out.SetStringField(TEXT("table"),Str(Step,TEXT("loot")));
					Copy(*Entry,Out,Quantity);
					if (Num(*Entry,TEXT("count_rolls"),1) == 1) Out.RemoveField(TEXT("count_rolls"));
					Levels(*Entry,Out,&Out == &*E ? TEXT("chance weight count_min>min count_max>max") : TEXT("count_min>min count_max>max"));
					Spread(Out,TEXT("min"),TEXT("max"));
				};
				for (const TCHAR* Edge : {TEXT("quality_min"),TEXT("quality_max")})
				{
					if (Entry->HasField(Edge)) Grades.Add(int32(Num(*Entry,Edge)));
					if (const auto* All = Obj(*Entry,TEXT("by_level"))) for (const auto& Pair : All->Values) if (const auto* Step = Obj(*All,FString(*Pair.Key)); Step && Step->HasField(Edge)) Grades.Add(int32(Num(*Step,Edge)));
				}
				const auto& All = Arr(*Entry,TEXT("reward"));
				const int32 Tables = Algo::CountIf(All,&Opens);
				if (Tables && Entry->HasField(TEXT("most_times"))) S.Refuse(TEXT("only_its_entries_have_limits"),TEXT("most_times"));
				if (Tables && Tables == All.Num() && Entry->HasField(TEXT("quality_min"))) S.Miss(TEXT("only_its_entries_have_qualities"),TEXT("quality_min"));
				if (Tables == 1 && All.Num() == 1) Nested(*E,*All[0]->AsObject());
				else if (Tables)
				{
					FString Own = Name.Left(58) + TEXT("_parts");
					for (int32 I = 2; S.Find(TEXT("loot_table"),TEXT("loot_table_id"),Own) || Parts.ContainsByPredicate([&](const FPart& P) { return P.Id == Own; }); ++I) Own = Name.Left(55) + TEXT("_parts") + LexToString(I);
					E->SetStringField(TEXT("table"),Own);
					Levels(*Entry,*E,TEXT("chance weight"));
					FList Inside, Others;
					FScribe::FInside In(S,TEXT("reward"));
					for (int32 I = 0; I < All.Num(); ++I)
					{
						const auto& V = All[I];
						FScribe::FInside At(S,I);
						if (!Opens(V)) { Others.Append(S.Steps(V,Winning)); continue; }
						auto One = MakeShared<FRow>();
						One->SetStringField(TEXT("id"),Name.Left(58) + FString::Printf(TEXT("_t%d"),Inside.Num() + 1));
						One->SetNumberField(TEXT("chance"),1);
						One->SetNumberField(TEXT("sort"),Inside.Num() + 1);
						Nested(*One,*V->AsObject());
						Inside.Add(MakeShared<FJsonValueObject>(One));
					}
					if (Others.Num())
					{
						auto One = MakeShared<FRow>();
						One->SetStringField(TEXT("id"),Name.Left(58) + TEXT("_rest"));
						One->SetNumberField(TEXT("chance"),1);
						One->SetNumberField(TEXT("sort"),0);
						Reward(*One,Others);
						Inside.Insert(MakeShared<FJsonValueObject>(One),0);
					}
					auto Whole = MakeShared<FRow>();
					Whole->SetNumberField(TEXT("picks"),0);
					Whole->SetArrayField(TEXT("entries"),Inside);
					if (!IsEmpty(*Row,TEXT("qualities"))) Copy(*Row,*Whole,TEXT("qualities"));
					Parts.Add({Own,Name,Entry,Whole});
				}
				else Reward(*E,S.StepsIn(*Entry,TEXT("reward"),Winning));
				Entries.Add(MakeShared<FJsonValueObject>(E));
			}
			S.At(TEXT("loot_table"),Id);
			if (Entries.IsEmpty()) S.Refuse(TEXT("no_entries"));
			D.SetArrayField(TEXT("entries"),Entries);
			// A quality that the table does not name is as likely as one with the weight one.
			if (D.HasField(TEXT("qualities")) && Grades.Num())
			{
				Grades.Sort([](int32 L, int32 R) { return L < R; });
				const auto Known = Grades.Array();
				for (int32 Grade = Known[0]; Grade <= FMath::Min(Known.Last(),255); ++Grade)
					if (FRow& Odds = Ensure(D,TEXT("qualities")); !Odds.HasField(LexToString(Grade))) Odds.SetNumberField(LexToString(Grade),1);
				for (FPart& Part : Parts) if (Part.Table->HasField(TEXT("qualities"))) Part.Table->SetField(TEXT("qualities"),Clone(D.TryGetField(TEXT("qualities"))));
			}
		}
		static const FRow Nothing;
		for (const FPart& Part : Parts)
		{
			S.At(TEXT("loot_entry"),Part.Entry);
			S.Define(TEXT("loot_table"),Part.Id,Nothing) = *Part.Table;
		}
	}

	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		FRow Next;
		FRow& Tables = Ensure(Next,TEXT("tables"));
		for (const FRecord* Record : All) Tables.SetObjectField(Record->Id,Record->Body());
		if (Do(C,TEXT("loot_publish"),Next)) return true;
		// A refusal names the table first: "tables.chest.entries[2]" or "chest.entries[2]".
		At = INDEX_NONE;
		FString Place = C.Where;
		Place.RemoveFromStart(TEXT("tables."));
		for (int32 I = 0; I < All.Num() && At < 0; ++I)
			if (Place == All[I]->Id || Place.StartsWith(All[I]->Id + TEXT("."),ESearchCase::CaseSensitive))
			{
				At = I;
				C.Where = Place.Mid(All[I]->Id.Len() + 1);
			}
		return false;
	}
}

void RegisterESGLootContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Loot;
	FReader Reader;
	Reader.Tables = TEXT("loot_table(loot_table_id):qualities,by_level,tags loot_entry(loot_entry_id):reward,only_when,by_level");
	Reader.Names = TEXT("loot:loot_table:loot_table");
	Reader.Read = &Own::Read;
	FKind Table;
	Table.Name = TEXT("loot_table");
	Table.Order = 50;
	Table.Install = &Own::Install;
	Table.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("loot"),TEXT("catalog"),Id) != nullptr; };
	Table.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("loot_rename"),{{TEXT("kind"),TEXT("table")},{TEXT("from"),From},{TEXT("to"),To}}); };
	Table.Remove = [](FESGContext& C, const FString& Id) { return Do(C,TEXT("loot_retire_table"),{{TEXT("table"),Id}}); };
	Table.bWhole = true;
	Reader.Kinds = {Table};
	Reader.Actions = {{TEXT("loot_roll"),&Own::Open}};
	Reader.Questions = {{TEXT("loot_times"),&Own::Times}};
	Register(TEXT("loot"),Reader);
}
