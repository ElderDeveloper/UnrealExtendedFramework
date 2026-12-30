// Copyright Moon Punch Games. All Rights Reserved.
#include "EADashboard.h"

#include <algorithm>
#include <charconv>
#include <iomanip>
#include <locale>
#include <sstream>

namespace ExtendedAnalytics::DashboardPrivate
{
    using namespace std::string_literals;

    static std::string Trim(std::string_view Value)
    {
        const auto First = Value.find_first_not_of(' ');
        if (First == std::string_view::npos) return {};
        return std::string(Value.substr(First, Value.find_last_not_of(' ') - First + 1));
    }

    static std::string Take(std::string_view& Text, char Separator)
    {
        const auto At = Text.find(Separator);
        auto Value = Trim(Text.substr(0, At));
        Text = At == std::string_view::npos ? std::string_view{} : Text.substr(At + 1);
        return Value;
    }

    static bool Code(const std::string& Text, std::size_t MaxSize = 64)
    {
        return !Text.empty() && Text.size() <= MaxSize &&
            Text.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.+-") == Text.npos;
    }

    static bool Steps(std::string_view Text, FReportOptions& Out)
    {
        Out.Funnel.clear();
        if (Text.empty() || Text.back() == '>') return false;
        while (!Text.empty())
        {
            const std::string Step = Take(Text, '>');
            std::string_view Tail(Step);
            FFunnelStep Item;
            Item.Name = Take(Tail, '[');
            if (!Code(Item.Name, 128)) return false;
            if (Step.find('[') != std::string::npos)
            {
                if (Tail.size() < 4 || Tail.back() != ']') return false;
                Tail.remove_suffix(1);
                if (Tail.back() == ',') return false;
                while (!Tail.empty())
                {
                    const auto Pair = Take(Tail, ',');
                    std::string_view Value(Pair);
                    const auto Key = Take(Value, '=');
                    auto Expected = Trim(Value);
                    if (!Code(Key) || !Code(Expected) || Item.Conditions.size() >= 8 ||
                        !Item.Conditions.emplace(Key, std::move(Expected)).second) return false;
                }
            }
            Out.Funnel.push_back(std::move(Item));
            if (Out.Funnel.size() > 12) return false;
        }
        return Out.Funnel.size() >= 2;
    }

    static std::string Number(double N)
    {
        std::ostringstream Out;
        Out.imbue(std::locale::classic());
        Out << std::fixed << std::setprecision(1) << N;
        return Out.str();
    }

    static std::string Percent(std::optional<double> Rate)
    {
        return Rate ? Number(100.0 * *Rate) + "%" : "No data";
    }

    static std::string Points(std::optional<double> Delta)
    {
        return Delta ? (*Delta > 0 ? "+"s : ""s) + Number(*Delta) + " pp" : "No data";
    }

    static std::string Tally(const FCounts& C)
    {
        return std::to_string(C.Started) + " starts   /   " + std::to_string(C.Completed) + " won   /   " +
            std::to_string(C.Failed) + " failed   /   " + std::to_string(C.Unfinished) + " unfinished   /   " +
            std::to_string(C.Retries) + (C.Retries == 1 ? " retry" : " retries");
    }

    static std::string Flows(const FFlow& F)
    {
        if (F.bOverflow) return "Integer overflow - totals withheld";
        return "Source " + std::to_string(F.Sources) + "   /   Sink " + std::to_string(F.Sinks) +
            "   /   Net " + (F.Net > 0 ? "+" : "") + std::to_string(F.Net);
    }

    static void Hit(FDrillRow& Row, const FAttempt& A)
    {
        Row.Hits.emplace_back(A.WindowIndex, A.StartIndex);
        if (A.TerminalIndex) Row.Hits.emplace_back(A.WindowIndex, *A.TerminalIndex);
    }

    static void FinishRow(FDrillRow& Row)
    {
        if (Row.Windows.empty())
            for (const auto& Pair : Row.Hits) Row.Windows.push_back(Pair.first);
        std::sort(Row.Windows.begin(), Row.Windows.end());
        Row.Windows.erase(std::unique(Row.Windows.begin(), Row.Windows.end()), Row.Windows.end());
        std::sort(Row.Hits.begin(), Row.Hits.end());
    }

    static std::vector<FDrillRow>& Table(FDashboard& D, EPanel Panel)
    {
        return D.Tables[static_cast<std::size_t>(Panel)];
    }

    static void Notice(FDashboard& D, std::size_t Count, const char* What)
    {
        if (Count) D.Warning += std::to_string(Count) + " " + What + "   ";
    }

