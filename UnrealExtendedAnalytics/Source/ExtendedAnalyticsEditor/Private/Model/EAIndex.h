// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EASessionTypes.h"

#include <atomic>

namespace ExtendedAnalytics
{
    enum class EIndexAction { Rebuild, Query, Accept, EraseSession };
    enum class EIndexStatus { Ok, Cancelled, Invalid, Limit, FileError, DatabaseError, Erased, Busy };

    struct FIndexRequest
    {
        EIndexAction Action = EIndexAction::Rebuild;
        std::string Root; // Absolute UTF-8 path to Saved/UnrealExtendedAnalytics.
        std::string ProjectId, SessionId; // Both required for erase. Optional project filter for Query.
    };

    struct FIndexCoverage
    {
        std::int64_t ElapsedMs = 0;
        std::size_t Dropped = 0;
    };

    struct FIndexResult
    {
        EIndexStatus Status = EIndexStatus::Invalid;
        FSnapshot Data;
        std::size_t Sources = 0, Superseded = 0;
        std::map<std::string, FIndexCoverage> Coverage;
    };

    // Synchronous worker entry point. No connections, statements or borrowed data escape.
    // Pass a detached, sanitized preview only for Accept. Publish only Ok results.
    FIndexResult RunIndex(const FIndexRequest& Request, const FPolicy& Policy,
                          const std::atomic<bool>& Stop, const FSnapshot* Preview = nullptr);
}
