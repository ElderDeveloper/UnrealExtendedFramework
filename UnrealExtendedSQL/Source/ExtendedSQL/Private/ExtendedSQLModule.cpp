// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFFoundationVersion.h"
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
		const bool bReady = ESQL::FileLayer::Register();
		StatusHandle = FEFServiceStatusRegistry::Register(TEXT("SQL"), [bReady]()
		{
			FEFServiceStatus Status;
			Status.State = bReady ? EEFServiceState::Ready : EEFServiceState::Unavailable;
			Status.Summary = bReady ? TEXT("SQLite file layer ready") : TEXT("SQLite file layer unavailable on this target");
			return Status;
		});
	}

	virtual void ShutdownModule() override
	{
		FESQLSession::DrainReplicaLoads();
		FEFServiceStatusRegistry::Unregister(StatusHandle);
		ESQL::FileLayer::Unregister();
	}

	virtual bool SupportsDynamicReloading() override { return false; }

private:
	int32 StatusHandle = 0;
};

IMPLEMENT_MODULE(FExtendedSQLModule, ExtendedSQL)