    static void Overview(FDashboard& D)
    {
        const auto& R = D.Report;
        auto& Rows = Table(D, EPanel::Overview);
        const auto& C = R.Counts;
        Rows.push_back({"Observed sessions", std::to_string(R.Sessions) + " sessions   /   " +
            std::to_string(R.Windows.size()) + " windows   /   " + std::to_string(R.StartedSessions) +
            " with start   /   " + std::to_string(R.EndedSessions) + " with end   /   " +
            std::to_string(R.PartialWindows) + (R.PartialWindows == 1 ? " partial window" : " partial windows"), {}, R.WindowIndices, {}});
        FDrillRow Complete{"Complete sessions", std::to_string(R.CompleteSessions) + " measured   /   Mean " +
            (R.MeanSeconds ? Number(*R.MeanSeconds) + " s" : "No data") + "   /   Median " +
            (R.MedianSeconds ? Number(*R.MedianSeconds) + " s" : "No data"), {}, {}, {}};
        for (const auto& W : R.Windows)
            if (W.FullSessionSeconds) Complete.Windows.push_back(W.WindowIndex);
        Rows.push_back(std::move(Complete));
        Rows.push_back({"Attempts", Tally(C), {}, {}, {}});
        Rows.push_back({"Win rate", Percent(C.WinRate()) + "   /   " + std::to_string(C.Completed) +
            " of " + std::to_string(C.Resolved()) + " resolved", C.WinRate(), {}, {}});
        Rows.push_back({"Failure rate", Percent(C.FailureRate()) + "   /   " + std::to_string(C.Failed) +
            " of " + std::to_string(C.Resolved()) + " resolved", C.FailureRate(), {}, {}});
        Rows.push_back({"Completion per start", Percent(C.CompletionRate()) + "   /   " + std::to_string(C.Completed) +
            " of " + std::to_string(C.Started) + " starts", C.CompletionRate(), {}, {}});
        Rows.push_back({"Unfinished", std::to_string(C.Unfinished) + (C.Unfinished == 1 ? " attempt" : " attempts") + " without a terminal", {}, {}, {}});
        std::map<std::string, std::size_t> DayRows;
        for (const auto& [Day, Counts] : R.Daily)
        {
            DayRows[Day] = Rows.size();
            Rows.push_back({Day + " UTC", Percent(Counts.FailureRate()) + " failed (resolved)   /   " +
                Tally(Counts), Counts.FailureRate(), {}, {}});
        }
        for (const auto& A : R.Attempts)
        {
            Hit(Rows[2], A);
            Hit(Rows[A.Outcome == EOutcome::Completed ? 3 : A.Outcome == EOutcome::Failed ? 4 : 6], A);
            if (A.Outcome == EOutcome::Completed) Hit(Rows[5], A);
            const auto Day = D.Input->Snapshot.Windows[A.WindowIndex].Events[A.StartIndex].Timestamp.substr(0, 10);
            if (auto I = DayRows.find(Day); I != DayRows.end()) Hit(Rows[I->second], A);
        }
        Notice(D, R.MissingKeys, "missing attempt keys");
        Notice(D, R.OrphanTerminals, "orphan terminals");
        Notice(D, R.ConflictingTerminals, "conflicting terminals");
        Notice(D, R.DuplicateStarts, "repeated starts");
        Notice(D, R.InvalidResources, "invalid movements");
        Notice(D, R.MixedScales, "mixed scales");
        Notice(D, R.ClockReversals, "clock reversals");
        Notice(D, R.ExcludedLegacyFunnels, "legacy windows excluded from funnels");
        Notice(D, R.Dropped, "recorder drops");
        if (R.bIncompleteFollowUp) D.Warning += "Follow-up is incomplete.   ";
    }

