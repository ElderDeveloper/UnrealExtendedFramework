// Copyright Moon Punch Games. All Rights Reserved.
#include "Recording/EAJournal.h"
#include "EASessionReader.h"

#include <cassert>
#include <cerrno>
#include <condition_variable>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <thread>
#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#endif

using namespace EARecording;
namespace FS = std::filesystem;

static constexpr char Now[] = "2026-12-01T00:00:00.001Z";
static constexpr char Earlier[] = "2026-11-30T23:59:00.001Z";

static std::string Read(const FS::path& File)
{
    std::ifstream Input(File, std::ios::binary);
    assert(Input);
    return {std::istreambuf_iterator<char>(Input), {}};
}

static FConfig Config(const FS::path& Base, int I)
{
    FConfig C;
    C.Root = Base / "UnrealExtendedAnalytics";
    C.Project = "test";
    C.Session = "12345678-1234-1234-1234-123456789abc";
    C.Capture = "22222222-1234-1234-1234-1234567890" + std::to_string(I);
    C.StartedUtc = Now;
    C.Build = "beta+05";
    C.Platform = "Linux";
    C.Environment = "playtest";
    C.Cutoff = 42;
    C.ExtraNames = {"game.hit"};
    assert(C.Valid());
    return C;
}

static FS::path Folder(const FConfig& C) { return C.Root / C.Project / "Sessions" / C.Capture; }
static FS::path Marker(const FConfig& C) { return C.Root / C.Project / "Erased" / (C.Capture + ".erased"); }

static FRow MakeRow(std::int64_t N)
{
    return {N, Now, "level_started", {{"level", "Island.1"}, {"attempt_id", "test-123"},
        {"userId", "SENSITIVE"}, {"receipt", "SENSITIVE"}, {"token", "SENSITIVE"}, {"extra", "SENSITIVE"}}};
}

static FManifest Seal(const FConfig& C)
{
    FManifest M;
    const auto Bytes = Read(Folder(C) / "manifest.json");
    assert(ParseManifest(Bytes, M) && M.CaptureId == C.Capture && M.SessionId == C.Session);
    assert(!ParseManifest(Bytes + "x", M));
    assert(!ParseManifest(Bytes.substr(0, Bytes.size() - 1), M));
    assert(!ParseManifest(std::string(2048, 'x'), M));
    return M;
}

static void Close(FJournal& J)
{
    J.Stop(Earlier); // UTC can step backwards. Elapsed time never does.
    while (J.Snapshot().Pending()) J.Pump();
    assert(J.Snapshot().Phase == EPhase::Sealed);
}

