// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFSettingsTestAccess.h"
#include "Engine/UserInterfaceSettings.h"
#include "ModularSettings/Settings/Examples/EFScreenSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsFieldOfViewTest, "UnrealExtendedFramework.ModularSettings.FieldOfView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsFieldOfViewTest::RunTest(const FString&)
{
	FEFSettingsFixture Fixture;
	UEFFieldOfViewSetting* Setting = NewObject<UEFFieldOfViewSetting>(Fixture.Subsystem);
	Fixture.Subsystem->RegisterSetting(Setting);
	const FEFViewAdjustments& Views = FEFSettingsTestAccess::GetViewAdjustments(*Fixture.Subsystem);

	Setting->RefreshAndApply();
	TestFalse(TEXT("the default changes nothing"), Views.ChangesAnything());

	Setting->SetValue(110.f);
	Setting->RefreshAndApply();
	TestTrue(TEXT("the usual camera shows what was asked for"), FMath::IsNearlyEqual(Views.AdjustFieldOfView(90.f, 1.f), 110.f, 0.01f));
	const float Zoomed = Views.AdjustFieldOfView(30.f, 1.f);
	TestTrue(TEXT("a camera that zooms in still does"), Zoomed > 30.f && Zoomed < 45.f);
	TestEqual(TEXT("a view that gets no share of it stays"), Views.AdjustFieldOfView(90.f, 0.f), 90.f);

	// A project whose cameras are at 100.
	Setting->CameraFieldOfView = 100.f;
	Setting->SetValue(100.f);
	Setting->RefreshAndApply();
	TestFalse(TEXT("the cameras' own value changes nothing"), Views.ChangesAnything());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsUIScaleTest, "UnrealExtendedFramework.ModularSettings.UIScale",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsUIScaleTest::RunTest(const FString&)
{
	FEFSettingsFixture Fixture;
	const float ProjectScale = GetDefault<UUserInterfaceSettings>()->ApplicationScale;
	UEFUIScaleSetting* Setting = NewObject<UEFUIScaleSetting>(Fixture.Subsystem);
	Fixture.Subsystem->RegisterSetting(Setting);

	Setting->RefreshAndApply();
	TestEqual(TEXT("the default changes nothing"), GetDefault<UUserInterfaceSettings>()->ApplicationScale, ProjectScale);

	Setting->SetValue(1.25f);
	Setting->RefreshAndApply();
	Setting->SetValue(1.5f);
	Setting->RefreshAndApply();
	TestTrue(TEXT("the choice comes on top of the project's scale"),
		FMath::IsNearlyEqual(GetDefault<UUserInterfaceSettings>()->ApplicationScale, ProjectScale * 1.5f));

	// The editor shares it with the game that is played in it.
	Setting->OnUnregistered();
	TestEqual(TEXT("which is back when the game ends"), GetDefault<UUserInterfaceSettings>()->ApplicationScale, ProjectScale);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsLanguageTest, "UnrealExtendedFramework.ModularSettings.Language",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsLanguageTest::RunTest(const FString&)
{
	FEFSettingsFixture Fixture;
	UEFLanguageSetting* Setting = NewObject<UEFLanguageSetting>(Fixture.Subsystem);
	Fixture.Subsystem->RegisterSetting(Setting);

	TestEqual(TEXT("the system's language comes first"), Setting->Values[0], FString(TEXT("System")));
	TestEqual(TEXT("and is the default"), Setting->GetValueAsString(), Setting->GetDefaultValueAsString());
	TestEqual(TEXT("every option has a name"), Setting->DisplayNames.Num(), Setting->Values.Num());
	TestEqual(TEXT("without two languages there is nothing to choose"), Setting->IsSupportedOnThisMachine(), Setting->Values.Num() > 2);

	const FString Last = Setting->Values.Last();
	Setting->SetValueFromString(Last);
	Setting->RefreshNow();
	TestEqual(TEXT("a refresh keeps the choice"), Setting->GetValueAsString(), Last);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
