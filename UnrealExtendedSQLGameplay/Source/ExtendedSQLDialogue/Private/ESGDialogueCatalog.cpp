// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"
#include "ESGView.h"
#include "ESGWorld.h"
#include "Hash/CityHash.h"

// Published dialogues of a scope. Talks name them instead of carrying a copy, and an open talk keeps its version.
namespace ESG::Dialogue
{
	static FJsonObject& CatalogRows(FESGContext& C) { return Ensure(C.State(TEXT("dialogue")), TEXT("catalog")); }

	static bool StandsIn(const FJsonObject& Place, const FString& Dialogue, int64 Version)
	{
		return Str(Place, TEXT("dialogue")) == Dialogue && (Version <= 0 || Int(Place, TEXT("version")) == Version);
	}

	/** True while an open talk stands in a definition or returns to it. Version zero asks for any. */
	static bool InUse(const FJsonObject& Root, const FString& Dialogue, int64 Version)
	{
		const auto* State = Obj(Root, TEXT("dialogue"));
		const auto* Sessions = State ? Obj(*State, TEXT("sessions")) : nullptr;
		if (!Sessions) return false;
		for (const auto& Pair : Sessions->Values)
		{
			const auto& S = *Pair.Value->AsObject();
			if (Str(S, TEXT("phase")) == TEXT("closed")) continue;
			if (StandsIn(S, Dialogue, Version)) return true;
			for (const auto& Frame : Arr(S, TEXT("frames"))) if (const auto* F = World::AsRow(Frame); F && StandsIn(*F, Dialogue, Version)) return true;
		}
		return false;
	}

	void DropFamily(FESGContext& C, const TCHAR* Name)
	{
		auto& State = C.State(TEXT("dialogue"));
		if (const auto* Rows = Obj(State, Name); Rows && Rows->Values.IsEmpty()) State.RemoveField(Name);
	}

	/** The rows beside a dialogue that hold an earlier version, or what is left of its words, by version. */
	static TArray<TPair<int64, const FJsonObject*>> EarlierRows(const FJsonObject& Root, const FString& Dialogue, int64 From)
	{
		TArray<TPair<int64, const FJsonObject*>> Out;
		const FString Own = Dialogue + TEXT("/");
		const auto* State = Obj(Root, TEXT("dialogue"));
		if (const auto* Rows = State ? Obj(*State, TEXT("catalog")) : nullptr)
			for (const auto& Pair : Rows->Values)
				if (FString(*Pair.Key).StartsWith(Own, ESearchCase::CaseSensitive))
					if (const int64 Version = FCString::Atoi64(*Pair.Key + Own.Len()); Version >= From) Out.Add({Version, World::AsRow(Pair.Value)});
		Out.Sort([](const auto& L, const auto& R) { return L.Key < R.Key; });
		return Out;
	}

	static const FJsonObject* WordsIn(const FJsonObject* Row, const FString& Text)
	{
		const auto* Texts = Row ? Obj(*Row, TEXT("texts")) : nullptr;
		return Texts ? Obj(*Texts, Text) : nullptr;
	}

	const FJsonObject* WordsOf(const FJsonObject& Root, const FString& Dialogue, int64 Version, const FString& Text)
	{
		const auto* State = Obj(Root, TEXT("dialogue"));
		const auto* Rows = State ? Obj(*State, TEXT("catalog")) : nullptr;
		if (!Rows) return nullptr;
		// A version that is still whole answers for itself.
		const auto* Own = Obj(*Rows, Dialogue + TEXT("/") + LexToString(Version));
		if (const auto* Words = WordsIn(Own, Text); Words || (Own && Own->HasField(TEXT("nodes")))) return Words;
		const auto* Latest = Obj(*Rows, Dialogue);
		if (Latest && Int(*Latest, TEXT("version")) == Version) return WordsIn(Latest, Text);
		// What a later version says in the same words is not written down twice.
		for (const auto& Row : EarlierRows(Root, Dialogue, Version + 1)) if (const auto* Words = WordsIn(Row.Value, Text)) return Words;
		return WordsIn(Latest, Text);
	}

