// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicBuild.h"
#include "ESGActionSources.h"
#include "ESGValidation.h"

namespace ESG
{
	static TSortedMap<FString, FActionGrants>& ActionSources()
	{
		static TSortedMap<FString, FActionGrants> All;
		return All;
	}
	bool RegisterActionSource(const FString& Kind, FActionGrants Read)
	{
		check(IsInGameThread());
		if (!Id(Kind) || !Read || ActionSources().Contains(Kind)) return false;
		ActionSources().Add(Kind, Read);
		return true;
	}
	void UnregisterActionSource(const FString& Kind) { ActionSources().Remove(Kind); }

	static TMap<FString, TSharedRef<FJsonObject>>& ActionSteps()
	{
		static TMap<FString, TSharedRef<FJsonObject>> All;
		return All;
	}
	bool RegisterActionStep(const FString& Name, const FString& Description)
	{
		check(IsInGameThread());
		TSharedPtr<FJsonObject> Row;
		if (!Id(Name) || ActionSteps().Contains(Name) || !Decode(Description, Row) || Int(*Row, TEXT("version")) < 1) return false;
		Dynamic::FProblems P;
		P.bStrict = true;
		// Everything that does not depend on the use of the step is decided here, once for the compiler, play and the editors.
		const bool bGame = Str(*Row, TEXT("thread")) == TEXT("game");
		if (!Dynamic::CheckTemplate(*Row, Name, P) || (bGame && Str(*Row, TEXT("kind")) != TEXT("delivery")) || (Row->HasField(TEXT("thread")) && !bGame && Str(*Row, TEXT("thread")) != TEXT("any")) ||
			!IdList(*Row, TEXT("reads")) || !OptionalIntegers(*Row, {TEXT("work")}, 1, 64)) return false;
		ActionSteps().Add(Name, Row.ToSharedRef());
		return true;
	}
	void UnregisterActionStep(const FString& Name) { ActionSteps().Remove(Name); }
}

namespace ESG::Dynamic
{
	const FRow* FindNativeStep(const FString& Name)
	{
		const auto* Row = ActionSteps().Find(Name);
		return Row ? &Row->Get() : nullptr;
	}

	// A change of the compiler makes every cached build stale. Running work keeps the build it has.
	static constexpr int64 CompilerVersion = 7;

	bool HandlersCurrent(const FESGContext& C, const FRow& Build)
	{
		const auto* Owners = Obj(Build, TEXT("handlers"));
		if (!Owners) return !Build.HasField(TEXT("handlers")); // Existing pinned builds predate provider bindings.
		for (const auto& Pair : Owners->Values)
			if (!Id(Str(*Owners, FString(*Pair.Key))) || HandlerOwner(C, FString(*Pair.Key)) != Str(*Owners, FString(*Pair.Key))) return false;
		return true;
	}

	const FRow* FindDefinition(const FESGContext& C, const FRow& A, int64& Revision)
	{
		if (A.HasField(TEXT("definition"))) return Obj(A, TEXT("definition"));
		const auto* Entry = FindRow(C, TEXT("definitions"), Str(A, TEXT("action")));
		if (!Entry) return nullptr;
		Revision = Int(*Entry, TEXT("revision"));
		return Obj(*Entry, TEXT("definition"));
	}

	/** A source that a question proposes instead of the stored one. */
	struct FProposal
	{
		FString Label;
		const FRow* Grants = nullptr;
		int64 Layer = 0;
		/** Replace everything that the player has. */
		bool bAlone = false;
	};
	using FWanted = TFunctionRef<bool(const FString& Modifier)>;

	static void AddStacks(FGrants& Out, const FString& Label, const FString& Modifier, int64 Count, int64 Layer, int64 Revision)
	{
		if (Count <= 0) return;
		auto& Stacks = Out.FindOrAdd(Modifier);
		Stacks.Layer = FMath::Min(Stacks.Layer, Layer);
		Stacks.Count += Count;
		auto& Part = Ensure(Stacks.Sources, Label);
		Part.SetNumberField(TEXT("count"), Int(Part, TEXT("count")) + Count);
		Part.SetNumberField(TEXT("layer"), Layer);
		if (Revision) Part.SetNumberField(TEXT("revision"), Revision);
	}

	static bool Gather(FESGContext& C, const FRow& Definition, const FString& Player, FWanted Wanted, const FProposal* Proposal, FGrants& Out)
	{
		// What the action has from the start belongs to nobody in particular.
		if (const auto* Own = Obj(Definition, TEXT("grants")))
			for (const auto& Pair : Own->Values) if (Wanted(FString(*Pair.Key))) AddStacks(Out, TEXT("action"), FString(*Pair.Key), Int(*Own, FString(*Pair.Key)), 0, 0);
		if (Proposal)
			if (Proposal->Grants)
				for (const auto& Pair : Proposal->Grants->Values)
					if (Wanted(FString(*Pair.Key))) AddStacks(Out, Proposal->Label, FString(*Pair.Key), Int(*Proposal->Grants, FString(*Pair.Key)), Proposal->Layer, 0);
		if (Proposal && Proposal->bAlone) return true;
		EachSource(C, Player, [&](const FString& Label, const FRow& Source)
		{
			const auto* Grants = Obj(Source, TEXT("grants"));
			if (!Grants || (Proposal && Label == Proposal->Label) || (Source.HasField(TEXT("until")) && C.Now >= Int(Source, TEXT("until")))) return;
			for (const auto& Pair : Grants->Values)
				if (Wanted(FString(*Pair.Key))) AddStacks(Out, Label, FString(*Pair.Key), Int(*Grants, FString(*Pair.Key)), Int(Source, TEXT("layer")), Int(Source, TEXT("revision")));
		});
		for (const auto& Pair : ActionSources())
			Pair.Value(*C.Root, Player, C.Now, [&](const FESGActionGrant& Grant)
			{
				if (Id(Grant.Modifier) && Id(Grant.Source) && Wanted(Grant.Modifier)) AddStacks(Out, Pair.Key + TEXT("|") + Grant.Source, Grant.Modifier, Grant.Stacks, Grant.Layer, 0);
			});
		// Live sources ask the features that own the state, so nobody has to push a copy.
		const auto* Live = Family(C, TEXT("live"));
		if (!Live || Live->Values.IsEmpty()) return true;
		struct FPart { FString Label, Modifier; const FRow* Rule; int64 Layer, Revision; int32 Gate; };
		TArray<FPart> Parts;
		TArray<FQuestion> Questions;
		TArray<TSharedRef<FRow>> Kept;
		for (const FString& Name : SortedKeys(*Live))
		{
			const auto& Source = *Obj(*Live, Name);
			const auto* Grants = Obj(Source, TEXT("grants"));
			int32 Gate = INDEX_NONE;
			for (const FString& Modifier : SortedKeys(*Grants))
			{
				if (!Wanted(Modifier)) continue;
				const auto& Rule = *Obj(*Grants, Modifier);
				Parts.Add(FPart{Str(Source, TEXT("kind"), TEXT("live")) + TEXT("|") + Name, Modifier, &Rule, Int(Source, TEXT("layer")), Int(Source, TEXT("revision")), Gate});
				FQuestion Question;
				Question.Ask = Obj(Rule, TEXT("question"));
				Question.Type = TEXT("number");
				Questions.Add(Question);
			}
		}
		if (Questions.IsEmpty()) return true;
		{
			TGuardValue<FString> As(C.Issuer, Player);
			FString Refusal;
			if (!C.Attempt([&] { return AskValues(C, Questions); }, Refusal))
			{
				if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
				// One of them cannot be answered. It gives nothing, and the others still count. dynamic_check names it.
				for (auto& Question : Questions)
				{
					TArray<FQuestion> One{Question};
					Question.Value.Reset();
					if (C.Attempt([&] { return AskValues(C, One); }, Refusal)) Question.Value = One[0].Value;
					else if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
				}
			}
		}
		for (int32 I = 0; I < Parts.Num(); ++I)
		{
			if (!Questions[I].Value || Questions[I].Value->Type != EJson::Number) continue;
			const double N = Questions[I].Value->AsNumber() * Num(*Parts[I].Rule, TEXT("times"), 1.) + Num(*Parts[I].Rule, TEXT("plus"));
			const int64 Most = Int(*Parts[I].Rule, TEXT("max"), 256);
			AddStacks(Out, Parts[I].Label, Parts[I].Modifier, FMath::Clamp<int64>(int64(FMath::FloorToDouble(N + 1.e-9)), 0, Most), Parts[I].Layer, Parts[I].Revision);
		}
		return true;
	}

