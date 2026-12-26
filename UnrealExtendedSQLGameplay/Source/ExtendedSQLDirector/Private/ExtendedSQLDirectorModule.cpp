// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGDirector();

class FExtendedSQLDirectorModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGDirector();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("director"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLDirectorModule, ExtendedSQLDirector)
