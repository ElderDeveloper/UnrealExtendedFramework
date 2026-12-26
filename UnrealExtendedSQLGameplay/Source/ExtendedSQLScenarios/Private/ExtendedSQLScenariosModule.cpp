// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGScenarios();

class FExtendedSQLScenariosModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGScenarios();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("scenarios"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLScenariosModule, ExtendedSQLScenarios)
