// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionLife.h"
#include "ESGValidation.h"
#include "Misc/ScopeExit.h"

namespace ESG::Dynamic
{
	/** Hand a local value to a condition: {"ask":"dynamic_value","value":{"read":"damage"},"at_least":10}. */
	static bool GiveValue(FESGContext& C, const FRow& A)
	{
		const auto V = A.TryGetField(TEXT("value"));
		if (!V) return C.Fail(TEXT("missing_value"));
		C.Output->SetField(TEXT("value"), V);
		return true;
	}

	// An author can publish IDs of its own for refusals. Everything else stays with the host.
	static FString PublicReason(const FRow& Build, const FString& Reason)
	{
		const auto* Public = Obj(Build, TEXT("public"));
		const auto* Names = Public ? Obj(*Public, TEXT("reasons")) : nullptr;
		if (Names && Names->HasField(Reason)) return Str(*Names, Reason);
		for (const TCHAR* Known : {TEXT("on_cooldown"), TEXT("no_charges"), TEXT("input_busy"), TEXT("no_targets"), TEXT("no_window"), TEXT("empty_choice")}) if (Reason == Known) return Reason;
		return TEXT("unavailable");
	}

	// A window that is open or will be. Its times are in the view, so the client sees by itself when to press.
	static const FRow* NextWindow(const FESGContext& C, const FString& Action)
	{
		const auto* Holder = FindRow(C, TEXT("holders"), C.Issuer);
		const auto* Windows = Holder ? Obj(*Holder, TEXT("windows")) : nullptr;
		if (Windows) for (const FString& Key : SortedKeys(*Windows)) if (const auto* Window = Obj(*Windows, Key); Str(*Window, TEXT("action")) == Action && C.Now < Int(*Window, TEXT("closes"))) return Window;
		return nullptr;
	}

	/** Use an action, look what happens and take everything back. */
	struct FTrial
	{
		TSharedPtr<FRow> Build;
		FList Commands;
		FString Refusal;
		bool bAccepted = false;
		int64 Targets = 0;
		/** Pulses that are still to come with this use. All of them are paid like the first one. */
		int64 Pulses = 1;

		/** A price that depends on something else than what was refused is still a price. Bind the steps and do not run them. */
		void ListRest(FESGContext& C, const FString& Key, const FList* Window)
		{
			const auto* S = FindRow(C, TEXT("activations"), Key);
			if (!Build || !S) return;
			Pulses = FMath::Max<int64>(1, NumberOf(*S, *Build, TEXT("pulses"), 1) - Int(*S, TEXT("ordinal")));
			FActionRun::FPrice Price(Commands);
			auto Rest = PulseRun(C, Key, Build.ToSharedRef(), Int(*S, TEXT("ordinal")) + 1);
			Rest.bDry = true;
			auto Seen = [&](const FString& Path) { return Commands.ContainsByPredicate([&](const FValue& V) { return Str(*AsRow(V), TEXT("path")) == Path; }); };
			const FString First = Window ? TEXT("window_costs") : TEXT("opening_costs");
			if (!Int(Rest.Activation(), TEXT("ordinal")) && !Seen(First)) Rest.List(Window ? *Window : Arr(*Build, *First), First, true, SelfAim(C, Key));
			if (!Seen(TEXT("costs"))) Rest.List(Arr(*Build, TEXT("costs")), TEXT("costs"), true, SelfAim(C, Key));
		}

