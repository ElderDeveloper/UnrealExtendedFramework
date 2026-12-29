// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"

namespace ESG::Quests
{
	using namespace ESG::World;

	/** Counts, amounts and times stay whole numbers that a double can hold. */
	inline constexpr int64 MaxUnits = 9007199254740991LL;
	inline constexpr int32 MaxSteps = 64, MaxPeople = 1024, MaxDistinct = 4096;
	/** A moment that lies so much later. A sum that a double cannot hold stands for never. */
	inline int64 Later(int64 At, int64 By) { return By >= MaxUnits - At ? MaxUnits : At + By; }

	// ---- Records. One run is one record of the family "runs". Its definition is pinned inside it.

	/** Null when there is no such run. Old worlds, which keep each run as a family of its own, answer too. */
	const FRow* FindRun(const FRow& Root, const FString& Run);
	/** The record for changes, with its reading position up to date. Call it again after actions of a definition
	 * ran, because they may have replaced the rows. */
	FRow& EditRun(FESGContext& C, const FString& Run);
	/** All runs in no particular order. Visit returns false to stop. */
	void EachRun(const FRow& Root, TFunctionRef<bool(const FString& Run, const FRow& Row)> Visit);
	TArray<FString> RunNames(const FRow& Root, TFunctionRef<bool(const FRow& Row)> Wanted);
	const FRow* Rows(const FRow& Root, const TCHAR* Family);
	inline bool IsActive(const FRow& S) { return Str(S, TEXT("status")) == TEXT("active"); }
	inline bool IsOpen(const FRow& S) { return IsActive(S) || Str(S, TEXT("status")) == TEXT("ready"); }
	/** A run that waits for the host, or whose owner has taken it to another world, reads no events. */
	inline bool IsReading(const FRow& S) { return IsActive(S) && !S.HasField(TEXT("held")) && !S.HasField(TEXT("travelling")); }
	const FRow* StepOf(const FRow& S, const FString& Name);
	const FRow* ProgressOf(const FRow& S, const FString& Name);

	// ---- The event log. A run in step with the others only moves its own position when something happened to it.

	int64 Committed(const FRow& Root);
	/** The last event so far, with those that this plan has already emitted. */
	int64 Latest(const FESGContext& C);
	int64 Trimmed(const FRow& Root);
	const FRow* EventAt(const FRow& Root, int64 Seq);
	/** How far a run has read, on its own or together with all others. */
	int64 Reached(const FRow& Root, const FString& Run, const FRow& S);
	/** Keep the events that the run still needs and release the others. Call it after every change of a run. */
	void KeepPlace(FESGContext& C, const FString& Run);

	// ---- Names, patterns and conditions

	/** What "$name" stands for in patterns, conditions and actions of one run. */
	struct FNames
	{
		const FRow* Run = nullptr;
		TSharedPtr<const FRow> Roles;
		FString Step;
		/** Whoever hands something in, for "$actor". */
		FString Actor;
		FValue Find(const FString& Token) const;
	};
	/** Replace every text that Find knows, at any depth. A quest that is started inside keeps its own names. */
	FValue Filled(const FValue& Value, TFunctionRef<FValue(const FString& Token)> Find, int32 Depth = 0);
	/** "shop" is a field of the event, "payload.shop" a field inside one of its objects. */
	FValue Reach(const FRow& Event, const FString& Path);
	bool IsPath(const FString& Path);
	/** An ID, a whole number or a flag as the name of a thing. Empty for everything else. */
	FString Label(const FValue& Value);
	bool ValidPattern(const FRow& Pattern, const TSet<FString>& Names);
	/** Why receives the first test that failed. */
	bool Matches(const FRow& Pattern, const FRow& Event, const FNames& Names, FString* Why = nullptr);
	/** Who played which role at a place of the log. A role that was lost by then belongs to nobody. */
	TSharedPtr<const FRow> RolesAt(const FRow& S, int64 Seq = MAX_int64);
	/** Everybody who plays a role or has played it last, for the rewards. */
	TSharedPtr<const FRow> LastRoles(const FRow& S);
	/** Who did it, or nobody. The host may write down what happened by itself. */
	inline FString ActorOf(const FRow& Event) { return Bool(Event, TEXT("actorless")) ? FString() : Str(Event, TEXT("actor")); }

