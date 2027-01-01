// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Messages/EFGameplayTrace.h"

#if !UE_BUILD_SHIPPING
struct FEFGameplayAction;
struct FGameplayTag;

namespace EFGameplayTrace
{
	/** Hide a parent action during nested delivery and restore it even on an early exit. */
	struct FDispatch
	{
		FDispatch(const UObject* Context, const FEFGameplayAction* Action, const UObject* Source,
			const FGameplayTag& Channel, const UScriptStruct* Payload, FName Module, int64 Publication, int64 ParentPublication);
		void SetDelivered(int32 Count);
		~FDispatch();
		uint64 Id = 0;
	private:
		FContinuation Parent;
	};

	void Describe(const UObject* Context, uint64 Id, const FEFGameplayAction& Action, const UObject* Source,
		EEFTraceOutcome Outcome, const TCHAR* Reason);
}
#endif
