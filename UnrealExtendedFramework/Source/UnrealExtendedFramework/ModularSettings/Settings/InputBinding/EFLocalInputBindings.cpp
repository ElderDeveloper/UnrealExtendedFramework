// Copyright Moon Punch Games. All Rights Reserved.

#include "EFLocalInputBindings.h"

#include "EFInputBindingModel.h"
#include "EFInputBindingSubsystem.h"
#include "EFInputTriggerBindingChord.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedActionKeyMapping.h"
#include "UnrealExtendedFramework.h"

namespace EFInputBinding
{
    static bool SupportsChord(const TArray<TWeakObjectPtr<UInputMappingContext>>& Contexts, const FRow& Row, FKey DefaultKey)
    {
        for (const auto& Weak : Contexts)
        {
            const auto* Context = Weak.Get();
            if (!Context) continue;
            for (const auto& Mapping : Context->GetMappings())
            {
                if (Mapping.Action != Row.Action || Mapping.Key != DefaultKey || Mapping.GetMappingName() != Row.Target.MappingName) continue;
                for (const auto& Trigger : Mapping.Triggers)
                {
                    if (const auto* Gate = Cast<UEFInputTriggerBindingChord>(Trigger.Get()))
                    {
                        const auto& Id = Gate->Target;
                        if (Id.MappingName == Row.Target.MappingName && Id.Slot == Row.Target.Slot &&
                            Id.HardwareDeviceId == Row.Target.HardwareDeviceId && Id.ProfileId.IsEmpty()) return true;
                    }
                }
            }
        }
        return false;
    }
}

struct FEFLocalBindingState
{
    using FRow = EFInputBinding::FRow;
    TArray<TWeakObjectPtr<UInputMappingContext>> Contexts;
    TArray<FEFStoredInputChord> Chords;
    TArray<FRow> Original, Draft;
    FString EditingProfile;
    int32 UserId = INDEX_NONE;
    bool bChordsDirty = false;
    bool bChordLoadFailed = false;
    bool bSaveFailed = false;

    FString Slot() const { return FString::Printf(TEXT("EFInputChords_%d"), UserId); }

    bool LoadPlayer(const ULocalPlayer* Player, bool bRetryFailed = false)
    {
        const auto Id = Player->GetPlatformUserId();
        const int32 Next = Id.IsValid() ? Id.GetInternalId() : INDEX_NONE;
        if (Next == UserId && !(bRetryFailed && bChordLoadFailed)) return !bChordLoadFailed;
        Discard();
        Chords.Reset();
        bChordsDirty = false;
        bChordLoadFailed = false;
        bSaveFailed = false;
        UserId = Next;
        if (UserId == INDEX_NONE || !UGameplayStatics::DoesSaveGameExist(Slot(), UserId)) return true;
        const auto* Save = Cast<UEFInputChordSave>(UGameplayStatics::LoadGameFromSlot(Slot(), UserId));
        if (!Save || Save->Entries.ContainsByPredicate([](const auto& Entry)
        {
            return !EFInputBinding::IsStoredChordValid(Entry.Target, Entry.Key, Entry.Modifiers);
        }))
        {
            // An unreadable file is not an empty library. Retry on controller change, never on every UI read.
            bChordLoadFailed = true;
            UE_LOG(LogExtendedFramework, Warning, TEXT("Could not read %s. Binding edits disabled to preserve the existing chords."), *Slot());
            return false;
        }
        Chords = Save->Entries;
        return true;
    }

    bool Save()
    {
        if (bChordLoadFailed) return false;
        if (!bChordsDirty) return true;
        if (UserId == INDEX_NONE) return false;
        auto* Data = NewObject<UEFInputChordSave>();
        Data->Entries = Chords;
        if (!UGameplayStatics::SaveGameToSlot(Data, Slot(), UserId)) return false;
        bChordsDirty = false;
        return true;
    }

