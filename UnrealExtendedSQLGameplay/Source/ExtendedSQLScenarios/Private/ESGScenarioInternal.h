// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"
#include "ESGRetention.h"
#include "ESGValidation.h"
#include "ESGScenarioAuthority.h"

/** Rows of this feature in one scope:
 * runs         one head per run: state, leader, revisions, clock and what it waits for or still owes. It stays small.
 *              A finished run of the first release stays one record with everything inside until it is pruned.
 * plans        the definition that a run was created with. Only a new quote or a migration changes it.
 * members      run/participant, one admission each, with the steps that give back a reserved seat.
 * forks        run/fork, one activation of a phase with its branches, and run/fork/subject for the copy of a member or a
 *              team. saved holds the forks of the last checkpoint.
 * lots, falls  run/lot and run/participant/life.
 * rounds       run/round or run/round/attempt. stakes and payments have IDs of their own.
 * awards       run/occurrence/slot/player, a reward whose recipients were fixed when it was earned.
 * once         player, names of the awards that a character gets only once in this world.
 * brackets     run/bracket with its seeds and rules. matches run/bracket/match.
 * returns      run/player, where a member still has to go.
 * definitions  scenarios that many runs share, with their phases and edges.
 * providers    systems that the host has installed, with what they offer and their steps for a checkpoint and the end. */
namespace ESG::Scenarios
{
	using namespace ESG::World;
	/** A row that stays in memory while a plan replaces it. */
	using FHeld = TSharedPtr<const FRow>;
	inline constexpr int64 LastTick = 9007199254740991LL;

	namespace Part
	{
		inline constexpr const TCHAR* Members = TEXT("members");
		inline constexpr const TCHAR* Forks = TEXT("forks");
		inline constexpr const TCHAR* Saved = TEXT("saved");
		inline constexpr const TCHAR* Lots = TEXT("lots");
		inline constexpr const TCHAR* Falls = TEXT("falls");
		inline constexpr const TCHAR* Rounds = TEXT("rounds");
		inline constexpr const TCHAR* Returns = TEXT("returns");
		inline constexpr const TCHAR* Awards = TEXT("awards");
		inline constexpr const TCHAR* Brackets = TEXT("brackets");
		inline constexpr const TCHAR* Matches = TEXT("matches");
	}

	const FRow* Family(const FRow& Root, const TCHAR* Name);
	FHeld Hold(const FRow* Rows, const FString& Key);
	FRow& Table(FContext& C, const FString& Name);
	/** The plan has no calls or events left, so nothing else fits either. The other reason of IsNotNow, effects that have to
	 * be settled first, stops only the work that touches them. */
	inline bool PageFull(const FString& Reason) { return IsNotNow(Reason, false) && !IsNotNow(Reason, true); }
	inline bool Trusted(const FContext& C) { return !C.bResolvedIntent && !C.VisibleQuestions; }

	/** The head of a run and its definition. Look it up again after a change or after any authored step. */
	struct FRun
	{
		FString Key;
		FHeld Head, Plan;
		explicit operator bool() const { return Head.IsValid() && Plan.IsValid(); }
		const FRow& operator*() const { return *Head; }
		const FRow* operator->() const { return Head.Get(); }
		bool Is(const TCHAR* State) const { return Str(*Head, TEXT("state")) == State; }
	};
	FRun FindRun(const FRow& Root, const FString& Key);
	/** The time on the clock of a run. It stands still during a pause. */
	inline int64 ClockOf(const FContext& C, const FRow& Head) { return FMath::Min(C.Now, Int(Head, TEXT("paused_at"), C.Now)); }
	/** The name of a draw that belongs to one run. The seed tells it from an earlier run with the same ID. */
	inline FString StreamOf(const FRun& Run, const FString& What) { return Run.Key + TEXT("|") + LexToString(Int(*Run.Plan, TEXT("seed"))) + TEXT("|") + What; }
	/** Who leads the run, or did so last. Without anybody it is the first who was admitted. */
	FHeld LeaderOf(const FRow& Root, const FRun& Run);
	/** A seat that was given up before the run began. Its player has nothing to do with the run. */
	inline bool GaveUp(const FRow& P) { return Str(P, TEXT("state")) == TEXT("cancelled"); }
	/** The run of a command. The epoch and the writer must be the current ones. A question and an authored step
	 * of the run itself may leave the epoch out. */
	FRun RunOf(FContext& C, const FRow& A, bool bQuestion = false);
	bool Authorized(FContext& C, const FRow& Head, const FRow& A);
	/** The head for changes. The record of an older save is divided into rows first. */
	FRow& Edit(FContext& C, const FString& Run);
	/** Count a change of the roster, the inventory or the objectives. */
	void Bump(FContext& C, const FString& Run, const TCHAR* Field);

