// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Detached preview data. No engine objects, source lines, user IDs or unfiltered attributes.
namespace ExtendedAnalytics
{
    inline constexpr std::size_t MaxLineBytes = 65536;

    struct FPolicy
    {
        std::string LegacyProject;
        std::set<std::string> ExtraEventNames;
        // Import profile v1. Only legacy input may use project-approved aliases.
        std::map<std::string, std::string> EventRoles = {}, FieldAliases = {};
    };

    struct FEvent
    {
        std::string ProjectId, SessionId, CaptureId, Timestamp, Name, Build, Platform, Environment;
        std::int64_t Sequence = 0;
        bool bLegacy = false;
        std::map<std::string, std::string> Attributes;
        bool operator==(const FEvent&) const = default;
    };

    enum class EReadError : std::uint8_t
    {
        None, TooLong, InvalidUtf8, InvalidJson, DuplicateKey, UnsupportedVersion,
        MissingProject, InvalidSession, InvalidTime, InvalidSequence, BlockedEvent, InvalidField, Count
    };

    struct FWindow
    {
        std::string ProjectId, SessionId, CaptureId;
        bool bLegacy = false;
        bool bHasStart = false;
        bool bHasEnd = false;
        std::size_t Gaps = 0; // Discontinuities, not a count of lost records.
        std::size_t Started = 0, Completed = 0, Failed = 0, Unfinished = 0, Unmatched = 0;
        std::vector<FEvent> Events;
    };

    struct FSnapshot
    {
        std::vector<FWindow> Windows;
        std::array<std::size_t, static_cast<std::size_t>(EReadError::Count)> Errors{};
        std::size_t Accepted = 0, Rejected = 0, Duplicates = 0, Conflicts = 0, IgnoredFields = 0;
        bool bDeferredTail = false;
        bool bLimitReached = false;
    };
}
