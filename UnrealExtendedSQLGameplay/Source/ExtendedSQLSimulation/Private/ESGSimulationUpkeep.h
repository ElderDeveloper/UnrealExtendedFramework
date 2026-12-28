// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

namespace ESG::Simulation
{
	/** Settle something at an earlier tick than the present one, for example the end of a job that is reported late. */
	struct FAtTick
	{
		FAtTick(FContext& C, int64 Tick);
	private:
		TGuardValue<int64> Clock, Stamp;
	};
	/** Run steps that follow from something that has already happened. If they are refused, they stay owed with
	 * their reason, and the event that caused them stands. */
	void RunOrOwe(FContext& C, const TCHAR* Kind, const FString& Id, const TArray<FValue>& Steps, const FString& Author, const FRow& Names = FRow());
	/** Due work is older than the host allows. Newcomers have to wait. */
	bool Overloaded(const FContext& C);
	/** The scheduled agent that decides next, or nothing. */
	FString FirstWake(const FRow& Root);
	/** The earliest due tick of the whole module, or -1. */
	int64 NextDue(const FRow& Root, int64 Now);
	/** The same for the rows of a commit. It also remembers when each family is due, as long as that family lives. */
	int64 NextOfCommitted(const FRow& Root, int64 Now);
#if WITH_DEV_AUTOMATION_TESTS
	/** Compare the agenda of every page with a look at the whole world. */
	void CheckAgenda(bool bOn);
	/** The earliest due tick without anything that is known from before. */
	int64 NextByLooking(const FRow& Root);
#endif
	bool RegisterUpkeep();
	void UnregisterUpkeep();
	bool RegisterOpening();
	void UnregisterOpening();
	bool RegisterViews();
	void RegisterRenames();
}