	FHeld PartOf(const FRow& Root, const TCHAR* Kind, const FString& Run, const FString& Key);
	/** Keys of one kind without the run, in order. */
	TArray<FString> PartsOf(const FRow& Root, const TCHAR* Kind, const FString& Run);
	FRow& EditPart(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Key);
	void PutPart(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Key, const TSharedRef<FRow>& Row);
	void DropPart(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Key);

	/** Fill the names of a run into a step or a condition: "@run.id", "@run.epoch", "@run.leader" and the given ones,
	 * such as "@run.fork". An unknown one refuses. Names that an inner step gives to its own steps, such as the player of
	 * a reward, stay until these run. */
	bool Bind(FContext& C, const FRow& Root, const FString& Run, FValue& V, const TMap<FString, FValue>& Names);
	/** Refuse a name that nobody can fill in at this place. More holds the names beside those that every step knows. */
	bool CheckNames(FContext& C, const FValue& V, std::initializer_list<const TCHAR*> More, const FString& Path);
	/** Run authored steps of a run with these names. A step that names no owner means the player As, by default the
	 * issuer of the command. */
	bool Perform(FContext& C, const FString& Run, const TArray<FValue>& Work, const TMap<FString, FValue>& Names = {}, const FString& As = {});
	/** Whom the stored steps of a definition mean when they name nobody: the issuer when that is a member, otherwise
	 * the player who leads the run. An alarm has no bag. */
	FString ActorOf(const FContext& C, const FString& Run);
	/** The first data action of the project in these steps that is not installed, or nothing. */
	FString NotInstalled(const FContext& C, const FValue& Steps);
	inline FValue Text(const FString& Value) { return MakeShared<FJsonValueString>(Value); }
	inline FValue Number(int64 Value) { return MakeShared<FJsonValueNumber>(double(Value)); }
	/** Check the steps under one field of a definition before anybody pays for it. */
	bool CheckList(FContext& C, const FRow& V, const TCHAR* Field, const FString& Path = {});
	/** Operations in a list of steps, with those inside a choice or another list. */
	int64 CountSteps(const FValue& V);

	inline bool Spectates(const FRow& P) { return Str(P, TEXT("role")) == TEXT("spectator"); }
	inline bool Standing(const FRow& P)
	{
		return !Bool(P, TEXT("final")) && !Bool(P, TEXT("arriving")) && Bool(P, TEXT("connected")) && !Spectates(P) && Str(P, TEXT("state")) == TEXT("standing");
	}
	/** The admission of a player that counts now: the open one, otherwise the last. */
	FHeld AdmissionOf(const FRow& Root, const FString& Run, const FString& Player);
	/** What events and views say about a member. */
	TSharedRef<FRow> Shown(const FRow& P);

