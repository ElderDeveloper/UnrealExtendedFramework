// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedFirebaseModule.h"

#include "EFFoundationVersion.h"
#include "Modules/ModuleManager.h"
#include "Native/EFBAppRegistry.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 4, "UnrealExtendedFirebase");

void FExtendedFirebaseModule::StartupModule()
{
}

void FExtendedFirebaseModule::ShutdownModule()
{
	FEFBAppRegistry::Get().ShutdownOnModuleUnload();
}

IMPLEMENT_MODULE(FExtendedFirebaseModule, ExtendedFirebase)
