// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "ESGPlan.h"
#include "Modules/ModuleManager.h"

void RegisterESGEffects();
void UnregisterESGEffects();
namespace ESGEffects
{
	bool CanAdvanceInWorker(const FJsonObject& State);
}

class FExtendedSQLEffectsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGEffects();
		ESG::SetAdvanceProjection(&ESGEffects::CanAdvanceInWorker);
	}

	void ShutdownModule() override
	{
		ESG::SetAdvanceProjection(nullptr);
		UnregisterESGEffects();
	}
};

IMPLEMENT_MODULE(FExtendedSQLEffectsModule, ExtendedSQLEffects)