	/** Later events count as not yet happened. The default is the present. */
	struct FMoment
	{
		int64 Seq = MAX_int64, At = MAX_int64, Clock = MAX_int64;
		/** Somebody has watched since then, so nothing that the condition asks about has changed. */
		bool bWatched = false;
	};
	enum class EAnswer : uint8 { No, Yes, Open };
	/** Ask a condition of a definition for the owner of the run. It reads rows of its own, so it changes nothing,
	 * never refuses the plan and costs none of its steps. Open: there is no answer, Reason says why. Actor is the
	 * person who hands something in. */
	EAnswer Ask(FESGContext& C, const FRow& S, const FString& Step, const FValue& Condition, const FMoment& When, FString& Reason, const FString& As = {}, const FString& Actor = {});
	/** The live amount of a step, fractions included. What somebody can hand in is the amount of this person. */
	bool Meter(FESGContext& C, const FRow& S, const FRow& Step, double& Value, const FMoment& When = {}, FString* Reason = nullptr, const FString& Actor = {});

	// ---- Watching what conditions ask about

	/** Rows that a question reads: a part of the world, if possible of one owner and under one name. "*" is any. */
	struct FAsked { FString Part, Owner, Key; };
	/** Everything that can change the answer of a condition. Who is asked when it names nobody. */
	void WhatItAsks(const FRow& Root, const FValue& Condition, const FString& Who, TArray<FAsked>& Out);
	/** Whether an event of the log says that one of these things has changed. */
	bool Tells(const FRow& Event, const TArray<FAsked>& Asked);
	/** Whether a condition counts this event, or any event at all if there is no name. */
	bool Counts(const TArray<FAsked>& Asked, const FString& Event = {});
	/** What the live amount of a step asks, or nothing. */
	FValue MeterOf(const FRow& Step);
	/** What this row, a run or a definition, has noted that it asks. */
	TArray<FAsked> AskedBy(const FRow& Row);
	/** Note what the open conditions of a run ask about. Every change of a run comes here. */
	void KeepWatch(FESGContext& C, const FString& Run);
	/** For a run that is taken away while it still waits for something. */
	void ForgetWatch(FESGContext& C, const FString& Run);
	/** The same for a quest that begins by itself under a condition. */
	void WatchOffer(FESGContext& C, const FString& Quest);
	void ForgetOffer(FESGContext& C, const FString& Quest);
	/** Bring these notes in line with the runs of a saved world. False when Budget did not suffice. */
	bool MendWatch(FESGContext& C, int64& Budget);
	/** The first quest of a world begins these notes. */
	void BeginWatch(FESGContext& C);
	/** The follow-up behind every plan. */
	bool FollowWorld(FESGContext& C);
	/** Ask every condition once more with the next wake. Something can have changed while nobody watched. */
	void LookAgain(FESGContext& C);
	/** Whether a new amount of a pool of this owner can matter to a quest. */
	bool CanMatter(const FRow& Root, const FString& Owner);
	/** The rows from before the running plan while earlier work is settled, otherwise null. */
	const FRow*& Earlier();
	/** The rows of the other features that the work in progress has to look at. */
	inline const FRow& OtherRows(const FESGContext& C) { return Earlier() ? *Earlier() : *C.Root; }
	/** Settle everything of these runs that was due until now. The flag of a run is not used. */
	void SettleUntilNow(FESGContext& C, const TMap<FString, bool>& Names);
	/** What a look at an open step finds. */
	enum class ELook : uint8 { Nothing, Done, Failed };
	/** Note says why there is no answer. */
	ELook LookAt(FESGContext& C, const FRow& S, const FRow& Step, const FMoment& When, FString& Note);

	// ---- Counting

	inline int64 TargetOf(const FRow& Step)
	{
		return Str(Step, TEXT("counts")) == TEXT("in_order") ? Arr(Step, TEXT("sequence")).Num() : Int(Step, TEXT("target"), 1);
	}
	/** True when a step counts from a moment that lies before its own opening. */
	bool CountsEarly(const FRow& Step);
	/** Whether an event may count for a step. It changes nothing. Why names the first test that failed. */
	bool Qualifies(const FRow& Root, const FRow& S, const FRow& Step, const FRow& P, const FRow& Event, FString* Why = nullptr);
	/** Who has done it for this step: the actor, or the one of this run whose event it is with "contributors":"person". */
	FString DoerOf(const FRow& Root, const FRow& S, const FRow& Step, const FRow& Event);
	/** Count one qualifying event. True when it completes the step. */
	bool Credit(FESGContext& C, FRow& S, const FRow& Step, FRow& P, const FRow& Event, bool bRecount);
	void AddShare(FRow& P, const FString& Person, int64 Units);
	void ForgetUse(FESGContext& C);
	/** The boundary that a step with "since" starts to count behind. */
	bool Boundary(FESGContext& C, const FRow& S, const FRow& Step, FRow& P, int64 High);

