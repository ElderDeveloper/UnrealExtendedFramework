// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"
#include "ESQLGuestWork.h"
#include "Modules/ModuleManager.h"

class FExtendedSQLNetModule final : public IModuleInterface
{
public:
	virtual void ShutdownModule() override
	{
		ESQL::Guest::Drain();
		FESQLSession::DrainReplicaLoads();
	}
	virtual bool SupportsDynamicReloading() override { return false; }
};

IMPLEMENT_MODULE(FExtendedSQLNetModule, ExtendedSQLNet)
