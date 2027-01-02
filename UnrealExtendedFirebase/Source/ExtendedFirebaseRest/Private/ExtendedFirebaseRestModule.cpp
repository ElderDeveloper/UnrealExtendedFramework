// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseRestModule.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedFirebase");

#include "Modules/ModuleManager.h"

void FExtendedFirebaseRestModule::StartupModule()
{
}

void FExtendedFirebaseRestModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseRestModule, ExtendedFirebaseRest)
