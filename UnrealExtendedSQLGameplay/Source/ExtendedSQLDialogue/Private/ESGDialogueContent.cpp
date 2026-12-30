// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "Algo/Count.h"

// Dialogues of the Gameplay editor, with their texts in every language.
namespace ESG::Content::Dialogues
{
	// ---- Words

	static TSharedPtr<FRow> Start(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("dialogue_start"));
		Out->SetStringField(TEXT("session"),TEXT("@new"));
		Copy(A,*Out,TEXT("dialogue"));
		return Out;
	}
	static TSharedPtr<FRow> Finished(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("dialogue_times"));
		Out->SetStringField(TEXT("player"),S.Who(A));
		Copy(A,*Out,TEXT("dialogue"));
		Out->SetStringField(TEXT("event"),TEXT("completed"));
		Out->SetNumberField(TEXT("at_least"),1);
		return Out;
	}

	// ---- Definitions

	/** The names in braces of a text. */
	static TSet<FString> NamesIn(const FString& Text)
	{
		TSet<FString> Out;
		for (int32 At = 0; (At = Text.Find(TEXT("{"),ESearchCase::CaseSensitive,ESearchDir::FromStart,At)) != INDEX_NONE; ++At)
		{
			int32 End = At + 1;
			while (End < Text.Len() && (FChar::IsAlnum(Text[End]) || Text[End] == TEXT('_'))) ++End;
			if (End < Text.Len() && Text[End] == TEXT('}') && End > At + 1) Out.Add(Text.Mid(At + 1,End - At - 1));
		}
		return Out;
	}

	/** One conversation. The page draws ways with conditions behind every kind of node, answers behind answers and ways that
	 * end nowhere. The graph of the runtime has a node of its own for each of these. */
	struct FTalk
	{
		FScribe& S;
		const FRow& Row;
		const FString Id;
		FVoice Voice;
		/** What the words of this conversation stand for: questions, numbers and names of people. */
		FRow Words, Inputs;
		/** Words that are plain text go into the texts themselves, such as the name of a speaker. */
		TMap<FString,FString> Plain;
		TMap<FString,const FRow*> Nodes;
		TArray<FString> Order;
		TMap<FString,TArray<const FRow*>> Ways;
		/** Where the talk can come to, and the lines that are only said by themselves. */
		TSet<FString> Reached, Loose;
		FRow* D = nullptr;

		FTalk(FScribe& InS, const FRow& InRow) : S(InS), Row(InRow), Id(Str(InRow,TEXT("dialogue_id")))
		{
			Voice.Who = {{TEXT("me"),TEXT("@issuer")},{TEXT("leader"),TEXT("@leader")}};
			if (const auto* Speakers = Obj(Row,TEXT("speakers")))
				for (const auto& Pair : Speakers->Values)
				{
					// Whoever starts the talk says which character of the world speaks under this name.
					Voice.Who.Add(FString(*Pair.Key),TEXT("@") + FString(*Pair.Key));
					if (Pair.Value->Type == EJson::Object) Plain.Add(FString(*Pair.Key),Str(*Pair.Value->AsObject(),TEXT("name"),Str(*Pair.Value->AsObject(),TEXT("title"),FString(*Pair.Key))));
				}
			for (const FRow* Node : S.Of(TEXT("dialogue_node"),TEXT("dialogue_id"),Id))
			{
				Order.Add(Str(*Node,TEXT("dialogue_node_id")));
				Nodes.Add(Order.Last(),Node);
			}
			for (const FRow* Edge : S.Of(TEXT("dialogue_edge"),TEXT("dialogue_id"),Id)) Ways.FindOrAdd(Str(*Edge,TEXT("from_node"))).Add(Edge);
			S.At(TEXT("dialogue"),Id);
			D = &S.Define(TEXT("dialogue"),Id,Row);
		}

		// ---- The graph as the page draws it

		FString KindOf(const FString& Node) const
		{
			const FRow* Known = Nodes.FindRef(Node);
			return Known ? Str(*Known,TEXT("kind")) : FString();
		}
		bool IsOption(const FString& Node) const { return KindOf(Node) == TEXT("option"); }
		static FString To(const FRow& Edge) { return Str(Edge,TEXT("to_node")); }
		static bool IsFree(const FRow& Edge) { return IsEmpty(Edge,TEXT("only_when")); }

		/** The ways of one kind out of a node, in their order. */
		TArray<const FRow*> From(const FString& Node, const TCHAR* Kind = TEXT("next")) const
		{
			TArray<const FRow*> Out;
			if (const auto* All = Ways.Find(Node)) for (const FRow* Edge : *All) if (Str(*Edge,TEXT("way"),TEXT("next")) == Kind) Out.Add(Edge);
			return Out;
		}
		/** Answers behind a line are its menu. Behind anything else that simply goes on they are a menu without a text. */
		bool IsMenu(const FString& Node) const
		{
			const auto All = From(Node);
			const int32 Answers = Algo::CountIf(All,[&](const FRow* Edge) { return IsOption(To(*Edge)); });
			const FString Kind = KindOf(Node);
			return Answers && (Kind == TEXT("line") || (Kind != TEXT("check") && Answers == All.Num()));
		}
		/** The ways that can be taken. The first one without a condition hides those behind it. */
		TArray<const FRow*> Open(const FString& Node) const
		{
			auto All = From(Node);
			if (IsMenu(Node)) All.RemoveAll([&](const FRow* Edge) { return !IsOption(To(*Edge)); });
			else if (const int32 First = All.IndexOfByPredicate([](const FRow* Edge) { return IsFree(*Edge); }); First != INDEX_NONE) All.SetNum(First + 1);
			return All;
		}
		/** Where the talk begins: the start at the top of the page that leads anywhere. */
		TArray<FString> Starts() const
		{
			auto Out = Order.FilterByPredicate([&](const FString& Node) { return KindOf(Node) == TEXT("start") && From(Node).Num(); });
			Out.StableSort([&](const FString& L, const FString& R) { return Num(*Nodes[L],TEXT("y")) < Num(*Nodes[R],TEXT("y")); });
			return Out;
		}
		void Walk()
		{
			auto Ahead = Starts();
			const bool bLibrary = Ahead.IsEmpty();
			while (Ahead.Num())
			{
				const FString Node = Ahead.Pop(), Kind = KindOf(Node);
				if (Kind.IsEmpty() || Reached.Contains(Node)) continue;
				Reached.Add(Node);
				for (const FRow* Edge : Open(Node)) Ahead.Add(To(*Edge));
				if (Kind == TEXT("roll") || Kind == TEXT("step")) if (const auto Refused = From(Node,TEXT("refused")); Refused.Num()) Ahead.Add(To(*Refused[0]));
				if (Kind != TEXT("line")) continue;
				for (const FRow* Edge : From(Node,TEXT("interrupt"))) Ahead.Add(To(*Edge));
				if (Nodes[Node]->HasField(TEXT("seconds"))) Ahead.Add(Str(*Nodes[Node],TEXT("late")));
			}
			for (const FString& Node : Order)
			{
				if (Reached.Contains(Node)) continue;
				if (KindOf(Node) == TEXT("line") && (bLibrary || !IsEmpty(*Nodes[Node],TEXT("used_as")) || From(Node).IsEmpty())) Loose.Add(Node);
				else S.Skip(TEXT("dialogue_node"),Node,TEXT("unreachable"));
			}
		}

		// ---- Words and texts

		void ReadWords()
		{
			const auto* All = Obj(Row,TEXT("words"));
			if (All)
				for (const auto& Pair : All->Values)
				{
					FScribe::FInside In(S,TEXT("words"));
					if (Pair.Value->Type == EJson::Object)
					{
						const auto Asked = S.WhenIn(*All,*Pair.Key,Voice);
						if (!Asked) continue;
						for (const TCHAR* Bound : {TEXT("at_least"),TEXT("at_most"),TEXT("is")}) Asked->RemoveField(Bound);
						Words.SetObjectField(Pair.Key,Asked);
					}
					else if (FString Text; Pair.Value->Type == EJson::String && Pair.Value->TryGetString(Text))
					{
						if (Text.StartsWith(TEXT("$")))
						{
							// Whoever starts the talk brings this value along.
							Ensure(Inputs,Text.Mid(1));
							Inputs.SetStringField(Text.Mid(1),TEXT("integer"));
							Ensure(Words,FString(*Pair.Key)).SetStringField(TEXT("local"),Text.Mid(1));
						}
						else Plain.Add(FString(*Pair.Key),Text.Replace(TEXT("{"),TEXT("`{")).Replace(TEXT("}"),TEXT("`}")));
					}
					else Words.SetField(Pair.Key,Pair.Value);
				}
			// The one who leads the talk, by the name that the game has given.
			if (!Words.HasField(TEXT("player")) && !Plain.Contains(TEXT("player"))) Words.SetStringField(TEXT("player"),TEXT("@leader"));
		}
		/** The words that these texts of a node use. */
		void Use(FRow& N, const TArray<const FRow*>& Texts)
		{
			for (const FRow* Text : Texts)
				for (const FString& Name : NamesIn(Str(*Text,TEXT("text"))))
					if (const auto V = Plain.Contains(Name) ? nullptr : Words.TryGetField(Name)) Ensure(N,TEXT("words")).SetField(Name,V);
		}
		FString Filled(FString Text) const
		{
			for (const auto& Pair : Plain) Text.ReplaceInline(*(TEXT("{") + Pair.Key + TEXT("}")),*Pair.Value,ESearchCase::CaseSensitive);
			return Text;
		}
		static bool IsBlank(const FRow& Text) { return Str(Text,TEXT("text")).TrimStartAndEnd().IsEmpty(); }
		TArray<const FRow*> Texts(const FString& Node, const TCHAR* Slot)
		{
			auto All = S.Of(TEXT("dialogue_text"),TEXT("dialogue_node_id"),Node);
			All.RemoveAll([&](const FRow* Text) { return Str(*Text,TEXT("slot"),TEXT("line")) != Slot || IsBlank(*Text); });
			return All;
		}
		void ReadTexts()
		{
			FRow& Out = Ensure(*D,TEXT("texts"));
			for (const FString& Node : Order)
				for (const FRow* Text : S.Of(TEXT("dialogue_text"),TEXT("dialogue_node_id"),Node))
				{
					if (IsBlank(*Text) || (!Reached.Contains(Node) && !Loose.Contains(Node))) continue;
					const FString Name = Str(*Text,TEXT("dialogue_text_id")), Source = Str(*Text,TEXT("text"));
					FRow& Languages = Ensure(Out,Name);
					Languages.SetStringField(TEXT("en"),Filled(Source));
					for (const FRow* Other : S.Of(TEXT("editor_translation"),TEXT("text_key"),TEXT("dialogue/") + Id + TEXT("/") + Name))
					{
						const FString Culture = Str(*Other,TEXT("culture")).ToLower().Replace(TEXT("-"),TEXT("_")), Said = Str(*Other,TEXT("text"));
						if (Culture == TEXT("en") || Said.IsEmpty()) continue;
						const FPlace Back = S.Here();
						S.At(TEXT("editor_translation"),Str(*Other,TEXT("culture")) + TEXT("/") + Str(*Other,TEXT("text_key")));
						// A translation of an earlier text, or one with other words, would say something else.
						const auto Mine = NamesIn(Said), Theirs = NamesIn(Source);
						if (Str(*Other,TEXT("source")) != Source) S.Miss(TEXT("outdated"),TEXT("source"));
						else if (Mine.Num() != Theirs.Num() || !Mine.Includes(Theirs)) S.Miss(TEXT("other_words"),TEXT("text"));
						else Languages.SetStringField(Culture,Filled(Said));
						S.At(*Back.Table,Back.Key,Back.Field);
					}
				}
		}

		// ---- The graph of the runtime

		FRow& Add(const FString& Name, const TCHAR* Kind)
		{
			FRow& N = Ensure(Ensure(*D,TEXT("nodes")),Name);
			N.SetStringField(TEXT("type"),Kind);
			return N;
		}
		/** A name that no node of the page has. */
		FString Extra(const FString& Node, const TCHAR* End)
		{
			const auto* Known = Obj(*D,TEXT("nodes"));
			FString Name = Node.Left(60 - FCString::Strlen(End)) + End;
			for (int32 I = 2; Nodes.Contains(Name) || (Known && Known->HasField(Name)); ++I) Name = Node.Left(56 - FCString::Strlen(End)) + End + LexToString(I);
			return Name;
		}
		/** The talk ends here, because no way is open or a step was refused. It does not count as finished. */
		TMap<FString,FString> Stops;
		FString Stop(const TCHAR* Outcome)
		{
			if (const FString* Known = Stops.Find(Outcome)) return *Known;
			const FString Name = Extra(Id,*(FString(TEXT("_")) + Outcome));
			FRow& N = Add(Name,TEXT("end"));
			N.SetStringField(TEXT("outcome"),Outcome);
			N.SetBoolField(TEXT("leaves"),true);
			return Stops.Add(Outcome,Name);
		}
		TSharedPtr<FRow> When(const FRow& Edge, const FString& Path)
		{
			const FPlace Back = S.Here();
			S.At(TEXT("dialogue_edge"),Str(Edge,TEXT("dialogue_edge_id")));
			S.Part(Path,TEXT("only_when"));
			const auto Out = S.WhenIn(Edge,TEXT("only_when"),Voice);
			S.At(*Back.Table,Back.Key,Back.Field);
			return Out;
		}
		/** The node at the end of a way that nobody chooses. */
		FString Target(const FRow& Edge)
		{
			const FPlace Back = S.Here();
			S.At(TEXT("dialogue_edge"),Str(Edge,TEXT("dialogue_edge_id")));
			// Only a menu can offer an answer.
			if (KindOf(To(Edge)).IsEmpty()) S.Refuse(TEXT("missing_target"),TEXT("to_node"));
			else if (IsOption(To(Edge))) S.Refuse(TEXT("answer_without_a_menu"),TEXT("to_node"));
			S.At(*Back.Table,Back.Key,Back.Field);
			return To(Edge);
		}
		/** The first way whose condition holds. */
		void Choose(const FString& Name, const FString& Node, FRow& N)
		{
			FList Tests;
			for (const FRow* Edge : Open(Node))
			{
				if (IsFree(*Edge)) { N.SetStringField(TEXT("no"),Target(*Edge)); break; }
				auto One = MakeShared<FRow>();
				One->SetNumberField(TEXT("priority"),Tests.Num());
				if (const auto Only = When(*Edge,FString::Printf(TEXT("nodes.%s.tests[%d].when"),*Name,Tests.Num()))) One->SetObjectField(TEXT("when"),Only);
				One->SetStringField(TEXT("to"),Target(*Edge));
				Tests.Add(MakeShared<FJsonValueObject>(One));
			}
			N.SetArrayField(TEXT("tests"),Tests);
			if (!N.HasField(TEXT("no"))) N.SetStringField(TEXT("no"),Stop(TEXT("no_way")));
		}
		/** Where the talk goes on behind a node. */
		void Lead(const FString& Node, FRow& N, const TCHAR* Field = TEXT("next"))
		{
			const auto All = Open(Node);
			if (All.IsEmpty()) return;
			FString Name;
			if (IsMenu(Node))
			{
				Name = Extra(Node,TEXT("_menu"));
				Menu(Name,Node,Add(Name,TEXT("line")));
			}
			else if (IsFree(*All[0])) Name = Target(*All[0]);
			else
			{
				Name = Extra(Node,TEXT("_ways"));
				Choose(Name,Node,Add(Name,TEXT("check")));
			}
			// More nodes may have moved this one.
			N.SetStringField(Field,Name);
		}
		void Menu(const FString& Name, const FString& Node, FRow& N)
		{
			FList Options;
			for (const FRow* Edge : Open(Node)) Options.Add(MakeShared<FJsonValueString>(OptionFor(To(*Edge),Edge)));
			N.SetArrayField(TEXT("options"),Options);
			Copy(Row,N,TEXT("decides"));
		}

		/** The condition of an answer stands on the way to it. Where two menus offer the same answer under other conditions,
		 * each of them gets one of its own. */
		TMap<FString,TArray<TPair<FString,FString>>> Offers;
		FString OptionFor(const FString& Option, const FRow* Edge)
		{
			auto& Known = Offers.FindOrAdd(Option);
			FRow Whole;
			if (Edge && !IsFree(*Edge)) Whole.SetField(TEXT("w"),Edge->TryGetField(TEXT("only_when")));
			const FString Gate = Json(Whole);
			for (const auto& Pair : Known) if (Pair.Value == Gate) return Pair.Key;
			const FString Name = Known.IsEmpty() ? Option : Extra(Option,*FString::Printf(TEXT("_%d"),Known.Num() + 1));
			Known.Emplace(Name,Gate);
			ReadOption(Option,Name,Edge);
			return Name;
		}
		void ReadOption(const FString& Option, const FString& Name, const FRow* Edge)
		{
			const FRow& Node = *Nodes[Option];
			const FPlace Back = S.Here();
			S.At(TEXT("dialogue_node"),Option);
			S.Part(TEXT("nodes.") + Name);
			auto N = MakeShared<FRow>();
			N->SetStringField(TEXT("type"),TEXT("option"));
			Ensure(*D,TEXT("nodes")).SetObjectField(Name,N);
			Copy(Node,*N,TEXT("shows was>_was"));
			TArray<const FRow*> Said;
			for (const TCHAR* Slot : {TEXT("button"),TEXT("locked"),TEXT("says")})
			{
				auto Here = Texts(Option,Slot);
				// Only a line has several versions.
				Here.RemoveAll([&](const FRow* Text)
				{
					if (IsEmpty(*Text,TEXT("only_when"))) return false;
					S.At(TEXT("dialogue_text"),Str(*Text,TEXT("dialogue_text_id")));
					S.Miss(TEXT("only_lines_choose"),TEXT("only_when"));
					S.At(TEXT("dialogue_node"),Option);
					return true;
				});
				// A reason why it is closed means nothing for an answer that never is.
				if (Here.IsEmpty() || (FCString::Strcmp(Slot,TEXT("locked")) == 0 && (!Edge || IsFree(*Edge)))) continue;
				Copy(*Here[0],*N,*(FString(TEXT("dialogue_text_id>")) + Slot));
				Said.Add(Here[0]);
			}
			if (!N->HasField(TEXT("button"))) S.Refuse(TEXT("no_text"));
			Use(*N,Said);
			if (Edge) if (const auto Only = When(*Edge,TEXT("nodes.") + Name + TEXT(".when"))) N->SetObjectField(TEXT("when"),Only);
			const FString Once = Str(Node,TEXT("only_once"),TEXT("no"));
			if (Once != TEXT("no")) N->SetNumberField(TEXT("cap"),1);
			if (Once == TEXT("ever")) N->SetStringField(TEXT("per"),TEXT("listener"));
			Lead(Option,*N);
			S.At(*Back.Table,Back.Key,Back.Field);
		}
		/** The same answer in two menus is still said only once. */
		void Share()
		{
			FRow& All = Ensure(*D,TEXT("nodes"));
			for (const auto& Pair : Offers)
			{
				const FString Once = Str(*Nodes[Pair.Key],TEXT("only_once"),TEXT("no"));
				if (Pair.Value.Num() < 2 || Once == TEXT("no")) continue;
				for (const auto& One : Pair.Value)
				{
					FRow& N = Ensure(All,One.Key);
					if (Once == TEXT("talk"))
					{
						N.SetStringField(TEXT("memory"),Pair.Key);
						N.SetStringField(TEXT("per"),TEXT("session"));
						continue;
					}
					FList Parts;
					if (const auto Only = N.TryGetField(TEXT("when"))) Parts.Add(Only);
					for (const auto& Other : Pair.Value)
					{
						if (Other.Key == One.Key) continue;
						auto Unsaid = MakeShared<FRow>();
						Unsaid->SetStringField(TEXT("ask"),TEXT("dialogue_times"));
						Unsaid->SetStringField(TEXT("node"),Other.Key);
						Unsaid->SetStringField(TEXT("event"),TEXT("answered"));
						Unsaid->SetNumberField(TEXT("at_most"),0);
						Parts.Add(MakeShared<FJsonValueObject>(Unsaid));
					}
					auto Whole = MakeShared<FRow>();
					Whole->SetArrayField(TEXT("all"),Parts);
					N.SetObjectField(TEXT("when"),Whole);
				}
			}
		}

		void Say(const FString& Name, const FRow& Node, FRow& N)
		{
			Copy(Node,N,TEXT("speaker shows"));
			auto Said = Texts(Name,TEXT("line"));
			const FString Picks = Str(Node,TEXT("picks"),TEXT("first"));
			auto IsPlain = [](const FRow* Text) { return IsEmpty(*Text,TEXT("only_when")); };
			// A version with a condition is the better one when it fits, wherever it stands.
			if (Picks == TEXT("first")) Said.StableSort([&](const FRow& L, const FRow& R) { return !IsPlain(&L) && IsPlain(&R); });
			// A line without anything to say is passed over.
			if (!Said.ContainsByPredicate(IsPlain)) N.SetBoolField(TEXT("optional"),true);
			if (Said.Num() == 1 && IsPlain(Said[0])) Copy(*Said[0],N,TEXT("dialogue_text_id>text"));
			else if (Said.Num())
			{
				FList Variants;
				for (const FRow* Text : Said)
				{
					auto One = MakeShared<FRow>();
					Copy(*Text,*One,TEXT("dialogue_text_id>text"));
					const FPlace Back = S.Here();
					const FString Path = FString::Printf(TEXT("nodes.%s.variants[%d]"),*Name,Variants.Num());
					S.At(TEXT("dialogue_text"),Str(*Text,TEXT("dialogue_text_id")));
					S.Part(Path);
					S.Part(Path + TEXT(".when"),TEXT("only_when"));
					if (const auto Only = S.WhenIn(*Text,TEXT("only_when"),Voice)) One->SetObjectField(TEXT("when"),Only);
					S.At(*Back.Table,Back.Key,Back.Field);
					if (Picks == TEXT("random")) Copy(*Text,*One,TEXT("weight"));
					Variants.Add(MakeShared<FJsonValueObject>(One));
				}
				N.SetArrayField(TEXT("variants"),Variants);
				N.SetStringField(TEXT("picks"),Picks);
			}
			Use(N,Said);
			if (!IsEmpty(Node,TEXT("used_as"))) Copy(Node,N,TEXT("used_as>_used_as"));
		}
		/** An answer that time or a change gives counts like one that was pressed. */
		FString Given(const FString& Line, const FString& To_)
		{
			if (!IsOption(To_)) return To_;
			const auto All = From(Line);
			const auto* Offered = All.FindByPredicate([&](const FRow* Edge) { return To(*Edge) == To_; });
			return OptionFor(To_,Offered ? *Offered : nullptr);
		}
		void Line(const FString& Name, const FRow& Node, FRow& N)
		{
			Say(Name,Node,N);
			if (IsMenu(Name)) Menu(Name,Name,N);
			else Lead(Name,N);
			Copy(Row,N,TEXT("decides"));
			FList Interrupts;
			for (const FRow* Edge : From(Name,TEXT("interrupt")))
			{
				auto One = MakeShared<FRow>();
				One->SetNumberField(TEXT("priority"),Interrupts.Num());
				if (const auto Only = When(*Edge,FString::Printf(TEXT("nodes.%s.interrupts[%d].when"),*Name,Interrupts.Num()))) One->SetObjectField(TEXT("when"),Only);
				One->SetStringField(TEXT("to"),Given(Name,To(*Edge)));
				Interrupts.Add(MakeShared<FJsonValueObject>(One));
			}
			if (Interrupts.Num()) N.SetArrayField(TEXT("interrupts"),Interrupts);
			if (!Node.HasField(TEXT("seconds"))) return;
			// Without a way for being too late a line goes on, and answers simply stay.
			const FString Late = Str(Node,TEXT("late")), Then = Nodes.Contains(Late) ? Given(Name,Late) : Str(N,TEXT("next"));
			if (Then.IsEmpty()) return S.Miss(TEXT("nothing_when_late"),TEXT("seconds"));
			N.SetNumberField(TEXT("timeout"),FMath::Max<int64>(1,Ms(Num(Node,TEXT("seconds")))));
			N.SetStringField(TEXT("late"),Then);
		}

		void Roll(const FString& Name, const FRow& Node, FRow& N)
		{
			const FRow Free;
			const FRow* Die = Obj(Node,TEXT("roll"));
			if (!Die) Die = &Free;
			N.SetNumberField(TEXT("die"),Num(*Die,TEXT("die"),Num(*Die,TEXT("dice"),20)));
			N.SetNumberField(TEXT("threshold"),Num(*Die,TEXT("against")));
			{
				FScribe::FInside In(S,TEXT("roll"));
				FVoice Leading = Voice;
				Leading.Who.Add(TEXT("me"),TEXT("@leader"));
				TSharedPtr<FRow> Bonus;
				if (Die->HasField(TEXT("attribute")))
				{
					FRow Asked;
					Asked.SetStringField(TEXT("ask"),TEXT("attribute_amount"));
					Copy(*Die,Asked,TEXT("attribute"));
					Bonus = S.When(MakeShared<FJsonValueObject>(MakeShared<FRow>(Asked)),Leading);
				}
				else if (Obj(*Die,TEXT("plus"))) Bonus = S.WhenIn(*Die,TEXT("plus"),Leading);
				if (Bonus)
				{
					for (const TCHAR* Bound : {TEXT("at_least"),TEXT("at_most"),TEXT("is")}) Bonus->RemoveField(Bound);
					if (Die->HasTypedField<EJson::Number>(TEXT("plus"))) Copy(*Die,*Bonus,TEXT("plus"));
					N.SetObjectField(TEXT("bonus"),Bonus);
				}
				else if (Die->HasTypedField<EJson::Number>(TEXT("plus"))) Copy(*Die,N,TEXT("plus>bonus"));
			}
			Lead(Name,N,TEXT("yes"));
			const auto Failed = From(Name,TEXT("refused"));
			N.SetStringField(TEXT("no"),Failed.Num() ? Target(*Failed[0]) : Stop(TEXT("no_way")));
		}
		/** Another conversation that this one goes through or goes on with. */
		void Page(const FRow& Node, FRow& N)
		{
			const FString Other = Str(Node,TEXT("next_dialogue"));
			if (Other.IsEmpty()) return;
			N.SetStringField(TEXT("dialogue"),Other);
			const auto All = S.Of(TEXT("dialogue_node"),TEXT("dialogue_id"),Other);
			if (All.Num() && !All.ContainsByPredicate([](const FRow* One) { return Str(*One,TEXT("kind")) == TEXT("start"); })) S.Refuse(TEXT("no_start"),TEXT("next_dialogue"));
		}
		void Other(const FString& Name, const FString& Kind, const FRow& Node, FRow& N, const TArray<FString>& Entries)
		{
			if (Kind == TEXT("start"))
			{
				Copy(Node,N,TEXT("role>_role"));
				if (Entries.Num() > 1) N.SetNumberField(TEXT("priority"),Entries.IndexOfByKey(Name));
				if (Inputs.Values.Num()) N.SetObjectField(TEXT("inputs"),Clone(Inputs));
				Lead(Name,N);
			}
			else if (Kind == TEXT("check"))
			{
				// With a first way that is always open there is nothing to look at.
				if (const auto All = Open(Name); All.Num() && !IsFree(*All[0])) Choose(Name,Name,N);
				else
				{
					N.SetStringField(TEXT("type"),TEXT("step"));
					Lead(Name,N);
				}
			}
			else if (Kind == TEXT("roll")) Roll(Name,Node,N);
			else if (Kind == TEXT("step"))
			{
				const auto& Work = Arr(Node,TEXT("actions"));
				for (int32 I = 0; I < Work.Num(); ++I)
					// Whoever speaks cannot begin another talk. A scene or an end leads there.
					if (Work[I] && Work[I]->Type == EJson::Object && Str(*Work[I]->AsObject(),TEXT("do")) == TEXT("dialogue_start")) S.Refuse(TEXT("already_speaking"),FString::Printf(TEXT("actions[%d].do"),I));
				N.SetArrayField(TEXT("actions"),S.StepsIn(Node,TEXT("actions"),Voice));
				Lead(Name,N);
				const auto Refused = From(Name,TEXT("refused"));
				N.SetBoolField(TEXT("try"),true);
				N.SetStringField(TEXT("refused"),Refused.Num() ? Target(*Refused[0]) : Stop(TEXT("refused")));
			}
			else if (Kind == TEXT("call"))
			{
				Page(Node,N);
				Lead(Name,N);
			}
			else if (Kind == TEXT("end"))
			{
				// Everybody who took part has finished the conversation, whichever way it went.
				N.SetBoolField(TEXT("complete"),true);
				N.SetStringField(TEXT("credit"),TEXT("everyone"));
				Copy(Node,N,TEXT("outcome"));
				Page(Node,N);
				// An end with a name ends the whole talk, also from within a scene. One without leads back to the caller.
				if (N.HasField(TEXT("outcome")) && !N.HasField(TEXT("dialogue"))) N.SetBoolField(TEXT("leaves"),true);
			}
		}

		void Read()
		{
			Copy(Row,*D,TEXT("after_load"));
			D->SetStringField(TEXT("start_by"),TEXT("players"));
			Walk();
			ReadWords();
			ReadTexts();
			const auto Entries = Starts();
			for (const FString& Name : Order)
			{
				const FString Kind = KindOf(Name);
				// The menus that offer an answer bring it along.
				if (Kind == TEXT("option") || (!Reached.Contains(Name) && !Loose.Contains(Name))) continue;
				const FRow& Node = *Nodes[Name];
				S.At(TEXT("dialogue_node"),Name);
				S.Part(TEXT("nodes.") + Name);
				auto N = MakeShared<FRow>();
				N->SetStringField(TEXT("type"),Kind);
				Ensure(*D,TEXT("nodes")).SetObjectField(Name,N);
				Copy(Node,*N,TEXT("was>_was"));
				if (Loose.Contains(Name)) Say(Name,Node,*N);
				else if (Kind == TEXT("line")) Line(Name,Node,*N);
				else Other(Name,Kind,Node,*N,Entries);
			}
			Share();
			S.At(TEXT("dialogue"),Id);
			if (!Obj(*D,TEXT("nodes"))) S.Refuse(TEXT("no_nodes"));
		}
	};

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("dialogue"))) FTalk(S,*Row).Read();
	}

	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("dialogue"),R.Id);
			// What players have heard at a node follows it to its new name.
			const auto* Old = Held(*C.Root,TEXT("dialogue"),TEXT("catalog"),R.Id);
			const auto* Before = Old ? Obj(*Old,TEXT("nodes")) : nullptr;
			const auto* Now = Obj(*Body,TEXT("nodes"));
			auto Map = MakeShared<FRow>();
			if (Before && Now)
				for (const auto& Pair : Now->Values)
					for (const auto& Former : Arr(*Pair.Value->AsObject(),TEXT("_was")))
						if (Before->HasField(Former->AsString()) && !Now->HasField(Former->AsString())) Map->SetStringField(Former->AsString(),Pair.Key);
			if (Map->Values.Num()) Body->SetObjectField(TEXT("node_map"),Map);
			return Do(C,TEXT("dialogue_define"),*Body);
		});
	}
}

void RegisterESGDialogueContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Dialogues;
	FReader Reader;
	Reader.Tables = TEXT("dialogue(dialogue_id):speakers,words,tags dialogue_node(dialogue_node_id):roll,actions,shows dialogue_text(dialogue_text_id):only_when dialogue_edge(dialogue_edge_id):only_when editor_translation(culture,text_key)");
	Reader.Names = TEXT("dialogue:dialogue:dialogue next_dialogue:dialogue:dialogue");
	Reader.Read = &Own::Read;
	FKind Talk;
	Talk.Name = TEXT("dialogue");
	Talk.Order = 80;
	Talk.Install = &Own::Install;
	Talk.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("dialogue"),TEXT("catalog"),Id) != nullptr; };
	Talk.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("dialogue_rename"),{{TEXT("dialogue"),From},{TEXT("to"),To}}); };
	Talk.Remove = [](FESGContext& C, const FString& Id) { return Do(C,TEXT("dialogue_forget"),{{TEXT("dialogue"),Id}}); };
	Reader.Kinds = {Talk};
	Reader.Actions = {{TEXT("dialogue_start"),&Own::Start}};
	Reader.Questions = {{TEXT("dialogue_seen"),&Own::Finished}};
	Register(TEXT("dialogue"),Reader);
}
