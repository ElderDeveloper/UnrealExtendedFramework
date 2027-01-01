// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EFLocalInputBindings.h"

namespace EFInputBinding
{
    struct FRow
    {
        FEFInputBindingTarget Target;
        FKey Key;
        UInputAction* Action = nullptr;
        uint8 Modifiers = 0;
        bool bChordAware = false;
        FKey DefaultKey;
    };

    inline uint8 Mask(const FInputChord& Chord)
    {
        return (Chord.bShift ? 1 : 0) | (Chord.bCtrl ? 2 : 0) | (Chord.bAlt ? 4 : 0) | (Chord.bCmd ? 8 : 0);
    }

    inline FInputChord Chord(const FRow& Row)
    {
        FInputChord Result;
        Result.Key = Row.Key;
        Result.bShift = (Row.Modifiers & 1) != 0;
        Result.bCtrl = (Row.Modifiers & 2) != 0;
        Result.bAlt = (Row.Modifiers & 4) != 0;
        Result.bCmd = (Row.Modifiers & 8) != 0;
        return Result;
    }

    /** A missing sidecar is a valid empty library. An unreadable or foreign one cannot authorize plain input. */
    inline bool CanUseChords(int32 ActiveUser, int32 LoadedUser, bool bLoadFailed)
    {
        return ActiveUser >= 0 && ActiveUser == LoadedUser && !bLoadFailed;
    }

    /** Plain bindings have no entry. Malformed records must never become plain keys. */
    inline bool IsStoredChordValid(const FEFInputBindingTarget& Target, const FKey& Key, uint8 Modifiers)
    {
        return !Target.ProfileId.IsEmpty() && !Target.MappingName.IsNone() && Target.Slot != EPlayerMappableKeySlot::Unspecified &&
            Key.IsValid() && Modifiers > 0 && Modifiers < 16;
    }

    /** An actuated modifier used as the primary key is not an extra chord requirement. */
    inline bool MatchesHeldModifiers(const FInputChord& Applied, uint8 Held)
    {
        const FKey& Key = Applied.Key;
        if (!Key.IsValid()) return false;
        const uint8 Primary = (Key == EKeys::LeftShift || Key == EKeys::RightShift) ? 1 :
            (Key == EKeys::LeftControl || Key == EKeys::RightControl) ? 2 :
            (Key == EKeys::LeftAlt || Key == EKeys::RightAlt) ? 4 :
            (Key == EKeys::LeftCommand || Key == EKeys::RightCommand) ? 8 : 0;
        return (Held & ~Primary) == Mask(Applied);
    }

    inline bool SameSnapshot(const TArray<FRow>& A, const TArray<FRow>& B)
    {
        if (A.Num() != B.Num()) return false;
        for (int32 I = 0; I < A.Num(); ++I)
        {
            if (!(A[I].Target == B[I].Target) || A[I].Key != B[I].Key || A[I].Modifiers != B[I].Modifiers ||
                A[I].Action != B[I].Action || A[I].bChordAware != B[I].bChordAware) return false;
        }
        return true;
    }

    inline TArray<FEFInputBindingChange> Changes(const TArray<FRow>& Original, const TArray<FRow>& Draft)
    {
        TArray<FEFInputBindingChange> Result;
        if (Original.Num() != Draft.Num()) return Result;
        for (int32 I = 0; I < Original.Num(); ++I)
        {
            const auto& Before = Original[I];
            const auto& After = Draft[I];
            if (Before.Key == After.Key && Before.Modifiers == After.Modifiers) continue;
            FEFInputBindingChange Change;
            Change.Target = Before.Target;
            Change.Original = Chord(Before);
            Change.Draft = Chord(After);
            Result.Add(MoveTemp(Change));
        }
        return Result;
    }

