// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Platform/EFPlatformTypes.h"

/** What an achievement, stat or score call asks a store for, in the game's own ids. Plain data, so it can wait in a file. */
struct FEFPlatformWrite
{
	enum class EKind : uint8
	{
		Unlock,
		Progress,
		Stats,
		Score
	};

	EKind Kind = EKind::Unlock;
	/** The achievement or the leaderboard. */
	FName Id;
	float Progress = 0.f;
	int64 Score = 0;
	TArray<FEFStatUpdate> Stats;

	EEFPlatformFeature GetFeature() const;

	/** For the log. */
	FString Describe() const;
};

/** One write as the file has it: what it asks for, and the stores that still have to get it. */
struct FEFPlatformWaitingWrite
{
	struct FTarget
	{
		/** The store and the account it belongs to. Both are empty for a write made before anyone signed in. */
		FName Provider;
		FString UserId;
		/** A copy for one of GetExtraProviders. */
		bool bExtra = false;
	};

	TSharedPtr<const FEFPlatformWrite> What;
	TArray<FTarget> Targets;
	/** The stores that have got it already. */
	TArray<FName> SentTo;
};

namespace EFPlatformPrivate
{
	/** Empty when nothing waits. */
	FString WaitingWritesToJson(const TArray<FEFPlatformWaitingWrite>& Waiting);

	/** Leaves out entries it cannot use. False when Text is not such a file at all. */
	bool WaitingWritesFromJson(const FString& Text, TArray<FEFPlatformWaitingWrite>& OutWaiting);
}
