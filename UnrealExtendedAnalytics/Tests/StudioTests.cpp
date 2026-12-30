// Copyright Moon Punch Games. All Rights Reserved.
#include "EADashboard.h"
#include "EAExport.h"
#include "EAIndex.h"
#include "EASessionImport.h"
#include "Recording/EAJournal.h"

#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#if defined(__linux__)
#include <sys/resource.h>
#elif defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace
{
    using namespace ExtendedAnalytics;
    namespace FS = std::filesystem;
    using FClock = std::chrono::steady_clock;
    const std::atomic<bool> Running{false};
    const std::string Seed = "SHOULD_NEVER_LEAVE_THE_EVENT";
    const std::string Time = "2026-12-30T10:00:00.000Z";

    std::string Bytes(const FS::path& File)
    {
        std::ifstream Input(File, std::ios::binary);
        assert(Input);
        return {std::istreambuf_iterator<char>(Input), {}};
    }

    std::shared_ptr<FDataset> Read(const std::string& Text)
    {
        FSessionImport Import({});
        assert(Import.Feed(Text));
        auto Data = std::make_shared<FDataset>();
        Data->Snapshot = Import.Finish(true);
        Data->Inventory = DescribeInput(Data->Snapshot);
        return Data;
    }

    std::shared_ptr<FDataset> Index(const FS::path& Root, EIndexAction Action, const FSnapshot* Preview = nullptr)
    {
        auto Result = RunIndex({Action, Root.string(), {}, {}}, {}, Running, Preview);
        assert(Result.Status == EIndexStatus::Ok);
        auto Data = std::make_shared<FDataset>();
        Data->Snapshot = std::move(Result.Data);
        Data->Inventory = DescribeInput(Data->Snapshot);
        Data->bLibrary = true;
        for (const auto& [Id, C] : Result.Coverage) Data->Coverage[Id] = {C.ElapsedMs, C.Dropped, true};
        return Data;
    }

    void Acceptance(const FS::path& Root)
    {
        auto Data = Read(Bytes("Resources/Samples/Acceptance.jsonl"));
        assert(Data->Snapshot.Accepted == 21 && Data->Inventory.Builds.size() == 2);
        const auto All = BuildDashboard(Data, {}, Running);
        assert(All.Error.empty() && All.Report.Events == 21 && All.Report.Sessions == 4);
        const auto& Failures = All.Tables[0][4];
        assert(Failures.Label == "Failure rate" && Failures.Windows == std::vector<std::size_t>({0, 1}));
        assert(Failures.Hits.size() == 4); // Both the start and the failure for each.
        for (const auto& Table : All.Tables)
            for (const auto& Row : Table)
                for (const auto& [Window, Event] : Row.Hits)
                {
                    assert(Window < Data->Snapshot.Windows.size() && Event < Data->Snapshot.Windows[Window].Events.size());
                    assert(std::binary_search(Row.Windows.begin(), Row.Windows.end(), Window));
                }
        // A large window is searched in slices. No previous matches can bleed into a replacement query.
        FTimelineScan Scan;
        assert(!Scan.Advance(All, 0, &Failures, 1) && Scan.Matches == std::vector<std::int32_t>{1});
        assert(Scan.Advance(All, 0, &Failures, 1) && Scan.Matches == std::vector<std::int32_t>({1, 2}));
        Scan = {};
        Scan.bFailuresOnly = true;
        Scan.Term = "timeout";
        assert(Scan.Advance(All, 1, &Failures, 2) && Scan.Matches == std::vector<std::int32_t>{2});
        Scan = {};
        Scan.bFullWindow = true;
        Scan.Attempt = "a2";
        Scan.Level = "harbor";
        assert(!Scan.Advance(All, 0, &Failures, 4));
        assert(Scan.Advance(All, 0, &Failures, 4) && Scan.Matches == std::vector<std::int32_t>({3, 4}));
        const auto& Progression = All.Tables[2];
        assert(Progression.size() >= 5 && Progression[1].Hits.size() == 4 && Progression[2].Hits.size() == 4 &&
            Progression[3].Hits.size() == 1 && Progression[4].Hits.size() == 2);
        const auto Csv = ExportCsv(All.Report);
        assert(Csv.Error.empty() && Csv.Rows);
        const auto Accepted = Index(Root, EIndexAction::Accept, &Data->Snapshot);
        for (auto Snapshot : {Accepted, Index(Root, EIndexAction::Query), Index(Root, EIndexAction::Rebuild)})
        {
            auto Rebuilt = BuildDashboard(Snapshot, {}, Running);
            assert(ExportCsv(Rebuilt.Report).Text == Csv.Text);
            assert(Rebuilt.Tables[0][4].Windows == Failures.Windows);
        }

        FFilters Scope{};
        Scope[1] = "A";
        Scope[2] = "B";
        Scope[11] = "level_started[level=harbor] > level_failed[reason=fall]";
        Scope[12] = "30000";
        auto Selected = BuildDashboard(Accepted, Scope, Running);
        assert(Selected.Error.empty() && Selected.Comparison && Selected.Report.Sessions == 2);
        assert(Selected.Comparison->A.Counts.Started == 3 && Selected.Comparison->B.Counts.Started == 2);
        assert(Selected.Tables[5].size() == 3 && Selected.Tables[5].back().Detail.find("+16.7 pp") != std::string::npos);
        Scan = {};
        assert(Scan.Advance(Selected, 2, nullptr, 50) && Scan.Matches.empty());
        assert(Scan.Advance(Selected, 0, nullptr, 50) && Scan.Matches.size() == 8);
        assert(Selected.Report.Funnel[1].Reached == 1 && Selected.Tables[3].back().Hits.size() == 2);
        assert(ExportCsv(Selected.Report).Text.find("reason=fall") != std::string::npos);
        auto Filtered = ExportJsonl(Accepted->Snapshot, Selected.Report);
        const auto Twice = Read(Filtered.Text + Filtered.Text);
        assert(Filtered.Error.empty() && Twice->Snapshot.Duplicates == Filtered.Rows);
        const auto Next = Index(Root, EIndexAction::Accept, &Twice->Snapshot);
        assert(ExportCsv(BuildDashboard(Next, {}, Running).Report).Text == Csv.Text);
        assert(ExportCsv(BuildDashboard(Twice, Scope, Running).Report).Text == ExportCsv(Selected.Report).Text);
        for (const auto* Invalid : {"a > ", "> a", "a[foo=] > b", "a[x=b,x=c] > b", "a[key] > b"})
        {
            Scope[11] = Invalid;
            assert(!BuildDashboard(Data, Scope, Running).Error.empty());
        }
        Scope = {};
        Scope[10] = "partial";
        assert(BuildDashboard(Data, Scope, Running).Report.Sessions == 1);
        Scope[10] = "complete";
        assert(BuildDashboard(Data, Scope, Running).Report.Sessions == 3);
        Scope[12] = "1.5";
        assert(!BuildDashboard(Data, Scope, Running).Error.empty());
        assert(!BuildDashboard(Data, {}, std::atomic<bool>{true}).Report.Events);
    }

    EARecording::FConfig Policy(const FS::path& Root)
    {
        EARecording::FConfig C;
        C.Root = Root;
        C.Project = "demo";
        C.Session = "aaaa1111-1111-4111-8111-111111111111";
        C.Capture = "bbbb1111-1111-4111-8111-111111111111";
        C.StartedUtc = Time;
        C.Build = "A";
        C.Platform = "Linux";
        C.Environment = "playtest";
        return C;
    }

    void Privacy(const FS::path& Root)
    {
        const auto C = Policy(Root);
        EARecording::FJournal Journal(C);
        const auto Last = INT64_MAX;
        assert(Journal.Enqueue({Last, Time, "level_failed", {{"attempt_id","a1"}, {"level","pier"}, {"reason","fall"},
            {"receipt",Seed}, {"userId",Seed}, {"token",Seed}}}));
        assert(Journal.Enqueue({Last - 1, Time, "level_started", {{"attempt_id","a1"}, {"level","pier"}, {"free_text",Seed}}}));
        Journal.Pump();
        assert(Index(Root, EIndexAction::Query)->Snapshot.Windows.empty()); // Live tails remain private.
        Journal.Stop(Time);
        Journal.Pump();
        assert(Journal.Snapshot().Phase == EARecording::EPhase::Sealed);
        const auto Stored = Index(Root, EIndexAction::Rebuild);
        assert(Stored->Coverage.size() == 1 && Stored->Snapshot.Windows.size() == 1);
        const auto Dashboard = BuildDashboard(Stored, {}, Running);
        assert(Dashboard.Report.Counts.Failed == 1 && Dashboard.Report.Counts.Started == 1);
        const auto Versioned = ExportJsonl(Stored->Snapshot, Dashboard.Report);
        assert(Versioned.Error.empty() && Versioned.Rows == 2 && Versioned.Text.find(Seed) == std::string::npos);
        assert(ExportCsv(Dashboard.Report).Text.find(Seed) == std::string::npos);
        const auto Reloaded = Read(Versioned.Text);
        assert(Reloaded->Snapshot.Windows[0].Events[1].Sequence == Last);
        assert(Index(Root, EIndexAction::Accept, &Reloaded->Snapshot)->Snapshot.Accepted == 2);
        for (const auto& Entry : FS::recursive_directory_iterator(Root))
            if (Entry.is_regular_file()) assert(Bytes(Entry.path()).find(Seed) == std::string::npos);

        auto Erased = RunIndex({EIndexAction::EraseSession, Root.string(), C.Project, C.Session}, {}, Running);
        assert(Erased.Status == EIndexStatus::Ok && Erased.Data.Accepted == 0);
        assert(Index(Root, EIndexAction::Rebuild)->Snapshot.Windows.empty());
        assert(RunIndex({EIndexAction::Accept, Root.string(), {}, {}}, {}, Running, &Reloaded->Snapshot).Status ==
            EIndexStatus::Erased);
    }

    double Ms(FClock::time_point Start)
    {
        return std::chrono::duration<double, std::milli>(FClock::now() - Start).count();
    }

    double P95(std::vector<double> Samples)
    {
        std::sort(Samples.begin(), Samples.end());
        return Samples[(Samples.size() * 95 + 99) / 100 - 1];
    }

    void Measure(const FS::path& Root)
    {
        auto C = Policy(Root);
        C.QueueCount = 4096;
        C.QueueBytes = 8 << 20;
        EARecording::FJournal Journal(C);
        std::size_t Peak = 0;
        std::vector<double> Batches, Filters;
        std::thread Consumer([&]()
        {
            while (Journal.Snapshot().Pending())
            {
                Journal.Pump();
                if (!Journal.Snapshot().Queued) std::this_thread::yield();
            }
        });
        constexpr int Rows = 100000;
        for (int I = 0; I < Rows; I += 50)
        {
            while (Journal.Snapshot().Queued > C.QueueCount - 50) std::this_thread::yield();
            auto Begin = FClock::now();
            for (int N = I; N < I + 50; ++N)
                assert(Journal.Enqueue({N + 1, Time, "design_event", {{"category","hud"}, {"action","hint"},
                    {"unit","count"}, {"level", N % 2 ? "pier" : "harbor"}, {"value","1"}}}));
            Batches.push_back(Ms(Begin));
            Peak = std::max(Peak, Journal.Snapshot().Queued);
        }
        Journal.Stop(Time);
        Consumer.join();
        auto Status = Journal.Snapshot();
        assert(Status.Phase == EARecording::EPhase::Sealed && Status.Recorded == Rows && !Status.Dropped);
        std::uintmax_t Disk = 0;
        for (const auto& File : FS::recursive_directory_iterator(Root))
            if (File.is_regular_file()) Disk += File.file_size();
        auto Begin = FClock::now();
        auto Data = Index(Root, EIndexAction::Rebuild);
        const auto IndexMs = Ms(Begin);
        assert(Data->Snapshot.Accepted == Rows);
        Begin = FClock::now();
        assert(Index(Root, EIndexAction::Query)->Snapshot.Accepted == Rows);
        const auto OpenMs = Ms(Begin);
        for (int I = 0; I < 21; ++I)
        {
            FFilters Active{};
            if (I % 2) Active[6] = "pier";
            Begin = FClock::now();
            auto View = BuildDashboard(Data, Active, Running);
            assert(View.Report.Events == (I % 2 ? Rows / 2 : Rows));
            if (I) Filters.push_back(Ms(Begin));
        }
        std::atomic<bool> Cancel{false};
        std::thread Interrupted([&]()
        {
            const auto Result = RunIndex({EIndexAction::Rebuild, Root.string(), {}, {}}, {}, Cancel);
            assert(Result.Status == EIndexStatus::Cancelled && Result.Data.Windows.empty());
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        Begin = FClock::now();
        Cancel.store(true);
        Interrupted.join();
        const auto CancelMs = Ms(Begin);
        std::cout << "Portable benchmark, rows " << Rows << ", journal bytes " << Disk << ", peak observed queue "
            << Peak << ", drops " << Status.Dropped << ", enqueue p95 ms/50 " << P95(Batches) << ", rebuild ms "
            << IndexMs << ", verified reopen ms " << OpenMs << ", warm dashboard p95 ms " << P95(Filters)
            << ", worker cancellation ms " << CancelMs;
#if defined(__linux__)
        struct rusage Usage{};
        if (!getrusage(RUSAGE_SELF, &Usage)) std::cout << ", peak RSS KiB " << Usage.ru_maxrss;
#elif defined(_WIN32)
        PROCESS_MEMORY_COUNTERS Usage{};
        if (GetProcessMemoryInfo(GetCurrentProcess(), &Usage, sizeof(Usage)))
            std::cout << ", peak working set KiB " << Usage.PeakWorkingSetSize / 1024;
#endif
        std::cout << '\n';
    }
}

int main(int Argc, char** Argv)
{
    auto Root = FS::temp_directory_path() / ("ea-integration-" + std::to_string(FClock::now().time_since_epoch().count()));
    assert(FS::create_directory(Root));
    Acceptance(Root / "library");
    Privacy(Root / "privacy");
    if (Argc == 2 && std::string_view(Argv[1]) == "--benchmark") Measure(Root / "performance");
    FS::remove_all(Root);
    std::cout << "Dashboard, journal, index, scoped export and erasure integration passed.\n";
}