    /** Recheck the complete draft when a menu applies, including keys reserved since it opened. */
    inline bool CanCommit(const TArray<FRow>& Before, const TArray<FRow>& After, int32 UserId,
        TFunctionRef<bool(FKey)> IsReserved)
    {
        if (Before.Num() != After.Num()) return false;
        for (int32 I = 0; I < Before.Num(); ++I)
        {
            if (!(Before[I].Target == After[I].Target)) return false;
            if (Before[I].Key == After[I].Key && Before[I].Modifiers == After[I].Modifiers) continue;
            if (IsReserved(Before[I].Key) || IsReserved(After[I].Key)) return false;
            if (After[I].Modifiers && (!After[I].bChordAware || UserId == INDEX_NONE)) return false;
        }
        return true;
    }

    /** A missing device is a wildcard only if it identifies a single slot. */
    inline int32 Find(const TArray<FRow>& Rows, const FEFInputBindingTarget& Target, UInputAction* Action = nullptr)
    {
        int32 Match = INDEX_NONE;
        for (int32 I = 0; I < Rows.Num(); ++I)
        {
            const auto& Id = Rows[I].Target;
            if (Id.Slot != Target.Slot || (Action && Action != Rows[I].Action) ||
                (!Target.MappingName.IsNone() && Target.MappingName != Id.MappingName) ||
                (!Target.ProfileId.IsEmpty() && Target.ProfileId != Id.ProfileId) ||
                (!Target.HardwareDeviceId.IsNone() && Target.HardwareDeviceId != Id.HardwareDeviceId)) continue;
            if (Match != INDEX_NONE) return INDEX_NONE;
            Match = I;
        }
        return Match;
    }

    inline bool Overlaps(const FRow& Target, const FRow& Other, FKey Key, uint8 Requested)
    {
        const auto& Id = Target.Target;
        const auto& Existing = Other.Target;
        if (Other.Key != Key || Id.ProfileId != Existing.ProfileId) return false;
        if (Target.bChordAware && Other.bChordAware && Requested != Other.Modifiers) return false;
        return Id.HardwareDeviceId.IsNone() || Existing.HardwareDeviceId.IsNone() ||
            Id.HardwareDeviceId == Existing.HardwareDeviceId;
    }

    inline TArray<int32> Conflicts(const TArray<FRow>& Rows, int32 Target, FKey Key, uint8 Requested = 0, int32 Vacated = INDEX_NONE)
    {
        TArray<int32> Result;
        for (int32 I = 0; I < Rows.Num(); ++I)
        {
            if (I != Target && I != Vacated && Overlaps(Rows[Target], Rows[I], Key, Requested)) Result.Add(I);
        }
        return Result;
    }

    /** Removing a chord is a real change even if the base key stays the same. A new slot has no verified chord trigger. */
    inline bool CanAssignPlain(const TArray<FRow>& Rows, int32 Index, FKey Key, const FString& Profile, FName Hardware)
    {
        if (Index != INDEX_NONE)
        {
            const auto& Row = Rows[Index];
            return (Row.Key == Key && !Row.Modifiers) || Conflicts(Rows, Index, Key).IsEmpty();
        }
        FRow NewSlot;
        NewSlot.Target.ProfileId = Profile;
        NewSlot.Target.HardwareDeviceId = Hardware;
        for (const auto& Row : Rows)
            if (Overlaps(NewSlot, Row, Key, 0)) return false;
        return true;
    }

    /** Check the entire change before the engine mutates any slots or we remove their chords. */
    inline bool CanResetBindings(TArray<FRow> Rows, FName MappingName, TFunctionRef<bool(FKey)> IsReserved)
    {
        TArray<int32> Changed;
        for (int32 I = 0; I < Rows.Num(); ++I)
        {
            auto& Row = Rows[I];
            if (!MappingName.IsNone() && Row.Target.MappingName != MappingName) continue;
            if (Row.Key == Row.DefaultKey && !Row.Modifiers) continue;
            if (IsReserved(Row.Key) || IsReserved(Row.DefaultKey)) return false;
            // An entire profile restores the authored layout, including any shared default keys.
            if (MappingName.IsNone()) continue;
            Row.Key = Row.DefaultKey;
            Row.Modifiers = 0;
            if (Row.Key.IsValid()) Changed.Add(I);
        }
        // Check final keys together so swapped slots in a single row can both reset.
        for (int32 Index : Changed)
            if (!Conflicts(Rows, Index, Rows[Index].Key).IsEmpty()) return false;
        return true;
    }

