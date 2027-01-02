// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedSQL");

#include "Messages/EFMessageCatalog.h"
#include "ESQLSubsystem.h"
#include "ESQLFileLayer.h"
#include "ESQLSession.h"
#include "ESQLSharedPackage.h"
#include "Modules/ModuleManager.h"
#include "Status/EFServiceStatus.h"

class FExtendedSQLModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		EFMessages::Register<FESQLSessionEvent>(TEXT("Extended.SQL.Ready"), TEXT("ExtendedSQL"));
		EFMessages::Register<FESQLSessionEvent>(TEXT("Extended.SQL.Closed"), TEXT("ExtendedSQL"));
		ESQL::FileLayer::RegisterRuntime();
		StatusHandle = FEFServiceStatusRegistry::Register(TEXT("SQL"), []()
		{
			// Profile checks can retry registration after module startup.
			const bool bReady = ESQL::FileLayer::IsRuntimeReady();
			FEFServiceStatus Status;
			Status.State = bReady ? EEFServiceState::Ready : EEFServiceState::Unavailable;
			Status.Summary = bReady ? TEXT("SQLite file layer ready") : TEXT("SQLite file layer unavailable on this target");
			if (bReady && !ESQL::FileLayer::IsSupported())
#if ESQL_WITH_PLATFORM_SAVES
				Status.Summary = TEXT("SQLite memory sessions, read-only catalogs and provider-based saves. Native files unavailable.");
#else
				Status.Summary = TEXT("SQLite memory sessions and read-only catalogs only. Native saves unavailable.");
#endif
			return Status;
		});
	}

	virtual void ShutdownModule() override
	{
		EFMessages::UnregisterOwner(TEXT("ExtendedSQL"));
		FESQLSession::DrainReplicaLoads();
		ESQL::Shared::Drain();
		FEFServiceStatusRegistry::Unregister(StatusHandle);
		ESQL::FileLayer::Unregister();
	}

	virtual bool SupportsDynamicReloading() override { return false; }

private:
	int32 StatusHandle = 0;
};

IMPLEMENT_MODULE(FExtendedSQLModule, ExtendedSQL)
