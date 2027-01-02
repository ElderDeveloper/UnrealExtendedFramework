// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveFile.h"
#include "ESaveTypes.h"
#include "Result/EFResult.h"
#if !UE_BUILD_SHIPPING
#include "Messages/EFGameplayTrace.h"
#endif

/** Shared by the save subsystem's source files and its tests. */
namespace ESavePrivate
{
	/** The Source of the plugin's results. */
	inline const TCHAR* const Source = TEXT("Save");

#if !UE_BUILD_SHIPPING
	/** Provider codes and messages can contain paths, account data or other free text. */
	inline const TCHAR* OutcomeLabel(const FEFResult& Result)
	{
		if (Result.IsSuccess()) return TEXT("Success");
		if (Result.IsCancelled()) return TEXT("Cancelled");
		if (Result.IsTimedOut()) return TEXT("TimedOut");
		if (Result.HasCode(EFResultCodes::NotAvailable)) return TEXT("Unavailable");
		if (Result.HasCode(EFResultCodes::InvalidArgument)) return TEXT("InvalidArgument");
		if (Result.HasCode(ESaveResultCodes::CloudConflict)) return TEXT("Conflict");
		if (Result.HasCode(ESaveResultCodes::NewerVersion)) return TEXT("NewerVersion");
		if (Result.HasCode(ESaveResultCodes::OldFormat)) return TEXT("OldFormat");
		if (Result.HasCode(ESaveResultCodes::Blocked)) return TEXT("Blocked");
		if (Result.HasCode(ESaveResultCodes::Corrupt)) return TEXT("Corrupt");
		if (Result.HasCode(ESaveResultCodes::NotFound)) return TEXT("NotFound");
		if (Result.HasCode(ESaveResultCodes::WriteFailed)) return TEXT("WriteFailed");
		return TEXT("Failed");
	}
#endif

	/** How many saves of its slot a save names. The list of slots knows what was in the cloud before those. */
	inline constexpr int32 MaxEarlierRevisions = 32;

	/** In the name of a slot's second file. Slot names never hold it. */
	inline const TCHAR* const BackupSuffix = TEXT("__backup");

#if WITH_DEV_AUTOMATION_TESTS
	/**
	 * In front of every file name while an automation test runs. A game that a test starts reads and writes its profile
	 * like any other, and must not do that to the developer's own.
	 */
	inline const TCHAR* const TestPrefix = TEXT("Test__");

	/** A test starts a game. Its saves go when the test ends. */
	void UseTestSaves();
	/** Watch full local reads of a single test slot, excluding the index and profile. */
	void CountSlotReads(const FString& SlotName);
	int32 GetSlotReadCount();
	/** bAlways: also those of a test that crashed the last time. */
	void DeleteTestSaves(bool bAlways);
#endif

	/** Runs Work on the next tick, so callers never see a callback before their call returns. */
	void NextTick(TFunction<void()> Work);

	/** The failure for a save that this build cannot use: it is from a newer version (see UESaveSubsystem::IsFromNewerVersion), or in a format that is no longer read. */
	FEFResult MakeOtherVersionResult(const FString& Save, const FESaveSlotInfo& Info);
}

/** One of a slot's two files, as read from disk. */
struct FESaveCopy
{
	int32 Copy = 0;
	FESaveSeal Seal;
	TArray<uint8> Bytes;
};

/** A save on its way to a slot's file. */
struct FESaveSlotWrite
{
	FString SlotName;
	int32 Copy = 0;
	FGuid Revision;
	TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();

	/** What the list said about the slot before. */
	TOptional<FESaveSlotInfo> Previous;
	int32 PreviousCopy = 0;
	TOptional<FString> PreviousUpload;

	/** The backup preflight was deferred, so the verified source must still be the other file. */
	bool bDeferredBackup = false;
	bool bWritten = false;
	bool bProtected = false;
	/** The list of slots was written as well. Without it the save is still good: the slot's files say themselves which is the newer. */
	bool bListed = false;

	FEFResult GetResult() const
	{
		if (bProtected)
		{
			return FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Blocked,
				FString::Printf(TEXT("the existing file for %s could not be identified as an Extended Save slot"), *SlotName));
		}
		return bWritten
			? FEFResult::Success(ESavePrivate::Source)
			: FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::WriteFailed, FString::Printf(TEXT("%s could not be written"), *SlotName));
	}
};

/** The original caller and observation live together through queueing, local writes and any Steam wait. */
struct FESaveWriteRequest
{
	TFunction<void(const FEFResult& Result)> OnDone;
	/** See UESaveSubsystem::SelectSavedSlot. */
	bool bAutosave = false;
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FContinuation Trace;

