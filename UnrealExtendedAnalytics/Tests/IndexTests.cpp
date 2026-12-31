// Copyright Moon Punch Games. All Rights Reserved.
#include "EAIndex.h"
#include "EAIndexSources.h"
#include "EAIndexSql.h"
#include "EASessionImport.h"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <thread>

namespace
{
    namespace FS = std::filesystem;
    using namespace ExtendedAnalytics;
    using namespace ExtendedAnalytics::IndexPrivate;
    const std::string Session = "11111111-1111-4111-8111-111111111111";
    const std::string Other = "22222222-2222-4222-8222-222222222222";
    const std::string Capture = "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa";
    const std::string Second = "bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb";
    const std::string Start = "2026-12-30T10:20:33.000Z";
    const std::string End = "2026-12-30T10:21:33.000Z";
    const std::atomic<bool> Running{false};

    FEvent Event(std::int64_t Sequence, const std::string& Name = "design_event", bool bLegacy = false)
    {
        FEvent E;
        E.ProjectId = "sample-game";
        E.SessionId = Session;
        E.Timestamp = Start;
        E.Sequence = Sequence;
        E.Name = Name;
        E.bLegacy = bLegacy;
        E.CaptureId = bLegacy ? "legacy" : Capture;
        E.Build = "build-A";
        E.Platform = "Linux";
        if (!bLegacy) E.Environment = "qa";
        if (Name.starts_with("level_")) E.Attributes = {{"level", "harbor"}, {"attempt_id", "a1"}};
        return E;
    }

    FSnapshot Preview(const std::vector<FEvent>& Events)
    {
        FSessionImport Import({});
        for (const auto& E : Events)
        {
            auto Line = Encode(E);
            if (E.bLegacy) Line.insert(1, R"("userId":"RAW_PRIVATE_SEED",)");
            assert(Import.Feed(Line + "\n"));
        }
        auto Data = Import.Finish(true);
        assert(Data.Accepted == Events.size());
        return Data;
    }

    void Put(const FS::path& Path, const std::string& Text)
    {
        FS::create_directories(Path.parent_path());
        std::ofstream Output(Path, std::ios::binary);
        Output << Text;
        Output.close();
        assert(Output);
    }

    FS::path Seal(const FS::path& Root, const std::vector<std::string>& Segments,
                  std::int64_t Rows, const std::string& Id = Capture, const std::string& Owner = Session)
    {
        const auto Dir = Root / "sample-game" / "Sessions" / Id;
        std::int64_t Index = 0;
        for (const auto& Segment : Segments) Put(Dir / EARecording::SegmentName(++Index), Segment);
        Put(Dir / "manifest.json",
            EARecording::WriteManifest({"sample-game", Owner, Id, Start, End, 60000, Rows, 2, Index}));
        return Dir;
    }

    FIndexResult RunAt(const FS::path& Root, EIndexAction Action, const FSnapshot* Data = nullptr,
                       EIndexStatus Expected = EIndexStatus::Ok, const std::string& Project = "sample-game")
    {
        auto Result = RunIndex({Action, Utf8(Root), Project, Session}, {}, Running, Data);
        if (Result.Status != Expected)
            std::cerr << "index action " << int(Action) << " expected " << int(Expected)
                      << " got " << int(Result.Status) << '\n';
        assert(Result.Status == Expected);
        if (Expected != EIndexStatus::Ok) assert(!Result.Data.Accepted && Result.Data.Windows.empty());
        return Result;
    }

    std::int64_t Scalar(FDatabase& Db, const char* Sql)
    {
        FStatement Statement(Db, Sql);
        std::int64_t Result = -1;
        assert(Statement.Step() == EStep::Row && Statement.Integer(0, Result) && Statement.Step() == EStep::Done);
        return Result;
    }

    void NoSeed(const FS::path& Root, const std::string& Text)
    {
        for (const auto& Entry : FS::recursive_directory_iterator(Root))
        {
            if (!Entry.is_regular_file()) continue;
            std::ifstream File(Entry.path(), std::ios::binary);
            std::string Bytes(std::istreambuf_iterator<char>(File), {});
            assert(Bytes.find(Text) == std::string::npos);
        }
    }

