// Copyright Moon Punch Games. All Rights Reserved.

#include "EFLocalInputBindings.h"

#include "EFInputBindingModel.h"
#include "EFInputBindingSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedActionKeyMapping.h"

namespace EFInputBinding
{
    static TArray<FRow> Read(UEnhancedInputUserSettings* User, const FString& ProfileId)
    {
        TArray<FRow> Rows;
        if (!User) return Rows;
        const FString Profile = ProfileId.IsEmpty() ? User->GetActiveKeyProfileId() : ProfileId;
        const auto* Keys = User->GetKeyProfileWithId(Profile);
        if (!Keys) return Rows;
        for (const auto& Pair : Keys->GetPlayerMappingRows())
        {
            for (const auto& Mapping : Pair.Value.Mappings)
            {
                // Unbound slots still participate in the row and can receive a new binding.
                auto& Row = Rows.AddDefaulted_GetRef();
                Row.Target.MappingName = Pair.Key;
                Row.Target.ProfileId = Profile;
                Row.Target.Slot = Mapping.GetSlot();
                Row.Target.HardwareDeviceId = DeviceId(Mapping);
                Row.Key = Mapping.GetCurrentKey();
                Row.Action = const_cast<UInputAction*>(Mapping.GetAssociatedInputAction());
            }
        }
        return Rows;
    }

    static bool Commit(UEFLocalInputBindings& Owner, UEnhancedInputUserSettings* User, const TArray<FRow>& Before,
        const TArray<FRow>& After, bool bSave)
    {
        auto* Input = Owner.GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
        if (!Input || !User || Input->GetUserSettings() != User) return false;
        auto Store = [User](const FRow& Row)
        {
            FMapPlayerKeyArgs Args;
            Args.MappingName = Row.Target.MappingName;
            Args.Slot = Row.Target.Slot;
            Args.ProfileIdString = Row.Target.ProfileId;
            Args.HardwareDeviceId = Row.Target.HardwareDeviceId;
            Args.bCreateMatchingSlotIfNeeded = false;
            Args.bDeferOnSettingsChangedBroadcast = true;
            Args.NewKey = Row.Key;
            FGameplayTagContainer Failure;
            if (Row.Key.IsValid()) User->MapPlayerKey(Args, Failure);
            else User->UnMapPlayerKey(Args, Failure);
            return Failure.IsEmpty();
        };
        if (!Write(Before, After, Store)) return false;
        User->ApplySettings();
        FModifyContextOptions Options;
        Options.bForceImmediately = true;
        Options.bIgnoreAllPressedKeysUntilRelease = true;
        Input->RequestRebuildControlMappings(Options, EInputMappingRebuildType::RebuildWithFlush);
        if (bSave) User->SaveSettings();
        Owner.NotifyBindingsChanged();
        if (auto* Game = Owner.GetLocalPlayer()->GetGameInstance(); Game && Game->GetFirstGamePlayer() == Owner.GetLocalPlayer())
        {
            if (auto* Facade = Game->GetSubsystem<UEFInputBindingSubsystem>()) Facade->OnInputBindingsChanged.Broadcast();
        }
        return true;
    }
}

UEnhancedInputUserSettings* UEFLocalInputBindings::Settings() const
{
    auto* Input = GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    return Input ? Input->GetUserSettings() : nullptr;
}

FString UEFLocalInputBindings::GetActiveKeyProfileId() const
{
    auto* User = Settings();
    return User ? User->GetActiveKeyProfileId() : FString();
}