	/** Kind: Manual, Autosave, Now or Profile. */
	void Observe(const UObject* Save, bool bQueued, const TCHAR* Kind);
#endif

	void Complete(const FEFResult& Result) const;
};

/** What brings a slot on this machine and its cloud copy in line. */
enum class EESaveSyncAction : uint8
{
	None,
	Upload,
	Download,
	/** The slot was deleted on another machine. */
	DeleteLocal,
	/** The slot was deleted on this machine. */
	DeleteCloud,
	/** Both sides changed since they last matched. */
	Conflict,
	/** Profiles only: both sides were put together, here and in the cloud. */
	Merge
};

/** What is known about a slot when it is compared with the cloud. */
struct FESaveSyncState
{
	/** The save on this machine; unset when there is none. */
	TOptional<FGuid> Local;
	/** The cloud's save, or the one that was deleted there; unset when the cloud has no file. */
	TOptional<FGuid> Cloud;
	bool bDeletedInCloud = false;
	/** The save both sides last had in common; invalid when they never matched. */
	FGuid Synced;
	/** The slot was deleted here and the cloud has not been told yet. */
	bool bDeletedHere = false;
};

#if !UE_BUILD_SHIPPING
namespace ESavePrivate
{
	inline const TCHAR* ActionLabel(EESaveSyncAction Action)
	{
		switch (Action)
		{
		case EESaveSyncAction::Upload: return TEXT("Upload");
		case EESaveSyncAction::Download: return TEXT("Download");
		case EESaveSyncAction::DeleteLocal: return TEXT("DeleteLocal");
		case EESaveSyncAction::DeleteCloud: return TEXT("DeleteCloud");
		case EESaveSyncAction::Conflict: return TEXT("Conflict");
		case EESaveSyncAction::Merge: return TEXT("Merge");
		default: return TEXT("NoChange");
		}
	}
}
#endif

namespace ESaveSync
{
	/**
	 * Compares both sides with the save they last had in common, so a side that did not change never
	 * overwrites one that did, whatever the clocks of the two machines say. A side that merely lacks
	 * the slot is filled in; only an explicit delete removes a save.
	 */
	EESaveSyncAction Decide(const FESaveSyncState& State);

	/** The platform provider that is Steam. Tests point it at the Local provider. */
	extern FName SteamProviderName;
}

class UEFPlatformProviderSubsystem;

/** Requests stay with the provider, local user, account and save mode that queued them. */
struct FESaveCloudRequest
{
	TWeakObjectPtr<UEFPlatformProviderSubsystem> Provider;
	FString CloudOwner;
	int32 UserIndex = INDEX_NONE;
	uint64 Generation = 0;
	bool bSteam = false;
};

/** One slot being compared with the cloud and brought in line. */
struct FESaveSlotSync : FESaveCloudRequest
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FContinuation Trace;
#endif
	FString SlotName;

	/** Leaves this machine's files alone: only an upload may come of it. */
	bool bUploadOnly = false;

	/** The game asked for this slot, so it may be replaced even while it is being played. */
	bool bRequested = false;

	/** Whoever waited for this has gone on; this machine's files must not change any more. */
	bool bAbandoned = false;

	/** The slot's files were looked at because they did not have the save that the list names. Once is enough. */
	bool bLearned = false;

	/** The player's or game's answer to a conflict: true keeps this machine's save, false the cloud's. */
	TOptional<bool> KeepLocal;
	FGuid OfferedLocal;
	FGuid OfferedCloud;

	/** The slot's newest file when the caller has it at hand; read from disk otherwise. */
	TSharedPtr<TArray<uint8>> LocalBytes;

	/** The image of this machine's save, once its file was read. The list of slots does not have it, and a conflict shows both saves. */
	TArray<uint8> LocalThumbnail;

	/** Last completed upload for this slot when the cloud was asked for its save. */
	int64 ReadAfter = 0;
	bool bCloudExists = false;
	FESaveSeal CloudSeal;
	TArray<uint8> CloudBytes;

	/** What the cloud's save says about itself. Read when it may replace the one here; unset when it cannot be read. */
	TOptional<FESaveSlotInfo> CloudInfo;

	TFunction<void(const FEFResult& Result, EESaveSyncAction Done)> OnDone;
};

/** A pass over every slot. */
struct FESaveSteamSync : FESaveCloudRequest
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FContinuation Trace;
#endif
	TArray<FString> SlotNames;
	int32 Next = 0;
	int32 Downloaded = 0;
	int32 Uploaded = 0;
	/** The first problem; the other slots are still synced. */
	TOptional<FEFResult> Failure;
	TFunction<void(const FEFResult& Result, int32 Downloaded, int32 Uploaded)> OnDone;
};
