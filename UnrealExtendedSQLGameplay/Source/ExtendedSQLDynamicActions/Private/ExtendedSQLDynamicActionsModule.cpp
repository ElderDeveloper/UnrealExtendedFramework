// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESGContext.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGRetention.h"
#include "ESGTransfer.h"
#include "Modules/ModuleManager.h"

void RegisterESGDynamicActions();
void RegisterESGDynamicActionContent();
namespace ESG::Dynamic
{
	int64 NextActionWake(const FJsonObject& Root, int64 Now);
	void OpenActions(FESGContext& C, int64& Budget, bool& bMore);
	void PruneActions(FESGContext& C, int64 Before, Retention::FBudget& Budget);
	bool FollowNewNames(FESGContext& C);
	void RegisterActionTravel();
}

class FExtendedSQLDynamicActionsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGDynamicActions();
		RegisterESGDynamicActionContent();
		FESGContext::DeclareEvents(TEXT("dynamic_actions"),TEXT("dynamic_cancelled:action dynamic_completed:action dynamic_cue:action dynamic_draft_offered dynamic_draft_picked ")
			TEXT("dynamic_press_dropped:action dynamic_press_queued:action dynamic_pulse_denied:action dynamic_pulse_settled:action dynamic_released:action ")
			TEXT("dynamic_started:action dynamic_stuck:action dynamic_target_failed:action dynamic_target_settled:action dynamic_trigger_discarded dynamic_trigger_queued ")
			TEXT("dynamic_trigger_settled dynamic_window_opened:action"));
		// Letting go of a button can start another action. The field has another name there. Upgrades are lists by name.
		FESGContext::DeclareNames(TEXT("dynamic_actions"),TEXT("next:action tap:action grants:modifier pool:modifier choices:modifier"));
		FESGAlarmSource Alarm;
		Alarm.Next = &ESG::Dynamic::NextActionWake;
		Alarm.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"dynamic_advance","limit":%d})"),FMath::Clamp(Limit,1,64)); };
		ESG::RegisterAlarm(TEXT("dynamic_actions"),Alarm);
		ESG::Opening::Register(TEXT("dynamic_actions"),&ESG::Dynamic::OpenActions);
		ESG::Retention::Register(TEXT("dynamic_actions"),&ESG::Dynamic::PruneActions);
		FESGFollowUp Names;
		Names.Settle = &ESG::Dynamic::FollowNewNames;
		Names.Watches = {TEXT("dynamic_actions")};
		ESG::RegisterFollowUp(TEXT("dynamic_actions"),Names);
		ESG::Dynamic::RegisterActionTravel();
	}

	void ShutdownModule() override
	{
		ESG::Content::Unregister(TEXT("dynamic_actions"));
		ESG::UnregisterPortable(TEXT("dynamic_actions"));
		ESG::UnregisterFollowUp(TEXT("dynamic_actions"));
		ESG::UnregisterAlarm(TEXT("dynamic_actions"));
		ESG::Opening::Unregister(TEXT("dynamic_actions"));
		ESG::Retention::Unregister(TEXT("dynamic_actions"));
		FESGContext::Unregister(TEXT("dynamic_actions"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLDynamicActionsModule, ExtendedSQLDynamicActions)
