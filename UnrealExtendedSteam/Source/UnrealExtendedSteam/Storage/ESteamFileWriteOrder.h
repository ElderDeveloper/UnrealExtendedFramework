// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Keep an immediate Steam Cloud write ordered with earlier async requests for the same file. */
struct FESteamFileWriteOrder
{
	int64 NextRequest() { return ++LastWrite; }

	bool WriteNow(const FString& FileName, bool bEarlierWriteFinished, TFunctionRef<bool()> Write)
	{
		if (!bEarlierWriteFinished || !Write())
		{
			return false;
		}
		WritesAtOnce.Add(FileName, LastWrite);
		return true;
	}

	bool WasSuperseded(const FString& FileName, int64 Number) const
	{
		return Number <= WritesAtOnce.FindRef(FileName);
	}

private:
	int64 LastWrite = 0;
	TMap<FString, int64> WritesAtOnce;
};
