// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#ifndef EA_RECORDER_STANDALONE
#include "HAL/Platform.h"
#endif

#if defined(EA_RECORDER_STANDALONE) || PLATFORM_WINDOWS || PLATFORM_LINUX || PLATFORM_MAC
#define EA_DESKTOP_JOURNAL 1
#include "Recording/EAManifest.h"
#include <chrono>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>

namespace EARecording
{
    struct FConfig
    {
        std::filesystem::path Root;
        std::string Project, Session, Capture, StartedUtc, Build, Platform, Environment;
        std::set<std::string> ExtraNames;
        std::int64_t Cutoff = 0;
        std::size_t HistoryBytes = 128u << 20, SegmentBytes = 2u << 20;
        std::size_t QueueCount = 1024, QueueBytes = 2u << 20, EventBytes = 4096;
        int RetentionDays = 14;
        bool ValidSettings() const;
        bool Valid(bool EraseOnly = false) const;
    };

    // Deliberately no field for account identity or the raw merged Foundation payload.
    struct FRow
    {
        std::int64_t Sequence;
        std::string Timestamp, Name;
        std::map<std::string, std::string> Fields;
    };

    inline constexpr const char* Columns[] = {"level", "map", "attempt_id", "reason", "currency",
        "item_type", "item_id", "category", "action", "unit", "value", "duration_ms",
        "durationSeconds", "score", "amount", "scale"};

    enum class EPhase { Open, Stopping, Revoking, Sealed, Empty, Failed, Erased, EraseFailed };
    struct FSnapshot
    {
        EPhase Phase = EPhase::Open;
        std::int64_t Recorded = 0, Dropped = 0, LastFlushUnix = 0;
        std::size_t Queued = 0, QueuedBytes = 0;
        const char* Error = "";
        bool Pending() const
        {
            return Phase == EPhase::Open || Phase == EPhase::Stopping || Phase == EPhase::Revoking;
        }
    };

    // One producer, one serialized disk worker. No IO, waits on flush, or arbitrary callbacks under Gate.
    class FJournal
    {
    public:
        explicit FJournal(FConfig Config, bool EraseOnly = false);
        ~FJournal();
        const FConfig Policy;
        FSnapshot Snapshot() const;
        bool Enqueue(const FRow& Row);
        void Stop(std::string EndedUtc);
        bool Revoke();
        void Pump(); // worker only
#ifdef EA_RECORDER_STANDALONE
        void (*BeforeWrite)(FJournal&) = nullptr;
        bool (*SyncForTest)(std::FILE*) = nullptr;
        decltype(&std::fwrite) WriteForTest = &std::fwrite;
        void AgeSegmentForTest() { OpenedAt -= std::chrono::minutes(2); }
#endif

    private:
        mutable std::mutex Gate;
        FSnapshot State;
        std::deque<std::string> Queue;
        std::map<std::int64_t, std::int64_t> Seen;
        bool Remember(std::int64_t Sequence);
        void Fail(const char* Why);

        using FClock = std::chrono::steady_clock;
        const FClock::time_point StartedAt = FClock::now();
        FClock::time_point OpenedAt;
        FManifest Manifest;
        std::filesystem::path Project, Sessions, Erased, Folder, Part;
        std::FILE* Stream = nullptr;
        std::size_t Offset = 0;
        bool Initialized = false, EraseRequested = false;
        bool EnsureLayout();
        bool Writable();
        bool ReserveSegment();
        bool OpenNext();
        bool Rotate();
        bool Checkpoint();
        bool Publish();
        bool Erase(const std::string& Capture, const std::string& Session);
    };
}
#else
#define EA_DESKTOP_JOURNAL 0
#endif
