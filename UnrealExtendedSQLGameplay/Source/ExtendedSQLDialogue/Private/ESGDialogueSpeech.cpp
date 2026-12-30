// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

namespace ESG::Dialogue
{
	// What one listener can look up again: this many lines of one talk and of all loose lines, and this many talks.
	static constexpr int32 KeptLines = 64, KeptTalks = 32, KeptText = 200000, MaxWaiting = 128;

	static const FJsonObject* SpeechRows(const FJsonObject& Root, const TCHAR* Family)
	{
		const auto* State = Obj(Root, TEXT("dialogue"));
		return State ? Obj(*State, Family) : nullptr;
	}
	static const FJsonObject* SpeechRow(const FJsonObject& Root, const TCHAR* Family, const FString& Key)
	{
		const auto* Rows = SpeechRows(Root, Family);
		return Rows ? Obj(*Rows, Key) : nullptr;
	}
	static FJsonObject& SpeechFamily(FESGContext& C, const TCHAR* Family) { return Ensure(C.State(TEXT("dialogue")), Family); }

	FString MemoryOf(const FJsonObject& S, const FJsonObject& N, const FString& Node)
	{
		const FString Own = Str(N, TEXT("memory")), Dialogue = Str(S, TEXT("dialogue"));
		return !Own.IsEmpty() || Dialogue.IsEmpty() ? Own : Dialogue + TEXT("/") + Node;
	}

	FString SpeakerId(const FJsonObject& S, const FString& Slot)
	{
		const auto* Speakers = Obj(S, TEXT("speakers"));
		const auto* Bound = Speakers ? Obj(*Speakers, Slot) : nullptr;
		return Bound ? Str(*Bound, TEXT("id"), Slot) : Slot;
	}

	FString HolderRow(const FJsonObject& S, const FString& Per, const FString& Player, const FString& Speaker)
	{
		if (Per == TEXT("world")) return TEXT("world/all");
		if (Per == TEXT("group")) return S.HasField(TEXT("group")) ? TEXT("group/") + Str(S, TEXT("group")) : FString();
		if (Per == TEXT("speaker")) return Speaker.IsEmpty() ? FString() : TEXT("speaker/") + Speaker;
		if (Per == TEXT("relationship")) return Speaker.IsEmpty() ? FString() : TEXT("relationship/") + Player + TEXT("/") + Speaker;
		return Per == TEXT("session") ? FString() : Player;
	}

	bool KnowsHolder(const FJsonObject& S, const FString& Per, const FString& Speaker)
	{
		if (Per == TEXT("group")) return S.HasField(TEXT("group"));
		return (Per != TEXT("speaker") && Per != TEXT("relationship")) || !Speaker.IsEmpty();
	}

	/** True for a memory that several people share. One occurrence may reach each of them. */
	static bool IsShared(const FString& Row)
	{
		return Row.StartsWith(TEXT("speaker/"), ESearchCase::CaseSensitive) || Row.StartsWith(TEXT("group/"), ESearchCase::CaseSensitive) || Row.StartsWith(TEXT("world/"), ESearchCase::CaseSensitive);
	}

	// A delivered line keeps the name that the first saves gave it.
	static FString CounterOf(const FString& Event) { return Event == TEXT("delivered") ? FString(TEXT("count")) : Event; }

	int64 Remembered(const FJsonObject& Root, const FString& Row, const FString& Key, const FString& Event)
	{
		const auto* Heard = SpeechRow(Root, TEXT("heard"), Row);
		const auto* Entry = Heard ? Obj(*Heard, MemoryKey(*Obj(Root, TEXT("dialogue")), Key)) : nullptr;
		return Entry ? Int(*Entry, CounterOf(Event)) : 0;
	}

	TSharedPtr<FJsonObject> Knowledge(const FJsonObject& Root, const FString& Row, const FString& Key)
	{
		TSharedPtr<FJsonObject> Out;
		for (const TCHAR* Event : MemoryEvents)
			if (const int64 Count = Remembered(Root, Row, Key, Event))
			{
				if (!Out) Out = MakeShared<FJsonObject>();
				Out->SetNumberField(Event, Count);
			}
		return Out;
	}

	static FJsonObject& MemoryEntry(FESGContext& C, const FString& Row, const FString& Key)
	{
		const FString Name = MemoryKey(C.State(TEXT("dialogue")), Key);
		return Ensure(Ensure(SpeechFamily(C, TEXT("heard")), Row), Name);
	}

	void Remember(FESGContext& C, const FString& Row, const FString& Key, const FString& Event)
	{
		auto& Entry = MemoryEntry(C, Row, Key);
		const FString Counter = CounterOf(Event);
		Entry.SetNumberField(Counter, Int(Entry, Counter) + 1);
	}

	int64 Counted(const FESGContext& C, const FJsonObject& S, const FJsonObject& N, const FString& Node, const FString& Per, const FString& Player, const FString& Speaker, const FString& Event)
	{
		const FString Row = HolderRow(S, Per, Player, Speaker), Key = MemoryOf(S, N, Node);
		if (!Row.IsEmpty() && !Key.IsEmpty()) return Remembered(*C.Root, Row, Key, Event);
		const auto* Counts = Obj(S, TEXT("counts"));
		const auto* Own = Counts ? Obj(*Counts, Event) : nullptr;
		return Own ? Int(*Own, Key.IsEmpty() ? NodeKey(S, Node) : Key) : 0;
	}

	void CountUp(FTalk& T, const FJsonObject& N, const FString& Node, const FString& Per, const FString& Player, const FString& Speaker, const FString& Event)
	{
		auto& S = T.Row();
		// What belongs to a speaker or a group that is not here belongs to nobody else instead.
		if (!KnowsHolder(S, Per, Speaker)) return;
		const FString Row = HolderRow(S, Per, Player, Speaker), Key = MemoryOf(S, N, Node);
		if (!Row.IsEmpty() && !Key.IsEmpty()) return Remember(T.C, Row, Key, Event);
		auto& Own = Ensure(Ensure(S, TEXT("counts")), Event);
		const FString Name = Key.IsEmpty() ? NodeKey(S, Node) : Key;
		Own.SetNumberField(Name, Int(Own, Name) + 1);
	}

	static int64 TextLength(const FJsonObject& Record)
	{
		int64 Length = 64;
		if (const auto* Languages = Obj(Record, TEXT("translations")))
			for (const auto& Pair : Languages->Values) Length += Pair.Value->AsString().Len();
		return Length;
	}

