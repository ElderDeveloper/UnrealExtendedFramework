// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGDynamicActions();

class FExtendedSQLDynamicActionsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGDynamicActions();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("dynamic_actions"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLDynamicActionsModule, ExtendedSQLDynamicActions)