    void Authority(const FS::path& Root, bool bManagedFirst)
    {
        const auto Legacy = Preview({Event(1, "level_failed", true), Event(7, "session_end", true)});
        const std::string Open = Encode(Event(1, "level_started")) + "\n";
        const std::string Close = Encode(Event(2, "level_completed")) + "\n";
        if (bManagedFirst)
        {
            Seal(Root, {Close, Open}, 2);
            assert(RunAt(Root, EIndexAction::Rebuild).Data.Accepted == 2);
        }
        RunAt(Root, EIndexAction::Accept, &Legacy);
        RunAt(Root, EIndexAction::Accept, &Legacy);
        if (!bManagedFirst) Seal(Root, {Close, Open}, 2);
        const auto Result = RunAt(Root, EIndexAction::Query);
        assert(Result.Data.Accepted == 3 && Result.Data.Conflicts == 0 && Result.Superseded == 1);
        assert(Result.Data.Windows.size() == 2 && Result.Data.Windows.front().Completed == 1);
        assert(Result.Coverage.at(Capture).ElapsedMs == 60000 && Result.Coverage.at(Capture).Dropped == 2);
        assert(Result.Sources == 3);
        assert(!RunAt(Root, EIndexAction::Query, nullptr, EIndexStatus::Ok, "other").Data.Accepted);
        const auto DbPath = Root / ".studio" / "index.sqlite";
        FDatabase Db;
        assert(Db.Open(Utf8(DbPath)));
        assert(Scalar(Db, "PRAGMA user_version") == 1);
        assert(Scalar(Db, "SELECT count(*) FROM membership") == 4);
        assert(Scalar(Db, "SELECT count(*) FROM sources WHERE checkpoint>0") == 3);
        assert(Scalar(Db, "SELECT count(*) FROM dimensions") == 4);
        assert(Scalar(Db, "SELECT count(*) FROM attempts WHERE outcome='completed' AND terminal_seq=2") == 1);
        assert(Db.Close());
        NoSeed(Root, "RAW_PRIVATE_SEED");
        auto Invalid = Legacy;
        Invalid.Windows[0].Events[0].Attributes["receipt"] = "RAW_PRIVATE_SEED";
        RunAt(Root, EIndexAction::Accept, &Invalid, EIndexStatus::Invalid);
        NoSeed(Root, "RAW_PRIVATE_SEED");
        assert(RunAt(Root, EIndexAction::Rebuild).Data.Accepted == 3);
    }

    void Conflicts(const FS::path& Root, bool bReverse)
    {
        auto A = Event(42);
        A.Attributes["category"] = "tutorial";
        auto B = A;
        B.Attributes["category"] = "store";
        auto First = Preview({A, Event(48)});
        auto SecondCopy = Preview({B});
        if (bReverse) std::swap(First, SecondCopy);
        RunAt(Root, EIndexAction::Accept, &First);
        const auto Mixed = RunAt(Root, EIndexAction::Accept, &SecondCopy);
        assert(Mixed.Data.Conflicts == 2 && Mixed.Data.Rejected == 2 && Mixed.Data.Accepted == 1);
        assert(Mixed.Data.Windows[0].Events[0].Sequence == 48);
        auto Partial = Preview({Event(48)});
        const auto Duplicated = RunAt(Root, EIndexAction::Accept, &Partial);
        assert(Duplicated.Data.Duplicates == 1 && Duplicated.Data.Accepted == 1);
        Seal(Root, {Encode(Event(42)) + "\n"}, 1);
        const auto Repaired = RunAt(Root, EIndexAction::Rebuild);
        assert(!Repaired.Data.Conflicts && Repaired.Superseded == 2 && Repaired.Data.Accepted == 2);
        assert(Repaired.Data.Windows[0].Events[0].Attributes.empty()); // no enrichment
        assert(Repaired.Coverage.empty()); // accepted extras cannot borrow a managed seal
    }

    void Replacement(const FS::path& Root)
    {
        const auto Max = std::numeric_limits<std::int64_t>::max();
        auto E = Event(Max);
        E.Attributes["category"] = "intro";
        const auto Dir = Seal(Root, {Encode(E) + "\n"}, 1);
        const auto File = Dir / "000001.jsonl";
        Put(Root / "sample-game" / "Sessions" / Second / "000001.part", "torn");
        assert(RunAt(Root, EIndexAction::Rebuild).Data.Windows[0].Events[0].Sequence == Max);
        const auto Stamp = FS::last_write_time(File);
        E.Attributes["category"] = "later";
        Put(File, Encode(E) + "\n");
        FS::last_write_time(File, Stamp);
        const auto Changed = RunAt(Root, EIndexAction::Query);
        assert(Changed.Data.Windows[0].Events[0].Attributes.at("category") == "later");
        Put(File, Encode(E)); // sealed checkpoint was torn
        RunAt(Root, EIndexAction::Query, nullptr, EIndexStatus::Invalid);
        Put(File, Encode(E) + "\n");
        Put(Root / ".studio" / "index.sqlite", "corrupted cache");
        assert(RunAt(Root, EIndexAction::Query).Data.Accepted == 1);
        FS::resize_file(File, 128 * 1024 * 1024 + 1);
        RunAt(Root, EIndexAction::Rebuild, nullptr, EIndexStatus::Limit);
        FS::remove(File);
        RunAt(Root, EIndexAction::Rebuild, nullptr, EIndexStatus::FileError);
        FS::remove(Dir / "manifest.json");
        assert(!RunAt(Root, EIndexAction::Query).Data.Accepted);
    }