    // Enhanced Input does not know about modifiers kept in the per-player sidecar.
    void ClearChords(const FMapPlayerKeyArgs& Args)
    {
        bChordsDirty |= Chords.RemoveAll([&Args](const FEFStoredInputChord& Entry)
        {
            return EFInputBinding::MatchesReset(Entry.Target, Args.ProfileIdString, Args.MappingName, Args.Slot, Args.HardwareDeviceId);
        }) > 0;
    }

    void Discard()
    {
        Original.Reset();
        Draft.Reset();
        EditingProfile.Reset();
    }

    uint8 Modifiers(const FEFInputBindingTarget& Target, const FKey& Key) const
    {
        for (const auto& Entry : Chords)
            if (Entry.Target == Target && Entry.Key == Key) return Entry.Modifiers;
        return 0;
    }

    TArray<FRow> Read(UEnhancedInputUserSettings* User, const FString& ProfileId, bool bLive = false) const
    {
        TArray<FRow> Rows;
        if (!User) return Rows;
        const FString Profile = ProfileId.IsEmpty() ? User->GetActiveKeyProfileId() : ProfileId;
        if (!bLive && !EditingProfile.IsEmpty())
        {
            if (EditingProfile == Profile && Profile == User->GetActiveKeyProfileId()) return Draft;
            return Rows;
        }
        const auto* Keys = User->GetKeyProfileWithId(Profile);
        if (!Keys) return Rows;
        for (const auto& Pair : Keys->GetPlayerMappingRows())
        {
            for (const auto& Mapping : Pair.Value.Mappings)
            {
                auto& Row = Rows.AddDefaulted_GetRef();
                Row.Target.MappingName = Pair.Key;
                Row.Target.ProfileId = Profile;
                Row.Target.Slot = Mapping.GetSlot();
                Row.Target.HardwareDeviceId = EFInputBinding::DeviceId(Mapping);
                Row.Key = Mapping.GetCurrentKey();
                Row.DefaultKey = Mapping.GetDefaultKey();
                Row.Action = const_cast<UInputAction*>(Mapping.GetAssociatedInputAction());
                Row.bChordAware = EFInputBinding::SupportsChord(Contexts, Row, Row.DefaultKey);
                Row.Modifiers = Modifiers(Row.Target, Row.Key);
            }
        }
        return Rows;
    }

    bool Commit(UEFLocalInputBindings& Owner, UEnhancedInputUserSettings* User, const TArray<FRow>& Before,
        const TArray<FRow>& After, bool bSave, bool bApply = false)
    {
        if (!User || !EFInputBinding::CanCommit(Before, After, UserId,
            [&Owner](FKey Key) { return Owner.IsReservedKey(Key); })) return false;
        if (!bApply && !EditingProfile.IsEmpty())
        {
            Draft = After;
            Owner.Pending = {};
            ++Owner.BindingRevision;
            return true;
        }
        auto Store = [User](const FRow& Row)
        {
            FMapPlayerKeyArgs Args;
            Args.MappingName = Row.Target.MappingName;
            Args.Slot = Row.Target.Slot;
            Args.ProfileIdString = Row.Target.ProfileId;
            Args.HardwareDeviceId = Row.Target.HardwareDeviceId;
            Args.bCreateMatchingSlotIfNeeded = false;
            Args.bDeferOnSettingsChangedBroadcast = true;
            // An invalid key leaves the row without one. UnMapPlayerKey would put its default key back, which after an
            // override is usually the very key that was just taken from it.
            Args.NewKey = Row.Key;
            FGameplayTagContainer Failure;
            User->MapPlayerKey(Args, Failure);
            return Failure.IsEmpty();
        };
        if (!EFInputBinding::Write(Before, After, Store)) return false;
        for (int32 I = 0; I < After.Num(); ++I)
        {
            const auto& Row = After[I];
            if (Before[I].Key == Row.Key && Before[I].Modifiers == Row.Modifiers) continue;
            const int32 Removed = Chords.RemoveAll([&](const auto& Entry) { return Row.Target == Entry.Target; });
            bChordsDirty |= Removed > 0 || Row.Modifiers != 0;
            if (Row.Modifiers)
            {
                auto& Entry = Chords.AddDefaulted_GetRef();
                Entry.Target = Row.Target;
                Entry.Key = Row.Key;
                Entry.Modifiers = Row.Modifiers;
            }
        }
        if (bApply) Discard();
        return Owner.FinishChanges(bSave);
    }
};

