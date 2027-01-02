// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseBlueprintsModule.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedFirebase");

#include "Modules/ModuleManager.h"

void FExtendedFirebaseBlueprintsModule::StartupModule()
{
}

void FExtendedFirebaseBlueprintsModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseBlueprintsModule, ExtendedFirebaseBlueprints)
