// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionLife.h"
#include "ESGOpening.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static bool IsRunning(const FRow* S) { return S && Str(*S, TEXT("phase")) == TEXT("active"); }

	// The host resolves what the world decides. A guest only says what it wants to do.
	static bool HasHostFields(const FRow& A)
	{
		for (const TCHAR* Field : {TEXT("definition"), TEXT("seed"), TEXT("candidates"), TEXT("event_point"), TEXT("trace")}) if (A.HasField(Field)) return true;
		return Bool(A, TEXT("immediate"));
	}

	/** A slot of a player: which action holds it, the last sequence and a press that waits. */
	static const FRow* FindSlot(const FESGContext& C, const FString& Slot)
	{
		const auto* Holder = FindRow(C, TEXT("holders"), C.Issuer);
		const auto* Slots = Holder ? Obj(*Holder, TEXT("inputs")) : nullptr;
		return Slots ? Obj(*Slots, Slot) : nullptr;
	}
	static FRow& ChangeSlot(FESGContext& C, const FString& Slot) { return Ensure(Ensure(ChangeRow(C, TEXT("holders"), C.Issuer), TEXT("inputs")), Slot); }

	static void TellDropped(FESGContext& C, const FString& Action, const FString& Activation, const FString& Slot, const FString& Reason)
	{
		auto Payload = MakeShared<FRow>();
		Payload->SetStringField(TEXT("subject"), Action);
		Payload->SetStringField(TEXT("activation"), Activation);
		Payload->SetStringField(TEXT("owner"), C.Issuer);
		if (!Slot.IsEmpty()) Payload->SetStringField(TEXT("slot"), Slot);
		Payload->SetStringField(TEXT("reason"), Reason);
		C.EmitOwned(TEXT("dynamic_press_dropped"), Payload);
	}
	void DropBuffer(FESGContext& C, const FString& Slot, const FString& Reason)
	{
		const auto* Row = FindSlot(C, Slot);
		const auto* Buffer = Row ? Obj(*Row, TEXT("buffer")) : nullptr;
		if (!Buffer) return;
		const auto& Args = *Obj(*Buffer, TEXT("args"));
		const FString Action = Str(Args, TEXT("action")), Activation = Str(Args, TEXT("activation"));
		ChangeSlot(C, Slot).RemoveField(TEXT("buffer"));
		TellDropped(C, Action, Activation, Slot, Reason);
	}

	void DropPresses(FESGContext& C, const FString& Reason)
	{
		const auto* Holder = FindRow(C, TEXT("holders"), C.Issuer);
		if (!Holder) return;
		if (Holder->HasField(TEXT("windows"))) ChangeRow(C, TEXT("holders"), C.Issuer).RemoveField(TEXT("windows"));
		Holder = FindRow(C, TEXT("holders"), C.Issuer);
		if (const auto* Slots = Obj(*Holder, TEXT("inputs"))) for (const FString& Slot : SortedKeys(*Slots)) DropBuffer(C, Slot, Reason);
	}

	FString HolderOf(const FESGContext& C, const FString& Slot)
	{
		const auto* Row = FindSlot(C, Slot);
		return Row ? Str(*Row, TEXT("activation")) : FString();
	}

	FString LetGo(FESGContext& C, const FString& Key)
	{
		auto& S = ChangeRow(C, TEXT("activations"), Key);
		const FString Slot = Str(S, TEXT("input_slot"));
		S.SetNumberField(TEXT("held_until"), 0);
		S.RemoveField(TEXT("input_slot"));
		S.RemoveField(TEXT("input_generation"));
		if (Slot.IsEmpty() || !HolderOf(C, Slot).Equals(Key, ESearchCase::CaseSensitive)) return {};
		ChangeSlot(C, Slot).RemoveField(TEXT("activation"));
		return Slot;
	}

	/** Settle what the player owes before a press may take over a slot. */
	static bool Prepay(FESGContext& C, const FString& Key)
	{
		// Only a press that can be paid may interrupt. Try the price and take it back.
		const auto Build = PinnedBuild(C, Key);
		if (!Build) return false;
		auto Run = PulseRun(C, Key, Build.ToSharedRef(), 1);
		FAim Self;
		Self.Target = C.Issuer;
		FString Refusal;
		bool bPaid = false;
		C.Attempt([&] { bPaid = Run.List(Arr(*Build, TEXT("costs")), TEXT("costs"), true, Self); return false; }, Refusal);
		return bPaid || C.Fail(Refusal);
	}

	static bool StartNow(FESGContext& C, const FRow& A, const FChosen& Chosen, const FList* WindowCosts, const FString& Interrupted, bool bGuest)
	{
		const FString Key = Str(A, TEXT("activation")), Slot = Str(A, TEXT("input_slot"));
		if (!Interrupted.IsEmpty())
		{
			// The button goes to this press, not to an older one that waited for it.
			DropBuffer(C, Slot, TEXT("replaced"));
			if (!End(C, Interrupted, TEXT("cancelled"), TEXT("interrupted"), true, false)) return false;
			Settle(C, Interrupted);
			if (!C.Error.IsEmpty()) return false;
		}
		if (!Admit(C, A, Chosen, WindowCosts, bGuest)) return false;
		if (!Slot.IsEmpty())
		{
			auto& Row = ChangeSlot(C, Slot);
			// A new connection may count from one again.
			const bool bSame = Int(Row, TEXT("epoch")) == Int(A, TEXT("input_generation"));
			Row.SetNumberField(TEXT("sequence"), bSame ? FMath::Max(Int(A, TEXT("sequence")), Int(Row, TEXT("sequence"))) : Int(A, TEXT("sequence")));
			Row.SetNumberField(TEXT("epoch"), Int(A, TEXT("input_generation")));
			Row.SetStringField(TEXT("activation"), Key);
		}
		if (!Interrupted.IsEmpty() && !Prepay(C, Key)) return false;
		if (Bool(A, TEXT("immediate")))
		{
			auto First = MakeShared<FRow>();
			First->SetNumberField(TEXT("ordinal"), Int(A, TEXT("ordinal"), 1));
			for (const TCHAR* Field : {TEXT("candidates"), TEXT("event_point")}) if (const auto V = A.TryGetField(Field)) First->SetField(Field, V);
			if (!Beat(C, Key, *First, EBeat::Settle)) return false;
		}
		return C.Error.IsEmpty();
	}

	/** Let a finished action leave and answer. The trace of the last beat goes out with this reply only. */
	static bool Close(FESGContext& C, const FString& Key)
	{
		if (!C.Error.IsEmpty()) return false;
		const auto* S = FindRow(C, TEXT("activations"), Key);
		const bool bTrace = S && S->HasField(TEXT("reactions")) && !C.bResolvedIntent && !C.VisibleQuestions;
		const FList Trace = bTrace ? Arr(*S, TEXT("reactions")) : FList();
		const bool bCut = bTrace && Bool(*S, TEXT("truncated"));
		Settle(C, Key);
		if (!C.Error.IsEmpty() || !WriteView(C, Key)) return false;
		if (bTrace)
		{
			C.Output->SetArrayField(TEXT("reactions"), Trace);
			C.Output->SetBoolField(TEXT("truncated"), bCut);
		}
		return true;
	}

	bool StartBuffered(FESGContext& C, const FString& Slot)
	{
		const auto* Row = FindSlot(C, Slot);
		const auto* Buffer = Row ? Obj(*Row, TEXT("buffer")) : nullptr;
		if (!Buffer) return true;
		// It waits for the action that holds the button now, whoever else has just ended.
		if (const auto* Holding = FindRow(C, TEXT("activations"), HolderOf(C, Slot)); IsRunning(Holding)) return true;
		const auto Press = Clone(*Buffer);
		const auto& A = *Obj(*Press, TEXT("args"));
		const bool bLease = A.HasField(TEXT("held_until")), bOver = bLease && C.Now >= Int(A, TEXT("held_until"));
		if (C.Now >= Int(*Press, TEXT("until"))) { DropBuffer(C, Slot, TEXT("press_expired")); return true; }
		if (Bool(*Press, TEXT("hold")) && bOver) { DropBuffer(C, Slot, TEXT("not_held")); return true; }
		ChangeSlot(C, Slot).RemoveField(TEXT("buffer"));
		FString Refusal;
		// The press that waited is a request of its own. If it fails, the action before it still ended.
		if (C.Attempt([&]
		{
			FAuthor Author(C);
			FChosen Chosen;
			auto Args = Clone(A);
			// A lease that ran out while a tap waited does not matter for a tap.
			if (bOver) Args->RemoveField(TEXT("held_until"));
			Args->RemoveField(TEXT("definition_revision"));
			Args->RemoveField(TEXT("input_revision"));
			if (!ChooseBuild(C, *Args, false, Chosen) || !StartNow(C, *Args, Chosen, Press->HasField(TEXT("costs")) ? &Arr(*Press, TEXT("costs")) : nullptr, FString(), Bool(*Press, TEXT("guest")))) return false;
			Settle(C, Str(*Args, TEXT("activation")));
			return C.Error.IsEmpty();
		}, Refusal)) return true;
		if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
		ChangeSlot(C, Slot).SetObjectField(TEXT("buffer"), Press);
		DropBuffer(C, Slot, Refusal);
		return true;
	}

	const FRow* FindWindow(FESGContext& C, const FRow& A, int64 At, bool bAnySlot, FString& Key)
	{
		const auto* Holder = FindRow(C, TEXT("holders"), C.Issuer);
		const auto* Windows = Holder ? Obj(*Holder, TEXT("windows")) : nullptr;
		const FString Name = Str(A, TEXT("follow"));
		if (Windows)
			for (const FString& Each : SortedKeys(*Windows))
			{
				const auto& Window = *Obj(*Windows, Each);
				if (Str(Window, TEXT("action")) != Str(A, TEXT("action")) || (!Name.IsEmpty() && Str(Window, TEXT("window")) != Name) || At < Int(Window, TEXT("opens")) || At >= Int(Window, TEXT("closes")) ||
					(!bAnySlot && Window.HasField(TEXT("slot")) && Str(Window, TEXT("slot")) != Str(A, TEXT("input_slot")))) continue;
				Key = Each;
				return &Window;
			}
		if (!Name.IsEmpty()) C.Fail(TEXT("window_closed"));
		return nullptr;
	}

	// What an event of the world means for this action. Without a held button a restart changes nothing for it.
	static FString PolicyOf(const FRow& S, const FRow& Build, const FString& Event)
	{
		return PolicyFor(Build, *Event, Event == TEXT("swap") ? TEXT("cancel") : Event == TEXT("restore") && !Int(S, TEXT("held_until")) ? TEXT("keep") : TEXT("release"));
	}

	bool EndFor(FESGContext& C, const FString& Key, const FString& Event)
	{
		const auto Build = PinnedBuild(C, Key);
		if (!Build) return false;
		const auto& S = *FindRow(C, TEXT("activations"), Key);
		const FString Policy = PolicyOf(S, *Build, Event);
		if (Policy != TEXT("keep")) return End(C, Key, Policy == TEXT("cancel") ? TEXT("cancelled") : TEXT("released"), Event);
		// Only a player who is here holds a button. Another weapon in the hand changes nothing about that.
		const bool bButton = Event != TEXT("swap") && (Event != TEXT("restore") || Int(S, TEXT("held_until")));
		return !bButton || StartBuffered(C, LetGo(C, Key));
	}

	bool EndOrOwe(FESGContext& C, const FString& Key, const FString& Event, FString& Refusal, bool bAlone, bool bOpening)
	{
		if (!C.Attempt([&] { return EndFor(C, Key, Event); }, Refusal))
		{
			if (IsNotNow(Refusal, bAlone) && !(bOpening && IsNotNow(Refusal, true))) return C.Fail(Refusal);
			const auto& S = *FindRow(C, TEXT("activations"), Key);
			const auto Build = FindBuild(C, Str(S, TEXT("build")));
			const bool bCancel = Build && PolicyOf(S, *Build, Event) == TEXT("cancel");
			SetAside(C, Key, Build ? TEXT("end") : TEXT("build"), bCancel ? TEXT("cancelled") : TEXT("released"), Event, Refusal);
			// It still has to end. The player can press the button again meanwhile.
			if (!StartBuffered(C, LetGo(C, Key))) return false;
		}
		Settle(C, Key);
		return C.Error.IsEmpty();
	}

	/** Nobody holds a button of an older connection or one whose lease is over. What it held ends before the next press,
	 * and a press that waited for it comes first. */
	static bool FreeSlot(FESGContext& C, const FString& Slot, bool bGone)
	{
		const FString Holding = HolderOf(C, Slot);
		const auto* S = FindRow(C, TEXT("activations"), Holding);
		const bool bOver = IsRunning(S) && Int(*S, TEXT("held_until")) && C.Now >= Int(*S, TEXT("held_until"));
		FString Refusal;
		return !IsRunning(S) || (!bGone && !bOver) || EndOrOwe(C, Holding, bGone ? TEXT("disconnect") : TEXT("lease"), Refusal);
	}

	/** The press has to wait for the action that holds its button. Whoever sent it is remembered with it. */
	static bool QueuePress(FESGContext& C, const FRow& A, const FRow& Build, const FRow* Window, const FString& WindowKey, int64 Pressed, bool bGuest)
	{
		const FString Action = Str(A, TEXT("action")), Key = Str(A, TEXT("activation")), Slot = Str(A, TEXT("input_slot"));
		const auto* Input = Obj(Build, TEXT("input"));
		const auto* Before = Obj(*FindSlot(C, Slot), TEXT("buffer"));
		// The first press waits, or the last one, as the action declares.
		if (Before && (Window || Str(*Input, TEXT("conflict")) == TEXT("queue")) && C.Now < Int(*Before, TEXT("until"))) return C.Fail(TEXT("input_busy"));
		if (!Id(Key) || AnyActivation(C, Key)) return C.Fail(TEXT("invalid_activation"));
		auto Args = Clone(A);
		for (const TCHAR* Field : {TEXT("do"), TEXT("follow"), TEXT("pressed_at")}) Args->RemoveField(Field);
		if (Json(*Args).Len() > 16384) return C.Fail(TEXT("invalid_input"));
		// It starts in the plan of somebody else. What this player may not send is refused now.
		FRow Checked;
		if (!TakeInputs(C, *Args, Build, Checked, bGuest)) return false;
		if (Window) Args->SetStringField(TEXT("follows"), Str(*Window, TEXT("activation")));
		const int64 Room = Pressed + (Input ? Int(*Input, TEXT("buffer_ms"), 300) : 300), Last = Window ? FMath::Max(Room, Int(*Window, TEXT("closes"))) : Room;
		DropBuffer(C, Slot, TEXT("replaced"));
		auto& Row = ChangeSlot(C, Slot);
		Row.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		auto& Buffer = Ensure(Row, TEXT("buffer"));
		Buffer.SetObjectField(TEXT("args"), Args);
		Buffer.SetNumberField(TEXT("pressed_at"), Pressed);
		Buffer.SetNumberField(TEXT("until"), Last);
		if (bGuest) Buffer.SetBoolField(TEXT("guest"), true);
		if (Input && Bool(*Input, TEXT("hold"))) Buffer.SetBoolField(TEXT("hold"), true);
		if (Window && Window->HasField(TEXT("costs"))) Buffer.SetField(TEXT("costs"), Window->TryGetField(TEXT("costs")));
		if (Window) Ensure(ChangeRow(C, TEXT("holders"), C.Issuer), TEXT("windows")).RemoveField(WindowKey);
		auto Payload = MakeShared<FRow>();
		Payload->SetStringField(TEXT("subject"), Action);
		Payload->SetStringField(TEXT("activation"), Key);
		Payload->SetStringField(TEXT("owner"), C.Issuer);
		Payload->SetStringField(TEXT("slot"), Slot);
		Payload->SetNumberField(TEXT("until"), Last);
		C.EmitOwned(TEXT("dynamic_press_queued"), Payload);
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("activation"), Key);
		C.Output->SetStringField(TEXT("action"), Action);
		C.Output->SetNumberField(TEXT("until"), Last);
		return C.Error.IsEmpty();
	}

	/** Decide what a press does: start, wait for the button or interrupt. Outcome says which. */
	static bool TakePress(FESGContext& C, const FRow& A, bool bGuest, FString& Outcome)
	{
		const FString Slot = Str(A, TEXT("input_slot"));
		AdoptHolder(C, C.Issuer);
		FChosen Chosen;
		if (!ChooseBuild(C, A, false, Chosen)) return false;
		const auto* Input = Obj(*Chosen.Build, TEXT("input"));
		int64 Pressed = C.Now;
		if (A.HasField(TEXT("pressed_at")))
		{
			// The clocks of two machines differ a little. A press from the future is one from now.
			Pressed = FMath::Min(C.Now, Int(A, TEXT("pressed_at")));
			const int64 Room = Input ? Int(*Input, TEXT("buffer_ms"), 300) : 300;
			if (C.Now - Pressed > FMath::Max<int64>(Room, 1000) || Int(A, TEXT("pressed_at")) > C.Now + 1000) return C.Fail(TEXT("press_expired"));
		}
		FString WindowKey;
		const auto* Follow = FindWindow(C, A, Pressed, false, WindowKey);
		if (!C.Error.IsEmpty()) return false;
		if (!Follow && Input && Bool(*Input, TEXT("follow_only"))) return C.Fail(TEXT("no_window"));
		const TSharedPtr<FRow> Window = Follow ? TSharedPtr<FRow>(Clone(*Follow)) : nullptr;
		FString Interrupted;
		if (A.HasField(TEXT("input_slot")))
		{
			if (!Id(Slot) || !Positive(A, TEXT("input_generation")) || !Positive(A, TEXT("sequence"), 0, Largest)) return C.Fail(TEXT("invalid_input"));
			const auto* Known = FindSlot(C, Slot);
			const int64 Epoch = Int(A, TEXT("input_generation")), Before = Known ? Int(*Known, TEXT("epoch")) : 0;
			if (Epoch < Before || (Epoch == Before && Int(A, TEXT("sequence")) <= Int(*Known, TEXT("sequence")))) return C.Fail(TEXT("stale_input"));
			if (Epoch != Before) DropBuffer(C, Slot, TEXT("disconnect"));
			if (!FreeSlot(C, Slot, Epoch != Before)) return false;
			const FString Holding = HolderOf(C, Slot);
			if (IsRunning(FindRow(C, TEXT("activations"), Holding)))
			{
				const auto Build = PinnedBuild(C, Holding);
				if (!Build) return false;
				const auto& Current = *FindRow(C, TEXT("activations"), Holding);
				const auto* Other = Obj(*Build, TEXT("input"));
				const int64 Since = C.Now - Int(Current, TEXT("started_at"));
				const bool bOpen = Since >= NumberOf(Current, *Build, TEXT("input.from_ms"), 0) && Since < NumberOf(Current, *Build, TEXT("input.until_ms"), MAX_int64);
				FString Policy = Input ? Str(*Input, TEXT("conflict"), TEXT("reject")) : FString(TEXT("reject"));
				if (Window) Policy = Bool(*Window, TEXT("interrupt")) ? TEXT("interrupt") : TEXT("queue");
				if (Policy == TEXT("reject") || (!bOpen && !Window)) return C.Fail(TEXT("input_busy"));
				if (Policy != TEXT("interrupt"))
				{
					Outcome = TEXT("queued");
					return QueuePress(C, A, *Chosen.Build, Window.Get(), WindowKey, Pressed, bGuest);
				}
				const int64 Mine = Input ? Int(*Input, TEXT("priority")) : 0, Theirs = Other ? Int(*Other, TEXT("priority")) : 0;
				if (!Window && ((Other && Bool(*Other, TEXT("locked"))) || Mine < Theirs)) return C.Fail(TEXT("input_busy"));
				Interrupted = Holding;
			}
		}
		auto Args = MakeShared<FRow>(A);
		if (Window)
		{
			Args->SetStringField(TEXT("follows"), Str(*Window, TEXT("activation")));
			Ensure(ChangeRow(C, TEXT("holders"), C.Issuer), TEXT("windows")).RemoveField(WindowKey);
		}
		Outcome = !Interrupted.IsEmpty() ? TEXT("interrupted") : Window ? TEXT("followed") : TEXT("started");
		return StartNow(C, *Args, Chosen, Window && Window->HasField(TEXT("costs")) ? &Arr(*Window, TEXT("costs")) : nullptr, Interrupted, bGuest);
	}

	static bool StartAction(FESGContext& C, const FRow& A)
	{
		if (C.IsProviderReentry()) return C.Fail(TEXT("recursive_action"));
		if (C.bResolvedIntent && HasHostFields(A)) return C.Fail(TEXT("access_denied"));
		if (!Id(Str(A, TEXT("action"))) || !OptionalFields(A, EJson::Boolean, {TEXT("trace"), TEXT("immediate")}) || !OptionalIntegers(A, {TEXT("seed")}, MIN_int32, MAX_uint32)) return C.Fail(TEXT("invalid_action"));
		if ((A.HasField(TEXT("held_until")) && !ValidLease(C.Now, Int(A, TEXT("held_until")))) || !OptionalIds(A, {TEXT("follow")}) || !OptionalIntegers(A, {TEXT("pressed_at")}, 0)) return C.Fail(TEXT("invalid_input"));
		FString Outcome;
		{
			const bool bGuest = C.bResolvedIntent;
			FAuthor Author(C);
			if (!TakePress(C, A, bGuest, Outcome)) return false;
		}
		// A press that waits has no row to show yet.
		if (Outcome != TEXT("queued") && !Close(C, Str(A, TEXT("activation")))) return false;
		C.Output->SetStringField(TEXT("outcome"), Outcome);
		return true;
	}

	// The build as it would start now, without a row.
	static bool PreviewAction(FESGContext& C, const FRow& A)
	{
		if (C.IsProviderReentry()) return C.Fail(TEXT("recursive_action"));
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		if (!Id(Str(A, TEXT("action")))) return C.Fail(TEXT("invalid_action"));
		FChosen Chosen;
		if (!ChooseBuild(C, A, true, Chosen)) return false;
		C.Output = Clone(*Chosen.Build);
		C.Output->Values.Append(Chosen.Report->Values);
		C.Output->SetNumberField(TEXT("input_revision"), Chosen.Inputs);
		C.Output->SetNumberField(TEXT("definition_revision"), Chosen.Definition);
		return true;
	}

	/** Common checks of every command for one activation. bInput is for commands of the button itself: they have to come
	 * from the connection that still holds it. Everything else only must not name another generation than the action has. */
	static bool Open(FESGContext& C, const FRow& A, bool bHost, bool bInput)
	{
		const FString Key = Str(A, TEXT("activation"));
		const auto* S = AnyActivation(C, Key);
		if (!S || Str(*S, TEXT("issuer")) != C.Issuer || (IsGuest(C) && Bool(*S, TEXT("hidden")))) return C.Fail(TEXT("activation_unavailable"));
		if (C.IsProviderReentry()) return C.Fail(TEXT("recursive_action"));
		if (C.bResolvedIntent && bHost) return C.Fail(TEXT("access_denied"));
		if (Str(*S, TEXT("phase")) != TEXT("active") || (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Int(*S, TEXT("revision")))) return C.Fail(TEXT("activation_changed"));
		AdoptActivation(C, Key);
		S = FindRow(C, TEXT("activations"), Key);
		if (!S) return C.Fail(TEXT("activation_unavailable"));
		if (bInput && S->HasField(TEXT("input_slot")))
		{
			const auto* Slot = FindSlot(C, Str(*S, TEXT("input_slot")));
			if (!Slot || Str(*Slot, TEXT("activation")) != Key || Int(A, TEXT("input_generation")) != Int(*Slot, TEXT("epoch"))) return C.Fail(TEXT("stale_input"));
		}
		else if (A.HasField(TEXT("input_generation")) && S->HasField(TEXT("input_generation")) && Int(A, TEXT("input_generation")) != Int(*S, TEXT("input_generation"))) return C.Fail(TEXT("stale_input"));
		auto& Row = ChangeRow(C, TEXT("activations"), Key);
		Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
		return true;
	}
	static bool ReadStatus(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation"));
		const auto* S = AnyActivation(C, Key);
		if (!S || Str(*S, TEXT("issuer")) != C.Issuer || (IsGuest(C) && Bool(*S, TEXT("hidden")))) return C.Fail(TEXT("activation_unavailable"));
		return WriteView(C, Key);
	}

	static bool SettlePulse(FESGContext& C, const FRow& A) { return Open(C, A, true, false) && Beat(C, Str(A, TEXT("activation")), A, EBeat::Settle) && Close(C, Str(A, TEXT("activation"))); }
	static bool RejectPulse(FESGContext& C, const FRow& A) { return Open(C, A, true, false) && Beat(C, Str(A, TEXT("activation")), A, EBeat::Deny) && Close(C, Str(A, TEXT("activation"))); }

	static bool SetTargets(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation"));
		if (!Open(C, A, true, false)) return false;
		const auto Build = PinnedBuild(C, Key);
		if (!Build) return false;
		if (!Bool(*Build, TEXT("targets"))) return C.Fail(TEXT("invalid_target"));
		return UpdateTargets(C, Key, *Build, A) && Close(C, Key);
	}

	static bool CancelAction(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation"));
		if (!OptionalIds(A, {TEXT("cause")}) || (C.bResolvedIntent && A.HasField(TEXT("cause")))) return C.Fail(TEXT("invalid_input"));
		if (!Open(C, A, false, false)) return false;
		{
			FAuthor Author(C);
			if (!End(C, Key, TEXT("cancelled"), Str(A, TEXT("cause"), TEXT("cancelled")))) return false;
		}
		return Close(C, Key);
	}

	/** Something outside ended the reason to go on. The definition says what that means for this action. */
	static bool EndAction(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation")), Event = Str(A, TEXT("cause"));
		if (Event != TEXT("swap") && Event != TEXT("owner_lost") && Event != TEXT("disconnect") && Event != TEXT("restore") && Event != TEXT("lease")) return C.Fail(TEXT("invalid_input"));
		return Open(C, A, true, false) && EndFor(C, Key, Event) && Close(C, Key);
	}

	/** End an action whose own commands can no longer succeed. The event says so, because a hold may remain. If it has ended
	 * already, this gives up the reactions that it still owes. */
	static bool AbandonAction(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation")), Reason = Str(A, TEXT("reason"));
		if (!Id(Reason)) return C.Fail(TEXT("missing_reason"));
		if (const auto* S = FindRow(C, TEXT("activations"), Key); S && Str(*S, TEXT("phase")) != TEXT("active"))
		{
			if (Str(*S, TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("activation_unavailable"));
			if (C.bResolvedIntent || C.IsProviderReentry()) return C.Fail(TEXT("access_denied"));
			if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Int(*S, TEXT("revision"))) return C.Fail(TEXT("activation_changed"));
			TArray<FString> Owed;
			if (const auto* Queue = Obj(*S, TEXT("outbox"))) Owed = SortedKeys(*Queue);
			if (const auto* Runs = Obj(*S, TEXT("runs"))) for (const FString& Name : SortedKeys(*Runs)) if (Name.StartsWith(TEXT("r"))) Owed.Add(Name.Mid(1));
			auto& Row = ChangeRow(C, TEXT("activations"), Key);
			for (const TCHAR* Field : {TEXT("outbox"), TEXT("runs"), TEXT("branches"), TEXT("budgets"), TEXT("areas"), TEXT("stuck"), TEXT("listen_until")}) Row.RemoveField(Field);
			for (const FString& Event : Owed) Notify(C, Key, TEXT("dynamic_trigger_discarded"), [&](FRow& Out)
			{
				Out.SetNumberField(TEXT("event_id"), FCString::Atoi64(*Event));
				Out.SetStringField(TEXT("reason"), Reason);
			});
			return Close(C, Key);
		}
		return Open(C, A, true, false) && End(C, Key, TEXT("cancelled"), Str(A, TEXT("reason")), false) && Close(C, Key);
	}

	static bool HoldInput(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation"));
		const auto* S = FindRow(C, TEXT("activations"), Key);
		if (S && Str(*S, TEXT("issuer")) == C.Issuer && IsRunning(S) && (C.Now >= Int(*S, TEXT("held_until")) || Int(A, TEXT("until")) < Int(*S, TEXT("held_until")) ||
			Int(A, TEXT("sequence")) <= Int(*S, TEXT("sequence")) || !Positive(A, TEXT("sequence"), 0, Largest) || !ValidLease(C.Now, Int(A, TEXT("until"))))) return C.Fail(TEXT("invalid_input"));
		if (!Open(C, A, false, true)) return false;
		auto& Row = ChangeRow(C, TEXT("activations"), Key);
		Row.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		Row.SetNumberField(TEXT("held_until"), Int(A, TEXT("until")));
		if (Row.HasField(TEXT("input_slot"))) ChangeSlot(C, Str(Row, TEXT("input_slot"))).SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		return Close(C, Key);
	}

	/** Begin the action that follows a release, in the same slot and with the time that the button was held. */
	static bool Transition(FESGContext& C, const FString& Key, const FString& Next, const FString& NextKey, int64 Held)
	{
		const auto S = Clone(*AnyActivation(C, Key));
		auto Args = MakeShared<FRow>();
		Args->SetStringField(TEXT("action"), Next);
		Args->SetStringField(TEXT("activation"), NextKey);
		Args->SetNumberField(TEXT("held_ms"), Held);
		Args->SetStringField(TEXT("follows"), Key);
		for (const TCHAR* Field : {TEXT("input_slot"), TEXT("input_generation"), TEXT("sequence"), TEXT("holder"), TEXT("scope_generation"), TEXT("scopes")}) if (const auto V = S->TryGetField(Field)) Args->SetField(Field, V);
		FChosen Chosen;
		if (!ChooseBuild(C, *Args, false, Chosen)) return false;
		if (const auto* Ports = Obj(*Chosen.Build, TEXT("inputs")); Ports && Obj(*S, TEXT("inputs")))
			for (const auto& Pair : Obj(*S, TEXT("inputs"))->Values) if (Ports->HasField(Pair.Key)) Ensure(*Args, TEXT("with")).SetField(Pair.Key, Pair.Value);
		// Its inputs were accepted with the press, whoever let go.
		if (!StartNow(C, *Args, Chosen, nullptr, FString(), false)) return false;
		Settle(C, NextKey);
		return C.Error.IsEmpty();
	}

	/** The button is up. Every loop that lasted as long as it was down is over, and what follows goes on without it. */
	bool LeaveHeld(FESGContext& C, const FString& Key)
	{
		for (int64 Last = 0;;)
		{
			const auto* S = FindRow(C, TEXT("activations"), Key);
			const int64 Number = IsRunning(S) ? HeldBranch(*S) : 0;
			// Whatever comes next stands behind the loop, so no branch is met twice.
			if (Number <= Last) break;
			if (!ContinueBranch(C, Key, Number, TEXT("released"), FRow(), true)) return false;
			Last = Number;
		}
		if (IsRunning(FindRow(C, TEXT("activations"), Key))) ChangeRow(C, TEXT("activations"), Key).SetNumberField(TEXT("held_until"), 0);
		return C.Error.IsEmpty();
	}

	/** The button came up. Next is the activation that follows from it. */
	static bool LetUp(FESGContext& C, const FString& Key, const FRow& A, bool bGuest, FString& Next)
	{
		const auto Pinned = PinnedBuild(C, Key);
		if (!Pinned) return false;
		const auto Build = Pinned.ToSharedRef();
		const auto* Hold = Obj(*Build, TEXT("hold"));
		const auto& S = *FindRow(C, TEXT("activations"), Key);
		const int64 Held = C.Now - Int(S, TEXT("started_at"), C.Now), Ordinal = Int(S, TEXT("ordinal"));
		const int64 Tap = NumberOf(S, *Build, TEXT("hold.tap_ms"), 0), Linger = NumberOf(S, *Build, TEXT("hold.linger_ms"), 0);
		const FString Slot = Str(S, TEXT("input_slot"));
		FString Mode = Hold ? Str(*Hold, TEXT("on_release"), TEXT("stop")) : FString(TEXT("stop"));
		const bool bTap = Hold && Hold->HasField(TEXT("tap")) && Held < Tap;
		if (Hold && !bTap && LevelOf(*Build, Held) < Int(*Hold, TEXT("min_level"))) Mode = TEXT("stop");
		auto& Row = ChangeRow(C, TEXT("activations"), Key);
		Row.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		Row.SetNumberField(TEXT("held_ms"), Held);
		if (!Slot.IsEmpty()) ChangeSlot(C, Slot).SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		if (HeldBranch(Row) || Bool(Row, TEXT("let_go")) || Mode == TEXT("keep"))
		{
			FString Refusal;
			if (C.Attempt([&] { return LeaveHeld(C, Key); }, Refusal)) return true;
			if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
			// What follows cannot happen yet, but the button is up. The alarm tries it again.
			ChangeRow(C, TEXT("activations"), Key).SetNumberField(TEXT("held_until"), C.Now);
			return true;
		}
		if (bTap || Mode == TEXT("transition"))
		{
			// The button goes on to the next action. A press that waits for it goes on waiting.
			const FString Action = Str(*Hold, bTap ? TEXT("tap") : TEXT("next")), NextKey = DigestText(Key + TEXT("|next|") + Action, TEXT('n'));
			if (!End(C, Key, TEXT("released"), bTap ? TEXT("tap") : TEXT("released"), true, false)) return false;
			FString Refusal;
			if (C.Attempt([&] { return Transition(C, Key, Action, NextKey, Held); }, Refusal)) { Next = NextKey; return true; }
			if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
			// The button is up, whether the next action can start or not.
			TellDropped(C, Action, NextKey, Slot, Refusal);
			return StartBuffered(C, Slot);
		}
		if (Mode == TEXT("complete"))
		{
			// Letting go is the shot. The beat happens now, with the level that was reached. Those that follow count from here.
			Row.SetNumberField(TEXT("held_until"), 0);
			Row.SetNumberField(TEXT("due"), C.Now);
			// Without a question only the host can say who stands in the way. Its next pulse settles the shot.
			if (bGuest && Bool(*Build, TEXT("targets")) && !Build->HasField(TEXT("target_question"))) return true;
			auto Shot = MakeShared<FRow>(A);
			Shot->SetNumberField(TEXT("ordinal"), Ordinal + 1);
			return Beat(C, Key, *Shot, EBeat::Settle);
		}
		if (Mode == TEXT("linger"))
		{
			Row.SetNumberField(TEXT("held_until"), 0);
			Row.SetNumberField(TEXT("linger_until"), C.Now + Linger);
			return true;
		}
		return End(C, Key, TEXT("released"), TEXT("released"));
	}

	static bool ReleaseInput(FESGContext& C, const FRow& A)
	{
		const FString Slot = Str(A, TEXT("slot"));
		if (!Slot.IsEmpty() && !A.HasField(TEXT("activation")))
		{
			// The button of a press that still waits came up. A tap goes on, a held input does not.
			const auto* Known = Id(Slot) ? FindSlot(C, Slot) : nullptr;
			const auto* Buffer = Known ? Obj(*Known, TEXT("buffer")) : nullptr;
			if (!Buffer || Int(A, TEXT("input_generation")) != Int(*Known, TEXT("epoch")) || Int(A, TEXT("sequence")) <= Int(*Known, TEXT("sequence"))) return C.Fail(TEXT("stale_input"));
			const FString Waiting = Str(*Obj(*Buffer, TEXT("args")), TEXT("activation"));
			const bool bHold = Bool(*Buffer, TEXT("hold"));
			ChangeSlot(C, Slot).SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
			if (bHold) DropBuffer(C, Slot, TEXT("not_held"));
			C.Output = MakeShared<FRow>();
			C.Output->SetStringField(TEXT("activation"), Waiting);
			C.Output->SetStringField(TEXT("outcome"), bHold ? TEXT("dropped") : TEXT("queued"));
			return true;
		}
		const FString Key = Str(A, TEXT("activation"));
		const auto* S = FindRow(C, TEXT("activations"), Key);
		if (S && Str(*S, TEXT("issuer")) == C.Issuer && IsRunning(S) && (!Int(*S, TEXT("held_until")) || Int(A, TEXT("sequence")) <= Int(*S, TEXT("sequence")) || !Positive(A, TEXT("sequence"), 0, Largest))) return C.Fail(TEXT("invalid_input"));
		if (C.bResolvedIntent && (A.HasField(TEXT("candidates")) || A.HasField(TEXT("event_point")))) return C.Fail(TEXT("access_denied"));
		if (!Open(C, A, false, true)) return false;
		FString Next;
		{
			const bool bGuest = C.bResolvedIntent;
			FAuthor Author(C);
			if (!LetUp(C, Key, A, bGuest, Next)) return false;
		}
		if (!Close(C, Key)) return false;
		if (!Next.IsEmpty()) C.Output->SetStringField(TEXT("next"), Next);
		return true;
	}

	/** The host proves that a target of a wait still is the same one. */
	static bool SameTarget(FESGContext& C, const FString& Key, const FRow& Build, const FRow& A, const FAim& Aim)
	{
		if (!Aim.Epoch) return true;
		const auto* Candidates = Obj(A, TEXT("candidates"));
		if (!Candidates && Build.HasField(TEXT("target_question")))
		{
			if (!UpdateTargets(C, Key, Build, FRow())) return false;
			const auto* Locks = Obj(*FindRow(C, TEXT("activations"), Key), TEXT("locks"));
			const auto* Lock = Locks ? Obj(*Locks, Aim.Target) : nullptr;
			return (Lock && Int(*Lock, TEXT("generation")) == Aim.Epoch && !Lock->HasField(TEXT("lost"))) || C.Fail(TEXT("stale_callback"));
		}
		const auto* Row = Candidates ? Obj(*Candidates, Aim.Target) : nullptr;
		const int64 Epoch = Row ? (Bool(*Row, TEXT("eligible"), true) ? Int(*Row, TEXT("generation")) : 0) : Candidates ? Int(*Candidates, Aim.Target) : 0;
		return Epoch == Aim.Epoch || C.Fail(TEXT("stale_callback"));
	}

	/** Continue a branch of a graph and everything that follows from it. */
	bool ContinueBranch(FESGContext& C, const FString& Key, int64 Number, const FString& Outcome, const FRow& A, bool bAgain)
	{
		const auto Pinned = PinnedBuild(C, Key);
		if (!Pinned) return false;
		const auto Build = Pinned.ToSharedRef();
		if (!HandlersCurrent(C, *Build)) return C.Fail(TEXT("handler_changed"));
		const auto* Branches = Obj(*FindRow(C, TEXT("activations"), Key), TEXT("branches"));
		const auto* Row = Branches ? Obj(*Branches, LexToString(Number)) : nullptr;
		if (!Row) return C.Fail(TEXT("stale_callback"));
		FActionRun Run(C, Key, Build);
		if (!Run.Load(Str(*Row, TEXT("run")))) return false;
		Run.bAgain = bAgain;
		auto* Branch = Run.Find(Number);
		if (!Branch) return C.Fail(TEXT("stale_callback"));
		if (const FString Lost = CutOff(C, Run.Activation()); !Lost.IsEmpty()) return C.Fail(Lost);
		if (Outcome == TEXT("answered"))
		{
			// Whoever answers must still be allowed to use the action. A time limit asks nobody, or what was paid would be lost.
			const FAim Aim = Branch->Stack.Last().Aim;
			if (!SameTarget(C, Key, *Build, A, Aim) || !Run.List(Arr(*Build, TEXT("permission")), TEXT("permission"), true, Aim) || !Run.Answer(*Branch, A.TryGetField(TEXT("answer")))) return false;
		}
		const bool bPulse = Run.Name.StartsWith(TEXT("p"));
		auto Go = [&] { return (Outcome == TEXT("released") ? Run.Release(*Branch) : Branch->State == FBranch::EState::Joining ? Run.Expire(*Branch) : Run.Resume(*Branch, Outcome)) && Run.Drain(); };
		const auto* Whose = bPulse ? Run.TargetOf(*Branch) : nullptr;
		const FAim Target = Whose ? *Whose : FAim();
		FString Refusal;
		if (!Whose || Str(*Build, TEXT("target_failure")) != TEXT("each"))
		{
			if (!Go()) return false;
		}
		else if (!Run.Alone(Go, Refusal))
		{
			// It has waited alone and fails alone. The others keep what they got.
			if (IsNotNow(Refusal, false)) return C.Fail(Refusal);
			Run.Drop(Target);
			auto& Out = ChangeRow(C, TEXT("activations"), Key);
			Out.SetNumberField(TEXT("reached"), FMath::Max<int64>(0, Int(Out, TEXT("reached")) - 1));
			Out.SetNumberField(TEXT("failed"), Int(Out, TEXT("failed")) + 1);
		}
		if (!FinishRun(C, Key, Build, Run)) return false;
		ClearAside(C, Key, TEXT("wait|") + LexToString(Number));
		if (Whose && !Run.IsWaiting(Target)) TellTarget(C, Key, *Build, Run.Pulse, Target, Refusal);
		if (Run.Waiting()) return C.Error.IsEmpty();
		if (bPulse) return CompleteBeat(C, Key, Build, Run.Clock);
		if (Run.Name.StartsWith(TEXT("r"))) Notify(C, Key, TEXT("dynamic_trigger_settled"), [&](FRow& Out) { Out.SetNumberField(TEXT("event_id"), FCString::Atoi64(*Run.Name.Mid(1))); });
		return C.Error.IsEmpty();
	}

	bool DiscardWaits(FESGContext& C, const FString& Key, int64 Number, const FString& Reason)
	{
		const auto* Branches = Obj(*FindRow(C, TEXT("activations"), Key), TEXT("branches"));
		const auto* Row = Branches ? Obj(*Branches, LexToString(Number)) : nullptr;
		const auto Build = PinnedBuild(C, Key);
		if (!Row || !Build) return false;
		FActionRun Run(C, Key, Build.ToSharedRef());
		if (!Run.Load(Str(*Row, TEXT("run")))) return false;
		for (const auto& Branch : Run.Branches) ClearAside(C, Key, TEXT("wait|") + LexToString(Branch->Number));
		Run.Branches.Reset();
		Run.Save();
		if (Run.Name.StartsWith(TEXT("r"))) Notify(C, Key, TEXT("dynamic_trigger_discarded"), [&](FRow& Out)
		{
			Out.SetNumberField(TEXT("event_id"), FCString::Atoi64(*Run.Name.Mid(1)));
			Out.SetStringField(TEXT("reason"), Reason);
		});
		return C.Error.IsEmpty();
	}

	static bool ResumeAction(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation")), Slot = Str(A, TEXT("slot"));
		const auto* S = FindRow(C, TEXT("activations"), Key);
		if (S && Str(*S, TEXT("issuer")) == C.Issuer && !C.bResolvedIntent && !C.IsProviderReentry() && Str(*S, TEXT("phase")) != TEXT("active") && Obj(*S, TEXT("branches")))
		{
			// A deferred reaction may still wait after its action ended.
		}
		else if (!Open(C, A, true, false)) return false;
		const auto Pinned = PinnedBuild(C, Key);
		if (!Pinned) return false;
		const auto Build = Pinned.ToSharedRef();
		S = FindRow(C, TEXT("activations"), Key);
		if (!OptionalFields(A, EJson::Boolean, {TEXT("settle")}) || !Id(Slot)) return C.Fail(TEXT("invalid_callback"));
		if (IsEndOwed(*S) || IsLeaseOver(*S, *Build, C.Now) || (S->HasField(TEXT("expires")) && C.Now >= Int(*S, TEXT("expires")))) return C.Fail(TEXT("stale_callback"));
		const auto* Pending = Obj(*S, TEXT("pending"));
		if (!Pending || !Pending->HasField(Slot))
		{
			const auto* Branches = Obj(*S, TEXT("branches"));
			TArray<int64> Found;
			if (Branches)
				for (const auto& Pair : Branches->Values)
					if (const auto& Row = *AsRow(Pair.Value); Str(Row, TEXT("slot")) == Slot && (!A.HasField(TEXT("generation")) || LexToString(Int(A, TEXT("generation"))) == FString(*Pair.Key))) Found.Add(FCString::Atoi64(*Pair.Key));
			if (Found.Num() > 1) return C.Fail(TEXT("ambiguous_slot"));
			if (Found.IsEmpty()) return C.Fail(TEXT("stale_callback"));
			const auto& Row = *Obj(*Branches, LexToString(Found[0]));
			if ((Row.HasField(TEXT("provider")) && Str(A, TEXT("provider")) != Str(Row, TEXT("provider"))) || (Row.HasField(TEXT("due")) && C.Now >= Int(Row, TEXT("due")))) return C.Fail(TEXT("stale_callback"));
			return ContinueBranch(C, Key, Found[0], TEXT("answered"), A) && Close(C, Key);
		}
		const auto Contract = Clone(*Obj(*Pending, Slot));
		if (Contract->HasField(TEXT("provider")))
		{
			if (Str(A, TEXT("provider")) != Str(*Contract, TEXT("provider")) || Int(A, TEXT("generation")) != Int(*Contract, TEXT("generation"))) return C.Fail(TEXT("stale_callback"));
			const FString Target = Str(*Contract, TEXT("target"));
			if (!Target.IsEmpty())
			{
				if (!UpdateTargets(C, Key, *Build, A)) return false;
				S = FindRow(C, TEXT("activations"), Key);
				const auto* Lock = Obj(*Obj(*S, TEXT("locks")), Target);
				const auto* Bound = Obj(*S, TEXT("bound")) ? Obj(*Obj(*S, TEXT("bound")), Slot) : nullptr;
				if (!Lock || Lock->HasField(TEXT("lost")) || !Bound || Int(*Lock, TEXT("generation")) != Int(*Bound, TEXT("generation")) ||
					C.Now - Int(*Lock, TEXT("since")) < NumberOf(*S, *Build, TEXT("lock_ms"), 0)) return C.Fail(TEXT("stale_callback"));
			}
		}
		auto Permission = PulseRun(C, Key, Build, Int(*S, TEXT("ordinal")) + 1);
		if (!Permission.List(Arr(*Build, TEXT("permission")), TEXT("permission"), true, SelfAim(C, Key))) return false;
		const auto Answer = A.TryGetField(TEXT("answer"));
		if (Contract->HasField(TEXT("result")))
		{
			if (!Answer || !CallbackValue(*Contract, Answer)) return C.Fail(TEXT("invalid_callback"));
			auto& Row = ChangeRow(C, TEXT("activations"), Key);
			Ensure(Row, TEXT("answers")).SetField(Str(*Contract, TEXT("result")), Answer);
			if (Json(*Obj(Row, TEXT("answers"))).Len() > 65536) return C.Fail(TEXT("invalid_callback"));
		}
		else if (Answer) return C.Fail(TEXT("invalid_callback"));
		auto& Open_ = Ensure(ChangeRow(C, TEXT("activations"), Key), TEXT("pending"));
		Open_.RemoveField(Slot);
		if (Bool(A, TEXT("settle")))
		{
			if (Open_.Values.Num()) return C.Fail(TEXT("waiting_callback"));
			if (!Beat(C, Key, A, EBeat::Settle)) return false;
		}
		return Close(C, Key);
	}

	static bool MigrateWait(FESGContext& C, const FRow& A)
	{
		const FString From = Str(A, TEXT("from")), To = Str(A, TEXT("to")), Key = Str(A, TEXT("activation"));
		if (C.bResolvedIntent || C.CallingFeature != TEXT("rules") || !Id(From) || !Id(To) || !FindRow(C, TEXT("activations"), Key)) return C.Fail(TEXT("invalid_slot"));
		const auto* S = FindRow(C, TEXT("activations"), Key);
		if (Str(*S, TEXT("phase")) != TEXT("active") || Str(*S, TEXT("issuer")) != C.Issuer || Int(*S, TEXT("revision")) != Int(A, TEXT("revision"))) return C.Fail(TEXT("activation_changed"));
		const auto Build = PinnedBuild(C, Key);
		if (!Build) return false;
		S = FindRow(C, TEXT("activations"), Key);
		// Result names stay the same. Only the address of the answer moves, for this activation alone.
		const auto* Pending = Obj(*S, TEXT("pending"));
		const auto* Branches = Obj(*S, TEXT("branches"));
		FString Branch;
		bool bTaken = (Pending && Pending->HasField(To)) || Arr(*Build, TEXT("wait_for")).ContainsByPredicate([&](const FValue& V) { return V->AsString() == To; });
		if (Branches)
			for (const auto& Pair : Branches->Values)
			{
				bTaken |= Str(*AsRow(Pair.Value), TEXT("slot")) == To;
				if (Str(*AsRow(Pair.Value), TEXT("slot")) == From) Branch = Pair.Key;
			}
		if (bTaken || (Branch.IsEmpty() && (!Pending || !Pending->HasField(From)))) return C.Fail(TEXT("invalid_slot"));
		auto& Row = ChangeRow(C, TEXT("activations"), Key);
		for (const TCHAR* Field : {TEXT("pending"), TEXT("bound")})
			if (Obj(Row, Field) && Obj(Row, Field)->HasField(From))
			{
				auto& Map = Ensure(Row, Field);
				const auto Kept = Map.TryGetField(From);
				Map.RemoveField(From);
				Map.SetField(To, Kept);
			}
		if (!Branch.IsEmpty()) Ensure(Ensure(Row, TEXT("branches")), Branch).SetStringField(TEXT("slot"), To);
		Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
		C.Output->SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")));
		return true;
	}

	bool IsConfirmed(const FESGContext& C, const FRow& Job)
	{
		const auto* Rules = Obj(*C.Root, TEXT("rules"));
		return Int(Job, TEXT("seq")) <= (Rules ? Int(*Rules, TEXT("seq")) : 0);
	}

	/** Settle or drop the oldest queued reaction of one activation. */
	bool SettleReaction(FESGContext& C, const FString& Key, const FRow& A, int64 Clock)
	{
		const auto Pinned = PinnedBuild(C, Key);
		if (!Pinned) return false;
		const auto Build = Pinned.ToSharedRef();
		const auto* S = FindRow(C, TEXT("activations"), Key);
		const int64 Event = Int(A, TEXT("event"));
		const auto* Queue = Obj(*S, TEXT("outbox"));
		const auto* Queued = Queue ? Obj(*Queue, LexToString(Event)) : nullptr;
		if (!Queued || Str(*S, TEXT("issuer")) != C.Issuer || Event != Int(*S, TEXT("through")) + 1 || Int(*Queued, TEXT("seq")) != Int(A, TEXT("seq"))) return C.Fail(TEXT("stale_reaction"));
		const auto Job = Clone(*Queued);
		if (!IsConfirmed(C, *Job)) return C.Fail(TEXT("reaction_pending"));
		if (A.HasField(TEXT("event_point"))) return C.Fail(TEXT("event_point_changed"));
		const bool bDrop = Bool(A, TEXT("discard"));
		if (!OptionalFields(A, EJson::Boolean, {TEXT("discard")}) || (bDrop && !Id(Str(A, TEXT("reason"))))) return C.Fail(TEXT("invalid_reaction"));
		auto Cause = CauseOf(*Job);
		Cause->SetStringField(TEXT("issuer"), C.Issuer);
		Cause->SetStringField(TEXT("activation"), Key);
		Cause->SetNumberField(TEXT("event_id"), Event);
		Cause->SetNumberField(TEXT("origin_seq"), Int(*Job, TEXT("seq")));
		const FString Origin = OriginOf(*Job);
		FActionRun Run(C, Key, Build);
		Run.Clock = Clock;
		if (!bDrop)
		{
			if (!HandlersCurrent(C, *Build)) return C.Fail(TEXT("handler_changed"));
			if (Job->HasField(TEXT("event_point")) && !ValidPoint(Obj(*Job, TEXT("event_point")))) return C.Fail(TEXT("invalid_event_point"));
			FAim Aim;
			Aim.Target = Str(*Job, TEXT("target"));
			Aim.Epoch = Int(*Job, TEXT("target_generation"));
			if (const auto* Point = Obj(*Job, TEXT("event_point"))) Aim.Point = Clone(*Point);
			if (!SameTarget(C, Key, *Build, A, Aim)) return false;
			S = FindRow(C, TEXT("activations"), Key);
			if (const FString Lost = CutOff(C, *S); !Lost.IsEmpty()) return C.Fail(Lost);
			if (A.HasField(TEXT("memory_revision")) && Int(A, TEXT("memory_revision"), -1) != MemoryRevision(C, MemoryOf(C, *S))) return C.Fail(TEXT("memory_changed"));
			// The use that caused it was permitted and paid. So this is owed, whatever the player may do by now.
			Run.Name = TEXT("r") + LexToString(Event);
			Run.Stream = Str(*Job, TEXT("stream"));
			Run.Pulse = Int(*Job, TEXT("pulse"));
			Run.Origin = Origin;
			Run.bTrace = Bool(*S, TEXT("trace"));
			Run.LoadAreas();
			const auto* Budgets = Obj(*S, TEXT("budgets"));
			const auto* Budget = Budgets ? Obj(*Budgets, Origin) : nullptr;
			const auto* Rule = RuleOf(*Build, *Job);
			const int64 Remaining = Budget ? Int(*Budget, TEXT("remaining"), -1) : -1, Generation = Int(*Job, TEXT("generation"));
			if (!Rule || !Obj(*Rule, TEXT("node")) || !Budget || Int(*Budget, TEXT("pending")) < 1 || Remaining < 0 || Remaining > 192 || Generation < 1 ||
				Generation > Int(*Build, TEXT("generation_limit"), 4)) return C.Fail(TEXT("invalid_reaction"));
			FReactionBounds Bounds{*Build, {}};
			if (!Bounds.Fits(C, *S, Origin, Remaining, 0)) return false;
			Run.Remaining = int32(Remaining);
			if (!Run.Start(Str(*Job, TEXT("rule_key")), *Obj(*Rule, TEXT("node")), Aim, int32(Generation), Num(*Job, TEXT("coefficient")), Cause, Obj(*Job, TEXT("carry"))) || !Run.Drain() ||
				!FinishRun(C, Key, Build, Run)) return false;
		}
		else Cause->SetStringField(TEXT("reason"), Str(A, TEXT("reason")));
		// A reaction that waits for an answer is settled later. Its place in the queue is free now.
		if (bDrop || !Run.Waiting()) C.Emit(bDrop ? TEXT("dynamic_trigger_discarded") : TEXT("dynamic_trigger_settled"), *Cause);
		ClearAside(C, Key, TEXT("reaction"));
		auto& Row = ChangeRow(C, TEXT("activations"), Key);
		Row.SetNumberField(TEXT("through"), Event);
		auto& Left = Ensure(Row, TEXT("outbox"));
		Left.RemoveField(LexToString(Event));
		const int32 Pending = Left.Values.Num();
		if (!Pending) Row.RemoveField(TEXT("outbox"));
		auto& Budget = Ensure(Ensure(Row, TEXT("budgets")), Origin);
		Budget.SetNumberField(TEXT("pending"), Int(Budget, TEXT("pending")) - 1);
		CloseBudgets(Row, *Build);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("through"), Event);
		C.Output->SetNumberField(TEXT("pending"), Pending);
		if (Run.Waiting()) C.Output->SetBoolField(TEXT("waiting"), true);
		if (Bool(Row, TEXT("trace")) && !bDrop)
		{
			C.Output->SetObjectField(TEXT("trigger"), Cause);
			C.Output->SetArrayField(TEXT("reactions"), Arr(Row, TEXT("reactions")));
			C.Output->SetBoolField(TEXT("truncated"), Bool(Row, TEXT("truncated")));
		}
		return C.Error.IsEmpty();
	}

	static bool DispatchReaction(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation"));
		if (C.bResolvedIntent || C.IsProviderReentry() || C.CallingFeature != TEXT("rules") || !FindRow(C, TEXT("activations"), Key)) return C.Fail(TEXT("activation_unavailable"));
		if (!SettleReaction(C, Key, A, C.Now)) return false;
		const auto Reply = C.Output;
		Settle(C, Key);
		C.Output = Reply;
		return C.Error.IsEmpty();
	}

	/** Report a confirmed result of the world, such as a kill, to the action that caused it. */
	static bool EmitSignal(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("activation")), Source = Str(A, TEXT("source"), TEXT("world"));
		const auto* S = FindRow(C, TEXT("activations"), Key);
		if (C.bResolvedIntent || C.IsProviderReentry()) return C.Fail(TEXT("access_denied"));
		if (!S || Str(*S, TEXT("issuer")) != C.Issuer || (Str(*S, TEXT("phase")) != TEXT("active") && C.Now >= Int(*S, TEXT("listen_until")))) return C.Fail(TEXT("activation_unavailable"));
		const auto Pinned = PinnedBuild(C, Key);
		if (!Pinned) return false;
		const auto Build = Pinned.ToSharedRef();
		S = FindRow(C, TEXT("activations"), Key);
		const auto* Carry = Obj(A, TEXT("values"));
		const double Coefficient = Num(A, TEXT("coefficient"), Num(*Build, TEXT("coefficient"), 1.));
		if (!Id(Str(A, TEXT("event"))) || !Id(Source) || !OptionalIds(A, {TEXT("target"), TEXT("slot")}) || !OptionalIntegers(A, {TEXT("target_generation")}, 1) || !OptionalIntegers(A, {TEXT("generation")}, 0, 4) ||
			!IdList(A, TEXT("tags")) || !OptionalIntegers(A, {TEXT("pulse")}, 1, Int(*S, TEXT("ordinal")) + 1) || Coefficient < 0 || Coefficient > 64 || (A.HasField(TEXT("values")) && !Carry) ||
			(A.HasField(TEXT("event_point")) && !ValidPoint(Obj(A, TEXT("event_point"))))) return C.Fail(TEXT("invalid_signal"));
		// The definition says which reports it expects and what they bring. A spelling mistake would be silent otherwise.
		const auto* Expected = Obj(*Build, TEXT("signals"));
		const auto* Ports = Expected ? Obj(*Expected, Str(A, TEXT("event"))) : nullptr;
		if (!Ports) return C.Fail(TEXT("unknown_signal"));
		if (Carry) for (const auto& Pair : Carry->Values) if (!Ports->HasField(Pair.Key)) return C.Fail(TEXT("invalid_signal"));
		for (const auto& Pair : Ports->Values)
		{
			const auto Given = Carry ? Carry->TryGetField(Pair.Key) : FValue();
			if (Given ? !FitsPort(*AsRow(Pair.Value), Given) : !Bool(*AsRow(Pair.Value), TEXT("optional"))) return C.Fail(TEXT("invalid_signal"));
		}
		if (!HandlersCurrent(C, *Build)) return C.Fail(TEXT("handler_changed"));
		if (const FString Lost = CutOff(C, *S); !Lost.IsEmpty()) return C.Fail(Lost);
		const int64 Count = Int(*S, TEXT("signals")) + 1;
		if (Count > 1024) return C.Fail(TEXT("reaction_limit"));
		FActionRun Run(C, Key, Build);
		Run.Name = TEXT("s") + LexToString(Count);
		Run.Stream = Key + TEXT("|") + LexToString(Int(*S, TEXT("seed"))) + TEXT("|signal|") + LexToString(Count);
		Run.Pulse = Int(A, TEXT("pulse"), FMath::Max<int64>(1, Int(*S, TEXT("ordinal"))));
		// Each report has visits of its own, so it takes none from what the pulse still owes. Whom the pulse has reached
		// counts for it as well.
		Run.Origin = Run.Name;
		Run.bTrace = Bool(*S, TEXT("trace"));
		Run.LoadAreas();
		ChangeRow(C, TEXT("activations"), Key).SetNumberField(TEXT("signals"), Count);
		FSignal E;
		E.Name = Str(A, TEXT("event"));
		E.Source = Source;
		E.Address = TEXT("signal|") + Source;
		E.Target = Str(A, TEXT("target"), C.Issuer);
		E.TargetGeneration = Int(A, TEXT("target_generation"));
		E.Generation = int32(Int(A, TEXT("generation")));
		E.Coefficient = Coefficient;
		E.Slot = Str(A, TEXT("slot"), Source);
		for (const auto& V : Arr(A, TEXT("tags"))) E.Path.Add(V->AsString());
		if (const auto* Point = Obj(A, TEXT("event_point"))) E.Point = Clone(*Point);
		if (Carry) E.Carry = Clone(*Carry);
		if (!Run.React(E) || !FinishRun(C, Key, Build, Run)) return false;
		return Close(C, Key);
	}
}

