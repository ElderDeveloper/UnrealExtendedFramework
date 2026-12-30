// Copyright Moon Punch Games. All Rights Reserved.
#include "EAReports.h"

#include <algorithm>
#include <charconv>
#include <compare>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <tuple>

namespace ExtendedAnalytics::ReportPrivate
{
    static std::optional<double> Rate(std::size_t Numerator, std::size_t Denominator)
    {
        if (!Denominator) return {};
        return static_cast<double>(Numerator) / static_cast<double>(Denominator);
    }

    // UTC seconds from 0001-01-01 and nanoseconds within the second. This avoids both
    // time_t's range and lexicographical ordering mistakes with different fraction lengths.
    struct FStamp
    {
        std::int64_t Seconds = 0;
        int Fraction = 0;
        auto operator<=>(const FStamp&) const = default;
    };

    static bool ParseUtc(std::string_view Text, FStamp& Out, bool bAllowDay)
    {
        const bool bDay = Text.size() == 10 && bAllowDay;
        if (!bDay && (Text.size() < 20 || Text.size() > 30 || Text.back() != 'Z')) return false;
        constexpr std::string_view Mask = "0000-00-00T00:00:00";
        for (std::size_t I = 0; I < (bDay ? 10 : Mask.size()); ++I)
        {
            if (Mask[I] == '0' ? (Text[I] < '0' || Text[I] > '9') : Text[I] != Mask[I]) return false;
        }
        const auto Pair = [Text](int I) { return (Text[I] - '0') * 10 + Text[I + 1] - '0'; };
        const int Year = Pair(0) * 100 + Pair(2), Month = Pair(5), Day = Pair(8);
        const bool Leap = Year % 4 == 0 && (Year % 100 != 0 || Year % 400 == 0);
        const int Days[] = {31, Leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (!Year || Month < 1 || Month > 12 || Day < 1 || Day > Days[Month - 1]) return false;
        const int Past = Year - 1;
        std::int64_t Count = 365 * Past + Past / 4 - Past / 100 + Past / 400 + Day - 1;
        for (int I = 1; I < Month; ++I) Count += Days[I - 1];
        Out = {Count * 86400, 0};
        if (bDay) return true;
        if (Pair(11) > 23 || Pair(14) > 59 || Pair(17) > 59) return false;
        Out.Seconds += Pair(11) * 3600 + Pair(14) * 60 + Pair(17);
        if (Text.size() == 20) return true;
        if (Text.size() < 22 || Text[19] != '.') return false;
        int Factor = 100000000;
        for (std::size_t I = 20; I + 1 < Text.size(); ++I)
        {
            if (Text[I] < '0' || Text[I] > '9') return false;
            Out.Fraction += Factor * (Text[I] - '0');
            Factor /= 10;
        }
        return true;
    }

    struct FBounds
    {
        FStamp From, To{std::numeric_limits<std::int64_t>::max(), 0}, Cutoff = To;
        bool InRange(FStamp Time) const { return Time >= From && Time < To && Time <= Cutoff; }
        bool Parse(const FReportOptions& O)
        {
            return (O.FromUtc.empty() || ParseUtc(O.FromUtc, From, true)) &&
                (O.ToUtc.empty() || ParseUtc(O.ToUtc, To, true)) &&
                (O.ObservationUtc.empty() || ParseUtc(O.ObservationUtc, Cutoff, true)) &&
                From < To && From <= Cutoff;
        }
    };

    static std::string_view Field(const FEvent& Row, const std::string& Key)
    {
        const auto At = Row.Attributes.find(Key);
        return At == Row.Attributes.end() ? std::string_view{} : std::string_view(At->second);
    }

    static std::optional<std::int64_t> Natural(std::string_view Text)
    {
        if (Text.empty() || Text.front() < '0' || Text.front() > '9' ||
            (Text.size() > 1 && Text.front() == '0')) return {};
        std::int64_t Number = 0;
        const char* End = Text.data() + Text.size();
        const auto Result = std::from_chars(Text.data(), End, Number);
        if (Result.ec != std::errc{} || Result.ptr != End) return {};
        return Number;
    }

    static bool Matches(const FEvent& Row, const FReportOptions& O)
    {
        return (O.Build.empty() || O.Build == Row.Build) &&
               (O.Environment.empty() || O.Environment == Row.Environment) &&
               (O.Platform.empty() || O.Platform == Row.Platform);
    }

    static bool InScope(const FEvent& Row, const FReportOptions& O)
    {
        return (O.Level.empty() || O.Level == Field(Row, "level")) &&
               (O.Map.empty() || O.Map == Field(Row, "map"));
    }

    static bool Within(FStamp Start, FStamp End, std::int64_t LimitMs)
    {
        const auto DeltaMs = (End.Seconds - Start.Seconds) * 1000;
        const int Fraction = End.Fraction - Start.Fraction;
        // Round a positive sub-millisecond remainder up for the inclusive limit.
        return End >= Start && DeltaMs + (Fraction + (Fraction > 0 ? 999999 : 0)) / 1000000 <= LimitMs;
    }

    // One latest candidate per prefix dominates older starts for any future step
    // under a total elapsed-time limit. Descending updates prohibit reusing a row.
    class FFunnelMatcher
    {
    public:
        explicit FFunnelMatcher(const FReportOptions& Options) : Spec(Options), Paths(Spec.Funnel.size()) {}

        void ClockReset()
        {
            for (auto& Path : Paths) Path.clear();
        }

        void Observe(const FEvent& Row, std::size_t Index, const std::vector<FStamp>& Times, bool bEntry)
        {
            for (std::size_t N = Paths.size(); N > 0; --N)
            {
                const auto& Step = Spec.Funnel[N - 1];
                if (Row.Name != Step.Name || (N == 1 && !bEntry)) continue;
                if (!std::all_of(Step.Conditions.begin(), Step.Conditions.end(), [&](const auto& Condition)
                    { return Field(Row, Condition.first) == Condition.second; })) continue;
                auto& Path = Paths[N - 1];
                if (N == 1) Path.clear();
                else
                {
                    const auto& Before = Paths[N - 2];
                    if (Before.empty()) continue;
                    if (Spec.FunnelLimitMs && !Within(Times[Before.front()], Times[Index], *Spec.FunnelLimitMs))
                        continue;
                    Path = Before;
                }
                Path.push_back(Index);
                if (N > Best.size()) Best = Path;
            }
        }

        std::vector<std::size_t> Best;

    private:
        const FReportOptions& Spec;
        std::vector<std::vector<std::size_t>> Paths;
    };

    static void Tally(FCounts& Counts, const FAttempt& Attempt)
    {
        ++Counts.Started;
        if (Attempt.bRetry) ++Counts.Retries;
        if (Attempt.Outcome == EOutcome::Completed) ++Counts.Completed;
        else if (Attempt.Outcome == EOutcome::Failed) ++Counts.Failed;
        else ++Counts.Unfinished;
    }

    static void AppendUnique(std::vector<std::size_t>& Windows, std::size_t Index)
    {
        if (Windows.empty() || Windows.back() != Index) Windows.push_back(Index);
    }

    static void AddUnits(FFlow& Flow, bool bSource, std::int64_t Amount)
    {
        auto& Bucket = bSource ? Flow.Sources : Flow.Sinks;
        if (Flow.bOverflow) return;
        if (Bucket > std::numeric_limits<std::int64_t>::max() - Amount)
        {
            Flow = {0, 0, 0, true};
            return;
        }
        Bucket += Amount;
        Flow.Net = Flow.Sources - Flow.Sinks;
    }

    using FEconomy = std::map<std::pair<std::string, std::int64_t>, FEconomyReport>;

    static void Resource(const FEvent& Row, std::size_t W, std::size_t I, FEconomy& Groups, FReport& Report)
    {
        const auto Currency = Field(Row, "currency");
        const auto Reason = Field(Row, "reason");
        const auto Amount = Natural(Field(Row, "amount"));
        const auto Scale = Natural(Field(Row, "scale"));
        if (Currency.empty() || Reason.empty() || !Amount || !*Amount || !Scale || *Scale > 18)
        {
            ++Report.InvalidResources;
            return;
        }
        auto& Group = Groups[{std::string(Currency), *Scale}];
        Group.Currency = Currency;
        Group.Scale = *Scale;
        Group.Rows.emplace_back(W, I);
        AppendUnique(Group.WindowIndices, W);
        const bool bSource = Row.Name == "resource_source";
        AddUnits(Group.Total, bSource, *Amount);
        AddUnits(Group.Reasons[std::string(Reason)], bSource, *Amount);
    }

    struct FAttemptState
    {
        bool bTerminal = false;
        std::optional<std::size_t> Index;
    };

    class FAttemptTracker
    {
    public:
        void Observe(const FEvent& Row, std::size_t I, bool bEntry, FReport& Result, FWindowReport& Window)
        {
            const bool bStart = Row.Name == "level_started";
            const bool bWin = Row.Name == "level_completed";
            if (!bStart && !bWin && Row.Name != "level_failed") return;
            const auto Level = Field(Row, "level"), Id = Field(Row, "attempt_id");
            if (Level.empty() || Id.empty())
            {
                if (bEntry) ++Result.MissingKeys;
                return;
            }
            const auto Key = std::make_pair(Level, Id);
            if (bStart)
            {
                const auto [Slot, bNew] = Seen.try_emplace(Key);
                if (!bNew)
                {
                    if (bEntry) ++Result.DuplicateStarts;
                    return;
                }
                const bool bRetry = Retry.erase(Level) != 0;
                if (!bEntry) return;
                Slot->second.Index = Result.Attempts.size();
                Window.AttemptIndices.push_back(*Slot->second.Index);
                auto& NewAttempt = Result.Attempts.emplace_back();
                NewAttempt.Level = Level;
                NewAttempt.StartIndex = I;
                NewAttempt.WindowIndex = Window.WindowIndex;
                NewAttempt.bRetry = bRetry;
                return;
            }
            auto Match = Seen.find(Key);
            if (Match == Seen.end())
            {
                if (bEntry) ++Result.OrphanTerminals;
                return;
            }
            auto& State = Match->second;
            if (State.bTerminal)
            {
                if (State.Index || bEntry) ++Result.ConflictingTerminals;
                return;
            }
            State.bTerminal = true;
            if (!bWin) Retry.insert(Level);
            else Retry.erase(Level);
            if (!State.Index) return;
            auto& Attempt = Result.Attempts[*State.Index];
            Attempt.TerminalIndex = I;
            Attempt.Outcome = bWin ? EOutcome::Completed : EOutcome::Failed;
            if (!bWin) Attempt.Reason = Field(Row, "reason");
            Attempt.DurationMs = Natural(Field(Row, "duration_ms"));
        }

    private:
        std::map<std::pair<std::string_view, std::string_view>, FAttemptState> Seen;
        std::set<std::string_view> Retry;
    };

    struct FLevelAccum
    {
        FLevelReport Level;
        long double MeasuredMs = 0;
        std::size_t Measured = 0;
    };

    static void AddAttempt(const FSnapshot& Data, std::size_t Index, FReport& Report,
                           std::map<std::string, FLevelAccum>& Levels)
    {
        const auto& Attempt = Report.Attempts[Index];
        const auto& Start = Data.Windows[Attempt.WindowIndex].Events[Attempt.StartIndex];
        auto& Accum = Levels[Attempt.Level];
        auto& Level = Accum.Level;
        Level.Level = Attempt.Level;
        Level.AttemptIndices.push_back(Index);
        AppendUnique(Level.WindowIndices, Attempt.WindowIndex);
        Tally(Level.Counts, Attempt);
        Tally(Report.Daily[Start.Timestamp.substr(0, 10)], Attempt);
        Tally(Report.Counts, Attempt);
        if (Attempt.Outcome == EOutcome::Failed)
            Level.FailuresByReason[Attempt.Reason].push_back(Index);
        if (Attempt.Outcome == EOutcome::Completed && Attempt.DurationMs)
        {
            Accum.MeasuredMs += *Attempt.DurationMs;
            ++Accum.Measured;
        }
    }

    static bool HigherFailure(const FLevelReport& A, const FLevelReport& B)
    {
        const auto Left = A.Counts.FailureRate(), Right = B.Counts.FailureRate();
        if (Left != Right) return Left > Right;
        return A.Level < B.Level;
    }

    static FReport Failure(const char* Reason)
    {
        FReport Empty;
        Empty.Error = Reason;
        return Empty;
    }
}

namespace ExtendedAnalytics
{
    std::optional<double> FCounts::WinRate() const { return ReportPrivate::Rate(Completed, Resolved()); }
    std::optional<double> FCounts::FailureRate() const { return ReportPrivate::Rate(Failed, Resolved()); }
    std::optional<double> FCounts::CompletionRate() const { return ReportPrivate::Rate(Completed, Started); }

