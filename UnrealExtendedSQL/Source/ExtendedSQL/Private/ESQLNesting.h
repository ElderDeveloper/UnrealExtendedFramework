// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace ESQL
{
	/** Unreal frees nested JSON and reads nested text macros recursively. Check a cell from a save or another
	 * machine before either can exhaust the stack. Brackets inside quoted strings do not count. */
	inline bool IsShallow(const FString& Text)
	{
		int32 Depth = 0;
		bool bQuoted = false;
		for (int32 I = 0; I < Text.Len(); ++I)
		{
			const TCHAR Ch = Text[I];
			if (bQuoted && Ch == '\\') ++I;
			else if (Ch == '"') bQuoted = !bQuoted;
			else if (bQuoted) continue;
			else if ((Ch == '[' || Ch == '{' || Ch == '(') && ++Depth > 128) return false;
			else if (Ch == ']' || Ch == '}' || Ch == ')') --Depth;
		}
		return true;
	}
}
