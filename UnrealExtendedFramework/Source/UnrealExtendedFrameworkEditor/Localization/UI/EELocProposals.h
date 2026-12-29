// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR
class SWidget;

namespace EELocProposals
{
	struct FRow
	{
		FString Key, Culture, Source, Base, Local, Incoming, Reason, Result;
		bool bConflict = false;
		bool bBlocked = false;
		bool bSelected = true;
		bool bManual = false;
		bool bAllowManual = true;
		TFunction<FString(const FString&)> ValidateManual;
		TOptional<FString> ManualText;
	};

	/** Returns selected resolutions in input order. The caller revalidates every proposed write.
	 * Cancel (including window close) leaves Rows untouched. Conflicts require individual opt-in. */
	bool Review(const TSharedRef<SWidget>& Parent, const FText& Title, const FString& Summary,
		TArray<FRow>& Rows, bool bSingleChoice = false);
}
#endif
