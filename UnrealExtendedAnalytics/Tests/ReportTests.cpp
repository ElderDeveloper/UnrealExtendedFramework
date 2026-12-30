// Copyright Moon Punch Games. All Rights Reserved.
#include "EAExport.h"
#include "EASessionImport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <utility>

namespace
{
    using namespace ExtendedAnalytics;

    void Check(bool Pass, int Line)
    {
        if (Pass) return;
        std::cerr << "Report assertion failed at line " << Line << '\n';
        std::exit(1);
    }
#define REQUIRE(Condition) Check((Condition), __LINE__)

    bool Near(std::optional<double> Value, double Expected)
    {
        return Value && std::abs(*Value - Expected) < 0.00000001;
    }

    std::string Sample(const char* Name)
    {
        std::ifstream Stream(std::string("Resources/Samples/") + Name + ".jsonl", std::ios::binary);
        REQUIRE(Stream.good());
        return {std::istreambuf_iterator<char>(Stream), std::istreambuf_iterator<char>()};
    }

    FSnapshot Import(const std::string& Rows, int Copies = 1)
    {
        FSessionImport Importer({});
        for (int Copy = 0; Copy < Copies; ++Copy)
        {
            for (std::size_t I = 0; I < Rows.size(); I += 23)
                REQUIRE(Importer.Feed(std::string_view(Rows).substr(I, 23)));
            REQUIRE(Importer.EndSource(true));
        }
        auto Result = Importer.Finish(true);
        REQUIRE(!Result.bLimitReached && !Result.Conflicts && !Result.Rejected);
        return Result;
    }

    void CheckAcceptance(const FSnapshot& Data)
    {
        const auto R = MakeReport(Data);
        REQUIRE(R.Error.empty() && R.Events == 21 && R.Sessions == 4 && R.StartedSessions == 4);
        REQUIRE(R.CompleteSessions == 3 && R.EndedSessions == 3 && R.PartialWindows == 1);
        REQUIRE(Near(R.MeanSeconds, 90) && Near(R.MedianSeconds, 90));
        REQUIRE(R.Counts.Started == 5 && R.Counts.Completed == 2 && R.Counts.Failed == 2);
        REQUIRE(R.Counts.Retries == 1 && R.Counts.Unfinished == 1 && R.bIncompleteFollowUp);
        REQUIRE(Near(R.Counts.WinRate(), .5) && Near(R.Counts.FailureRate(), .5) && Near(R.Counts.CompletionRate(), .4));
        REQUIRE(R.Funnel.size() == 2 && R.Funnel[0].Reached == 4 && R.Funnel[1].Reached == 2);
        REQUIRE(Near(R.Funnel[1].FromFirst, .5) && Near(R.Funnel[1].FromPrevious, .5) && R.Funnel[1].DropOff == 2);
        REQUIRE((R.Funnel[0].StoppedHere == std::vector<std::size_t>{1, 3}));
        REQUIRE((R.Funnel[1].WindowIndices == std::vector<std::size_t>{0, 2}));
        REQUIRE(R.Levels.size() == 1 && R.Levels[0].Level == "harbor" && R.Levels[0].bSmallSample);
        REQUIRE(R.Levels[0].AttemptIndices.size() == 5 && R.Levels[0].WindowIndices.size() == 4);
        REQUIRE(Near(R.Levels[0].MeanCompletionMs, 18000));
        REQUIRE(R.Levels[0].FailuresByReason.at("fall").size() == 1);
        std::vector<std::size_t> Failed;
        for (const auto& Attempt : R.Attempts)
        {
            const auto& Window = Data.Windows.at(Attempt.WindowIndex);
            REQUIRE(Window.Events.at(Attempt.StartIndex).Name == "level_started");
            if (Attempt.Outcome == EOutcome::Failed)
            {
                REQUIRE(Attempt.TerminalIndex && Window.Events.at(*Attempt.TerminalIndex).Name == "level_failed");
                Failed.push_back(Attempt.WindowIndex);
            }
        }
        REQUIRE((Failed == std::vector<std::size_t>{0, 1}));
        REQUIRE(R.Economy.size() == 1 && R.Economy[0].Currency == "gold");
        const auto& Gold = R.Economy[0];
        REQUIRE(Gold.Scale == 0 && Gold.Total.Sources == 160 && Gold.Total.Sinks == 40 && Gold.Total.Net == 120);
        REQUIRE(Gold.Reasons.at("upgrade").Net == -40 && Gold.WindowIndices.size() == 3 && Gold.Rows.size() == 5);
        const auto Compared = CompareBuilds(Data, {}, "A", "B");
        REQUIRE(Compared.A.Counts.Started == 3 && Compared.B.Counts.Started == 2);
        REQUIRE(Compared.A.Counts.Completed == 1 && Compared.B.Counts.Completed == 1);
        REQUIRE(!Compared.A.bIncompleteFollowUp && Compared.B.bIncompleteFollowUp && Compared.bUnequalObservation);
        REQUIRE(Near(Compared.CompletionPoints, 100.0 / 6.0));
        REQUIRE(DescribeComparison(Compared).find("16.7 pp") != std::string::npos);
        REQUIRE(DescribeReport(R).find("50.0%") != std::string::npos);
        REQUIRE(R.Daily.at("2026-12-30").Started == 5);
    }

