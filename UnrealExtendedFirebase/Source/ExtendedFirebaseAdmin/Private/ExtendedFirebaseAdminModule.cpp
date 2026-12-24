// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseAdminModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 4, "UnrealExtendedFirebase");

void FExtendedFirebaseAdminModule::StartupModule()
{
}

void FExtendedFirebaseAdminModule::ShutdownModule()
{
}

bool FExtendedFirebaseAdminModule::IsAdminCompiledIn()
{
#if WITH_EFB_ADMIN
	return true;
#else
	return false;
#endif
}

IMPLEMENT_MODULE(FExtendedFirebaseAdminModule, ExtendedFirebaseAdmin)
