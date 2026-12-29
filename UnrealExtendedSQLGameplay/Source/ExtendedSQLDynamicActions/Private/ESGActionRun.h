// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGActionMemory.h"
#include "ESGDynamicBuild.h"

namespace ESG::Dynamic
{
	/** Whom a step works on. The index and the count divide a shared amount. */
	struct FAim
	{
		FString Target;
		int64 Epoch = 0;
		int32 Index = 0, Count = 1;
		TSharedPtr<FRow> Point;
	};

	/** One step on the way from the entry of a graph to the step that runs now. */
	struct FFrame
	{
		const FRow* Node = nullptr;
		FPlace At;
		FString Address, Outcome;
		TSet<FString> Path;
		/** The next child and the round of a repeat or an each. */
		int32 Child = 0, Turn = 0, Turns = 1;
		/** A loop with a beat: the time between its turns, when it began, and when it is over at the latest. */
		int64 Every = 0, Since = 0, Ends = 0;
		/** It lasts only as long as the button is down. */
		bool bHeld = false;
		FAim Aim;
		/** Exactly one child runs: the pick of a choice. */
		bool bSingle = false;
		bool bEntered = false;
		TArray<FAim> Items;
	};

	/** One line of work: a target of a pulse, a reaction or a member of a group. It can stop at a wait. */
	struct FBranch
	{
		int64 Number = 0;
		FString Entry;
		TArray<FFrame> Stack;
		/** Frames below this one belong to the branch that opened the group. */
		int32 Floor = 0;
		int32 Generation = 0;
		double Coefficient = 1;
		FRow Values, Samples;
		TSharedPtr<FRow> Cause;
		enum class EState : uint8 { Running, Waiting, Joining, Arrived, Done } State = EState::Running;
		FString Slot, Provider;
		int64 Due = 0;
		TSharedPtr<FBranch> Parent;
		FString Member;
		int32 Open = 0;
		FRow Results;
	};
	using FBranchRef = TSharedRef<FBranch>;

	/** Everything that one pulse or one deferred reaction does. All its draws, its visit budget and its
	 * sets of handled targets belong together, also when it stops at waits and goes on after a reopen. */
	struct FActionRun
	{
		FESGContext& C;
		const FString Key;
		TSharedRef<FRow> Build;
		/** "p3" for the third pulse, "r17" for reaction 17, "s2" for the second report of the world. */
		FString Name, Stream;
		int64 Pulse = 0;
		/** Whose visits this work uses: those of the pulse, or those of the report that caused it. */
		FString Origin;
		/** The time for which this work was planned. Timers count from it, so a slow frame does not stretch them. */
		int64 Clock = 0;
		/** Work that was refused before starts its timers again. */
		bool bAgain = false;
		int32 Remaining = 192;
		bool bTrace = false, bTruncated = false;
		FList Trace;
		/** Every command with its final arguments goes into the price list of a quote, when one is open. */
		FList* Commands = nullptr;
		/** Only write the steps of a list down for the quote. */
		bool bDry = false;
		struct FPrice
		{
			explicit FPrice(FList& Into) : Before(Current()) { Current() = &Into; }
			~FPrice() { Current() = Before; }
			static FList*& Current();
		private:
			FList* Before;
		};
		FRow Samples, Handled;
		TArray<FString> Direct;
		TArray<FBranchRef> Branches;

		FActionRun(FESGContext& InContext, const FString& InKey, const TSharedRef<FRow>& InBuild) : C(InContext), Key(InKey), Build(InBuild), Clock(InContext.Now), Commands(FPrice::Current()) {}
		const FRow& Activation() const { return *FindRow(C, TEXT("activations"), Key); }

		/** Sample what the definition asks for at one moment. */
		bool Sample(const TCHAR* At, FRow& Into, const FFrame* Frame = nullptr, const FBranch* Branch = nullptr);
		/** Replace the tokens of a row outside a graph, such as a question or a cue. */
		bool Describe(FRow& Row, const FString& Target);
		/** Run a list of steps with every token replaced. As the author, or as this feature when it owns the handles. */
		bool List(const FList& Steps, const FString& Where, bool bAuthor, const FAim& Aim, const FString& Beat = {});