bool UEFLocalInputBindings::ResolveTarget(UInputAction* Action, UInputMappingContext* Context, FEFInputBindingTarget& Target) const
{
    if (!Action || Target.Slot == EPlayerMappableKeySlot::Unspecified) return false;
    FEFInputBindingTarget Query = Target;
    if (Context)
    {
        FName Name;
        for (const auto& Mapping : Context->GetMappings())
        {
            if (Mapping.Action != Action || !Mapping.IsPlayerMappable()) continue;
            const FName Candidate = Mapping.GetMappingName();
            if (!Query.MappingName.IsNone() && Query.MappingName != Candidate) continue;
            if (!Name.IsNone() && Name != Candidate) return false;
            Name = Candidate;
        }
        if (Name.IsNone()) return false;
        Query.MappingName = Name;
    }
    const auto Rows = EFInputBinding::Read(Settings(), Query.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Query, Action);
    if (Index == INDEX_NONE) return false;
    Target = Rows[Index].Target;
    return true;
}

FKey UEFLocalInputBindings::GetBinding(const FEFInputBindingTarget& Target) const
{
    if (Target.MappingName.IsNone()) return {};
    const auto Rows = EFInputBinding::Read(Settings(), Target.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Target);
    return Index != INDEX_NONE ? Rows[Index].Key : FKey();
}

bool UEFLocalInputBindings::SetBinding(const FEFInputBindingTarget& Target, FKey Key, bool bSaveImmediately)
{
    if (bWriting || Target.MappingName.IsNone()) return false;
    auto* User = Settings();
    const auto Rows = EFInputBinding::Read(User, Target.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Target);
    if (Index == INDEX_NONE) return false;
    if (Rows[Index].Key == Key) return true;
    if (Key.IsValid() && !EFInputBinding::Conflicts(Rows, Index, Key).IsEmpty()) return false;
    TGuardValue<bool> Guard(bWriting, true);
    auto Updated = Rows;
    Updated[Index].Key = Key;
    return EFInputBinding::Commit(*this, User, Rows, Updated, bSaveImmediately);
}

bool UEFLocalInputBindings::PrepareConflict(const FEFInputBindingTarget& Target, FKey Key, FEFInputRebindConflict& Conflict)
{
    Conflict = {};
    Pending = {};
    if (Target.MappingName.IsNone() || !Key.IsValid()) return false;
    const auto Rows = EFInputBinding::Read(Settings(), Target.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Target);
    if (Index == INDEX_NONE) return false;
    const auto Matches = EFInputBinding::Conflicts(Rows, Index, Key);
    if (Matches.Num() != 1) return false;
    const auto& Other = Rows[Matches[0]];
    Pending.Id = FGuid::NewGuid();
    Pending.Target = Rows[Index].Target;
    Pending.OriginalKey = Rows[Index].Key;
    Pending.TargetAction = Rows[Index].Action;
    Pending.Existing = Other.Target;
    Pending.RequestedKey = Key;
    Pending.ExistingAction = Other.Action;
    Conflict = Pending;
    return true;
}

bool UEFLocalInputBindings::ResolveConflict(const FEFInputRebindConflict& Conflict, bool bSwap, bool bSaveImmediately)
{
    if (bWriting || !Conflict.Id.IsValid() || Conflict.Id != Pending.Id) return false;
    const auto Expected = Pending;
    Pending = {};
    auto* User = Settings();
    const auto Rows = EFInputBinding::Read(User, Expected.Target.ProfileId);
    auto Updated = Rows;
    if (!EFInputBinding::Resolve(Updated, Expected, bSwap)) return false;
    TGuardValue<bool> Guard(bWriting, true);
    return EFInputBinding::Commit(*this, User, Rows, Updated, bSaveImmediately);
}

void UEFLocalInputBindings::CancelConflict(const FEFInputRebindConflict& Conflict)
{
    if (Conflict.Id == Pending.Id) Pending = {};
}

void UEFLocalInputBindings::NotifyBindingsChanged()
{
    Pending = {};
    OnBindingsChanged.Broadcast();
}

EPlayerMappableKeySlot UEFLocalInputBindings::SlotForGroup(int32 Group)
{
    if (Group < 0 || Group > 6) return EPlayerMappableKeySlot::Unspecified;
    return static_cast<EPlayerMappableKeySlot>(static_cast<uint8>(EPlayerMappableKeySlot::First) + Group);
}
