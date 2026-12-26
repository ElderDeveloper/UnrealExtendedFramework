// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * Host-side factory of immutable dialogue definitions. Install and remove on
 * the game thread. Builders return JSON containing nodes plus optional entry,
 * texts and graph_version. They must be deterministic and free of side effects.
 */
struct EXTENDEDSQLDIALOGUE_API FESGDialogueProvider
{
	using FBuilder = TFunction<FString(const FJsonObject& Inputs)>;

	/** An invalid handle means the ID is already bound or a field is invalid.
	 * Bump Version or Contract when the provider's assumptions change. */
	static FGuid Register(const FString& Provider,int32 Version,const FString& Contract,FBuilder Build);

	/** A stale handle cannot remove a newer registration under the same ID. */
	static bool Unregister(const FString& Provider,const FGuid& Handle);
};
