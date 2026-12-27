// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"

namespace ESG::Quests
{
	using namespace ESG::World;

	// One run per rule_record in newly created worlds. A legacy run called "runs"
	// has a string 'run'. An entry of the new family called "run" is an object.
	FRow& RunTable(FRow& Module, bool bCreate = false);
	bool CheckTerms(FESGContext& C, const FRow& A, TSet<FString>& RewardIds, bool bStep = false);
	bool PinTerms(FESGContext& C, FRow& Run, const FRow& Definition);
	bool Eligible(FESGContext& C, const FRow& Row, const FString& Field, bool& bAllowed);
	bool AllowedViewer(const FRow& Run, const FString& Player);
	bool MatchesRoles(const FRow& Run, const FRow& Step, const FRow& Event);
	bool Change(FESGContext& C, FRow& Run, const FRow& A);
	bool Recover(FESGContext& C, FRow& Run, const FRow& A);
	bool Track(FESGContext& C, FRow& Run, const FRow& A);
	bool Journal(FESGContext& C, const FRow& A);
	bool Earn(FESGContext& C, FRow& Run, const FRow& Step, const FString& Actor, const FRow* Event = nullptr);
	bool Collect(FESGContext& C, FRow& Run, const FRow& A);
	bool ChooseReward(FESGContext& C, FRow& Run, const FRow& A);
	bool QueueRewards(FESGContext& C, FRow& Run);
	bool Paid(const FRow& Run, const FString& Player, const FString& Key);
	bool Meter(FESGContext& C, const FRow& Run, const FRow& Step, int64& Value);
	bool Inspect(FESGContext& C, const FRow& A);
	bool Publish(FESGContext& C, const FRow& A);
	bool Tracker(FESGContext& C, const FRow& A);
	bool RebindGraph(FESGContext& C, FRow& S, const FRow& A, const TArray<FValue>& Ordered, int64 Threshold);
	void VisibleClaims(const FRow& Run, const FString& Player, FRow& View);
}
