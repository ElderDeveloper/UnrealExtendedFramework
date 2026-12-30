// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionLife.h"
#include "ESGOpening.h"
#include "ESGRetention.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static const TCHAR* Acts = TEXT("activations");

	void SetAside(FESGContext& C, const FString& Key, const FString& Piece, const FString& Work, const FString& Cause, const FString& Reason)
	{
		if (!FindRow(C, Acts, Key)) return;
		auto& Stuck = Ensure(Ensure(ChangeRow(C, Acts, Key), TEXT("stuck")), Piece);
		const int64 Tries = Int(Stuck, TEXT("tries"));
		Stuck.SetStringField(TEXT("work"), Work);
		Stuck.SetStringField(TEXT("cause"), Cause);
		if (IsNotNow(Reason, true))
		{
			// Nothing is wrong with it. The alarm settles the effects that are due and then this.
			Stuck.SetNumberField(TEXT("tries"), Tries);
			Stuck.SetNumberField(TEXT("retry_at"), C.Now);
			return;
		}
		Stuck.SetStringField(TEXT("reason"), Reason.Left(128));
		Stuck.SetNumberField(TEXT("tries"), Tries + 1);
		// After a second, then twice as long each time, at most an hour. That costs nothing, and a bag can be full for long.
		// So a deposit comes back even if no host ever looks.
		static constexpr int64 Doublings = 12;
		Stuck.SetNumberField(TEXT("retry_at"), C.Now + FMath::Min<int64>(3600000, 1000LL << FMath::Min(Tries, Doublings)));
		// The first refusal is news, and so is that it does not go away. What lies between and after that is not.
		const bool bHeld = Tries == Doublings;
		if (!Tries || bHeld)
			Notify(C, Key, TEXT("dynamic_stuck"), [&](FRow& Row)
			{
				Row.SetStringField(TEXT("work"), Work);
				Row.SetStringField(TEXT("cause"), Cause);
				Row.SetStringField(TEXT("reason"), Reason.Left(128));
				Row.SetBoolField(TEXT("held"), bHeld);
			});
	}
	void ClearAside(FESGContext& C, const FString& Key, const FString& Piece)
	{
		const auto* Stuck = Obj(*FindRow(C, Acts, Key), TEXT("stuck"));
		if (!Stuck || !Stuck->HasField(Piece)) return;
		auto& S = ChangeRow(C, Acts, Key);
		auto& Left = Ensure(S, TEXT("stuck"));
		Left.RemoveField(Piece);
		if (Left.Values.IsEmpty()) S.RemoveField(TEXT("stuck"));
	}
	bool IsEndOwed(const FRow& S)
	{
		const auto* Stuck = Obj(S, TEXT("stuck"));
		return Stuck && Stuck->HasField(TEXT("end"));
	}

	/** One piece of work of an activation, and the name under which it can be set aside. */
	struct FDue
	{
		/** At equal times a deadline comes before the work of that moment. */
		enum class EKind : uint8 { None, Build, End, LetGo, Release, Branch, Beat, Reaction, Listen } Kind = EKind::None;
		FString Piece;
		int64 At = MAX_int64, Number = 0;
		FString Phase, Cause;
		/** It was refused before. So it counts from now and not from the time for which it was planned. */
		bool bAgain = false;
	};

	// Everything of one activation that has a time. The saved wake and the work itself read this one list, so the alarm
	// never wakes for something that nobody does. A piece that was set aside comes at its next try. It does not hide the others.
	static void EachDue(const FESGContext& C, const FRow& S, const FRow* Build, TFunctionRef<void(const FDue&)> Visit)
	{
		const auto* Stuck = Obj(S, TEXT("stuck"));
		auto Offer = [&](FDue Due, const FString& Piece, int64 At)
		{
			if (At < 0) return;
			if (const auto* Aside = Stuck ? Obj(*Stuck, Piece) : nullptr)
			{
				At = Int(*Aside, TEXT("retry_at"));
				Due.bAgain = true;
			}
			Due.Piece = Piece;
			Due.At = At;
			Visit(Due);
		};
		auto Ends = [&](const FString& Phase, const FString& Cause, int64 At) { Offer(FDue{FDue::EKind::End, {}, 0, 0, Phase, Cause}, TEXT("end"), At); };
		if (!Build) return Offer(FDue{FDue::EKind::Build}, TEXT("build"), 0);
		const bool bActive = Str(S, TEXT("phase")) == TEXT("active"), bOwed = bActive && IsEndOwed(S), bAuto = Bool(*Build, TEXT("auto"));
		if (bOwed)
		{
			const auto& Owed = *Obj(*Stuck, TEXT("end"));
			Ends(Str(Owed, TEXT("work")), Str(Owed, TEXT("cause")), 0);
		}
		else if (bActive)
		{
			// What a reset or another owner has cut off can never be settled again. What it reserved goes back now.
			if (const FString Lost = CutOff(C, S); !Lost.IsEmpty()) Ends(TEXT("cancelled"), Lost, 0);
			Ends(TEXT("released"), TEXT("released"), Int(S, TEXT("linger_until"), -1));
			const FString Policy = PolicyFor(*Build, TEXT("lease"), TEXT("release"));
			const int64 Held = Int(S, TEXT("held_until")) ? Int(S, TEXT("held_until")) : -1;
			const auto* Button = Obj(*Build, TEXT("hold"));
			// A loop that lasts as long as the button is down ends with it. The action goes on.
			const bool bGoesOn = Held >= 0 && Policy == TEXT("release") && (Bool(S, TEXT("let_go")) || (Button && Str(*Button, TEXT("on_release")) == TEXT("keep")) || HeldBranch(S));
			if (bGoesOn) Offer(FDue{FDue::EKind::Release}, TEXT("lease"), Held);
			else if (Policy == TEXT("keep")) Offer(FDue{FDue::EKind::LetGo}, TEXT("lease"), Held);
			else Ends(Policy == TEXT("cancel") ? TEXT("cancelled") : TEXT("released"), TEXT("lease"), Held);
			Ends(TEXT("cancelled"), TEXT("timeout"), Int(S, TEXT("expires"), -1));
			const auto* Pending = Obj(S, TEXT("pending"));
			const auto* Hold = Obj(*Build, TEXT("hold"));
			// While the button is down, letting go is the shot. The ones after it come by themselves.
			const bool bOnRelease = Hold && Str(*Hold, TEXT("on_release")) == TEXT("complete") && !S.HasField(TEXT("held_ms"));
			if (bAuto && !bOnRelease && !S.HasField(TEXT("open")) && (!Pending || Pending->Values.IsEmpty())) Offer(FDue{FDue::EKind::Beat}, TEXT("beat"), Int(S, TEXT("due")));
		}
		else Offer(FDue{FDue::EKind::Listen}, TEXT("listen"), Int(S, TEXT("listen_until"), -1));
		if (const auto* Branches = Obj(S, TEXT("branches")))
		{
			// A reaction may still wait after its action has ended. An answer could not be settled any more either.
			const bool bLost = !bActive && !CutOff(C, S).IsEmpty();
			for (const auto& Pair : Branches->Values)
			{
				const auto& Branch = *AsRow(Pair.Value);
				// The waits of a pulse end with the action.
				if (!bOwed || !Str(Branch, TEXT("run")).StartsWith(TEXT("p"))) Offer(FDue{FDue::EKind::Branch, {}, 0, FCString::Atoi64(*Pair.Key)}, TEXT("wait|") + FString(*Pair.Key), bLost ? 0 : Int(Branch, TEXT("due"), -1));
			}
		}
		const auto* Queue = bAuto ? Obj(S, TEXT("outbox")) : nullptr;
		if (Queue && Queue->Values.Num())
		{
			const auto* Job = Obj(*Queue, LexToString(Int(S, TEXT("through")) + 1));
			Offer(FDue{FDue::EKind::Reaction}, TEXT("reaction"), Job ? Int(*Job, TEXT("queued_at"), C.Now) : C.Now);
		}
	}

	void Reschedule(FESGContext& C, const FString& Key)
	{
		const auto* S = FindRow(C, Acts, Key);
		if (!S) return;
		// The world clock begins at zero, so zero is a time like any other. Minus one says that nothing is due.
		int64 Wake = -1;
		const auto Build = FindBuild(C, Str(*S, TEXT("build")));
		EachDue(C, *S, Build.Get(), [&](const FDue& Due) { Wake = Wake < 0 ? Due.At : FMath::Min(Wake, Due.At); });
		if (Int(*S, TEXT("wake"), -1) == Wake) return;
		auto& Row = ChangeRow(C, Acts, Key);
		if (Wake >= 0) Row.SetNumberField(TEXT("wake"), Wake);
		else Row.RemoveField(TEXT("wake"));
	}
	void RescheduleCutOff(FESGContext& C)
	{
		if (const auto* Rows = Family(C, Acts))
			for (const FString& Key : SortedKeys(*Rows))
				if (!CutOff(C, *FindRow(C, Acts, Key)).IsEmpty()) Reschedule(C, Key);
	}

	// The earliest piece that is due. Work that was due first also happens first after a slow frame. bLater tells that a
	// reaction waits for the commit of this plan.
	static FDue EarliestOf(const FESGContext& C, const FRow& S, const FRow* Build, bool& bLater)
	{
		FDue Best;
		const auto* Queue = Obj(S, TEXT("outbox"));
		EachDue(C, S, Build, [&](const FDue& Due)
		{
			if (Due.At > C.Now) return;
			if (Due.Kind == FDue::EKind::Reaction)
				if (const auto* Job = Obj(*Queue, LexToString(Int(S, TEXT("through")) + 1)); Job && !IsConfirmed(C, *Job)) { bLater = true; return; }
			const bool bEqual = Due.At == Best.At && Best.Kind != FDue::EKind::None;
			if (Best.Kind == FDue::EKind::None || Due.At < Best.At || (bEqual && (Due.Kind < Best.Kind || (Due.Kind == Best.Kind && Due.Number < Best.Number)))) Best = Due;
		});
		return Best;
	}

	/** Do one piece as the player whose action it is. Work and Cause describe it, should it have to be set aside. */
	static bool DoPiece(FESGContext& C, const FString& Key, const FDue& Due, bool bFirst, FString& Work, FString& Cause)
	{
		auto& S = ChangeRow(C, Acts, Key);
		S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		const int64 Ordinal = Int(S, TEXT("ordinal")), Event = Int(S, TEXT("through")) + 1;
		Work = Due.Phase;
		Cause = Due.Cause;
		switch (Due.Kind)
		{
		case FDue::EKind::Build:
			Work = TEXT("build");
			return PinnedBuild(C, Key) != nullptr;
		case FDue::EKind::End:
			return End(C, Key, Due.Phase, Due.Cause);
		case FDue::EKind::LetGo:
			return StartBuffered(C, LetGo(C, Key));
		case FDue::EKind::Release:
			Work = TEXT("lease");
			if (!S.HasField(TEXT("held_ms"))) S.SetNumberField(TEXT("held_ms"), HeldMs(S, FMath::Min(C.Now, Int(S, TEXT("held_until"), C.Now))));
			return LeaveHeld(C, Key);
		case FDue::EKind::Branch:
		{
			Work = TEXT("wait");
			Cause = LexToString(Due.Number);
			FString Refusal;
			if (C.Attempt([&] { return ContinueBranch(C, Key, Due.Number, TEXT("timeout"), FRow(), Due.bAgain); }, Refusal)) return true;
			// Counters from before a reset never come back.
			const FString Lost = CutOff(C, *FindRow(C, Acts, Key));
			return Lost.IsEmpty() ? C.Fail(Refusal) : DiscardWaits(C, Key, Due.Number, Lost);
		}
		case FDue::EKind::Beat:
		{
			Work = TEXT("beat");
			FRow Args;
			Args.SetNumberField(TEXT("ordinal"), Ordinal + 1);
			FString Denied;
			if (C.Attempt([&] { return Beat(C, Key, Args, EBeat::Due); }, Denied)) return true;
			// What the player cannot pay or reach now is a missed beat. The rhythm goes on.
			if (IsNotNow(Denied, bFirst)) return C.Fail(Denied);
			Args.SetStringField(TEXT("reason"), Denied);
			return Beat(C, Key, Args, EBeat::Skip);
		}
		case FDue::EKind::Reaction:
		{
			Work = TEXT("reaction");
			Cause = LexToString(Event);
			const auto* Queue = Obj(*FindRow(C, Acts, Key), TEXT("outbox"));
			const auto* Job = Queue ? Obj(*Queue, Cause) : nullptr;
			if (!Job) return C.Fail(TEXT("stale_reaction"));
			const int64 Clock = Due.bAgain ? C.Now : FMath::Min(C.Now, Int(*Job, TEXT("queued_at"), C.Now));
			FRow Args;
			Args.SetNumberField(TEXT("event"), Event);
			Args.SetNumberField(TEXT("seq"), Int(*Job, TEXT("seq")));
			FString Refusal;
			if (C.Attempt([&] { return SettleReaction(C, Key, Args, Clock); }, Refusal)) return true;
			// A target that is gone or counters from before a reset never come back.
			const FString Lost = Refusal == TEXT("stale_callback") ? FString(TEXT("target_lost")) : CutOff(C, *FindRow(C, Acts, Key));
			if (Lost.IsEmpty()) return C.Fail(Refusal);
			Args.SetBoolField(TEXT("discard"), true);
			Args.SetStringField(TEXT("reason"), Lost);
			return SettleReaction(C, Key, Args, Clock);
		}
		case FDue::EKind::Listen:
			ChangeRow(C, Acts, Key).RemoveField(TEXT("listen_until"));
			return true;
		default:
			return true;
		}
	}

	/** What became of one activation: a piece was done or set aside, there was nothing to do, something else has to be
	 * settled first (the plan that queued a reaction, or effects that are due), or this plan has no steps left. */
	enum class EAdvance : uint8 { Done, Nothing, Later, Full };
	static EAdvance AdvanceOne(FESGContext& C, const FString& Key, bool bFirst)
	{
		TGuardValue<FString> As(C.Issuer, Str(*FindRow(C, Acts, Key), TEXT("issuer")));
		AdoptActivation(C, Key);
		const auto* S = FindRow(C, Acts, Key);
		if (!S) return EAdvance::Done;
		bool bLater = false;
		const auto Build = FindBuild(C, Str(*S, TEXT("build")));
		const FDue Due = EarliestOf(C, *S, Build.Get(), bLater);
		if (Due.Kind == FDue::EKind::None)
		{
			Settle(C, Key);
			return bLater ? EAdvance::Later : EAdvance::Nothing;
		}
		FString Refusal, Work, Cause;
		if (C.Attempt([&]
		{
			if (!DoPiece(C, Key, Due, bFirst, Work, Cause)) return false;
			if (FindRow(C, Acts, Key)) ClearAside(C, Key, Due.Piece);
			Settle(C, Key);
			return C.Error.IsEmpty();
		}, Refusal)) return EAdvance::Done;
		auto NotNow = [](const FString& Reason) { return IsNotNow(Reason, true) ? EAdvance::Later : EAdvance::Full; };
		if (IsNotNow(Refusal, bFirst)) return NotNow(Refusal);
		FString Why;
		if (C.Attempt([&]
		{
			SetAside(C, Key, Due.Piece, Work, Cause, Refusal);
			// An action that still has to end holds no button any more. A press may have waited for it.
			if (Due.Kind == FDue::EKind::End && !StartBuffered(C, LetGo(C, Key))) return false;
			Settle(C, Key);
			return C.Error.IsEmpty();
		}, Why)) return EAdvance::Done;
		if (IsNotNow(Why, bFirst)) return NotNow(Why);
		// The press that waited needs more than a whole plan by itself.
		SetAside(C, Key, Due.Piece, Work, Cause, Refusal);
		DropBuffer(C, LetGo(C, Key), Why);
		Settle(C, Key);
		return EAdvance::Done;
	}

	int64 NextActionWake(const FJsonObject& Root, int64)
	{
		int64 Next = -1;
		const auto* Module = Obj(Root, TEXT("dynamic_actions"));
		if (const auto* Rows = Module ? Obj(*Module, Acts) : nullptr)
			for (const auto& Pair : Rows->Values)
				if (const int64 At = Int(*AsRow(Pair.Value), TEXT("wake"), -1); At >= 0 && (Next < 0 || At < Next)) Next = At;
		return Next;
	}

	static bool AdvanceActions(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions || C.IsProviderReentry()) return C.Fail(TEXT("host_only"));
		const FString Only = Str(A, TEXT("activation"));
		const int64 Limit = Int(A, TEXT("limit"), 16);
		if (!OptionalIds(A, {TEXT("activation")}) || !OptionalIntegers(A, {TEXT("limit")}, 1, 64)) return C.Fail(TEXT("invalid_limit"));
		int32 Settled = 0;
		// Behind other steps of the same plan nobody is the first any more.
		const bool bOwnPlan = C.Events.IsEmpty();
		bool bMore = false;
		TSet<FString> Waiting;
		while (true)
		{
			// Earliest first over all players. Equal times go in order of the IDs.
			FString Key;
			int64 Best = MAX_int64;
			if (const auto* Rows = Family(C, Acts))
				for (const auto& Pair : Rows->Values)
				{
					const int64 At = Int(*AsRow(Pair.Value), TEXT("wake"), -1);
					if (At < 0 || At > C.Now || (!Only.IsEmpty() && FString(*Pair.Key) != Only) || Waiting.Contains(FString(*Pair.Key))) continue;
					if (At < Best || (At == Best && FString(*Pair.Key).Compare(Key, ESearchCase::CaseSensitive) < 0)) { Best = At; Key = FString(*Pair.Key); }
				}
			if (Key.IsEmpty()) break;
			if (Settled >= Limit) { bMore = true; break; }
			const EAdvance Did = AdvanceOne(C, Key, !Settled && bOwnPlan);
			if (!C.Error.IsEmpty()) return false;
			if (Did == EAdvance::Full) { bMore = true; break; }
			if (Did == EAdvance::Done) { ++Settled; continue; }
			// It cannot get on in this plan. The others have their turn, so one that has to wait stops nobody.
			Waiting.Add(Key);
			bMore |= Did == EAdvance::Later;
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("settled"), Settled);
		C.Output->SetBoolField(TEXT("more"), bMore);
		C.Output->SetNumberField(TEXT("next"), double(NextActionWake(*C.Root, C.Now)));
		return true;
	}

	/** What is still open, so a host that restarted finds everything again. */
	static bool PendingActions(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		const FString Owner = Str(A, TEXT("owner")), Action = Str(A, TEXT("action")), After = Str(A, TEXT("after"));
		const int64 Limit = Int(A, TEXT("limit"), 64);
		if (!OptionalIds(A, {TEXT("owner"), TEXT("action"), TEXT("after")}) || !OptionalIntegers(A, {TEXT("limit")}, 1, 256) || !OptionalFields(A, EJson::Boolean, {TEXT("stuck")})) return C.Fail(TEXT("invalid_limit"));
		auto List = MakeShared<FRow>();
		int32 Count = 0;
		bool bMore = false;
		if (const auto* Rows = Family(C, Acts))
			for (const FString& Key : SortedKeys(*Rows))
			{
				const auto& S = *Obj(*Rows, Key);
				if ((!Owner.IsEmpty() && Str(S, TEXT("issuer")) != Owner) || (!Action.IsEmpty() && Str(S, TEXT("action")) != Action) || (Bool(A, TEXT("stuck")) && !S.HasField(TEXT("stuck")))) continue;
				++Count;
				if (!After.IsEmpty() && Key.Compare(After, ESearchCase::CaseSensitive) <= 0) continue;
				if (List->Values.Num() >= Limit) { bMore = true; continue; }
				auto& Row = Ensure(*List, Key);
				Row.SetStringField(TEXT("owner"), Str(S, TEXT("issuer")));
				for (const TCHAR* Field : {TEXT("action"), TEXT("phase"), TEXT("revision"), TEXT("ordinal"), TEXT("due"), TEXT("wake"), TEXT("held_until"), TEXT("expires"), TEXT("input_slot"), TEXT("input_generation"),
					TEXT("sequence"), TEXT("started_at"), TEXT("scope"), TEXT("holder")}) if (const auto V = S.TryGetField(Field)) Row.SetField(Field, V);
				if (const auto* Stuck = Obj(S, TEXT("stuck"))) Row.SetObjectField(TEXT("stuck"), Clone(*Stuck));
				if (const auto* Queue = Obj(S, TEXT("outbox")); Queue && Queue->Values.Num())
				{
					Row.SetNumberField(TEXT("reactions"), Queue->Values.Num());
					Row.SetNumberField(TEXT("through"), Int(S, TEXT("through")));
				}
				if (const auto* Pending = Obj(S, TEXT("pending")))
					for (const auto& Pair : Pending->Values)
					{
						auto& Wait = Ensure(Ensure(Row, TEXT("waits")), FString(*Pair.Key));
						if (const auto* Contract = AsRow(Pair.Value)) for (const TCHAR* Field : {TEXT("provider"), TEXT("generation"), TEXT("target"), TEXT("result")}) if (const auto V = Contract->TryGetField(Field)) Wait.SetField(Field, V);
					}
				if (const auto* Branches = Obj(S, TEXT("branches")))
					for (const auto& Pair : Branches->Values)
					{
						const auto& Branch = *AsRow(Pair.Value);
						if (!Branch.HasField(TEXT("slot")) && !Branch.HasField(TEXT("due"))) continue;
						auto& Wait = Ensure(Ensure(Row, TEXT("branches")), FString(*Pair.Key));
						for (const TCHAR* Field : {TEXT("slot"), TEXT("provider"), TEXT("due")}) if (const auto V = Branch.TryGetField(Field)) Wait.SetField(Field, V);
						const auto& Frames = Arr(Branch, TEXT("frames"));
						if (Frames.Num()) if (const auto* Aim = Obj(*AsRow(Frames.Last()), TEXT("aim")))
						{
							Wait.SetStringField(TEXT("target"), Str(*Aim, TEXT("target")));
							if (Aim->HasField(TEXT("generation"))) Wait.SetField(TEXT("target_generation"), Aim->TryGetField(TEXT("generation")));
						}
					}
			}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Count);
		C.Output->SetObjectField(TEXT("activations"), List);
		C.Output->SetBoolField(TEXT("more"), bMore);
		C.Output->SetNumberField(TEXT("next"), double(NextActionWake(*C.Root, C.Now)));
		return true;
	}

	/** Forget a player who left for good. Work that is still open has to end first. */
	static bool ForgetPlayer(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		const FString Owner = Str(A, TEXT("owner"));
		if (!Id(Owner)) return C.Fail(TEXT("invalid_owner"));
		if (const auto* Rows = Family(C, Acts)) for (const auto& Pair : Rows->Values) if (Str(*AsRow(Pair.Value), TEXT("issuer")) == Owner) return C.Fail(TEXT("action_open"));
		int32 Removed = 0;
		TArray<FString> Builds;
		auto Drop = [&](const TCHAR* Name, TFunctionRef<bool(const FString&, const FRow&)> Mine)
		{
			const auto* Rows = Family(C, Name);
			if (!Rows) return;
			for (const FString& Key : SortedKeys(*Rows))
				if (const auto* Row = FindRow(C, Name, Key); Row && Mine(Key, *Row))
				{
					if (Row->HasTypedField<EJson::String>(TEXT("build"))) Builds.Add(Str(*Row, TEXT("build")));
					DropRow(C, Name, Key);
					++Removed;
				}
		};
		const FString Prefix = Owner + TEXT("|"), Memory = TEXT("owner|") + Prefix;
		for (const TCHAR* Name : {TEXT("sources"), TEXT("cached"), TEXT("checkpoints")}) Drop(Name, [&](const FString& Key, const FRow&) { return Key.StartsWith(Prefix, ESearchCase::CaseSensitive); });
		Drop(TEXT("memory"), [&](const FString& Key, const FRow&)
		{
			if (Key.StartsWith(Memory, ESearchCase::CaseSensitive)) return true;
			// Counters of one's own on a machine that everybody may use: object|lathe|alice|press.
			TArray<FString> Parts;
			Key.ParseIntoArray(Parts, TEXT("|"), false);
			return Parts.Num() == 4 && Parts[2].Equals(Owner, ESearchCase::CaseSensitive);
		});
		Drop(TEXT("holders"), [&](const FString& Key, const FRow&) { return Key == Owner; });
		Drop(TEXT("closed"), [&](const FString&, const FRow& Row) { return Str(Row, TEXT("issuer")) == Owner; });
		Drop(TEXT("drafts"), [&](const FString&, const FRow& Row) { return Str(Row, TEXT("owner")) == Owner; });
		for (const FString& Build : Builds) ReleaseBuild(C, Build);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Removed);
		return true;
	}

	/** One page of a saved world: old rows take their new shape, buttons of the last session come up. */
	void OpenActions(FESGContext& C, int64& Budget, bool& bMore)
	{
		// Other definitions were installed during play. The players are still here with their buttons down.
		if (!Opening::IsNewHost(C)) return;
		const FString Session = Opening::Host(C);
		auto Page = [&](const TCHAR* Name, TFunctionRef<bool(const FString&, const FRow&)> Wanted, TFunctionRef<bool(const FString&)> Do)
		{
			const auto* Rows = Family(C, Name);
			if (!Rows) return true;
			for (const FString& Key : SortedKeys(*Rows))
			{
				const auto* Row = FindRow(C, Name, Key);
				if (!Row || !Wanted(Key, *Row)) continue;
				if (Budget <= 0) { bMore = true; return false; }
				--Budget;
				FString Refusal;
				const bool bAgain = Str(*Row, TEXT("full")) == Session;
				const bool bDone = C.Attempt([&] { return Do(Key); }, Refusal);
				if (!bDone && IsNotNow(Refusal, bAgain))
				{
					// The work before it has filled this page. It comes first on the next one.
					ChangeRow(C, Name, Key).SetStringField(TEXT("full"), Session);
					bMore = true;
					return false;
				}
				if (bAgain && FindRow(C, Name, Key)) ChangeRow(C, Name, Key).RemoveField(TEXT("full"));
				if (bDone) continue;
				Opening::Report(C, FString(Name) + TEXT("/") + Key, Refusal);
				// The row stays as it is. It only must not be looked at again in this session.
				ChangeRow(C, Name, Key).SetStringField(TEXT("session"), Session);
			}
			return true;
		};
		auto Fresh = [&](const FString&, const FRow& Row) { return Str(Row, TEXT("session")) != Session; };
		if (!Page(TEXT("holders"), [&](const FString&, const FRow& Row)
		{
			if (Row.HasField(TEXT("sources")) || Row.HasField(TEXT("builds")) || Row.HasField(TEXT("memory"))) return Str(Row, TEXT("session")) != Session;
			const auto* Slots = Obj(Row, TEXT("inputs"));
			bool bInput = Row.HasField(TEXT("windows"));
			if (Slots) for (const auto& Pair : Slots->Values) bInput |= AsRow(Pair.Value) && AsRow(Pair.Value)->HasField(TEXT("buffer"));
			return bInput;
		}, [&](const FString& Key)
		{
			AdoptHolder(C, Key);
			auto& Row = ChangeRow(C, TEXT("holders"), Key);
			Row.RemoveField(TEXT("windows"));
			if (Obj(Row, TEXT("inputs"))) for (const FString& Slot : SortedKeys(*Obj(Row, TEXT("inputs")))) Ensure(Ensure(Row, TEXT("inputs")), Slot).RemoveField(TEXT("buffer"));
			return true;
		})) return;
		if (!Page(TEXT("scopes"), [&](const FString&, const FRow& Row) { return (Row.HasField(TEXT("memory")) || Row.HasField(TEXT("bound"))) && Str(Row, TEXT("session")) != Session; },
			[&](const FString& Key) { AdoptScope(C, Key); return true; })) return;
		if (!Page(Acts, Fresh, [&](const FString& Key)
		{
			AdoptActivation(C, Key);
			if (!FindRow(C, Acts, Key)) return true;
			auto& S = ChangeRow(C, Acts, Key);
			TGuardValue<FString> As(C.Issuer, Str(S, TEXT("issuer")));
			S.SetStringField(TEXT("session"), Session);
			const FString Place = FString(TEXT("activations/")) + Key, Pinned = Str(S, TEXT("build"));
			// A program that was changed on the disk is not the one that this action started with. It must not run.
			if (const auto Kept = FindBuild(C, Pinned); Kept && DigestOf(*Kept) != Pinned) ChangeRow(C, TEXT("builds"), Pinned).SetBoolField(TEXT("damaged"), true);
			const auto Build = PinnedBuild(C, Key);
			if (!Build)
			{
				// The host has to decide. Until then the action stands still, and its button is free.
				Opening::Report(C, Place, C.Error);
				C.Error.Reset();
				LetGo(C, Key);
				Settle(C, Key);
				return C.Error.IsEmpty();
			}
			if (!HandlersCurrent(C, *Build)) Opening::Report(C, Place, TEXT("handler_changed"));
			FString Refusal;
			const bool bAlone = Str(*FindRow(C, Acts, Key), TEXT("full")) == Session;
			// Nobody holds a button of the last session. What needs no button goes on.
			if (Str(*FindRow(C, Acts, Key), TEXT("phase")) == TEXT("active") && !EndOrOwe(C, Key, TEXT("restore"), Refusal, bAlone, true)) return false;
			if (!Refusal.IsEmpty() && !IsNotNow(Refusal, true)) Opening::Report(C, Place, Refusal);
			Settle(C, Key);
			return C.Error.IsEmpty();
		})) return;
		// Builds that nobody uses any more, and cached ones that are not what was saved.
		if (const auto* Rows = Family(C, TEXT("builds")))
			for (const FString& Key : SortedKeys(*Rows))
			{
				const auto Build = FindBuild(C, Key);
				if (Build && DigestOf(*Build) != Key) ChangeRow(C, TEXT("builds"), Key).SetBoolField(TEXT("damaged"), true);
				ReleaseBuild(C, Key);
			}
	}

	void PruneActions(FESGContext& C, int64 Before, Retention::FBudget& Budget)
	{
		static const FString Feature(TEXT("dynamic_actions"));
		auto Closed = [&](const FString&, const FJsonObject& Row) { return Retention::Ended(Row, Before); };
		for (const TCHAR* Name : {TEXT("closed"), TEXT("sources"), TEXT("scopes"), TEXT("checkpoints"), TEXT("withdrawn")}) Retention::Drop(C, Feature, Name, Budget, Closed);
		// Nobody can take anything from a draft whose time is over.
		Retention::Drop(C, Feature, TEXT("drafts"), Budget, [&](const FString&, const FJsonObject& Row) { return Retention::Ended(Row, Before) || Retention::Ended(Row, Before, TEXT("until")); });
		// A cooldown that is over and charges that are full say nothing any more. What counts visits stays.
		Retention::Drop(C, Feature, TEXT("memory"), Budget, [&](const FString&, const FJsonObject& Row)
		{
			for (const auto& Pair : Row.Values)
			{
				const bool bTime = Pair.Key == TEXT("ready_at") || Pair.Key == TEXT("full_at");
				if (Pair.Key == TEXT("recharge_ms")) continue;
				if (bTime ? Int(Row, *Pair.Key) >= Before : Pair.Key != TEXT("revision") && (Pair.Key != TEXT("generation") || Int(Row, TEXT("generation")))) return false;
			}
			return true;
		});
		TArray<FString> Builds;
		Retention::Drop(C, Feature, TEXT("cached"), Budget, [&](const FString&, const FJsonObject& Row)
		{
			if (!Retention::Ended(Row, Before, TEXT("used_at"))) return false;
			Builds.Add(Str(Row, TEXT("build")));
			return true;
		});
		for (const FString& Build : Builds) ReleaseBuild(C, Build);
	}
}

void RegisterESGActionWork()
{
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_advance"), &AdvanceActions, TEXT("host limit:count? activation:id? > settled:int more:bool next:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_pending"), &PendingActions, TEXT("host ask owner:id? action:id? after:id? limit:count? stuck:bool? > count:int activations:object more:bool next:int"));
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_forget"), &ForgetPlayer, TEXT("host owner:id > count:int"));
}
