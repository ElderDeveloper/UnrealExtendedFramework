// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGActionRun.h"

namespace ESG::Dynamic
{
	/** The press belongs to the player. What the definition asks and does belongs to its author, also when a guest
	 * pressed: a hidden fact stays readable for a condition, and a step of the author needs no right of the guest. */
	struct FAuthor
	{
		explicit FAuthor(FESGContext& C) : Guest(C.bResolvedIntent, false), Questions(C.VisibleQuestions, nullptr) {}
	private:
		TGuardValue<bool> Guest;
		TGuardValue<const TArray<FString>*> Questions;
	};

	/** The build that an activation started with. Null after a refusal. */
	TSharedPtr<FRow> PinnedBuild(FESGContext& C, const FString& Key);
	/** A running or an ended activation. */
	const FRow* AnyActivation(const FESGContext& C, const FString& Key);
	/** A number of the definition, such as "cooldown.ms", or what an input or a sample of the start made of it. */
	int64 NumberOf(const FRow& Activation, const FRow& Build, const FString& Path, int64 Default);
	FActionRun PulseRun(FESGContext& C, const FString& Key, const TSharedRef<FRow>& Build, int64 Ordinal);
	/** The player who acts, with the place that the start named. */
	FAim SelfAim(const FESGContext& C, const FString& Key);

	/** Fill in the declared inputs of a press. A guest may not set those that belong to the host. */
	bool TakeInputs(FESGContext& C, const FRow& Args, const FRow& Build, FRow& Into, bool bGuest);
	/** Accept one start. Window holds the price of a follow-up, which takes the place of the opening costs. bGuest says
	 * who pressed, because a press that had to wait starts within the plan of somebody else. */
	bool Admit(FESGContext& C, const FRow& Args, const FChosen& Chosen, const FList* WindowCosts, bool bGuest);
	/** The window that this press may use. Null when there is none, a refusal when the named one is closed. A question has
	 * no button yet, so any slot will do for it. Key is the row of the window. */
	const FRow* FindWindow(FESGContext& C, const FRow& Args, int64 At, bool bAnySlot, FString& Key);
	bool UpdateTargets(FESGContext& C, const FString& Key, const FRow& Build, const FRow& Args);

	/** The host settles or denies a beat now. Due and Skip do the same at the time for which it was planned,
	 * so a slow frame loses no beat that came before the button was released. */
	enum class EBeat : uint8 { Settle, Deny, Due, Skip };
	bool Beat(FESGContext& C, const FString& Key, const FRow& Args, EBeat Kind);
	/** Settle a pulse whose last waiting branch is done. */
	bool CompleteBeat(FESGContext& C, const FString& Key, const TSharedRef<FRow>& Build, int64 Clock);
	/** Report one target of a pulse, if the definition wants that. With a reason it failed. */
	void TellTarget(FESGContext& C, const FString& Key, const FRow& Build, int64 Ordinal, const FAim& Aim, const FString& Reason);
	/** Save what is left of a run, count the change of the counters and store its trace. */
	bool FinishRun(FESGContext& C, const FString& Key, const TSharedRef<FRow>& Build, FActionRun& Run);

	/** End an activation once. Cause says why: finished, denied, timeout, lease, released, cancelled, interrupted,
	 * swap, owner_lost, disconnect, restore, scope_reset, scope_changed, not_owner or a reason of the host. Without
	 * bSteps the commands of the definition are left out. Without bNext the press that waits for the button does not
	 * start, because another one takes the button over. */
	bool End(FESGContext& C, const FString& Key, const FString& Phase, const FString& Cause, bool bSteps = true, bool bNext = true);
	/** End it for swap, owner_lost, disconnect, restore or lease as its definition wants, or let it go on without its button. */
	bool EndFor(FESGContext& C, const FString& Key, const FString& Event);
	/** The same when nobody waits for the answer. If a command of the ending is refused, the end is tried again later and
	 * the button is free all the same. Refusal says why. False when it only cannot be done now: the plan has no room,
	 * although it had other things to do (not bAlone), or effects that are due come first. The caller comes again then.
	 * While a world opens (bOpening) nobody settles effects, so the alarm does this ending right after it. */
	bool EndOrOwe(FESGContext& C, const FString& Key, const FString& Event, FString& Refusal, bool bAlone = false, bool bOpening = false);
	/** What the definition wants at an event that ends actions: keep, release or cancel. */
	FString PolicyFor(const FRow& Build, const TCHAR* Event, const TCHAR* Default);
	/** The button of this action counts as released, and the action does not go on without it. */
	bool IsLeaseOver(const FRow& Activation, const FRow& Build, int64 At);
	/** The action goes on without its button. It gives up lease and slot, so the next press finds the button free. Returns
	 * the slot, because a press may wait for it. */
	FString LetGo(FESGContext& C, const FString& Key);
	/** The activation that a button belongs to, or nothing. */
	FString HolderOf(const FESGContext& C, const FString& Slot);

	/** Tell when the activation needs somebody again. The alarm reads nothing else. */
	void Reschedule(FESGContext& C, const FString& Key);
	/** The same for every activation whose counters a reset or another owner has taken away. */
	void RescheduleCutOff(FESGContext& C);
	/** Save the time of the next deadline and let a finished activation leave. */
	void Settle(FESGContext& C, const FString& Key);
	bool WriteView(FESGContext& C, const FString& Key);
	void Notify(FESGContext& C, const FString& Key, const FString& Event, TFunctionRef<void(FRow&)> More);
	void ShowCues(FESGContext& C, const FString& Key, const FRow& Build, const TCHAR* On, const FString& Target = {}, const FRow* Point = nullptr, const FString& Event = {});

	/** Continue a branch that waited in a graph, with the answer in Args or after its time ran out. With bAgain it was
	 * refused before, so its next timer counts from now. */
	bool ContinueBranch(FESGContext& C, const FString& Key, int64 Number, const FString& Outcome, const FRow& Args, bool bAgain = false);
	bool LeaveHeld(FESGContext& C, const FString& Key);
	/** Give up everything that still waits together with this branch. */
	bool DiscardWaits(FESGContext& C, const FString& Key, int64 Number, const FString& Reason);
	/** A queued reaction answers a result that is certain. In the plan that queued it nothing is certain yet. */
	bool IsConfirmed(const FESGContext& C, const FRow& Job);
	/** Settle or drop the oldest queued reaction. Clock is the time for which it was planned. */
	bool SettleReaction(FESGContext& C, const FString& Key, const FRow& Args, int64 Clock);
	/** Due work that was refused steps back and is tried later, less and less often, in the end once an hour. Only this piece
	 * waits. What else the activation has to do goes on, its deadlines above all. Work that effects have to come before
	 * is due at once, and that is no failed try. */
	void SetAside(FESGContext& C, const FString& Key, const FString& Piece, const FString& Work, const FString& Cause, const FString& Reason);
	/** The piece was done or has gone. */
	void ClearAside(FESGContext& C, const FString& Key, const FString& Piece);
	/** The end of this activation was refused and is tried again. Until then nothing new happens in it. */
	bool IsEndOwed(const FRow& Activation);
	/** Drop the presses that wait and the open windows of the player who acts. */
	void DropPresses(FESGContext& C, const FString& Reason);
	/** Drop the press that waits for this slot. */
	void DropBuffer(FESGContext& C, const FString& Slot, const FString& Reason);
	/** Start the press that waited for this slot, if the slot is free. False only when this has to wait for another plan. */
	bool StartBuffered(FESGContext& C, const FString& Slot);
	bool ValidLease(int64 Now, int64 Until);
}
