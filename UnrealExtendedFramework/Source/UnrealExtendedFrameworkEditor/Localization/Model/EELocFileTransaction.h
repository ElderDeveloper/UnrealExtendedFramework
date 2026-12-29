// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

/** Paths are absolute. A missing file has a distinct revision, not the digest of an empty file. */
namespace EELocPersistence
{
	bool Snapshot(const FString& Path, FString& OutRevision, FString& OutError);

	/** Call before loading a target. Never overwrite an unexpected third-party revision. */
	FString RecoveryDirectory(const FString& TargetDirectory);
	bool Recover(const FString& TargetDirectory, FString& OutError, bool bAllowRecovery = true);

	/** StagedFiles maps destination to verified working copy. ExpectedRevisions may include read-only dependencies. */
	bool Commit(const FString& TargetDirectory, const TMap<FString, FString>& StagedFiles,
		const TMap<FString, FString>& ExpectedRevisions, FString& OutError);

#if WITH_DEV_AUTOMATION_TESTS
	/** Test the real rollback path without changing directory permissions on a developer machine. */
	bool CommitWithFailure(const FString& TargetDirectory, const TMap<FString, FString>& StagedFiles,
		const TMap<FString, FString>& ExpectedRevisions, int32 FailAtFile, FString& OutError);
#endif
}

#endif
