// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGSimulation();

class FExtendedSQLSimulationModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGSimulation();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("simulation"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLSimulationModule, ExtendedSQLSimulation)
