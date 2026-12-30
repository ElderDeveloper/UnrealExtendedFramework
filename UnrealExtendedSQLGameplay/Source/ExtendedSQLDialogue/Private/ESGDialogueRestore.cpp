// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueFlow.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGRetention.h"
#include "ESGValidation.h"
#include "ESGWorld.h"

namespace ESG::Dialogue
{
	FString MemoryKey(const FJsonObject& State, const FString& Key)
	{
		const auto* Aliases = Obj(State, TEXT("memory_aliases"));
		return Aliases ? Str(*Aliases, Key, Key) : Key;
	}

	void JoinEntry(FJsonObject& Map, const FString& From, const FString& To)
	{
		const auto Held = Map.TryGetField(From);
		Map.RemoveField(From);
		if (Held->Type != EJson::Object || !Obj(Map, To)) return Map.SetField(To, Held);
		auto& Mine = Ensure(Map, To);
		for (const auto& Part : Held->AsObject()->Values)
			if (Part.Value->Type == EJson::Number) Mine.SetNumberField(FString(*Part.Key), FMath::Max(Int(Mine, FString(*Part.Key)), Int(*Held->AsObject(), FString(*Part.Key))));
	}

	void MoveMemory(FESGContext& C, const FString& Dialogue, const FString& Old, const FString& New)
	{
		const auto* Before = Obj(*C.Root, TEXT("dialogue"));
		const FString Name = Dialogue + TEXT("/") + Old, To = Dialogue + TEXT("/") + New, From = Before ? MemoryKey(*Before, Name) : Name;
		if (From.Equals(To, ESearchCase::CaseSensitive)) return;
		auto& State = C.State(TEXT("dialogue"));
		for (const TCHAR* Family : {TEXT("heard"), TEXT("shuffle")})
		{
			TArray<FString> Holders;
			if (const auto* Rows = Obj(State, Family))
				for (const auto& Pair : Rows->Values) if (const auto* Row = World::AsRow(Pair.Value); Row && Row->HasField(From)) Holders.Add(FString(*Pair.Key));
			for (const FString& Holder : Holders) JoinEntry(Ensure(Ensure(State, Family), Holder), From, To);
		}
		// Open talks of an earlier version and questions of other features still use the old name.
		auto& Aliases = Ensure(State, TEXT("memory_aliases"));
		for (auto& Pair : Aliases.Values) if (Pair.Value->AsString().Equals(From, ESearchCase::CaseSensitive)) Pair.Value = MakeShared<FJsonValueString>(To);
		Aliases.RemoveField(To);
		Aliases.SetStringField(From, To);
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
				const FString Dest = Str(*Map, FString(*P.Key));
				if (!Known.Contains(FString(*P.Key)) || !Id(Dest) || Known.Contains(Dest) || Used.Contains(Dest)) return false;
				Used.Add(Dest);
				Targets.Add(FString(*P.Key), Dest);
			}
			return true;
		}
		void Field(FJsonObject& O, const TCHAR* Key) const
		{
			if (const auto* New = Targets.Find(Str(O, Key))) O.SetStringField(Key, *New);
		}
		/** Place is what stands before the names in this map, such as the dialogue of a node. */
		void Names(FJsonObject& O, const TCHAR* Key, const FString& Place = FString()) const
		{
			if (!Obj(O, Key)) return;
			auto& Map = Ensure(O, Key);
			for (const auto& P : Targets)
			{
				auto Value = Map.TryGetField(Place + P.Key);
				if (!Value) continue;
				Map.RemoveField(Place + P.Key);
				Map.SetField(Place + P.Value, Value);
			}
		}
		void List(FJsonObject& O, const FString& Key) const
		{
			if (!O.HasTypedField<EJson::Array>(Key)) return;
			auto Items = Arr(O, Key);
			for (auto& V : Items)
				if (V->Type == EJson::Object) Field(*V->AsObject(), TEXT("text"));
				else if (const auto* New = Targets.Find(V->AsString())) V = MakeShared<FJsonValueString>(*New);
			O.SetArrayField(Key, Items);
		}
	};

	/** Give the IDs of an open talk their new names, down to the saved return addresses. A talk with its own graph
	 * keeps that graph under new names. A talk of a published dialogue moves to the published version that uses them. */
	bool RenamePinned(FTalk& T, const FJsonObject& A)
	{
		auto& State = T.C.State(TEXT("dialogue"));
		auto& S = T.Row();
		const bool bInline = !S.HasField(TEXT("dialogue"));
		const FString Dialogue = Str(S, TEXT("dialogue"));
		const auto Copy = bInline ? MakeShared<FJsonObject>() : Clone(T.Nodes());
		auto& Graph = bInline ? Ensure(S, TEXT("nodes")) : *Copy;
		FRenames Nodes, Texts, Speakers, Memories;
		auto Inspected = [&](const FJsonObject& N)
		{
			for (const TCHAR* Field : {TEXT("text"), TEXT("button"), TEXT("fallback"), TEXT("says"), TEXT("locked")}) Texts.Known.Add(Str(N, Field));
			Speakers.Known.Add(Str(N, TEXT("speaker")));
			Memories.Known.Add(Str(N, TEXT("memory")));
			for (const auto& V : Arr(N, TEXT("variants"))) Texts.Known.Add(V->Type == EJson::Object ? Str(*V->AsObject(), TEXT("text")) : V->AsString());
		};
		for (auto& P : Graph.Values)
		{
			if (P.Value->Type != EJson::Object) return false;
			Nodes.Known.Add(FString(*P.Key));
			const auto& N = *P.Value->AsObject();
			Inspected(N);
			if (const auto* Roles = Obj(N, TEXT("by_role")))
				for (const auto& Role : Roles->Values)
				{
					if (Role.Value->Type != EJson::Object) return false;
					Inspected(*Role.Value->AsObject());
				}
		}
		if (const auto* Catalog = GraphPart(*T.C.Root, S, S, TEXT("texts")))
			for (const auto& P : Catalog->Values) Texts.Known.Add(FString(*P.Key));
		if (!Nodes.Read(A, TEXT("node_map")) || !Texts.Read(A, TEXT("text_map")) ||
			!Speakers.Read(A, TEXT("speaker_map")) || !Memories.Read(A, TEXT("memory_map"))) return false;
		// Keep the historical counters in place. Earlier saves, ambient cues and
		// other pinned sessions may still refer to them through their old names.
		for (const auto* Map : {&Memories, &Texts})
			for (const auto& Pair : Map->Targets)
			{
				auto& Aliases = Ensure(State, TEXT("memory_aliases"));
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
		// What was heard from a published dialogue keeps the words of its version, and with them the old name of the text.
		const auto* Said = bInline ? nullptr : GraphPart(*T.C.Root, S, S, TEXT("texts"));
		const auto Kept = Said ? Clone(*Said) : MakeShared<FJsonObject>();
		auto Heard = [&](FJsonObject& Line)
		{
			if (!Kept->HasField(Str(Line, TEXT("text")))) Texts.Field(Line, TEXT("text"));
			Speakers.Field(Line, TEXT("speaker"));
		};
		if (bInline)
			for (const auto& P : Graph.Values)
			{
				auto& N = *P.Value->AsObject();
				for (const TCHAR* Key : {TEXT("next"), TEXT("entry"), TEXT("yes"), TEXT("no"), TEXT("late"), TEXT("interrupt"),
					TEXT("refused"), TEXT("empty"), TEXT("declined")}) Nodes.Field(N, Key);
				Nodes.List(N, TEXT("options"));
				for (const TCHAR* Key : {TEXT("tests"), TEXT("interrupts")})
					for (const auto& Way : Arr(N, Key)) Nodes.Field(*Way->AsObject(), TEXT("to"));
				Speech(N);
				Memories.Field(N, TEXT("memory"));
				for (const TCHAR* Key : {TEXT("button"), TEXT("fallback"), TEXT("says"), TEXT("locked")}) Texts.Field(N, Key);
				Texts.List(N, TEXT("variants"));
				if (const auto* Roles = Obj(N, TEXT("by_role")))
					for (const auto& Role : Roles->Values) Speech(*Role.Value->AsObject());
			}
		for (const TCHAR* Key : {TEXT("entry"), TEXT("node"), TEXT("proposal")}) Nodes.Field(S, Key);
		if (bInline) Nodes.Names(S, TEXT("nodes"));
		// A called scene writes its nodes down together with its own name, and a count always has the name of a published one.
		for (const TCHAR* Key : {TEXT("visits"), TEXT("decks"), TEXT("previous")}) Nodes.Names(S, Key, NodeKey(S, FString()));
		Nodes.Names(S, TEXT("terms"));
		if (Obj(S, TEXT("counts")))
			for (const TCHAR* Event : MemoryEvents) Nodes.Names(Ensure(S, TEXT("counts")), Event, bInline ? FString() : Dialogue + TEXT("/"));
		if (!bInline) for (const auto& Pair : Nodes.Targets) MoveMemory(T.C, Dialogue, Pair.Key, Pair.Value);
		if (const auto* Previous = Obj(S, TEXT("previous")))
		{
			TArray<FString> Keys;
			ESG::JsonKeys(Previous->Values, Keys);
			for (const auto& K : Keys) Texts.Field(Ensure(S, TEXT("previous")), *K);
		}
		if (const auto* Decks = Obj(S, TEXT("decks")))
		{
			TArray<FString> Keys;
			ESG::JsonKeys(Decks->Values, Keys);
			for (const auto& K : Keys) Texts.List(Ensure(S, TEXT("decks")), K);
		}
		if (const auto* Rolls = Obj(S, TEXT("rolls")))
			for (const auto& P : Rolls->Values) if (Str(*P.Value->AsObject(), TEXT("dialogue")) == Dialogue) Nodes.Field(*P.Value->AsObject(), TEXT("subject"));
		if (bInline) Texts.Names(S, TEXT("texts"));
		Texts.Field(S, TEXT("text"));
		if (Obj(S, TEXT("said"))) Heard(Ensure(S, TEXT("said")));
		S.RemoveField(TEXT("skipped"));
		auto Frames = Arr(S, TEXT("frames"));
		if (Frames.Num() > MaxFrames) return false;
		for (auto& Frame : Frames)
		{
			if (Frame->Type == EJson::String)
			{
				const FString Next = Frame->AsString();
				if (const auto* New = Nodes.Targets.Find(Next)) Frame = MakeShared<FJsonValueString>(*New);
			}
			else if (Frame->Type == EJson::Object && Str(*Frame->AsObject(), TEXT("dialogue")) == Dialogue)
			{
				auto& Call = *Frame->AsObject();
				Nodes.Field(Call, TEXT("call"));
				Nodes.Field(Call, TEXT("next"));
				if (!bInline) Call.SetNumberField(TEXT("version"), Int(A, TEXT("graph_version")));
				if (!Obj(Call, TEXT("locals"))) return false;
			}
		}
		S.SetArrayField(TEXT("frames"), Frames);
		for (const FString& Player : Roster(S))
		{
			auto& Member = Ensure(Ensure(S, TEXT("members")), Player);
			Nodes.Field(Member, TEXT("vote"));
			Nodes.List(Member, TEXT("edges"));
			for (const TCHAR* Key : {TEXT("locked"), TEXT("buttons")}) Nodes.Names(Member, Key);
			if (Obj(Member, TEXT("speech"))) Speech(Ensure(Member, TEXT("speech")));
		}
		// Closed and detached listeners still own their original delivery archives.
		const FString Suffix = TEXT("/") + T.Key, Prefix = T.Key + TEXT("|");
		TArray<FString> Rows;
		if (const auto* History = Obj(State, TEXT("history")))
			for (const auto& P : History->Values) if (FString(*P.Key).EndsWith(Suffix, ESearchCase::CaseSensitive)) Rows.Add(FString(*P.Key));
		for (const FString& Row : Rows)
		{
			auto& Lines = Ensure(Ensure(Ensure(State, TEXT("history")), Row), TEXT("lines"));
			for (const FString& Line : World::SortedKeys(Lines)) Heard(Ensure(Lines, Line));
		}
		if (Obj(State, TEXT("announcements")))
		{
			auto& History = Ensure(State, TEXT("announcements"));
			for (const auto& P : History.Values)
			{
				TArray<FString> Own;
				for (const auto& Q : P.Value->AsObject()->Values)
					if (FString(*Q.Key).StartsWith(Prefix)) Own.Add(FString(*Q.Key));
				for (const FString& Key : Own) Speech(Ensure(Ensure(History, FString(*P.Key)), Key));
			}
		}
		if (bInline)
		{
			if (S.HasField(TEXT("node")) && !Obj(Graph, Str(S, TEXT("node")))) return false;
			PrepareGraph(Graph);
			S.SetNumberField(TEXT("graph_version"), Int(A, TEXT("graph_version")));
		}
		else S.SetNumberField(TEXT("version"), Int(A, TEXT("graph_version")));
		return true;
	}

	/** True for a talk that was held on the way to its first line. It has no position yet, and begins again. */
	static bool Unbegun(const FJsonObject& S) { return Str(S, TEXT("phase")) == TEXT("moving") || (Str(S, TEXT("phase")) == TEXT("suspended") && Str(S, TEXT("held")) == TEXT("moving")); }

	/** Why a saved talk cannot go on with what is installed now. Empty when it can. */
	static FString Unready(const FESGContext& C, const FJsonObject& S, bool bAttested)
	{
		if (!ProviderAvailable(S) || (!bAttested && S.HasField(TEXT("provider")) && !S.HasField(TEXT("generator_contract")))) return TEXT("missing_provider");
		if (S.HasField(TEXT("dialogue")) && !GraphPart(*C.Root, S, S, TEXT("nodes"))) return TEXT("missing_dialogue");
		const auto* Inline = Obj(S, TEXT("nodes"));
		if (Inline && !Inspect(C, S, Str(S, TEXT("entry"), TEXT("start")), true).IsEmpty()) return TEXT("invalid_frame");
		return Unbegun(S) || CompatibleFrames(*C.Root, S, Inline) ? FString() : FString(TEXT("invalid_frame"));
	}

	/** A held talk gave its members free. Those who speak elsewhere now only listen here. A payment on its way stays with
	 * the one who made the deal. */
	static bool Reseat(FTalk& T)
	{
		auto& C = T.C;
		for (const FString& Player : Roster(T.Row()))
		{
			const bool bLeads = Str(T.Row(), TEXT("leader")) == Player;
			auto& Seat = Ensure(Ensure(T.Row(), TEXT("members")), Player);
			if (Bool(Seat, TEXT("observer")) || (bLeads && Str(T.Row(), TEXT("phase")) == TEXT("reconciling")) || SpeaksIn(C, Player, T.Key).IsEmpty()) continue;
			Seat.SetBoolField(TEXT("observer"), true);
			if (!bLeads) continue;
			const FString Next = Heir(T.Row());
			if (Next.IsEmpty()) return C.Fail(TEXT("already_speaking"));
			SetLeader(T, Next);
		}
		return true;
	}

	static bool Wake(FTalk& T)
	{
		auto& S = T.Row();
		S.SetStringField(TEXT("phase"), Str(S, TEXT("held")));
		for (const TCHAR* Field : {TEXT("held"), TEXT("held_reason"), TEXT("fault"), TEXT("stepped_away"), TEXT("retry"), TEXT("begins_at")}) S.RemoveField(Field);
		if (!Reseat(T)) return false;
		// The access of a buyer was taken away while the payment was on its way. By now it is decided.
		const FString Leader = Str(T.Row(), TEXT("leader"));
		if (IsRevoked(T.Row(), Leader) && Str(T.Row(), TEXT("phase")) != TEXT("reconciling")) return Depart(T, Leader, TEXT("revoked"));
		return MindSpeakers(T);
	}

	bool Awake(FTalk& T, bool bRest)
	{
		if (!bRest) return Wake(T);
		FString Refusal;
		if (T.C.Attempt([&] { return Wake(T); }, Refusal)) return true;
		if (T.bBroken || Refusal != TEXT("already_speaking")) return T.C.Fail(Refusal);
		// Everybody speaks elsewhere by now. The talk waits for its leader.
		auto& S = T.Row();
		S.SetStringField(TEXT("held_reason"), TEXT("away"));
		S.SetField(TEXT("stepped_away"), S.TryGetField(TEXT("leader")));
		return true;
	}

	// Reopening never walks back through a paid step. Only a host may attest to a generator,
	// remap a saved definition or revoke a participant after their access changes.
	static bool Recover(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("dialogue_authority"));
		const FString Key = Str(A, TEXT("session"));
		const auto* Found = FindTalk(*C.Root, Key);
		if (!Found) return C.Fail(TEXT("missing_session"));
		const FString Phase = Str(*Found, TEXT("phase"));
		const bool Revoke = C.Operation == TEXT("dialogue_revoke");
		if (Phase == TEXT("moving") || (!Revoke && Phase == TEXT("closed"))) return C.Fail(TEXT("session_closed"));
		if (Int(A, TEXT("step"), -1) != Int(*Found, TEXT("step")) || Int(A, TEXT("service_revision"), -1) != Int(*Found, TEXT("service_revision"))) return C.Fail(TEXT("stale_offer"));
		const FString Prior = Phase == TEXT("suspended") ? Str(*Found, TEXT("held")) : Phase;
		FTalk T(C, Key);
		if (Revoke)
		{
			const FString Player = Str(A, TEXT("player"));
			const auto* Members = Obj(*Found, TEXT("members"));
			const auto* Member = Members ? Obj(*Members, Player) : nullptr;
			if (!Member || IsRevoked(*Found, Player) || Str(A, TEXT("membership")) != Str(*Member, TEXT("membership"))) return C.Fail(TEXT("not_member"));
			const bool bPays = Prior == TEXT("reconciling") && (Str(*Found, TEXT("leader")) == Player || BuyerOf(*Found) == Player);
			const auto* Open = Obj(*Obj(*C.Root, TEXT("dialogue")), TEXT("sessions"));
			auto& Row = Ensure(Ensure(C.State(TEXT("dialogue")), Open && Open->HasField(Key) ? TEXT("sessions") : TEXT("finished")), Key);
			Ensure(Row, TEXT("revoked")).SetBoolField(Player, true);
			if (Phase == TEXT("closed")) return true;
			if (bPays)
			{
				// The payment on its way is decided first. Then the player is out, and the talk goes on for the others.
				C.Output->SetBoolField(TEXT("reconcile"), true);
				return true;
			}
			return Play(T, [&] { return Depart(T, Player, TEXT("revoked")); });
		}
		// A talk that ends with its evening is over once another process has opened the world.
		const FString Host = Opening::Host(C);
		if (Found->HasField(TEXT("close_after")) || (Str(*Found, TEXT("after_load")) == TEXT("end") && (Host.IsEmpty() || Str(*Found, TEXT("host")) != Host)))
		{
			const FString Outcome = Str(*Found, TEXT("close_after"), TEXT("after_load"));
			if (Prior == TEXT("reconciling"))
			{
				auto& S = T.Row();
				S.SetStringField(TEXT("phase"), Prior);
				S.SetStringField(TEXT("close_after"), Outcome);
				C.Output->SetBoolField(TEXT("reconcile"), true);
				return true;
			}
			return Play(T, [&] { return Close(T, Outcome); });
		}
		if (!OptionalFields(A, EJson::Boolean, {TEXT("compatible")})) return C.Fail(TEXT("invalid_migration"));
		const bool bAttest = A.HasField(TEXT("provider")) || A.HasField(TEXT("provider_version"));
		const bool bAttested = bAttest && Str(A, TEXT("provider")) == Str(*Found, TEXT("provider")) && Int(A, TEXT("provider_version")) == Int(*Found, TEXT("provider_version"));
		FString Reason = Unready(C, *Found, bAttested);
		if (Reason.IsEmpty() && bAttest && Found->HasField(TEXT("provider")) && !bAttested) Reason = TEXT("missing_provider");
		if (Reason.IsEmpty() && !Bool(A, TEXT("compatible"), true)) Reason = TEXT("incompatible_graph");
		if (!Reason.IsEmpty())
		{
			auto& S = T.Row();
			S.SetStringField(TEXT("held"), Prior);
			S.SetStringField(TEXT("held_reason"), Reason);
			S.SetStringField(TEXT("phase"), TEXT("suspended"));
			C.Output->SetStringField(TEXT("phase"), TEXT("suspended"));
			C.Output->SetStringField(TEXT("reason"), Reason);
			return true;
		}
		const bool bDefined = Found->HasField(TEXT("dialogue"));
		const int64 Version = Int(*Found, bDefined ? TEXT("version") : TEXT("graph_version"), 1), New = Int(A, TEXT("graph_version"), Version);
		const bool bMaps = A.HasField(TEXT("node_map")) || A.HasField(TEXT("text_map")) || A.HasField(TEXT("speaker_map")) || A.HasField(TEXT("memory_map"));
		// A published dialogue can move to a newer version without any rename.
		const bool Migrate = bMaps || (bDefined && New != Version);
		if (!OptionalIntegers(A, {TEXT("graph_version")}, 1, MAX_int32) || (!Migrate && New != Version)) return C.Fail(TEXT("invalid_migration"));
		if (Migrate)
		{
			const FString Dialogue = Str(*Found, TEXT("dialogue"));
			const auto* Target = bDefined ? Definition(*C.Root, Dialogue, New) : nullptr;
			if (New <= Version || Prior == TEXT("reconciling") || (bDefined && (!Target || Int(*Target, TEXT("version")) != New)) || !RenamePinned(T, A)) return C.Fail(TEXT("invalid_migration"));
			const auto& S = T.Row();
			const auto* Inline = Obj(S, TEXT("nodes"));
			if ((!Unbegun(S) && !CompatibleFrames(*C.Root, S, Inline)) || (Inline && !Inspect(C, S, Str(S, TEXT("entry"), TEXT("start")), true).IsEmpty())) return C.Fail(TEXT("invalid_migration"));
			if (bDefined) ForgetVersions(C);
		}
		if (!Play(T, [&]
		{
			if (Phase == TEXT("suspended") && !Awake(T, false)) return false;
			auto& S = T.Row();
			S.SetStringField(TEXT("opened"), Opening::Session(C));
			S.SetStringField(TEXT("host"), Host);
			if (Migrate)
			{
				// New names need a new offer. The answers themselves are the same, so ballots stay.
				S.SetNumberField(TEXT("offer"), Int(S, TEXT("offer")) + 1);
				for (const FString& Player : Roster(S)) Ensure(Ensure(S, TEXT("members")), Player).SetNumberField(TEXT("offer"), Int(S, TEXT("offer")));
			}
			const FString Here = Str(S, TEXT("phase"));
			if (Here == TEXT("moving")) return Turn(T, Str(S, TEXT("entry")), FString());
			if (Here != TEXT("waiting")) return true;
			if (Migrate) RefreshText(T);
			return Publish(T, false);
		})) return false;
		// A talk that began again may be over already.
		const auto& Now = *FindTalk(*C.Root, Key);
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("phase"), Str(Now, TEXT("phase")));
		C.Output->SetNumberField(TEXT("offer"), Int(Now, TEXT("offer")));
		C.Output->SetNumberField(TEXT("graph_version"), Int(Now, bDefined ? TEXT("version") : TEXT("graph_version"), 1));
		if (Str(Now, TEXT("phase")) == TEXT("suspended")) C.Output->SetStringField(TEXT("reason"), Str(Now, TEXT("held_reason")));
		return true;
	}

	static bool Resumes(const FString& Reason) { return Reason == TEXT("missing_provider") || Reason == TEXT("missing_dialogue") || Reason == TEXT("invalid_frame"); }

	bool OpenTalk(FTalk& T)
	{
		auto& C = T.C;
		auto& S = T.Row();
		const FString Phase = Str(S, TEXT("phase")), Prior = Phase == TEXT("suspended") ? Str(S, TEXT("held")) : Phase;
		if (Phase == TEXT("closed")) return true;
		// Other definitions can be installed while everybody is still here. Only a new host ends what belongs to one evening.
		if ((Str(S, TEXT("after_load")) == TEXT("end") && Opening::IsNewHost(C)) || S.HasField(TEXT("close_after")))
		{
			const FString Outcome = Str(S, TEXT("close_after"), TEXT("after_load"));
			if (Prior != TEXT("reconciling")) return Close(T, Outcome);
			// A payment on its way belongs to its service. The talk ends as soon as the result is known.
			S.SetStringField(TEXT("phase"), Prior);
			S.SetStringField(TEXT("close_after"), Outcome);
			return true;
		}
		const FString Reason = Unready(C, S, false);
		if (!Reason.IsEmpty())
		{
			if (Phase == TEXT("suspended") && !Resumes(Str(S, TEXT("held_reason")))) return true;
			if (Phase != TEXT("suspended")) Suspend(T, Reason);
			T.Row().SetStringField(TEXT("held_reason"), Reason);
			Opening::Report(C, TEXT("dialogue/sessions/") + T.Key, Reason);
			return true;
		}
		// What was missing the last time is back.
		if (Phase == TEXT("suspended") && Resumes(Str(S, TEXT("held_reason"))) && !Awake(T, false)) return false;
		const FString Here = Str(T.Row(), TEXT("phase"));
		if (Here == TEXT("moving")) return Turn(T, Str(T.Row(), TEXT("entry")), FString());
		return Here != TEXT("waiting") || Publish(T, false);
	}

	static void OpenAll(FESGContext& C, int64& Budget, bool& bMore)
	{
		const FString Session = Opening::Session(C);
		auto Family = [&](const TCHAR* Name) -> const FJsonObject*
		{
			const auto* State = Obj(*C.Root, TEXT("dialogue"));
			return State ? Obj(*State, Name) : nullptr;
		};
		// Loose lines were meant for the moment in which they were said.
		if (const auto* Queue = Family(TEXT("queue")); Queue && Queue->Values.Num() && Opening::IsNewHost(C)) C.State(TEXT("dialogue")).RemoveField(TEXT("queue"));
		if (const auto* Old = Family(TEXT("announcements")))
			for (const FString& Player : World::SortedKeys(*Old))
			{
				if (Budget <= 0) { bMore = true; return; }
				--Budget;
				FString Refusal;
				if (!C.Attempt([&] { ConvertLines(C, Player, false); return C.Error.IsEmpty(); }, Refusal)) Opening::Report(C, TEXT("dialogue/announcements/") + Player, Refusal);
			}
		if (const auto* Sessions = Family(TEXT("sessions")))
			for (const FString& Key : World::SortedKeys(*Sessions))
			{
				const auto* Rows = Family(TEXT("sessions"));
				const auto* S = Rows ? Obj(*Rows, Key) : nullptr;
				if (!S || (Str(*S, TEXT("opened")) == Session && Str(*S, TEXT("phase")) != TEXT("closed"))) continue;
				if (Budget <= 0) { bMore = true; return; }
				--Budget;
				FTalk T(C, Key);
				T.bAlone = Str(*S, TEXT("own_page")) == Session;
				FString Refusal;
				if (C.Attempt([&]
				{
					if (!Play(T, [&] { return OpenTalk(T); })) return false;
					// It may be over by now. A talk that could not begin again either is held as before.
					const auto* Left = Family(TEXT("sessions"));
					if (!Left || !Left->HasField(Key)) return true;
					auto& Row = T.Row();
					Row.RemoveField(TEXT("own_page"));
					Row.SetStringField(TEXT("opened"), Session);
					Row.SetStringField(TEXT("host"), Opening::Host(C));
					if (T.bBroken) Opening::Report(C, TEXT("dialogue/sessions/") + Key, Str(Row, TEXT("held_reason")));
					return true;
				}, Refusal)) continue;
				auto& Row = T.Row();
				if (!T.bAlone && IsNotNow(Refusal, false))
				{
					// The page is full, which says nothing about this talk. It comes first on the next one.
					Row.SetStringField(TEXT("own_page"), Session);
					Budget = 0;
					bMore = true;
					return;
				}
				Row.RemoveField(TEXT("own_page"));
				Row.SetStringField(TEXT("opened"), Session);
				// Its way leads through effects, and others are due before them. Nobody settles those while the world opens, so
				// the alarm takes the talk up right behind them.
				if (IsNotNow(Refusal, true)) Row.SetNumberField(TEXT("begins_at"), C.Now);
				// It stays as it is. The host finds it in the report and decides.
				else Opening::Report(C, TEXT("dialogue/sessions/") + Key, Refusal);
			}
	}

	static void PruneTalks(FESGContext& C, int64 Before, Retention::FBudget& Budget)
	{
		const FString Feature(TEXT("dialogue"));
		Retention::Drop(C, Feature, TEXT("finished"), Budget, [&](const FString&, const FJsonObject& Row) { return Retention::Ended(Row, Before); });
		const auto* State = Obj(*C.Root, Feature);
		const auto* Sessions = State ? Obj(*State, TEXT("sessions")) : nullptr;
		Retention::Drop(C, Feature, TEXT("history"), Budget, [&](const FString& Key, const FJsonObject& Row)
		{
			FString Player, Session;
			const bool bOpen = Key.Split(TEXT("/"), &Player, &Session) && Sessions && Sessions->HasField(Session);
			return !bOpen && Retention::Ended(Row, Before, TEXT("at"));
		});
		ForgetWords(C);
	}
}

void RegisterESGDialogueRestore()
{
	using namespace ESG::Dialogue;
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_restore"), &Recover, TEXT("host session:id step:int offer:int? service_revision:int compatible:bool? provider:id? provider_version:count? graph_version:count? node_map:object? text_map:object? speaker_map:object? memory_map:object? > phase:id? offer:int? graph_version:int? reason:id? reconcile:bool?"));
	FESGContext::Register(TEXT("dialogue"), TEXT("dialogue_revoke"), &Recover, TEXT("host session:id step:int offer:int? service_revision:int player:id membership:id > reconcile:bool?"));
	ESG::Opening::Register(TEXT("dialogue"), &OpenAll);
	ESG::Retention::Register(TEXT("dialogue"), &PruneTalks);
}
