// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

namespace ESG
{
	/** One page of a wake: due jobs, then offers, then triggers. Each unit commits as a whole or not at all. */
	struct FWakePage
	{
		FESGContext& C;
		/** Units that may still follow. */
		int64 Budget = 0;
		/** The plan has done hardly anything yet. A unit that finds no room now is too large for every page. */
		bool bAlone = false;
		/** Why the page is over although work is left: it is full, or effects that are due come first. */
		FString Over;

		FWakePage(FESGContext& InC, int64 InBudget) : C(InC), Budget(InBudget), bAlone(InC.IsFresh()) {}
		bool Left() const { return Budget > 0 && Over.IsEmpty() && C.Error.IsEmpty(); }
		/** The next unit has to wait until effects of this scope are settled that are due before it. */
		bool EffectsFirst() const { return !Over.IsEmpty() && IsNotNow(Over,true); }
		/** The refusal says nothing about the work. A unit passes it on and is left as it was. */
		bool MustWait(const FString& Refusal) const { return IsNotNow(Refusal,bAlone); }
		/** Run the next unit. False ends the page, either with Over or with the error of the context. */
		bool Do(TFunctionRef<bool()> Body)
		{
			FString Refusal;
			if (C.Attempt(Body,Refusal)) { --Budget; bAlone = false; return true; }
			if (MustWait(Refusal)) Over = Refusal;
			else C.Fail(Refusal);
			return false;
		}
	};
}
