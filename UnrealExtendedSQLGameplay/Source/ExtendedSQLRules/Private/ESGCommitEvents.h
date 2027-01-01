// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "EFFoundationVersion.h"
#include "ESGContext.h"
#include "ESGPlan.h"

namespace ESG
{
	// Only named, registered transitions can invalidate a domain. Never forward event bodies,
	// unit ticks, transient cues, retry attempts or arbitrary project events.
	struct FCommitEvents
	{
		enum EChange : uint16
		{
			Reward = 1, Inventory = 2, Quest = 4, Dialogue = 8, Rules = 16, Attributes = 32, Effects = 64,
			Progression = 128, Loot = 256, DynamicActions = 512, Interactions = 1024, Director = 2048,
			Scenarios = 4096, Simulation = 8192
		};

		struct FKind { FString Event; const TCHAR* Owner; uint16 Changes; const TCHAR* Stage; };

		static const TMap<FString, FKind>& Kinds()
		{
			// Index once, without interning arbitrary input names. Resolve the actual owner at
			// commit time because optional features can be absent when the first plan runs.
			static const TMap<FString, FKind> Lookup = []
			{
				TMap<FString, FKind> Result;
				const auto Add = [&](const TCHAR* Owner, uint16 Changes, const TCHAR* Stage, const TCHAR* Names)
				{
					TArray<FString> List;
					FString(Names).ParseIntoArrayWS(List);
					for (const FString& Name : List)
					{
						check(!Result.Contains(Name));
						Result.Add(Name, FKind{Name, Owner, Changes, Stage});
					}
				};
				Add(TEXT("loot"), Reward, TEXT("SQL.Reward"), TEXT("loot_paid"));
				Add(TEXT("quests"), Reward | Quest, TEXT("SQL.Reward"), TEXT("quest_reward_paid quest_rewarded"));
				Add(TEXT("items"), Inventory, TEXT("SQL.Inventory"),
					TEXT("item_given item_gained item_lost item_moved item_used item_taken item_changed item_expired ")
					TEXT("item_tidied item_pin_changed item_preset_worn"));
				Add(TEXT("quests"), Quest, TEXT("SQL.Quest"),
					TEXT("quest_started quest_step_done quest_step_skipped quest_ready quest_done quest_failed quest_retired ")
					TEXT("quest_changed quest_recovered quest_held quest_repaired quest_reward_assigned quest_reward_forfeited quest_penalty_paid"));
				Add(TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue"),
					TEXT("dialogue_started dialogue_ended dialogue_completed dialogue_option_selected dialogue_revised dialogue_suspended"));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
				Add(TEXT("items"), Inventory, TEXT("SQL.Inventory"),
					TEXT("item_container_defined item_container_changed item_container_removed item_opened item_closed item_access_revoked ")
					TEXT("item_reserved item_released item_hold_expired item_hold_settled item_job_started item_job_claim item_job_collected ")
					TEXT("item_job_cancelled item_job_upgraded item_job_hurried item_job_paused item_job_resumed item_attempt_started ")
					TEXT("item_attempt_success item_attempt_protected item_attempt_damaged item_attempt_destroyed item_attempt_forfeited ")
					TEXT("item_attempt_refunded item_claim_dropped item_carried item_attachment_changed item_attachment_retired ")
					TEXT("item_grants_reconciled item_migrated"));
				Add(TEXT("quests"), Quest, TEXT("SQL.Quest"), TEXT("quest_defined quest_renamed quest_forgotten quest_reader_restored"));
				Add(TEXT("dialogue"), Dialogue, TEXT("SQL.Dialogue"), TEXT("dialogue_rolled dialogue_heard dialogue_line_dropped"));
				Add(TEXT("rules"), Rules, TEXT("SQL.Rules"),
					TEXT("fact_changed word_changed setting_changed facts_carried membership_changed group_closed day_changed day_started ")
					TEXT("income_settled debt_repaid job_cancelled job_finished job_forfeited job_ready quote_cancelled quote_expired ")
					TEXT("quote_settled transfer_changed trigger_fired trigger_forfeited trigger_lapsed world_opened content_renamed"));
				Add(TEXT("attributes"), Attributes, TEXT("SQL.Attributes"),
					TEXT("attribute_changed attribute_empty attribute_full attribute_held attribute_owner_changed attribute_rebound ")
					TEXT("attribute_relation_changed attribute_relation_removed attribute_released attribute_source_ended ")
					TEXT("attribute_tier_changed attributes_changed shop_fame_changed"));
				Add(TEXT("effects"), Effects, TEXT("SQL.Effects"),
					TEXT("effect_applied effect_restored effect_refreshed effect_renewed effect_amended effect_migrated effect_held ")
					TEXT("effect_resumed effect_expired effect_removed effect_retired effect_ended effect_presence_changed effect_suspended ")
					TEXT("effect_recovery_changed effect_used effect_use_cancelled effects_ended_on_death effect_label_added effect_label_removed"));
				Add(TEXT("progression"), Progression, TEXT("SQL.Progression"),
					TEXT("claim_settled discovery_added milestone_reached order_placed order_settled progress_spent rank_changed rank_repriced ")
					TEXT("rank_source_changed rank_source_ended rank_sources_ended ranks_changed research_cancelled research_changed ")
					TEXT("research_finished research_ready research_started season_closed track_closed track_imported track_migrated ")
					TEXT("track_prestiged variant_added"));
				// Pending offers have a different lifetime from the actual payout (Reward).
				Add(TEXT("loot"), Loot, TEXT("SQL.Loot"),
					TEXT("loot_cancelled loot_counter_reset loot_counters_forgotten loot_dispatch_cancelled loot_dispatched ")
					TEXT("loot_expired loot_opened loot_renamed loot_rerolled loot_source_changed loot_upgraded"));
				Add(TEXT("dynamic_actions"), DynamicActions, TEXT("SQL.DynamicActions"),
					TEXT("dynamic_cancelled dynamic_completed dynamic_draft_offered dynamic_draft_picked dynamic_released dynamic_started ")
					TEXT("dynamic_target_settled dynamic_trigger_settled dynamic_window_opened"));
				Add(TEXT("interactions"), Interactions, TEXT("SQL.Interactions"),
					TEXT("object_used state_changed claim_released interaction_access_changed interaction_admitted interaction_group_completed ")
					TEXT("interaction_turn interaction_turn_lost interaction_transferred interaction_refund_paid definition_changed ")
					TEXT("object_updated object_owner_changed support_changed support_lost support_recovered"));
				Add(TEXT("director"), Director, TEXT("SQL.Director"),
					TEXT("encounter_fired encounter_planned encounter_scheduled encounter_settled entry_dispatch_ready entry_parked ")
					TEXT("entry_realized entry_rebound entry_retired entry_rewarded entry_transferred"));
				Add(TEXT("scenarios"), Scenarios, TEXT("SQL.Scenarios"),
					TEXT("scenario_started scenario_fallen scenario_revived scenario_ending scenario_sealed scenario_paused scenario_settled ")
					TEXT("scenario_prepared scenario_cancelled scenario_returned scenario_dispatch_ready participant_resolved phase_entered ")
					TEXT("phase_resolved phase_subject_resolved phase_left checkpoint_resumed round_settled cargo_moved cargo_crafted cargo_claimed ")
					TEXT("scenario_awarded scenario_collected scenario_award_lapsed scenario_goods_arrived match_ready matches_ready match_resolved bracket_resolved"));
				Add(TEXT("simulation"), Simulation, TEXT("SQL.Simulation"),
					TEXT("activity_changed production_changed scene_resolved simulation_job_resolved simulation_job_offered simulation_ticket_changed ")
					TEXT("simulation_place_changed simulation_need_reached simulation_credit_taken"));
#endif
				return Result;
			}();
			return Lookup;
		}

		uint16 Changes = 0;
		// Only an active inspector needs per-kind counts. Gameplay receives a bit once per category.
		TMap<const FKind*, int32> Counts;
		explicit FCommitEvents(const FESGResult& Result, bool bInspect = false)
		{
			for (const auto& Value : Result.Events)
			{
				if (!Value || Value->Type != EJson::Object) continue;
				const auto& Event = Value->AsObject();
				FString Name;
				if (!Event || !Event->TryGetStringField(TEXT("event"), Name)) continue;
				const auto* Kind = Kinds().Find(Name);
				if (!Kind || !Name.Equals(Kind->Event, ESearchCase::CaseSensitive) ||
					!FESGContext::EventOwner(Name).Equals(Kind->Owner, ESearchCase::CaseSensitive)) continue;
				Changes |= Kind->Changes;
				if (bInspect) ++Counts.FindOrAdd(Kind);
			}
		}
	};
}