    static void Progression(FDashboard& D)
    {
        const auto& R = D.Report;
        auto& Rows = Table(D, EPanel::Progression);
        for (const auto& L : R.Levels)
        {
            const auto& C = L.Counts;
            FDrillRow Level{L.Level + (L.bSmallSample ? "  (small sample)" : ""),
                Percent(C.FailureRate()) + " failed   /   " + Percent(C.WinRate()) + " won of " +
                std::to_string(C.Resolved()) + " resolved   /   " + Percent(C.CompletionRate()) + " completed per start\n" +
                Tally(C) + "   /   Mean completion " +
                (L.MeanCompletionMs ? Number(*L.MeanCompletionMs / 1000.) + " s" : "No data"),
                C.FailureRate(), L.WindowIndices, {}};
            for (auto I : L.AttemptIndices) Hit(Level, R.Attempts[I]);
            Rows.push_back(std::move(Level));
            // Keep the outcome cohorts usable even when the same level is retried in one window.
            for (int Group = 0; Group < 4; ++Group)
            {
                const std::size_t Sizes[] = {C.Completed, C.Failed, C.Unfinished, C.Retries};
                constexpr const char* Titles[] = {"Wins", "Failures", "Unfinished", "Retries"};
                if (!Sizes[Group]) continue;
                FDrillRow Selected{L.Level + "   /   " + Titles[Group],
                    std::to_string(Sizes[Group]) + " of " + std::to_string(C.Started) + " starts", {}, {}, {}};
                for (auto I : L.AttemptIndices)
                {
                    const auto& A = R.Attempts[I];
                    if ((Group == 0 && A.Outcome == EOutcome::Completed) ||
                        (Group == 1 && A.Outcome == EOutcome::Failed) ||
                        (Group == 2 && A.Outcome == EOutcome::Unfinished) ||
                        (Group == 3 && A.bRetry)) Hit(Selected, A);
                }
                Rows.push_back(std::move(Selected));
            }
            for (const auto& [Reason, Attempts] : L.FailuresByReason)
            {
                FDrillRow Failure{L.Level + "   /   " + Reason, std::to_string(Attempts.size()) + (Attempts.size() == 1 ? " failure" : " failures"), {}, {}, {}};
                for (auto I : Attempts) Hit(Failure, R.Attempts[I]);
                Rows.push_back(std::move(Failure));
            }
        }
    }

    static void Funnels(FDashboard& D)
    {
        const auto& R = D.Report;
        auto& Rows = Table(D, EPanel::Funnels);
        for (std::size_t I = 0; I < R.Funnel.size(); ++I)
        {
            const auto& Step = R.Funnel[I];
            FDrillRow Row{std::to_string(I + 1) + ". " + Step.Name, std::to_string(Step.Reached) +
                (Step.Reached == 1 ? " capture window" : " capture windows") +
                (I ? "   /   " + Percent(Step.FromPrevious) + " of previous   /   " +
                Percent(Step.FromFirst) + " of entrants   /   " + std::to_string(Step.DropOff) + " dropped" :
                "   /   Starting cohort"),
                Step.FromFirst, Step.WindowIndices, {}};
            for (const auto& W : R.Windows)
                if (W.FunnelMatches.size() > I)
                    for (std::size_t J = 0; J <= I; ++J) Row.Hits.emplace_back(W.WindowIndex, W.FunnelMatches[J]);
            Rows.push_back(std::move(Row));
            if (!Step.StoppedHere.empty())
                Rows.push_back({"Stopped after step " + std::to_string(I + 1),
                    std::to_string(Step.StoppedHere.size()) + " windows", {}, Step.StoppedHere, {}});
        }
    }

    static void Economy(FDashboard& D)
    {
        auto& Rows = Table(D, EPanel::Economy);
        for (const auto& Group : D.Report.Economy)
        {
            const auto Unit = Group.Currency + "   /   scale " + std::to_string(Group.Scale);
            Rows.push_back({Unit, Flows(Group.Total), {}, Group.WindowIndices, Group.Rows});
            std::map<std::string, std::size_t> ByReason;
            std::vector<std::pair<std::uint64_t, std::string>> Ranking;
            for (const auto& [Reason, Flow] : Group.Reasons)
                Ranking.emplace_back(Flow.bOverflow ? 0 : static_cast<std::uint64_t>(Flow.Sources) +
                    static_cast<std::uint64_t>(Flow.Sinks), Reason);
            std::stable_sort(Ranking.begin(), Ranking.end(), [](const auto& A, const auto& B) { return A.first > B.first; });
            for (const auto& Entry : Ranking)
            {
                const auto& Reason = Entry.second;
                ByReason[Reason] = Rows.size();
                Rows.push_back({Unit + "   /   " + Reason, Flows(Group.Reasons.at(Reason)), {}, {}, {}});
            }
            for (const auto& Pair : Group.Rows)
            {
                const auto& Fields = D.Input->Snapshot.Windows[Pair.first].Events[Pair.second].Attributes;
                const auto Field = Fields.find("reason");
                if (Field == Fields.end()) continue;
                if (auto It = ByReason.find(Field->second); It != ByReason.end()) Rows[It->second].Hits.push_back(Pair);
            }
        }
    }

