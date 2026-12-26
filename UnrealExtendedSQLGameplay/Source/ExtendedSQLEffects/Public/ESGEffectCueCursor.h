// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class FJsonObject;

/** Effects asks the host for a filtered snapshot. A renderer receives only
 * deltas between accepted snapshots. Each string is a single projected cue. */
struct EXTENDEDSQLEFFECTS_API FESGEffectCueDelta
{
	TMap<FString,FString> Started, Updated;
	TArray<FString> Stopped, Impacts;
};

/** Own one cursor per viewer and subject. Call only on the game thread.
 * Never forward raw guest filter arguments. The host owns disclosure.
 * These keys order trusted replies and do not authorize a read. */
class EXTENDEDSQLEFFECTS_API FESGEffectCueCursor
{
public:
	/** Synchronous, read-only recipient lookup. A blank socket refers to the role itself. */
	using FAttachment = TFunction<bool(const FString& Role, const FString& Socket)>;

	/** Prepare the next effect_cues query with trusted owner, generation and
	 * field grants. Dispatch Stopped immediately, also when returning false.
	 * A new Begin supersedes outstanding requests for this cursor. */
	bool Begin(const FString& Scope, const FString& Viewer, int64 ViewerGeneration,
		FJsonObject& Query, FESGEffectCueDelta& Delta);

	/** Apply the matching committed view at most once. A stale answer produces
	 * no changes. A corrupt current answer clears presentation. */
	bool Accept(const FJsonObject& View, FESGEffectCueDelta& Delta, FAttachment IsAvailable = nullptr);

	/** Disconnect, hide, or revoke access immediately. */
	void Reset(FESGEffectCueDelta& Delta);

private:
	TMap<FString,FString> Active;
	FString Pending, Policy, Owner;
	int64 Generation = -1, Through = -1;
};
