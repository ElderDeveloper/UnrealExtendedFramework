// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "ESaveTypes.h"
#include "Serialization/MemoryReader.h"

class UESaveGameData;

/** Limit both reads and the sizes that Unreal's serializers may allocate for length-prefixed fields. */
class FESaveBoundedReader final : public FMemoryReader
{
public:
	explicit FESaveBoundedReader(const TArray<uint8>& InBytes, int64 TrailerSize = 0)
		: FMemoryReader(InBytes, /*bIsPersistent*/ true)
	{
		ArMaxSerializeSize = InBytes.Num() - TrailerSize;
		SetLimitSize(ArMaxSerializeSize);
	}

	/** After the slot header, a plain payload has the same allocation limit as a decompressed one. */
	void BoundAllocationsToRemainingBytes() { ArMaxSerializeSize = TotalSize() - Tell(); }
};

/**
 * The format numbers this build writes.
 *
 * A build that starts to write something older builds could not read, or would read only in part, raises
 * the number, and goes on reading the older format. An older build then leaves the file alone, instead of
 * loading half of it and saving over the rest.
 */
namespace ESaveFormat
{
	/** A slot. ESaveFile.cpp writes it, and ESaveValueType.h describes the values in it. 4 added EarlierRevisions. */
	inline constexpr int32 Slot = 4;

	/** The oldest format of a slot that is still read. 1 and 2 were only written while the plugin was made. */
	inline constexpr int32 OldestSlot = 3;

	/** The list of slots: Unreal's save of a UESaveIndex. */
	inline constexpr int32 List = 1;
}

/**
 * What the plugin writes at the end of every save file.
 *
 * A file cut short by a crash or a full disk may still look like a save, holding whatever came before the cut. The
 * seal records how long the save is and its checksum, so such a file is recognized and the slot's other
 * copy is used instead. It also names the save, so two copies can be compared without loading them.
 *
 * Its own layout never changes: every build has to be able to ask a file for its format.
 */
struct FESaveSeal
{
	/** The format of the data in front of the seal, one of ESaveFormat. */
	int32 Format = 0;

	/** Counts up with every save on this machine; the higher of a slot's two copies is the newer. */
	int64 Sequence = 0;

	/** Names this one save, on every machine and in the cloud. */
	FGuid Revision;

	/** When it was saved, or for a deleted slot when it was deleted. */
	FDateTime TimeUtc;

	/** Cloud files only: the slot was deleted and the file holds no save. */
	bool bDeleted = false;

	/** In-memory proof of which footer Check accepted. These fields are never written as additional data. */
	int32 VerifiedSize = INDEX_NONE;
	uint32 VerifiedChecksum = 0;
};

/**
 * A save as it was at one moment. The game can go on meanwhile, and a worker can pack it: it has no references to
 * objects or records.
 */
struct FESaveSnapshot
{
	explicit FESaveSnapshot(UESaveGameData& Data);

	FESaveSlotInfo Info;
	/** Everything but the info, as it goes into the file. */
	TArray<uint8> Body;
};

namespace ESaveFile
{
	/** Whether this build reads slots of that format. */
	bool CanRead(int32 Format);

	/** The save as a slot's file, still without a seal. */
	TArray<uint8> Pack(UESaveGameData& Data);

	/**
	 * Call it on the game thread. Compression and sealing may run on the thread pool.
	 * Do not access OutBytes until the returned future is ready. An invalid future means that
	 * the complete sealed file is already in OutBytes. Waiting requires no game thread callbacks.
	 */
	TFuture<void> PackForWrite(FESaveSnapshot&& Snapshot, const FESaveSeal& NewSeal, const TSharedRef<TArray<uint8>>& OutBytes);
#if WITH_DEV_AUTOMATION_TESTS
	/** Observe the compression thread for this invocation only. */
	TFuture<void> PackForWrite(FESaveSnapshot&& Snapshot, const FESaveSeal& NewSeal, const TSharedRef<TArray<uint8>>& OutBytes,
		TFunction<void()> BeforeCompression);
#endif

	/** The save in a slot's file, or null when it is damaged, cut short, not a save of this plugin or of a format that CanRead refuses. */
	UESaveGameData* Unpack(const TArray<uint8>& Bytes);

	/**
	 * What a slot's file tells a load menu, without reading the rest. Of a file in a format that CanRead refuses that is
	 * only what its seal knows. Returns false when the file is damaged, cut short or not a save of this plugin.
	 */
	bool UnpackInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo);
	bool UnpackInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo, FESaveSeal& OutSeal);

	/**
	 * For the same immutable bytes already accepted by Check or UnpackInfo. These recheck the
	 * footer and payload layout without hashing the body again. Always call Check on a new read
	 * or after any change to the bytes, even when the filename and revision are unchanged.
	 */
	UESaveGameData* UnpackVerified(const TArray<uint8>& Bytes, const FESaveSeal& Verified);
	/** Validate the entire slot without keeping decoded records alive until garbage collection. */
	bool ValidateBodyVerified(const TArray<uint8>& Bytes, const FESaveSeal& Verified, FESaveSlotInfo* OutInfo = nullptr);
	bool UnpackInfoVerified(const TArray<uint8>& Bytes, const FESaveSeal& Verified, FESaveSlotInfo& OutInfo);
	/** Replace only the footer on an unchanged verified copy. The previous seal then expires. */
	bool ResealVerified(TArray<uint8>& Bytes, const FESaveSeal& Verified, const FESaveSeal& NewSeal);

	/** Adds a seal to Bytes, replacing the one they have. */
	void Seal(TArray<uint8>& Bytes, const FESaveSeal& NewSeal);

	/** Reads only the footer for ordering candidates. The payload is untrusted until Check succeeds. */
	bool ReadSeal(const TArray<uint8>& Bytes, FESaveSeal& OutSeal);

	/** Whether Bytes end with a seal, and are the ones that were sealed. */
	bool Check(const TArray<uint8>& Bytes, FESaveSeal& OutSeal);

	/** The content of a cloud file whose slot was deleted; Revision is the save that was deleted. */
	TArray<uint8> MakeDeletedMark(const FGuid& Revision);

	/** Whether Bytes were a slot or a deleted slot's mark once, though they may be damaged or cut short now. */
	bool IsOurs(const TArray<uint8>& Bytes);

	/** Whether there is nothing in Bytes. A full disk or a power cut can leave a new file empty, or full of zeros. */
	bool IsBlank(const TArray<uint8>& Bytes);

	/**
	 * Writes a save file off the game thread. OnDone runs on the game thread. Two writes of one file must not be under
	 * way together, and WaitForWrites comes before anything that writes it on the game thread.
	 */
	void Write(const FString& FileName, const TSharedRef<TArray<uint8>>& Bytes, TFunction<void(bool bWritten)> OnDone);

	/**
	 * Reads a save file off the game thread. OnDone runs on the game thread. bRead tells a file that is empty from one that
	 * could not be read. Bytes live only during the callback.
	 */
	void Read(const FString& FileName, TFunction<void(bool bRead, const TArray<uint8>& Bytes)> OnDone);

	/**
	 * Returns when the platform is done with everything that Write was given, or after a few seconds. The answers of these
	 * writes still come on their own, on the game thread that waits here, and only they tell which of them failed. False
	 * means an outstanding write timed out.
	 */
	bool WaitForWrites();
}
