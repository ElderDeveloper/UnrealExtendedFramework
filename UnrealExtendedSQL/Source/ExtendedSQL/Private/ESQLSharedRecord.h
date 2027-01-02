// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSharedStorage.h"

namespace ESQL::Shared
{
	constexpr int32 MaxCopies = 6, MaxDiscard = 4;
	constexpr int32 MaxHostId = 64, MaxHostName = 32, MaxJoin = 128;

	/** The state as one line of JSON. Short, because some services only keep small values. */
	FString WriteState(const FESQLSharedState& State);
	FESQLResult ReadState(const FString& Text, FESQLSharedState& Out);
	FString FileName(const FGuid& Copy);
	/** Lower case, because names of files and records compare by case in some places and not in others. */
	FString Digits(const FGuid& Id);
}