    void ReplayAndExport()
    {
        const auto Input = Sample("Acceptance");
        const auto Data = Import(Input);
        CheckAcceptance(Data);
        std::string Reordered;
        for (std::size_t Offset = 0; Offset < Input.size();)
        {
            const auto End = Input.find('\n', Offset);
            REQUIRE(End != std::string::npos);
            Reordered.insert(0, Input.substr(Offset, End + 1 - Offset));
            Offset = End + 1;
        }
        const auto Replayed = Import(Reordered, 2);
        REQUIRE(Replayed.Duplicates == 21 && Replayed.Accepted == 21);
        CheckAcceptance(Replayed);
        const auto Full = MakeReport(Data);
        const auto Json = ExportJsonl(Data, Full);
        REQUIRE(Json.Error.empty() && Json.Rows == 21 && Json.Fields.contains("attributes.duration_ms"));
        REQUIRE(Json.Text == ExportJsonl(Replayed, MakeReport(Replayed)).Text);
        CheckAcceptance(Import(Json.Text, 2));
        const auto Csv = ExportCsv(Full);
        REQUIRE(Csv.Error.empty() && Csv.Fields.contains("unit") && Csv.Rows > 30);
        REQUIRE(Csv.Text == ExportCsv(MakeReport(Replayed)).Text);
        REQUIRE(Csv.Text.find("Increasing sequence") != std::string::npos);
        REQUIRE(Csv.Text.find("net,120,base_units,0") != std::string::npos);
        FReportOptions Options;
        Options.Build = "A";
        const auto A = MakeReport(Data, Options);
        const auto Filtered = ExportJsonl(Data, A);
        REQUIRE(Filtered.Rows == 13 && Filtered.Text.find("\"build\":\"B\"") == std::string::npos);
        const auto Reloaded = MakeReport(Import(Filtered.Text, 2), Options);
        REQUIRE(ExportCsv(A).Text == ExportCsv(Reloaded).Text && Reloaded.Counts.Started == 3);
        auto Moved = Data;
        Moved.Windows.front().Events.front().Build = "B";
        REQUIRE(!ExportJsonl(Moved, A).Error.empty());
        const auto Mixed = Import(Sample("TwoSessions"));
        const auto Preview = MakeReport(Mixed);
        REQUIRE(Preview.ExcludedLegacyFunnels == 1 && Preview.Funnel[0].Reached == 1);
        REQUIRE(ExportJsonl(Mixed, Preview).ExcludedLegacy == 8);

        auto Unsafe = Data;
        Unsafe.Windows[0].Events[1].Attributes["token"] = "secret";
        const auto Safe = ExportJsonl(Unsafe, MakeReport(Unsafe));
        REQUIRE(Safe.OmittedFields == 1 && Safe.Text.find("secret") == std::string::npos && !Safe.Fields.contains("attributes.token"));
        Unsafe.Windows[0].Events[1].Attributes["level"] = "private account";
        REQUIRE(!ExportJsonl(Unsafe, MakeReport(Unsafe)).Error.empty());
        auto Adversarial = Full;
        Adversarial.Levels[0].Level = " \t=CALL(\"risk\")";
        Adversarial.Options.Build = "+formula";
        const auto Neutral = ExportCsv(Adversarial);
        REQUIRE(Neutral.Text.find("\"'+formula\"") != std::string::npos);
        REQUIRE(Neutral.Text.find("\"'  =CALL(\"\"risk\"\")\"") != std::string::npos);
        Adversarial.Windows[0].EventIndices.push_back(10000);
        REQUIRE(ExportJsonl(Data, Adversarial).Text.empty());

        auto Large = Data;
        Large.Windows.back().Events.back().Sequence = std::numeric_limits<std::int64_t>::max();
        const auto Precise = ExportJsonl(Large, MakeReport(Large));
        REQUIRE(Precise.Text.find("\"9223372036854775807\"") != std::string::npos);
        REQUIRE(Import(Precise.Text, 2).Windows.back().Events.back().Sequence == std::numeric_limits<std::int64_t>::max());
    }