	static bool Uses(const FESGContext& C, const FRow& Definition, const FString& Modifier)
	{
		const auto* Own = Obj(Definition, TEXT("modifiers"));
		return (Own && Own->HasField(Modifier)) || FindRow(C, TEXT("library"), TEXT("modifier|") + Modifier);
	}

	static int64 PartRevision(const FESGContext& C, const FString& Key)
	{
		if (Key.StartsWith(TEXT("step|"))) { const auto* Step = FindNativeStep(Key.Mid(5)); return Step ? Int(*Step, TEXT("version")) : -1; }
		const auto* Part = FindRow(C, TEXT("library"), Key);
		return Part ? Int(*Part, TEXT("revision")) : -1;
	}

	// Only what this definition can use may invalidate its build.
	static FString Fingerprint(const FESGContext& C, const FRow& Definition, const FGrants& Grants)
	{
		FRow Inputs;
		const auto* Own = Obj(Definition, TEXT("modifiers"));
		for (const auto& Pair : Grants)
		{
			auto& Row = Ensure(Inputs, Pair.Key);
			Row.SetNumberField(TEXT("layer"), Pair.Value.Layer);
			Row.SetNumberField(TEXT("count"), Pair.Value.Count);
			if (!Own || !Own->HasField(Pair.Key)) Row.SetNumberField(TEXT("shared"), PartRevision(C, TEXT("modifier|") + Pair.Key));
		}
		return DigestOf(Inputs);
	}

	static bool IsCurrent(const FESGContext& C, const FRow& Row, int64 Revision, const FString& Print)
	{
		if (Int(Row, TEXT("compiler")) != CompilerVersion || Int(Row, TEXT("version")) != Revision || !Str(Row, TEXT("key")).Equals(Print, ESearchCase::CaseSensitive)) return false;
		if (const auto* Parts = Obj(Row, TEXT("uses")))
			for (const auto& Pair : Parts->Values) if (Int(*Parts, FString(*Pair.Key)) != PartRevision(C, FString(*Pair.Key))) return false;
		const auto Build = FindBuild(C, Str(Row, TEXT("build")));
		return Build && HandlersCurrent(C, *Build);
	}

	static bool Refuse(FESGContext& C, const FProblems& P)
	{
		// The host reads the place, a guest only the reason.
		if (P.List.Num() && C.Where.IsEmpty())
		{
			const auto& First = *AsRow(P.List[0]);
			C.Where = Str(First, TEXT("path"));
			if (First.HasField(TEXT("modifier"))) C.Where += TEXT(" by ") + Str(First, TEXT("modifier")) + TEXT("|") + Str(First, TEXT("operation"));
			if (First.HasField(TEXT("detail"))) C.Where += TEXT(" (") + Str(First, TEXT("detail")) + TEXT(")");
		}
		return C.Fail(P.Reason.IsEmpty() ? FString(TEXT("invalid_action")) : P.Reason);
	}

	static bool CompileFor(FESGContext& C, const FRow& Definition, bool bStrict, const FProposal* Proposal, FCompiled& Out)
	{
		FGrants Grants;
		if (!Gather(C, Definition, C.Issuer, [&](const FString& Modifier) { return Uses(C, Definition, Modifier); }, Proposal, Grants)) return false;
		FProblems P;
		P.bStrict = bStrict;
		return Compile(C, Definition, Grants, Out, P) || Refuse(C, P);
	}

	/** Make room for the entry that was just added. That one stays, because an action is about to start with it. */
	static void TrimCache(FESGContext& C, const FString& Newest)
	{
		const auto* Rows = Family(C, TEXT("cached"));
		// A running action needs its build anyway. Only the others are the price of the cache.
		TSet<FString> Pinned;
		if (const auto* Acting = Family(C, TEXT("activations"))) for (const auto& Pair : Acting->Values) Pinned.Add(Str(*AsRow(Pair.Value), TEXT("build")));
		auto TooMuch = [&]
		{
			if (!Rows || Rows->Values.Num() < 2) return false;
			TSet<FString> Counted = Pinned;
			int64 Size = 0;
			for (const auto& Pair : Rows->Values)
			{
				const FString Key = Str(*AsRow(Pair.Value), TEXT("build"));
				bool bKnown = false;
				Counted.Add(Key, &bKnown);
				const auto* Build = bKnown ? nullptr : FindRow(C, TEXT("builds"), Key);
				if (Build) Size += Int(*Build, TEXT("size"));
			}
			return Rows->Values.Num() > MaxCached || Size > MaxCachedSize;
		};
		while (TooMuch())
		{
			const decltype(FJsonObject::Values)::KeyType* Oldest = nullptr;
			int64 At = MAX_int64;
			for (const auto& Pair : Rows->Values)
			{
				if (FString(*Pair.Key).Equals(Newest, ESearchCase::CaseSensitive)) continue;
				const int64 Time = Int(*AsRow(Pair.Value), TEXT("used_at"));
				if (!Oldest || Time < At || (Time == At && FStringView(*Pair.Key).Compare(FStringView(**Oldest), ESearchCase::CaseSensitive) < 0)) { At = Time; Oldest = &Pair.Key; }
			}
			const FString Key = **Oldest, Build = Str(*Obj(*Rows, Key), TEXT("build"));
			DropRow(C, TEXT("cached"), Key);
			ReleaseBuild(C, Build);
			Rows = Family(C, TEXT("cached"));
		}
	}

