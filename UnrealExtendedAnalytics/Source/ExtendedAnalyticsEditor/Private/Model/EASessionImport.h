// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EASessionTypes.h"

#include <tuple>

namespace ExtendedAnalytics
{
    // Populate a new window once its unique events are in numeric order.
    void SummarizeWindow(FWindow& Window);

    // Single-worker, streaming JSONL preview. Caps apply across all selected files.
    class FSessionImport
    {
    public:
        static constexpr std::size_t MaxFileBytes = 32 * 1024 * 1024;
        static constexpr std::size_t MaxRecords = 50000;
        static constexpr std::size_t MaxWindows = 1024;

        explicit FSessionImport(FPolicy Policy);

        // False means a cumulative limit invalidated the entire preview.
        bool Feed(std::string_view Bytes);
        bool EndSource(bool bSealed);

        // Ends any open source, returns the snapshot and resets for a new selection.
        FSnapshot Finish(bool bSealed);

    private:
        struct FRecord
        {
            FEvent Event;
            std::size_t Occurrences = 0;
            bool bConflict = false;
        };

        bool ReadLine(bool bDelimited);
        bool ExceedLimit();

        FPolicy Policy;
        FSnapshot Snapshot;
        std::string Line;
        bool bOversized = false;
        std::size_t ByteCount = 0, RecordCount = 0;
        std::map<std::tuple<std::string, std::string, std::int64_t>, FRecord> Records;
        std::map<std::tuple<std::string, std::string, std::string>, FWindow> Windows;
    };
}
