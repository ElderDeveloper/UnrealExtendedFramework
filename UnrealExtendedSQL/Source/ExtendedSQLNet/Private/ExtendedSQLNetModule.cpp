// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
#include "ESQLCompatibility.h"
#include "Messages/EFMessageCatalog.h"
#endif
#include "ESQLGuestWork.h"
#include "Modules/ModuleManager.h"

class FExtendedSQLNetModule final : public IModuleInterface
{
public:
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
	virtual void StartupModule() override
	{
		EFMessages::Register<FESQLCatalogMismatchMessage>(TEXT("Extended.SQL.CatalogMismatch"), TEXT("ExtendedSQLNet"));
	}
#endif

	virtual void ShutdownModule() override
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
		EFMessages::UnregisterOwner(TEXT("ExtendedSQLNet"));
#endif
		ESQL::Guest::Drain();
		FESQLSession::DrainReplicaLoads();
	}
	virtual bool SupportsDynamicReloading() override { return false; }
};

IMPLEMENT_MODULE(FExtendedSQLNetModule, ExtendedSQLNet)
