// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseRestModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 4, "UnrealExtendedFirebase");

void FExtendedFirebaseRestModule::StartupModule()
{
}

void FExtendedFirebaseRestModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseRestModule, ExtendedFirebaseRest)
