// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class FJsonObject;

/** A trusted, already-authorized plan. Put speaker, membership, roles and seed in dialogue_start. */
struct EXTENDEDSQLDIALOGUE_API FESGDialogueTraceInput
{
	FString Issuer;
	int64 ClockMs = 0;
	FString Plan;
	/** Set for project queries whose answers require a connected engine. */
	bool bNeedsEngine = false;
	/** Set for a decision of a player's client. It then runs inside the limits of a guest, as in play. */
	bool bGuest = false;
};

/** Private diagnostics. Never replicate the complete trace to any participant. */
struct EXTENDEDSQLDIALOGUE_API FESGDialogueTrace
{
	struct FFrame
	{
		bool bAccepted = false;
		int32 FailedStep = 0;
		FString Reason, Output;
		TArray<FString> Events;
	};

	TArray<FFrame> Frames;
	/** Unavailable inputs stop playback before evaluation. Refused plans leave the draft intact. */
	FString Stopped;
	bool Replay(const FJsonObject& Initial, const FString& Scope, TConstArrayView<FESGDialogueTraceInput> Inputs, bool bConnected);
	/** Zero-based frame index, or INDEX_NONE when all observed outcomes and stop reasons match. */
	int32 FirstDifference(const FESGDialogueTrace& Other) const;
};
