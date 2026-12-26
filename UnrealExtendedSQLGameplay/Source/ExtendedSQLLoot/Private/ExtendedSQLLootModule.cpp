// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGLoot();

class FExtendedSQLLootModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGLoot();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("loot"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLLootModule, ExtendedSQLLoot)
