// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"
#include "ESQLCompatibility.h"
#include "Messages/EFMessageCatalog.h"
#include "ESQLGuestWork.h"
#include "Modules/ModuleManager.h"

class FExtendedSQLNetModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		EFMessages::Register<FESQLCatalogMismatchMessage>(TEXT("Extended.SQL.CatalogMismatch"), TEXT("ExtendedSQLNet"));
	}

	virtual void ShutdownModule() override
	{
		EFMessages::UnregisterOwner(TEXT("ExtendedSQLNet"));
		ESQL::Guest::Drain();
		FESQLSession::DrainReplicaLoads();
	}
	virtual bool SupportsDynamicReloading() override { return false; }
};

IMPLEMENT_MODULE(FExtendedSQLNetModule, ExtendedSQLNet)