		void Run(const FESGContext& Asker, const FRow& A, bool bGuest, bool bView)
		{
			const FString Name = Str(A, TEXT("activation"));
			// The trial has the steps of a plan of its own, or the twentieth action of a view would find none left. It works on
			// a view of the world, so nothing can stay behind.
			FESGContext C = Asker;
			C.Root = Share(*Asker.Root);
			C.Events.Reset();
			C.bPreview = true;
			// The host would settle this action. Whoever asked only learns what the caller lets through.
			FAuthor Author(C);
			C.Attempt([&]
			{
				FString Key = Name;
				TSharedPtr<FRow> Window;
				const FList* WindowCosts = nullptr;
				ON_SCOPE_EXIT { if (!bAccepted) ListRest(C, Key, WindowCosts); };
				if (Name.IsEmpty())
				{
					// An ID that nobody has. Another player may use any name for an action.
					Key = TEXT("quote");
					for (int32 I = 1; AnyActivation(C, Key); ++I) Key = FString::Printf(TEXT("quote_%d"), I);
					FChosen Chosen;
					if (!ChooseBuild(C, A, false, Chosen)) return false;
					Build = Chosen.Build;
					FString WindowKey;
					const auto* Follow = bView ? NextWindow(C, Str(A, TEXT("action"))) : FindWindow(C, A, C.Now, true, WindowKey);
					const auto* Input = Obj(*Build, TEXT("input"));
					if (!Follow && Input && Bool(*Input, TEXT("follow_only"))) return C.Fail(TEXT("no_window"));
					if (Follow) Window = Clone(*Follow);
					if (Window && Window->HasField(TEXT("costs"))) WindowCosts = &Arr(*Window, TEXT("costs"));
					auto Args = Clone(A);
					Args->SetStringField(TEXT("activation"), Key);
					for (const TCHAR* Field : {TEXT("ask"), TEXT("do"), TEXT("immediate"), TEXT("held_until")}) Args->RemoveField(Field);
					FActionRun::FPrice Price(Commands);
					if (!Admit(C, *Args, Chosen, WindowCosts, bGuest)) return false;
				}
				else Build = PinnedBuild(C, Key);
				if (!Build) return false;
				auto& S = ChangeRow(C, TEXT("activations"), Key);
				// The real roll belongs to the real pulse, also of an action that has begun. A price must not tell it. It has
				// a roll of its own, and always the same one, so a price on the screen does not flicker.
				S.SetNumberField(TEXT("seed"), FMath::FloorToDouble(C.RandomOf(TEXT("dynamic_quote|") + C.Issuer + TEXT("|") + Str(S, TEXT("action")) + TEXT("|") + Key) * 4294967296.));
				S.SetNumberField(TEXT("due"), FMath::Min(C.Now, Int(S, TEXT("due"))));
				Pulses = FMath::Max<int64>(1, NumberOf(S, *Build, TEXT("pulses"), 1) - Int(S, TEXT("ordinal")));
				const auto* Pending = Obj(S, TEXT("pending"));
				if (Pending && Pending->Values.Num()) { bAccepted = true; return false; }
				auto Args = MakeShared<FRow>();
				Args->SetNumberField(TEXT("ordinal"), Int(S, TEXT("ordinal")) + 1);
				for (const TCHAR* Field : {TEXT("candidates"), TEXT("event_point")}) if (const auto V = A.TryGetField(Field)) Args->SetField(Field, V);
				const bool bTargets = Bool(*Build, TEXT("targets")) && !A.HasField(TEXT("candidates")) && !Build->HasField(TEXT("target_question"));
				if (bTargets) { bAccepted = true; return false; }
				const int32 Before = C.Events.Num();
				FActionRun::FPrice Price(Commands);
				bAccepted = Beat(C, Key, *Args, EBeat::Settle);
				if (!bAccepted) return false;
				if (const auto* Open = FindRow(C, TEXT("activations"), Key)) Targets = Int(*Open, TEXT("reached"));
				for (int32 I = Before; I < C.Events.Num(); ++I)
					if (const auto* Row = AsRow(C.Events[I]); Row && Str(*Row, TEXT("event")) == TEXT("dynamic_pulse_settled")) Targets = FMath::Max(Targets, Int(*Row, TEXT("targets")));
				return false;
			}, Refusal);
			if (bAccepted) Refusal.Reset();
			bLive = C.bLiveQuestion;
		}
		bool bLive = false;

		/** The full price: what the start costs, and the first pulse once for each that is still to come. */
		FList FullPrice(bool& bMore) const
		{
			FList Once, Each, Out;
			for (const auto& V : Commands)
			{
				const auto& Row = *AsRow(V);
				const FString Path = Str(Row, TEXT("path"));
				if (Bool(Row, TEXT("cost"))) (Path == TEXT("opening_costs") || Path == TEXT("window_costs") ? Once : Each).Add(MakeShared<FJsonValueObject>(Clone(*Obj(Row, TEXT("command")))));
			}
			Out = Once;
			for (int64 I = 0; I < Pulses && Out.Num() <= 64 && Each.Num(); ++I) Out.Append(Each);
			bMore = Out.Num() > 64;
			if (bMore) Out.SetNum(64);
			return Out;
		}
	};

