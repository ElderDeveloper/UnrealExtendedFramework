// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "Modules/ModuleManager.h"

void RegisterESGInteractions();
void UnregisterESGInteractions();

class FExtendedSQLInteractionsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGInteractions();
	}

	void ShutdownModule() override
	{
		UnregisterESGInteractions();
	}
};

IMPLEMENT_MODULE(FExtendedSQLInteractionsModule, ExtendedSQLInteractions)
