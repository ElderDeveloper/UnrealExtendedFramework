// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

struct FESGIntent;
class FJsonObject;

/** Server-owned binding of a published, viewer-specific offer. Discard on access changes.
 * Resolve from UESGIntentComponent::NativePolicy after receipt lookup. */
struct EXTENDEDSQLDIALOGUE_API FESGDialogueHandle
{
	bool Publish(const FString& Scope, const FString& Player, int64 Revision, const FJsonObject& View);
	FString Resolve(const FString& Scope, const FString& Player, const FESGIntent& Intent) const;
	void Reset() { *this = FESGDialogueHandle{}; }

private:
	FString WorldScope, Viewer, Session, Membership;
	int64 Published = -1, Step = 0, Offer = 0, Service = 0;
	TArray<FString> Edges;
	bool bConfirm = false;
};
