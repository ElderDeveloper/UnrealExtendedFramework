// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "ESGMessages.h"

namespace ESGMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DialogueChanged, "Extended.SQLGameplay.DialogueChanged", "A committed scope revision changed a dialogue session.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(QuestChanged, "Extended.SQLGameplay.QuestChanged", "A committed scope revision changed a SQL quest.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RewardCommitted, "Extended.SQLGameplay.RewardCommitted", "A committed transaction granted a reward.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InventoryChanged, "Extended.SQLGameplay.InventoryChanged", "A committed transaction changed inventory.");
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(RulesChanged, "Extended.SQLGameplay.RulesChanged", "A committed transaction changed a rule, fact or world state.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(AttributesChanged, "Extended.SQLGameplay.AttributesChanged", "A committed transaction changed an attribute or its ownership.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(EffectsChanged, "Extended.SQLGameplay.EffectsChanged", "A committed transaction changed an effect or its lifetime.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ProgressionChanged, "Extended.SQLGameplay.ProgressionChanged", "A committed transaction changed player progression.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LootChanged, "Extended.SQLGameplay.LootChanged", "A committed transaction changed loot offers or loot source state.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DynamicActionsChanged, "Extended.SQLGameplay.DynamicActionsChanged", "A committed transaction changed a dynamic action.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(InteractionsChanged, "Extended.SQLGameplay.InteractionsChanged", "A committed transaction changed an interaction or its availability.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(DirectorChanged, "Extended.SQLGameplay.DirectorChanged", "A committed transaction changed an encounter or a director entry.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ScenariosChanged, "Extended.SQLGameplay.ScenariosChanged", "A committed transaction changed a scenario or its outcome.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SimulationChanged, "Extended.SQLGameplay.SimulationChanged", "A committed transaction changed a simulation activity or its output.");
#endif
}
#endif
#include "ESGContent.h"
#include "ESGContext.h"
#include "ESGRetention.h"
#include "ESGStorage.h"
#include "ESGTransfer.h"
#include "Modules/ModuleManager.h"
#include "Misc/ConfigCacheIni.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 8, "UnrealExtendedSQLGameplay");
DEFINE_LOG_CATEGORY(LogExtendedSQLGameplay);

namespace ESG::Scheduler { int64 NextWake(const FJsonObject& Root, int64 Now); }
void RegisterESGNamedRules();
void RegisterESGRules();
void RegisterESGTraits();
void RegisterESGEconomy();
void RegisterESGExtensions();
void RegisterESGTransfer();
void RegisterESGPortable();
void RegisterESGRenames();
void RegisterESGRetention();
void RegisterESGTriggers();
void RegisterESGOpening();
void RegisterESGRuleViews();
void RegisterESGRuleContent();

class FExtendedSQLRulesModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.RewardCommitted"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.DialogueChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.QuestChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.InventoryChanged"), TEXT("ExtendedSQLRules"), true);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.RulesChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.AttributesChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.EffectsChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.ProgressionChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.LootChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.DynamicActionsChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.InteractionsChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.DirectorChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.ScenariosChanged"), TEXT("ExtendedSQLRules"), true);
		EFMessages::Register<FESGCommitMessage>(TEXT("Extended.SQLGameplay.SimulationChanged"), TEXT("ExtendedSQLRules"), true);
#endif
#endif
		ESG::Storage::StartCleaner();
		RegisterESGRules();
		RegisterESGNamedRules();
		RegisterESGTraits();
		RegisterESGEconomy();
		RegisterESGExtensions();
		RegisterESGTransfer();
		RegisterESGPortable();
		RegisterESGRenames();
		RegisterESGRetention();
		RegisterESGTriggers();
		RegisterESGOpening();
		RegisterESGRuleViews();
		RegisterESGRuleContent();
		FESGContext::DeclareEvents(TEXT("rules"),TEXT("chance_drawn content_renamed day_changed day_started debt_repaid fact_changed:fact=key facts_carried group_closed=group income_settled job_cancelled=job job_finished=job job_forfeited=job ")
			TEXT("job_ready=job job_skipped=job membership_changed=group quote_cancelled quote_expired quote_settled quote_stuck reader_dropped records_pruned rule_noted setting_changed:setting=key transfer_changed transfer_left_out ")
			TEXT("trigger_crowded trigger_fired trigger_forfeited trigger_lapsed trigger_owed trigger_skipped trigger_waiting word_changed:fact=key world_opened"));
		FESGAlarmSource Jobs;
		Jobs.Next = &ESG::Scheduler::NextWake;
		Jobs.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"rule_wake","limit":%d})"),Limit); };
		ESG::RegisterAlarm(TEXT("rules"),Jobs);
		TArray<FString> Features;
		GConfig->GetArray(TEXT("ExtendedSQLGameplay"), TEXT("Features"), Features, GGameIni);
		for (const FString& Feature : Features)
		{
			if (!ESG::Enable(Feature))
				UE_LOG(LogExtendedSQLGameplay, Error, TEXT("Unknown or unavailable Extended SQL Gameplay feature '%s'."), *Feature);
		}
	}

	void ShutdownModule() override
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		EFMessages::UnregisterOwner(TEXT("ExtendedSQLRules"));
#endif
		ESG::Content::Unregister(TEXT("rules"));
		ESG::UnregisterAlarm(TEXT("rules"));
		ESG::UnregisterPortable(TEXT("rules"));
		ESG::Retention::Unregister(TEXT("rules"));
		FESGContext::Unregister(TEXT("rules"));
		ESG::Storage::StopCleaner();
	}
};

IMPLEMENT_MODULE(FExtendedSQLRulesModule, ExtendedSQLRules)
