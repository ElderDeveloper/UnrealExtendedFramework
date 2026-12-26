// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGQuests();

class FExtendedSQLQuestsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGQuests();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("quests"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLQuestsModule, ExtendedSQLQuests)
