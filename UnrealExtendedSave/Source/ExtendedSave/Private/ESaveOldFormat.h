// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UESaveGameData;

/**
 * Reads files of format 1, in which plugin 0.1 and 0.2 kept the values of variables as text. The next save writes
 * the slot in the current format. Goes with step 8 of Docs/DevelopmentPlan.md.
 */
namespace ESaveOldFormat
{
	/** Null when the bytes hold no save. */
	UESaveGameData* Read(const TArray<uint8>& Bytes);
}