void UEFLocalInputBindings::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    State = MakeShared<FEFLocalBindingState>();
    State->LoadPlayer(GetLocalPlayer());
}

void UEFLocalInputBindings::PlayerControllerChanged(APlayerController* NewPlayerController)
{
    Super::PlayerControllerChanged(NewPlayerController);
    Pending = {};
    ++BindingRevision;
    if (State) State->LoadPlayer(GetLocalPlayer(), true);
}

void UEFLocalInputBindings::Deinitialize()
{
    Pending = {};
    OnBindingsChanged.Clear();
    State.Reset();
    Super::Deinitialize();
}

bool UEFLocalInputBindings::FinishChanges(bool bSave)
{
    auto* Input = GetLocalPlayer()->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    auto* User = Input ? Input->GetUserSettings() : nullptr;
    if (!User) return false;
    User->ApplySettings();
    FModifyContextOptions Options;
    Options.bForceImmediately = true;
    Options.bIgnoreAllPressedKeysUntilRelease = true;
    Input->RequestRebuildControlMappings(Options, EInputMappingRebuildType::RebuildWithFlush);
    const bool bSaved = !bSave || SaveBindings();
    NotifyBindingsChanged();
    if (auto* Game = GetLocalPlayer()->GetGameInstance(); Game && Game->GetFirstGamePlayer() == GetLocalPlayer())
    {
        if (auto* Facade = Game->GetSubsystem<UEFInputBindingSubsystem>()) Facade->OnInputBindingsChanged.Broadcast();
    }
    return bSaved;
}

bool UEFLocalInputBindings::SaveBindings()
{
    return SaveBindingData(false);
}

bool UEFLocalInputBindings::SaveBindingData(bool bAsync)
{
    auto* User = Settings();
    // Do not persist new base keys if their required modifiers could not be written.
    if (!User || IsEditingBindings()) return false;
    State->bSaveFailed = !State->Save();
    if (State->bSaveFailed) return false;
    if (bAsync) User->AsyncSaveSettings();
    else User->SaveSettings();
    return true;
}

// The first-player facade also accepts raw engine args, including slot creation. Reconcile its
// changes here so a reset cannot resurrect an old chord when the default key happens to match.
bool UEFLocalInputBindings::ApplyPlainKey(FMapPlayerKeyArgs Args, FGameplayTagContainer& FailureReason,
    bool bRemove, bool bSave)
{
    auto* User = Settings();
    if (!User || bWriting || IsEditingBindings() || Args.MappingName.IsNone() ||
        Args.Slot == EPlayerMappableKeySlot::Unspecified || (!bRemove && (!Args.NewKey.IsValid() || IsReservedKey(Args.NewKey)))) return false;
    if (Args.ProfileIdString.IsEmpty()) Args.ProfileIdString = User->GetActiveKeyProfileId();
    const auto Rows = State->Read(User, Args.ProfileIdString);
    int32 Index = INDEX_NONE;
    for (int32 I = 0; I < Rows.Num(); ++I)
    {
        if (!EFInputBinding::MatchesReset(Rows[I].Target, Args.ProfileIdString, Args.MappingName, Args.Slot, Args.HardwareDeviceId)) continue;
        if (Index != INDEX_NONE || IsReservedKey(Rows[I].Key)) return false;
        Index = I;
    }
    if (Index == INDEX_NONE && (bRemove || !Args.bCreateMatchingSlotIfNeeded)) return false;
    if (Index != INDEX_NONE) Args.HardwareDeviceId = Rows[Index].Target.HardwareDeviceId;
    if (!bRemove && !EFInputBinding::CanAssignPlain(Rows, Index, Args.NewKey, Args.ProfileIdString, Args.HardwareDeviceId)) return false;
    TGuardValue<bool> Guard(bWriting, true);
    if (bRemove) User->UnMapPlayerKey(Args, FailureReason);
    else User->MapPlayerKey(Args, FailureReason);
    if (!State || !FailureReason.IsEmpty()) return false;
    State->ClearChords(Args);
    return FinishChanges(bSave);
}