	/** Steps that may end one run. The rest of a plan is left for the command, the seats and the events. */
	inline constexpr int64 EndSteps = 160;
	/** Empty, or the first required provider that is missing or has another version. */
	FString MissingProvider(const FContext& C, const FRow& Plan, const FRow& A);
	/** Refuse a run that misses a provider, or that could not end in one plan together with the steps of its providers. */
	bool CheckProviders(FContext& C, const FRow& Plan, const FRow& A);
	/** The names under which a definition asks for this provider. Its own one comes first. */
	TArray<FString> NamesOf(const FRow& Root, const FRow& Plan, const FString& Provider);
	/** Run one list of steps of every provider of a run. With Skipped a refused list is named there and left out. */
	bool TellProviders(FContext& C, const FString& Run, const TCHAR* List, const TMap<FString, FValue>& Names, FRow* Skipped = nullptr);
	void Elect(FContext& C, const FString& Run);
	/** Team minimums and the rule for the last member, after somebody left, fell or lost the connection. bNow ends an
	 * empty run although its time to come back is not over. */
	void CheckCrew(FContext& C, const FString& Run, bool bNow = false);
	/** Nobody is left to go on. The open phases are lost, whatever attempts they still have. True when one of them leads somewhere
	 * then. */
	bool FailPhases(FContext& C, const FString& Run);
	/** Where the run goes when too few have come to the meeting, "too_few" of the definition. */
	bool CheckTooFew(FContext& C, const FRow& Definition);
	/** Give up a lobby soon after its last member has left, unless the definition lets it wait for others. */
	bool LobbyLeft(FContext& C, const FString& Run);
	/** Decide how the run ends. It is settled at once by the host or by the next wake. bCrew: the crew rules ended it, so
	 * nobody is left who would settle its open rounds. */
	void Conclude(FContext& C, const FString& Run, bool bSuccess, const FString& Reason, bool bCrew = false);
	void Resolve(FContext& C, const FString& Run, const FString& Participant, const FString& Outcome);
	/** Give up a seat before the run begins. What it reserved goes back, or stays due if a bag is full. */
	bool ReleaseSeat(FContext& C, const FString& Run, const FString& Participant);
	bool RecordLoss(FContext& C, const FRun& Run, const FRow& P, const FRow& A);
	bool Prepare(FContext& C, const FRun& Run, const FRow& A);
	bool ReleaseTravel(FContext& C, const FRun& Run, const FRow& A, bool& bAborted);
	/** One page of a cancelled run: seats first, then the compensation and the providers. With Skipped the run closes
	 * although one of these fails, and the refused list is named there. */
	bool CancelPage(FContext& C, const FString& Run, int32 Limit, FRow* Skipped = nullptr);
	/** From now on nobody joins. The player who leads now is the one that the compensation means. */
	void Close(FContext& C, const FString& Run);
	/** Begin to cancel and do what fits into this plan. The next wake goes on with the rest. */
	bool BeginCancel(FContext& C, const FString& Run, int32 Limit, bool bSkip);
	void CloseMembers(FContext& C, const FString& Run, bool bSuccess);
	void QueueReturns(FContext& C, const FString& Run, const FString& Destination);
	/** bOwe: close the run in any case and keep a list of steps due that cannot run now. */
	bool SettleRun(FContext& C, const FString& Run, bool bSuccess, const FRow& A, bool bOwe = false);
	/** Run what a closed run still owes: one list of its definition or of a provider. */
	bool PayOwed(FContext& C, const FString& Run);
	/** Close a run in a copy that cannot run steps. All of them stay due. */
	void OweEverything(FContext& C, const FString& Run, bool bSuccess);
	bool ExitOpen(const FContext& C, const FRun& Run, const FRow& A, FRow* Preview = nullptr);
	/** Choose a site for every branch of a fork that is not stored yet. Without a run nothing is taken yet. */
	bool PlanSites(FContext& C, const FString& Run, const FString& Fork, FRow& Row, const FRow& A);

