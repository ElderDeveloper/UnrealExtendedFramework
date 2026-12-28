// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class FESQLSession;

/** Host-only recovery of a deferred reaction after a restart or missed notice.
 * The outbox belongs to the activation and survives normal Rules event trimming. */
struct EXTENDEDSQLDYNAMICACTIONS_API FESGActionHead
{
	FString Activation, Target;
	int64 Event = 0, Sequence = 0, TargetGeneration = 0;
	int32 Remaining = 0;

	/** Read at most Limit FIFO heads in committed event order for one issuer.
	 * Start at zero, continue after the last sequence, and wrap to retry blocked
	 * work. An empty successful page ends this scan. Submit is the only writer. */
	static void Read(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer,
		int64 After, int32 Limit, TFunction<void(bool,TArray<FESGActionHead>)> Reply);

	/** Build a single checked dispatch. Pass a fresh target generation from the
	 * world for a locked target. An empty string means do not submit. */
	FString Plan(int64 CurrentTargetGeneration = 0) const;

	/** Drop this reaction for good, for example when its target is gone. The next one of the action follows. */
	FString Discard(const FString& Reason) const;
};