bool UEFLocalInputBindings::ResetBindings(FMapPlayerKeyArgs Args, FGameplayTagContainer& FailureReason, bool bSave)
{
    auto* User = Settings();
    if (!User || bWriting || IsEditingBindings()) return false;
    if (Args.ProfileIdString.IsEmpty()) Args.ProfileIdString = User->GetActiveKeyProfileId();
    if (!Args.MappingName.IsNone() && Args.Slot != EPlayerMappableKeySlot::Unspecified)
    {
        // ResetAllPlayerKeysInRow would also reset sibling slots. Restore only the requested one.
        const auto* Profile = User->GetKeyProfileWithId(Args.ProfileIdString);
        const auto* Row = Profile ? Profile->FindKeyMappingRow(Args.MappingName) : nullptr;
        if (!Row) return false;
        const FPlayerKeyMapping* Match = nullptr;
        for (const auto& Mapping : Row->Mappings)
        {
            if (Mapping.GetSlot() != Args.Slot) continue;
            if (Match) return false; // This facade has no device argument to disambiguate two matches.
            Match = &Mapping;
        }
        if (!Match) return false;
        Args.HardwareDeviceId = EFInputBinding::DeviceId(*Match);
        Args.NewKey = Match->GetDefaultKey();
        Args.bCreateMatchingSlotIfNeeded = false;
        return ApplyPlainKey(Args, FailureReason, !Args.NewKey.IsValid(), bSave);
    }
    if (!EFInputBinding::CanResetBindings(State->Read(User, Args.ProfileIdString), Args.MappingName,
        [this](FKey Key) { return IsReservedKey(Key); })) return false;
    TGuardValue<bool> Guard(bWriting, true);
    if (Args.MappingName.IsNone()) User->ResetKeyProfileIdToDefault(Args.ProfileIdString, FailureReason);
    else User->ResetAllPlayerKeysInRow(Args, FailureReason);
    if (!State || !FailureReason.IsEmpty()) return false;
    Args.Slot = EPlayerMappableKeySlot::Unspecified;
    State->ClearChords(Args);
    return FinishChanges(bSave);
}

TArray<FEFInputKeyProfileInfo> UEFLocalInputBindings::GetAvailableKeyProfiles() const
{
    TArray<FEFInputKeyProfileInfo> Profiles;
    const auto* User = Settings();
    if (!User) return Profiles;
    const auto Active = User->GetActiveKeyProfileId();
    for (const auto& Pair : User->GetAllAvailableKeyProfiles())
    {
        if (!Pair.Value) continue;
        auto& Info = Profiles.AddDefaulted_GetRef();
        Info.ProfileId = Pair.Key;
        Info.DisplayName = Pair.Value->GetProfileDisplayName();
        Info.bIsActive = Pair.Key == Active;
    }
    return Profiles;
}

bool UEFLocalInputBindings::CreateKeyProfile(const FString& ProfileId, const FText& DisplayName, bool bSetAsActive, bool bSaveImmediately)
{
    auto* User = Settings();
    if (bWriting || !User || ProfileId.IsEmpty() || IsEditingBindings() || User->GetKeyProfileWithId(ProfileId)) return false;
    TGuardValue<bool> Guard(bWriting, true);
    FPlayerMappableKeyProfileCreationArgs Args;
    if (const auto* Active = User->GetActiveKeyProfile()) Args.ProfileType = Active->GetClass();
    Args.ProfileStringIdentifier = ProfileId;
    Args.DisplayName = DisplayName;
    Args.UserId = GetLocalPlayer()->GetPlatformUserId();
    Args.bSetAsCurrentProfile = bSetAsActive;
    return User->CreateNewKeyProfile(Args) && FinishChanges(bSaveImmediately);
}