	// ---- Definitions

	const FRow* Definition(const FRow& Root, const FString& Quest);
	/** Check a definition as a whole and return its steps in the order in which they are settled. */
	bool CompileGraph(FESGContext& C, const FRow& A, TArray<FValue>& Ordered, int64& Threshold);
	/** Write out what a live amount asks when it names no question. Then a renamed fact is followed into it. */
	void NameMeasures(FRow& Terms);
	/** Put the arguments of a run into its definition. */
	bool Prepared(FESGContext& C, const FRow& A, TSharedRef<FRow>& Out);
	/** The day of a calendar at a place of the log, or -1 for a calendar that nobody has made. */
	/** The day of a calendar at an event, or the day of the world ("world") at this time. -1 for a calendar that nobody has made. */
	int64 DayAt(const FRow& Root, const FString& Clock, int64 Now, int64 Seq = MAX_int64);
	bool CheckActions(FESGContext& C, const FRow& Row, const TCHAR* Field, const TCHAR* Refusal, bool bNeeded = false);
	bool CheckCondition(FESGContext& C, const FRow& Row, const TCHAR* Field);
	bool CheckFields(FESGContext& C, const FRow& Row, const TCHAR* Known, const TCHAR* Refusal);
	bool CheckTerms(FESGContext& C, const FRow& Quest, const FRow& A, TSet<FString>& RewardIds, bool bStep = false);
	/** Every name that a definition may write after a dollar sign, besides those of a payment. */
	TSet<FString> NamesOf(const FRow& A);
	bool Define(FESGContext& C, const FRow& A);
	bool RebindGraph(FESGContext& C, FRow& S, const FRow& A, const TArray<FValue>& Ordered, int64 Threshold);
	/** Take over a newer definition. The run is left as it was when it cannot. */
	bool Upgrade(FESGContext& C, const FString& Run, const FRow& A);
	bool Rename(FESGContext& C, const FRow& A);
	/** Make what is counted by now the base of every later recount. */
	void Rebase(FRow& Entry, const FRow& Def);

	// ---- People and terms

	bool PinTerms(FESGContext& C, FRow& S, const FRow& A);
	bool HasGroup(const FRow& S);
	/** Whether the run has a list of its people at all, and who was on it at a place of the event log. */
	bool KnowsCrew(const FRow& S);
	bool WasMember(const FRow& S, const FString& Person, int64 Seq);
	/** The people of a run now. A group may have changed since the last event that the run has read. */
	bool InCrew(const FRow& Root, const FRow& S, const FString& Person);
	bool AllowedViewer(const FRow& Root, const FRow& S, const FString& Person);
	/** The owner, or somebody whom the definition lets act for a crew. */
	bool MayAct(const FRow& Root, const FRow& S, const FString& Person);
	bool Change(FESGContext& C, FRow& S, const FRow& A);
	bool Recover(FESGContext& C, const FString& Run, const FRow& A);
	/** Run steps of a definition for somebody, with the rights of the host who wrote it. Key names what they are for: a
	 * step that is refused and tried again draws the same numbers, so nobody can wait for better ones. With bGives a
	 * grant that was given before is refused, because it gives nothing now. */
	bool HostSteps(FESGContext& C, const FString& As, const TArray<FValue>& Work, TFunctionRef<FValue(const FString& Token)> Find, const FString& Key, bool bGives);
	bool SetPause(FESGContext& C, FRow& S, bool bPause, const TCHAR* By, int64 At);
	/** Since when somebody is away, or -1. */
	int64 AwaySince(const FRow& Root, const FString& Person);
	/** Let the time of a run stand still or go on from a moment on, as the people who are here decide. */
	bool FollowPresence(FESGContext& C, FRow& S, int64 At);
	bool Presence(FESGContext& C, const FRow& A);
	void FollowGroup(FRow& S, const FRow& Event, int64 Gone);
	/** Whether this event closed the group that the run belongs to, not an earlier one of the same name. */
	bool ClosesGroup(const FRow& S, const FRow& Event);
	/** True for a run of a group that is no more. A new one with the same name has nothing to do with it. */
	bool HasLostGroup(const FRow& Root, const FRow& S);
	/** The people of a new run as they were when it opened. */
	void PinCrew(FESGContext& C, FRow& S);
	bool LoseRole(FESGContext& C, FRow& S, const FString& Role);