    void Funnels()
    {
        auto Data = Import(Sample("Funnel"));
        FReportOptions O;
        O.Funnel = {{"design_event", {{"action", "X"}}}, {"design_event", {{"action", "Y"}}}};
        auto R = MakeReport(Data, O);
        REQUIRE(R.Sessions == 3 && R.Windows.size() == 4 && R.Funnel[0].Reached == 3 && R.Funnel[1].Reached == 1);
        REQUIRE(Near(R.Funnel[1].FromFirst, 1.0 / 3));
        REQUIRE((R.Funnel[0].StoppedHere == std::vector<std::size_t>{1, 2}));
        REQUIRE(!R.Counts.WinRate() && !R.Counts.CompletionRate() && !R.MeanSeconds);
        REQUIRE(!R.Windows[0].FullSessionSeconds && Near(R.Windows[0].ObservedSpanSeconds, 5));
        O.FunnelLimitMs = 5000;
        REQUIRE(MakeReport(Data, O).Funnel[1].Reached == 1);
        O.FunnelLimitMs = 4999;
        REQUIRE(MakeReport(Data, O).Funnel[1].Reached == 0);
        auto& Rows = Data.Windows[0].Events;
        const auto X = Rows.front(), Y = Rows.back();
        Rows.push_back(X);
        Rows.back().Sequence = 3;
        Rows.back().Timestamp = "2026-12-30T12:01:07.000000001Z";
        Rows.push_back(Y);
        Rows.back().Sequence = 4;
        Rows.back().Timestamp = "2026-12-30T12:01:10.000000001Z";
        R = MakeReport(Data, O);
        REQUIRE(R.Funnel[1].Reached == 1 && R.Windows[0].FunnelMatches.front() == 2);
        O.FunnelLimitMs = 3000;
        REQUIRE(MakeReport(Data, O).Funnel[1].Reached == 1);
        Rows.back().Timestamp = "2026-12-30T12:01:10.000000002Z";
        REQUIRE(MakeReport(Data, O).Funnel[1].Reached == 0);
        Rows.back().Timestamp = "2026-12-30T12:01:06Z";
        R = MakeReport(Data, O);
        REQUIRE(R.Funnel[1].Reached == 0 && R.ClockReversals == 1 && !R.Windows[0].ObservedSpanSeconds);
        Rows.back().Timestamp = "2026-12-30T12:01:10Z";
        O.FunnelLimitMs.reset();
        O.Funnel.insert(O.Funnel.begin(), O.Funnel.front());
        R = MakeReport(Data, O);
        REQUIRE(R.Funnel[0].Reached == 3 && R.Funnel[1].Reached == 1 && R.Funnel[2].Reached == 1);
        REQUIRE((R.Windows[0].FunnelMatches == std::vector<std::size_t>{0, 2, 3}));
        O.Funnel.front().Conditions["action"] = "absent";
        R = MakeReport(Data, O);
        REQUIRE(!R.Funnel.front().Reached && !R.Funnel.back().FromFirst);
        O.FunnelLimitMs = -1;
        REQUIRE(!MakeReport(Data, O).Error.empty());
    }

