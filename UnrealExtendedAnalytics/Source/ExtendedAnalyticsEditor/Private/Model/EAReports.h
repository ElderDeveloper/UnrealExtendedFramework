// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EASessionTypes.h"
#include <optional>
#include <utility>

namespace ExtendedAnalytics
{
    enum class ECompleteness { Any, Complete, Partial };
    enum class EOutcome { Unfinished, Completed, Failed };

    struct FFunnelStep
    {
        std::string Name;
        std::map<std::string, std::string> Conditions;
    };

    struct FCaptureCoverage
    {
        std::int64_t ElapsedMs = 0;
        std::size_t Dropped = 0;
        bool bSealed = true;
    };

    struct FReportOptions
    {
        // Empty project selects the lexicographically first project. Other empty labels mean any.
        std::string ProjectId, Environment, Build, Platform, Level, Map;
        // ISO UTC dates or timestamps. Raw events and cohort entries use [FromUtc, ToUtc).
        // Follow-up evidence may extend to ObservationUtc (inclusive), defaulting to all known rows.
        std::string FromUtc, ToUtc, ObservationUtc;
        ECompleteness Completeness = ECompleteness::Any;
        std::vector<FFunnelStep> Funnel{{"level_started", {}}, {"level_completed", {}}};
        std::optional<std::int64_t> FunnelLimitMs;
        std::map<std::string, FCaptureCoverage> Coverage; // trusted manifest by capture ID
        std::size_t SmallSampleBelow = 5;
        std::string MappingVersion = "1";
    };

    struct FCounts
    {
        std::size_t Started = 0, Completed = 0, Failed = 0, Unfinished = 0, Retries = 0;
        std::size_t Resolved() const { return Completed + Failed; }
        // Fractions in [0,1]. A missing denominator returns nullopt.
        std::optional<double> WinRate() const;
        std::optional<double> FailureRate() const;
        std::optional<double> CompletionRate() const;
    };

    // All offsets refer to the original immutable snapshot, except AttemptIndices into FReport::Attempts.
    struct FAttempt
    {
        std::size_t WindowIndex = 0, StartIndex = 0;
        std::optional<std::size_t> TerminalIndex;
        std::string Level, Reason;
        EOutcome Outcome = EOutcome::Unfinished;
        bool bRetry = false;
        std::optional<std::int64_t> DurationMs;
    };

    struct FLevelReport
    {
        std::string Level;
        FCounts Counts;
        bool bSmallSample = false;
        std::optional<double> MeanCompletionMs;
        std::vector<std::size_t> AttemptIndices, WindowIndices;
        std::map<std::string, std::vector<std::size_t>> FailuresByReason;
    };

    struct FWindowReport
    {
        std::size_t WindowIndex = 0;
        std::vector<std::size_t> EventIndices, FunnelMatches, AttemptIndices;
        std::optional<std::int64_t> CaptureMs, FullSessionSeconds;
        std::optional<double> ObservedSpanSeconds;
        bool bComplete = false, bClockReversed = false;
    };

    struct FFunnelResult
    {
        std::string Name;
        std::size_t Reached = 0, DropOff = 0;
        std::optional<double> FromPrevious, FromFirst;
        std::vector<std::size_t> WindowIndices, StoppedHere;
    };

    struct FFlow
    {
        std::int64_t Sources = 0, Sinks = 0, Net = 0;
        bool bOverflow = false;
    };

    struct FEconomyReport
    {
        std::string Currency;
        std::int64_t Scale = 0;
        FFlow Total;
        std::map<std::string, FFlow> Reasons;
        std::vector<std::size_t> WindowIndices;
        std::vector<std::pair<std::size_t, std::size_t>> Rows; // window and event
    };

    struct FReport
    {
        FReportOptions Options;
        std::string Error; // empty on success, including an empty cohort
        std::string FirstUtc, LastUtc, ObservedThroughUtc;
        std::size_t Sessions = 0, StartedSessions = 0, EndedSessions = 0, CompleteSessions = 0;
        std::size_t Events = 0, PartialWindows = 0, Gaps = 0, Dropped = 0, ClockReversals = 0;
        std::size_t OrphanTerminals = 0, ConflictingTerminals = 0, DuplicateStarts = 0, MissingKeys = 0;
        std::size_t InvalidResources = 0, MixedScales = 0, ExcludedLegacyFunnels = 0;
        bool bIncompleteFollowUp = false;
        std::optional<double> MeanSeconds, MedianSeconds;
        FCounts Counts;
        std::vector<std::size_t> WindowIndices;
        std::vector<FAttempt> Attempts;
        std::vector<FLevelReport> Levels; // failure rate descending, undefined last
        std::vector<FWindowReport> Windows;
        std::vector<FFunnelResult> Funnel;
        std::vector<FEconomyReport> Economy;
        std::map<std::string, FCounts> Daily; // attempt start day UTC
    };

    struct FComparison
    {
        FReport A, B;
        std::optional<double> WinPoints, FailurePoints, CompletionPoints; // B minus A in percentage points
        bool bEmpty = false, bUnequalObservation = false, bIncompatible = false;
    };

    FReport MakeReport(const FSnapshot& Data, const FReportOptions& Options = {});
    FComparison CompareBuilds(const FSnapshot& Data, const FReportOptions& Shared,
                              const std::string& BuildA, const std::string& BuildB);
    std::string DescribeReport(const FReport& Report);
    std::string DescribeComparison(const FComparison& Comparison);
}
