// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGDynamicRows.h"

namespace ESG::Dynamic
{
	/** Stacks of one modifier over all sources of a player. */
	struct FStacks
	{
		int64 Layer = MAX_int64, Count = 0;
		FRow Sources;
	};
	using FGrants = TMap<FString, FStacks>;

	struct FCompiled
	{
		/** What runs. The same definition and the same stacks give the same content. */
		FNode Build = MakeShared<FRow>();
		/** Why it looks like this: sources, matches, folded numbers and notes. Never stored. */
		FNode Report = MakeShared<FRow>();
		/** Revisions of the shared templates and modifiers that went into it. */
		FRow Uses;
	};

	/** Where a node stands. An inserted node gets a namespace of its own, a wrapped original keeps its address. */
	struct FPlace
	{
		FString Base;
		TArray<FString> Homes;
		FString Address(const FRow& Node) const;
		FPlace Below(const FRow& Node, const FRow& Child) const;
	};
	FString EdgeOf(const FRow& Node);
	/** The name of an entry of a pool or a member of a group. Two upgrades may add one of the same name. */
	FString EntryOf(const FRow& Node);
	/** The condition for taking the way to this step at all. "when" of a branch is something else: the choice between its arms. */
	FValue GateOf(const FRow& Node);
	bool IsChoice(const FString& Type);
	FString RuleKey(const FRow& Rule);

	/** One signal of a graph. */
	struct FSignal
	{
		FString Name, Source, Address, Target;
		int64 TargetGeneration = 0;
		int32 Generation = 0;
		double Coefficient = 1;
		FString Slot;
		TSet<FString> Path;
		TSharedPtr<FRow> Point, Carry;
	};
	bool Hears(const FRow& Build, const FRow& Rule, const FSignal& Signal);

	/** The largest path through a graph with all reactions that it can cause. */
	struct FWorkBound
	{
		int32 Visits = 0, Jobs = 0;
		/** The branch that costs most, for the report. */
		FString Path;
		void Add(const FWorkBound& Cost, int32 Times = 1);
	};
	struct FReactionBounds
	{
		const FRow& Build;
		TMap<FString, FWorkBound> Memo;
		FWorkBound Reaction(const FRow& Rule, int32 Generation);
		FWorkBound Node(const FRow& N, const FPlace& At, int32 Generation, bool bCanFire, TSet<FString> Path = {}, int32 Depth = 0);
		FWorkBound Root(int32 Targets);
		/** Visits that are left for a pulse and room in the queue of the activation. */
		bool Fits(FESGContext& C, const FRow& Activation, const FString& Origin, int64 Remaining, int32 Targets);
	};
	/** Whose visits a queued reaction uses. */
	FString OriginOf(const FRow& Job);

	/** A number of a definition with its range, such as "warmup" or "follow_ups.combo.closes_ms". */
	struct FNumber
	{
		FString Path;
		int64 Low, High;
		/** An input or a sample of the start may decide it. The others are needed before that. */
		bool bLater = true;
		const TCHAR* Round = TEXT("nearest");
	};
	/** Every such number that the definition can have. Publication, compiler and start go by the same list. */
	void EachNumber(const FRow& Definition, TFunctionRef<void(const FNumber& Number)> Visit);
	FValue ValueAt(const FRow& Definition, const FString& Path);

	bool ValidDefinition(FESGContext& C, const FRow& Definition, FProblems& P);
	bool CheckModifier(FESGContext& C, const FRow& Modifier, const FString& Where, bool bShared, FProblems& P);
	/** What is wrong with the steps that a shared modifier adds, whatever action it will meet. Its templates are in place. */
	bool CheckInsertions(FESGContext& C, const FRow& Modifier, const FString& Where, FProblems& P);
	/** The same for a template, as far as it can be told without the parameters of its use. */
	bool CheckTemplate(const FRow& Node, const FString& Where, FProblems& P);
	/** A shared modifier applies to this action, before any other upgrade. */
	bool Concerns(FESGContext& C, const FRow& Expanded, const FRow& Modifier);
	/** Build what the definition and the stacks make together. A modifier whose exact edit has no step is left out with a note. */
	bool Compile(FESGContext& C, const FRow& Definition, const FGrants& Grants, FCompiled& Out, FProblems& P);

	bool HandlersCurrent(const FESGContext& C, const FRow& Build);

	/** The build of a start: from the cache when nothing relevant changed, compiled otherwise. */
	struct FChosen
	{
		TSharedPtr<FRow> Build, Report;
		/** Key of the stored build, empty for a preview. */
		FString Key;
		int64 Definition = 0, Inputs = 0, Compiles = 0;
	};
	bool ChooseBuild(FESGContext& C, const FRow& Args, bool bTrial, FChosen& Out);
	const FRow* FindDefinition(const FESGContext& C, const FRow& Args, int64& Revision);
	bool ReplaceSource(FESGContext& C, const FRow& Args);
	/** What one more stack of a modifier would do to a published action of this player. */
	bool JudgeOffer(FESGContext& C, const FString& Action, const FString& Modifier, FString& Reason);

	bool ValidPoint(const FRow* Point);
	const FRow* RuleOf(const FRow& Build, const FRow& Job);
}