    void AttemptsAndDates()
    {
        auto Data = Import(Sample("Acceptance"));
        Data.Windows.resize(1);
        auto& Rows = Data.Windows.front().Events;
        const auto Template = Rows[1];
        Rows.clear();
        auto Add = [&](std::string Level, std::string Id, std::string Name)
        {
            auto& Event = Rows.emplace_back(Template);
            Event.Sequence = static_cast<std::int64_t>(Rows.size());
            Event.Name = std::move(Name);
            Event.Attributes["level"] = std::move(Level);
            Event.Attributes["attempt_id"] = std::move(Id);
        };
        for (const auto* Id : {"1", "2", "3", "4"})
        {
            Add("l1", Id, "level_started");
            if (std::string_view(Id) != "4") Add("l1", Id, std::string_view(Id) == "3" ? "level_failed" : "level_completed");
        }
        Add("l2", "1", "level_started");
        Add("l2", "1", "level_failed");
        Add("l3", "1", "level_started");
        Add("l3", "orphan", "level_completed");
        Add("l1", "3", "level_completed");
        Add("l2", "1", "level_started");
        Add("l4", "1", "level_completed");
        Rows.back().Attributes.erase("attempt_id");
        auto R = MakeReport(Data);
        REQUIRE(R.Levels.size() == 3 && R.Levels[0].Level == "l2" && R.Levels[2].Level == "l3");
        REQUIRE(Near(R.Levels[1].Counts.WinRate(), 2.0 / 3) && Near(R.Levels[1].Counts.FailureRate(), 1.0 / 3));
        REQUIRE(Near(R.Levels[1].Counts.CompletionRate(), .5) && !R.Levels[2].Counts.FailureRate());
        REQUIRE(R.OrphanTerminals == 1 && R.DuplicateStarts == 1 && R.ConflictingTerminals == 1 && R.MissingKeys == 1);
        Add("l0", "1", "level_started");
        Add("l0", "1", "level_failed");
        REQUIRE(MakeReport(Data).Levels.front().Level == "l0");

        Rows.resize(2);
        Rows[0].Timestamp = "2024-02-29T23:59:59.5Z";
        Rows[1].Timestamp = "2024-03-01T00:00:01Z";
        FReportOptions O;
        O.FromUtc = "2024-02-29";
        O.ToUtc = "2024-03-01";
        R = MakeReport(Data, O);
        REQUIRE(R.Events == 1 && R.Counts.Completed == 1 && R.Funnel.back().Reached == 1);
        REQUIRE(R.Daily.size() == 1 && R.Daily.at("2024-02-29").Completed == 1);
        REQUIRE(ExportJsonl(Data, R).Rows == 1);
        O.ObservationUtc = "2024-03-01T00:00:00.999999999Z";
        R = MakeReport(Data, O);
        REQUIRE(R.Counts.Unfinished == 1 && R.bIncompleteFollowUp && !R.Funnel.back().Reached);
        O.ObservationUtc = Rows[1].Timestamp;
        REQUIRE(MakeReport(Data, O).Counts.Completed == 1);
        O.FromUtc = O.ToUtc;
        O.ToUtc = "2024-03-02";
        R = MakeReport(Data, O);
        REQUIRE(R.Events == 1 && R.Counts.Started == 0 && R.OrphanTerminals == 0 && !R.Funnel.front().Reached);
        O.ToUtc = "2024-02-30";
        REQUIRE(!MakeReport(Data, O).Error.empty());
        O.ToUtc = O.FromUtc;
        REQUIRE(!MakeReport(Data, O).Error.empty());
    }

