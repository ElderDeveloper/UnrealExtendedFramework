// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

namespace ESG::Simulation
{
	/** Tickets that can be granted now, in the order of the queue. The first deferred ones keep their claim. */
	struct FQueue
	{
		TArray<FString> Grants;
		/** For each grant the waiting tickets that it overtakes. */
		TArray<TArray<FString>> Passed;
		/** Earliest tick at which the first of them could be granted. */
		int64 At = -1;
	};
	/** Look at the queue without changing it. All grants belong to the same tick, one after another. They are left out
	 * when that tick lies behind Through. */
	FQueue LookAtQueue(const FRow& Root, int32 Limit, int64 Through);
	/** This ticket no longer keeps room for itself. Whoever waited behind it can be served from now on, not from an earlier tick. */
	void LetPass(FContext& C, const FString& Key);
	/** Grant one ticket at the current tick. False with an empty error when it had to step back. */
	bool GrantTicket(FContext& C, const FString& Ticket);
	/** Remember who was overtaken, so nobody waits for ever behind smaller requests. */
	void Overtake(FContext& C, const TArray<FString>& Passed);
	/** End one ticket or lease that is over: expired, revoked, cancelled or released. */
	bool EndTicket(FContext& C, const FString& Ticket, const TCHAR* State, const FString& Reason = {});
	/** One page of the work that a closed, replaced or smaller place leaves behind. Returns the tickets that it settled. */
	int32 ClearPlace(FContext& C, const FString& Resource, int32 Limit);
	/** Everything that somebody holds or waits for. */
	void ReleaseHolder(FContext& C, const FString& Holder);
	/** Take somebody out of the groups that others have a ticket for. */
	void LeaveGroups(FContext& C, const FString& Member);
	bool RegisterPlaces();
}
