// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseAdminBlueprintsModule.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedFirebase");

#include "Modules/ModuleManager.h"

void FExtendedFirebaseAdminBlueprintsModule::StartupModule()
{
}

void FExtendedFirebaseAdminBlueprintsModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseAdminBlueprintsModule, ExtendedFirebaseAdminBlueprints)