    FReport MakeReport(const FSnapshot& Data, const FReportOptions& Options)
    {
        using namespace ReportPrivate;
        if (Data.bLimitReached) return Failure("Selection exceeds the import limit");
        FBounds Bounds;
        if (!Bounds.Parse(Options)) return Failure("Invalid UTC interval or observation cutoff");
        if (Options.Funnel.size() > 32 || (Options.FunnelLimitMs && *Options.FunnelLimitMs < 0))
            return Failure("Invalid funnel length or time limit");
        FReport Report;
        for (const auto& Step : Options.Funnel)
        {
            if (Step.Name.empty() || Step.Name.size() > 128 || Step.Conditions.size() > 16)
                return Failure("Invalid funnel step");
            for (const auto& [Key, Value] : Step.Conditions)
                if (Key.empty() || Key.size() > 128 || Value.empty() || Value.size() > 64)
                    return Failure("Invalid funnel condition");
            Report.Funnel.emplace_back().Name = Step.Name;
        }
        Report.Options = Options;
        auto& Project = Report.Options.ProjectId;
        if (Project.empty())
            for (const auto& Window : Data.Windows)
                if (Project.empty() || Project > Window.ProjectId) Project = Window.ProjectId;

        std::map<std::string_view, std::size_t> WindowCount, CaptureCount;
        for (const auto& Window : Data.Windows)
        {
            if (Window.ProjectId == Project) ++WindowCount[Window.SessionId];
            ++CaptureCount[Window.CaptureId];
        }

        FEconomy Groups;
        std::map<std::string, FLevelAccum> Levels;
        std::set<std::string_view> Seen, Started, Ended;
        FStamp Earliest{}, Latest{}, Through{};
        std::vector<std::int64_t> Durations;
        long double Seconds = 0;
        std::vector<FStamp> Times;
        for (std::size_t W = 0; W < Data.Windows.size(); ++W)
        {
            const auto& Window = Data.Windows[W];
            if (Window.ProjectId != Project || Window.Events.empty()) continue;
            const auto& Rows = Window.Events;
            const auto& First = Rows.front();
            const auto& Last = Rows.back();
            const auto Coverage = Options.Coverage.find(Window.CaptureId);
            const bool bManifest = !Window.bLegacy && Coverage != Options.Coverage.end() &&
                CaptureCount[Window.CaptureId] == 1;
            Times.resize(Rows.size());
            std::size_t Starts = 0, Ends = 0, Gaps = 0;
            bool bVisible = false, bClipped = false, bSameLabels = true;
            for (std::size_t I = 0; I < Rows.size(); ++I)
            {
                const auto& Row = Rows[I];
                if (Row.Sequence <= 0 || (I && Row.Sequence <= Rows[I - 1].Sequence) ||
                    Row.ProjectId != Project || Row.SessionId != Window.SessionId ||
                    Row.CaptureId != Window.CaptureId || Row.bLegacy != Window.bLegacy ||
                    !ParseUtc(Row.Timestamp, Times[I], false))
                    return Failure("Invalid snapshot identity, sequence order or timestamp");
                if (I && Row.Sequence - Rows[I - 1].Sequence > 1) ++Gaps;
                if (Row.Name == "session_start") ++Starts;
                if (Row.Name == "session_end") ++Ends;
                if (Row.Build != First.Build || Row.Environment != First.Environment ||
                    Row.Platform != First.Platform) bSameLabels = false;
                if (Times[I] > Bounds.Cutoff) bClipped = true;
                if (Matches(Row, Options) && Bounds.InRange(Times[I]) && InScope(Row, Options)) bVisible = true;
            }
            if (!bVisible) continue;
            const bool bMarkers = Starts == 1 && Ends == 1 && First.Name == "session_start" &&
                Last.Name == "session_end" && First.Sequence == 1 && !Gaps;
            const bool bSealed = Coverage != Options.Coverage.end() ?
                bManifest && Coverage->second.bSealed && !Coverage->second.Dropped && Coverage->second.ElapsedMs >= 0 :
                bMarkers && !Data.bDeferredTail;
            FWindowReport Result;
            Result.WindowIndex = W;
            Result.bComplete = !Window.bLegacy && bSealed && !bClipped && bSameLabels;
            if ((Options.Completeness == ECompleteness::Complete && !Result.bComplete) ||
                (Options.Completeness == ECompleteness::Partial && Result.bComplete)) continue;

            if (bManifest)
            {
                if (Coverage->second.ElapsedMs >= 0 && !bClipped)
                    Result.CaptureMs = Coverage->second.ElapsedMs;
                if (Coverage->second.Dropped > std::numeric_limits<std::size_t>::max() - Report.Dropped)
                    return Failure("Dropped-event count exceeds the supported range");
                Report.Dropped += Coverage->second.Dropped;
            }
            if (!Result.bComplete) ++Report.PartialWindows;
            if (Result.bComplete && bMarkers && WindowCount[Window.SessionId] == 1 && Bounds.InRange(Times.front()))
            {
                Result.FullSessionSeconds = Natural(Field(Last, "durationSeconds"));
                if (Result.FullSessionSeconds)
                {
                    Durations.push_back(*Result.FullSessionSeconds);
                    Seconds += *Result.FullSessionSeconds;
                }
            }

            Seen.insert(Window.SessionId);
            Report.WindowIndices.push_back(W);
            Report.Gaps += Gaps;
            const bool bFunnel = !Options.Funnel.empty() && !Window.bLegacy && bSameLabels;
            if (!Options.Funnel.empty() && Window.bLegacy) ++Report.ExcludedLegacyFunnels;
            FFunnelMatcher Matcher(Options);
            FAttemptTracker Tracker;
            for (std::size_t I = 0; I < Rows.size(); ++I)
            {
                const auto& Row = Rows[I];
                if (I && Times[I] < Times[I - 1])
                {
                    Matcher.ClockReset();
                    Result.bClockReversed = true;
                    ++Report.ClockReversals;
                }
                if (!Matches(Row, Options) || Times[I] > Bounds.Cutoff) continue;
                if (Report.ObservedThroughUtc.empty() || Times[I] > Through)
                {
                    Through = Times[I];
                    Report.ObservedThroughUtc = Row.Timestamp;
                }
                const bool bScope = InScope(Row, Options);
                const bool bEntry = bScope && Bounds.InRange(Times[I]);
                if (bEntry)
                {
                    if (!Report.Events || Times[I] < Earliest)
                    {
                        Earliest = Times[I];
                        Report.FirstUtc = Row.Timestamp;
                    }
                    if (!Report.Events || Times[I] > Latest)
                    {
                        Latest = Times[I];
                        Report.LastUtc = Row.Timestamp;
                    }
                    ++Report.Events;
                    Result.EventIndices.push_back(I);
                    if (Row.Name == "session_start") Started.insert(Window.SessionId);
                    if (Row.Name == "session_end") Ended.insert(Window.SessionId);
                    if (Row.Name == "resource_source" || Row.Name == "resource_sink")
                        Resource(Row, W, I, Groups, Report);
                }
                Tracker.Observe(Row, I, bEntry, Report, Result);
                if (bFunnel && bScope) Matcher.Observe(Row, I, Times, bEntry);
            }
            if (!Result.bClockReversed)
            {
                const auto& Start = Times[Result.EventIndices.front()];
                const auto& End = Times[Result.EventIndices.back()];
                Result.ObservedSpanSeconds = static_cast<double>(End.Seconds - Start.Seconds) +
                    (End.Fraction - Start.Fraction) * 1e-9;
            }
            Result.FunnelMatches = std::move(Matcher.Best);
            for (std::size_t N = 0; N < Result.FunnelMatches.size(); ++N)
            {
                auto& Step = Report.Funnel[N];
                ++Step.Reached;
                Step.WindowIndices.push_back(W);
                if (N + 1 == Result.FunnelMatches.size() && N + 1 < Report.Funnel.size())
                    Step.StoppedHere.push_back(W);
            }
            Report.Windows.push_back(std::move(Result));
        }
        if (!Options.ObservationUtc.empty()) Report.ObservedThroughUtc = Options.ObservationUtc;
        Report.Sessions = Seen.size();
        Report.StartedSessions = Started.size();
        Report.EndedSessions = Ended.size();
        Report.CompleteSessions = Durations.size();
        if (!Durations.empty())
        {
            std::sort(Durations.begin(), Durations.end());
            Report.MeanSeconds = static_cast<double>(Seconds / Durations.size());
            const auto N = Durations.size();
            Report.MedianSeconds = static_cast<double>(Durations[(N - 1) / 2]) * 0.5 +
                                   static_cast<double>(Durations[N / 2]) * 0.5;
        }
        for (std::size_t I = 0; I < Report.Attempts.size(); ++I)
            AddAttempt(Data, I, Report, Levels);
        for (auto& [Key, Accum] : Levels)
        {
            auto& Level = Accum.Level;
            Level.bSmallSample = Level.Counts.Resolved() < Options.SmallSampleBelow;
            if (Accum.Measured)
                Level.MeanCompletionMs = static_cast<double>(Accum.MeasuredMs / Accum.Measured);
            Report.Levels.push_back(std::move(Level));
        }
        std::sort(Report.Levels.begin(), Report.Levels.end(), HigherFailure);
        for (std::size_t I = 0; I < Report.Funnel.size(); ++I)
        {
            auto& Step = Report.Funnel[I];
            Step.FromFirst = Rate(Step.Reached, Report.Funnel.front().Reached);
            if (I)
            {
                const auto Previous = Report.Funnel[I - 1].Reached;
                Step.FromPrevious = Rate(Step.Reached, Previous);
                Step.DropOff = Previous - Step.Reached;
            }
        }
        std::string Mixed;
        for (auto& [Key, Group] : Groups)
        {
            if (!Report.Economy.empty() && Report.Economy.back().Currency == Group.Currency && Mixed != Group.Currency)
            {
                Mixed = Group.Currency;
                ++Report.MixedScales;
            }
            Report.Economy.push_back(std::move(Group));
        }
        Report.bIncompleteFollowUp = Report.PartialWindows || Report.Counts.Unfinished || Data.bDeferredTail;
        return Report;
    }

