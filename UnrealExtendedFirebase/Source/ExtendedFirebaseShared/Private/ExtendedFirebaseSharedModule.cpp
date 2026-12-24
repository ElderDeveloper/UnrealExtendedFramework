// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseSharedModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 4, "UnrealExtendedFirebase");

void FExtendedFirebaseSharedModule::StartupModule()
{
}

void FExtendedFirebaseSharedModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseSharedModule, ExtendedFirebaseShared)
