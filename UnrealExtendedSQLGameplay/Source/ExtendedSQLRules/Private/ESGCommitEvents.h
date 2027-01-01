// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

namespace ESG
{
	// Diagnostics and gameplay share the same allowlist. Never forward an arbitrary event or payload.
	struct FCommitEvents
	{
		// Count committed event types, never serialize payloads. item_given and item_gained
		// can describe the same grant. Keep their counts separate, never add them as quantities.
		struct FSummary { const TCHAR* Event; bool bReward; int32 Count = 0; };
		FSummary Summaries[10] = {
			{TEXT("loot_paid"), true}, {TEXT("quest_reward_paid"), true},
			{TEXT("quest_rewarded"), true}, {TEXT("item_given"), false},
			{TEXT("item_gained"), false}, {TEXT("item_lost"), false},
			{TEXT("item_moved"), false}, {TEXT("item_used"), false},
			{TEXT("item_taken"), false}, {TEXT("item_changed"), false}
		};
		explicit FCommitEvents(const FESGResult& Result)
		{
			for (const auto& Value : Result.Events)
			{
				FString Name;
				if (!Value || Value->Type != EJson::Object || !Value->AsObject()->TryGetStringField(TEXT("event"), Name)) continue;
				for (auto& Summary : Summaries)
					if (Name == Summary.Event) { ++Summary.Count; break; }
			}
		}
	};
}