	/** What one use would cost and whether it would be accepted now. */
	static bool QuoteAction(FESGContext& C, const FRow& A)
	{
		const bool bGuest = IsGuest(C);
		const FString Name = Str(A, TEXT("activation"));
		if (C.IsProviderReentry()) return C.Fail(TEXT("recursive_action"));
		if (bGuest && (A.HasField(TEXT("definition")) || A.HasField(TEXT("candidates")) || A.HasField(TEXT("event_point")))) return C.Fail(TEXT("access_denied"));
		if (!Name.IsEmpty())
		{
			const auto* S = FindRow(C, TEXT("activations"), Name);
			if (!S || Str(*S, TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("activation_unavailable"));
			if (bGuest && Bool(*S, TEXT("hidden"))) return C.Fail(TEXT("private"));
		}
		FTrial Trial;
		Trial.Run(C, A, bGuest, false);
		C.bLiveQuestion |= Trial.bLive;
		// Effects that are due come first. Then the price can be asked again.
		if (IsNotNow(Trial.Refusal, true)) return C.Fail(Trial.Refusal);
		// An action that the host keeps to itself has no price for a player either.
		if (bGuest && Trial.Build && Str(*Trial.Build, TEXT("visible")) == TEXT("host")) return C.Fail(TEXT("private"));
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("value"), Trial.bAccepted);
		if (!Trial.bAccepted) C.Output->SetStringField(TEXT("reason"), bGuest ? (Trial.Build ? PublicReason(*Trial.Build, Trial.Refusal) : FString(TEXT("unavailable"))) : Trial.Refusal);
		bool bMore = false;
		C.Output->SetArrayField(TEXT("costs"), Trial.FullPrice(bMore));
		if (bMore) C.Output->SetBoolField(TEXT("more"), true);
		if (Trial.Build) C.Output->SetNumberField(TEXT("pulses"), Trial.Pulses);
		if (bGuest) return true;
		C.Output->SetNumberField(TEXT("commands"), Trial.Commands.Num());
		C.Output->SetNumberField(TEXT("targets"), Trial.Targets);
		if (Trial.Commands.Num() <= 64) C.Output->SetArrayField(TEXT("steps"), Trial.Commands);
		return true;
	}

	/** A player must not learn of an action that the host keeps to itself, also not as the next one of a window or a press. */
	static bool IsHidden(const FESGContext& C, const FString& Action)
	{
		const auto* Known = FindRow(C, TEXT("definitions"), Action);
		const auto* Body = Known ? Obj(*Known, TEXT("definition")) : nullptr;
		return Body && Str(*Body, TEXT("visible")) == TEXT("host");
	}

