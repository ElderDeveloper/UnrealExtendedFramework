// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseTestingModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 4, "UnrealExtendedFirebase");

void FExtendedFirebaseTestingModule::StartupModule()
{
}

void FExtendedFirebaseTestingModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseTestingModule, ExtendedFirebaseTesting)