bool UEFLocalInputBindings::SetActiveKeyProfile(const FString& ProfileId, bool bSaveImmediately)
{
    auto* User = Settings();
    if (bWriting || !User || IsEditingBindings() || ProfileId.IsEmpty()) return false;
    TGuardValue<bool> Guard(bWriting, true);
    return User->SetActiveKeyProfile(ProfileId) && FinishChanges(bSaveImmediately);
}

bool UEFLocalInputBindings::BeginBindingEdit()
{
    auto* User = Settings();
    if (bWriting || !User || IsEditingBindings()) return false;
    const FString Profile = User->GetActiveKeyProfileId();
    if (Profile.IsEmpty()) return false;
    State->Original = State->Read(User, Profile);
    State->Draft = State->Original;
    State->EditingProfile = Profile;
    ++BindingEditId;
    ++BindingRevision;
    Pending = {};
    return true;
}

bool UEFLocalInputBindings::IsEditingBindings() const
{
    return State && !State->EditingProfile.IsEmpty();
}

void UEFLocalInputBindings::DiscardBindingEdit()
{
    if (bWriting || !State) return;
    State->Discard();
    Pending = {};
    ++BindingRevision;
}

bool UEFLocalInputBindings::ApplyBindingEdit(bool bSaveImmediately)
{
    const auto Result = ApplyBindingEditDetailed(bSaveImmediately);
    return Result == EEFBindingEditResult::Applied || Result == EEFBindingEditResult::SaveRequested;
}

bool UEFLocalInputBindings::HasBindingChanges() const
{
    return IsEditingBindings() && !EFInputBinding::SameSnapshot(State->Original, State->Draft);
}

TArray<FEFInputBindingChange> UEFLocalInputBindings::GetBindingChanges() const
{
    return IsEditingBindings() ? EFInputBinding::Changes(State->Original, State->Draft) : TArray<FEFInputBindingChange>();
}

bool UEFLocalInputBindings::HasBindingSaveFailure() const
{
    if (!State || !State->bSaveFailed) return false;
    const auto User = GetLocalPlayer()->GetPlatformUserId();
    return User.IsValid() && User.GetInternalId() == State->UserId;
}

EEFBindingEditResult UEFLocalInputBindings::ValidateBindingEdit() const
{
    if (bWriting || !IsEditingBindings()) return EEFBindingEditResult::Rejected;
    auto* User = Settings();
    if (!User || !IsEditingBindings() || State->EditingProfile != User->GetActiveKeyProfileId())
        return EEFBindingEditResult::ProfileChanged;
    if (Pending.Id.IsValid()) return EEFBindingEditResult::ConflictPending;
    const auto Live = State->Read(User, State->EditingProfile, true);
    if (!EFInputBinding::SameSnapshot(Live, State->Original)) return EEFBindingEditResult::ProfileChanged;
    return EFInputBinding::CanCommit(Live, State->Draft, State->UserId, [this](FKey Key) { return IsReservedKey(Key); })
        ? EEFBindingEditResult::Ready : EEFBindingEditResult::Rejected;
}

EEFBindingEditResult UEFLocalInputBindings::ApplyBindingEditDetailed(bool bSaveImmediately)
{
    const auto Check = ValidateBindingEdit();
    if (Check != EEFBindingEditResult::Ready) return Check;
    auto* User = Settings();
    if (!User || !IsEditingBindings()) return EEFBindingEditResult::ProfileChanged;
    TGuardValue<bool> Guard(bWriting, true);
    // A failed mapping keeps the edit open. Only after mapping succeeds can a chord write fail.
    const auto Current = State;
    if (!Current->Commit(*this, User, Current->Original, Current->Draft, bSaveImmediately, true))
        return Current->bSaveFailed && Current->EditingProfile.IsEmpty()
            ? EEFBindingEditResult::AppliedSaveFailed : EEFBindingEditResult::Rejected;
    return bSaveImmediately ? EEFBindingEditResult::SaveRequested : EEFBindingEditResult::Applied;
}