	/** Everything that a player's own screen needs: running actions, cooldowns, charges, windows, a waiting press and
	 * open drafts. Every time is absolute, so nothing here changes with the clock alone. The client counts the
	 * charges itself: charges_max - ceil((full_at - now) / recharge_ms). */
	static bool ViewActions(FESGContext& C, const FRow& A)
	{
		if (!IdList(A, TEXT("actions")) || Arr(A, TEXT("actions")).Num() > 32) return C.Fail(TEXT("invalid_view"));
		auto Open = MakeShared<FRow>(), Ready = MakeShared<FRow>(), Slots = MakeShared<FRow>(), Windows = MakeShared<FRow>(), Drafts = MakeShared<FRow>();
		TSet<FString> Busy;
		if (const auto* Rows = Family(C, TEXT("activations")))
			for (const auto& Pair : Rows->Values)
			{
				const auto& S = *AsRow(Pair.Value);
				if (Str(S, TEXT("issuer")) != C.Issuer || Str(S, TEXT("phase")) != TEXT("active")) continue;
				const auto Build = FindBuild(C, Str(S, TEXT("build")));
				if (!Build || Bool(S, TEXT("hidden"))) continue;
				auto& Row = Ensure(*Open, FString(*Pair.Key));
				for (const TCHAR* Field : {TEXT("action"), TEXT("phase"), TEXT("revision"), TEXT("ordinal"), TEXT("due"), TEXT("held_until"), TEXT("expires"), TEXT("linger_until"), TEXT("started_at"), TEXT("sequence"),
					TEXT("input_slot"), TEXT("accepted")}) if (const auto V = S.TryGetField(Field)) Row.SetField(Field, V);
				Row.SetNumberField(TEXT("pulses"), NumberOf(S, *Build, TEXT("pulses"), 1));
				if (const auto* Hold = Obj(*Build, TEXT("hold")); Hold && Arr(*Hold, TEXT("levels")).Num()) Row.SetArrayField(TEXT("levels"), Arr(*Hold, TEXT("levels")));
				const auto* Pending = Obj(S, TEXT("pending"));
				if (S.HasField(TEXT("open")) || (Pending && Pending->Values.Num())) Row.SetBoolField(TEXT("waiting"), true);
				Busy.Add(Str(S, TEXT("action")));
			}
		TArray<FString> Names;
		for (const auto& V : Arr(A, TEXT("actions"))) Names.Add(V->AsString());
		if (!A.HasField(TEXT("actions")))
			if (const auto* Rows = Family(C, TEXT("cached")))
			{
				const FString Prefix = C.Issuer + TEXT("|");
				for (const FString& Key : SortedKeys(*Rows)) if (Key.StartsWith(Prefix, ESearchCase::CaseSensitive) && Names.Num() < 32) Names.Add(Key.Mid(Prefix.Len()));
			}
		for (const FString& Name : Names)
		{
			FRow Use;
			Use.SetStringField(TEXT("action"), Name);
			// The build that a start would take now, so a new ring or a new definition shows at once.
			FESGContext Look = C;
			Look.Root = Share(*C.Root);
			TSharedPtr<FRow> Build;
			FString Refusal;
			{
				FAuthor Author(Look);
				FChosen Chosen;
				if (Look.Attempt([&] { return ChooseBuild(Look, Use, false, Chosen); }, Refusal)) Build = Chosen.Build;
			}
			C.bLiveQuestion |= Look.bLiveQuestion;
			if (!Build)
			{
				// Nobody can start an action whose upgrades do not fit together.
				if (A.HasField(TEXT("actions")) && FindRow(C, TEXT("definitions"), Name) && !IsHidden(C, Name))
				{
					if (IsNotNow(Refusal, false)) Ensure(*Ready, Name).SetBoolField(TEXT("untested"), true);
					else Ensure(*Ready, Name).SetStringField(TEXT("blocked"), TEXT("unavailable"));
				}
				continue;
			}
			if (Str(*Build, TEXT("visible")) == TEXT("host")) continue;
			auto& Row = Ensure(*Ready, Name);
			const FString Kind = Str(*Build, TEXT("scope"), TEXT("owner"));
			if (Kind == TEXT("owner"))
			{
				const auto* Memory = SeeMemory(C, TEXT("owner|") + C.Issuer + TEXT("|") + Str(*Build, TEXT("memory_key"), Name));
				const auto State = ReadinessOf(C, *Build, Memory);
				if (Build->HasField(TEXT("cooldown"))) Row.SetNumberField(TEXT("ready_at"), State.ReadyAt);
				if (State.Max)
				{
					Row.SetNumberField(TEXT("charges_max"), State.Max);
					Row.SetNumberField(TEXT("full_at"), State.FullAt);
					Row.SetNumberField(TEXT("recharge_ms"), Int(*Obj(*Build, TEXT("charges")), TEXT("recharge_ms"), Memory ? Int(*Memory, TEXT("recharge_ms"), 1) : 1));
				}
			}
			if (Busy.Contains(Name)) Row.SetBoolField(TEXT("running"), true);
			if (A.HasField(TEXT("actions")))
			{
				// Asked by name, so try it. Cooldowns are times above, everything else has a public reason.
				FTrial Trial;
				Trial.Run(C, Use, true, true);
				C.bLiveQuestion |= Trial.bLive;
				const FString& Why = Trial.Refusal;
				// Without its inputs or its machine nobody can say what will happen.
				if (Why == TEXT("missing_input") || Why == TEXT("invalid_scope") || IsNotNow(Why, false)) Row.SetBoolField(TEXT("untested"), true);
				else if (!Trial.bAccepted && Why != TEXT("on_cooldown") && Why != TEXT("no_charges")) Row.SetStringField(TEXT("blocked"), PublicReason(*Build, Why));
			}
			if (const auto* Public = Obj(*Build, TEXT("public")))
			{
				if (const auto* Values = Obj(*Public, TEXT("values"))) Row.SetObjectField(TEXT("values"), Clone(*Values));
				if (Public->HasField(TEXT("tags"))) Row.SetField(TEXT("tags"), Public->TryGetField(TEXT("tags")));
			}
		}
		if (const auto* Holder = FindRow(C, TEXT("holders"), C.Issuer))
		{
			if (const auto* Known = Obj(*Holder, TEXT("inputs")))
				for (const auto& Pair : Known->Values)
				{
					const auto& Slot = *AsRow(Pair.Value);
					auto& Row = Ensure(*Slots, FString(*Pair.Key));
					Row.SetNumberField(TEXT("generation"), Int(Slot, TEXT("epoch")));
					Row.SetNumberField(TEXT("sequence"), Int(Slot, TEXT("sequence")));
					if (Open->HasField(Str(Slot, TEXT("activation")))) Row.SetStringField(TEXT("activation"), Str(Slot, TEXT("activation")));
					if (const auto* Buffer = Obj(Slot, TEXT("buffer")); Buffer && C.Now < Int(*Buffer, TEXT("until")) && !IsHidden(C, Str(*Obj(*Buffer, TEXT("args")), TEXT("action"))))
					{
						Row.SetStringField(TEXT("queued"), Str(*Obj(*Buffer, TEXT("args")), TEXT("action")));
						Row.SetNumberField(TEXT("queued_until"), Int(*Buffer, TEXT("until")));
					}
				}
			if (const auto* Known = Obj(*Holder, TEXT("windows")))
				for (const auto& Pair : Known->Values)
				{
					const auto& Window = *AsRow(Pair.Value);
					if (C.Now >= Int(Window, TEXT("closes")) || IsHidden(C, Str(Window, TEXT("action")))) continue;
					auto& Row = Ensure(*Windows, FString(*Pair.Key));
					for (const TCHAR* Field : {TEXT("window"), TEXT("action"), TEXT("slot"), TEXT("opens"), TEXT("closes")}) if (const auto V = Window.TryGetField(Field)) Row.SetField(Field, V);
				}
		}
		if (const auto* Rows = Family(C, TEXT("drafts")))
			for (const auto& Pair : Rows->Values)
			{
				const auto& Draft = *AsRow(Pair.Value);
				if (Str(Draft, TEXT("owner")) != C.Issuer || Draft.HasField(TEXT("closed_at")) || (Draft.HasField(TEXT("until")) && C.Now >= Int(Draft, TEXT("until")))) continue;
				auto& Row = Ensure(*Drafts, FString(*Pair.Key));
				for (const TCHAR* Field : {TEXT("choices"), TEXT("revision"), TEXT("until"), TEXT("picks"), TEXT("rerolls")}) if (const auto V = Draft.TryGetField(Field)) Row.SetField(Field, V);
			}
		C.Output = MakeShared<FRow>();
		C.Output->SetObjectField(TEXT("running"), Open);
		C.Output->SetObjectField(TEXT("ready"), Ready);
		C.Output->SetObjectField(TEXT("slots"), Slots);
		C.Output->SetObjectField(TEXT("windows"), Windows);
		C.Output->SetObjectField(TEXT("drafts"), Drafts);
		return true;
	}