    FComparison CompareBuilds(const FSnapshot& Data, const FReportOptions& Shared,
                              const std::string& BuildA, const std::string& BuildB)
    {
        FComparison Result;
        if (BuildA.empty() || BuildB.empty() || BuildA == BuildB)
        {
            Result.bIncompatible = true;
            Result.bEmpty = true;
            return Result;
        }
        FReportOptions Selected = Shared;
        Selected.Build = BuildA;
        Result.A = MakeReport(Data, Selected);
        Selected.Build = BuildB;
        Result.B = MakeReport(Data, Selected);
        const auto& A = Result.A;
        const auto& B = Result.B;
        Result.bEmpty = !A.Events || !B.Events;
        Result.bIncompatible = !A.Error.empty() || !B.Error.empty() || Shared.MappingVersion != "1";
        const auto SameTime = [](const auto& Left, const auto& Right)
        {
            ReportPrivate::FStamp L, R;
            return Left == Right || (ReportPrivate::ParseUtc(Left, L, true) &&
                ReportPrivate::ParseUtc(Right, R, true) && L == R);
        };
        Result.bUnequalObservation = !SameTime(A.FirstUtc, B.FirstUtc) || !SameTime(A.ObservedThroughUtc, B.ObservedThroughUtc) ||
            A.bIncompleteFollowUp != B.bIncompleteFollowUp;
        if (!Result.bEmpty && !Result.bIncompatible)
        {
            const auto Points = [](std::optional<double> Before, std::optional<double> After) -> std::optional<double>
            {
                if (!Before || !After) return {};
                return (*After - *Before) * 100.0;
            };
            Result.WinPoints = Points(A.Counts.WinRate(), B.Counts.WinRate());
            Result.FailurePoints = Points(A.Counts.FailureRate(), B.Counts.FailureRate());
            Result.CompletionPoints = Points(A.Counts.CompletionRate(), B.Counts.CompletionRate());
        }
        return Result;
    }
}

namespace ExtendedAnalytics::ReportPrivate
{
    static std::string Number(std::optional<double> Value, const char* Unit, double Multiplier = 1.0)
    {
        if (!Value) return "No data";
        std::ostringstream Out;
        Out.imbue(std::locale::classic());
        Out << std::fixed << std::setprecision(1) << *Value * Multiplier << Unit;
        return Out.str();
    }

