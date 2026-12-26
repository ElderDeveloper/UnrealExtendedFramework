// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "ESGPlan.h"
#include "Modules/ModuleManager.h"

void RegisterESGAttributes();
void RegisterESGAttributeFrames();

class FExtendedSQLAttributesModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGAttributes();
		RegisterESGAttributeFrames();
	}

	void ShutdownModule() override
	{
		ESG::SetAttributeFrameProjection({});
		FESGContext::Unregister(TEXT("attributes"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLAttributesModule, ExtendedSQLAttributes)
