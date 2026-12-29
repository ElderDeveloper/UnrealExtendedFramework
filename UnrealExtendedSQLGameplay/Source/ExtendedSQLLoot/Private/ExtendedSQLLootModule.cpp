// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "Modules/ModuleManager.h"

void RegisterESGLoot();
void RegisterESGLootContent();
void RegisterESGLootUpkeep();
void UnregisterESGLootUpkeep();

class FExtendedSQLLootModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGLoot();
		RegisterESGLootContent();
		RegisterESGLootUpkeep();
		FESGContext::DeclareEvents(TEXT("loot"),TEXT("loot_cancelled=table loot_counter_reset loot_counters_forgotten loot_dispatch_cancelled loot_dispatched loot_expired=table ")
			TEXT("loot_opened=table loot_paid=table*count loot_renamed loot_rerolled=table loot_source_changed loot_stuck loot_upgraded"));
		// A group here is a common count and no group of members. The currency of a reroll is a fact of the player.
		FESGContext::DeclareNames(TEXT("loot"),TEXT("fallback:table group:loot_group currency:fact fortune_by:attribute party_by:group"));
	}

	void ShutdownModule() override
	{
		ESG::Content::Unregister(TEXT("loot"));
		UnregisterESGLootUpkeep();
		FESGContext::Unregister(TEXT("loot"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLLootModule, ExtendedSQLLoot)
