// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGRetention.h"
#include "ESGTransfer.h"
#include "Modules/ModuleManager.h"

void RegisterESGProgressionTracks();
void RegisterESGProgressionRanks();
void RegisterESGProgressionEarning();
void RegisterESGProgressionLife();
void RegisterESGProgressionTravel();
int64 NextProgressionWake(const FJsonObject& Root, int64 Now);
namespace ESG::Progression { bool FollowBodies(FESGContext& C); }

class FExtendedSQLProgressionModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGProgressionTracks();
		RegisterESGProgressionRanks();
		RegisterESGProgressionEarning();
		RegisterESGProgressionLife();
		RegisterESGProgressionTravel();
		// Behind the colon stands what "subject" names: a talent of a tree, a page of a guide or the track.
		FESGContext::DeclareEvents(TEXT("progression"),TEXT("claim_settled discovery_added:discovery milestone_reached order_placed order_settled progress_spent ")
			TEXT("rank_changed:talent rank_gives_nothing:talent rank_repriced:talent rank_source_changed:talent rank_source_ended:talent rank_sources_ended:track ranks_changed:track ")
			TEXT("refund_deferred research_cancelled research_changed research_finished research_ready research_started season_closed track_closed:track track_imported:track track_migrated:track ")
			TEXT("track_prestiged:track track_stuck:track variant_added:discovery"));
		FESGContext::DeclareNames(TEXT("progression"),TEXT("node:talent path:talent start:talent carry:talent remove:talent entry:discovery ")
			TEXT("currency:fact also:fact weights:fact totals:fact nets:fact"));
		FESGAlarmSource Endings;
		Endings.Next = &NextProgressionWake;
		Endings.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"progression_advance","limit":%d})"),Limit); };
		ESG::RegisterAlarm(TEXT("progression"),Endings);
		FESGFollowUp Bodies;
		Bodies.Settle = &ESG::Progression::FollowBodies;
		Bodies.Watches = {TEXT("attributes")};
		// Only a new owner matters here, never another amount.
		Bodies.Concerns = [](const FJsonObject&, const FString&) { return false; };
		ESG::RegisterFollowUp(TEXT("progression"),Bodies);
	}

	void ShutdownModule() override
	{
		ESG::UnregisterPortable(TEXT("progression"));
		ESG::UnregisterFollowUp(TEXT("progression"));
		ESG::UnregisterAlarm(TEXT("progression"));
		ESG::Retention::Unregister(TEXT("progression"));
		ESG::Opening::Unregister(TEXT("progression"));
		FESGContext::Unregister(TEXT("progression"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLProgressionModule, ExtendedSQLProgression)
