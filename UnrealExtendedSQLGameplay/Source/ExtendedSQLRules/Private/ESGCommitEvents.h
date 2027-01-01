// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"
#include "ESGPlan.h"

namespace ESG
{
	// Diagnostics and gameplay share the same allowlist. Never forward an arbitrary event or payload.
	struct FCommitEvents
	{
		enum EChange : uint8 { Reward = 1, Inventory = 2, Quest = 4, Dialogue = 8 };
		struct FKind { const TCHAR* Event; const TCHAR* Owner; uint8 Changes; const TCHAR* Stage; };

		// Several durable event types can describe a single grant or state change. The inspector
		// counts the actual events, while subscribers receive each affected category only once.
		static constexpr FKind Kinds[] = {
			{TEXT("loot_paid"), TEXT("loot"), Reward, TEXT("SQL.Reward")},
			{TEXT("quest_reward_paid"), TEXT("quests"), Reward | Quest, TEXT("SQL.Reward")},
			{TEXT("quest_rewarded"), TEXT("quests"), Reward | Quest, TEXT("SQL.Reward")},
			{TEXT("item_given"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_gained"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_lost"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_moved"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_used"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_taken"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_changed"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_expired"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_tidied"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_pin_changed"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("item_preset_worn"), TEXT("items"), Inventory, TEXT("SQL.Inventory")},
			{TEXT("quest_started"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_step_done"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_step_skipped"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_ready"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_done"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_failed"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_retired"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_changed"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_recovered"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_held"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_repaired"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_reward_assigned"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_reward_forfeited"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("quest_penalty_paid"), TEXT("quests"), Quest, TEXT("SQL.Quest")},
			{TEXT("dialogue_started"), TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue")},
			{TEXT("dialogue_ended"), TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue")},
			{TEXT("dialogue_completed"), TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue")},
			{TEXT("dialogue_option_selected"), TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue")},
			{TEXT("dialogue_revised"), TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue")},
			{TEXT("dialogue_suspended"), TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue")},
		};
		uint8 Changes = 0;
		int32 Counts[UE_ARRAY_COUNT(Kinds)] = {};

		explicit FCommitEvents(const FESGResult& Result)
		{
			for (const auto& Value : Result.Events)
			{
				if (!Value || Value->Type != EJson::Object) continue;
				const auto& Event = Value->AsObject();
				FString Name;
				if (!Event || !Event->TryGetStringField(TEXT("event"), Name)) continue;
				for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(Kinds)); ++Index)
				{
					if (!Name.Equals(Kinds[Index].Event, ESearchCase::CaseSensitive)) continue;
					// With an optional feature absent, rule_emit can use an otherwise reserved name.
					if (FESGContext::EventOwner(Name) != Kinds[Index].Owner) break;
					Changes |= Kinds[Index].Changes;
					++Counts[Index];
					break;
				}
			}
		}
	};
}