    void CoverageAndEconomy()
    {
        auto Data = Import(Sample("Acceptance"));
        FReportOptions O;
        O.Level = "harbor";
        O.Build = "B";
        O.Environment = "playtest";
        O.Platform = "Win64";
        REQUIRE(MakeReport(Data, O).Events == 3);
        O.Map = "other";
        REQUIRE(!MakeReport(Data, O).Events);
        O = {};
        O.Completeness = ECompleteness::Complete;
        REQUIRE(MakeReport(Data, O).Sessions == 3);
        O.Completeness = ECompleteness::Partial;
        REQUIRE(MakeReport(Data, O).Sessions == 1);
        O = {};
        O.Coverage[Data.Windows.back().CaptureId] = {79000, 0, true};
        O.Coverage[Data.Windows[0].CaptureId] = {59000, 2, true};
        auto R = MakeReport(Data, O);
        REQUIRE(R.Dropped == 2 && R.Windows.back().CaptureMs == 79000 && R.Windows.back().bComplete);
        REQUIRE(!R.Windows.back().FullSessionSeconds && !R.Windows[0].FullSessionSeconds);
        REQUIRE(R.CompleteSessions == 2 && Near(R.MedianSeconds, 105) && Near(R.MeanSeconds, 105));
        REQUIRE(CompareBuilds(Data, {}, "A", "unknown").bEmpty);
        REQUIRE(CompareBuilds(Data, {}, "B", "B").bIncompatible);
        O.MappingVersion = "unknown";
        REQUIRE(CompareBuilds(Data, O, "A", "B").bIncompatible);
        O = {};
        auto OtherProject = Data;
        OtherProject.Windows.back().ProjectId = "another";
        for (auto& Row : OtherProject.Windows.back().Events) Row.ProjectId = "another";
        REQUIRE(MakeReport(OtherProject, O).Sessions == 1);
        O.ProjectId = "sample-game";
        REQUIRE(MakeReport(OtherProject, O).Sessions == 3);
        auto& Rows = Data.Windows[0].Events;
        Rows[5].Attributes["currency"] = "silver";
        R = MakeReport(Data);
        REQUIRE(R.Economy.size() == 2 && R.Economy[0].Total.Net == 20 && R.Economy[1].Total.Net == 100);
        Rows[5].Attributes["currency"] = "gold";
        Rows[5].Attributes["scale"] = "2";
        R = MakeReport(Data);
        REQUIRE(R.MixedScales == 1 && R.Economy.size() == 2 && R.Economy[1].Scale == 2);
        Rows[5].Attributes["scale"] = "0";
        Rows[5].Attributes["amount"] = "9223372036854775807";
        R = MakeReport(Data);
        REQUIRE(R.Economy[0].Total.bOverflow && ExportCsv(R).Text.find("overflow") != std::string::npos);
        Rows[5].Attributes["amount"] = "-1";
        Rows[6].Attributes.erase("scale");
        R = MakeReport(Data);
        REQUIRE(R.InvalidResources == 2);
        Rows[1].Sequence = Rows[0].Sequence;
        REQUIRE(!MakeReport(Data).Error.empty());
    }
}

int main()
{
    ReplayAndExport();
    Funnels();
    AttemptsAndDates();
    CoverageAndEconomy();
    std::cout << "Reports passed. Acceptance, filtered exports, funnels, UTC cohorts, ranking, coverage and economy.\n";
}
