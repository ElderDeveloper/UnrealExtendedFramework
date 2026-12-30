// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ExtendedSaveModule.h"

#include "EFFoundationVersion.h"
#include "ESaveInternal.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"

// Fails the build with a readable message if this copy is paired with an older foundation.
EF_REQUIRE_FOUNDATION_VERSION(1, 8, "UnrealExtendedSave");

DEFINE_LOG_CATEGORY(LogExtendedSave);

void FExtendedSaveModule::StartupModule()
{
#if WITH_DEV_AUTOMATION_TESTS
	TestStartHandle = FAutomationTestFramework::Get().OnTestStartEvent.AddLambda([bFirst = true](FAutomationTestBase*) mutable
	{
		if (bFirst)
		{
			ESavePrivate::DeleteTestSaves(/*bAlways*/ true);
			bFirst = false;
		}
	});
	TestEndHandle = FAutomationTestFramework::Get().OnTestEndEvent.AddLambda([](FAutomationTestBase*) { ESavePrivate::DeleteTestSaves(/*bAlways*/ false); });
#endif
}

void FExtendedSaveModule::ShutdownModule()
{
#if WITH_DEV_AUTOMATION_TESTS
	FAutomationTestFramework::Get().OnTestStartEvent.Remove(TestStartHandle);
	FAutomationTestFramework::Get().OnTestEndEvent.Remove(TestEndHandle);
#endif
}

IMPLEMENT_MODULE(FExtendedSaveModule, ExtendedSave)
