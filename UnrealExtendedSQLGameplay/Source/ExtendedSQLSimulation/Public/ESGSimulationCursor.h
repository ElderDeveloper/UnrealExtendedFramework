// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class AActor;
class FJsonObject;

/** Game-thread presentation of one authorized agent. The host supplies the
 * viewer, scope, generation and access revision for each work-state query.
 * A ticket orders callbacks. It never grants access to a record. */
class EXTENDEDSQLSIMULATION_API FESGSimulationCursor
{
public:
	/** Supersede a pending read and clear old data if the binding changed. */
	bool Begin(const FString& Scope, const FString& Viewer, int64 ViewerGeneration,
		const FString& Agent, int64 Generation, int64 Revision, FJsonObject& Query);
	bool Accept(const FJsonObject& View);
	/** Call on access loss, denial or disconnect before discarding the local body. */
	void Reset();
	/** Sample at the projected host time. A spectator retains the last reported point. */
	bool Sample(int64 WorldMs, FVector& Out) const;
	const FString& Activity() const { return Duty; }

	/** Attach a local presentation actor. Reuse invalidates the previous handle.
	 * A missing body does not change the route, ticket or appointment. */
	uint64 Attach(AActor* Actor);
	bool Place(uint64 Handle, int64 WorldMs);
	bool Detach(uint64 Handle);

private:
	FString Identity, Pending, Subject, Duty;
	int64 Life=0, Grant=0, Token=0, Segment=0, Sampled=-1, End=0, Placed=-1;
	FVector Position=FVector::ZeroVector, Goal=FVector::ZeroVector;
	bool bPoint=false, bGoal=false;
	TWeakObjectPtr<AActor> Body;
	uint64 Binding=0;
};