void UEFLocalInputBindings::SetReservedKeys(const TArray<FKey>& Keys)
{
    ReservedKeys.Reset();
    for (const FKey& Key : Keys) if (Key.IsValid()) ReservedKeys.Add(Key);
}

bool UEFLocalInputBindings::RegisterChordContext(UInputMappingContext* Context)
{
    auto* User = Settings();
    if (!User || !Context || bWriting || IsEditingBindings()) return false;
    if (!User->IsMappingContextRegistered(Context) && !User->RegisterInputMappingContext(Context)) return false;
    State->Contexts.AddUnique(Context);
    return true;
}

uint8 UEFLocalInputBindings::GetAppliedModifiers(const FEFInputBindingTarget& Target) const
{
    if (!State || State->Chords.IsEmpty()) return 0;
    return EFInputBinding::Mask(GetAppliedChord(Target));
}

FInputChord UEFLocalInputBindings::GetAppliedChord(const FEFInputBindingTarget& Target) const
{
    // Evaluated by the input trigger. Never touch disk or a different user's data here.
    auto* Player = GetLocalPlayer();
    if (!Player || !State) return {};
    const auto Id = Player->GetPlatformUserId();
    if (!EFInputBinding::CanUseChords(Id.IsValid() ? Id.GetInternalId() : INDEX_NONE, State->UserId, State->bChordLoadFailed)) return {};
    auto* Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    auto* User = Input ? Input->GetUserSettings() : nullptr;
    const auto* Profile = User ? User->GetActiveKeyProfile() : nullptr;
    const auto* Row = Profile ? Profile->FindKeyMappingRow(Target.MappingName) : nullptr;
    if (!Row || (!Target.ProfileId.IsEmpty() && Target.ProfileId != User->GetActiveKeyProfileId())) return {};
    const FPlayerKeyMapping* Match = nullptr;
    for (const auto& Mapping : Row->Mappings)
    {
        if (Mapping.GetSlot() != Target.Slot || EFInputBinding::DeviceId(Mapping) != Target.HardwareDeviceId) continue;
        if (Match) return {};
        Match = &Mapping;
    }
    if (!Match) return {};
    EFInputBinding::FRow Applied;
    Applied.Key = Match->GetCurrentKey();
    if (!State->Chords.IsEmpty())
    {
        Applied.Target = Target;
        Applied.Target.ProfileId = User->GetActiveKeyProfileId();
        Applied.Modifiers = State->Modifiers(Applied.Target, Applied.Key);
    }
    return EFInputBinding::Chord(Applied);
}

UEnhancedInputUserSettings* UEFLocalInputBindings::Settings() const
{
    if (!State || !State->LoadPlayer(GetLocalPlayer())) return nullptr;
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
    if (!State || !Action || Target.Slot == EPlayerMappableKeySlot::Unspecified) return false;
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
    const auto Rows = State->Read(Settings(), Query.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Query, Action);
    if (Index == INDEX_NONE) return false;
    Target = Rows[Index].Target;
    return true;
}

FKey UEFLocalInputBindings::GetBinding(const FEFInputBindingTarget& Target) const
{
    return GetBindingChord(Target).Key;
}

FInputChord UEFLocalInputBindings::GetBindingChord(const FEFInputBindingTarget& Target) const
{
    if (!State || Target.MappingName.IsNone()) return {};
    const auto Rows = State->Read(Settings(), Target.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Target);
    return Index != INDEX_NONE ? EFInputBinding::Chord(Rows[Index]) : FInputChord();
}

