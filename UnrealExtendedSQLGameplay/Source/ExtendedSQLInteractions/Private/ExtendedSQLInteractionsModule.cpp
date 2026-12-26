// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGInteractions();

class FExtendedSQLInteractionsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGInteractions();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("interactions"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLInteractionsModule, ExtendedSQLInteractions)
