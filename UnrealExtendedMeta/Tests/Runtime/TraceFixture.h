// Copyright Moon Punch Games. All Rights Reserved.
// Exercise the production wrapper against the non-Shipping Foundation trace API.
#pragma once
#if !UE_BUILD_SHIPPING
#define DECLARE_MULTICAST_DELEGATE_TwoParams(Name, ...) struct Name {}
#include "Messages/EFGameplayTrace.h"
namespace EFGameplayTrace
{
    static FContinuation Active;
    static bool Enabled = false;
    static std::vector<FEFGameplayTraceEntry> Rows;
    FContinuation Capture(const UObject*, uint64)
    {
        static uint64 Next = 0;
        if (!Enabled) return {};
        FContinuation Origin = Active;
        if (!Origin.Id) Origin.Id = ++Next;
        Origin.Operation = ++Next;
        return Origin;
    }
    FScope::FScope(const FContinuation& C) : Previous(Active) { Active = C; }
    FScope::~FScope() { Active = Previous; }
    void FContinuation::Emit(const TCHAR* Stage, EEFTraceOutcome Outcome, const FString& Detail, const UObject*) const
    {
        auto& Entry = Rows.emplace_back();
        Entry.Id = Id;
        Entry.Operation = Operation;
        Entry.Stage = Stage;
        Entry.Outcome = Outcome;
        Entry.Detail = Detail;
    }
}
#endif