    /** Validate both snapshots before changing either row. */
    inline bool Resolve(TArray<FRow>& Rows, const FEFInputRebindConflict& Pending, bool bSwap)
    {
        const int32 A = Find(Rows, Pending.Target);
        const int32 B = Find(Rows, Pending.Existing);
        if (A == INDEX_NONE || B == INDEX_NONE || A == B || Rows[A].Key != Pending.OriginalKey ||
            Rows[B].Key != Pending.RequestedKey || !Rows[B].Key.IsValid() ||
            Rows[A].Target.ProfileId != Rows[B].Target.ProfileId || (bSwap && !Rows[A].Key.IsValid())) return false;
        // Find accepts a wildcard for a query. A conflict is a previously resolved identity.
        if (!(Rows[A].Target == Pending.Target) || !(Rows[B].Target == Pending.Existing) ||
            Pending.TargetAction != Rows[A].Action || Pending.ExistingAction != Rows[B].Action) return false;
        if (Mask(Pending.OriginalChord) != Rows[A].Modifiers || Mask(Pending.RequestedChord) != Rows[B].Modifiers ||
            (Rows[B].Modifiers && !Rows[A].bChordAware) || (bSwap && Rows[A].Modifiers && !Rows[B].bChordAware)) return false;
        const auto Found = Conflicts(Rows, A, Rows[B].Key, Rows[B].Modifiers);
        if (Found.Num() != 1 || Found[0] != B) return false;
        // B inherits A's old key. Validate it against B's device scope and trigger policy.
        if (bSwap && !Conflicts(Rows, B, Rows[A].Key, Rows[A].Modifiers, A).IsEmpty()) return false;
        const auto Requested = Rows[B].Modifiers;
        Rows[B].Modifiers = bSwap ? Rows[A].Modifiers : 0;
        Rows[A].Modifiers = Requested;
        Rows[B].Key = bSwap ? Rows[A].Key : FKey();
        Rows[A].Key = Pending.RequestedKey;
        return true;
    }

    /** The engine's reset APIs cover a whole row or profile. A direct rebind affects one slot. */
    inline bool MatchesReset(const FEFInputBindingTarget& Entry, const FString& Profile, FName Row,
        EPlayerMappableKeySlot Slot, FName Hardware)
    {
        return Entry.ProfileId == Profile && (Row.IsNone() || Entry.MappingName == Row) &&
            (Slot == EPlayerMappableKeySlot::Unspecified ||
                (Entry.Slot == Slot && (Hardware.IsNone() || Entry.HardwareDeviceId == Hardware)));
    }

    /** Submit only changed slots. No intermediate framework rebuild, save or notification. */
    inline bool Write(const TArray<FRow>& Before, const TArray<FRow>& After, TFunctionRef<bool(const FRow&)> Store)
    {
        if (Before.Num() != After.Num()) return false;
        TArray<int32> Changed;
        for (int32 I = 0; I < Before.Num(); ++I)
        {
            if (!(Before[I].Target == After[I].Target)) return false;
            if (Before[I].Key != After[I].Key) Changed.Add(I);
        }
        for (int32 I = 0; I < Changed.Num(); ++I)
        {
            if (Store(After[Changed[I]])) continue;
            while (I > 0) Store(Before[Changed[--I]]);
            return false;
        }
        return true;
    }
}

namespace EFInputBinding
{
    template<class T>
    FName DeviceId(const T& Mapping)
    {
        if constexpr (requires { Mapping.GetHardwareDeviceId().HardwareDeviceIdentifier; })
            return Mapping.GetHardwareDeviceId().HardwareDeviceIdentifier;
        else
            return Mapping.GetHardwareDeviceId();
    }
}
