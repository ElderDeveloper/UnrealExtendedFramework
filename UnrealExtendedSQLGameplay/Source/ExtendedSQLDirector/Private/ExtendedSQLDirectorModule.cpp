// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "Modules/ModuleManager.h"

void RegisterESGDirector();
void RegisterESGDirectorContent();
namespace ESG::Director { void UnregisterUpkeep(); }

class FExtendedSQLDirectorModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGDirector();
		RegisterESGDirectorContent();
		// The subject of an entry is the kind of thing that appears.
		FESGContext::DeclareEvents(TEXT("director"),TEXT("encounter_due=source encounter_fired=source encounter_gap encounter_planned:spawn encounter_scheduled=source encounter_settled=source encounter_stuck:spawn ")
			TEXT("entry_dispatch_ready:spawn entry_parked:spawn entry_realized:spawn entry_rebound:spawn entry_retired:spawn entry_rewarded:spawn entry_transferred:spawn"));
		// Other features have definitions, groups and actions of their own. Pool and actions are lists by child.
		FESGContext::DeclareNames(TEXT("director"),TEXT("definition:encounter base:encounter subject:spawn pool:child actions:child timer_child:child group:encounter_group roster_of:group difficulty:fact"));
	}

	void ShutdownModule() override
	{
		ESG::Content::Unregister(TEXT("director"));
		ESG::Director::UnregisterUpkeep();
		FESGContext::Unregister(TEXT("director"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLDirectorModule, ExtendedSQLDirector)
