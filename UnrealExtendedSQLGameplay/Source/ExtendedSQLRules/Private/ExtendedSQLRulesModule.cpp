// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"
#include "Misc/ConfigCacheIni.h"

void RegisterESGNamedRules();
void RegisterESGRules();
void RegisterESGTraits();
void RegisterESGEconomy();
void RegisterESGExtensions();
void RegisterESGTransfer();

class FExtendedSQLRulesModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGRules();
		RegisterESGNamedRules();
		RegisterESGTraits();
		RegisterESGEconomy();
		RegisterESGExtensions();
		RegisterESGTransfer();
		TArray<FString> Features;
		GConfig->GetArray(TEXT("ExtendedSQLGameplay"), TEXT("Features"), Features, GGameIni);
		for (const FString& Feature : Features)
		{
			if (!ESG::Enable(Feature))
				UE_LOG(LogTemp, Error, TEXT("Unknown or unavailable Extended SQL Gameplay feature '%s'."), *Feature);
		}
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("rules"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLRulesModule, ExtendedSQLRules)