static void PolicyTests(const FS::path& Base)
{
    auto C = Config(Base, 10);
    C.QueueCount = 2;
    FJournal J(C);
    assert(!J.Enqueue(MakeRow(42)));
    assert(!J.Enqueue(MakeRow(-1)));
    assert(J.Enqueue(MakeRow(44)));
    assert(J.Enqueue(MakeRow(43)));
    assert(!J.Enqueue(MakeRow(45)));
    assert(J.Snapshot().Queued == 2 && J.Snapshot().Dropped == 1);
    J.Pump();
    assert(J.Snapshot().LastFlushUnix && J.Snapshot().Recorded == 2 && !J.Snapshot().Queued);
    assert(!J.Enqueue(MakeRow(43)));
    assert(!J.Enqueue(MakeRow(44)));
    auto Row = MakeRow(45);
    Row.Name = "unapproved";
    assert(!J.Enqueue(Row));
    Row.Name = "game.hit";
    const std::map<std::string, std::string> Invalid{{"level", "hello world"}, {"attempt_id", "end."},
        {"reason", "../unsafe"}, {"scale", "19"}, {"amount", "0"}, {"score", "01"},
        {"value", "1,5"}, {"duration_ms", "-1"}, {"durationSeconds", "1.1"}};
    for (const auto& [Key, Value] : Invalid)
    {
        Row.Fields = {{Key, Value}};
        assert(!J.Enqueue(Row));
    }
    for (const char* Value : {"1e999", "-.1", "012", "0xff", "nan", "-inf", "+3", "1.", "1.e3", "1 2"})
    {
        Row.Fields = {{"value", Value}};
        assert(!J.Enqueue(Row));
    }
    Row.Fields = {{"value", "-1.25e+2"}, {"score", "-1"}, {"amount", "4"}, {"scale", "2"}};
    Row.Sequence = std::numeric_limits<std::int64_t>::max();
    J.AgeSegmentForTest();
    assert(J.Enqueue(Row));
    J.Pump();
    assert(!J.Enqueue(Row));
    assert(J.Enqueue(MakeRow(45)));
    Close(J);
    assert(!J.Enqueue(MakeRow(46)));
    assert(!J.Revoke()); // A terminal seal must be handled by a distinct erase job.
    const auto M = Seal(C);
    assert(M.Recorded == 4 && M.SegmentCount == 2 && M.ElapsedMs >= 0 && M.EndedUtc == Earlier &&
        M.Dropped == J.Snapshot().Dropped);
    std::vector<std::int64_t> Seq;
    for (int I = 1; I <= M.SegmentCount; ++I)
    {
        const auto Data = Read(Folder(C) / SegmentName(I));
        assert(Data.ends_with("\n") && Data.find("SENSITIVE") == std::string::npos);
        std::istringstream Input(Data);
        std::string Line;
        while (std::getline(Input, Line))
        {
            ExtendedAnalytics::FEvent Event;
            std::size_t Ignored = 0;
            assert(ExtendedAnalytics::ReadEvent(Line, {"", C.ExtraNames}, Event, Ignored) ==
                ExtendedAnalytics::EReadError::None);
            assert(!Ignored && !Event.bLegacy && Event.CaptureId == C.Capture && Event.ProjectId == C.Project);
            Seq.push_back(Event.Sequence);
        }
    }
    assert((Seq == std::vector<std::int64_t>{44, 43, std::numeric_limits<std::int64_t>::max(), 45}));
    FJournal Collision(C);
    assert(Collision.Enqueue(MakeRow(43)));
    Collision.Pump();
    assert(Collision.Snapshot().Phase == EPhase::Failed && Seal(C).Recorded == 4);
    C.Session.clear();
    FJournal Erase(C, true);
    Erase.Pump();
    assert(Erase.Snapshot().Phase == EPhase::Erased && !FS::exists(Folder(C)));
    assert(Read(Marker(C)) == M.SessionId + "\n");
    FJournal Repeat(C, true);
    Repeat.Pump();
    assert(Repeat.Snapshot().Phase == EPhase::Erased);
    C.Session = M.SessionId;
    FJournal Restored(C);
    assert(Restored.Enqueue(MakeRow(43)));
    Restored.Pump();
    assert(Restored.Snapshot().Phase == EPhase::Failed && !FS::exists(Folder(C)));
    assert(Read(Marker(C)) == M.SessionId + "\n");
}

static void Limits(const FS::path& Base)
{
    auto C = Config(Base, 11);
    C.QueueBytes = C.EventBytes = C.SegmentBytes = 512;
    FJournal J(C);
    auto Oversize = MakeRow(43);
    for (const char* Key : {"level", "reason", "unit", "category"}) Oversize.Fields[Key] = std::string(64, 'A');
    assert(!J.Enqueue(Oversize));
    for (int I = 43; I < 48; ++I)
    {
        assert(J.Enqueue(MakeRow(I)));
        assert(!J.Enqueue(MakeRow(I + 1)));
        J.Pump();
    }
    Close(J);
    assert(Seal(C).SegmentCount == 5);
    for (int I = 1; I <= 5; ++I) assert(FS::file_size(Folder(C) / SegmentName(I)) <= 512);
    auto Small = Config(Base, 12);
    Small.HistoryBytes = 1800;
    Small.SegmentBytes = Small.EventBytes = 512;
    FJournal Quota(Small);
    for (int I = 43; I < 53; ++I) assert(Quota.Enqueue(MakeRow(I)));
    Quota.Pump();
    assert(Quota.Snapshot().Phase == EPhase::Failed && !FS::exists(Folder(Small) / "manifest.json"));
    assert(FS::exists(Marker(C)) && !FS::exists(Folder(C)));
    FJournal Empty(Config(Base, 13));
    Empty.Stop(Now);
    Empty.Pump();
    assert(Empty.Snapshot().Phase == EPhase::Empty && !FS::exists(Folder(Empty.Policy)));
}

