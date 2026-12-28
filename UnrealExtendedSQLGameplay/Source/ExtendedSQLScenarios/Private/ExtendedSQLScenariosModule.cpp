// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "Modules/ModuleManager.h"

void RegisterESGScenarios();
void UnregisterESGScenarios();

class FExtendedSQLScenariosModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGScenarios();
	}

	void ShutdownModule() override
	{
		UnregisterESGScenarios();
	}
};

IMPLEMENT_MODULE(FExtendedSQLScenariosModule, ExtendedSQLScenarios)
