// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSaveEnvelope.h"

namespace ESQL::Shared
{
	/** One stored copy of a shared world: the save envelope, compressed when that makes it smaller. MaxBytes covers the
	 * envelope itself on both sides, so a small file can never ask for more memory than the caller allows. */
	FESQLResult Pack(const FString& ProfileId, const PlatformSave::FEnvelope& Save, int32 MaxBytes, TArray<uint8>& Out);
	FESQLResult Unpack(const FString& ProfileId, const TArray<uint8>& Bytes, int32 MaxBytes, PlatformSave::FEnvelope& Out);

	/** Standalone bytes of a world file of this PC that nobody has open, with the work that a crash left in its log. A file
	 * that no session has opened yet, such as a finished copy, stays untouched and reports bFinished. Any worker. */
	FESQLResult ReadWorldFile(const FString& Path, int32 MaxBytes, TArray<uint8>& Out, FESQLUpgradeReport& Meta, bool* bFinished = nullptr);
	/** Wait for the workers of all shared worlds. Nothing new may start. */
	void Drain();
}