	bool ChooseBuild(FESGContext& C, const FRow& A, bool bTrial, FChosen& Out)
	{
		const auto* Found = FindDefinition(C, A, Out.Definition);
		if (!Found) return C.Fail(TEXT("invalid_action"));
		Out.Inputs = InputRevision(C, C.Issuer);
		if ((A.HasField(TEXT("definition_revision")) && Int(A, TEXT("definition_revision"), -1) != Out.Definition) ||
			(A.HasField(TEXT("input_revision")) && Int(A, TEXT("input_revision"), -1) != Out.Inputs)) return C.Fail(TEXT("build_changed"));
		// A definition that arrives with the plan is written for this release. Newer rules apply to it.
		const bool bInline = A.HasField(TEXT("definition"));
		auto Definition = MakeShared<FRow>(*Found);
		if (bInline && !Definition->HasField(TEXT("addressing"))) Definition->SetNumberField(TEXT("addressing"), 2);
		if (bInline || bTrial)
		{
			FCompiled Compiled;
			if (!CompileFor(C, *Definition, bInline, nullptr, Compiled)) return false;
			Out.Build = Compiled.Build;
			Out.Report = Compiled.Report;
			return true;
		}
		FGrants Grants;
		if (!Gather(C, *Definition, C.Issuer, [&](const FString& Modifier) { return Uses(C, *Definition, Modifier); }, nullptr, Grants)) return false;
		const FString Key = C.Issuer + TEXT("|") + Str(A, TEXT("action")), Print = Fingerprint(C, *Definition, Grants);
		const auto* Cached = FindRow(C, TEXT("cached"), Key);
		if (Cached && IsCurrent(C, *Cached, Out.Definition, Print))
		{
			Out.Key = Str(*Cached, TEXT("build"));
			Out.Build = FindBuild(C, Out.Key);
			Out.Compiles = Int(*Cached, TEXT("compiles"));
			// Knowing the minute of the last use is enough to find an unused one.
			if (C.Now - Int(*Cached, TEXT("used_at")) >= 60000) ChangeRow(C, TEXT("cached"), Key).SetNumberField(TEXT("used_at"), C.Now);
			return true;
		}
		FCompiled Compiled;
		FProblems P;
		if (!Compile(C, *Definition, Grants, Compiled, P)) return Refuse(C, P);
		const FString Old = Cached ? Str(*Cached, TEXT("build")) : FString();
		Out.Key = KeepBuild(C, Compiled.Build);
		Out.Build = FindBuild(C, Out.Key);
		Out.Report = Compiled.Report;
		auto& Row = ChangeRow(C, TEXT("cached"), Key);
		Out.Compiles = Int(Row, TEXT("compiles")) + 1;
		Row.SetNumberField(TEXT("compiler"), CompilerVersion);
		Row.SetNumberField(TEXT("version"), Out.Definition);
		Row.SetStringField(TEXT("key"), Print);
		Row.SetObjectField(TEXT("uses"), Clone(Compiled.Uses));
		Row.SetStringField(TEXT("build"), Out.Key);
		Row.SetNumberField(TEXT("compiles"), Out.Compiles);
		Row.SetNumberField(TEXT("used_at"), C.Now);
		if (Old != Out.Key) ReleaseBuild(C, Old);
		TrimCache(C, Key);
		return true;
	}

	static bool HostOnly(FESGContext& C) { return !C.bResolvedIntent && !C.VisibleQuestions; }

	static bool CheckSource(FESGContext& C, const FRow& A, FString& Key, FString& Label, const FRow*& Known)
	{
		const FString Source = Str(A, TEXT("source")), Kind = Str(A, TEXT("kind"), TEXT("host"));
		const auto* Grants = Obj(A, TEXT("grants"));
		if (!Id(Source) || !Id(Kind) || !Grants || Grants->Values.Num() > 128 || !OptionalIntegers(A, {TEXT("layer")}, MIN_int32, MAX_int32) || !OptionalFields(A, EJson::Boolean, {TEXT("travels")}) || !OptionalIntegers(A, {TEXT("until")}, 1) || (A.HasField(TEXT("until")) && Int(A, TEXT("until")) <= C.Now)) return C.Fail(TEXT("invalid_source"));
		for (const auto& G : Grants->Values)
			if (!Id(FString(*G.Key)) || !Positive(*Grants, FString(*G.Key), 0, 256)) return C.Fail(TEXT("invalid_stack"));
		Key = SourceKey(C.Issuer, Kind, Source);
		Label = Kind == TEXT("host") ? Source : Kind + TEXT("|") + Source;
		Known = nullptr;
		EachSource(C, C.Issuer, [&](const FString& Name, const FRow& Row) { if (Name == Label) Known = &Row; });
		return Int(A, TEXT("revision"), -1) == (Known ? Int(*Known, TEXT("revision")) : 0) || C.Fail(TEXT("source_changed"));
	}

	bool ReplaceSource(FESGContext& C, const FRow& A)
	{
		FString Key, Label;
		const FRow* Known = nullptr;
		if (!CheckSource(C, A, Key, Label, Known)) return false;
		const auto& Grants = *Obj(A, TEXT("grants"));
		const int64 Revision = Int(A, TEXT("revision")) + 1;
		const auto* Before = Known ? Obj(*Known, TEXT("grants")) : nullptr;
		const bool bChanged = !Known || Int(A, TEXT("layer")) != Int(*Known, TEXT("layer")) || Json(Before ? *Before : FRow()) != Json(Grants) ||
			Int(A, TEXT("until")) != Int(*Known, TEXT("until"));
		AdoptHolder(C, C.Issuer);
		auto& Row = ChangeRow(C, TEXT("sources"), Key);
		Row.Values.Reset();
		if (Grants.Values.Num()) Row.SetObjectField(TEXT("grants"), Clone(Grants));
		// Without grants the row only refuses a late command with an old revision.
		else Row.SetNumberField(TEXT("closed_at"), C.Now);
		Row.SetNumberField(TEXT("layer"), Int(A, TEXT("layer")));
		Row.SetNumberField(TEXT("revision"), Revision);
		if (Bool(A, TEXT("travels"))) Row.SetBoolField(TEXT("travels"), true);
		if (A.HasField(TEXT("until")))
		{
			// After that time nobody needs the row any more.
			Row.SetField(TEXT("until"), A.TryGetField(TEXT("until")));
			Row.SetField(TEXT("closed_at"), A.TryGetField(TEXT("until")));
		}
		if (bChanged) ChangeRow(C, TEXT("holders"), C.Issuer).SetNumberField(TEXT("input_revision"), InputRevision(C, C.Issuer) + 1);
		C.Output->SetNumberField(TEXT("revision"), Revision);
		C.Output->SetNumberField(TEXT("input_revision"), InputRevision(C, C.Issuer));
		return true;
	}