	bool CheckPhases(FContext& C, const FRow& Definition, TArray<FValue>& Unreachable);
	/** A phase of this name, or one of its visits such as "wave_2". */
	bool NamesPhase(const FRow& Phases, const FString& Name);
	/** Open a phase of the definition. False when its visits are used up. */
	bool EnterPhase(FContext& C, const FString& Run, const FString& Phase, int64 Sequence, const FString& Parent);
	/** Commit the result of a fork when it is certain. bTimeout says that no more timely evidence can come. */
	bool Decide(FContext& C, const FString& Run, const FString& Fork, bool bTimeout);
	/** Fields of a phase that spare the host its code: "crew", "proofs", "finds", "rounds", "on_round" and "enough". */
	bool CheckAuthored(FContext& C, const FRow& Phase, const FRow* Teams, const FString& Path, bool bShared);
	/** The phase of the definition that a fork belongs to, or null. */
	const FRow* PhaseOf(const FRun& Run, const FRow& Fork);
	/** Somebody of the crew carries from now on what a branch holds. */
	bool FindGoods(FContext& C, const FString& Run, const FString& Fork, const FString& Branch, const FString& Participant);
	/** The next round of a phase begins: the same branches with all their attempts and the whole time. */
	bool NextRound(FContext& C, const FString& Run, const FString& Fork, int64 Cause);
	bool BeginRound(FContext& C, const FString& Run, const FString& Fork);
	/** What a failed run does not cost, by "loses" of its definition. */
	void Spare(FContext& C, const FString& Run, const TArray<FString>& Lots);
	/** Give goods that somebody has brought home to their owners. A full bag leaves them to be claimed later. */
	void HandOver(FContext& C, const FString& Run);
	/** The time to meet is over: begin with those who are ready, or call it off. */
	bool Gather(FContext& C, const FString& Run);
	/** The held lots of one member. */
	TArray<FString> LotsOf(const FContext& C, const FString& Run, const FString& Participant);
	/** Look again at every open fork of a run. */
	bool DecideAll(FContext& C, const FString& Run);
	/** Try what follows from a finished phase again. */
	bool GoOnNow(FContext& C, const FString& Run, const FString& Fork);
	/** Give every member or team that takes part its copy of each open phase, and take those away that are gone. */
	bool MatchSubjects(FContext& C, const FString& Run);
	/** Check a complete definition, with the actions of the project that it needs. */
	bool CheckPlan(FContext& C, const FRow& Plan);
	/** Everybody who is in the run has a team in this definition. */
	bool CheckRoster(const FContext& C, const FRun& Run, const FRow& Plan);
	/** Note that something due was refused. The alarm tries it again later, and gives up after some tries. */
	void SetAside(FContext& C, const TCHAR* Kind, const FString& Run, const FString& Key, const FString& Reason);
	/** Move every deadline of a run, for a pause or for a checkpoint. */
	void ShiftClock(FContext& C, const FString& Run, int64 By);

	/** Money that still belongs to somebody or is still on its way. */
	bool Unpaid(const FRow& Stake);
	/** The time to go home from a closed run is over. */
	bool Forgotten(const FRow& Root, const FString& Run, int64 Now);
	/** Something of a closed run still belongs to somebody or has to happen. */
	bool Closing(const FRow& Root, const FString& Run, int64 Now);
	/** Void the open rounds of a run that nobody can settle any more. No step runs: the stakes become refunds, and a
	 * sponsor is owed until the host pays. */
	void VoidRounds(FContext& C, const FString& Run);
	bool LockAtCutoff(FContext& C, const FString& Run, const FString& Round);

	/** The time to choose is over: take the choice that the author named, or let the award go. */
	bool CloseAward(FContext& C, const FString& Run, const FString& Key);
	/** Hand over what did not fit into the plan that gave it. */
	bool DeliverAward(FContext& C, const FString& Run, const FString& Key);
	TSharedRef<FRow> AwardView(const FRow& Award);
	TSharedRef<FRow> RoundView(const FRow& Round);
	TSharedRef<FRow> StakeView(const FRow& Stake);
	TSharedRef<FRow> StandingsOf(const FRow& Root, const FString& Run, const FString& Bracket);
	/** What a member may know about a match. */
	TSharedRef<FRow> MatchView(const FRow& Match);
	/** Identifies the open session to clients without naming its writer. */
	FString Projection(FContext& C);
	/** The revisions that a player names for the exit are still the current ones. */
	bool Fresh(const FRow& Head, const FRow& A);

	int64 NextDue(const FRow& Root, int64 Now);
	void Open(FContext& C, int64& Budget, bool& bMore);
	void Prune(FContext& C, int64 Before, Retention::FBudget& Budget);

	void RegisterRuns();
	void RegisterPhases();
	void RegisterCargo();
	void RegisterRounds();
	void RegisterTravel();
	void RegisterAwards();
	void RegisterBrackets();
	void RegisterViews();
	void RegisterCare();
	void RegisterVisits();
	void RegisterAuthored();
}