static void Safety(const FS::path& Base)
{
    auto C = Config(Base, 14);
    for (const auto* Bad : {"..", "a/b", "con", "a.", "aux", "lpt0", "A", ""})
    {
        C.Project = Bad;
        FJournal J(C);
        assert(J.Snapshot().Phase == EPhase::Failed && !J.Enqueue(MakeRow(43)));
    }
    C.Project = "test";
    C.Build = "bad\"field";
    assert(!C.Valid());
    C.Build = "test";
    C.StartedUtc = "2025-02-29T00:00:00.000Z";
    assert(!C.Valid());
    C.StartedUtc = Now;
    assert(!Guid("00000000-0000-0000-0000-000000000000"));
    assert(SegmentName(0).empty() && SegmentName(1000000).empty());
    FS::create_directories(Base);
    const auto Outside = Base / "unrelated";
    FS::create_directory(Outside);
    std::ofstream(Outside / "keep") << "untouched";
#ifndef _WIN32
    FS::create_directory_symlink(Outside, C.Root);
    FJournal Linked(C);
    assert(Linked.Enqueue(MakeRow(43)));
    Linked.Pump();
    assert(Linked.Snapshot().Phase == EPhase::Failed);
    FJournal Refuse(C, true);
    Refuse.Pump();
    assert(Refuse.Snapshot().Phase == EPhase::EraseFailed);
    FS::remove(C.Root);
#endif
    std::ofstream(C.Root) << "occupied";
    FJournal Blocked(C);
    assert(Blocked.Enqueue(MakeRow(43)));
    Blocked.Pump();
    assert(Blocked.Snapshot().Phase == EPhase::Failed);
    FS::remove(C.Root);
    FJournal J(C);
    assert(J.Enqueue(MakeRow(43)));
    J.Pump();
    std::ofstream(Folder(C) / "foreign") << "untouched";
    J.Revoke();
    J.Pump();
    assert(J.Snapshot().Phase == EPhase::EraseFailed && FS::exists(Marker(C)));
    assert(Read(Outside / "keep") == "untouched" && Read(Folder(C) / "foreign") == "untouched");
    FS::remove(Folder(C) / "foreign");
    FJournal Retry(C, true);
    Retry.Pump();
    assert(Retry.Snapshot().Phase == EPhase::Erased);
    C = Config(Base, 18);
    FJournal SessionDeleted(C);
    assert(SessionDeleted.Enqueue(MakeRow(43)));
    SessionDeleted.Pump();
    FS::create_directories(C.Root / ".studio" / "deleted");
    std::ofstream(C.Root / ".studio" / "deleted" / ("p74657374_" + C.Session + ".gone"));
    SessionDeleted.Pump();
    assert(SessionDeleted.Snapshot().Phase == EPhase::Failed && !FS::exists(Folder(C)));
    assert(FS::exists(Marker(C)));
    C = Config(Base, 15);
    C.Session.back() = 'a';
    FJournal Disk(C);
    Disk.BeforeWrite = [](FJournal& Job) { FS::create_directory(Folder(Job.Policy) / "checkpoint.json.tmp"); };
    assert(Disk.Enqueue(MakeRow(43)));
    Disk.Pump();
    assert(Disk.Snapshot().Phase == EPhase::EraseFailed && !FS::exists(Folder(C) / "manifest.json"));
}

static void AgeAndStorage(const FS::path& Base)
{
    auto C = Config(Base, 19);
    FJournal Old(C);
    assert(Old.Enqueue(MakeRow(43)));
    Close(Old);
    FS::last_write_time(Folder(C) / "manifest.json", FS::file_time_type::clock::now() - std::chrono::hours(24 * 20));
    FJournal New(Config(Base, 20));
    assert(New.Enqueue(MakeRow(43)));
    Close(New);
    assert(!FS::exists(Folder(C)) && FS::exists(Marker(C)));
#ifndef _WIN32
    FS::permissions(C.Root, FS::perms::owner_read | FS::perms::owner_exec);
    FJournal Locked(Config(Base, 21));
    assert(Locked.Enqueue(MakeRow(43)));
    Locked.Pump();
    assert(Locked.Snapshot().Phase == EPhase::Failed);
    FS::permissions(C.Root, FS::perms::owner_all);
    // A real failed buffered flush under the process file-size limit. No need to fill the host disk.
    struct rlimit Saved{};
    assert(getrlimit(RLIMIT_FSIZE, &Saved) == 0);
    auto Limit = Saved;
    Limit.rlim_cur = 100;
    auto Previous = std::signal(SIGXFSZ, SIG_IGN);
    assert(setrlimit(RLIMIT_FSIZE, &Limit) == 0);
    FJournal Short(Config(Base, 22));
    assert(Short.Enqueue(MakeRow(43)));
    Short.Pump();
    assert(setrlimit(RLIMIT_FSIZE, &Saved) == 0);
    std::signal(SIGXFSZ, Previous);
    assert(Short.Snapshot().Phase == EPhase::Failed && !FS::exists(Folder(Short.Policy)));
    assert(FS::exists(Marker(Short.Policy)) && !Short.Snapshot().LastFlushUnix);
#endif
}