    void CacheMigration(const FS::path& Root)
    {
        constexpr auto Last = std::numeric_limits<std::int64_t>::max();
        const auto Begin = Event(9007199254740993LL, "level_started");
        const auto Finish = Event(Last, "level_completed");
        const auto Legacy = Preview({Event(9007199254740991LL, "session_start", true)});
        const auto Segment = Encode(Finish) + "\n" + Encode(Begin) + "\n";
        const auto Dir = Seal(Root, {Segment}, 2);
        const auto Original = RunAt(Root, EIndexAction::Accept, &Legacy);
        assert(Original.Data.Accepted == 3 && Original.Data.Windows.size() == 2);
        const auto Cache = Utf8(Root / ".studio" / "index.sqlite");

        // Each independent incompatibility must cause a fresh build on a normal
        // Query. Do not damage the event rows, which would force a rebuild anyway.
        for (const char* Change : {"PRAGMA user_version=0", "PRAGMA user_version=2",
                                   "UPDATE versions SET mapping=2", "UPDATE versions SET metric=2",
                                   "DELETE FROM versions", "INSERT INTO versions VALUES(1,1)",
                                   "DROP TABLE versions", "UPDATE versions SET mapping=1.5",
                                   "UPDATE versions SET metric='1-old'"})
        {
            FDatabase Db;
            assert(Db.Open(Cache) && Db.Execute(Change));
            assert(Db.Execute("DELETE FROM attempts") && Db.Execute("CREATE TABLE obsolete_cache(id INTEGER)"));
            assert(Db.Close());
            const auto Migrated = RunAt(Root, EIndexAction::Query);
            assert(Migrated.Data.Accepted == 3 && Migrated.Sources == 2 && Migrated.Data.Windows.size() == 2);
            assert(Migrated.Coverage.at(Capture).ElapsedMs == 60000 && Migrated.Data.Windows[0].Completed == 1);
            for (std::size_t I = 0; I < Original.Data.Windows.size(); ++I)
                assert(Migrated.Data.Windows[I].Events == Original.Data.Windows[I].Events);
            assert(Db.Open(Cache));
            assert(Scalar(Db, "PRAGMA user_version") == 1);
            assert(Scalar(Db, "SELECT count(*) FROM versions WHERE mapping=1 AND metric=1") == 1);
            assert(Scalar(Db, "SELECT count(*) FROM sqlite_master WHERE name='obsolete_cache'") == 0);
            assert(Scalar(Db, "SELECT count(*) FROM membership") == 3);
            assert(Scalar(Db, "SELECT start_seq FROM attempts WHERE outcome='completed'") == Begin.Sequence);
            assert(Scalar(Db, "SELECT terminal_seq FROM attempts") == Last);
            assert(Db.Close());
            std::ifstream Source(Dir / "000001.jsonl", std::ios::binary);
            assert(std::string(std::istreambuf_iterator<char>(Source), {}) == Segment);
        }
    }

    void EmptyRuntimeMarker(const FS::path& Root)
    {
        const auto Legacy = Preview({Event(7, "design_event", true)});
        const auto Dir = Seal(Root, {Encode(Event(1)) + "\n"}, 1);
        assert(RunAt(Root, EIndexAction::Accept, &Legacy).Data.Accepted == 2);
        // The runtime can remove the journal while the editor is closed. Retain
        // only the outside-cache owner ledger and an empty suppression marker.
        FS::remove_all(Dir);
        FS::remove(Root / ".studio" / "index.sqlite");
        Put(Root / "sample-game" / "Erased" / (Capture + ".erased"), "");
        assert(!RunAt(Root, EIndexAction::Query).Data.Accepted);
        RunAt(Root, EIndexAction::Accept, &Legacy, EIndexStatus::Erased);
        assert(!RunAt(Root, EIndexAction::Query).Data.Accepted);
    }