	void KeepLine(FESGContext& C, const FString& Player, const FString& Session, const FString& Line, TSharedRef<FJsonObject> Record)
	{
		auto& Rows = SpeechFamily(C, TEXT("history"));
		const FString Own = Player + TEXT("/"), Name = Session.IsEmpty() ? Player : Own + Session;
		if (!Session.IsEmpty() && !Rows.HasField(Name))
		{
			// Forget the talk that this listener heard longest ago. One that still goes on stays.
			const auto* Open = SpeechRows(*C.Root, TEXT("sessions"));
			FString Oldest;
			int64 First = MAX_int64;
			int32 Kept = 0;
			for (const auto& Pair : Rows.Values)
			{
				if (!FString(*Pair.Key).StartsWith(Own, ESearchCase::CaseSensitive)) continue;
				++Kept;
				const int64 At = Int(*Pair.Value->AsObject(), TEXT("at"));
				if (At >= First || (Open && Open->HasField(FString(*Pair.Key).Mid(Own.Len())))) continue;
				Oldest = Pair.Key;
				First = At;
			}
			if (Kept >= KeptTalks && !Oldest.IsEmpty()) Rows.RemoveField(Oldest);
		}
		auto& Row = Ensure(Rows, Name);
		const int64 Order = Int(Row, TEXT("n")) + 1;
		Record->SetNumberField(TEXT("n"), Order);
		Row.SetNumberField(TEXT("n"), Order);
		Row.SetNumberField(TEXT("at"), C.Now);
		auto& Lines = Ensure(Row, TEXT("lines"));
		Lines.SetObjectField(Line, Record);
		int64 Length = 0;
		for (const auto& Pair : Lines.Values) Length += TextLength(*Pair.Value->AsObject());
		while (Lines.Values.Num() > 1 && (Lines.Values.Num() > KeptLines || Length > KeptText))
		{
			FString Oldest;
			int64 First = MAX_int64;
			for (const auto& Pair : Lines.Values)
				if (const int64 N = Int(*Pair.Value->AsObject(), TEXT("n")); N < First)
				{
					First = N;
					Oldest = Pair.Key;
				}
			Length -= TextLength(*Obj(Lines, Oldest));
			Lines.RemoveField(Oldest);
		}
	}

	const FJsonObject* FindLine(const FJsonObject& Root, const FString& Player, const FString& Session, const FString& Line)
	{
		const auto* Row = SpeechRow(Root, TEXT("history"), Session.IsEmpty() ? Player : Player + TEXT("/") + Session);
		const auto* Lines = Row ? Obj(*Row, TEXT("lines")) : nullptr;
		if (const auto* Kept = Lines ? Obj(*Lines, Line) : nullptr) return Kept;
		// The first saves held every line of a player in one row, also the ones that were not heard yet.
		const auto* Old = SpeechRow(Root, TEXT("announcements"), Player);
		const auto* Past = Old ? Obj(*Old, Session.IsEmpty() ? Line : Session + TEXT("|") + Line) : nullptr;
		return Past && Bool(*Past, TEXT("delivered")) ? Past : nullptr;
	}

	void ConvertLines(FESGContext& C, const FString& Player, bool bUnheard)
	{
		const auto* Known = SpeechRow(*C.Root, TEXT("announcements"), Player);
		if (!Known) return;
		const auto Old = Clone(*Known);
		SpeechFamily(C, TEXT("announcements")).RemoveField(Player);
		DropFamily(C, TEXT("announcements"));
		for (const FString& Occurrence : World::SortedKeys(*Old))
		{
			auto Record = Clone(*Obj(*Old, Occurrence));
			const bool bHeard = Bool(*Record, TEXT("delivered"));
			Record->RemoveField(TEXT("delivered"));
			TArray<FString> Parts;
			Occurrence.ParseIntoArray(Parts, TEXT("|"));
			if (!bHeard)
			{
				if (!bUnheard || Parts.Num() != 1) continue;
				auto& Waiting = Ensure(SpeechFamily(C, TEXT("queue")), Player);
				if (Waiting.Values.Num() < MaxWaiting) Waiting.SetObjectField(Occurrence, Record);
			}
			else KeepLine(C, Player, Parts.Num() == 3 ? Parts[0] : FString(), Parts.Num() == 3 ? Parts[1] + TEXT("|") + Parts[2] : Occurrence, Record);
		}
	}

