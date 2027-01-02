// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseAdminModule.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedFirebase");

#include "Modules/ModuleManager.h"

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
