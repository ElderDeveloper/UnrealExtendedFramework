// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseTestingModule.h"

#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedFirebase");

#include "Modules/ModuleManager.h"

void FExtendedFirebaseTestingModule::StartupModule()
{
}

void FExtendedFirebaseTestingModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FExtendedFirebaseTestingModule, ExtendedFirebaseTesting)
