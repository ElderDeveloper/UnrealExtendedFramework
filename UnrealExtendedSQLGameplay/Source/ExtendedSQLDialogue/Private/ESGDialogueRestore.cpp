// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGValidation.h"

namespace ESG::Dialogue
{
	FString MemoryKey(const FJsonObject& State, const FString& Key)
	{
		const auto* Aliases = Obj(State, TEXT("memory_aliases"));
		return Aliases ? Str(*Aliases, Key, Key) : Key;
	}

	// A rename is injective even for keys omitted from the mapping. Restrict targets
	// to fresh IDs so an old save cannot silently merge two visits or hearing caps.
	struct FRenames
	{
		TSet<FString> Known;
		TMap<FString, FString> Targets;

		bool Read(const FJsonObject& A, const TCHAR* Field)
		{
			Known.Remove(FString());
			if (!A.HasField(Field)) return true;
			const auto* Map = Obj(A, Field);
			if (!Map || Map->Values.Num() > 512) return false;
			TSet<FString> Used;
			for (const auto& P : Map->Values)
			{
				const FString Dest = Str(*Map, P.Key);
				if (!Known.Contains(P.Key) || !Id(Dest) || Known.Contains(Dest) || Used.Contains(Dest)) return false;
				Used.Add(Dest);
				Targets.Add(P.Key, Dest);
			}
			return true;
		}
		void Field(FJsonObject& O, const TCHAR* Key) const
		{
			if (const auto* New = Targets.Find(Str(O, Key))) O.SetStringField(Key, *New);
		}
		void Names(FJsonObject& O, const TCHAR* Key) const
		{
			if (!Obj(O, Key)) return;
			auto& Map = Ensure(O, Key);
			for (const auto& P : Targets)
			{
				auto Value = Map.TryGetField(P.Key);
				if (!Value) continue;
				Map.RemoveField(P.Key);
				Map.SetField(P.Value, Value);
			}
		}
		void List(FJsonObject& O, const FString& Key) const
		{
			if (!O.HasTypedField<EJson::Array>(Key)) return;
			auto Items = Arr(O, Key);
			for (auto& V : Items)
				if (const auto* New = Targets.Find(V->AsString())) V = MakeShared<FJsonValueString>(*New);
			O.SetArrayField(Key, Items);
		}
	};