    static void Summary(std::ostream& Out, const FCounts& Counts)
    {
        Out << Counts.Started << " starts, " << Counts.Completed << " completed, " << Counts.Failed
            << " failed, " << Counts.Unfinished << " unfinished, " << Counts.Retries << " retries\n"
            << "Win " << Number(Counts.WinRate(), "%", 100) << " and failure "
            << Number(Counts.FailureRate(), "%", 100) << " over " << Counts.Resolved()
            << " resolved. Completion per start " << Number(Counts.CompletionRate(), "%", 100) << "\n";
    }
}

namespace ExtendedAnalytics
{
    std::string DescribeReport(const FReport& Report)
    {
        using namespace ReportPrivate;
        if (!Report.Error.empty()) return Report.Error;
        if (!Report.Events) return "No data for the selected filters.";
        std::ostringstream Out;
        Out.imbue(std::locale::classic());
        Out << "Project " << Report.Options.ProjectId << "   |   " << Report.Events << " events, "
            << Report.Sessions << " observed sessions, " << Report.Windows.size() << " windows\n"
            << Report.StartedSessions << " sessions started, " << Report.EndedSessions << " ended, "
            << Report.PartialWindows << " partial windows\n"
            << "Mean " << Number(Report.MeanSeconds, " s") << ", median "
            << Number(Report.MedianSeconds, " s") << " over " << Report.CompleteSessions << " measured full sessions\n"
            << "Observed through " << Report.ObservedThroughUtc;
        if (Report.bIncompleteFollowUp) Out << "   |   Incomplete follow-up";
        Out << "\n\nProgression\n";
        Summary(Out, Report.Counts);
        const std::size_t Limit = 12;
        for (std::size_t Index = 0; Index < Report.Levels.size() && Index < Limit; ++Index)
        {
            const auto& Level = Report.Levels[Index];
            const auto& Counts = Level.Counts;
            Out << Level.Level << "   " << Number(Counts.FailureRate(), "%", 100) << " failures ("
                << Counts.Failed << "/" << Counts.Resolved() << "), " << Counts.Completed << "/"
                << Counts.Started << " completed, mean completion " << Number(Level.MeanCompletionMs, " ms");
            if (Level.bSmallSample) Out << "   [small sample]";
            Out << "\n";
        }
        if (Report.Levels.size() > Limit) Out << "Showing the first " << Limit << " ranked levels.\n";
        if (!Report.Funnel.empty())
        {
            Out << "\nFunnel   |   Capture windows, increasing sequence, ";
            if (Report.Options.FunnelLimitMs) Out << "within " << *Report.Options.FunnelLimitMs << " ms";
            else Out << "no time limit";
            Out << "\n";
            for (const auto& Step : Report.Funnel)
                Out << Step.Name << "   " << Step.Reached << " reached, " << Step.DropOff << " dropped, "
                    << Number(Step.FromPrevious, "%", 100) << " from previous, "
                    << Number(Step.FromFirst, "%", 100) << " from first\n";
            if (Report.ExcludedLegacyFunnels) Out << Report.ExcludedLegacyFunnels << " unverified legacy windows excluded\n";
        }
        Out << "\nEconomy   |   Base units\n";
        if (Report.Economy.empty()) Out << "No data\n";
        for (std::size_t Index = 0; Index < Report.Economy.size() && Index < Limit; ++Index)
        {
            const auto& Group = Report.Economy[Index];
            Out << Group.Currency << " (scale " << Group.Scale << ")   ";
            if (Group.Total.bOverflow) Out << "Overflow, totals withheld";
            else
            {
                Out << Group.Total.Sources << " in, " << Group.Total.Sinks << " out, net " << Group.Total.Net;
                const auto Top = std::max_element(Group.Reasons.begin(), Group.Reasons.end(), [](const auto& A, const auto& B)
                {
                    const auto Volume = [](const FFlow& F)
                    { return static_cast<std::uint64_t>(F.Sources) + static_cast<std::uint64_t>(F.Sinks); };
                    return Volume(A.second) < Volume(B.second);
                });
                if (Top != Group.Reasons.end()) Out << "   |   Top reason by volume " << Top->first;
            }
            Out << "\n";
        }
        if (Report.Economy.size() > Limit) Out << "Showing the first " << Limit << " currency groups.\n";
        Out << "\n" << Report.MissingKeys << " missing attempt keys, " << Report.DuplicateStarts << " duplicate starts, "
            << Report.OrphanTerminals << " orphan and " << Report.ConflictingTerminals << " conflicting terminals\n"
            << Report.InvalidResources << " invalid resources, " << Report.MixedScales << " currencies with mixed scales\n"
            << Report.Gaps << " sequence gaps, " << Report.ClockReversals << " clock reversals, "
            << Report.Dropped << " known drops";
        return Out.str();
    }

