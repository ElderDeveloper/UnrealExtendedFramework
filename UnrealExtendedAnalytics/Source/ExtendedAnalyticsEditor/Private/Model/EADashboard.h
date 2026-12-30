// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EAReports.h"
#include <atomic>
#include <memory>

namespace ExtendedAnalytics
{
    // Shared by the Slate dashboard and the standalone report tool.
    enum class EPanel : unsigned { Overview, Sessions, Progression, Funnels, Economy, Comparison, Count };
    inline constexpr std::array<const char*, 6> PanelNames{
        "Overview", "Sessions", "Progression", "Funnels", "Economy", "Compare builds"};
    inline constexpr std::array<const char*, 13> FilterNames{
        "Project", "Build", "Compare with", "Platform", "Environment", "Map", "Level",
        "From UTC", "Before UTC", "Observe through", "Completeness", "Ordered steps", "Limit ms"};
    using FFilters = std::array<std::string, FilterNames.size()>;

    struct FInventory
    {
        std::set<std::string> Projects, Builds, Platforms, Environments, Levels, Fields;
        std::string First, Last;
    };

    FInventory DescribeInput(const FSnapshot& Data);

    struct FDataset
    {
        FSnapshot Snapshot;
        FInventory Inventory;
        FPolicy Policy;
        std::map<std::string, FCaptureCoverage> Coverage;
        std::size_t Bytes = 0, Sources = 0, Superseded = 0;
        bool bLibrary = false, bLive = false;
        std::string ReadUtc;
    };

    struct FDrillRow
    {
        std::string Label, Detail;
        std::optional<double> Fraction;
        std::vector<std::size_t> Windows;
        // With no explicit offsets, show the matching windows in full.
        std::vector<std::pair<std::size_t, std::size_t>> Hits;
    };

    struct FDashboard
    {
        std::shared_ptr<const FDataset> Input;
        FFilters Filters;
        FReport Report;
        std::optional<FComparison> Comparison;
        std::array<std::vector<FDrillRow>, PanelNames.size()> Tables;
        std::string Scope, Warning, Error;
    };

    // No borrowed snapshot pointers survive a tick. Replace the scan on any change of scope.
    struct FTimelineScan
    {
        std::string Term, Level, Attempt;
        bool bFailuresOnly = false, bFullWindow = false;
        std::vector<std::int32_t> Matches;
        std::size_t Cursor = 0;
        bool Advance(const FDashboard& View, std::size_t WindowIndex, const FDrillRow* Drill,
                     std::size_t Budget);
    };

    // Filter positions follow FilterNames. Empty steps use the default progression funnel.
    std::string ParseFilters(const FFilters& Filters, FReportOptions& Options);
    FDashboard BuildDashboard(std::shared_ptr<const FDataset> Input, const FFilters& Filters,
                              const std::atomic<bool>& Stop);
}
