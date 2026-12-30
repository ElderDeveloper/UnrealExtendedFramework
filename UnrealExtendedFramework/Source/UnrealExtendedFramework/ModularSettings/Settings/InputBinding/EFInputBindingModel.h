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
    };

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

    inline TArray<int32> Conflicts(const TArray<FRow>& Rows, int32 Target, FKey Key)
    {
        TArray<int32> Result;
        const auto& Id = Rows[Target].Target;
        for (int32 I = 0; I < Rows.Num(); ++I)
        {
            const auto& Other = Rows[I].Target;
            if (I == Target || Rows[I].Key != Key || Id.ProfileId != Other.ProfileId) continue;
            if (Id.HardwareDeviceId.IsNone() || Other.HardwareDeviceId.IsNone() ||
                Id.HardwareDeviceId == Other.HardwareDeviceId) Result.Add(I);
        }
        return Result;
    }

    /** Validate both snapshots before touching anything, then restore the first edit if the second fails. */
    inline bool Resolve(TArray<FRow>& Rows, const FEFInputRebindConflict& Pending, bool bSwap)
    {
        const int32 A = Find(Rows, Pending.Target);
        const int32 B = Find(Rows, Pending.Existing);
        if (A == INDEX_NONE || B == INDEX_NONE || A == B || Rows[A].Key != Pending.OriginalKey ||
            Rows[B].Key != Pending.RequestedKey || !Rows[B].Key.IsValid() ||
            Rows[A].Target.ProfileId != Rows[B].Target.ProfileId || (bSwap && !Rows[A].Key.IsValid())) return false;
        const auto Found = Conflicts(Rows, A, Rows[B].Key);
        if (Found.Num() != 1 || Found[0] != B) return false;
        if (bSwap && !Conflicts(Rows, A, Rows[A].Key).IsEmpty()) return false;
        Rows[B].Key = bSwap ? Rows[A].Key : FKey();
        Rows[A].Key = Pending.RequestedKey;
        return true;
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
