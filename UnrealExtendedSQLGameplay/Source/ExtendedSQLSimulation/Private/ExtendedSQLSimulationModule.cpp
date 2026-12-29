// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGSimulationAgents.h"
#include "ESGSimulationDays.h"
#include "ESGSimulationDefinitions.h"
#include "ESGSimulationNeeds.h"
#include "ESGSimulationPlaces.h"
#include "ESGSimulationProduction.h"
#include "ESGSimulationScenes.h"
#include "ESGSimulationTimeline.h"
#include "ESGSimulationUpkeep.h"
#include "Modules/ModuleManager.h"

void RegisterESGSimulationContent();

class FExtendedSQLSimulationModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		using namespace ESG::Simulation;
		RegisterAgents();
		RegisterDefinitions();
		RegisterNeeds();
		RegisterPlaces();
		RegisterWork();
		RegisterRoutes();
		RegisterScenes();
		RegisterHappenings();
		RegisterIntervals();
		RegisterProduction();
		RegisterViews();
		RegisterRenames();
		RegisterUpkeep();
		RegisterOpening();
		FollowDays();
		FESGContext::DeclareEvents(TEXT("simulation"), TEXT("activity_changed interval_settled production_changed=resource scene_resolved=scene simulation_boundary simulation_job_resolved ")
			TEXT("simulation_job_offered simulation_ticket_changed simulation_place_changed simulation_scene_cue=scene simulation_need_reached simulation_happening_skipped ")
			TEXT("simulation_credit_taken simulation_stalled"));
		// Who and what the fields of these operations and events mean. "action" is a word here, no action of a project.
		FESGContext::DeclareNames(TEXT("simulation"), TEXT("action:word holder:agent member:agent members:agent replacement:agent recipient:agent person:agent people:agent roster:agent pool:agent ")
			TEXT("redirect:resource costs:resource generations:resource requires:job parent:job offers:job use:simulation_use unit:item credits:item"));
		RegisterESGSimulationContent();
	}

	void ShutdownModule() override
	{
		using namespace ESG::Simulation;
		ESG::Content::Unregister(TEXT("simulation"));
		ForgetDays();
		UnregisterOpening();
		UnregisterUpkeep();
		FESGContext::Unregister(TEXT("simulation"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLSimulationModule, ExtendedSQLSimulation)