	/** True if these words were counted for their holder already. They were said once, however many ears they reach. */
	static bool IsCounted(const FJsonObject& Entry, const FString& Once)
	{
		return Arr(Entry, TEXT("occurrences")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == Once; });
	}

	static const FJsonObject* HeardEntry(const FJsonObject& Root, const FString& Row, const FString& Key)
	{
		const auto* Heard = SpeechRow(Root, TEXT("heard"), Row);
		return Heard ? Obj(*Heard, MemoryKey(*Obj(Root, TEXT("dialogue")), Key)) : nullptr;
	}

	/** Heard often enough. */
	static bool IsUsedUp(const FJsonObject& Root, const FString& Row, const FString& Key, int64 Cap, const FString& Once)
	{
		const auto* Entry = HeardEntry(Root, Row, Key);
		return Entry && Int(*Entry, TEXT("count")) >= Cap && !IsCounted(*Entry, Once);
	}

	/** Heard often enough, or too short ago. */
	static bool Spent(const FESGContext& C, const FString& Row, const FString& Key, int64 Cap, const FString& Once)
	{
		const auto* Entry = HeardEntry(*C.Root, Row, Key);
		return Entry && (C.Now < Int(*Entry, TEXT("next")) || Int(*Entry, TEXT("count")) >= Cap) && !IsCounted(*Entry, Once);
	}

	/** Once names the words that were said, Occurrence what this one listener heard of them. */
	static void Hear(FESGContext& C, const FString& Player, const FString& Row, const FString& Key, int64 Cooldown, const FString& Once, const FString& Occurrence, const FJsonObject& Line)
	{
		static constexpr int32 KeptOccurrences = 8;
		auto& Entry = MemoryEntry(C, Row, Key);
		if (!IsCounted(Entry, Once))
		{
			Entry.SetNumberField(TEXT("next"), C.Now + Cooldown);
			Entry.SetNumberField(TEXT("count"), Int(Entry, TEXT("count")) + 1);
			if (IsShared(Row))
			{
				auto Last = Arr(Entry, TEXT("occurrences"));
				Last.Add(MakeShared<FJsonValueString>(Once));
				if (Last.Num() > KeptOccurrences) Last.RemoveAt(0);
				Entry.SetArrayField(TEXT("occurrences"), Last);
			}
		}
		FJsonObject Event;
		Event.SetStringField(TEXT("actor"), Player);
		Event.SetStringField(TEXT("subject"), Key);
		Event.SetStringField(TEXT("occurrence"), Occurrence);
		for (const TCHAR* Field : {TEXT("text"), TEXT("speaker"), TEXT("speaker_id"), TEXT("dialogue")})
			if (Line.HasField(Field)) Event.SetField(Field, Line.TryGetField(Field));
		C.Emit(TEXT("dialogue_heard"), Event);
	}

	/** The words that a kept or waiting line of a published dialogue had when it was said. */
	static const FJsonObject* LanguagesOf(const FJsonObject& Root, const FJsonObject& Line)
	{
		return Line.HasField(TEXT("dialogue")) ? WordsOf(Root, Str(Line, TEXT("dialogue")), Int(Line, TEXT("version")), Str(Line, TEXT("text"))) : nullptr;
	}

	void ForLines(const FJsonObject& Root, TFunctionRef<void(const FString& Dialogue, int64 Version, const FString& Text)> Visit)
	{
		auto Look = [&](const FJsonObject* Lines)
		{
			if (Lines)
				for (const auto& Pair : Lines->Values)
					if (const auto* Line = World::AsRow(Pair.Value); Line && Line->HasField(TEXT("dialogue")) && !Line->HasField(TEXT("translations")))
						Visit(Str(*Line, TEXT("dialogue")), Int(*Line, TEXT("version")), Str(*Line, TEXT("text")));
		};
		if (const auto* Queue = SpeechRows(Root, TEXT("queue"))) for (const auto& Pair : Queue->Values) Look(World::AsRow(Pair.Value));
		if (const auto* History = SpeechRows(Root, TEXT("history")))
			for (const auto& Pair : History->Values) if (const auto* Row = World::AsRow(Pair.Value)) Look(Obj(*Row, TEXT("lines")));
		// The reply that led to the present line of an open talk.
		if (const auto* Sessions = SpeechRows(Root, TEXT("sessions")))
			for (const auto& Pair : Sessions->Values)
				if (const auto* Said = World::AsRow(Pair.Value) ? Obj(*World::AsRow(Pair.Value), TEXT("said")) : nullptr; Said && Said->HasField(TEXT("dialogue")))
					Visit(Str(*Said, TEXT("dialogue")), Int(*Said, TEXT("version")), Str(*Said, TEXT("text")));
	}

	static void DropLine(FESGContext& C, FJsonObject& Waiting, const FString& Player, const FString& Occurrence, const TCHAR* Reason)
	{
		const auto* Line = Obj(Waiting, Occurrence);
		FJsonObject Event;
		Event.SetStringField(TEXT("actor"), Player);
		Event.SetStringField(TEXT("subject"), Str(*Line, TEXT("key")));
		Event.SetStringField(TEXT("occurrence"), Occurrence);
		Event.SetStringField(TEXT("reason"), Reason);
		Waiting.RemoveField(Occurrence);
		C.Emit(TEXT("dialogue_line_dropped"), Event);
	}

	/** Make room for a new line on its channel. A louder one may silence or replace what waits there. */
	static bool QueueLine(FESGContext& C, FJsonObject& Waiting, const FString& Player, const FJsonObject& Line, const FJsonObject& A)
	{
		const FString Channel = Str(Line, TEXT("channel"));
		const int64 Priority = Int(Line, TEXT("priority")), Limit = Int(A, TEXT("queue"), MaxWaiting);
		TArray<FString> Others;
		for (const FString& Key : World::SortedKeys(Waiting))
		{
			const auto& Other = *Obj(Waiting, Key);
			const int64 Until = Int(Other, TEXT("expires_at"));
			if (Until && C.Now >= Until) DropLine(C, Waiting, Player, Key, TEXT("expired"));
			else if (Str(Other, TEXT("channel")) != Channel) continue;
			else if (Bool(A, TEXT("interrupts")) && Int(Other, TEXT("priority")) < Priority) DropLine(C, Waiting, Player, Key, TEXT("interrupted"));
			else Others.Add(Key);
		}
		if (Others.Num() >= Limit)
		{
			const FString* Least = nullptr;
			for (const FString& Key : Others)
				if (!Least || Int(*Obj(Waiting, Key), TEXT("priority")) < Int(*Obj(Waiting, *Least), TEXT("priority"))) Least = &Key;
			if (!Least || Int(*Obj(Waiting, *Least), TEXT("priority")) >= Priority) return C.Fail(TEXT("queue_full"));
			DropLine(C, Waiting, Player, *Least, TEXT("replaced"));
		}
		return Waiting.Values.Num() < MaxWaiting || C.Fail(TEXT("queue_full"));
	}

	/** Why a waiting line will never be heard, or nothing. Now < 0 asks without the clock. */
	static const TCHAR* Stale(const FJsonObject& Root, const FString& Player, const FString& Occurrence, const FJsonObject& Line, int64 Now)
	{
		if (const int64 Until = Int(Line, TEXT("expires_at")); Until && Now >= Until) return TEXT("expired");
		return Line.HasField(TEXT("cap")) && IsUsedUp(Root, Str(Line, TEXT("holder"), Player), Str(Line, TEXT("key")), Int(Line, TEXT("cap")), Occurrence) ? TEXT("spent") : nullptr;
	}

	int64 NextLine(const FJsonObject& Root)
	{
		const auto* State = Obj(Root, TEXT("dialogue"));
		if (!State || !Obj(*State, TEXT("queue"))) return -1;
		// Asked after every commit of the world. The answer depends on these two families alone, and a committed one is
		// never changed in place.
		struct FLook { TWeakPtr<FJsonObject> Queue, Heard; int64 Due = -1; };
		static FLook Last;
		auto Family = [&](const TCHAR* Name) { const auto V = State->TryGetField(Name); return V && V->Type == EJson::Object ? V->AsObject() : TSharedPtr<FJsonObject>(); };
		const auto Queue = Family(TEXT("queue")), Heard = Family(TEXT("heard"));
		if (IsInGameThread() && Last.Queue.Pin() == Queue && Last.Heard.Pin() == Heard) return Last.Due;
		int64 First = -1;
		for (const auto& Player : Queue->Values)
			for (const auto& Pair : Player.Value->AsObject()->Values)
			{
				const auto& Line = *Pair.Value->AsObject();
				const int64 Until = Int(Line, TEXT("expires_at")), At = Stale(Root, FString(*Player.Key), FString(*Pair.Key), Line, -1) ? Int(Line, TEXT("at")) : Until ? Until : -1;
				if (At >= 0 && (First < 0 || At < First)) First = At;
			}
		if (IsInGameThread()) Last = {Queue, Heard, First};
		return First;
	}

	int32 SweepLines(FESGContext& C, int64 Limit, bool& bMore)
	{
		int32 Dropped = 0;
		const auto* Queue = SpeechRows(*C.Root, TEXT("queue"));
		if (!Queue) return 0;
		for (const FString& Player : World::SortedKeys(*Queue))
		{
			TArray<TPair<FString, const TCHAR*>> Old;
			const auto& Waits = *SpeechRow(*C.Root, TEXT("queue"), Player);
			for (const FString& Occurrence : World::SortedKeys(Waits))
				if (const TCHAR* Reason = Stale(*C.Root, Player, Occurrence, *Obj(Waits, Occurrence), C.Now))
				{
					if (Dropped + Old.Num() >= Limit) bMore = true;
					else Old.Add({Occurrence, Reason});
				}
			if (Old.IsEmpty()) continue;
			auto& Rows = SpeechFamily(C, TEXT("queue"));
			auto& Waiting = Ensure(Rows, Player);
			for (const auto& Line : Old) DropLine(C, Waiting, Player, Line.Key, Line.Value);
			Dropped += Old.Num();
			if (Waiting.Values.IsEmpty()) Rows.RemoveField(Player);
		}
		DropFamily(C, TEXT("queue"));
		return Dropped;
	}

	// A loose line has no talk. This gives its selector the same view of a listener, a cast and values.
	static TSharedRef<FJsonObject> Stage(const FESGContext& C, const FJsonObject& A, const FString& Listener)
	{
		auto S = MakeShared<FJsonObject>();
		S->SetStringField(TEXT("leader"), Listener);
		auto& M = Ensure(Ensure(*S, TEXT("members")), Listener);
		for (const TCHAR* Field : {TEXT("role"), TEXT("roles")}) if (const auto V = A.TryGetField(Field)) M.SetField(Field, V);
		// The dialogue says who stands behind its names, and the host may say it better.
		const auto* D = A.HasField(TEXT("dialogue")) ? Definition(*C.Root, Str(A, TEXT("dialogue"))) : nullptr;
		for (const auto* From : {D, &A})
			if (const auto* Speakers = From ? Obj(*From, TEXT("speakers")) : nullptr)
				for (const auto& Pair : Speakers->Values)
					if (const auto* Bound = World::AsRow(Pair.Value))
					{
						auto& Slot = Ensure(Ensure(*S, TEXT("speakers")), FString(*Pair.Key));
						for (const auto& Part : Bound->Values) Slot.SetField(Part.Key, Part.Value);
					}
		if (const auto V = A.TryGetField(TEXT("args"))) S->SetField(TEXT("locals"), V);
		if (const auto V = A.TryGetField(TEXT("group"))) S->SetField(TEXT("group"), V);
		return S;
	}

	static bool SayTo(FESGContext& C, const FJsonObject& A, const FJsonObject& Line, const FString& Listener, const FString& Culture, FJsonObject& Out)
	{
		const FString Occurrence = Str(A, TEXT("occurrence")), Per = Str(Line, TEXT("per"), TEXT("listener"));
		ConvertLines(C, Listener);
		const auto* Queued = SpeechRow(*C.Root, TEXT("queue"), Listener);
		if ((Queued && Queued->HasField(Occurrence)) || FindLine(*C.Root, Listener, FString(), Occurrence)) return C.Fail(TEXT("invalid_line"));
		const auto S = Stage(C, A, Listener);
		if (A.HasField(TEXT("dialogue"))) S->SetStringField(TEXT("dialogue"), Str(A, TEXT("dialogue")));
		const FString Speaker = PartnerOf(*S, Line);
		const FString Holder = HolderRow(*S, Per, Listener, Speaker);
		if (Holder.IsEmpty()) return C.Fail(TEXT("unknown_holder"));
		FString Reason, Text = Str(Line, TEXT("text"));
		FString Key = MemoryOf(*S, Line, Str(A, TEXT("line")));
		const auto& Variants = Arr(Line, TEXT("variants"));
		if (!Variants.IsEmpty())
		{
			if (Key.IsEmpty() || Variants.Num() > 256) return C.Fail(TEXT("invalid_line"));
			auto& Deck = Ensure(Ensure(SpeechFamily(C, TEXT("shuffle")), Holder), MemoryKey(C.State(TEXT("dialogue")), Key));
			// A changed set of lines begins a new round.
			const auto Before = Deck.TryGetField(TEXT("original"));
			if (Before && !Same(*Before, FJsonValueArray(Variants)))
			{
				const auto Seed = Deck.TryGetField(TEXT("seed")), Last = Deck.TryGetField(TEXT("previous"));
				Deck.Values.Reset();
				if (Seed) Deck.SetField(TEXT("seed"), Seed);
				if (Last) Deck.SetField(TEXT("previous"), Last);
			}
			Deck.SetArrayField(TEXT("original"), Variants);
			if (!Deck.HasField(TEXT("seed"))) Deck.SetNumberField(TEXT("seed"), FreshSeed(C, A, Holder + TEXT("|") + Key));
			// Several listeners of one holder hear the same words.
			if (Str(Deck, TEXT("occurrence")) == Occurrence) Text = Str(Deck, TEXT("said"));
			else
			{
				if (!PickText(C, *S, Line, Listener, {Deck, TEXT("deck"), Deck, TEXT("previous"), [&](int32 Bound) { return DrawFrom(Deck, Bound); }}, Text, Reason)) return C.Fail(Reason);
				if (Text.IsEmpty()) return C.Fail(TEXT("line_unavailable"));
				if (IsShared(Holder))
				{
					Deck.SetStringField(TEXT("occurrence"), Occurrence);
					Deck.SetStringField(TEXT("said"), Text);
				}
			}
		}
		if (Key.IsEmpty()) Key = Text;
		if (Key.IsEmpty() || !Id(Text)) return C.Fail(TEXT("invalid_line"));
		if (Spent(C, Holder, Key, Int(Line, TEXT("cap"), MAX_int64), Occurrence)) return C.Fail(TEXT("line_unavailable"));
		auto Record = MakeShared<FJsonObject>();
		SelectText(C, *S, Line, Text, Listener, *Record);
		Record->SetStringField(TEXT("key"), Key);
		Record->SetStringField(TEXT("holder"), Holder);
		Record->SetStringField(TEXT("channel"), Str(A, TEXT("channel"), TEXT("ambient")));
		Record->SetNumberField(TEXT("priority"), Int(A, TEXT("priority")));
		Record->SetNumberField(TEXT("at"), C.Now);
		for (const TCHAR* Field : {TEXT("cap"), TEXT("cooldown")}) if (Line.HasField(Field)) Record->SetField(Field, Line.TryGetField(Field));
		if (A.HasField(TEXT("ttl"))) Record->SetNumberField(TEXT("expires_at"), C.Now + Int(A, TEXT("ttl")));
		if (const auto* Speakers = Obj(*S, TEXT("speakers")))
			if (const auto* Bound = Obj(*Speakers, Str(*Record, TEXT("speaker"))))
			{
				if (Bound->HasField(TEXT("id"))) Record->SetField(TEXT("speaker_id"), Bound->TryGetField(TEXT("id")));
				if (Bound->HasField(TEXT("generation"))) Record->SetField(TEXT("generation"), Bound->TryGetField(TEXT("generation")));
			}
		const auto* Texts = Obj(Line, TEXT("texts"));
		if (Texts)
		{
			const auto* Languages = Obj(*Texts, Str(*Record, TEXT("text")));
			if (!Languages || !Languages->HasTypedField<EJson::String>(TEXT("en")) || Languages->Values.Num() > 32) return C.Fail(TEXT("missing_text"));
			// The author has to name every word. Whether each has a value for this listener is another question.
			TSet<FString> Words;
			auto Named = [&](const FJsonObject& Row) { if (const auto* List = Obj(Row, TEXT("words"))) for (const auto& Pair : List->Values) Words.Add(FString(*Pair.Key)); };
			Named(Line);
			for (const auto& V : Variants) if (const auto* O = World::AsRow(V)) Named(*O);
			if (const auto* Roles = Obj(Line, TEXT("by_role"))) for (const auto& Pair : Roles->Values) if (const auto* O = World::AsRow(Pair.Value)) Named(*O);
			for (const auto& Pair : Languages->Values)
			{
				TSet<FString> Names, Numbers;
				if (!Id(FString(*Pair.Key)) || Pair.Value->Type != EJson::String || !PatternNames(Pair.Value->AsString(), Names, Numbers)) return C.Fail(TEXT("invalid_translation"));
				for (const FString& Name : Names) if (!Words.Contains(Name)) return C.Fail(TEXT("invalid_translation"));
			}
			Record->SetObjectField(TEXT("translations"), Clone(*Languages));
		}
		else if (A.HasField(TEXT("dialogue")))
		{
			Record->SetStringField(TEXT("dialogue"), Str(A, TEXT("dialogue")));
			Record->SetNumberField(TEXT("version"), Int(*Definition(*C.Root, Str(A, TEXT("dialogue"))), TEXT("version")));
		}
		auto& Waiting = Ensure(SpeechFamily(C, TEXT("queue")), Listener);
		if (!QueueLine(C, Waiting, Listener, *Record, A)) return false;
		Waiting.SetObjectField(Occurrence, Record);
		Caption(*Record, LanguagesOf(*C.Root, *Record), Culture, Out);
		return C.Error.IsEmpty();
	}

	/** Loose speech: a bark, a cheer, a voice from the tower. It is only planned here. dialogue_deliver counts it. */
	static bool SayLine(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		if (!Id(Str(A, TEXT("occurrence")))) return C.Fail(TEXT("invalid_occurrence"));
		auto Line = MakeShared<FJsonObject>();
		if (A.HasField(TEXT("dialogue")))
		{
			const auto* D = Definition(*C.Root, Str(A, TEXT("dialogue")));
			const auto* Nodes = D ? Obj(*D, TEXT("nodes")) : nullptr;
			const auto* N = Nodes ? Obj(*Nodes, Str(A, TEXT("line"))) : nullptr;
			if (!N || Str(*N, TEXT("type")) != TEXT("line")) return C.Fail(D ? TEXT("unknown_line") : TEXT("missing_dialogue"));
			Line->Values = N->Values;
		}
		for (const TCHAR* Field : {TEXT("text"), TEXT("variants"), TEXT("picks"), TEXT("after"), TEXT("fallback"), TEXT("speaker"), TEXT("words"),
			TEXT("by_role"), TEXT("shows"), TEXT("cap"), TEXT("cooldown"), TEXT("per"), TEXT("texts")})
			if (const auto V = A.TryGetField(Field)) Line->SetField(Field, V);
		if (A.HasField(TEXT("key"))) Line->SetField(TEXT("memory"), A.TryGetField(TEXT("key")));
		// The same check as for the line of a graph. What it says about answers and time has no meaning here.
		auto Sample = MakeShared<FJsonObject>();
		for (const TCHAR* Field : {TEXT("text"), TEXT("variants"), TEXT("picks"), TEXT("after"), TEXT("fallback"), TEXT("speaker"), TEXT("words"),
			TEXT("by_role"), TEXT("shows"), TEXT("cap"), TEXT("cooldown"), TEXT("per"), TEXT("memory")})
			if (const auto V = Line->TryGetField(Field)) Sample->SetField(Field, V);
		Sample->SetStringField(TEXT("type"), TEXT("line"));
		FJsonObject Page;
		Ensure(Page, TEXT("nodes")).SetObjectField(TEXT("line"), Sample);
		for (const auto& Problem : Inspect(C, Page, FString(), false))
		{
			C.Where = Problem.Field;
			return C.Fail(Problem.Reason.StartsWith(TEXT("invalid_words")) || !Problem.bShape ? Problem.Reason : FString(TEXT("invalid_line")));
		}
		const FString Culture = Str(A, TEXT("culture"), TEXT("en"));
		TArray<FString> Audience;
		if (A.HasField(TEXT("listeners"))) for (const auto& V : Arr(A, TEXT("listeners"))) Audience.Add(V->AsString());
		else if (A.HasField(TEXT("listener")) || !A.HasField(TEXT("audience"))) Audience.Add(Str(A, TEXT("listener"), C.Issuer));
		else
		{
			const auto* Rules = Obj(*C.Root, TEXT("rules"));
			const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
			const auto* Group = Groups ? Obj(*Groups, Str(A, TEXT("audience"))) : nullptr;
			if (Group) Audience = World::SortedKeys(*Group);
		}
		if (Audience.Num() > MaxMembers) return C.Fail(TEXT("too_many_listeners"));
		if (Audience.Num() == 1 && !Bool(A, TEXT("optional")))
		{
			auto Out = MakeShared<FJsonObject>();
			if (!SayTo(C, A, *Line, Audience[0], Culture, *Out)) return false;
			C.Output = Out;
			return true;
		}
		// One listener who has heard enough does not silence the line for the others.
		auto Staged = MakeShared<FJsonObject>(), Skipped = MakeShared<FJsonObject>();
		for (const FString& Listener : Audience)
		{
			auto Out = MakeShared<FJsonObject>();
			FString Refusal;
			if (C.Attempt([&] { return SayTo(C, A, *Line, Listener, Culture, *Out); }, Refusal)) Staged->SetObjectField(Listener, Out);
			else if (Refusal == TEXT("line_unavailable") || Refusal == TEXT("queue_full")) Skipped->SetStringField(Listener, Refusal);
			else return C.Fail(Refusal);
		}
		if (Staged->Values.IsEmpty() && !Bool(A, TEXT("optional"))) return C.Fail(TEXT("line_unavailable"));
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetBoolField(TEXT("staged"), Staged->Values.Num() > 0);
		C.Output->SetObjectField(TEXT("listeners"), Staged);
		C.Output->SetObjectField(TEXT("skipped"), Skipped);
		return true;
	}

	/** The line of a talk that a member has on screen, or the reply that led to it. */
	static bool DeliverTold(FESGContext& C, const FJsonObject& A, const FString& Player)
	{
		const FString Session = Str(A, TEXT("session")), Membership = Str(A, TEXT("membership"));
		const auto* S = FindTalk(*C.Root, Session);
		const auto* Members = S ? Obj(*S, TEXT("members")) : nullptr;
		const auto* M = Members ? Obj(*Members, Player) : nullptr;
		const int64 Step = Int(A, TEXT("step"), -1);
		if (!M || Membership != Str(*M, TEXT("membership")) || Step < 1 || IsRevoked(*S, Player)) return C.Fail(TEXT("not_member"));
		if (!ProviderAvailable(*S)) return C.Fail(TEXT("dialogue_suspended"));
		const FString Phase = Str(*S, TEXT("phase")), Line = Membership + TEXT("|") + LexToString(Step);
		const auto* Said = Obj(*S, TEXT("said"));
		const bool bReply = Said && Int(*Said, TEXT("step")) == Step;
		const auto* Frozen = bReply ? Said : Obj(*M, TEXT("speech"));
		if (!bReply && (Step != Int(*S, TEXT("step")) || (Phase != TEXT("waiting") && Phase != TEXT("confirming")))) return C.Fail(TEXT("unknown_line"));
		if (!Frozen || !Id(Str(*Frozen, TEXT("text")))) return C.Fail(TEXT("invalid_line"));
		const auto Slot = Str(*Frozen, TEXT("speaker"));
		const auto* Speakers = Obj(*S, TEXT("speakers"));
		const auto* Bound = Speakers ? Obj(*Speakers, Slot) : nullptr;
		// A new actor under an old name has not spoken the line that the last one began.
		if (A.HasField(TEXT("generation")) && (!Bound || Int(A, TEXT("generation")) != Int(*Bound, TEXT("generation"), -1))) return C.Fail(TEXT("stale_speaker"));
		ConvertLines(C, Player);
		if (FindLine(*C.Root, Player, Session, Line)) return C.Fail(TEXT("line_unavailable"));
		auto Record = Clone(*Frozen);
		const FString Node = Str(*S, TEXT("node")), Text = Str(*Frozen, TEXT("text"));
		const auto* Graph = GraphPart(*C.Root, *S, *S, TEXT("nodes"));
		const auto* N = Graph && !bReply ? Obj(*Graph, Node) : nullptr;
		if (Bound && Bound->HasField(TEXT("id"))) Record->SetField(TEXT("speaker_id"), Bound->TryGetField(TEXT("id")));
		// A reply names the dialogue in which it was chosen. The talk may stand in another one since.
		if (S->HasField(TEXT("dialogue")))
		{
			for (const TCHAR* Field : {TEXT("dialogue"), TEXT("version")}) if (!Record->HasField(Field)) Record->SetField(Field, S->TryGetField(Field));
		}
		else if (const auto* Texts = Obj(*S, TEXT("texts")); Texts && !Record->HasField(TEXT("translations")))
			if (const auto* Languages = Obj(*Texts, Text)) Record->SetObjectField(TEXT("translations"), Clone(*Languages));
		// Shown, but not counted: the listener has heard this line often enough. It can still be read again.
		FString Key = N ? MemoryOf(*S, *N, Node) : FString();
		if (Key.IsEmpty()) Key = Text;
		const FString Holder = N ? HolderRow(*S, Str(*N, TEXT("per"), TEXT("listener")), Player, Slot.IsEmpty() ? PartnerOf(*S, *N) : SpeakerId(*S, Slot)) : Player;
		// The members of a talk hear one and the same line.
		const FString Once = Session + TEXT("|") + LexToString(Step);
		const bool bCounts = !Holder.IsEmpty() && !Spent(C, Holder, Key, N ? Int(*N, TEXT("cap"), MAX_int64) : MAX_int64, Once);
		Record->SetStringField(TEXT("key"), Key);
		const auto Saved = Clone(*Record);
		KeepLine(C, Player, Session, Line, Record);
		if (bCounts) Hear(C, Player, Holder, Key, N ? Int(*N, TEXT("cooldown")) : 0, Once, Session + TEXT("|") + Line, *Saved);
		C.Output = MakeShared<FJsonObject>();
		Caption(*Saved, LanguagesOf(*C.Root, *Saved), Str(A, TEXT("culture"), TEXT("en")), *C.Output);
		C.Output->SetBoolField(TEXT("counted"), bCounts);
		return true;
	}

	// A planned line consumes no hearing quota. Only a trusted delivery changes memory.
	static bool Deliver(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		const FString Player = Str(A, TEXT("listener"), C.Issuer), Occurrence = Str(A, TEXT("occurrence"));
		if (A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope) return C.Fail(TEXT("not_member"));
		if (!Id(Player)) return C.Fail(TEXT("invalid_listener"));
		if (A.HasField(TEXT("session"))) return DeliverTold(C, A, Player);
		if (!Id(Occurrence)) return C.Fail(TEXT("invalid_occurrence"));
		ConvertLines(C, Player);
		if (FindLine(*C.Root, Player, FString(), Occurrence)) return C.Fail(TEXT("line_unavailable"));
		const auto* Queued = SpeechRow(*C.Root, TEXT("queue"), Player);
		const auto* Line = Queued ? Obj(*Queued, Occurrence) : nullptr;
		if (!Line || (Int(*Line, TEXT("expires_at")) && C.Now >= Int(*Line, TEXT("expires_at")))) return C.Fail(TEXT("unknown_line"));
		if (A.HasField(TEXT("generation")) && Int(A, TEXT("generation")) != Int(*Line, TEXT("generation"), -1)) return C.Fail(TEXT("stale_speaker"));
		const auto Record = Clone(*Line);
		const FString Key = Str(*Record, TEXT("key")), Holder = Str(*Record, TEXT("holder"), Player);
		if (Spent(C, Holder, Key, Int(*Record, TEXT("cap"), MAX_int64), Occurrence)) return C.Fail(TEXT("line_unavailable"));
		auto& Rows = SpeechFamily(C, TEXT("queue"));
		auto& Waiting = Ensure(Rows, Player);
		Waiting.RemoveField(Occurrence);
		if (Waiting.Values.IsEmpty()) Rows.RemoveField(Player);
		DropFamily(C, TEXT("queue"));
		Hear(C, Player, Holder, Key, Int(*Record, TEXT("cooldown")), Occurrence, Occurrence, *Record);
		C.Output = MakeShared<FJsonObject>();
		Caption(*Record, LanguagesOf(*C.Root, *Record), Str(A, TEXT("culture"), TEXT("en")), *C.Output);
		auto Past = Clone(*Record);
		for (const TCHAR* Field : {TEXT("cap"), TEXT("cooldown"), TEXT("holder"), TEXT("channel"), TEXT("priority"), TEXT("expires_at"), TEXT("generation")}) Past->RemoveField(Field);
		KeepLine(C, Player, FString(), Occurrence, Past);
		return true;
	}

	static bool Replay(FESGContext& C, const FJsonObject& A)
	{
		if (A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope) return C.Fail(TEXT("not_member"));
		const FString Session = Str(A, TEXT("session"));
		FString Line = Str(A, TEXT("occurrence"));
		if (!Session.IsEmpty())
		{
			const auto* S = FindTalk(*C.Root, Session);
			const auto* Members = S ? Obj(*S, TEXT("members")) : nullptr;
			const auto* M = Members ? Obj(*Members, C.Issuer) : nullptr;
			const FString Membership = Str(A, TEXT("membership"));
			if (!M || Membership != Str(*M, TEXT("membership")) || Int(A, TEXT("step"), -1) < 1 || IsRevoked(*S, C.Issuer)) return C.Fail(TEXT("not_member"));
			Line = Membership + TEXT("|") + LexToString(Int(A, TEXT("step")));
		}
		else if (!Id(Line)) return C.Fail(TEXT("invalid_occurrence"));
		const auto* Past = FindLine(*C.Root, C.Issuer, Session, Line);
		if (!Past) return C.Fail(TEXT("unknown_line"));
		Caption(*Past, LanguagesOf(*C.Root, *Past), Str(A, TEXT("culture"), TEXT("en")), *C.Output);
		return true;
	}

	/** A member may ask about the own talk. So may the graph of a talk, whomever its question is about. */
	static bool MayAskTalk(const FESGContext& C, const FJsonObject* S)
	{
		const auto* Members = S ? Obj(*S, TEXT("members")) : nullptr;
		return Members && ((C.CallingFeature == TEXT("dialogue") && !C.bResolvedIntent) || (Members->HasField(C.Issuer) && !IsRevoked(*S, C.Issuer)));
	}

	/** How often something happened: a visit, a delivered line, an accepted answer or a completed outcome. */
	static bool Times(FESGContext& C, const FJsonObject& A)
	{
		if (A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope) return C.Fail(TEXT("not_member"));
		const FString Per = Str(A, TEXT("per"), TEXT("listener")), Event = Str(A, TEXT("event"), TEXT("delivered")), Session = Str(A, TEXT("session"));
		// What somebody else has heard is between that player and the host.
		const FString Player = Str(A, TEXT("player"), C.Issuer);
		if (Player != C.Issuer && (C.bResolvedIntent || C.VisibleQuestions)) return C.Fail(TEXT("access_denied"));
		FString Key = Str(A, TEXT("key"));
		if (Key.IsEmpty() && A.HasField(TEXT("dialogue")) && !A.HasField(TEXT("node")) && Per != TEXT("session"))
		{
			// The whole dialogue: every end at which it counts as finished, or every line and answer of it.
			FJsonObject Whom;
			if (A.HasField(TEXT("group"))) Whom.SetStringField(TEXT("group"), Str(A, TEXT("group")));
			const FString Name = Str(A, TEXT("dialogue")), Holder = HolderRow(Whom, Per, Player, Str(A, TEXT("speaker")));
			if (Holder.IsEmpty()) return C.Fail(TEXT("unknown_holder"));
			int64 Total = 0;
			if (const auto* D = Definition(*C.Root, Name); D && Obj(*D, TEXT("nodes")))
				for (const auto& Pair : Obj(*D, TEXT("nodes"))->Values)
				{
					const FString Own = Str(*Pair.Value->AsObject(), TEXT("memory"));
					Total += Remembered(*C.Root, Holder, Own.IsEmpty() ? Name + TEXT("/") + Pair.Key : Own, Event);
				}
			C.Output->SetNumberField(TEXT("count"), Total);
			return true;
		}
		if (Key.IsEmpty() && A.HasField(TEXT("dialogue"))) Key = Str(A, TEXT("dialogue")) + TEXT("/") + Str(A, TEXT("node"));
		// In a graph that is not published a node counts under its own name, and only in its talk.
		if (Key.IsEmpty() && Per == TEXT("session")) Key = Str(A, TEXT("node"));
		if (Key.IsEmpty() || (A.HasField(TEXT("key")) && !Id(Key))) return C.Fail(TEXT("invalid_key"));
		if (Per == TEXT("session"))
		{
			const auto* S = FindTalk(*C.Root, Session);
			if (!MayAskTalk(C, S)) return C.Fail(TEXT("not_member"));
			const auto* Counts = Obj(*S, TEXT("counts"));
			const auto* Own = Counts ? Obj(*Counts, Event) : nullptr;
			C.Output->SetNumberField(TEXT("count"), Own ? Int(*Own, Key) : 0);
			return true;
		}
		FJsonObject S;
		if (A.HasField(TEXT("group"))) S.SetStringField(TEXT("group"), Str(A, TEXT("group")));
		const FString Row = HolderRow(S, Per, Player, Str(A, TEXT("speaker")));
		if (Row.IsEmpty()) return C.Fail(TEXT("unknown_holder"));
		C.Output->SetNumberField(TEXT("count"), Remembered(*C.Root, Row, Key, Event));
		return true;
	}

	/** An authored key, or a node of a published dialogue as "ferry/greeting". */
	static bool NamesMemory(const FString& Key)
	{
		FString Dialogue, Node;
		return Id(Key) || (Key.Split(TEXT("/"), &Dialogue, &Node) && Id(Dialogue) && Id(Node));
	}

	static FString KnowledgeRow(const FJsonObject& A)
	{
		const FString Speaker = Str(A, TEXT("speaker"));
		return HolderRow(FJsonObject(), Speaker.IsEmpty() ? TEXT("listener") : TEXT("relationship"), Str(A, TEXT("player")), Speaker);
	}

	/** What a player knows from talks, for the keys that the host names. Together with dialogue_remember it carries this
	 * knowledge to another world. Nothing leaves a world without being named. */
	static bool ReadMemory(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("dialogue_authority"));
		const auto& Keys = Arr(A, TEXT("keys"));
		if (Keys.IsEmpty() || Keys.Num() > 256) return C.Fail(TEXT("invalid_key"));
		auto Out = MakeShared<FJsonObject>();
		for (const auto& V : Keys)
		{
			const FString Key = V && V->Type == EJson::String ? V->AsString() : FString();
			if (!NamesMemory(Key)) return C.Fail(TEXT("invalid_key"));
			if (const auto Known = Knowledge(*C.Root, KnowledgeRow(A), Key)) Out->SetObjectField(Key, Known);
		}
		C.Output->SetObjectField(TEXT("memory"), Out);
		return true;
	}

	/** Give a player this knowledge. The larger number wins, so a repeated import changes nothing. Clear takes keys
	 * away, for a visitor who went home. */
	static bool AddMemory(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		const auto* Memory = Obj(A, TEXT("memory"));
		const auto& Clear = Arr(A, TEXT("clear"));
		if ((!Memory && Clear.IsEmpty()) || (Memory && Memory->Values.Num() > 256) || Clear.Num() > 256) return C.Fail(TEXT("invalid_memory"));
		int64 Changed = 0;
		const FString Holder = KnowledgeRow(A);
		for (const auto& V : Clear)
		{
			const FString Key = V && V->Type == EJson::String ? V->AsString() : FString();
			if (!NamesMemory(Key)) return C.Fail(TEXT("invalid_memory"));
			const auto* Heard = SpeechRow(*C.Root, TEXT("heard"), Holder);
			const FString Name = Heard ? MemoryKey(*Obj(*C.Root, TEXT("dialogue")), Key) : FString();
			if (!Heard || !Heard->HasField(Name)) continue;
			auto& Rows = SpeechFamily(C, TEXT("heard"));
			auto& Row = Ensure(Rows, Holder);
			Row.RemoveField(Name);
			if (Row.Values.IsEmpty()) Rows.RemoveField(Holder);
			DropFamily(C, TEXT("heard"));
			++Changed;
		}
		if (Memory) for (const FString& Key : World::SortedKeys(*Memory))
		{
			const auto* Counts = Obj(*Memory, Key);
			C.Where = TEXT("memory.") + Key;
			if (!Counts || !NamesMemory(Key)) return C.Fail(TEXT("invalid_memory"));
			for (const auto& Pair : Counts->Values)
			{
				const int64 Count = Pair.Value->Type == EJson::Number ? Int(*Counts, FString(*Pair.Key)) : 0;
				bool bKnown = false;
				for (const TCHAR* Event : MemoryEvents) bKnown |= Pair.Key == Event;
				if (!bKnown || Count < 1 || Count > MAX_int32) return C.Fail(TEXT("invalid_memory"));
				if (Remembered(*C.Root, Holder, Key, FString(*Pair.Key)) >= Count) continue;
				MemoryEntry(C, Holder, Key).SetNumberField(CounterOf(FString(*Pair.Key)), Count);
				++Changed;
			}
		}
		C.Where.Reset();
		C.Output->SetNumberField(TEXT("count"), Changed);
		return true;
	}

	static bool Visited(FESGContext& C, const FJsonObject& A)
	{
		if (A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope) return C.Fail(TEXT("not_member"));
		const auto* S = FindTalk(*C.Root, Str(A, TEXT("session")));
		FString Node = Str(A, TEXT("node"));
		if (!Id(Node) || !MayAskTalk(C, S)) return C.Fail(TEXT("not_member"));
		const FString Dialogue = Str(A, TEXT("dialogue"));
		if (!Dialogue.IsEmpty() && Dialogue != Str(*S, TEXT("first"))) Node = Dialogue + TEXT("/") + Node;
		const auto* Visits = Obj(*S, TEXT("visits"));
		const int64 Count = Visits ? Int(*Visits, Node) : 0;
		C.Output->SetBoolField(TEXT("value"), Count > 0);
		C.Output->SetNumberField(TEXT("count"), Count);
		return true;
	}

	static TSharedRef<FJsonObject> ShownLine(const FESGContext& C, const FJsonObject& Line, const FString& Culture)
	{
		auto Out = MakeShared<FJsonObject>();
		Caption(Line, LanguagesOf(*C.Root, Line), Culture, *Out);
		for (const TCHAR* Field : {TEXT("at"), TEXT("speaker_id"), TEXT("generation"), TEXT("channel"), TEXT("priority"), TEXT("expires_at")})
			if (const auto V = Line.TryGetField(Field)) Out->SetField(Field, V);
		return Out;
	}

	/** View of one player: the loose lines that wait to be played, by occurrence. */
	static bool OwnLines(FESGContext& C, const FJsonObject& A)
	{
		auto Out = MakeShared<FJsonObject>();
		if (const auto* Queued = SpeechRow(*C.Root, TEXT("queue"), C.Issuer))
			for (const auto& Pair : Queued->Values)
			{
				const auto& Line = *Pair.Value->AsObject();
				// Too late to begin it now, or enough of it for the moment. Both change with the clock alone.
				const FString Holder = Str(Line, TEXT("holder"), C.Issuer), Key = Str(Line, TEXT("key"));
				const auto* Heard = HeardEntry(*C.Root, Holder, Key);
				C.bLiveQuestion |= Line.HasField(TEXT("expires_at")) || (Heard && C.Now < Int(*Heard, TEXT("next")));
				if (const int64 Until = Int(Line, TEXT("expires_at")); Until && C.Now >= Until) continue;
				if (Spent(C, Holder, Key, Int(Line, TEXT("cap"), MAX_int64), FString(*Pair.Key))) continue;
				Out->SetObjectField(Pair.Key, ShownLine(C, Line, Str(A, TEXT("culture"), TEXT("en"))));
			}
		C.Output->SetObjectField(TEXT("lines"), Out);
		return true;
	}

	/** View of one player: what the player heard, of one talk or of the loose lines. */
	static bool OwnHistory(FESGContext& C, const FJsonObject& A)
	{
		const FString Session = Str(A, TEXT("session"));
		const auto* Row = SpeechRow(*C.Root, TEXT("history"), Session.IsEmpty() ? C.Issuer : C.Issuer + TEXT("/") + Session);
		auto Out = MakeShared<FJsonObject>();
		const auto* S = Session.IsEmpty() ? nullptr : FindTalk(*C.Root, Session);
		if (S && IsRevoked(*S, C.Issuer)) return C.Fail(TEXT("not_member"));
		if (const auto* Kept = Row ? Obj(*Row, TEXT("lines")) : nullptr)
			for (const auto& Pair : Kept->Values)
			{
				const auto Line = ShownLine(C, *Pair.Value->AsObject(), Str(A, TEXT("culture"), TEXT("en")));
				Line->SetNumberField(TEXT("order"), Int(*Pair.Value->AsObject(), TEXT("n")));
				Out->SetObjectField(Pair.Key, Line);
			}
		C.Output->SetObjectField(TEXT("lines"), Out);
		return true;
	}
}

