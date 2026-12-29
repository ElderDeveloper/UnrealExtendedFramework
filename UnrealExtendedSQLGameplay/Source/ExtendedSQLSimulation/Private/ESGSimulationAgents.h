// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationDays.h"
#include "ESGSimulationState.h"
#include "ESGSimulationProviders.h"

namespace ESG::Simulation
{
	/** One decision of one agent: every alternative that was looked at, the winner and the best of the others. */
	struct FDecision
	{
		FContext& C;
		const FRow& Plan;
		const FString Agent;
		int64 Tick = 0;
		/** The decision has to be made again no later than this. */
		int64 Limit = LastTick;
		FString Duty, Post, Source, Job;
		/** What the names in its conditions stand for. */
		FRow Names;
		/** An order of the host. It brings its own choices, and the habits of the agent have no say in it. */
		bool bDirect = false;
		int64 Duration = 0, Priority = MIN_int64;
		int32 Step = INDEX_NONE;
		/** The shift that was chosen, and until when its place or that of another choice is open. */
		int32 Shift = INDEX_NONE;
		int64 Closing = LastTick;
		/** What a routine must not give twice in a row. */
		FString Last;
		/** The clock of the days. A decision that looks at it is made again when the host moves the days. */
		const Day::FClock Clock;
		bool bDaily = false;
		/** The duty at whose place the agent is, what is left of the way to it, and the minutes for one step of a way. */
		FString Stand;
		int64 Left = 0;
		double Pace = 0;
		TSharedRef<FRow> Why = MakeShared<FRow>();
		Providers::FQuestions Questions;

		FDecision(FContext& InC, const FRow& InPlan, const FString& InAgent, int64 InTick);
		bool Chosen() const { return !Duty.IsEmpty(); }
		/** The way from the place of one duty to that of another, and from where the agent is. */
		int64 Way(const FString& From, const FString& To);
		int64 WayTo(const FString& To) { return Left + Way(Stand, To); }
		/** Whether the place of a duty is open at a tick, and the hours that say so. */
		bool IsOpen(const FString& At, int64 When, FSpan& Hours);
		/** Until when the agent can stay with a duty. A shift begins or ends, and the way to it takes its time. */
		int64 StaysUntil(const FString& With, int32 Own);
		/** Something better may be possible from this tick on. */
		void Later(int64 At) { if (At > Tick) Limit = FMath::Min(Limit, At); }
		/** Keep the strongest alternative that did not win. */
		void Reject(const FString& Name, int64 Score, const TCHAR* Reason);
		void Choose(const TCHAR* From, const FString& Name, int64 Score);
	private:
		int64 Other = MIN_int64;
	};

	/** Generation and token of a request, where it names them, are those of the agent now. */
	bool IsCurrent(const FRow& Worker, const FRow& A);
	/** The agent with a current handle. A host may leave out generation and token, a stale one is refused. */
	bool Handle(FContext& C, const FRow& A, FString& Agent);
	/** The tick at which an agent begins something new. What follows in the same update as the end of the work
	 * before it begins at that end, so a slow frame costs nobody time. A host may name the tick with "at". */
	bool StartTick(FContext& C, const FRow& Worker, const FRow& A, int64 Earliest, int64& Out);
	/** End what an agent does and set it free at a tick. */
	void SetFree(FContext& C, const FString& Agent, const FString& Duty, int64 Tick, const FString& Source);
	/** Bring the next decision of a scheduled agent forward. A busy agent only remembers the cause. */
	void WakeAgent(FContext& C, const FString& Agent, const FString& Cause, bool bInterrupt);
	/** The schedule of this agent is asleep while a scene, a job or a journey keeps it. */
	bool Asleep(const FRow& Root, const FString& Agent, const FRow& Worker);
	/** Where a duty is done: at the post that a choice names, or at the one of the described activity. An activity with
	 * room for several has a post for each of them, such as forge, forge_2 and forge_3. This is the one that the agent has
	 * or else the first free one. FreeAt is the tick at which a full place has room again. */
	FString PlaceOf(const FRow& Root, const FString& Duty, const FString& Named, const FString& Agent, int64 Tick, int64* FreeAt = nullptr);
	/** Remove a schedule and what it listens to. */
	void Unschedule(FContext& C, const FString& Agent);
	/** Stop the triggers of a schedule, and start them again under the present name of the agent. */
	void StopListening(FContext& C, const FString& Agent);
	bool ListenAgain(FContext& C, const FString& Agent);
	/** Make the decision that is due now. The context already carries its logical tick. */
	bool SettleWake(FContext& C, const FString& Agent);
	/** Give an agent a schedule whose choices have been checked. */
	bool Install(FContext& C, const FString& Agent, const TSharedRef<FRow>& Plan);
	/** The choices of a schedule or a direct order, checked once and bound to the versions that they name. Null after a refusal. */
	TSharedPtr<FRow> PlanOf(FContext& C, const FRow& A);
	/** A new person, without a call of its own for each. */
	bool RegisterAgent(FContext& C, const FRow& A);
	/** The next decision of one agent, or of the whole queue, as an answer. */
	void TellNextDuty(FContext& C, const FString& Agent);
	bool RegisterAgents();

	/** Offers on the job board for this agent. */
	bool PickJob(FDecision& D);
	/** Begin a job and return its name. An offer with several openings gives each worker a job of its own. */
	FString BeginJob(FContext& C, const FString& Agent, const FString& Job, int64 Tick);
	/** Put a job back on the board with the work that is left. */
	void ReturnJob(FContext& C, const FString& Job);
	/** A job that ends by itself, and an offer that nobody took in time. */
	bool FinishJob(FContext& C, const FString& Job);
	bool ExpireOffer(FContext& C, const FString& Job);
	/** End open work without any of its steps. */
	bool DropJob(FContext& C, const FString& Job);
	/** Take somebody out of everything that waits for people: places, groups and scenes. */
	void Withdraw(FContext& C, const FString& Member);
	/** The same for a person, with post, job, journey and schedule. Then end the record. */
	void Retire(FContext& C, const FString& Agent);
	/** A newer description exists for this agent or for something in its schedule. */
	bool IsOutdated(const FRow& Root, const FString& Agent, const FRow& Worker);
	bool AdoptDefinitions(FContext& C, const FString& Agent);
	bool RegisterWork();

	/** How a viewer sees an agent: member, spectator or nothing. */
	FString AudienceRole(const FRow& Root, const FString& Agent, const FString& Viewer);
	bool IsPoint(const FRow* Point);
	/** End a journey at the point that is reached at this tick. */
	void StopRoute(FContext& C, const FString& Agent, int64 Tick, const FString& Duty);
	/** A journey that arrives by itself has reached its end. */
	bool FinishRoute(FContext& C, const FString& Agent);
	/** What a viewer of this role may see of an agent. */
	void ShowWork(const FRow& Root, const FString& Agent, const FString& Role, int64 Now, FRow& Out);
	void RegisterRoutes();
	bool ViewWork(FContext& C, const FRow& A);
}
