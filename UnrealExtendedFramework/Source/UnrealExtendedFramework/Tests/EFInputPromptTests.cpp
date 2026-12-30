// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Input/EFInputPromptModel.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Misc/AutomationTest.h"
#include "Systems/Input/EFPlayerMappableKeySettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputPromptTest, "UnrealExtendedFramework.Input.Prompts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFInputPromptTest::RunTest(const FString&)
{
	using ESlot = EPlayerMappableKeySlot;
	using EDevice = EEFInputDeviceType;
	auto* Context = NewObject<UInputMappingContext>();
	auto* Use = NewObject<UInputAction>(Context);
	auto* Cancel = NewObject<UInputAction>(Context);
	Context->MapKey(Use, EKeys::K);
	Context->MapKey(Use, EKeys::Gamepad_FaceButton_Bottom);
	Context->MapKey(Cancel, EKeys::X);

	TArray<FEFInputPromptEntry> Entries;
	UEFPlayerMappableKeySettings::CollectInputPrompts(Context, nullptr, Entries);
	TestTrue(TEXT("Bulk prompts remain opt-in"), Entries.IsEmpty());
	EFInputPrompt::FActionFilter Filter{Use, EDevice::KeyboardMouse, {EKeys::K, EKeys::X, EKeys::Gamepad_FaceButton_Bottom}};
	EFInputPrompt::Collect(Context, nullptr, nullptr, Entries, &Filter);
	TestTrue(TEXT("Explicit action accepts ordinary runtime mappings on the active device"),
		Entries.Num() == 1 && Entries[0].Action == Use && Entries[0].Keys.Num() == 1 && Entries[0].Keys[0] == EKeys::K &&
		Entries[0].Bindings.Num() == 1 && Entries[0].Bindings[0].Chord.Key == EKeys::K &&
		Entries[0].Bindings[0].Target.Slot == ESlot::Unspecified);
	Filter.Device = EDevice::PlayStation;
	EFInputPrompt::Collect(Context, nullptr, nullptr, Entries, &Filter);
	TestTrue(TEXT("Generic pad bindings support a named pad family"), Entries.Num() == 1 &&
		Entries[0].Keys.Num() == 1 && Entries[0].Keys[0] == EKeys::Gamepad_FaceButton_Bottom);
	Filter.LiveKeys.Remove(EKeys::Gamepad_FaceButton_Bottom);
	EFInputPrompt::Collect(Context, nullptr, nullptr, Entries, &Filter);
	TestTrue(TEXT("Inactive keys stay hidden without a keyboard fallback"), Entries.IsEmpty());
	FEFInputPromptEntry Stale;
	Stale.Action = Use;
	Stale.Keys.Add(EKeys::K);
	TestFalse(TEXT("Missing owner cannot read another player's bindings"),
		UEFPlayerMappableKeySettings::GetActionInputPrompt(nullptr, Context, Use, Stale));
	TestTrue(TEXT("Failed lookup clears stale prompts"), !Stale.Action && Stale.Keys.IsEmpty());

	// The public engine profile API does not allow authoring arbitrary duplicate slots.
	struct FMapping
	{
		const UInputAction* Action;
		ESlot Slot;
		FName Device;
		FKey Key;
		const UInputAction* GetAssociatedInputAction() const { return Action; }
		ESlot GetSlot() const { return Slot; }
		FName GetHardwareDeviceId() const { return Device; }
		FKey GetDefaultKey() const { return EKeys::K; }
		FKey GetCurrentKey() const { return Key; }
	};
	TArray<FMapping> Rows{
		{Cancel, ESlot::First, TEXT("A"), EKeys::X},
		{Use, ESlot::First, TEXT("A"), EKeys::J},
		{Use, ESlot::Second, TEXT("A"), EKeys::H},
		{Use, ESlot::Second, TEXT("B"), EKeys::L}};
	FEFInputPromptBinding Binding;
	TestFalse(TEXT("Ambiguous default key never picks a random remap"),
		EFInputPrompt::ResolveRow(Rows, Use, EKeys::K, nullptr, Binding));
	FEFInputBindingTarget Gate;
	Gate.Slot = ESlot::Second;
	Gate.HardwareDeviceId = TEXT("A");
	TestTrue(TEXT("Gate selects its exact slot and hardware"),
		EFInputPrompt::ResolveRow(Rows, Use, EKeys::K, &Gate, Binding) && Binding.Chord.Key == EKeys::H &&
		Binding.Target.Slot == ESlot::Second && Binding.Target.HardwareDeviceId == Gate.HardwareDeviceId);
	Rows[2].Key = FKey();
	TestFalse(TEXT("Unbound slot stays hidden despite sibling bindings"),
		EFInputPrompt::ResolveRow(Rows, Use, EKeys::K, &Gate, Binding));
	Rows.SetNum(2);
	TestTrue(TEXT("Unrelated action cannot steal a prompt from a shared row"),
		EFInputPrompt::ResolveRow(Rows, Use, EKeys::K, nullptr, Binding) && Binding.Chord.Key == EKeys::J);
	return !HasAnyErrors();
}
#endif
