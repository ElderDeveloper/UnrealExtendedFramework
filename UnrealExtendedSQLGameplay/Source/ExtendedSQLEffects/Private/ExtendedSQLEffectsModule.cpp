// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGPlan.h"
#include "Modules/ModuleManager.h"

void RegisterESGEffects();
void RegisterESGEffectContent();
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
		RegisterESGEffectContent();
		ESG::SetAdvanceProjection(&ESGEffects::CanAdvanceInWorker);
	}

	void ShutdownModule() override
	{
		ESG::Content::Unregister(TEXT("effects"));
		ESG::SetAdvanceProjection(nullptr);
		UnregisterESGEffects();
	}
};

IMPLEMENT_MODULE(FExtendedSQLEffectsModule, ExtendedSQLEffects)