		bool Start(const FString& Entry, const FRow& Graph, const FAim& Aim, int32 Generation, double Coefficient, const TSharedPtr<FRow>& Cause = nullptr, const FRow* Values = nullptr);
		/** Reactions in the order of their signals. */
		bool Drain();
		/** Let the rules hear a signal that came from outside. */
		bool React(const FSignal& Signal) { Signals.Add(Signal); return Drain(); }
		int32 Waiting() const;

		/** Whom the pulse has reached so far, also in its reactions of a later plan. */
		void LoadAreas();
		/** Save the branches that wait, or remove the saved run when none is left. */
		void Save();
		bool Load(const FString& RunName);
		FBranch* Find(int64 Number);
		/** Take the answer of a branch that waits. A wrong one changes nothing. */
		bool Answer(FBranch& Branch, const FValue& Given);
		/** Continue a branch after its answer or its time limit. */
		bool Resume(FBranch& Branch, const FString& Outcome);
		/** The time limit of a group ran out: its open members end here. */
		bool Expire(FBranch& Branch);
		/** The button came up. The loop of this branch that lasts as long as it is down is over, and the rest goes on. */
		bool Release(FBranch& Branch);
		/** The target whose graph a branch belongs to. Null for the branch of a reaction. */
		const FAim* TargetOf(const FBranch& Branch) const;
		/** A graph of this target still waits somewhere. */
		bool IsWaiting(const FAim& Target) const;
		/** The target failed. Everything that still waits for it ends. */
		void Drop(const FAim& Target);

	private:
		TArray<FSignal> Signals;
		TMap<FString, int32> Ordinals;
		FString NextStream(const FString& Purpose);
		uint32 Place(const FString& Purpose);
		FValue Look(ERef Kind, const FString& Word, const FBranch* Branch, const FFrame* Frame, const FString& Unique, const FString& Beat) const;
		bool Bind(FRow& Row, const FBranch* Branch, const FFrame* Frame, const FString& Unique, const FString& Beat = {});
		bool Test(const FValue& When, const FBranch& Branch, const FFrame& Frame, const FString& Where, bool& bPass, bool* bUnknown = nullptr);
		bool Walk(const FList& Steps, const FString& Where, bool bAuthor);
		bool Walk(const FBranchRef& Branch);
		bool Enter(const FBranchRef& Branch);
		bool Next(FBranch& Branch);
		bool Action(FBranch& Branch);
		bool Choose(FBranch& Branch);
		bool Each(FBranch& Branch);
		bool Pause(FBranch& Branch);
		bool Rest(FBranch& Branch, int64 Until);
		static void Leave(FBranch& Branch, int32 Frame);
		bool Group(const FBranchRef& Branch);
		bool Finish(const FBranchRef& Branch);
		bool Join(const FBranchRef& Parent, bool bTimeout);
		void Forget(const FBranch& Ancestor);
		bool Queue(const FRow& Rule, const FSignal& Signal, const TSharedRef<FRow>& Cause);
		void Push(FBranch& Branch, const FRow& Node, const FPlace& At, const FAim& Aim, const TSet<FString>& Path);
		void Raise(const FBranch& Branch, const FFrame& Frame, const TSharedPtr<FRow>& Contact);
		const FRow* GraphOf(const FString& Entry) const;
		FString MemoryFor(const FRow& Row) const;
	public:
		/** Run a part that may fail alone. Its signals and branches go with it. */
		bool Alone(TFunctionRef<bool()> Body, FString& Refusal);
	};

	/** How long the button was down at this time, and how many of the declared steps that reached. */
	int64 HeldMs(const FRow& Activation, int64 At);
	int32 LevelOf(const FRow& Build, int64 Held);
	/** The branch that stands in a loop which lasts as long as the button is down, or zero. */
	int64 HeldBranch(const FRow& Activation);
	/** Drop the visits and the reached targets of pulses for which nothing is open any more. */
	void CloseBudgets(FRow& Activation, const FRow& Build);
	/** Only the originating evidence. The program and its random stream stay out of what a provider sees. */
	FNode CauseOf(const FRow& Job);
	FString BeatId(const FString& Activation, int64 Beat);
}
