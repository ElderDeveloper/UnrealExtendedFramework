// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"
#include "ESGValidation.h"
#include "ESGScenarioAuthority.h"

namespace ESG::Scenarios
{
	using namespace ESG::World;
	FRow& Table(FContext& C, const FString& Name);
	FRow* RunOf(FContext& C, const FRow& A);
	bool Authorized(FContext& C, const FRow& Run, const FRow& A);
	void RegisterRounds();
	void RegisterCargo();
	void RegisterTravel();
	void Elect(FRow& Run);
	void Resolve(FContext& C, FRow& Run, FRow& P, const FString& Outcome);
	bool RecordLoss(FContext& C, FRow& Run, const FRow& P, const FRow& A);
	bool PlanSites(FContext& C, FRow& Run, FRow& Fork, const FRow& A);
	bool Prepare(FContext& C, FRow& Run, const FRow& A);
	bool ReleaseTravel(FContext& C, FRow& Run, const FRow& A, bool& Aborted);
	bool ProvidersMatch(const FRow& Definition, const FRow& A);
	void CloseMembers(FContext& C, FRow& Run, bool Success);
	void QueueReturns(FRow& Run, const FString& Destination);

	inline bool Standing(const FRow& P)
	{
		return !Bool(P, TEXT("final")) && !Bool(P,TEXT("arriving")) && Bool(P, TEXT("connected")) &&
			Str(P, TEXT("role")) != TEXT("spectator") && Str(P, TEXT("state")) == TEXT("standing");
	}
}
