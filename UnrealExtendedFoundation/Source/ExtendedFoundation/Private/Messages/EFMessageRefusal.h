// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UWorld;
struct FEFGameplayAction;

/** Why a message may not be sent. Empty if it may. */
struct FEFMessageRefusal
{
	/** Short name, as the Gameplay Event Inspector shows it. */
	const TCHAR* Reason = nullptr;
	/** What to change, for the log. */
	const TCHAR* Help = nullptr;

	explicit operator bool() const { return Reason != nullptr; }
};

namespace EFGameplayActions
{
	/** Whether World's authority may send Action now. */
	FEFMessageRefusal Validate(const FEFGameplayAction& Action, const UWorld* World);
}
