// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGDirector();
namespace ESG::Director { void UnregisterUpkeep(); }

class FExtendedSQLDirectorModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGDirector();
		// The subject of an entry is the kind of thing that appears.
		FESGContext::DeclareEvents(TEXT("director"),TEXT("encounter_due encounter_fired encounter_gap encounter_planned:spawn encounter_scheduled encounter_settled encounter_stuck:spawn ")
			TEXT("entry_dispatch_ready:spawn entry_parked:spawn entry_realized:spawn entry_rebound:spawn entry_retired:spawn entry_rewarded:spawn entry_transferred:spawn"));
		// Other features have definitions, groups and actions of their own. Pool and actions are lists by child.
		FESGContext::DeclareNames(TEXT("director"),TEXT("definition:encounter base:encounter subject:spawn pool:child actions:child timer_child:child group:encounter_group roster_of:group"));
	}

	void ShutdownModule() override
	{
		ESG::Director::UnregisterUpkeep();
		FESGContext::Unregister(TEXT("director"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLDirectorModule, ExtendedSQLDirector)