	// ---- The run itself

	/** Read events up to Through, at most Limit of them, and settle everything that became due in between. At the end
	 * of the log the timers and conditions of this moment follow. */
	bool ReadEvents(FESGContext& C, FRow& S, int64 Through, int64 Limit);
	/** End what ran out before a moment. */
	bool EndUntil(FESGContext& C, FRow& S, int64 Next);
	bool SettleGraph(FESGContext& C, FRow& S, const FString& Actor);
	/** Ask the open steps. With bFresh only those that have just opened. */
	bool SettleLive(FESGContext& C, FRow& S, const FMoment& When, bool bFresh = false, bool* bMoved = nullptr);
	bool SkipStep(FESGContext& C, FRow& S, const FString& Name, const TCHAR* Reason);
	/** Complete an open step without asking its conditions. */
	bool FinishStep(FESGContext& C, FRow& S, const FRow& Step, FRow& P, const FString& Actor);
	/** The parts of a checked definition that a run is played by. */
	void PinGraph(FRow& S, const FRow& A, const TArray<FValue>& Ordered, int64 Threshold);
	void CloseReady(FESGContext& C, FRow& S);
	bool Finalize(FESGContext& C, FRow& S, const FString& Result, const FString& Actor, const FString& Reason);
	bool Start(FESGContext& C, const FRow& A);
	/** Open a run. Cause is the event that begins it by itself, or null when somebody accepts it. */
	bool Accept(FESGContext& C, const FRow& A, const FRow* Cause);
	/** Whether this person may accept for the owner. */
	bool MayAccept(const FESGContext& C, const FRow& A, const FString& Owner);
	/** Whether a run may start at a moment, by default now. Refuses with the reason. NextAt receives the earliest time if
	 * a wait would help. */
	bool Admit(FESGContext& C, const FRow& A, const FString& Owner, const FMoment& When, int64& NextAt, FRow& Past);
	bool Recount(FESGContext& C, FRow& S, const FRow& A);
	/** The terms of a start: what the world knows under this name and what this start adds to it. */
	bool Offer(FESGContext& C, const FRow& Args, TSharedRef<FRow>& Out);
	FString OwnerOfOffer(const FESGContext& C, const FRow& A);
	void Describe(FESGContext& C, const FString& Run, bool bHost, FRow& Out);
	/** The required steps that were missing. A player learns only of those that the journal has shown. */
	TArray<FValue> BlockingFor(const FRow& S, bool bHost);
	/** True for a step whose role is lost, so nobody can go on with it. */
	bool WaitsForRole(const FRow& S, const FRow& Step);
	/** Keep the counts of a finished run that leaves, so limits and rests still hold. */
	void Remember(FESGContext& C, const FString& Run, const FRow& S);
	const FRow* Remembered(const FRow& Root, const FRow& Of);
	/** What is remembered of a run that has left, and how it ended. */
	const FRow* RememberedRun(const FRow& Root, const FString& Run, FString& Status);
	bool Forget(FESGContext& C, const FRow& A);

	// ---- Journeys of a character

	/** True while the things of this person are in another world. What is paid here meanwhile would be lost on the return. */
	bool IsAbroad(const FRow& Root, const FString& Person);
	bool IsVisiting(const FRow& Root, const FString& Person);
	bool Carry(FESGContext& C, const FRow& A);

	// ---- Rewards