    static void Compare(FDashboard& D)
    {
        if (!D.Comparison) return;
        const auto& C = *D.Comparison;
        auto& Rows = Table(D, EPanel::Comparison);
        for (const auto* Cohort : {&C.A, &C.B})
        {
            const auto& N = Cohort->Counts;
            Rows.push_back({Cohort->Options.Build, std::to_string(Cohort->Sessions) + " sessions   /   " + Tally(N) +
                "\nWin " + Percent(N.WinRate()) + "   /   Failure " + Percent(N.FailureRate()) +
                "   /   Completion " + Percent(N.CompletionRate()) +
                (Cohort->bIncompleteFollowUp ? "   /   Partial follow-up" : ""),
                N.CompletionRate(), Cohort->WindowIndices, {}});
        }
        const auto Difference = [](std::size_t A, std::size_t B)
        {
            return std::to_string(static_cast<std::int64_t>(B) - static_cast<std::int64_t>(A));
        };
        Rows.push_back({"Second minus first",
            "Starts " + Difference(C.A.Counts.Started, C.B.Counts.Started) +
            "   /   Wins " + Difference(C.A.Counts.Completed, C.B.Counts.Completed) +
            "   /   Failures " + Difference(C.A.Counts.Failed, C.B.Counts.Failed) +
            "\nWin " + Points(C.WinPoints) + "   /   Failure " + Points(C.FailurePoints) +
            "   /   Completion " + Points(C.CompletionPoints), {}, {}, {}});
        if (C.bUnequalObservation) D.Warning += "Builds have unequal observation intervals.   ";
        if (C.bEmpty) D.Warning += "A build has no matching data.   ";
        if (C.bIncompatible) D.Warning += "Incompatible build mappings.   ";
    }
}

namespace ExtendedAnalytics
{
    bool FTimelineScan::Advance(const FDashboard& View, std::size_t WindowIndex, const FDrillRow* Drill,
                                std::size_t Budget)
    {
        if (WindowIndex >= View.Input->Snapshot.Windows.size()) return true;
        const auto& Events = View.Input->Snapshot.Windows[WindowIndex].Events;
        const std::vector<std::size_t>* Selection = nullptr;
        std::size_t Begin = 0, Count = Events.size();
        const bool bHits = !bFullWindow && Drill && !Drill->Hits.empty();
        if (bHits)
        {
            const auto& Hits = Drill->Hits;
            const auto First = std::lower_bound(Hits.begin(), Hits.end(), std::make_pair(WindowIndex, std::size_t(0)));
            const auto Last = std::lower_bound(First, Hits.end(), std::make_pair(WindowIndex + 1, std::size_t(0)));
            Begin = static_cast<std::size_t>(First - Hits.begin());
            Count = static_cast<std::size_t>(Last - First);
        }
        else if (!bFullWindow && !Drill)
        {
            const auto& Windows = View.Report.Windows;
            const auto It = std::lower_bound(Windows.begin(), Windows.end(), WindowIndex,
                [](const FWindowReport& W, std::size_t I) { return W.WindowIndex < I; });
            if (It == Windows.end() || It->WindowIndex != WindowIndex) return true;
            Selection = &It->EventIndices;
            Count = Selection->size();
        }
        while (Cursor < Count && Budget)
        {
            --Budget;
            const auto I = Cursor++;
            const auto Index = bHits ? Drill->Hits[Begin + I].second : Selection ? (*Selection)[I] : I;
            if (Index >= Events.size()) continue;
            const auto& Event = Events[Index];
            if (bFailuresOnly && Event.Name != "level_failed") continue;
            if (!Attempt.empty())
            {
                const auto Key = Event.Attributes.find("attempt_id");
                const auto Stage = Event.Attributes.find("level");
                if (Key == Event.Attributes.end() || Stage == Event.Attributes.end() ||
                    Key->second != Attempt || Stage->second != Level) continue;
            }
            if (!Term.empty() && Event.Name.find(Term) == std::string::npos &&
                std::none_of(Event.Attributes.begin(), Event.Attributes.end(), [this](const auto& Field)
                {
                    return Field.second.find(Term) != std::string::npos;
                })) continue;
            Matches.push_back(static_cast<std::int32_t>(Index));
        }
        return Cursor == Count;
    }

    FInventory DescribeInput(const FSnapshot& Data)
    {
        FInventory Inventory;
        const auto Add = [](auto& Set, const auto& Value)
        {
            if (Set.size() < 64 && !Value.empty()) Set.emplace(Value);
        };
        const auto Stamp = [](const std::string& Text)
        {
            auto Key = Text.substr(0, Text.size() - 1);
            if (Key.size() == 19) Key += '.';
            Key.resize(29, '0');
            return Key;
        };
        std::string First, Last;
        for (const auto& W : Data.Windows)
        {
            Add(Inventory.Projects, W.ProjectId);
            for (const auto& E : W.Events)
            {
                const auto Key = Stamp(E.Timestamp);
                if (First.empty() || Key < First) { First = Key; Inventory.First = E.Timestamp; }
                if (Last.empty() || Key > Last) { Last = Key; Inventory.Last = E.Timestamp; }
                Add(Inventory.Builds, E.Build);
                Add(Inventory.Platforms, E.Platform);
                Add(Inventory.Environments, E.Environment);
                for (const auto& [Field, Value] : E.Attributes)
                {
                    Add(Inventory.Fields, Field);
                    if (Field == "level") Add(Inventory.Levels, Value);
                }
            }
        }
        return Inventory;
    }