void RegisterESGDialogueSpeech()
{
	using namespace ESG::Dialogue;
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_say_line"), &SayLine, TEXT("host occurrence:id listener:id? listeners:ids? audience:id? dialogue:id? line:id? text:id? variants:array? picks:first|random|sequence|shuffle|best? after:cycle|stop? fallback:id? key:id? speaker:id? speakers:object? role:id? roles:ids? by_role:object? words:object? args:object? texts:object? shows:object? cap:count? cooldown:int? per:listener|speaker|relationship|group|world? group:id? seed:int? priority:int? channel:id? interrupts:bool? queue:count? ttl:count? optional:bool? culture:id? > text:text? speaker:id? words:object? shows:object? localized:text? staged:bool? listeners:object? skipped:object?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_deliver"), &Deliver, TEXT("host occurrence:id? session:id? membership:id? step:int? listener:id? generation:int? scope:id? culture:id? > text:text speaker:id? words:object? shows:object? localized:text? counted:bool?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_replay"), &Replay, TEXT("view occurrence:id? session:id? membership:id? step:int? scope:id? culture:id? > text:text speaker:id? words:object? shows:object? localized:text?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_times"), &Times, TEXT("ask key:id? dialogue:id? node:id? event:delivered|answered|completed|visit? per:session|listener|speaker|relationship|group|world? player:id? speaker:id? group:id? session:id? scope:id? > count:int"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_memory"), &ReadMemory, TEXT("host ask player:id speaker:id? keys:array > memory:object"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_remember"), &AddMemory, TEXT("host player:id speaker:id? memory:object? clear:array? > count:int"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_visited"), &Visited, TEXT("ask session:id? node:id dialogue:id? scope:id? > value:bool count:int"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_lines"), &OwnLines, TEXT("view culture:id? > lines:object"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_history"), &OwnHistory, TEXT("view session:id? culture:id? > lines:object"));
}
