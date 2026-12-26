// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESGEffects
{
	// A shared curve can be bound after validation only. It must never insert
	// objects, references or mixed point widths into the program being expanded.
	inline bool ValidCurve(const TArray<TSharedPtr<FJsonValue>>& Points, int32 Width = 0)
	{
		if (Points.Num() < 2 || Points.Num() > 64) return false;
		double Previous = -1.e101;
		for (const auto& Point : Points)
		{
			if (!Point || Point->Type != EJson::Array) return false;
			const auto& Values = Point->AsArray();
			if (Width == 0) Width = Values.Num();
			if ((Width != 2 && Width != 4) || Values.Num() != Width) return false;
			for (const auto& Value : Values)
				if (!Value || Value->Type != EJson::Number || !FMath::IsFinite(Value->AsNumber()) ||
					FMath::Abs(Value->AsNumber()) > 1.e100) return false;
			const double X = Values[0]->AsNumber();
			if (X <= Previous) return false;
			Previous = X;
		}
		return true;
	}
}