    std::string DescribeComparison(const FComparison& Comparison)
    {
        using namespace ReportPrivate;
        if (Comparison.bIncompatible) return "Select distinct builds and a compatible mapping and filter.";
        if (Comparison.bEmpty) return "No data for one or both builds.";
        std::ostringstream Out;
        Out.imbue(std::locale::classic());
        for (const auto* Group : {&Comparison.A, &Comparison.B})
        {
            Out << "Build " << Group->Options.Build << "   |   " << Group->Sessions << " observed sessions, "
                << Group->FirstUtc << " through " << Group->ObservedThroughUtc;
            if (Group->bIncompleteFollowUp) Out << "   |   Incomplete follow-up";
            Out << "\n";
            Summary(Out, Group->Counts);
        }
        const auto& A = Comparison.A.Counts;
        const auto& B = Comparison.B.Counts;
        Out << "Second minus first   |   " << static_cast<std::int64_t>(B.Started) - static_cast<std::int64_t>(A.Started)
            << " starts, " << static_cast<std::int64_t>(B.Completed) - static_cast<std::int64_t>(A.Completed)
            << " completions\nWin " << Number(Comparison.WinPoints, " pp")
            << ", failure " << Number(Comparison.FailurePoints, " pp")
            << ", completion per start " << Number(Comparison.CompletionPoints, " pp");
        if (Comparison.bUnequalObservation) Out << "\nObservation windows differ.";
        return Out.str();
    }
}
