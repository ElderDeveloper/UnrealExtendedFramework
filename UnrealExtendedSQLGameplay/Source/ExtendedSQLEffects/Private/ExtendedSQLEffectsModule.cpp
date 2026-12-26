// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "ESGPlan.h"
#include "Modules/ModuleManager.h"

void RegisterESGEffects();
namespace ESGEffects
{
	bool CanAdvanceInWorker(const FJsonObject& State);
	bool PickAdvanceOwners(const FJsonObject& State, int64 Now, TSet<FString>& Owners);
}

class FExtendedSQLEffectsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGEffects();
		ESG::SetAdvanceProjection(&ESGEffects::CanAdvanceInWorker,&ESGEffects::PickAdvanceOwners);
	}

	void ShutdownModule() override
	{
		ESG::SetAdvanceProjection(nullptr);
		FESGContext::Unregister(TEXT("effects"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLEffectsModule, ExtendedSQLEffects)
