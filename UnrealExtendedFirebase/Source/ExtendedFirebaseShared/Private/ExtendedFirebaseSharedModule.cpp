// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseSharedModule.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedFirebase");

#include "Modules/ModuleManager.h"

void FExtendedFirebaseSharedModule::StartupModule()
{
}

void FExtendedFirebaseSharedModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseSharedModule, ExtendedFirebaseShared)
