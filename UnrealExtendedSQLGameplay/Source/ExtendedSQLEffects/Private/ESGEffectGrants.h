// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

namespace ESGEffects
{
	// A grant must retain its own application, so changing or withdrawing it
	// cannot affect a sibling. No policy means ungrouped applications.
	inline bool SupportsItemGrant(const FJsonObject& D)
	{
		using namespace ESG;
		if (Str(D,TEXT("lifetime"))!=TEXT("endless")) return false;
		const auto* P=Obj(D,TEXT("stacking"));
		if (!P || P->Values.IsEmpty()) return P || !D.HasField(TEXT("stacking"));
		const auto By=Str(*P,TEXT("by"),TEXT("target"));
		return By==TEXT("source") || By==TEXT("none") || Str(*P,TEXT("numbers"))==TEXT("each");
	}

	inline bool UsedByItems(const FJsonObject& Root, const FString& Name)
	{
		using namespace ESG;
		const auto* Items=Obj(Root,TEXT("items"));
		const auto* Catalog=Items ? Obj(*Items,TEXT("catalog")) : nullptr;
		if (Catalog)
			for (const auto& Pair : Catalog->Values)
				if (const auto* D=Obj(*Catalog,FString(*Pair.Key)))
					for (const auto& Grant : Arr(*D,TEXT("gives")))
						if (Grant->Type==EJson::Object && Str(*Grant->AsObject(),TEXT("effect"))==Name) return true;
		return false;
	}
}
