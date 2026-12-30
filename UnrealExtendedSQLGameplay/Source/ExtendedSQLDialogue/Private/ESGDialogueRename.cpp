// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

// A published dialogue gets another ID after people have saved. Its open and finished talks, its memory, the heard
// lines and every dialogue that calls it follow here. The plans and filters of other features follow through Rules.
namespace ESG::Dialogue
{
	struct FNewId
	{
		FString From, To;

		/** "ferry" itself, or something of it such as "ferry/fare". */
		bool Follow(FString& Text, bool bPartOnly = false) const
		{
			if (!bPartOnly && Text.Equals(From, ESearchCase::CaseSensitive))
			{
				Text = To;
				return true;
			}
			if (!Text.StartsWith(From + TEXT("/"), ESearchCase::CaseSensitive)) return false;
			Text = To + Text.Mid(From.Len());
			return true;
		}
	};

	static bool FollowValue(FValue& V, const FNewId& N, bool bNamed, bool bKey);

	/** Row is a private copy. The fields are those of nodes, actions, questions and saved places alike. */
	static bool FollowFields(FJsonObject& Row, const FNewId& N)
	{
		bool bFound = false;
		for (auto& Pair : Row.Values)
		{
			const bool bNamed = Pair.Key == TEXT("dialogue") || Pair.Key == TEXT("dialogues") || Pair.Key == TEXT("dialogue_id");
			// A memory key names the dialogue only as the first half of "ferry/fare".
			const bool bKey = Pair.Key == TEXT("key") || Pair.Key == TEXT("keys");
			bFound |= FollowValue(Pair.Value, N, bNamed, bKey);
		}
		return bFound;
	}

