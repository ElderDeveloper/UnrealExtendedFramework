// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGLoot();
void RegisterESGLootUpkeep();
void UnregisterESGLootUpkeep();

class FExtendedSQLLootModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGLoot();
		RegisterESGLootUpkeep();
		FESGContext::DeclareEvents(TEXT("loot"),TEXT("loot_cancelled loot_counter_reset loot_counters_forgotten loot_dispatch_cancelled loot_dispatched loot_expired ")
			TEXT("loot_opened loot_paid loot_renamed loot_rerolled loot_source_changed loot_stuck loot_upgraded"));
		// A group here is a common count and no group of members. The currency of a reroll is a fact of the player.
		FESGContext::DeclareNames(TEXT("loot"),TEXT("fallback:table group:loot_group currency:fact"));
	}

	void ShutdownModule() override
	{
		UnregisterESGLootUpkeep();
		FESGContext::Unregister(TEXT("loot"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLLootModule, ExtendedSQLLoot)
