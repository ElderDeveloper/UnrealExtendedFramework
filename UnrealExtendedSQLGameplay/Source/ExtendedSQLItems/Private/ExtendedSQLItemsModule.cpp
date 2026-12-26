// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGItems();

class FExtendedSQLItemsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGItems();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("items"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLItemsModule, ExtendedSQLItems)
