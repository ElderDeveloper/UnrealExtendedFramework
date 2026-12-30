// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ESaveFile.h"
#include "ESaveTypes.h"
#include "Result/EFResult.h"

/** Shared by the save subsystem's source files and its tests. */
namespace ESavePrivate
{
	/** The Source of the plugin's results. */
	inline const TCHAR* const Source = TEXT("Save");

	/** Runs Work on the next tick, so callers never see a callback before their call returns. */
	void NextTick(TFunction<void()> Work);

	/** The failure for a save that UESaveSubsystem::IsFromNewerVersion says this build must leave alone. */
	FEFResult MakeNewerVersionResult(const FString& Save, const FESaveSlotInfo& Info);
}

/** One of a slot's two files, as read from disk. */
struct FESaveCopy
{
	int32 Copy = 0;
	FESaveSeal Seal;
	TArray<uint8> Bytes;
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
	Conflict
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

/** One slot being compared with the cloud and brought in line. */
struct FESaveSlotSync
{
	FString SlotName;

	/** Leaves this machine's files alone: only an upload may come of it. */
	bool bUploadOnly = false;

	/** The game asked for this slot, so it may be replaced even while it is being played. */
	bool bRequested = false;

	/** Whoever waited for this has gone on; this machine's files must not change any more. */
	bool bAbandoned = false;

	/** The player's or game's answer to a conflict: true keeps this machine's save, false the cloud's. */
	TOptional<bool> KeepLocal;

	/** The slot's newest file when the caller has it at hand; read from disk otherwise. */
	TSharedPtr<TArray<uint8>> LocalBytes;

	bool bCloudExists = false;
	FESaveSeal CloudSeal;
	TArray<uint8> CloudBytes;

	/** What the cloud's save says about itself. Read when it may replace the one here; unset when it cannot be read. */
	TOptional<FESaveSlotInfo> CloudInfo;

	TFunction<void(const FEFResult& Result, EESaveSyncAction Done)> OnDone;
};

/** A pass over every slot. */
struct FESaveSteamSync
{
	TArray<FString> SlotNames;
	int32 Next = 0;
	int32 Downloaded = 0;
	int32 Uploaded = 0;
	/** The first problem; the other slots are still synced. */
	TOptional<FEFResult> Failure;
	TFunction<void(const FEFResult& Result, int32 Downloaded, int32 Uploaded)> OnDone;
};
