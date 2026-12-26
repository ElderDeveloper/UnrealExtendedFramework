// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGProgression();

class FExtendedSQLProgressionModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGProgression();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("progression"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLProgressionModule, ExtendedSQLProgression)