	/** Try an action with one stack of one modifier. An edit may wait for a step that another modifier adds. */
	static void CheckAlone(FESGContext& C, const FRow& Definition, const FString& Name, FProblems& P)
	{
		FGrants One;
		AddStacks(One, TEXT("check"), Name, 1, 0, 0);
		FCompiled Trial;
		FProblems Found;
		Found.bStrict = P.bStrict;
		Found.bAlone = true;
		if (Compile(C, Definition, One, Trial, Found)) return;
		for (const auto& V : Found.List)
		{
			const auto& Row = *AsRow(V);
			P.Modifier = Name;
			P.Operation = Str(Row, TEXT("operation"));
			P.Add(Str(Row, TEXT("code")), Str(Row, TEXT("path")), Str(Row, TEXT("detail")));
		}
		P.Modifier.Reset();
		P.Operation.Reset();
	}

	/** Everything that can be known about a definition before a player owns an upgrade. */
	static bool CheckAction(FESGContext& C, const FRow& Definition, FProblems& P)
	{
		FCompiled Plain;
		if (!Compile(C, Definition, {}, Plain, P)) return false;
		if (const auto* Own = Obj(Definition, TEXT("grants")))
		{
			// Nobody ever sees it without these, so they have to fit together.
			FGrants First;
			for (const FString& Name : SortedKeys(*Own))
				if (Uses(C, Definition, Name)) AddStacks(First, TEXT("action"), Name, Int(*Own, Name), 0, 0);
				else P.Add(TEXT("unknown_modifier"), TEXT("grants.") + Name);
			FCompiled Begun;
			if (!P.List.IsEmpty() || !Compile(C, Definition, First, Begun, P)) return false;
		}
		if (const auto* Modifiers = Obj(Definition, TEXT("modifiers"))) for (const FString& Name : SortedKeys(*Modifiers)) CheckAlone(C, Definition, Name, P);
		return P.List.IsEmpty();
	}

	/** Shared upgrades that would stop this action for everybody who owns them. Only names one of them, or all are tried. */
	static void CheckShared(FESGContext& C, const FRow& Definition, const FString& Only, FProblems& P)
	{
		const auto* Library = Family(C, TEXT("library"));
		if (!Library) return;
		auto Expanded = Clone(Definition);
		FProblems Quiet;
		FRow Parts;
		if (!ExpandTemplates(C, *Expanded, Quiet, Parts)) return;
		const auto* Own = Obj(Definition, TEXT("modifiers"));
		for (const FString& Key : SortedKeys(*Library))
		{
			const FString Name = Key.Mid(9);
			if (!Key.StartsWith(TEXT("modifier|")) || (!Only.IsEmpty() && Name != Only) || (Own && Own->HasField(Name))) continue;
			if (Concerns(C, *Expanded, *Obj(*FindRow(C, TEXT("library"), Key), TEXT("body")))) CheckAlone(C, Definition, Name, P);
		}
	}

	/** Copy what was found into the answer, with the action that it concerns. */
	static void ListProblems(const FProblems& P, const FString& Action, FList& Out)
	{
		for (const auto& V : P.List)
		{
			if (Out.Num() >= 64) return;
			auto Row = Clone(*AsRow(V));
			if (!Action.IsEmpty()) Row->SetStringField(TEXT("action"), Action);
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
	}

	// What left the catalog keeps its last revision. So a build or a press for the old one never fits a new one of that name.
	static int64 NextRevision(FESGContext& C, const FRow* Known, const FString& Kept)
	{
		const auto* Gone = FindRow(C, TEXT("withdrawn"), Kept);
		const int64 Last = Known ? Int(*Known, TEXT("revision")) : Gone ? Int(*Gone, TEXT("revision")) : 0;
		DropRow(C, TEXT("withdrawn"), Kept);
		return Last + 1;
	}

	static bool Define(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		const FString Key = Str(A, TEXT("action"));
		const auto* Body = Obj(A, TEXT("definition"));
		if (!Id(Key) || !Body) return C.Fail(TEXT("invalid_action"));
		const auto* Known = FindRow(C, TEXT("definitions"), Key);
		if (Int(A, TEXT("revision"), -1) != (Known ? Int(*Known, TEXT("revision")) : 0)) return C.Fail(TEXT("catalog_changed"));
		auto Definition = Clone(*Body);
		// An address must survive an upgrade that wraps a step. Definitions of an older release keep theirs.
		if (!Definition->HasField(TEXT("addressing"))) Definition->SetNumberField(TEXT("addressing"), 2);
		FProblems P;
		P.bStrict = true;
		if (!CheckAction(C, *Definition, P)) return Refuse(C, P);
		const int64 Next = NextRevision(C, FindRow(C, TEXT("definitions"), Key), TEXT("action|") + Key);
		auto& Entry = ChangeRow(C, TEXT("definitions"), Key);
		Entry.SetObjectField(TEXT("definition"), Definition);
		Entry.SetNumberField(TEXT("revision"), Next);
		C.Output->SetNumberField(TEXT("definition_revision"), Next);
		return true;
	}

	static bool Library(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		const FString Kind = Str(A, TEXT("kind")), Name = Str(A, TEXT("name")), Key = Kind + TEXT("|") + Name;
		const auto* Body = Obj(A, TEXT("body"));
		if (!Id(Name) || (Kind != TEXT("template") && Kind != TEXT("modifier")) || !Body) return C.Fail(TEXT("invalid_catalog"));
		const auto* Known = FindRow(C, TEXT("library"), Key);
		if (Int(A, TEXT("revision"), -1) != (Known ? Int(*Known, TEXT("revision")) : 0)) return C.Fail(TEXT("catalog_changed"));
		FProblems P;
		P.bStrict = true;
		FRow Used, Whole;
		if (Kind == TEXT("modifier"))
		{
			// Without a filter a mistake here would stop every action of every player who owns it.
			if (!CheckModifier(C, *Body, Key, true, P)) return Refuse(C, P);
			Ensure(Whole, TEXT("modifiers")).SetObjectField(Name, Clone(*Body));
		}
		else
		{
			Ensure(Whole, TEXT("templates")).SetObjectField(Name, Clone(*Body));
			auto& Root = Ensure(Whole, TEXT("root"));
			Root.SetStringField(TEXT("use"), Name);
			Root.SetStringField(TEXT("id"), TEXT("check"));
		}
		if (!ExpandTemplates(C, Whole, P, Used)) return Refuse(C, P);
		if (Kind == TEXT("modifier") ? !CheckInsertions(C, *Obj(*Obj(Whole, TEXT("modifiers")), Name), Key, P) : !CheckTemplate(*Obj(Whole, TEXT("root")), Key, P)) return Refuse(C, P);
		const int64 Next = NextRevision(C, FindRow(C, TEXT("library"), Key), Key);
		auto& Row = ChangeRow(C, TEXT("library"), Key);
		Row.SetObjectField(TEXT("body"), Clone(*Body));
		Row.SetNumberField(TEXT("revision"), Next);
		// The parts of a release arrive one after the other. So one that does not fit an action yet is named and not refused.
		FList Problems;
		const auto* Actions = Kind == TEXT("modifier") ? Family(C, TEXT("definitions")) : nullptr;
		if (Actions)
			for (const FString& Action : SortedKeys(*Actions))
			{
				FProblems Found;
				CheckShared(C, *Obj(*FindRow(C, TEXT("definitions"), Action), TEXT("definition")), Name, Found);
				ListProblems(Found, Action, Problems);
			}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("revision"), Next);
		if (Problems.Num()) C.Output->SetArrayField(TEXT("problems"), Problems);
		return true;
	}