	/** A name that hangs on the text alone. */
	FString NameOf(const TCHAR* Prefix, const FString& Text);
	void Earn(FESGContext& C, FRow& S, const FRow& Step, const FString& Actor, const FRow* Event = nullptr);
	bool Collect(FESGContext& C, const FString& Run, const FRow& A);
	bool ChooseReward(FESGContext& C, FRow& S, const FRow& A);
	bool AssignReward(FESGContext& C, FRow& S, const FRow& A);
	bool ForfeitReward(FESGContext& C, FRow& S, const FRow& A);
	/** Plan the automatic payments and the contents that a reward fixes when it is earned. With bNow the contents are fixed
	 * at once. A page of the reader leaves that until everybody has read, because it runs steps of others. */
	void PlanRewards(FESGContext& C, const FString& Run, bool bNow = true);
	/** Try a payment again as if it had never been refused. */
	void RetryPlan(FRow& Plan, int64 Now);
	/** True for an automatic reward that nobody has planned, as in saves of earlier versions. */
	bool LacksPlan(const FRow& Root, const FRow& S);
	/** Pay what is due, at most Budget payments. A payment that cannot be made waits with its reason. */
	void PayDue(FESGContext& C, const FString& Run, int64& Budget, int64& Count);
	/** Every payment that waits for the world: who it is for, and the condition, or null for somebody who is away. */
	void EachWait(const FRow& S, TFunctionRef<void(const FString& Reward, const FString& Plan, const FString& Person, const FValue& When)> Visit);
	/** Try the payments again that wait for something which has come true. */
	bool WakePayments(FESGContext& C, const FString& Run);
	/** How many quests and triggers in a row have led to this event without anybody doing something. Rules writes it down,
	 * so a circle of them comes to an end, also one that leads over other features. */
	inline int64 ChainOf(const FRow& Event) { return Int(Event, TEXT("~chain")); }
	/** True for a run that ended in the moment it began, without anybody doing something. */
	bool WasInstant(const FRow& S);
	/** The steps of "on_fail". They belong to the owner and run with the rights of the host who wrote them. */
	bool TakePenalty(FESGContext& C, const FString& Run);
	/** When something is paid or taken by itself next, or -1. */
	int64 NextPayment(const FRow& S);
	/** The rewards of a quest that has to be handed in are paid after that. */
	inline bool ComesLater(const FRow& S, const FRow& Claim) { return Bool(Claim, TEXT("quest_reward")) && Str(S, TEXT("status")) == TEXT("ready"); }
	bool Paid(const FRow& S, const FString& Person, const FString& Key);
	/** Note that a person has received a claim. Nothing is planned for it any more. */
	void MarkPaid(FRow& Claim, const FString& Person, const FString& Receipt);
	bool Owes(const FRow& S, const FString& Person = {});
	/** Mark a finished run that owes nothing. Only such a run may leave the save. */
	void Close(FESGContext& C, FRow& S);
	void VisibleClaims(const FRow& S, const FString& Person, FRow& Out);

	// ---- Questions and views

	/** Whose things a step with "hand_in" measures for this viewer: the own ones, or for somebody outside those of the owner. */
	FString HandsIn(const FRow& Root, const FRow& S, const FString& Person);
	bool Track(FESGContext& C, FRow& S, const FRow& A);
	bool Journal(FESGContext& C, const FRow& A);
	bool Inspect(FESGContext& C, const FRow& A);
	bool Days(FESGContext& C, const FRow& A);
	bool Publish(FESGContext& C, const FRow& A);
	bool Tracker(FESGContext& C, const FRow& A);
	bool Explain(FESGContext& C, const FRow& A);
	bool CanStart(FESGContext& C, const FRow& A);
	bool Claims(FESGContext& C, const FRow& A);
	bool Backlog(FESGContext& C, const FRow& A);

	// ---- Work that happens by itself

	/** One bounded page of everything that is due: new events, deadlines, conditions, payments, quests that begin. */
	bool SettleAll(FESGContext& C, const FRow& A);
	bool Repair(FESGContext& C, const FRow& A);
	int64 ReaderAt(const FRow& Root, const FString& Name);
	/** The run that keeps a reader of its own under this name, or an empty text. */
	FString RunOfReader(const FString& Reader);
	bool HasOwnReader(const FRow& Root, const FString& Run);
	/** Where all runs in step stand, or -1 when nobody reads. This is the position itself. The reader in Rules only
	 * keeps the events behind it, and an operator can take it away. */
	int64 SharedPlace(const FRow& Root);
	void SetSharedPlace(FESGContext& C, int64 Place);
	/** True for a run that reads for itself: it looks at the past, counts again or comes from an older save. */
	bool ReadsAlone(const FRow& Root, const FString& Run, const FRow& S);
	bool BeginsAlone(const FRow& Root);
	/** World milliseconds of the earliest work, or -1. */
	int64 NextWork(const FRow& Root, int64 Now);
	void OpenWorld(FESGContext& C, int64& Budget, bool& bMore);
	/** A page of the shared reader that is not finished yet: its end, or the place of the reader. */
	int64 JointPlace(const FRow& Root);
}