void RegisterESGDynamicCheckpoint();
void RegisterESGDynamicBuild();
void RegisterESGActionMemory();
void RegisterESGActionWork();
void RegisterESGActionRename();
void RegisterESGActionTravel();
void RegisterESGActionViews();
void RegisterESGDynamicActions()
{
	RegisterESGDynamicCheckpoint();
	RegisterESGDynamicBuild();
	RegisterESGActionMemory();
	RegisterESGActionWork();
	RegisterESGActionRename();
	RegisterESGActionTravel();
	RegisterESGActionViews();
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_start"), &StartAction, TEXT("action:id activation:id definition:object? definition_revision:int? input_revision:int? memory_revision:int? input_slot:id? input_generation:count? sequence:count? held_until:int? pressed_at:int? follow:id? with:object? holder:id? scope_generation:count? scopes:object? candidates:object? event_point:object? seed:int? trace:bool? immediate:bool? ordinal:int? > activation:id action:id outcome:started|queued|interrupted|followed phase:id? revision:int? ordinal:int? due:int? until:int? held_until:int? reactions:array?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_preview"), &PreviewAction, TEXT("host ask action:id definition:object? definition_revision:int? input_revision:int? > root:object rules:array work:int handlers:object bound:object provenance:object? stacks:object? notes:array? folds:array? input_revision:int definition_revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_status"), &ReadStatus, TEXT("ask activation:id > activation:id action:id phase:id cause:id? revision:int ordinal:int due:int? settled:int? accepted:bool? held_until:int? sequence:int? expires:int? waiting:bool? stuck:object? wake:int?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_settle_pulse"), &SettlePulse, TEXT("host activation:id ordinal:int revision:int? input_generation:int? candidates:object? event_point:object? memory_revision:int? > activation:id phase:id revision:int ordinal:int waiting:bool? reactions:array?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_reject_pulse"), &RejectPulse, TEXT("host activation:id ordinal:int revision:int? input_generation:int? memory_revision:int? reason:id? > activation:id phase:id revision:int ordinal:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_update_targets"), &SetTargets, TEXT("host activation:id candidates:object? revision:int? input_generation:int? > activation:id phase:id revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_resume"), &ResumeAction, TEXT("host activation:id slot:id revision:int? input_generation:int? provider:id? generation:int? answer:any? settle:bool? ordinal:int? candidates:object? event_point:object? memory_revision:int? > activation:id phase:id revision:int ordinal:int waiting:bool?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_migrate_wait"), &MigrateWait, TEXT("host activation:id revision:int from:id to:id > revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_held"), &HoldInput, TEXT("activation:id sequence:count until:int revision:int? input_generation:int? > activation:id phase:id revision:int held_until:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_release"), &ReleaseInput, TEXT("activation:id? slot:id? sequence:count revision:int? input_generation:int? candidates:object? event_point:object? memory_revision:int? > activation:id phase:id? revision:int? next:id? outcome:queued|dropped?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_cancel"), &CancelAction, TEXT("activation:id revision:int? cause:id? input_generation:int? > activation:id phase:id revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_end"), &EndAction, TEXT("host activation:id cause:swap|owner_lost|disconnect|restore|lease revision:int? > activation:id phase:id revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_abandon"), &AbandonAction, TEXT("host activation:id reason:id revision:int? > activation:id phase:id revision:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_dispatch"), &DispatchReaction, TEXT("host activation:id event:count seq:count candidates:object? memory_revision:int? discard:bool? reason:id? event_point:object? > through:int pending:int waiting:bool? trigger:object? reactions:array? truncated:bool?"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_emit"), &EmitSignal, TEXT("host activation:id event:id source:id? slot:id? target:id? target_generation:count? event_point:object? values:object? tags:ids? generation:int? coefficient:number? pulse:count? > activation:id phase:id revision:int reactions:array?"));
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsTest, "UnrealExtendedSQLGameplay.DynamicActions.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("ada");
	C.Scope = TEXT("crew");
	C.Request = TEXT("test");
	auto Run = [&](const TCHAR* Name, const TCHAR* Args) { C.Error.Reset(); return C.Run(Name, *Parse(Args)); };
	TestTrue(TEXT("Energy"), Run(TEXT("rule_fact"), TEXT(R"({"do":"rule_fact","owner":"ada","key":"energy","value":3})")));
	TestTrue(TEXT("Equip"), Run(TEXT("dynamic_set_source"), TEXT(R"({"source":"pick","revision":0,"grants":{"training":1,"echo":1,"charm":1}})")));
	auto A = Parse(TEXT(R"({
		"action":"mine","activation":"first","definition":{
			"costs":[{"do":"rule_change","owner":"ada","key":"energy","amount":-1}],
			"root":{"id":"core","type":"action","event":"swing","params":{"do":"rule_change","key":"ore","owner":"$issuer","amount":2}},
			"modifiers":{
				"training":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]},
				"echo":{"ops":[{"op":"wrap","match":"exact","target":{"id":"core"},
					"node":{"type":"repeat","id":"echo","params":{"times":{"base":1,"per_stack":1}},"children":["$wrapped"]}}]},
				"charm":{"ops":[{"op":"rule","event":"swing","key":"bonus","frequency":2,
					"node":{"type":"action","id":"gem","params":{"do":"rule_change","key":"gems","owner":"$issuer","amount":1}}}]}
			}
		}
	})"));
	if (!TestTrue(TEXT("Wind up"), C.Run(TEXT("dynamic_start"), *A))) return false;
	TestTrue(TEXT("Remove the charm"), Run(TEXT("dynamic_set_source"), TEXT(R"({"source":"pick","revision":1,"grants":{"training":1,"echo":1}})")));
	const TCHAR* Pulse = TEXT(R"({"activation":"first","revision":1,"ordinal":1})");
	TestTrue(TEXT("Settle pinned build"), Run(TEXT("dynamic_settle_pulse"), Pulse));
	TestFalse(TEXT("Reject second settlement"), Run(TEXT("dynamic_settle_pulse"), Pulse));
	C.Error.Reset();
	C.Root = Parse(Json(*C.Root));
	A->SetStringField(TEXT("activation"), TEXT("second"));
	A->SetBoolField(TEXT("immediate"), true);
	A->SetNumberField(TEXT("ordinal"), 1);
	TestTrue(TEXT("Next press"), C.Run(TEXT("dynamic_start"), *A));
	TestTrue(TEXT("Read ore"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"ore"})")));
	TestEqual(TEXT("Two trained doubles"), Int(*C.Output, TEXT("value")), int64(12));
	TestTrue(TEXT("Read gems"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"gems"})")));
	TestEqual(TEXT("Only the first press has charm"), Int(*C.Output, TEXT("value")), int64(1));
	TestTrue(TEXT("Read energy"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"energy"})")));
	TestEqual(TEXT("One cost per press"), Int(*C.Output, TEXT("value")), int64(1));
	A->SetStringField(TEXT("activation"), TEXT("held"));
	A->SetBoolField(TEXT("immediate"), false);
	A->SetNumberField(TEXT("held_until"), 10001);
	TestFalse(TEXT("Reject an oversized initial lease"), C.Run(TEXT("dynamic_start"), *A));
	C.Error.Reset();
	A->SetNumberField(TEXT("held_until"), 10000);
	if (!TestTrue(TEXT("Maximum initial lease"), C.Run(TEXT("dynamic_start"), *A))) return false;
	C.Now = 9999;
	TestTrue(TEXT("Renew just before expiry"), Run(TEXT("dynamic_held"), TEXT(R"({"activation":"held","revision":1,"sequence":1,"until":19999})")));
	C.Now = 19999;
	TestFalse(TEXT("Late heartbeat cannot revive the lease"), Run(TEXT("dynamic_held"), TEXT(R"({"activation":"held","revision":2,"sequence":2,"until":20001})")));
	TestFalse(TEXT("No pulse after expired input"), Run(TEXT("dynamic_settle_pulse"), TEXT(R"({"activation":"held","revision":2,"ordinal":1})")));
	TestEqual(TEXT("Denied by the immutable expiry"), C.Error, FString(TEXT("pulse_unavailable")));
	TestTrue(TEXT("Refuel"), Run(TEXT("rule_fact"), TEXT(R"({"key":"energy","value":5})")));
	TestTrue(TEXT("Independent harvest charges"), Run(TEXT("dynamic_start"), TEXT(R"({
		"action":"gather","activation":"harvest","immediate":true,"ordinal":1,"candidates":{"a":1,"b":1},
		"definition":{"targets":true,"target_costs":[{"do":"rule_change","key":"energy","amount":-2}],
			"root":{"type":"action","id":"gather","params":{"do":"rule_change","key":"$target","amount":1}}}
	})")));
	TestTrue(TEXT("Read remaining energy"), Run(TEXT("rule_read"), TEXT(R"({"key":"energy"})")));
	TestEqual(TEXT("Two targets paid separately"), Int(*C.Output, TEXT("value")), int64(1));
	return true;
}
#endif