    std::string ParseFilters(const FFilters& Filters, FReportOptions& Options)
    {
        using namespace DashboardPrivate;
        for (std::size_t I = 0; I < Filters.size(); ++I)
        {
            const auto& Value = Filters[I];
            if (Value.size() > (I == 11 ? 1024u : 64u) || Value.find_first_of("\r\n|") != Value.npos ||
                (I < 7 && !Value.empty() && !Code(Value)))
                return "Invalid " + std::string(FilterNames[I]) + " filter.";
        }
        Options.ProjectId = Filters[0];
        Options.Build = Filters[1];
        if (!Filters[2].empty() && (Filters[1].empty() || Filters[1] == Filters[2]))
            return "Choose two different builds for comparison.";
        Options.Platform = Filters[3];
        Options.Environment = Filters[4];
        Options.Map = Filters[5];
        Options.Level = Filters[6];
        Options.FromUtc = Filters[7];
        Options.ToUtc = Filters[8];
        Options.ObservationUtc = Filters[9];
        if (Filters[10] == "complete") Options.Completeness = ECompleteness::Complete;
        else if (Filters[10] == "partial") Options.Completeness = ECompleteness::Partial;
        else if (Filters[10].empty() || Filters[10] == "any") Options.Completeness = ECompleteness::Any;
        else return "Use any, complete or partial for completeness.";
        if (!Filters[11].empty() && !Steps(Filters[11], Options))
            return "Enter 2 to 12 steps, e.g. level_started > level_failed[reason=fall].";
        if (!Filters[12].empty())
        {
            const auto& Value = Filters[12];
            std::int64_t Limit = 0;
            const auto* End = Value.data() + Value.size();
            const auto Parsed = std::from_chars(Value.data(), End, Limit);
            if (Parsed.ec != std::errc{} || Parsed.ptr != End || Limit < 1)
                return "Use positive whole milliseconds for the funnel time limit.";
            Options.FunnelLimitMs = Limit;
        }
        return {};
    }

    FDashboard BuildDashboard(std::shared_ptr<const FDataset> Input, const FFilters& Filters,
                              const std::atomic<bool>& Stop)
    {
        using namespace DashboardPrivate;
        FDashboard D;
        D.Input = std::move(Input);
        D.Filters = Filters;
        FReportOptions Options;
        D.Error = ParseFilters(Filters, Options);
        if (!D.Error.empty() || Stop.load()) return D;
        Options.Coverage = D.Input->Coverage;
        const auto& Data = D.Input->Snapshot;
        D.Report = MakeReport(Data, Options);
        const auto& R = D.Report;
        if (!R.Error.empty() || Stop.load())
        {
            D.Error = R.Error;
            return D;
        }
        D.Filters[0] = R.Options.ProjectId;
        if (!Filters[2].empty())
        {
            Options.ProjectId = D.Filters[0];
            D.Comparison = CompareBuilds(Data, Options, Filters[1], Filters[2]);
            if (D.Comparison->bIncompatible || !D.Comparison->A.Error.empty() || !D.Comparison->B.Error.empty())
            {
                D.Error = "Check the mapping version and build filters.";
                return D;
            }
        }
        for (std::size_t I = 0; I < D.Filters.size(); ++I)
            if (!D.Filters[I].empty()) D.Scope += std::string(FilterNames[I]) + " " + D.Filters[I] + "   /   ";
        D.Scope += std::to_string(R.Events) + " events   /   " + std::to_string(R.Sessions) + " sessions";
        if (!R.ObservedThroughUtc.empty()) D.Scope += "   /   Observed through " + R.ObservedThroughUtc;
        if (Stop.load()) return D;
        Overview(D);
        if (Stop.load()) return D;
        Progression(D);
        if (Stop.load()) return D;
        Funnels(D);
        Economy(D);
        Compare(D);
        for (auto& Rows : D.Tables)
        {
            if (Stop.load()) return D;
            for (auto& Row : Rows) FinishRow(Row);
        }
        return D;
    }
}