bool UEFLocalInputBindings::SetBinding(const FEFInputBindingTarget& Target, FKey Key, bool bSaveImmediately)
{
    FInputChord Plain;
    Plain.Key = Key;
    return SetBindingChord(Target, Plain, bSaveImmediately);
}

bool UEFLocalInputBindings::SetBindingChord(const FEFInputBindingTarget& Target, const FInputChord& Chord, bool bSaveImmediately)
{
    const FKey Key = Chord.Key;
    const uint8 Modifiers = EFInputBinding::Mask(Chord);
    if (bWriting || !State || Target.MappingName.IsNone() || IsReservedKey(Key) ||
        (Modifiers && (!Key.IsValid() || Key.IsGamepadKey() || Key.IsModifierKey()))) return false;
    auto* User = Settings();
    const auto Rows = State->Read(User, Target.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Target);
    if (Index == INDEX_NONE) return false;
    if (Rows[Index].Key == Key && Rows[Index].Modifiers == Modifiers) return true;
    if (Key.IsValid() && !EFInputBinding::Conflicts(Rows, Index, Key, Modifiers).IsEmpty()) return false;
    TGuardValue<bool> Guard(bWriting, true);
    auto Updated = Rows;
    Updated[Index].Key = Key;
    Updated[Index].Modifiers = Modifiers;
    return State->Commit(*this, User, Rows, Updated, bSaveImmediately);
}

bool UEFLocalInputBindings::PrepareConflict(const FEFInputBindingTarget& Target, FKey Key, FEFInputRebindConflict& Conflict)
{
    FInputChord Plain;
    Plain.Key = Key;
    return PrepareChordConflict(Target, Plain, Conflict);
}

bool UEFLocalInputBindings::PrepareChordConflict(const FEFInputBindingTarget& Target, const FInputChord& Chord, FEFInputRebindConflict& Conflict)
{
    const FKey Key = Chord.Key;
    Conflict = {};
    Pending = {};
    if (bWriting || !State || Target.MappingName.IsNone() || !Key.IsValid() || IsReservedKey(Key)) return false;
    const auto Rows = State->Read(Settings(), Target.ProfileId);
    const int32 Index = EFInputBinding::Find(Rows, Target);
    if (Index == INDEX_NONE) return false;
    const auto Matches = EFInputBinding::Conflicts(Rows, Index, Key, EFInputBinding::Mask(Chord));
    if (Matches.Num() != 1) return false;
    const auto& Other = Rows[Matches[0]];
    if (Other.Modifiers != EFInputBinding::Mask(Chord)) return false;
    PendingProfile = GetActiveKeyProfileId();
    PendingUserId = State->UserId;
    Pending.Id = FGuid::NewGuid();
    Pending.OriginalChord = EFInputBinding::Chord(Rows[Index]);
    Pending.RequestedChord = Chord;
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
    if (!User || PendingUserId != State->UserId || PendingProfile != User->GetActiveKeyProfileId()) return false;
    const auto Rows = State->Read(User, Expected.Target.ProfileId);
    auto Updated = Rows;
    if (!EFInputBinding::Resolve(Updated, Expected, bSwap)) return false;
    TGuardValue<bool> Guard(bWriting, true);
    return State->Commit(*this, User, Rows, Updated, bSaveImmediately);
}

void UEFLocalInputBindings::CancelConflict(const FEFInputRebindConflict& Conflict)
{
    if (Conflict.Id == Pending.Id) Pending = {};
}

void UEFLocalInputBindings::NotifyBindingsChanged()
{
    Pending = {};
    ++BindingRevision;
    OnBindingsChanged.Broadcast();
}

EPlayerMappableKeySlot UEFLocalInputBindings::SlotForGroup(int32 Group)
{
    if (Group < 0 || Group > 6) return EPlayerMappableKeySlot::Unspecified;
    return static_cast<EPlayerMappableKeySlot>(static_cast<uint8>(EPlayerMappableKeySlot::First) + Group);
}