static void Delayed(const FS::path& Base)
{
    static std::mutex Mutex;
    static std::condition_variable Changed;
    static bool Paused = false, Released = false;
    auto C = Config(Base, 16);
    C.QueueCount = 2;
    FJournal J(C);
    assert(J.Enqueue(MakeRow(43)));
    J.Pump();
    J.BeforeWrite = [](FJournal&)
    {
        std::unique_lock Lock(Mutex);
        Paused = true;
        Changed.notify_all();
        Changed.wait(Lock, []{ return Released; });
    };
    assert(J.Enqueue(MakeRow(44)));
    std::thread Worker([&J]{ J.Pump(); J.Pump(); });
    {
        std::unique_lock Lock(Mutex);
        Changed.wait(Lock, []{ return Paused; });
        // The producer must finish while the file worker is still blocked. A lock held across
        // disk I/O would deadlock this test and trip the runner's subprocess timeout.
        std::this_thread::sleep_for(std::chrono::seconds(2));
        assert(J.Enqueue(MakeRow(45)));
        assert(!J.Enqueue(MakeRow(46)));
        assert(J.Snapshot().Queued == 2);
        J.Stop(Now);
        J.Revoke();
        assert(!J.Enqueue(MakeRow(46)));
        assert(J.Snapshot().Phase == EPhase::Revoking && J.Snapshot().Queued == 0);
        Released = true;
        Changed.notify_all();
    }
    Worker.join();
    assert(J.Snapshot().Phase == EPhase::Erased && !FS::exists(Folder(C)));
    assert(Read(Marker(C)) == C.Session + "\n");
}

static void DiskFull(const FS::path& Base)
{
    const auto C = Config(Base, 23);
    const auto Saves = Base / "SaveGames";
    FS::create_directories(Saves);
    std::ofstream(Saves / "profile.sav", std::ios::binary) << "synthetic profile";
    FJournal Broken(C);
    // Inject a real partial write with an ENOSPC result without exhausting the developer's drive.
    Broken.WriteForTest = [](const void* Data, std::size_t Size, std::size_t Count, std::FILE* Stream)
    {
        assert(Size == 1 && Count > 7);
        const auto Partial = std::fwrite(Data, Size, 7, Stream);
        assert(Partial == 7);
        errno = ENOSPC;
        return Partial;
    };
    assert(Broken.Enqueue(MakeRow(43)) && Broken.Enqueue(MakeRow(44)));
    Broken.Pump();
    const auto Failure = Broken.Snapshot();
    assert(Failure.Phase == EPhase::Failed && !Failure.Recorded && !Failure.Queued && Failure.Dropped == 2);
    assert(!Broken.Enqueue(MakeRow(45)) && !FS::exists(Folder(C)) && FS::exists(Marker(C)));
    // A buffered write can succeed even though the subsequent sync fails.
    FJournal Unsynced(Config(Base, 25));
    Unsynced.SyncForTest = [](std::FILE* Stream)
    {
        assert(std::fflush(Stream) == 0);
        errno = ENOSPC;
        return false;
    };
    assert(Unsynced.Enqueue(MakeRow(43)));
    Unsynced.Stop(Now);
    Unsynced.Pump();
    const auto FlushFailure = Unsynced.Snapshot();
    assert(FlushFailure.Phase == EPhase::Failed && !FlushFailure.Recorded && !FlushFailure.LastFlushUnix);
    assert(!FS::exists(Folder(Unsynced.Policy)) && FS::exists(Marker(Unsynced.Policy)));
    FJournal Fresh(Config(Base, 24));
    assert(Fresh.Enqueue(MakeRow(46)));
    Close(Fresh);
    assert(Seal(Fresh.Policy).Recorded == 1 && Read(Saves / "profile.sav") == "synthetic profile");
}