	/** A live source counts. A text or a list can never be a number of stacks, and it would stop every start. */
	static bool CheckLive(FESGContext& C, const FRow& Grants, const FString& Where, FProblems& P)
	{
		for (const FString& Modifier : SortedKeys(Grants))
		{
			TArray<FQuestion> One{FQuestion{Obj(*Obj(Grants, Modifier), TEXT("question")), TEXT("number"), nullptr}};
			FString Refusal;
			C.Attempt([&] { return AskValues(C, One); }, Refusal);
			if (Refusal == TEXT("comparison_type")) P.Add(Refusal, Where + TEXT(".") + Modifier, TEXT("the answer is no number"));
		}
		return P.List.IsEmpty();
	}

	static bool DefineSource(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		const FString Name = Str(A, TEXT("source"));
		const auto* Grants = Obj(A, TEXT("grants"));
		if (!Id(Name) || !OptionalIds(A, {TEXT("kind")}) || !Grants || Grants->Values.IsEmpty() || Grants->Values.Num() > 64 || !OptionalIntegers(A, {TEXT("layer")}, MIN_int32, MAX_int32)) return C.Fail(TEXT("invalid_source"));
		FProblems P;
		P.bStrict = true;
		for (const auto& Pair : Grants->Values)
		{
			const auto* Rule = AsRow(Pair.Value);
			const auto* Question = Rule ? Obj(*Rule, TEXT("question")) : nullptr;
			if (Question && !P.Question(C, Rule->TryGetField(TEXT("question")), TEXT("grants.") + FString(*Pair.Key))) return Refuse(C, P);
			if (!Id(FString(*Pair.Key)) || !Question || !Id(Str(*Question, TEXT("ask"))) || Str(*Question, TEXT("ask")).StartsWith(TEXT("dynamic_")) || !OptionalFields(*Rule, EJson::Number, {TEXT("times"), TEXT("plus")}) ||
				!OptionalIntegers(*Rule, {TEXT("max")}, 1, 256) || !P.Known(*Rule, FString(*Pair.Key), {TEXT("question"), TEXT("times"), TEXT("plus"), TEXT("max")})) return C.Fail(TEXT("invalid_source"));
		}
		const auto* Known = FindRow(C, TEXT("live"), Name);
		if (Int(A, TEXT("revision"), -1) != (Known ? Int(*Known, TEXT("revision")) : 0)) return C.Fail(TEXT("source_changed"));
		if (!CheckLive(C, *Grants, TEXT("grants"), P)) return Refuse(C, P);
		const int64 Next = NextRevision(C, FindRow(C, TEXT("live"), Name), TEXT("source|") + Name);
		auto& Row = ChangeRow(C, TEXT("live"), Name);
		Row.SetObjectField(TEXT("grants"), Clone(*Grants));
		Row.SetNumberField(TEXT("layer"), Int(A, TEXT("layer")));
		Row.SetNumberField(TEXT("revision"), Next);
		if (A.HasField(TEXT("kind"))) Row.SetField(TEXT("kind"), A.TryGetField(TEXT("kind")));
		else Row.RemoveField(TEXT("kind"));
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("revision"), Next);
		return true;
	}

	/** Take a published thing out of the catalog. Running work keeps its build. */
	static bool Withdraw(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		const FString Kind = Str(A, TEXT("kind")), Name = Str(A, TEXT("name"));
		const TCHAR* Rows = Kind == TEXT("action") ? TEXT("definitions") : Kind == TEXT("source") ? TEXT("live") : TEXT("library");
		const FString Key = Kind == TEXT("template") || Kind == TEXT("modifier") ? Kind + TEXT("|") + Name : Name;
		const auto* Known = Id(Name) ? FindRow(C, Rows, Key) : nullptr;
		if (!Known) return C.Fail(TEXT("missing_definition"));
		const int64 Last = Int(*Known, TEXT("revision"));
		if (Int(A, TEXT("revision"), -1) != Last) return C.Fail(TEXT("catalog_changed"));
		DropRow(C, Rows, Key);
		auto& Gone = ChangeRow(C, TEXT("withdrawn"), Kind + TEXT("|") + Name);
		Gone.SetNumberField(TEXT("revision"), Last);
		Gone.SetNumberField(TEXT("closed_at"), C.Now);
		if (Kind == TEXT("action"))
			if (const auto* Cached = Family(C, TEXT("cached")))
				for (const FString& Entry : SortedKeys(*Cached))
					if (Entry.EndsWith(TEXT("|") + Name, ESearchCase::CaseSensitive))
					{
						const FString Build = Str(*FindRow(C, TEXT("cached"), Entry), TEXT("build"));
						DropRow(C, TEXT("cached"), Entry);
						ReleaseBuild(C, Build);
					}
		C.Output->SetStringField(TEXT("name"), Name);
		return true;
	}

	static bool SetSource(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		return ReplaceSource(C, A);
	}

	static bool BuildInfo(FESGContext& C, const FRow& A)
	{
		int64 Revision = 0;
		const auto* Definition = FindDefinition(C, A, Revision);
		if (!Definition || !Revision) return C.Fail(TEXT("missing_definition"));
		FGrants Grants;
		if (!Gather(C, *Definition, C.Issuer, [&](const FString& Modifier) { return Uses(C, *Definition, Modifier); }, nullptr, Grants)) return false;
		const auto* Cached = FindRow(C, TEXT("cached"), C.Issuer + TEXT("|") + Str(A, TEXT("action")));
		C.Output->SetBoolField(TEXT("value"), Cached && IsCurrent(C, *Cached, Revision, Fingerprint(C, *Definition, Grants)));
		C.Output->SetNumberField(TEXT("compiles"), Cached ? Int(*Cached, TEXT("compiles")) : 0);
		C.Output->SetNumberField(TEXT("input_revision"), InputRevision(C, C.Issuer));
		C.Output->SetNumberField(TEXT("definition_revision"), Revision);
		return true;
	}

	// What a player can feel. Texts for the screen and unused global values are left out.
	static FNode Behavior(const FRow& Build, bool bNormalize)
	{
		auto Canonical = Clone(Build);
		for (const TCHAR* Field : {TEXT("public"), TEXT("cues"), TEXT("visible"), TEXT("stats")}) Canonical->RemoveField(Field);
		if (bNormalize)
			for (const auto& V : Arr(*Canonical, TEXT("rules")))
			{
				auto& Rule = *V->AsObject();
				// A generation-zero signal has exactly the configured root coefficient.
				// Descendant signals can have different factors, so keep their raw chance.
				if (!Int(Rule, TEXT("generation")))
					Rule.SetNumberField(TEXT("chance"), FMath::Clamp(Num(Rule, TEXT("chance"), 1.) * Num(Build, TEXT("coefficient"), 1.), 0., 1.));
			}
		return Canonical;
	}

	static bool IsOpaque(const FRow& N)
	{
		return Bool(N, TEXT("opaque")) || Arr(N, TEXT("children")).ContainsByPredicate([](const FValue& V) { return AsRow(V) && IsOpaque(*AsRow(V)); });
	}

	// One entry per leaf, named by the address of its node. So a list of changes reads like the graph.
	static void Flatten(const FValue& V, const FString& Path, const FString& Field, TMap<FString, FValue>& Out)
	{
		if (const auto* Row = AsRow(V))
			for (const auto& Pair : Row->Values) Flatten(Pair.Value, Path, Field.IsEmpty() ? FString(*Pair.Key) : Field + TEXT(".") + FString(*Pair.Key), Out);
		else Out.Add(Path + TEXT("\n") + Field, V);
	}
	static void FlattenGraph(const FRow& N, const FPlace& At, TMap<FString, FValue>& Out)
	{
		const FString Address = At.Address(N);
		for (const auto& Pair : N.Values)
			if (FString(*Pair.Key) != TEXT("children") && !FString(*Pair.Key).StartsWith(TEXT("$")) && FString(*Pair.Key) != TEXT("edge") && FString(*Pair.Key) != TEXT("id")) Flatten(Pair.Value, Address, FString(*Pair.Key), Out);
		Out.Add(Address + TEXT("\nnode"), MakeShared<FJsonValueString>(Str(N, TEXT("id"))));
		for (const auto& V : Arr(N, TEXT("children"))) FlattenGraph(*AsRow(V), At.Below(N, *AsRow(V)), Out);
	}
	static TMap<FString, FValue> Leaves(const FRow& Build)
	{
		TMap<FString, FValue> Out;
		for (const auto& Pair : Build.Values)
		{
			if (FString(*Pair.Key) == TEXT("root") || FString(*Pair.Key) == TEXT("otherwise")) FlattenGraph(*AsRow(Pair.Value), FPlace{FString(*Pair.Key)}, Out);
			else if (Pair.Key == TEXT("rules"))
				for (const auto& V : Pair.Value->AsArray())
				{
					const auto& Rule = *AsRow(V);
					for (const auto& Part : Rule.Values) if (FString(*Part.Key) != TEXT("node")) Flatten(Part.Value, RuleKey(Rule), FString(*Part.Key), Out);
					FlattenGraph(*Obj(Rule, TEXT("node")), FPlace{RuleKey(Rule)}, Out);
				}
			else if (FString(*Pair.Key) != TEXT("handlers") && FString(*Pair.Key) != TEXT("work")) Flatten(Pair.Value, TEXT("action"), FString(*Pair.Key), Out);
		}
		return Out;
	}
	static FList Changes(const FRow& Before, const FRow& After)
	{
		const auto Old = Leaves(Before), New = Leaves(After);
		TSet<FString> Keys;
		for (const auto& Pair : Old) Keys.Add(Pair.Key);
		for (const auto& Pair : New) Keys.Add(Pair.Key);
		TArray<FString> Order = Keys.Array();
		Order.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		FList Out;
		for (const FString& Key : Order)
		{
			const auto* A = Old.Find(Key);
			const auto* B = New.Find(Key);
			if (Out.Num() >= 32 || (A && B && Same(**A, **B))) continue;
			auto Row = MakeShared<FRow>();
			FString Path, Field;
			Key.Split(TEXT("\n"), &Path, &Field);
			Row->SetStringField(TEXT("path"), Path);
			Row->SetStringField(TEXT("field"), Field);
			if (A) Row->SetField(TEXT("before"), *A);
			if (B) Row->SetField(TEXT("after"), *B);
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Out;
	}

	/** changed, capped, masked, no_match, ineligible or unknown for a set of offered modifiers. */
	static FString Judge(const FCompiled& Before, const FCompiled& After, const TArray<FString>& Offered)
	{
		if (Json(*Behavior(*Before.Build, true)) != Json(*Behavior(*After.Build, true))) return TEXT("changed");
		// A step that looks at the upgrades itself may react to one that leaves the graph alone.
		if (IsOpaque(*Obj(*After.Build, TEXT("root"))) || Arr(*After.Build, TEXT("rules")).ContainsByPredicate([](const FValue& V) { return IsOpaque(*Obj(*AsRow(V), TEXT("node"))); })) return TEXT("unknown");
		if (Json(*Behavior(*Before.Build, false)) != Json(*Behavior(*After.Build, false))) return TEXT("capped");
		bool bEligible = false, bMatched = false;
		const auto* Provenance = Obj(*After.Report, TEXT("provenance"));
		for (const FString& Name : Offered)
		{
			const auto* Info = Provenance ? Obj(*Provenance, Name) : nullptr;
			bEligible |= Info && Bool(*Info, TEXT("eligible"));
			bMatched |= Info && Int(*Info, TEXT("matches")) > 0;
			for (const auto& V : Arr(*After.Report, TEXT("folds")))
				if (Str(*AsRow(V), TEXT("modifier")) == Name && AsRow(V)->HasField(TEXT("clamped"))) return TEXT("capped");
		}
		return !bEligible ? TEXT("ineligible") : !bMatched ? TEXT("no_match") : TEXT("masked");
	}

	static void Compared(FESGContext& C, const FCompiled& Before, const FCompiled& After, const FString& Reason)
	{
		C.Output = MakeShared<FRow>();
		// Without an answer the condition stays unknown and cannot grant anything.
		if (Reason != TEXT("unknown")) C.Output->SetBoolField(TEXT("value"), Reason == TEXT("changed"));
		C.Output->SetStringField(TEXT("reason"), Reason);
		if (!HostOnly(C)) return;
		const auto Old = Behavior(*Before.Build, true), New = Behavior(*After.Build, true);
		C.Output->SetArrayField(TEXT("changes"), Changes(*Old, *New));
		C.Output->SetObjectField(TEXT("before"), Old);
		C.Output->SetObjectField(TEXT("after"), New);
	}

	static TSharedPtr<FRow> DefinitionFor(FESGContext& C, const FRow& A, int64& Revision, bool& bStrict)
	{
		const auto* Found = FindDefinition(C, A, Revision);
		if (!Found) { C.Fail(TEXT("invalid_action")); return nullptr; }
		if (A.HasField(TEXT("definition_revision")) && Int(A, TEXT("definition_revision"), -1) != Revision) { C.Fail(TEXT("build_changed")); return nullptr; }
		bStrict = A.HasField(TEXT("definition"));
		auto Definition = MakeShared<FRow>(*Found);
		if (bStrict && !Definition->HasField(TEXT("addressing"))) Definition->SetNumberField(TEXT("addressing"), 2);
		return Definition;
	}

	bool JudgeOffer(FESGContext& C, const FString& Action, const FString& Modifier, FString& Reason)
	{
		FRow Query;
		Query.SetStringField(TEXT("action"), Action);
		int64 Revision = 0;
		bool bStrict = false;
		const auto Definition = DefinitionFor(C, Query, Revision, bStrict);
		if (!Definition) return false;
		FGrants Grants;
		if (!Gather(C, *Definition, C.Issuer, [&](const FString& Name) { return Uses(C, *Definition, Name); }, nullptr, Grants)) return false;
		FCompiled Before, After;
		FProblems P;
		if (!Compile(C, *Definition, Grants, Before, P)) return Refuse(C, P);
		if (!Uses(C, *Definition, Modifier)) { Reason = TEXT("ineligible"); return true; }
		AddStacks(Grants, TEXT("offer"), Modifier, 1, Grants.Contains(Modifier) ? Grants[Modifier].Layer : 0, 0);
		if (!Compile(C, *Definition, Grants, After, P)) return Refuse(C, P);
		Reason = Judge(Before, After, {Modifier});
		return true;
	}

	static bool Growth(FESGContext& C, const FRow& A)
	{
		int64 Revision = 0;
		bool bStrict = false;
		const auto Definition = DefinitionFor(C, A, Revision, bStrict);
		if (!Definition) return false;
		const int64 Inputs = InputRevision(C, C.Issuer);
		if (A.HasField(TEXT("input_revision")) && Int(A, TEXT("input_revision"), -1) != Inputs) return C.Fail(TEXT("build_changed"));
		FString Key;
		const FRow* Known = nullptr;
		FProposal Proposal;
		if (!CheckSource(C, A, Key, Proposal.Label, Known)) return false;
		Proposal.Grants = Obj(A, TEXT("grants"));
		Proposal.Layer = Int(A, TEXT("layer"));
		FCompiled Before, After;
		if (!CompileFor(C, *Definition, bStrict, nullptr, Before) || !CompileFor(C, *Definition, bStrict, &Proposal, After)) return false;
		TArray<FString> Offered;
		ESG::JsonKeys(Proposal.Grants->Values, Offered);
		Compared(C, Before, After, Judge(Before, After, Offered));
		C.Output->SetNumberField(TEXT("input_revision"), Inputs);
		C.Output->SetNumberField(TEXT("definition_revision"), Revision);
		return true;
	}

	static bool Compare(FESGContext& C, const FRow& A)
	{
		if (!HostOnly(C)) return C.Fail(TEXT("access_denied"));
		int64 Revision = 0;
		bool bStrict = false;
		const auto Definition = DefinitionFor(C, A, Revision, bStrict);
		if (!Definition) return false;
		FCompiled Sides[2];
		TArray<FString> Offered;
		for (int32 I = 0; I < 2; ++I)
		{
			const FString Field = I ? TEXT("right") : TEXT("left");
			const auto* Grants = Obj(A, Field);
			if (A.HasField(Field) && !Grants) return C.Fail(TEXT("invalid_stack"));
			if (Grants) for (const auto& Pair : Grants->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Grants, FString(*Pair.Key), 0, 256)) return C.Fail(TEXT("invalid_stack"));
			FProposal Alone;
			Alone.Label = Field;
			Alone.Grants = Grants;
			Alone.bAlone = true;
			if (Grants && I) ESG::JsonKeys(Grants->Values, Offered);
			// A side without grants is what the player has now.
			if (!CompileFor(C, *Definition, bStrict, Grants ? &Alone : nullptr, Sides[I])) return false;
		}
		Compared(C, Sides[0], Sides[1], Judge(Sides[0], Sides[1], Offered));
		C.Output->SetNumberField(TEXT("definition_revision"), Revision);
		return true;
	}

	/** Every upgrade that this action knows: what the player has, whether it works now and what one more would do. */
	static bool Modifiers(FESGContext& C, const FRow& A)
	{
		if (!HostOnly(C)) return C.Fail(TEXT("access_denied"));
		int64 Revision = 0;
		bool bStrict = false;
		const auto Definition = DefinitionFor(C, A, Revision, bStrict);
		if (!Definition) return false;
		TSet<FString> Names;
		if (const auto* Own = Obj(*Definition, TEXT("modifiers"))) for (const auto& Pair : Own->Values) Names.Add(FString(*Pair.Key));
		if (const auto* Shared = Family(C, TEXT("library")))
			for (const auto& Pair : Shared->Values) if (FString(*Pair.Key).StartsWith(TEXT("modifier|"))) Names.Add(FString(*Pair.Key).Mid(9));
		TArray<FString> Order = Names.Array();
		Order.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		if (Order.Num() > 64) return C.Fail(TEXT("too_many_modifiers"));
		FGrants Grants;
		if (!Gather(C, *Definition, C.Issuer, [&](const FString& Modifier) { return Names.Contains(Modifier); }, nullptr, Grants)) return false;
		FProblems P;
		P.bStrict = bStrict;
		FCompiled Now;
		if (!Compile(C, *Definition, Grants, Now, P)) return Refuse(C, P);
		auto List = MakeShared<FRow>();
		for (const FString& Name : Order)
		{
			auto& Row = Ensure(*List, Name);
			const int64 Stacks = Grants.Contains(Name) ? Grants[Name].Count : 0;
			const auto* Provenance = Obj(*Now.Report, TEXT("provenance"));
			const auto* Info = Provenance ? Obj(*Provenance, Name) : nullptr;
			Row.SetNumberField(TEXT("stacks"), Stacks);
			if (Info) for (const TCHAR* Field : {TEXT("sources"), TEXT("eligible"), TEXT("matches"), TEXT("needs")}) if (const auto V = Info->TryGetField(Field)) Row.SetField(Field, V);
			auto Ask = [&](int64 Count, bool bMore)
			{
				FGrants Other = Grants;
				Other.Remove(Name);
				if (Count) AddStacks(Other, TEXT("offer"), Name, Count, Grants.Contains(Name) ? Grants[Name].Layer : 0, 0);
				FCompiled Trial;
				FProblems Found;
				if (!Compile(C, *Definition, Other, Trial, Found)) return Found.Reason;
				return bMore ? Judge(Now, Trial, {Name}) : Judge(Trial, Now, {Name});
			};
			Row.SetStringField(TEXT("now"), Stacks ? Ask(0, false) : FString(TEXT("not_owned")));
			Row.SetStringField(TEXT("next"), Ask(Stacks + 1, true));
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Order.Num());
		C.Output->SetObjectField(TEXT("modifiers"), List);
		C.Output->SetNumberField(TEXT("definition_revision"), Revision);
		return true;
	}

	/** Everything that is wrong with one action, one shared part or the whole catalog, with its place. */
	static bool Check(FESGContext& C, const FRow& A)
	{
		if (!HostOnly(C)) return C.Fail(TEXT("access_denied"));
		FList Problems;
		int32 Checked = 0;
		auto Look = [&](const FString& Action, const FRow& Definition)
		{
			FProblems P;
			P.bStrict = true;
			auto Whole = MakeShared<FRow>(Definition);
			if (!Whole->HasField(TEXT("addressing"))) Whole->SetNumberField(TEXT("addressing"), A.HasField(TEXT("definition")) ? 2 : 1);
			if (CheckAction(C, *Whole, P)) CheckShared(C, *Whole, FString(), P);
			++Checked;
			ListProblems(P, Action, Problems);
		};
		const FString Only = Str(A, TEXT("action")), After = Str(A, TEXT("after"));
		if (Only.IsEmpty() && After.IsEmpty() && !A.HasField(TEXT("definition")))
		{
			// The whole catalog begins with the parts that no action owns.
			FProblems P;
			P.bStrict = true;
			if (const auto* Library = Family(C, TEXT("library")))
				for (const FString& Key : SortedKeys(*Library))
				{
					FString Kind, Name;
					Key.Split(TEXT("|"), &Kind, &Name);
					FRow Used, Whole;
					Ensure(Whole, Kind == TEXT("modifier") ? TEXT("modifiers") : TEXT("templates")).SetObjectField(Name, Clone(*Obj(*FindRow(C, TEXT("library"), Key), TEXT("body"))));
					if (Kind == TEXT("template"))
					{
						Ensure(Whole, TEXT("root")).SetStringField(TEXT("use"), Name);
						Ensure(Whole, TEXT("root")).SetStringField(TEXT("id"), TEXT("check"));
					}
					if (!ExpandTemplates(C, Whole, P, Used)) continue;
					if (Kind == TEXT("template")) CheckTemplate(*Obj(Whole, TEXT("root")), Key, P);
					else if (const auto& Body = *Obj(*Obj(Whole, TEXT("modifiers")), Name); CheckModifier(C, Body, Key, true, P)) CheckInsertions(C, Body, Key, P);
				}
			if (const auto* Live = Family(C, TEXT("live"))) for (const FString& Name : SortedKeys(*Live)) CheckLive(C, *Obj(*FindRow(C, TEXT("live"), Name), TEXT("grants")), TEXT("source|") + Name, P);
			ListProblems(P, FString(), Problems);
		}
		FString Last;
		bool bMore = false;
		if (A.HasField(TEXT("definition")))
		{
			if (!Obj(A, TEXT("definition"))) return C.Fail(TEXT("invalid_action"));
			Look(Only.IsEmpty() ? FString(TEXT("definition")) : Only, *Obj(A, TEXT("definition")));
		}
		else
		{
			const auto* Rows = Family(C, TEXT("definitions"));
			if (!Only.IsEmpty() && (!Rows || !Rows->HasField(Only))) return C.Fail(TEXT("missing_definition"));
			if (Rows)
				for (const FString& Name : SortedKeys(*Rows))
				{
					if ((!Only.IsEmpty() && Only != Name) || (!After.IsEmpty() && Name.Compare(After, ESearchCase::CaseSensitive) <= 0)) continue;
					if (Checked >= 64 || Problems.Num() >= 64) { bMore = true; break; }
					Look(Name, *Obj(*Obj(*Rows, Name), TEXT("definition")));
					Last = Name;
				}
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("value"), Problems.IsEmpty());
		C.Output->SetNumberField(TEXT("count"), Checked);
		C.Output->SetArrayField(TEXT("problems"), Problems);
		C.Output->SetBoolField(TEXT("more"), bMore);
		if (bMore) C.Output->SetStringField(TEXT("next"), Last);
		return true;
	}
}

