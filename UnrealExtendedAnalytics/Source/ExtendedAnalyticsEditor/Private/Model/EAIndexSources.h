// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EAIndex.h"
#include "Recording/EAManifest.h"

#include <filesystem>
#include <tuple>

namespace ExtendedAnalytics::IndexPrivate
{
    namespace FS = std::filesystem;
    using EStatus = EIndexStatus;
    using FKey = std::tuple<std::string, std::string, std::int64_t>;
    using FWindowKey = std::tuple<std::string, std::string, std::string>;

    struct FSource
    {
        FS::path Path;
        std::string Project, Session, Capture;
        bool bManaged = false;
        std::int64_t Bytes = 0;
        FS::file_time_type Modified{};
        std::vector<std::int64_t> Sequences;
    };

    struct FChoice
    {
        FEvent Event;
        int Priority = 0;
        std::size_t EqualAuthority = 0, LowerAuthority = 0;
        bool bConflict = false;
        void Observe(FEvent&& Value, int Rank);
    };

    struct FCatalog
    {
        FS::path Root, Studio;
        std::vector<FSource> Sources;
        std::map<FWindowKey, EARecording::FManifest> Seals;
        std::map<FKey, FChoice> Choices;
        std::set<std::string> Deleted, Revoked, ExcludedLegacy;

        EStatus Prepare(const FIndexRequest& Request);
        EStatus Discover(const FIndexRequest& Request, const FPolicy& Policy,
                         const std::atomic<bool>& Stop, const FSnapshot* Preview);
        EStatus CheckFence() const;
        EStatus ResumeErasure() const;
        bool RemoveDatabase(const std::string& Name) const;
        bool SafeDatabase(const std::string& Name) const;
    };

    std::string Utf8(const FS::path& Path);
    std::string Encode(const FEvent& Event);
}