    void Erasure(const FS::path& Root)
    {
        auto Unrelated = Event(1);
        Unrelated.SessionId = Other;
        Unrelated.CaptureId = Second;
        auto Private = Event(3, "design_event", true);
        Private.Attributes["category"] = "erase_this_value";
        const auto Original = Preview({Private, Unrelated});
        RunAt(Root, EIndexAction::Accept, &Original);
        const auto Folder = Seal(Root, {Encode(Event(1)) + "\n"}, 1);
        assert(RunAt(Root, EIndexAction::Rebuild).Data.Accepted == 3);
        const auto Studio = Root / ".studio";
        const auto Copies = Studio / "copies";
        const auto Backup = Root.parent_path() / "backup";
        FS::copy(Copies, Backup, FS::copy_options::recursive);
        const auto Gone = RunAt(Root, EIndexAction::EraseSession);
        assert(Gone.Data.Accepted == 1 && Gone.Data.Windows[0].SessionId == Other && !FS::exists(Folder));
        assert(FS::exists(Root / "sample-game" / "Erased" / (Capture + ".erased")));
        NoSeed(Root, "erase_this_value");
        RunAt(Root, EIndexAction::Accept, &Original, EIndexStatus::Erased);
        // Recreate the state of a crash after marker publication but before cleanup.
        FS::copy(Backup, Copies, FS::copy_options::recursive | FS::copy_options::overwrite_existing);
        Seal(Root, {Encode(Event(1)) + "\n"}, 1);
        Put(Studio / "index.sqlite-wal", "erase_this_value");
        Put(Studio / "pending" / "unfinished.jsonl", "erase_this_value");
        assert(RunAt(Root, EIndexAction::Query).Data.Accepted == 1);
        NoSeed(Root, "erase_this_value");
        assert(!FS::exists(Folder));
        assert(RunAt(Root, EIndexAction::Rebuild).Data.Accepted == 1);
    }

#ifndef _WIN32
    void DirectoryPermissions(const FS::path& Root)
    {
        const auto Studio = Root / ".studio";
        const auto CaptureDir = Seal(Root, {Encode(Event(1)) + "\n"}, 1);
        assert(RunAt(Root, EIndexAction::Rebuild).Data.Accepted == 1);
        const auto ReadOnly = FS::perms::owner_read | FS::perms::owner_exec;
        FS::permissions(Studio, ReadOnly);
        RunAt(Root, EIndexAction::Query, nullptr, EIndexStatus::FileError);
        assert(FS::status(Studio).permissions() == ReadOnly);

        // After the owner grants access, remove group and other access.
        FS::permissions(Studio, FS::perms::owner_all | FS::perms::group_read | FS::perms::others_exec);
        assert(RunAt(Root, EIndexAction::Query).Data.Accepted == 1);
        assert(FS::status(Studio).permissions() == FS::perms::owner_all);

        const auto Markers = Root / "sample-game" / "Erased";
        assert(FS::create_directory(Markers));
        FS::permissions(Markers, ReadOnly);
        RunAt(Root, EIndexAction::EraseSession, nullptr, EIndexStatus::FileError);
        assert(FS::status(Markers).permissions() == ReadOnly);
        assert(FS::exists(CaptureDir / "manifest.json"));
        FS::permissions(Markers, FS::perms::owner_all);
        assert(!RunAt(Root, EIndexAction::Query).Data.Accepted);
        assert(!FS::exists(CaptureDir) && FS::exists(Markers / (Capture + ".erased")));
    }
#endif

