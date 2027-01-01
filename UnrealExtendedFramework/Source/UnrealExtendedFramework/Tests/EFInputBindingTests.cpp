// Copyright Moon Punch Games. All Rights Reserved.

#include "ModularSettings/Settings/InputBinding/EFInputBindingModel.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace EFInputBindingTests
{
    EFInputBinding::FRow Make(FName Name, EPlayerMappableKeySlot Slot, FKey Key, FName Hardware = TEXT("Keyboard"))
    {
        EFInputBinding::FRow Row;
        Row.Target.MappingName = Name;
        Row.Target.ProfileId = TEXT("PlayerA");
        Row.Target.Slot = Slot;
        Row.Target.HardwareDeviceId = Hardware;
        Row.Key = Key;
        return Row;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputBindingIdentityTest, "UnrealExtendedFramework.Input.BindingIdentity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFInputBindingIdentityTest::RunTest(const FString&)
{
    using namespace EFInputBindingTests;
    using ESlot = EPlayerMappableKeySlot;
    const auto Primary = Make(TEXT("Jump"), ESlot::First, EKeys::J);
    const auto Secondary = Make(TEXT("Jump"), ESlot::Second, FKey());
    const auto OtherHardware = Make(TEXT("Jump"), ESlot::Second, EKeys::Gamepad_FaceButton_Bottom, TEXT("Gamepad"));
    auto OtherProfile = Secondary;
    OtherProfile.Target.ProfileId = TEXT("PlayerB");
    OtherProfile.Key = EKeys::X;
    const TArray<EFInputBinding::FRow> Rows{Primary, Secondary, OtherHardware, OtherProfile};
    TestTrue(TEXT("Secondary group"), UEFLocalInputBindings::SlotForGroup(1) == ESlot::Second);
    TestTrue(TEXT("Bad group cannot change the primary"), UEFLocalInputBindings::SlotForGroup(7) == ESlot::Unspecified);
    TestEqual(TEXT("Unbound secondary is addressed directly"), EFInputBinding::Find(Rows, Secondary.Target), 1);
    auto Query = Secondary.Target;
    Query.HardwareDeviceId = NAME_None;
    TestEqual(TEXT("Device must disambiguate"), EFInputBinding::Find(Rows, Query), INDEX_NONE);
    Query.Slot = ESlot::Third;
    TestEqual(TEXT("Missing slot cannot fall back to the active key"), EFInputBinding::Find(Rows, Query), INDEX_NONE);
    const auto& Id = Secondary.Target;
    TestTrue(TEXT("Exact reset"), EFInputBinding::MatchesReset(Id, Id.ProfileId, Id.MappingName, Id.Slot, Id.HardwareDeviceId));
    TestFalse(TEXT("Slot reset retains other slot"), EFInputBinding::MatchesReset(Primary.Target, Id.ProfileId, Id.MappingName, Id.Slot, Id.HardwareDeviceId));
    TestFalse(TEXT("Device reset retains other devices"), EFInputBinding::MatchesReset(OtherHardware.Target, Id.ProfileId, Id.MappingName, Id.Slot, Id.HardwareDeviceId));
    TestTrue(TEXT("Row reset clears all slots"), EFInputBinding::MatchesReset(Primary.Target, Id.ProfileId, Id.MappingName, ESlot::Unspecified, NAME_None));
    TestFalse(TEXT("Profile reset retains other profiles"), EFInputBinding::MatchesReset(OtherProfile.Target, Id.ProfileId, NAME_None, ESlot::Unspecified, NAME_None));
    TestTrue(TEXT("Ignore another profile"), EFInputBinding::Conflicts(Rows, 1, EKeys::X).IsEmpty());
    TestTrue(TEXT("Ignore another device"), EFInputBinding::Conflicts(Rows, 1, OtherHardware.Key).IsEmpty());
    TestTrue(TEXT("Same action, different slot still conflicts"), EFInputBinding::Conflicts(Rows, 1, EKeys::J).Contains(0));
    TestFalse(TEXT("An existing slot cannot claim an occupied key"), EFInputBinding::CanAssignPlain(Rows, 1,
        Primary.Key, Id.ProfileId, Id.HardwareDeviceId));
    TestFalse(TEXT("An unscoped new slot cannot claim a device key"), EFInputBinding::CanAssignPlain(Rows, INDEX_NONE,
        OtherHardware.Key, Id.ProfileId, NAME_None));
    TestTrue(TEXT("A new slot can reuse a key on a separate device"), EFInputBinding::CanAssignPlain(Rows, INDEX_NONE,
        OtherHardware.Key, Id.ProfileId, Id.HardwareDeviceId));
    TestTrue(TEXT("A new slot ignores another profile"), EFInputBinding::CanAssignPlain(Rows, INDEX_NONE,
        OtherProfile.Key, Id.ProfileId, Id.HardwareDeviceId));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputBindingDraftTest, "UnrealExtendedFramework.Input.BindingDraft",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFInputBindingDraftTest::RunTest(const FString&)
{
    using namespace EFInputBindingTests;
    TArray<EFInputBinding::FRow> Original{ Make(TEXT("Use"), EPlayerMappableKeySlot::Second, EKeys::K) };
    Original[0].bChordAware = true;
    auto Draft = Original;
    const auto NoLocks = [](FKey) { return false; };
    TestTrue(TEXT("Opening a binding page is not a change"), EFInputBinding::Changes(Original, Draft).IsEmpty());
    Draft[0].Modifiers = 2;
    const auto Changes = EFInputBinding::Changes(Original, Draft);
    TestTrue(TEXT("Only the modifier changed"), Changes.Num() == 1 && Changes[0].Target == Original[0].Target &&
        !Changes[0].Original.bCtrl && Changes[0].Draft.bCtrl && Changes[0].Draft.Key == EKeys::K);
    TestTrue(TEXT("The chord can be applied"), EFInputBinding::CanCommit(Original, Draft, 0, NoLocks));
    TestFalse(TEXT("No platform account for the chord"), EFInputBinding::CanCommit(Original, Draft, INDEX_NONE, NoLocks));
    TestFalse(TEXT("A newly reserved key blocks Apply"), EFInputBinding::CanCommit(Original, Draft, 0,
        [](FKey Key) { return Key == EKeys::K; }));
    Draft[0].Target.ProfileId = TEXT("PlayerB");
    TestFalse(TEXT("Profile identity is checked even at the same index"), EFInputBinding::CanCommit(Original, Draft, 0, NoLocks));
    Draft = Original;
    Draft[0].Key = FKey();
    const auto Cleared = EFInputBinding::Changes(Original, Draft);
    TestTrue(TEXT("Unbinding stays visible in a diff"), Cleared.Num() == 1 && !Cleared[0].Draft.Key.IsValid());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputBindingConflictTest, "UnrealExtendedFramework.Input.BindingConflicts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFInputBindingConflictTest::RunTest(const FString&)
{
    using namespace EFInputBindingTests;
    using ESlot = EPlayerMappableKeySlot;
    const TArray<EFInputBinding::FRow> Original{
        Make(TEXT("Jump"), ESlot::First, EKeys::SpaceBar), Make(TEXT("Jump"), ESlot::Second, EKeys::J),
        Make(TEXT("Use"), ESlot::First, EKeys::E), Make(TEXT("Use"), ESlot::Second, EKeys::K)};
    FEFInputRebindConflict Conflict;
    Conflict.Target = Original[1].Target;
    Conflict.Existing = Original[3].Target;
    Conflict.OriginalKey = EKeys::J;
    Conflict.RequestedKey = EKeys::K;
    auto Rows = Original;
    TestTrue(TEXT("Swap secondary slots"), EFInputBinding::Resolve(Rows, Conflict, true));
    TestTrue(TEXT("Both primary mappings survive"), Rows[0].Key == EKeys::SpaceBar && Rows[2].Key == EKeys::E);
    TestTrue(TEXT("Secondaries swapped"), Rows[1].Key == EKeys::K && Rows[3].Key == EKeys::J);
    TestFalse(TEXT("Stale decision refused"), EFInputBinding::Resolve(Rows, Conflict, false));
    for (int32 I = 0; I < Rows.Num(); ++I) Rows[I].DefaultKey = Original[I].Key;
    const auto& Target = Rows[1].Target;
    TestFalse(TEXT("Single slot reset cannot duplicate a swapped key"), EFInputBinding::CanAssignPlain(Rows, 1,
        Rows[1].DefaultKey, Target.ProfileId, Target.HardwareDeviceId));
    const auto NoLocks = [](FKey) { return false; };
    TestFalse(TEXT("Whole row reset also respects the other row"), EFInputBinding::CanResetBindings(Rows, Target.MappingName, NoLocks));
    TestTrue(TEXT("Resetting the whole profile releases both swapped keys"), EFInputBinding::CanResetBindings(Rows, NAME_None, NoLocks));
    TestTrue(TEXT("Rejected resets preserve both swapped keys"), Rows[1].Key == EKeys::K && Rows[3].Key == EKeys::J);
    Rows[3].Key = EKeys::X;
    Rows[0].Key = Rows[1].DefaultKey;
    Rows[1].Key = Rows[0].DefaultKey;
    TestTrue(TEXT("Slots being reset together can trade keys"), EFInputBinding::CanResetBindings(Rows, Target.MappingName, NoLocks));

    auto Locked = Original;
    for (auto& Row : Locked) Row.DefaultKey = Row.Key;
    Locked[1].Key = EKeys::X;
    const auto BeforeReset = Locked;
    for (FName Scope : {Locked[1].Target.MappingName, FName()})
    {
        TestFalse(TEXT("Reset cannot release a locked key"), EFInputBinding::CanResetBindings(Locked, Scope,
            [](FKey Key) { return Key == EKeys::X; }));
        TestFalse(TEXT("Reset cannot restore a locked default"), EFInputBinding::CanResetBindings(Locked, Scope,
            [](FKey Key) { return Key == EKeys::J; }));
        TestTrue(TEXT("Already-default locked slot can stay in place"), EFInputBinding::CanResetBindings(Locked, Scope,
            [](FKey Key) { return Key == EKeys::SpaceBar; }));
    }
    TestTrue(TEXT("Checking a reset never mutates the live profile"), EFInputBinding::SameSnapshot(Locked, BeforeReset));
    Locked[3].Modifiers = 2;
    const auto LockK = [](FKey Key) { return Key == EKeys::K; };
    TestFalse(TEXT("A profile cannot strip modifiers from a locked key"), EFInputBinding::CanResetBindings(Locked, NAME_None, LockK));
    TestTrue(TEXT("An unrelated locked chord does not block a row reset"),
        EFInputBinding::CanResetBindings(Locked, Locked[1].Target.MappingName, LockK));

    Rows = Original;
    Rows[3].Target.HardwareDeviceId = NAME_None;
    Conflict.Existing = Rows[3].Target;
    Rows.Add(Make(TEXT("Other"), ESlot::First, EKeys::J, TEXT("SecondDevice")));
    const auto BeforeSwap = Rows;
    TestFalse(TEXT("Wildcard destination would collide with second device"), EFInputBinding::Resolve(Rows, Conflict, true));
    TestTrue(TEXT("Rejected swap leaves both rows untouched"), EFInputBinding::SameSnapshot(Rows, BeforeSwap));
    Rows = Original;
    TestFalse(TEXT("A replacement device cannot inherit a pending override"), EFInputBinding::Resolve(Rows, Conflict, false));
    Conflict.Existing = Rows[3].Target;

    TestTrue(TEXT("Override"), EFInputBinding::Resolve(Rows, Conflict, false));
    TestTrue(TEXT("Conflicting row explicitly unbound"), Rows[1].Key == EKeys::K && !Rows[3].Key.IsValid());
    auto Live = Original;
    int32 Calls = 0;
    TestFalse(TEXT("Failed second write"), EFInputBinding::Write(Original, Rows, [&](const auto& Row)
    {
        if (++Calls == 2) return false;
        Live[EFInputBinding::Find(Live, Row.Target)].Key = Row.Key;
        return true;
    }));
    TestTrue(TEXT("Partial write restored"), Calls == 3 && Live[1].Key == EKeys::J && Live[3].Key == EKeys::K);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFInputBindingChordTest, "UnrealExtendedFramework.Input.BindingChords",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFInputBindingChordTest::RunTest(const FString&)
{
    using namespace EFInputBindingTests;
    using ESlot = EPlayerMappableKeySlot;
    auto Plain = Make(TEXT("Use"), ESlot::First, EKeys::K);
    auto Shifted = Make(TEXT("Jump"), ESlot::Second, EKeys::K);
    Plain.bChordAware = Shifted.bChordAware = true;
    Shifted.Modifiers = 1;
    const TArray<EFInputBinding::FRow> Before{Plain, Shifted};
    auto Draft = Before;
    for (uint8 Mask = 0; Mask < 16; ++Mask)
    {
        auto Test = Plain;
        Test.Modifiers = Mask;
        TestTrue(TEXT("Modifier flags survive capture"), EFInputBinding::Mask(EFInputBinding::Chord(Test)) == Mask);
    }
    TestTrue(TEXT("Distinct chords can share a base key"), EFInputBinding::Conflicts(Draft, 0, EKeys::K).IsEmpty());
    TestTrue(TEXT("Same chord conflicts"), EFInputBinding::Conflicts(Draft, 0, EKeys::K, 1).Contains(1));
    TestFalse(TEXT("Plain write cannot turn Shift+K into an occupied K"), EFInputBinding::CanAssignPlain(Draft, 1,
        EKeys::K, Shifted.Target.ProfileId, Shifted.Target.HardwareDeviceId));
    TestTrue(TEXT("Rewriting the same plain K keeps the distinct chord"), EFInputBinding::CanAssignPlain(Draft, 0,
        EKeys::K, Plain.Target.ProfileId, Plain.Target.HardwareDeviceId));
    auto Ungated = Make(TEXT("Menu"), ESlot::First, EKeys::J);
    auto SwapRows = Before;
    SwapRows.Add(Ungated);
    FEFInputRebindConflict Swap;
    Swap.Target = Plain.Target;
    Swap.Existing = Ungated.Target;
    Swap.OriginalKey = Plain.Key;
    Swap.RequestedKey = Ungated.Key;
    TestFalse(TEXT("Moving K to an ungated row would also consume Shift+K"), EFInputBinding::Resolve(SwapRows, Swap, true));
    SwapRows[2].bChordAware = true;
    TestTrue(TEXT("A gated destination allows the swap"), EFInputBinding::Resolve(SwapRows, Swap, true));
    Draft[0].bChordAware = false;
    TestTrue(TEXT("Ungated mapping cannot share a base key"), EFInputBinding::Conflicts(Draft, 0, EKeys::K).Contains(1));
    Draft = Before;
    Draft.Add(Make(TEXT("Interact"), ESlot::First, EKeys::J));
    FEFInputRebindConflict Conflict;
    Conflict.Target = Plain.Target;
    Conflict.Existing = Draft.Last().Target;
    Conflict.OriginalKey = EKeys::K;
    Conflict.RequestedKey = EKeys::J;
    const auto BeforeSwap = Draft;
    TestFalse(TEXT("Ungated destination would consume Shift+K too"), EFInputBinding::Resolve(Draft, Conflict, true));
    TestTrue(TEXT("Failed chord swap is atomic"), EFInputBinding::SameSnapshot(Draft, BeforeSwap));
    Draft.Last().bChordAware = true;
    TestTrue(TEXT("Gated destination preserves Shift+K"), EFInputBinding::Resolve(Draft, Conflict, true));

    FInputChord Sprint;
    TestTrue(TEXT("A readable or absent sidecar belongs to the active user"), EFInputBinding::CanUseChords(1, 1, false));
    TestFalse(TEXT("Unreadable is not an empty chord library"), EFInputBinding::CanUseChords(1, 1, true));
    TestFalse(TEXT("A previous player's chords cannot be used"), EFInputBinding::CanUseChords(2, 1, false));
    TestFalse(TEXT("An unknown player cannot claim a binding"), EFInputBinding::CanUseChords(INDEX_NONE, INDEX_NONE, false));
    TestTrue(TEXT("Every supported modifier can be combined"), EFInputBinding::IsStoredChordValid(Plain.Target, EKeys::K, 15));
    TestFalse(TEXT("Plain bindings do not use sidecar records"), EFInputBinding::IsStoredChordValid(Plain.Target, EKeys::K, 0));
    TestFalse(TEXT("Unknown modifier bits cannot silently turn into plain K"), EFInputBinding::IsStoredChordValid(Plain.Target, EKeys::K, 16));
    TestFalse(TEXT("A missing target cannot silently turn into plain K"), EFInputBinding::IsStoredChordValid({}, EKeys::K, 2));
    TestFalse(TEXT("An unresolved binding cannot pass as plain input"), EFInputBinding::MatchesHeldModifiers(Sprint, 0));
    TestTrue(TEXT("Plain K still responds when resolved"), EFInputBinding::MatchesHeldModifiers(EFInputBinding::Chord(Plain), 0));
    for (const FKey& Shift : {EKeys::LeftShift, EKeys::RightShift})
    {
        Sprint.Key = Shift;
        TestTrue(TEXT("Standalone Shift is its own primary"), EFInputBinding::MatchesHeldModifiers(Sprint, 1));
        TestFalse(TEXT("Extra Ctrl still blocks standalone Shift"), EFInputBinding::MatchesHeldModifiers(Sprint, 3));
    }
    Sprint.Key = EKeys::K;
    Sprint.bCtrl = true;
    TestTrue(TEXT("Ctrl+K remains distinct"), EFInputBinding::MatchesHeldModifiers(Sprint, 2));
    TestFalse(TEXT("Plain K cannot satisfy Ctrl+K"), EFInputBinding::MatchesHeldModifiers(Sprint, 0));
    TestFalse(TEXT("Ctrl+Shift+K cannot satisfy Ctrl+K"), EFInputBinding::MatchesHeldModifiers(Sprint, 3));
    Draft = Before;
    Draft[0].Modifiers = 2;
    TestFalse(TEXT("Staged edit differs from runtime"), EFInputBinding::SameSnapshot(Before, Draft));
    TestTrue(TEXT("Discard preserves the original"), Before[0].Modifiers == 0);
    Draft = Before;
    Draft[1].Key = EKeys::X;
    TestFalse(TEXT("External rebinding invalidates snapshot"), EFInputBinding::SameSnapshot(Before, Draft));
    Draft = Before;
    Draft[1].Target.ProfileId = TEXT("PlayerB");
    TestFalse(TEXT("Profile edits do not cross users"), EFInputBinding::SameSnapshot(Before, Draft));
    return true;
}
#endif
