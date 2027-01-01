// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/EFSettingsSession.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EFSettingsTestAccess.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"

namespace EFSettingsSessionTest
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Amount, "Extended.Test.Settings.Session.Amount");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFSettingsSessionTest, "UnrealExtendedFramework.ModularSettings.Session",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFSettingsSessionTest::RunTest(const FString&)
{
	using EResult = EEFSettingsSessionResult;
	FEFSettingsFixture Fixture;
	auto* World = Fixture.Game.GetWorld();
	auto* Row = Fixture.Make<UEFModularSettingsFloat>(EFSettingsSessionTest::Amount);
	Row->Min = 0.f;
	Row->Max = Row->DefaultValue = 1.f;
	Fixture.Subsystem->RegisterSetting(Row);
	FEFSettingsTestAccess::LoadAndApply(*Fixture.Subsystem);
	auto* Session = NewObject<UEFSettingsSession>(NewObject<ULocalPlayer>(GEngine));

	FEFSettingsSessionOptions Local;
	FEFSettingsSessionOptions Personal;
	Personal.bLocal = false;
	TestFalse(TEXT("No scope selected"), Session->Begin(World, Personal));
	Personal.bBindings = true;
	Personal.bPlayer = true;
	TestFalse(TEXT("Player-only scopes do not collide in split screen"), Personal.SharesScope(Personal));
	TestTrue(TEXT("Two menus cannot own the same local settings"), Local.SharesScope(Local));
	Personal.bWorld = true;
	TestTrue(TEXT("World settings are also shared"), Personal.SharesScope(Personal));

	TestTrue(TEXT("Begin with clean rows"), Session->Begin(World, Local));
	TestFalse(TEXT("Opening does not stage changes"), Session->HasPendingChanges());
	TestFalse(TEXT("A second begin never replaces an open session"), Session->Begin(World, Local));
	TestTrue(TEXT("Stage a deferred value"), Row->RequestChange(TEXT("0.5")));
	const auto Pending = Session->GetPendingChanges();
	TestTrue(TEXT("The local draft carries its applied value and scope"), Session->HasPendingChanges() &&
		Pending.Settings.Num() == 1 && Pending.Settings[0].Source == EEFSettingsSource::Local &&
		Pending.Settings[0].Tag == Row->SettingTag && Row->AreValuesEqual(Pending.Settings[0].Applied, TEXT("1.0")) &&
		Row->AreValuesEqual(Pending.Settings[0].Draft, TEXT("0.5")) && Pending.Bindings.IsEmpty() && !Pending.bRenderPreview);

	Row->Min = .75f;
	TestTrue(TEXT("Revalidate before any work"), Session->ApplyChanges() == EResult::InvalidValue);
	TestTrue(TEXT("Rejected edits remain available for correction"), Session->IsSessionActive() &&
		Session->HasPendingChanges() && Fixture.ReadLocal(Row->SettingTag).IsEmpty());
	Row->Min = 0.f;
	TestTrue(TEXT("A corrected draft is valid"), Session->ValidateChanges() == EResult::Ready);
	TestTrue(TEXT("Apply closes the session"), Session->ApplyChanges() == EResult::Applied && !Session->IsSessionActive());
	TestTrue(TEXT("Applied only once"), Session->ApplyChanges() == EResult::Inactive && !Session->RetrySave());
	TestTrue(TEXT("Confirmed value reached the test slot"), Row->AreValuesEqual(Fixture.ReadLocal(Row->SettingTag), TEXT("0.5")));

	Row->RequestChange(TEXT("0.75"));
	TestFalse(TEXT("Does not adopt an unrelated draft"), Session->Begin(World, Local));
	Fixture.Subsystem->RevertPendingChanges();
	TestTrue(TEXT("Can reopen after a different menu closes"), Session->Begin(World, Local));
	Row->RequestChange(TEXT("0.25"));
	TestTrue(TEXT("Discard restores the confirmed value"), Session->DiscardChanges() && Row->Value == .5f && !Row->IsDirty());
	TestTrue(TEXT("Can open again"), Session->Begin(World, Local));
	Row->RequestChange(TEXT("0.25"));
	Session->OnWorldCleanup(World, true, true);
	TestFalse(TEXT("World cleanup releases the session and its draft"), Session->IsSessionActive() ||
		Session->CleanupHandle.IsValid() || Row->HasUnappliedChange());
	return true;
}
#endif