	/** True if every language of Old reads the same in New. */
	static bool SaysTheSame(const FJsonObject& Old, const FJsonObject* New)
	{
		for (const auto& Pair : Old.Values)
			if (const auto Now = New ? New->TryGetField(Pair.Key) : nullptr; !Now || !Same(*Now, *Pair.Value)) return false;
		return true;
	}

	/** Old has just left the catalog. Its words stay for those who have heard them, as far as nobody says them any more. */
	static void KeepWords(FESGContext& C, const FString& Dialogue, int64 Version, const FJsonObject& Old)
	{
		auto Kept = MakeShared<FJsonObject>();
		const auto Between = EarlierRows(*C.Root, Dialogue, 1);
		TSet<FString> Seen;
		ForLines(*C.Root, [&](const FString& Name, int64 Heard, const FString& Text)
		{
			const auto* Words = Name == Dialogue && Heard <= Version ? WordsIn(&Old, Text) : nullptr;
			bool bKnown = false;
			if (Words) Seen.Add(LexToString(Heard) + TEXT("|") + Text, &bKnown);
			if (!Words || bKnown) return;
			// A row in between answers for this line already.
			for (const auto& Row : Between) if (Row.Key >= Heard && Row.Key < Version && WordsIn(Row.Value, Text)) return;
			if (!SaysTheSame(*Words, WordsOf(*C.Root, Dialogue, Heard, Text))) Kept->SetObjectField(Text, Clone(*Words));
		});
		if (Kept->Values.IsEmpty()) return;
		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("dialogue"), Dialogue);
		Row->SetNumberField(TEXT("version"), Version);
		Row->SetObjectField(TEXT("texts"), Kept);
		CatalogRows(C).SetObjectField(Dialogue + TEXT("/") + LexToString(Version), Row);
	}

	void ForgetVersions(FESGContext& C)
	{
		const auto* State = Obj(*C.Root, TEXT("dialogue"));
		const auto* Rows = State ? Obj(*State, TEXT("catalog")) : nullptr;
		if (!Rows) return;
		TArray<TPair<FString, TSharedPtr<FJsonObject>>> Old;
		for (const auto& Pair : Rows->Values)
			if (FString Dialogue, Version; FString(*Pair.Key).Split(TEXT("/"), &Dialogue, &Version) && Pair.Value->AsObject()->HasField(TEXT("nodes")) && !InUse(*C.Root, Dialogue, FCString::Atoi64(*Version)))
				Old.Add({FString(*Pair.Key), Pair.Value->AsObject()});
		Old.Sort([](const auto& L, const auto& R) { return L.Key.Compare(R.Key, ESearchCase::CaseSensitive) < 0; });
		for (const auto& Row : Old)
		{
			FString Dialogue, Version;
			Row.Key.Split(TEXT("/"), &Dialogue, &Version);
			CatalogRows(C).RemoveField(Row.Key);
			KeepWords(C, Dialogue, FCString::Atoi64(*Version), *Row.Value);
		}
	}

	void ForgetWords(FESGContext& C)
	{
		const auto* State = Obj(*C.Root, TEXT("dialogue"));
		const auto* Rows = State ? Obj(*State, TEXT("catalog")) : nullptr;
		TMap<FString, TArray<TPair<int64, const FJsonObject*>>> Kept;
		if (Rows)
			for (const auto& Pair : Rows->Values)
				if (FString Dialogue, Version; FString(*Pair.Key).Split(TEXT("/"), &Dialogue, &Version) && !Pair.Value->AsObject()->HasField(TEXT("nodes")) && !Kept.Contains(Dialogue))
					Kept.Add(Dialogue, EarlierRows(*C.Root, Dialogue, 1));
		if (Kept.IsEmpty()) return;
		TSet<FString> Named;
		ForLines(*C.Root, [&](const FString& Dialogue, int64 Version, const FString& Text)
		{
			if (const auto* Earlier = Kept.Find(Dialogue))
				for (const auto& Row : *Earlier) if (Row.Key >= Version && WordsIn(Row.Value, Text)) { Named.Add(FString::Printf(TEXT("%s/%lld|%s"), *Dialogue, Row.Key, *Text)); return; }
		});
		TArray<TPair<FString, FString>> Unheard;
		for (const auto& Dialogue : Kept)
			for (const auto& Row : Dialogue.Value)
				if (const FString Key = FString::Printf(TEXT("%s/%lld"), *Dialogue.Key, Row.Key); !Row.Value->HasField(TEXT("nodes")))
					for (const FString& Text : World::SortedKeys(*Obj(*Row.Value, TEXT("texts")))) if (!Named.Contains(Key + TEXT("|") + Text)) Unheard.Add({Key, Text});
		for (const auto& One : Unheard)
		{
			auto& Row = Ensure(CatalogRows(C), One.Key);
			auto& Texts = Ensure(Row, TEXT("texts"));
			Texts.RemoveField(One.Value);
			if (Texts.Values.IsEmpty()) CatalogRows(C).RemoveField(One.Key);
		}
		DropFamily(C, TEXT("catalog"));
	}

	TSharedRef<FJsonObject> Remains(const FJsonObject& S, int64 Now)
	{
		auto Out = MakeShared<FJsonObject>();
		for (const TCHAR* Field : {TEXT("session"), TEXT("dialogue"), TEXT("first"), TEXT("version"), TEXT("graph_version"), TEXT("leader"), TEXT("step"), TEXT("offer"),
			TEXT("service_revision"), TEXT("phase"), TEXT("outcome"), TEXT("closed_at"), TEXT("visits"), TEXT("rolls"), TEXT("counts"), TEXT("receipts"), TEXT("receipt"),
			TEXT("receipt_for"), TEXT("operation"), TEXT("dispatch"), TEXT("dispatches"), TEXT("revoked"), TEXT("group")})
			if (const auto V = S.TryGetField(Field)) Out->SetField(Field, V);
		if (!Out->HasField(TEXT("closed_at"))) Out->SetNumberField(TEXT("closed_at"), Now);
		auto& Seats = Ensure(*Out, TEXT("members"));
		if (const auto* Members = Obj(S, TEXT("members")))
			for (const auto& Pair : Members->Values)
			{
				auto& Seat = Ensure(Seats, FString(*Pair.Key));
				for (const TCHAR* Field : {TEXT("membership"), TEXT("joined"), TEXT("observer"), TEXT("role"), TEXT("roles")})
					if (const auto V = Pair.Value->AsObject()->TryGetField(Field)) Seat.SetField(Field, V);
			}
		return Out;
	}

	void Finish(FTalk& T)
	{
		const auto* S = FindTalk(*T.C.Root, T.Key);
		if (!S || Str(*S, TEXT("phase")) != TEXT("closed")) return;
		// The graph, the words and the ballots were only needed to go on.
		const auto Kept = Remains(*S, T.C.Now);
		auto& State = T.C.State(TEXT("dialogue"));
		Ensure(State, TEXT("sessions")).RemoveField(T.Key);
		Ensure(State, TEXT("finished")).SetObjectField(T.Key, Kept);
		DropFamily(T.C, TEXT("sessions"));
		ForgetVersions(T.C);
	}

	/** Every name that somebody has to stand behind: "@payer" anywhere, a line for a role, the role of an entry. */
	static void NamesIn(const FValue& V, const FString& Path, TArray<TPair<FString, FString>>& Out, const FString& Own = FString())
	{
		if (!V) return;
		if (V->Type == EJson::String)
		{
			const FString Text = V->AsString();
			// Whom a question is about, and who runs a step, is known when it happens. Nobody can pay or lead by this name.
			if (Text == TEXT("@issuer") && Path != TEXT("speakers") && Own != TEXT("payer") && Own != TEXT("actor") && Own != TEXT("only") && Own != TEXT("credit")) return;
			// A name with a dot belongs to the feature that runs the steps later.
			if (Text.StartsWith(TEXT("@")) && Text != TEXT("@member") && !Text.Contains(TEXT("."))) Out.Add({Text.Mid(1), Path});
		}
		else if (V->Type == EJson::Array) for (const auto& Item : V->AsArray()) NamesIn(Item, Path, Out, Own);
		else if (V->Type == EJson::Object)
			for (const auto& Pair : V->AsObject()->Values)
				// A note of the author may mention anybody.
				if (!FString(*Pair.Key).StartsWith(TEXT("_"))) NamesIn(Pair.Value, Path.IsEmpty() ? FString(*Pair.Key) : Path, Out, FString(*Pair.Key));
	}

	/** Names that the definition neither lists as a role nor binds as a speaker. A definition with a list of roles
	 * means it, so a misspelled name is a mistake there. Without a list it is only pointed out. */
	static void CheckNames(const FJsonObject& D, TArray<FProblem>& Problems, TArray<FProblem>& Warnings)
	{
		TSet<FString> Known{TEXT("leader"), TEXT("chooser")};
		for (const TCHAR* Field : {TEXT("roles"), TEXT("open_roles")}) for (const auto& V : Arr(D, Field)) Known.Add(V->AsString());
		if (const auto* Speakers = Obj(D, TEXT("speakers"))) for (const auto& Pair : Speakers->Values) Known.Add(FString(*Pair.Key));
		const auto* Nodes = Obj(D, TEXT("nodes"));
		if (!Nodes) return;
		const auto Keys = World::SortedKeys(*Nodes);
		// A caller gives a name of the called scene to one of its own speakers.
		for (const FString& Key : Keys)
			if (const auto* N = Obj(*Nodes, Key))
				if (const auto* Names = Obj(*N, TEXT("speakers"))) for (const auto& Pair : Names->Values) Known.Add(FString(*Pair.Key));
		for (const FString& Key : Keys)
		{
			const auto* N = Obj(*Nodes, Key);
			if (!N) continue;
			TArray<TPair<FString, FString>> Used;
			NamesIn(Nodes->TryGetField(Key), FString(), Used);
			if (const auto* Private = Obj(*N, TEXT("by_role"))) for (const auto& Pair : Private->Values) Used.Add({FString(*Pair.Key), TEXT("by_role")});
			if (N->HasField(TEXT("role"))) Used.Add({Str(*N, TEXT("role")), TEXT("role")});
			for (const auto& V : Arr(*N, TEXT("needs"))) Used.Add({V->AsString(), TEXT("needs")});
			for (const auto& Name : Used)
			{
				if (Known.Contains(Name.Key)) continue;
				(D.HasField(TEXT("roles")) ? Problems : Warnings).Add({Key, Name.Value, TEXT("unknown_role_") + (Id(Name.Key) ? Name.Key : FString(TEXT("name"))), false});
				Known.Add(Name.Key);
			}
		}
		// Whose count is it, if several speakers could be meant and the author names none?
		const auto* Speakers = Obj(D, TEXT("speakers"));
		int32 Main = 0;
		if (Speakers) for (const auto& Pair : Speakers->Values) Main += World::AsRow(Pair.Value) && Bool(*World::AsRow(Pair.Value), TEXT("main"));
		if (Speakers && (Speakers->Values.Num() == 1 || Main == 1)) return;
		auto Needs = [](const FJsonObject& N) { const FString Per = Str(N, TEXT("per")); return Per == TEXT("speaker") || Per == TEXT("relationship"); };
		for (const FString& Key : Keys)
		{
			const auto* N = Obj(*Nodes, Key);
			const FString Kind = N ? Str(*N, TEXT("type")) : FString();
			if (N && !N->HasField(TEXT("speaker")) && (Kind == TEXT("line") || Kind == TEXT("end")) && Needs(*N)) Warnings.Add({Key, TEXT("per"), TEXT("unknown_holder"), false});
			if (N && !N->HasField(TEXT("speaker")))
				for (const auto& Edge : Arr(*N, TEXT("options")))
					if (const auto* O = Obj(*Nodes, Edge->AsString()); O && Needs(*O)) Warnings.Add({Edge->AsString(), TEXT("per"), TEXT("unknown_holder"), false});
		}
	}

	static FString Digest(const FJsonObject& Row)
	{
		// Sorted, so a tool may write the fields in another order the next time.
		const FString Text = SortedJson(Row);
		return FString::Printf(TEXT("%016llx"), CityHash64(reinterpret_cast<const char*>(*Text), Text.Len() * sizeof(TCHAR)));
	}

	static constexpr const TCHAR* StorySettings[] = {TEXT("after_load"), TEXT("arrivals"), TEXT("start_by"), TEXT("join_by"), TEXT("leaving"), TEXT("speakers"), TEXT("roles"), TEXT("open_roles")};

	/** The story and its settings, without the texts. It is read from the rows each time, because a renamed item or
	 * dialogue changes them, and the new content of the project with the same new name is then no change. */
	static FString StoryMark(const FJsonObject& Row)
	{
		FJsonObject Story;
		for (const TCHAR* Field : StorySettings) if (const auto V = Row.TryGetField(Field)) Story.SetField(Field, V);
		Story.SetField(TEXT("nodes"), Row.TryGetField(TEXT("nodes")));
		return Digest(Story);
	}

	static FValues Listed(const TArray<FProblem>& Problems)
	{
		FValues Out;
		for (const auto& Problem : Problems)
		{
			if (Out.Num() >= 64) break;
			auto Row = MakeShared<FJsonObject>();
			if (!Problem.Node.IsEmpty()) Row->SetStringField(TEXT("node"), Problem.Node);
			if (!Problem.Field.IsEmpty()) Row->SetStringField(TEXT("field"), Problem.Field);
			Row->SetStringField(TEXT("reason"), Problem.Reason);
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Out;
	}

	/** The nodes of this version that had another ID in an earlier one. What people remember of them goes on. */
	static bool RenameNodes(FESGContext& C, const FString& Dialogue, const FJsonObject* Map, const FJsonObject& Nodes)
	{
		if (Map)
			for (const FString& Old : World::SortedKeys(*Map))
			{
				const FString New = Str(*Map, Old);
				C.Where = TEXT("node_map.") + Old;
				if (!Id(Old) || Nodes.HasField(Old) || !Id(New) || !Nodes.HasField(New)) return C.Fail(TEXT("invalid_migration"));
				C.Where.Reset();
				MoveMemory(C, Dialogue, Old, New);
			}
		// A new node may take a name that another one gave up earlier. It begins without a past.
		const auto* State = Obj(*C.Root, TEXT("dialogue"));
		TArray<FString> Taken;
		if (const auto* Aliases = State ? Obj(*State, TEXT("memory_aliases")) : nullptr)
			for (const auto& Pair : Aliases->Values)
				if (FString(*Pair.Key).StartsWith(Dialogue + TEXT("/"), ESearchCase::CaseSensitive) && Nodes.HasField(FString(*Pair.Key).Mid(Dialogue.Len() + 1))) Taken.Add(FString(*Pair.Key));
		for (const FString& Name : Taken) Ensure(C.State(TEXT("dialogue")), TEXT("memory_aliases")).RemoveField(Name);
		if (Taken.Num()) DropFamily(C, TEXT("memory_aliases"));
		return true;
	}

	static bool Define(FESGContext& C, const FJsonObject& A)
	{
		const FString Name = Str(A, TEXT("dialogue"));
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		if (!Id(Name) || !OptionalIntegers(A, {TEXT("version")}, 1, MAX_int32) || !ValidSettings(A) || !OptionalFields(A, EJson::Object, {TEXT("texts"), TEXT("node_map")}) || !IdList(A, TEXT("roles")) || !IdList(A, TEXT("open_roles"))) return C.Fail(TEXT("invalid_definition"));
		if (!Accept(C, A, FString())) return false;
		TArray<FProblem> Problems, Warnings;
		CheckNames(A, Problems, Warnings);
		// Dialogues that call each other are installed one after the other, so what does not fit yet is only pointed out.
		for (const FString& Key : World::SortedKeys(*Obj(A, TEXT("nodes"))))
			if (FString Field; const TCHAR* Problem = CallProblem(C, *Obj(*Obj(A, TEXT("nodes")), Key), Field)) Warnings.Add({Key, Field, Problem, false, true});
		if (Problems.Num())
		{
			C.Where = TEXT("nodes.") + Problems[0].Node + TEXT(".") + Problems[0].Field;
			return C.Fail(Problems[0].Reason);
		}
		auto Row = MakeShared<FJsonObject>();
		for (const TCHAR* Field : StorySettings) if (const auto V = A.TryGetField(Field)) Row->SetField(Field, ESG::Clone(V));
		if (const auto V = A.TryGetField(TEXT("texts"))) Row->SetField(TEXT("texts"), ESG::Clone(V));
		const auto Nodes = Clone(*Obj(A, TEXT("nodes")));
		PrepareGraph(*Nodes);
		Row->SetObjectField(TEXT("nodes"), Nodes);
		const FString Mark = StoryMark(*Row), Words = Obj(*Row, TEXT("texts")) ? Digest(*Obj(*Row, TEXT("texts"))) : FString();
		const auto* Latest = Definition(*C.Root, Name);
		// The numbers go on behind a dialogue that was forgotten, as long as somebody remembers what it said.
		const auto Earlier = Latest ? TArray<TPair<int64, const FJsonObject*>>() : EarlierRows(*C.Root, Name, 1);
		const int64 Before = Latest ? Int(*Latest, TEXT("version")) : Earlier.IsEmpty() ? 0 : Earlier.Last().Key;
		// Languages that were added later do not make it another content.
		const bool bSame = Latest && StoryMark(*Latest) == Mark && Str(*Latest, TEXT("texts_digest")) == Words;
		const int64 Version = Int(A, TEXT("version"), bSame ? Before : Before + 1);
		if (Version < Before) return C.Fail(TEXT("stale_version"));
		if (Version == Before && !bSame)
		{
			// The same content may come back under its number.
			const auto* Kept = Latest || Earlier.IsEmpty() ? nullptr : Obj(*Earlier.Last().Value, TEXT("texts"));
			bool bAgrees = Kept != nullptr;
			if (Kept) for (const auto& Text : Kept->Values) bAgrees &= SaysTheSame(*Text.Value->AsObject(), WordsIn(&*Row, FString(*Text.Key)));
			if (!bAgrees) return C.Fail(TEXT("version_conflict"));
		}
		const bool bKnown = Latest != nullptr;
		if (!RenameNodes(C, Name, Obj(A, TEXT("node_map")), *Nodes)) return false;
		if (Warnings.Num()) C.Output->SetArrayField(TEXT("warnings"), Listed(Warnings));
		C.Output->SetStringField(TEXT("dialogue"), Name);
		C.Output->SetNumberField(TEXT("version"), Version);
		C.Output->SetBoolField(TEXT("changed"), !bSame || Version != Before);
		// A host installs its content on every start. The same content writes nothing.
		if (bSame && Version == Before) return true;
		Row->SetStringField(TEXT("dialogue"), Name);
		Row->SetNumberField(TEXT("version"), Version);
		if (!Words.IsEmpty()) Row->SetStringField(TEXT("texts_digest"), Words);
		const TSharedPtr<FJsonObject> Old = bKnown ? CatalogRows(C).TryGetField(Name)->AsObject() : nullptr;
		const bool bUsed = Old && InUse(*C.Root, Name, Before);
		if (bUsed) CatalogRows(C).SetObjectField(Name + TEXT("/") + LexToString(Before), Clone(*Old));
		CatalogRows(C).SetObjectField(Name, Row);
		if (Old && !bUsed) KeepWords(C, Name, Before, *Old);
		return true;
	}

	/** Add or correct the languages of a published dialogue. The story and its version stay. */
	static bool Translate(FESGContext& C, const FJsonObject& A)
	{
		const FString Name = Str(A, TEXT("dialogue"));
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		const auto* D = Definition(*C.Root, Name, Int(A, TEXT("version")));
		const auto* New = Obj(A, TEXT("texts"));
		if (!D) return C.Fail(TEXT("missing_dialogue"));
		if (!New || New->Values.IsEmpty()) return C.Fail(TEXT("invalid_translation"));
		auto Texts = Obj(*D, TEXT("texts")) ? Clone(*Obj(*D, TEXT("texts"))) : MakeShared<FJsonObject>();
		int64 Changed = 0;
		for (const FString& Text : World::SortedKeys(*New))
		{
			const auto* Languages = Obj(*New, Text);
			C.Where = TEXT("texts.") + Text;
			if (!Id(Text) || !Languages) return C.Fail(TEXT("invalid_translation"));
			auto& Known = Ensure(*Texts, Text);
			for (const auto& Pair : Languages->Values)
			{
				if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::String) return C.Fail(TEXT("invalid_translation"));
				const auto Old = Known.TryGetField(Pair.Key);
				if (Old && Same(*Old, *Pair.Value)) continue;
				Known.SetField(Pair.Key, Pair.Value);
				++Changed;
			}
			// Every language names the same arguments as the English text.
			TSet<FString> First, Names, Numbers;
			if (Known.Values.Num() > 32 || !PatternNames(Str(Known, TEXT("en")), First, Numbers)) return C.Fail(TEXT("missing_text"));
			for (const auto& Pair : Known.Values)
			{
				Names.Reset();
				C.Where = TEXT("texts.") + Text + TEXT(".") + Pair.Key;
				if (!PatternNames(Pair.Value->AsString(), Names, Numbers) || Names.Num() != First.Num() || !First.Includes(Names)) return C.Fail(TEXT("invalid_translation"));
			}
		}
		C.Where.Reset();
		C.Output->SetNumberField(TEXT("count"), Changed);
		if (!Changed) return true;
		const int64 Version = Int(*D, TEXT("version"));
		const auto* Latest = Definition(*C.Root, Name);
		const FString Row = Int(*Latest, TEXT("version")) == Version ? Name : Name + TEXT("/") + LexToString(Version);
		Ensure(CatalogRows(C), Row).SetObjectField(TEXT("texts"), Texts);
		return true;
	}

	static bool ForgetDialogue(FESGContext& C, const FJsonObject& A)
	{
		const FString Name = Str(A, TEXT("dialogue"));
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		if (!Definition(*C.Root, Name)) return C.Fail(TEXT("missing_dialogue"));
		if (InUse(*C.Root, Name, 0)) return C.Fail(TEXT("dialogue_in_use"));
		const TSharedPtr<FJsonObject> Old = CatalogRows(C).TryGetField(Name)->AsObject();
		CatalogRows(C).RemoveField(Name);
		KeepWords(C, Name, Int(*Old, TEXT("version")), *Old);
		ForgetVersions(C);
		DropFamily(C, TEXT("catalog"));
		return true;
	}

	/** Everything that is wrong with a graph, installed or not, without starting a talk. */
	static bool CheckGraph(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		const auto* D = A.HasField(TEXT("dialogue")) && !A.HasField(TEXT("nodes")) ? Definition(*C.Root, Str(A, TEXT("dialogue")), Int(A, TEXT("version"))) : &A;
		if (!D) return C.Fail(TEXT("missing_dialogue"));
		TArray<FProblem> Warnings;
		auto Problems = Inspect(C, *D, Str(A, TEXT("entry")), false, &Warnings);
		CheckNames(*D, Problems, Warnings);
		// A call that does not fit what is installed now would stop a talk in its middle. What is missing may still come.
		for (const auto& Warning : Warnings) if (Warning.bBetween && Warning.Reason != TEXT("missing_dialogue")) Problems.Add(Warning);
		Warnings.RemoveAll([](const FProblem& P) { return P.bBetween && P.Reason != TEXT("missing_dialogue"); });
		C.Output->SetBoolField(TEXT("valid"), Problems.IsEmpty() && ValidSettings(*D));
		C.Output->SetNumberField(TEXT("count"), Problems.Num());
		C.Output->SetArrayField(TEXT("problems"), Listed(Problems));
		C.Output->SetArrayField(TEXT("warnings"), Listed(Warnings));
		return true;
	}
}

void RegisterESGDialogueCatalog()
{
	using namespace ESG::Dialogue;
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_define"), &Define, TEXT("host dialogue:id version:count? nodes:object texts:object? roles:ids? open_roles:ids? speakers:object? leaving:object? after_load:continue|end? arrivals:next|now? start_by:host|players? join_by:host|players|listeners? node_map:object? > dialogue:id version:int changed:bool warnings:array?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_texts"), &Translate, TEXT("host dialogue:id version:count? texts:object > count:int"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_forget"), &ForgetDialogue, TEXT("host dialogue:id"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_check"), &CheckGraph, TEXT("host dialogue:id? version:count? nodes:object? texts:object? entry:id? roles:ids? open_roles:ids? speakers:object? leaving:object? after_load:continue|end? arrivals:next|now? start_by:host|players? join_by:host|players|listeners? > valid:bool count:int problems:array warnings:array"));
}