	static bool FollowValue(FValue& V, const FNewId& N, bool bNamed, bool bKey)
	{
		if (!V) return false;
		if (V->Type == EJson::Object) return FollowFields(*V->AsObject(), N);
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			bool bFound = false;
			for (auto& Item : Items) bFound |= FollowValue(Item, N, bNamed, bKey);
			if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
			return bFound;
		}
		FString Text = V->Type == EJson::String && (bNamed || bKey) ? V->AsString() : FString();
		if (Text.IsEmpty() || !N.Follow(Text, bKey)) return false;
		V = MakeShared<FJsonValueString>(Text);
		return true;
	}

	/** The names in a map such as the visits of a talk or the memory of a player. */
	static bool FollowNames(FJsonObject& Map, const FNewId& N)
	{
		TArray<FString> Old;
		for (const auto& Pair : Map.Values) if (FString(*Pair.Key).StartsWith(N.From + TEXT("/"), ESearchCase::CaseSensitive)) Old.Add(FString(*Pair.Key));
		for (const FString& Key : Old)
		{
			// There may be memory of an earlier dialogue with the new name.
			FString Name = Key;
			N.Follow(Name);
			JoinEntry(Map, Key, Name);
		}
		return Old.Num() > 0;
	}

	static bool FollowPart(FJsonObject& Row, const TCHAR* Part, const FNewId& N) { return Obj(Row, Part) && FollowNames(Ensure(Row, Part), N); }

	static bool FollowTalk(FJsonObject& S, const FNewId& N)
	{
		bool bFound = FollowFields(S, N);
		if (FString First = Str(S, TEXT("first")); N.Follow(First))
		{
			S.SetStringField(TEXT("first"), First);
			bFound = true;
		}
		for (const TCHAR* Part : {TEXT("visits"), TEXT("decks"), TEXT("previous")}) bFound |= FollowPart(S, Part, N);
		if (Obj(S, TEXT("counts"))) for (const TCHAR* Event : MemoryEvents) bFound |= FollowPart(Ensure(S, TEXT("counts")), Event, N);
		return bFound;
	}

	/** Every row that Follow changed. The others stay shared with the last commit. */
	static int64 FollowRows(FESGContext& C, const TCHAR* Family, TFunctionRef<bool(FJsonObject&)> Follow)
	{
		const auto* State = Obj(*C.Root, TEXT("dialogue"));
		const auto* Rows = State ? Obj(*State, Family) : nullptr;
		if (!Rows) return 0;
		int64 Count = 0;
		for (const FString& Key : World::SortedKeys(*Rows))
		{
			const auto* Known = Obj(*Obj(*Obj(*C.Root, TEXT("dialogue")), Family), Key);
			const auto Copy = Known ? Clone(*Known) : MakeShared<FJsonObject>();
			if (!Known || !Follow(*Copy)) continue;
			Ensure(C.State(TEXT("dialogue")), Family).SetObjectField(Key, Copy);
			++Count;
		}
		return Count;
	}

	static bool RenameDialogue(FESGContext& C, const FJsonObject& A)
	{
		const FNewId N{Str(A, TEXT("dialogue")), Str(A, TEXT("to"))};
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("dialogue_authority"));
		if (!Id(N.From) || !Id(N.To) || N.From.Equals(N.To, ESearchCase::CaseSensitive)) return C.Fail(TEXT("invalid_rename"));
		const auto* Old = Definition(*C.Root, N.From);
		const auto* New = Definition(*C.Root, N.To);
		// A host may repeat its content script on every start.
		if (!Old && !New) return C.Fail(TEXT("missing_dialogue"));
		C.Output->SetNumberField(TEXT("count"), 0);
		if (!Old) return true;
		if (New) return C.Fail(TEXT("name_taken"));
		// Somebody still remembers the words of another dialogue with this name.
		if (const auto* Rows = Obj(*Obj(*C.Root, TEXT("dialogue")), TEXT("catalog")))
			for (const auto& Pair : Rows->Values) if (FString(*Pair.Key).StartsWith(N.To + TEXT("/"), ESearchCase::CaseSensitive)) return C.Fail(TEXT("name_taken"));
		if (const auto* Sessions = Obj(*Obj(*C.Root, TEXT("dialogue")), TEXT("sessions")))
			for (const auto& Pair : Sessions->Values) if (Str(*Pair.Value->AsObject(), TEXT("phase")) == TEXT("moving")) return C.Fail(TEXT("dialogue_busy"));

		// The dialogue itself and those that call it. A version keeps its number, for the story is the same.
		int64 Count = FollowRows(C, TEXT("catalog"), [&](FJsonObject& Row) { return FollowFields(Row, N); });
		auto& Catalog = Ensure(C.State(TEXT("dialogue")), TEXT("catalog"));
		for (const FString& Key : World::SortedKeys(Catalog))
		{
			FString Name = Key;
			if (!N.Follow(Name)) continue;
			const auto Row = Catalog.TryGetField(Key);
			Catalog.RemoveField(Key);
			Catalog.SetField(Name, Row);
		}
		for (const TCHAR* Family : {TEXT("sessions"), TEXT("finished")}) Count += FollowRows(C, Family, [&](FJsonObject& Row) { return FollowTalk(Row, N); });
		for (const TCHAR* Family : {TEXT("heard"), TEXT("shuffle")}) Count += FollowRows(C, Family, [&](FJsonObject& Row) { return FollowNames(Row, N); });
		for (const TCHAR* Family : {TEXT("queue"), TEXT("history")}) Count += FollowRows(C, Family, [&](FJsonObject& Row) { return FollowFields(Row, N); });
		// The names that its nodes had in earlier versions.
		if (Obj(*Obj(*C.Root, TEXT("dialogue")), TEXT("memory_aliases")))
		{
			auto& Aliases = Ensure(C.State(TEXT("dialogue")), TEXT("memory_aliases"));
			for (const FString& Key : World::SortedKeys(Aliases))
			{
				FString Name = Key, Leads = Str(Aliases, Key);
				if (!N.Follow(Name, true) && !Leads.StartsWith(N.From + TEXT("/"), ESearchCase::CaseSensitive)) continue;
				N.Follow(Leads, true);
				Aliases.RemoveField(Key);
				Aliases.SetStringField(Name, Leads);
			}
		}

		FJsonObject Others;
		Others.SetStringField(TEXT("kind"), TEXT("dialogue"));
		Others.SetStringField(TEXT("from"), N.From);
		Others.SetStringField(TEXT("to"), N.To);
		if (!C.Run(TEXT("rule_rename"), Others)) return false;
		Count += Int(*C.Output, TEXT("count"));
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"), Count);
		return true;
	}
}

void RegisterESGDialogueRename()
{
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_rename"), &ESG::Dialogue::RenameDialogue, TEXT("host dialogue:id to:id > count:int"));
}