	bool RenamePinned(FJsonObject& S, const FJsonObject& A, FJsonObject& State)
	{
		FRenames Nodes, Texts, Speakers, Memories;
		auto& Graph = Ensure(S, TEXT("nodes"));
		auto Inspect = [&](const FJsonObject& N)
		{
			Texts.Known.Add(Str(N, TEXT("text")));
			Texts.Known.Add(Str(N, TEXT("button")));
			Speakers.Known.Add(Str(N, TEXT("speaker")));
			Memories.Known.Add(Str(N, TEXT("memory")));
			for (const auto& V : Arr(N, TEXT("variants"))) Texts.Known.Add(V->AsString());
		};
		for (auto& P : Graph.Values)
		{
			if (P.Value->Type != EJson::Object) return false;
			Nodes.Known.Add(P.Key);
			const auto& N = *P.Value->AsObject();
			Inspect(N);
			if (const auto* Roles = Obj(N, TEXT("by_role")))
				for (const auto& Role : Roles->Values)
				{
					if (Role.Value->Type != EJson::Object) return false;
					Inspect(*Role.Value->AsObject());
				}
		}
		if (const auto* Catalog = Obj(S, TEXT("texts")))
			for (const auto& P : Catalog->Values) Texts.Known.Add(P.Key);
		if (!Nodes.Read(A, TEXT("node_map")) || !Texts.Read(A, TEXT("text_map")) ||
			!Speakers.Read(A, TEXT("speaker_map")) || !Memories.Read(A, TEXT("memory_map"))) return false;
		// Keep the historical counters in place. Earlier saves, ambient cues and
		// other pinned sessions may still refer to them through their old names.
		auto& Aliases = Ensure(State, TEXT("memory_aliases"));
		for (const auto* Map : {&Memories, &Texts})
			for (const auto& Pair : Map->Targets)
			{
				const auto Canonical = MemoryKey(State, Pair.Key);
				if (Aliases.HasField(Pair.Value))
				{
					if (MemoryKey(State, Pair.Value) != Canonical) return false;
					continue;
				}
				if (const auto* Heard = Obj(State, TEXT("heard")))
					for (const auto& Player : Heard->Values)
						if (Player.Value->AsObject()->HasField(Pair.Value)) return false;
				if (Pair.Value == Canonical) return false;
				Aliases.SetStringField(Pair.Value, Canonical);
			}
		auto Speech = [&](FJsonObject& N)
		{
			Texts.Field(N, TEXT("text"));
			Speakers.Field(N, TEXT("speaker"));
		};
		for (const auto& P : Graph.Values)
		{
			auto& N = *P.Value->AsObject();
			for (const TCHAR* Key : {TEXT("next"), TEXT("entry"), TEXT("yes"), TEXT("no"), TEXT("late"), TEXT("interrupt"),
				TEXT("refused"), TEXT("empty")}) Nodes.Field(N, Key);
			Nodes.List(N, TEXT("options"));
			for (const TCHAR* Key : {TEXT("tests"), TEXT("interrupts")})
				for (const auto& Route : Arr(N, Key)) Nodes.Field(*Route->AsObject(), TEXT("to"));
			Speech(N);
			Memories.Field(N, TEXT("memory"));
			Texts.Field(N, TEXT("button"));
			Texts.List(N, TEXT("variants"));
			if (const auto* Roles = Obj(N, TEXT("by_role")))
				for (const auto& Role : Roles->Values) Speech(*Role.Value->AsObject());
		}
		for (const TCHAR* Key : {TEXT("entry"), TEXT("node"), TEXT("proposal")}) Nodes.Field(S, Key);
		for (const TCHAR* Key : {TEXT("nodes"), TEXT("visits"), TEXT("decks"), TEXT("previous")}) Nodes.Names(S, Key);
		if (const auto* Previous = Obj(S, TEXT("previous")))
		{
			TArray<FString> Keys;
			Previous->Values.GetKeys(Keys);
			for (const auto& K : Keys) Texts.Field(Ensure(S, TEXT("previous")), *K);
		}
		if (const auto* Decks = Obj(S, TEXT("decks")))
		{
			TArray<FString> Keys;
			Decks->Values.GetKeys(Keys);
			for (const auto& K : Keys) Texts.List(Ensure(S, TEXT("decks")), K);
		}
		if (const auto* Rolls = Obj(S, TEXT("rolls")))
			for (const auto& P : Rolls->Values) Nodes.Field(*P.Value->AsObject(), TEXT("subject"));
		Texts.Names(S, TEXT("texts"));
		Texts.Field(S, TEXT("text"));
		auto Frames = Arr(S, TEXT("frames"));
		if (Frames.Num() > 8) return false;
		for (auto& Frame : Frames)
		{
			FString Next;
			if (Frame->Type == EJson::String)
			{
				Next = Frame->AsString();
				if (const auto* New = Nodes.Targets.Find(Next)) Next = *New;
				Frame = MakeShared<FJsonValueString>(Next);
			}
			else if (Frame->Type == EJson::Object)
			{
				auto& Call = *Frame->AsObject();
				Nodes.Field(Call, TEXT("call"));
				Nodes.Field(Call, TEXT("next"));
				Next = Str(Call, TEXT("next"));
				if (!Obj(Call, TEXT("locals"))) return false;
			}
			const auto* Target = Obj(Graph, Next);
			if (!Target || Str(*Target, TEXT("type")) == TEXT("option")) return false;
		}
		S.SetArrayField(TEXT("frames"), Frames);
		for (const auto& P : Ensure(S, TEXT("members")).Values)
		{
			auto& Member = *P.Value->AsObject();
			Nodes.Field(Member, TEXT("vote"));
			Nodes.List(Member, TEXT("edges"));
			if (Obj(Member, TEXT("speech"))) Speech(Ensure(Member, TEXT("speech")));
		}
		// Closed and detached listeners still own their original delivery archives.
		const FString Prefix = Str(S, TEXT("session")) + TEXT("|");
		if (const auto* History = Obj(State, TEXT("announcements")))
			for (const auto& P : History->Values)
				for (const auto& Q : P.Value->AsObject()->Values)
					if (Q.Key.StartsWith(Prefix)) Speech(*Q.Value->AsObject());
		return Obj(Graph, Str(S, TEXT("node"))) && PrepareGraph(Graph);
	}
}