static void RevokeDuringSync(const FS::path& Base)
{
    static std::mutex Mutex;
    static std::condition_variable Changed;
    static bool Paused = false, Released = false;
    FJournal J(Config(Base, 26));
    assert(J.Enqueue(MakeRow(43)));
    J.Pump();
    assert(J.Snapshot().Recorded == 1);
    J.SyncForTest = [](std::FILE* Stream)
    {
        assert(std::fflush(Stream) == 0);
        std::unique_lock Lock(Mutex);
        Paused = true;
        Changed.notify_all();
        Changed.wait(Lock, []{ return Released; });
        return true;
    };
    assert(J.Enqueue(MakeRow(44)));
    std::thread Worker([&J]{ J.Pump(); });
    {
        std::unique_lock Lock(Mutex);
        Changed.wait(Lock, []{ return Paused; });
        assert(J.Enqueue(MakeRow(45)));
        J.Stop(Now);
        assert(J.Revoke() && !J.Snapshot().Queued);
        Released = true;
        Changed.notify_all();
    }
    Worker.join();
    // Before the next pump the interrupted flush must not have published row 44.
    assert(J.Snapshot().Recorded == 1 && J.Snapshot().Phase == EPhase::Revoking);
    assert(!FS::exists(Folder(J.Policy) / "manifest.json"));
    J.Pump();
    assert(J.Snapshot().Phase == EPhase::Erased && FS::exists(Marker(J.Policy)) && !FS::exists(Folder(J.Policy)));
}

static void Interrupted(const FS::path& Base)
{
    auto C = Config(Base, 17);
    {
        FJournal J(C);
        assert(J.Enqueue(MakeRow(43)));
        J.Pump();
        assert(J.Enqueue(MakeRow(44)));
        J.Pump();
        assert(J.Snapshot().Recorded == 2);
        // Drop the exclusive Windows file handle without stopping or sealing the journal.
    }
    const auto Data = Read(Folder(C) / "000001.jsonl.part");
    assert(Read(Folder(C) / "checkpoint.json").find(std::to_string(Data.size())) != std::string::npos);
    assert(!FS::exists(Folder(C) / "manifest.json"));
}

static int ValidatePreview(int argc, char** argv)
{
    if (argc < 5 || !ValidProject(argv[2]) || !Guid(argv[3]) || !Guid(argv[4])) return 1;
    ExtendedAnalytics::FPolicy Policy;
    for (int I = 5; I < argc; ++I) Policy.ExtraEventNames.insert(argv[I]);
    if (!ExtendedAnalytics::ValidMapping(Policy)) return 1;
    std::set<std::int64_t> Sequences;
    std::string Line;
    while (std::getline(std::cin, Line))
    {
        ExtendedAnalytics::FEvent Event;
        std::size_t Ignored = 0;
        if (Line.size() >= 8192 || Sequences.size() >= 50000 ||
            ExtendedAnalytics::ReadEvent(Line, Policy, Event, Ignored) != ExtendedAnalytics::EReadError::None ||
            Ignored || Event.bLegacy || Event.ProjectId != argv[2] || Event.SessionId != argv[3] ||
            Event.CaptureId != argv[4] || !Sequences.insert(Event.Sequence).second) return 1;
    }
    return !std::cin.eof() || Sequences.empty();
}

int main(int argc, char** argv)
{
    if (argc >= 2 && std::string_view(argv[1]) == "--validate") return ValidatePreview(argc, argv);
    if (argc == 3 && std::string_view(argv[1]) == "--stress")
    {
        const FS::path Parent = FS::absolute(argv[2]);
        assert(FS::create_directory(Parent));
        for (int Cycle = 0; Cycle < 80; ++Cycle) PolicyTests(Parent / std::to_string(Cycle));
        std::cout << "80 seal, erase, repeat deletion and suppressed reopen cycles passed.\n";
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--interrupt")
    {
        auto C = Config(argv[2], 17);
        FJournal J(C);
        assert(J.Enqueue(MakeRow(43)));
        J.Pump();
        assert(J.Snapshot().Recorded == 1);
        std::_Exit(0); // No close, destructor, shutdown delegate or seal.
    }
    assert(argc == 2);
    const FS::path Base = FS::absolute(argv[1]);
    assert(FS::create_directory(Base));
    PolicyTests(Base / "policy");
    Limits(Base / "limits");
    Safety(Base / "safety");
    AgeAndStorage(Base / "age");
    Delayed(Base / "delay");
    RevokeDuringSync(Base / "sync");
    DiskFull(Base / "full");
    Interrupted(Base / "interrupted");
    std::cout << "Recorder core, reader interoperability, retention, permissions, failed sync and delayed revoke passed\n";
}
