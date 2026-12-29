// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "Modules/ModuleManager.h"

void RegisterESGQuests();
void RegisterESGQuestWork();
void RegisterESGQuestContent();
void UnregisterESGQuestWork();
void RegisterESGQuestTravel();
void UnregisterESGQuestTravel();
namespace ESG::Quests
{
	int64 NextWork(const FJsonObject& Root, int64 Now);
	bool FollowWorld(FESGContext& C);
	bool CanMatter(const FJsonObject& Root, const FString& Owner);
}

class FExtendedSQLQuestsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGQuests();
		RegisterESGQuestWork();
		RegisterESGQuestContent();
		RegisterESGQuestTravel();
		// The subject of the events with a kind is the quest itself. So a rename reaches everybody who listens to them.
		FESGContext::DeclareEvents(TEXT("quests"), TEXT("quest_started:quest quest_step_done quest_step_skipped quest_ready:quest quest_done:quest quest_failed:quest quest_retired:quest ")
			TEXT("quest_changed quest_recovered quest_rewarded quest_reward_paid quest_reward_assigned quest_reward_forfeited quest_held quest_repaired quest_reader_restored quest_penalty_paid:quest ")
			TEXT("quest_defined:quest quest_renamed quest_forgotten:quest quest_not_carried:quest"));
		// What a traveller has done before.
		FESGContext::DeclareNames(TEXT("quests"), TEXT("past:quest"));
		FESGAlarmSource Work;
		Work.Next = &ESG::Quests::NextWork;
		Work.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"quest_settle","limit":%d})"), Limit); };
		// Quests live from what other features report.
		Work.bReadsOthers = true;
		ESG::RegisterAlarm(TEXT("quests"), Work);
		// A condition can ask about anything, also about a feature of the project.
		FESGFollowUp Watch;
		Watch.Settle = &ESG::Quests::FollowWorld;
		Watch.Watches = {TEXT("*")};
		Watch.Concerns = &ESG::Quests::CanMatter;
		ESG::RegisterFollowUp(TEXT("quests"), Watch);
	}

	void ShutdownModule() override
	{
		ESG::Content::Unregister(TEXT("quests"));
		ESG::UnregisterFollowUp(TEXT("quests"));
		ESG::UnregisterAlarm(TEXT("quests"));
		UnregisterESGQuestTravel();
		UnregisterESGQuestWork();
		FESGContext::Unregister(TEXT("quests"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLQuestsModule, ExtendedSQLQuests)
