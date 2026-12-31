// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Components/EFPlayerSettingsStorage.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlayerStorageTest, "UnrealExtendedFramework.Input.PlayerStorage",
  EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFPlayerStorageTest::RunTest(const FString&)
{
  using namespace EFPlayerSettingsStorage;
  const FString Primary = TEXT("EFPlayerSettings");
  TestEqual(TEXT("Preserve original primary save"), Slot(0, Primary), Primary);
  TestEqual(TEXT("Key secondary save by platform user"), Slot(7, Primary), FString(TEXT("EFPlayerSettings_User_7")));
  TestTrue(TEXT("Independent files when UserIndex is ignored"), Slot(1, Primary) != Slot(2, Primary) && Slot(1, Primary) != Primary);
  TestTrue(TEXT("Leave positional files alone"), Slot(2, Primary) != TEXT("EFPlayerSettings_2"));
  TestTrue(TEXT("Only the original user migrates"), UsesLegacySlot(0) && !UsesLegacySlot(1));
  TestTrue(TEXT("No fallback slot for missing users"), Slot(INDEX_NONE, Primary).IsEmpty());
  TestTrue(TEXT("Secondary owner can save"), CanAccess(7, 7, true));
  TestFalse(TEXT("Stale timer after a user switch"), CanAccess(0, 1, true));
  TestFalse(TEXT("Unknown users cannot access a file"), CanAccess(INDEX_NONE, INDEX_NONE, true));
  TestFalse(TEXT("Unreadable saves are protected"), CanAccess(7, 7, false));
  return true;
}
#endif
