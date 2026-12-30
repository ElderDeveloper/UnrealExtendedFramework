// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FESaveSlotInfo;

/**
 * The format numbers this build writes. It reads every format up to them.
 *
 * A build that starts to write something older builds could not read, or would read only in part, raises
 * the number. An older build then leaves the file alone, instead of loading half of it and saving over
 * the rest.
 */
namespace ESaveFormat
{
	/**
	 * A slot. 1: Unreal's save of a UESaveGameData, with the values of SaveGame variables as text.
	 * 2: the slot info, and behind it the rest of the save, compressed. ESaveFile.cpp writes it, and
	 * ESaveValueType.h describes the values in it.
	 */
	inline constexpr int32 Slot = 2;

	/** The list of slots. A new format of the slots does not change it. */
	inline constexpr int32 List = 1;
}

/**
 * What the plugin writes at the end of every save file.
 *
 * A file cut short by a crash or a full disk may still load, holding whatever came before the cut. The
 * seal records how long the save is and its checksum, so such a file is recognized and the slot's other
 * copy is used instead. It also names the save, so two copies can be compared without loading them.
 *
 * It sits behind the data, where a reader of the data ignores it. Builds of the plugin without seals can
 * therefore still read sealed files of the first format, and the files they wrote simply have no seal.
 *
 * Its own layout never changes: every build has to be able to ask a file for its format.
 */
struct FESaveSeal
{
	/** The format of the data in front of the seal, one of ESaveFormat. A file without a seal has the first one. */
	int32 Format = 1;

	/** Counts up with every save on this machine; the higher of a slot's two copies is the newer. */
	int64 Sequence = 0;

	/** Names this one save, on every machine and in the cloud. */
	FGuid Revision;

	/** When it was saved, or for a deleted slot when it was deleted. */
	FDateTime TimeUtc;

	/** Cloud files only: the slot was deleted and the file holds no save. */
	bool bDeleted = false;
};

class UESaveGameData;

namespace ESaveFile
{
	/** The save as a slot's file in the current format, without a seal. */
	TArray<uint8> Pack(UESaveGameData& Data);

	/** The save in a file of the current format, or null when it cannot be read. Ask Check first: it knows whether the bytes are whole. */
	UESaveGameData* Unpack(const TArray<uint8>& Bytes);

	/** Reads what a file of the current format tells a load menu, and not the save itself. */
	bool UnpackInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo);

	enum class EState : uint8
	{
		/** Sealed, and the bytes are the ones that were sealed. */
		Intact,
		/** No seal: written by a build without seals, or cut short. */
		Unsealed,
		/** Sealed, but not with these bytes. */
		Damaged
	};

	/** Adds a seal to Bytes, replacing the one they have. */
	void Seal(TArray<uint8>& Bytes, const FESaveSeal& NewSeal);

	EState Check(const TArray<uint8>& Bytes, FESaveSeal& OutSeal);

	/** A revision for a file without a seal. The same bytes give the same revision on every machine. */
	FGuid MakeRevision(const TArray<uint8>& Bytes);

	/** The content of a cloud file whose slot was deleted; Revision is the save that was deleted. */
	TArray<uint8> MakeDeletedMark(const FGuid& Revision);

	/**
	 * Whether the engine's data in Bytes is an object of Class. Ask this before the engine reads bytes that
	 * have no seal: its reader takes anything for a save, and the first bytes of something else for the
	 * length of a name.
	 */
	bool Holds(const TArray<uint8>& Bytes, const UClass* Class);

	/** Whether Bytes are a save slot or a deleted slot's mark of this plugin, judged without loading them. */
	bool IsExtendedSave(const TArray<uint8>& Bytes);

	/**
	 * Writes a save file off the game thread. OnDone runs on the game thread. Two writes of one file must not be under
	 * way together, and WaitForWrites comes before anything that writes it on the game thread.
	 */
	void Write(const FString& FileName, const TSharedRef<TArray<uint8>>& Bytes, TFunction<void(bool bWritten)> OnDone);

	/** Reads a save file off the game thread. OnDone runs on the game thread; Bytes is empty when it could not be read. */
	void Read(const FString& FileName, TFunction<void(const TArray<uint8>& Bytes)> OnDone);

	/** Deletes a save file off the game thread, after the writes that were asked for before. */
	void Delete(const FString& FileName);

	/**
	 * Returns when everything that Write was given is in its file, or after a few seconds. The answers of these writes
	 * still come on their own, on the game thread that waits here.
	 */
	void WaitForWrites();
}
