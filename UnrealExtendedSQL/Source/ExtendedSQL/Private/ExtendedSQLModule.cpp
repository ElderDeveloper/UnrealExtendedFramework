// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageCatalog.h"
#include "ESQLSubsystem.h"
#endif
#include "ESQLFileLayer.h"
#include "ESQLSession.h"
#include "Modules/ModuleManager.h"
#include "Status/EFServiceStatus.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 3, "UnrealExtendedSQL");

class FExtendedSQLModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		EFMessages::Register<FESQLSessionEvent>(TEXT("Extended.SQL.Ready"), TEXT("ExtendedSQL"));
		EFMessages::Register<FESQLSessionEvent>(TEXT("Extended.SQL.Closed"), TEXT("ExtendedSQL"));
#endif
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
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		EFMessages::UnregisterOwner(TEXT("ExtendedSQL"));
#endif
		FESQLSession::DrainReplicaLoads();
		FEFServiceStatusRegistry::Unregister(StatusHandle);
		ESQL::FileLayer::Unregister();
	}

	virtual bool SupportsDynamicReloading() override { return false; }

private:
	int32 StatusHandle = 0;
};

IMPLEMENT_MODULE(FExtendedSQLModule, ExtendedSQL)