	/** Lasting cues that this viewer may see. A late joiner starts these and nothing that is over. */
	static bool ViewCues(FESGContext& C, const FRow&)
	{
		auto List = MakeShared<FRow>();
		if (const auto* Rows = Family(C, TEXT("activations")))
			for (const auto& Pair : Rows->Values)
			{
				const auto& S = *AsRow(Pair.Value);
				const auto* Shown = Bool(S, TEXT("hidden")) ? nullptr : Obj(S, TEXT("cues"));
				const auto Build = Shown ? FindBuild(C, Str(S, TEXT("build"))) : nullptr;
				const auto* Cues = Build ? Obj(*Build, TEXT("cues")) : nullptr;
				if (!Cues) continue;
				const bool bMine = Str(S, TEXT("issuer")) == C.Issuer;
				for (const auto& Cue : Shown->Values)
				{
					const auto* Row = Obj(*Cues, FString(*Cue.Key));
					const FString Audience = Row ? Str(*Row, TEXT("audience"), TEXT("all")) : FString(TEXT("host"));
					if (Audience != TEXT("all") && Audience != (bMine ? TEXT("owner") : TEXT("others"))) continue;
					auto& Out = Ensure(*List, FString(*Pair.Key) + TEXT("_") + FString(*Cue.Key));
					Out.SetStringField(TEXT("cue"), Cue.Key);
					Out.SetStringField(TEXT("action"), Str(S, TEXT("action")));
					Out.SetStringField(TEXT("owner"), Str(S, TEXT("issuer")));
					Out.SetNumberField(TEXT("since"), Int(*AsRow(Cue.Value), TEXT("since")));
					for (const TCHAR* Field : {TEXT("surface"), TEXT("location")}) if (const auto V = Row->TryGetField(Field)) Out.SetField(Field, V);
					if (Row->HasTypedField<EJson::Number>(TEXT("magnitude"))) Out.SetField(TEXT("magnitude"), Row->TryGetField(TEXT("magnitude")));
				}
			}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), List->Values.Num());
		C.Output->SetObjectField(TEXT("cues"), List);
		return true;
	}
}

void RegisterESGActionDrafts();
void RegisterESGActionViews()
{
	RegisterESGActionDrafts();
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_value"), &GiveValue, TEXT("ask value:any > value:any"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_quote"), &QuoteAction, TEXT("live action:id? activation:id? definition:object? with:object? candidates:object? event_point:object? holder:id? scope_generation:count? scopes:object? > value:bool reason:text? costs:array pulses:int? more:bool? commands:int? targets:int? steps:array?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_view"), &ViewActions, TEXT("view actions:ids? > running:object ready:object slots:object windows:object drafts:object"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_cues"), &ViewCues, TEXT("view > count:int cues:object"));
}