    void Failures(const FS::path& Root)
    {
        assert(!RunAt(Root, EIndexAction::Rebuild).Data.Accepted);
        const auto Studio = Root / ".studio";
        FDatabase Lease;
        assert(Lease.Open(Utf8(Studio / "writer.sqlite")) && Lease.Execute("BEGIN IMMEDIATE"));
        RunAt(Root, EIndexAction::Query, nullptr, EIndexStatus::Busy);
        assert(Lease.Execute("ROLLBACK") && Lease.Close());
        const std::atomic<bool> Cancelled{true};
        assert(RunIndex({EIndexAction::Rebuild, Utf8(Root), {}, {}}, {}, Cancelled).Status == EIndexStatus::Cancelled);
        assert(RunIndex({EIndexAction::EraseSession, Utf8(Root), "../escape", Session}, {}, Running).Status == EIndexStatus::Invalid);
        assert(RunIndex({EIndexAction::Query, "../relative", {}, {}}, {}, Running).Status == EIndexStatus::Invalid);
        const auto Target = Root.parent_path() / "outside";
        Put(Target, "intact");
        FS::create_hard_link(Target, Studio / "index.next");
        RunAt(Root, EIndexAction::Rebuild, nullptr, EIndexStatus::FileError);
        assert(FS::file_size(Target) == 6);
        FS::remove(Studio / "index.next");
        std::error_code LinkError;
        FS::create_symlink(Target, Studio / "index.next", LinkError);
#if defined(_WIN32)
        if (LinkError.value() == 1314) // ERROR_PRIVILEGE_NOT_HELD on Windows without developer mode.
        {
            std::cout << "Skipped file and directory symlinks (Windows privilege unavailable). Hard link rejected.\n";
            return;
        }
#endif
        assert(!LinkError);
        RunAt(Root, EIndexAction::Rebuild, nullptr, EIndexStatus::FileError);
        assert(FS::file_size(Target) == 6);
        FS::remove(Studio / "index.next");
        FS::create_directory_symlink(Root.parent_path(), Studio / "copies" / "111");
        RunAt(Root, EIndexAction::Rebuild, nullptr, EIndexStatus::FileError);
        assert(FS::file_size(Target) == 6);
    }

    void ScaleAndRevoke(const FS::path& Root)
    {
        constexpr int Count = 100000;
        std::string Rows;
        for (int N = Count; N > 0; --N)
            Rows += Encode(Event(N)) + '\n';
        Seal(Root, {Rows}, Count);
        Rows.clear();
        {
            const auto Built = RunAt(Root, EIndexAction::Rebuild);
            assert(Built.Data.Accepted == Count && Built.Data.Windows.size() == 1);
            assert(Built.Data.Windows.front().Events.front().Sequence == 1);
            assert(Built.Data.Windows.front().Events.back().Sequence == Count);
        }
        assert(RunAt(Root, EIndexAction::Query).Data.Accepted == Count);
        const auto Published = Root / ".studio" / "index.sqlite";
        const auto OldTime = FS::last_write_time(Published);
        std::atomic<bool> Stop{false}, CancelDone{false};
        std::thread Cancel([&]()
        {
            while (!FS::exists(Root / ".studio" / "index.next") && !CancelDone.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            Stop.store(true);
        });
        const auto Aborted = RunIndex({EIndexAction::Rebuild, Utf8(Root), {}, {}}, {}, Stop);
        CancelDone.store(true);
        Cancel.join();
        assert(Aborted.Status == EIndexStatus::Cancelled && Aborted.Data.Windows.empty());
        assert(FS::last_write_time(Published) == OldTime && !FS::exists(Root / ".studio" / "index.next"));
        const auto Marker = Root / "sample-game" / "Erased" / (Capture + ".erased");
        std::atomic<bool> Done{false};
        std::thread Revoke([&]()
        {
            while (!FS::exists(Root / ".studio" / "index.next") && !Done.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (!Done.load()) Put(Marker, Session + "\n");
        });
        const auto Result = RunIndex({EIndexAction::Rebuild, Utf8(Root), {}, {}}, {}, Running);
        Done.store(true);
        Revoke.join();
        assert(Result.Status == EIndexStatus::Erased && Result.Data.Windows.empty());
        assert(!FS::exists(Root / ".studio" / "index.next"));
        assert(!FS::exists(Published) && !FS::exists(Root / "sample-game" / "Sessions" / Capture));
        assert(!RunAt(Root, EIndexAction::Query).Data.Accepted);
        const auto Legacy = Preview({Event(1, "design_event", true)});
        RunAt(Root, EIndexAction::Accept, &Legacy, EIndexStatus::Erased);
    }
}

int main(int Argc, char** Argv)
{
    const auto Base = Argc > 1 ? FS::absolute(Argv[1]) : FS::temp_directory_path();
    const auto Root = Base / ("ea-index-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    assert(FS::create_directory(Root));
    Authority(Root / "journal-first", true);
    Authority(Root / "file-first", false);
    Conflicts(Root / "first", false);
    Conflicts(Root / "second", true);
    Replacement(Root / "replacement");
    CacheMigration(Root / "migration");
    Erasure(Root / "erasure");
    EmptyRuntimeMarker(Root / "empty-marker");
#ifndef _WIN32
    DirectoryPermissions(Root / "permissions");
#endif
    Failures(Root / "failures");
    ScaleAndRevoke(Root / "scale");
    FS::remove_all(Root);
    std::cout << "Index tests passed, including a 100,000-event rebuild, reload and revocation.\n";
}