void RegisterESGDynamicBuild()
{
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_define"), &Define, TEXT("host action:id revision:int definition:object > definition_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_library"), &Library, TEXT("host kind:template|modifier name:id revision:int body:object > revision:int problems:array?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_withdraw"), &Withdraw, TEXT("host kind:action|template|modifier|source name:id revision:int > name:id"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_define_source"), &DefineSource, TEXT("host source:id revision:int grants:object layer:int? kind:id? > revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_set_source"), &SetSource, TEXT("host source:id revision:int grants:object layer:int? kind:id? until:int? travels:bool? > revision:int input_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_build_info"), &BuildInfo, TEXT("ask action:id > value:bool compiles:int input_revision:int definition_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_growth"), &Growth, TEXT("ask action:id? definition:object? source:id kind:id? revision:int grants:object layer:int? until:int? input_revision:int? definition_revision:int? > value:bool? reason:changed|capped|masked|no_match|ineligible|unknown changes:array? before:object? after:object? input_revision:int definition_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_compare"), &Compare, TEXT("host ask action:id? definition:object? left:object? right:object? definition_revision:int? > value:bool? reason:changed|capped|masked|no_match|ineligible|unknown changes:array before:object after:object definition_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_modifiers"), &Modifiers, TEXT("host ask action:id? definition:object? definition_revision:int? > count:int modifiers:object definition_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_check"), &Check, TEXT("host ask action:id? definition:object? after:id? > value:bool count:int problems:array more:bool next:id?"));
}
