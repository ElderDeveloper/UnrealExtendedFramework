// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"

namespace ESGEffects
{
	// Rules checks the outer command and supplies exactly three frozen native handlers. The worker runs the same
	// settlement as the host, so the answers are the same by construction. This only keeps out what would need
	// another handler or code of the project. Read the detached snapshot, never a registry.
	bool CanAdvanceInWorker(const FJsonObject& State)
	{
		const auto* Effects = Obj(State,TEXT("effects"));
		const auto* Live = Effects ? Obj(*Effects,TEXT("live")) : nullptr;
		if (!Live || Live->Values.IsEmpty() || !Obj(State,TEXT("attributes")) || Int(*Effects,TEXT("layout")) != CurrentLayout) return false;
		// Children, sets and unfinished moments apply effects or strike. Calendars belong to Rules.
		for (const TCHAR* Name : {TEXT("queue"),TEXT("instant"),TEXT("dirty"),TEXT("clocks"),TEXT("sets"),TEXT("chores")})
			if (const auto* Rows = Obj(*Effects,Name); Rows && !Rows->Values.IsEmpty()) return false;
		if (const auto* Luggage = Obj(*Effects,TEXT("arrivals")))
			for (const auto& Pair : Luggage->Values) if (Pair.Value->Type != EJson::Object || Pair.Value->AsObject()->HasField(TEXT("pending"))) return false;
		if (Effects->HasField(TEXT("waiting")) || Effects->HasField(TEXT("careful"))) return false;
		const auto* Catalog = Obj(*Effects,TEXT("catalog"));
		const auto* Former = Obj(*Effects,TEXT("programs"));
		TMap<const FJsonObject*,bool> Known;
		for (const auto& Entry : Live->Values)
		{
			const auto* M = Entry.Value->Type == EJson::Object ? Entry.Value->AsObject().Get() : nullptr;
			if (!M || M->HasField(TEXT("next")) || M->HasField(TEXT("components")) || M->HasField(TEXT("calculated"))) return false;
			const auto* D = Obj(*M,TEXT("program"));
			if (!D && Catalog) D = Obj(*Catalog,Str(*M,TEXT("effect")));
			if (D && !M->HasField(TEXT("program")) && Int(*D,TEXT("revision")) != Int(*M,TEXT("pin"))) D = nullptr;
			if (!D && Former) D = Obj(*Former,Str(*M,TEXT("effect")) + TEXT("@") + LexToString(Int(*M,TEXT("pin"))));
			if (!D) return false;
			bool* bPlain = Known.Find(D);
			if (!bPlain)
			{
				bool bAllowed = true;
				for (const TCHAR* Key : {TEXT("starts"),TEXT("calculates"),TEXT("components"),TEXT("on_tick")}) bAllowed &= !D->HasField(Key);
				bPlain = &Known.Add(D,bAllowed);
			}
			if (!*bPlain) return false;
		}
		return true;
	}
}
