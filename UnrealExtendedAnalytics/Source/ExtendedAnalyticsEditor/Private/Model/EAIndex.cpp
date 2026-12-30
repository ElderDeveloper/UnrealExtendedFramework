// Copyright Moon Punch Games. All Rights Reserved.
#include "EAIndex.h"

#include "EAIndexSources.h"
#include "EAIndexSql.h"
#include "EASessionImport.h"
#include "EASessionReader.h"
#include <utility>

namespace ExtendedAnalytics::IndexPrivate
{
    static EStatus Failure(const FDatabase& Database)
    {
        return Database.bBusy ? EStatus::Busy : EStatus::DatabaseError;
    }

    class FTransaction
    {
    public:
        explicit FTransaction(FDatabase& InDatabase) : Database(InDatabase),
            bActive(Database.Execute("BEGIN IMMEDIATE")) {}
        ~FTransaction() { if (bActive) Database.Execute("ROLLBACK"); }
        bool Commit()
        {
            if (!bActive || !Database.Execute("COMMIT")) return false;
            bActive = false;
            return true;
        }
        FDatabase& Database;
        bool bActive;
    };

    static bool Schema(FDatabase& Db)
    {
        // One fresh disposable database per rebuild. No untrusted strings in SQL.
        for (const char* Sql : {
            "CREATE TABLE versions(mapping INTEGER,metric INTEGER)",
            "INSERT INTO versions VALUES(1,1)",
            "CREATE TABLE projects(project TEXT PRIMARY KEY)",
            "CREATE TABLE sources(id INTEGER PRIMARY KEY,project TEXT,session TEXT,capture TEXT,"
            "source_key TEXT UNIQUE,managed INTEGER,checkpoint INTEGER,records INTEGER,modified TEXT)",
            "CREATE TABLE membership(source INTEGER,ordinal INTEGER,sequence INTEGER,PRIMARY KEY(source,ordinal))",
            "CREATE TABLE windows(project TEXT,session TEXT,capture TEXT,sealed INTEGER,elapsed_ms INTEGER,"
            "dropped INTEGER,PRIMARY KEY(project,session,capture))",
            "CREATE TABLE events(id INTEGER PRIMARY KEY,project TEXT,session TEXT,sequence INTEGER,capture TEXT,"
            "utc TEXT,name TEXT,build TEXT,level TEXT,payload TEXT,UNIQUE(project,session,sequence))",
            "CREATE TABLE dimensions(event INTEGER,field TEXT,value TEXT,PRIMARY KEY(event,field))",
            "CREATE TABLE attempts(project TEXT,session TEXT,capture TEXT,level TEXT,attempt_id TEXT,"
            "start_seq INTEGER,terminal_seq INTEGER,outcome TEXT,PRIMARY KEY(project,session,capture,level,attempt_id))",
            "CREATE INDEX events_utc ON events(utc)",
            "CREATE INDEX events_name ON events(name)",
            "CREATE INDEX events_build ON events(build)",
            "CREATE INDEX events_level ON events(level)",
            "CREATE INDEX events_window ON events(project,session,capture,sequence)"})
            if (!Db.Execute(Sql)) return false;
        return Db.SetVersion();
    }

    static bool Integrity(FDatabase& Db)
    {
        FStatement Test(Db, "PRAGMA quick_check(1)");
        std::string Reply;
        return Test.Step() == EStep::Row && Test.Text(0, Reply) && Reply == "ok" && Test.Step() == EStep::Done;
    }

    static std::string SourceKey(const FCatalog& Catalog, const FSource& File)
    {
        return Utf8(File.Path.lexically_relative(Catalog.Root));
    }

    static std::string Revision(const FSource& File)
    {
        return std::to_string(File.Modified.time_since_epoch().count());
    }

    static EStatus InsertSources(FDatabase& Db, const FCatalog& Catalog, const std::atomic<bool>& Stop)
    {
        FStatement Source(Db, "INSERT INTO sources VALUES(?,?,?,?,?,?,?,?,?)");
        FStatement Member(Db, "INSERT INTO membership VALUES(?,?,?)");
        FStatement Project(Db, "INSERT OR IGNORE INTO projects VALUES(?)");
        FStatement Window(Db, "INSERT INTO windows VALUES(?,?,?,?,?,?)");
        std::int64_t Id = 0;
        std::set<FWindowKey> Windows;
        for (const auto& File : Catalog.Sources)
        {
            ++Id;
            if (!Project.Write(File.Project) ||
                !Source.Write(Id, File.Project, File.Session, File.Capture, SourceKey(Catalog, File),
                              File.bManaged, File.Bytes, static_cast<std::int64_t>(File.Sequences.size()), Revision(File)))
                return Failure(Db);
            std::int64_t Ordinal = 0;
            for (const auto Sequence : File.Sequences)
            {
                if (Stop.load()) return EStatus::Cancelled;
                if (!Member.Write(Id, ++Ordinal, Sequence)) return Failure(Db);
            }
            auto Inserted = Windows.emplace(File.Project, File.Session, File.Capture);
            if (!Inserted.second) continue;
            const auto Seal = Catalog.Seals.find(*Inserted.first);
            const bool bSealed = Seal != Catalog.Seals.end();
            if (!Window.Write(File.Project, File.Session, File.Capture, bSealed,
                              bSealed ? Seal->second.ElapsedMs : -1, bSealed ? Seal->second.Dropped : -1))
                return Failure(Db);
        }
        return EStatus::Ok;
    }

    static EStatus InsertEvents(FDatabase& Db, const FCatalog& Catalog, const std::atomic<bool>& Stop)
    {
        FStatement Event(Db, "INSERT INTO events VALUES(?,?,?,?,?,?,?,?,?,?)");
        FStatement Dimension(Db, "INSERT INTO dimensions VALUES(?,?,?)");
        FStatement Start(Db, "INSERT OR IGNORE INTO attempts VALUES(?,?,?,?,?,?,0,'unfinished')");
        FStatement Finish(Db, "UPDATE attempts SET terminal_seq=?,outcome=? WHERE project=? AND session=?"
                              " AND capture=? AND level=? AND attempt_id=? AND terminal_seq=0");
        const std::string Blank, Completed = "completed", Failed = "failed";
        std::int64_t Id = 0;
        // Key order ensures the first terminal after a start wins, even across segments.
        for (const auto& Entry : Catalog.Choices)
        {
            if (Stop.load()) return EStatus::Cancelled;
            if (Entry.second.bConflict) continue;
            const auto& E = Entry.second.Event;
            const auto Level = E.Attributes.find("level");
            if (!Event.Write(++Id, E.ProjectId, E.SessionId, E.Sequence, E.CaptureId, E.Timestamp, E.Name, E.Build,
                             Level == E.Attributes.end() ? Blank : Level->second, Encode(E))) return Failure(Db);
            for (const auto& Pair : E.Attributes)
                if (!Dimension.Write(Id, Pair.first, Pair.second)) return Failure(Db);
            const auto Attempt = E.Attributes.find("attempt_id");
            if (Level == E.Attributes.end() || Attempt == E.Attributes.end()) continue;
            if (E.Name == "level_started")
            {
                if (!Start.Write(E.ProjectId, E.SessionId, E.CaptureId, Level->second, Attempt->second, E.Sequence))
                    return Failure(Db);
            }
            else if (E.Name == "level_failed" || E.Name == "level_completed")
            {
                if (!Finish.Write(E.Sequence, E.Name == "level_failed" ? Failed : Completed,
                                  E.ProjectId, E.SessionId, E.CaptureId, Level->second, Attempt->second))
                    return Failure(Db);
            }
        }
        return EStatus::Ok;
    }

    static EStatus Build(FDatabase& Db, const FCatalog& Catalog, const std::atomic<bool>& Stop)
    {
        FTransaction Transaction(Db);
        if (!Transaction.bActive || !Schema(Db)) return Failure(Db);
        auto Status = InsertSources(Db, Catalog, Stop);
        if (Status == EStatus::Ok) Status = InsertEvents(Db, Catalog, Stop);
        if (Status == EStatus::Ok) Status = Catalog.CheckFence();
        if (Status != EStatus::Ok) return Status;
        if (Stop.load()) return EStatus::Cancelled;
        return Transaction.Commit() ? EStatus::Ok : Failure(Db);
    }

    // Verify complete membership and source checkpoints. No source text or externally
    // supplied filenames are retained, including for conflicts and superseded events.
    static EStatus VerifyCatalog(FDatabase& Db, const FCatalog& Catalog, const std::atomic<bool>& Stop)
    {
        FStatement Version(Db, "PRAGMA user_version");
        // Integer accessors coerce REAL 1.5 and TEXT '1-old' to 1. Check the
        // storage classes before trusting either independent version number.
        FStatement Rules(Db, "SELECT mapping,metric,typeof(mapping)='integer' AND typeof(metric)='integer' "
                             "FROM versions");
        std::int64_t Number = 0;
        if (Version.Step() != EStep::Row || !Version.Integer(0, Number) || Number != 1 ||
            Rules.Step() != EStep::Row || !Rules.Integer(2, Number) || Number != 1 ||
            !Rules.Integer(0, Number) || Number != 1 || !Rules.Integer(1, Number) || Number != 1 ||
            Rules.Step() != EStep::Done) return Failure(Db);

        FStatement Files(Db, "SELECT source_key,checkpoint,records,modified FROM sources ORDER BY id");
        FStatement Members(Db, "SELECT source,ordinal,sequence FROM membership ORDER BY source,ordinal");
        std::int64_t Source = 0;
        for (const auto& File : Catalog.Sources)
        {
            ++Source;
            std::string Text;
            if (Files.Step() != EStep::Row || !Files.Text(0, Text) || Text != SourceKey(Catalog, File) ||
                !Files.Integer(1, Number) || Number != File.Bytes || !Files.Integer(2, Number) ||
                Number != static_cast<std::int64_t>(File.Sequences.size()) ||
                !Files.Text(3, Text) || Text != Revision(File)) return Failure(Db);
            std::int64_t Ordinal = 0;
            for (const auto Sequence : File.Sequences)
            {
                if (Stop.load()) return EStatus::Cancelled;
                if (Members.Step() != EStep::Row || !Members.Integer(0, Number) || Number != Source ||
                    !Members.Integer(1, Number) || Number != ++Ordinal ||
                    !Members.Integer(2, Number) || Number != Sequence) return Failure(Db);
            }
        }
        if (Files.Step() != EStep::Done || Members.Step() != EStep::Done) return Failure(Db);
        FStatement Windows(Db, "SELECT project,session,capture,elapsed_ms,dropped FROM windows "
                               "WHERE sealed=1 ORDER BY project,session,capture");
        for (const auto& Entry : Catalog.Seals)
        {
            const auto& Seal = Entry.second;
            std::string Text;
            if (Windows.Step() != EStep::Row || !Windows.Text(0, Text) || Text != Seal.ProjectId ||
                !Windows.Text(1, Text) || Text != Seal.SessionId || !Windows.Text(2, Text) || Text != Seal.CaptureId ||
                !Windows.Integer(3, Number) || Number != Seal.ElapsedMs ||
                !Windows.Integer(4, Number) || Number != Seal.Dropped) return Failure(Db);
        }
        return Windows.Step() == EStep::Done ? EStatus::Ok : Failure(Db);
    }

    static EStatus Query(FDatabase& Db, const FCatalog& Catalog, const FPolicy& Policy, const std::string& Project,
                         const std::atomic<bool>& Stop, FIndexResult& Result)
    {
        if (!Integrity(Db)) return Failure(Db);
        const auto Status = VerifyCatalog(Db, Catalog, Stop);
        if (Status != EStatus::Ok) return Status;
        std::map<FWindowKey, FWindow> Windows;
        std::set<std::string> Untrusted;
        auto Next = Catalog.Choices.begin();
        auto SkipConflicts = [&]()
        {
            while (Next != Catalog.Choices.end() && Next->second.bConflict) ++Next;
        };
        SkipConflicts();
        std::int64_t LastId = 0;
        for (;;)
        {
            FStatement Page(Db, "SELECT id,sequence,payload FROM events WHERE id>? ORDER BY id LIMIT 512");
            if (!Page.Bind(1, LastId)) return Failure(Db);
            const auto Before = LastId;
            for (;;)
            {
                if (Stop.load()) return EStatus::Cancelled;
                const auto Step = Page.Step();
                if (Step == EStep::Done) break;
                std::int64_t Sequence = 0, Id = 0;
                std::string Line;
                FEvent Event;
                std::size_t Ignored = 0;
                if (Step != EStep::Row || Next == Catalog.Choices.end() || !Page.Integer(0, Id) ||
                    Id != LastId + 1 || !Page.Integer(1, Sequence) || !Page.Text(2, Line) ||
                    ReadEvent(Line, Policy, Event, Ignored) != EReadError::None || Ignored ||
                    Event.Sequence != Sequence || Event != Next->second.Event) return Failure(Db);
                LastId = Id;
                if (Project.empty() || Event.ProjectId == Project)
                {
                    if (Next->second.Priority != 3) Untrusted.insert(Event.CaptureId);
                    auto& Window = Windows[{Event.ProjectId, Event.SessionId, Event.CaptureId}];
                    Window.Events.push_back(std::move(Event));
                    ++Result.Data.Accepted;
                }
                ++Next;
                SkipConflicts();
            }
            if (LastId - Before < 512) break;
        }
        if (Next != Catalog.Choices.end()) return Failure(Db);
        for (const auto& Entry : Catalog.Choices)
        {
            if (!Project.empty() && std::get<0>(Entry.first) != Project) continue;
            const auto& Choice = Entry.second;
            Result.Superseded += Choice.LowerAuthority;
            if (Choice.bConflict)
            {
                Result.Data.Rejected += Choice.EqualAuthority;
                Result.Data.Conflicts += Choice.EqualAuthority;
            }
            else
                Result.Data.Duplicates += Choice.EqualAuthority - 1;
        }
        for (const auto& Source : Catalog.Sources)
            if (Project.empty() || Source.Project == Project) ++Result.Sources;
        std::set<std::string> Seen;
        for (auto& Entry : Windows)
        {
            if (Stop.load()) return EStatus::Cancelled;
            auto& Window = Entry.second;
            SummarizeWindow(Window);
            const auto Seal = Catalog.Seals.find(Entry.first);
            if (!Seen.insert(Window.CaptureId).second)
                Result.Coverage.erase(Window.CaptureId);
            else if (Seal != Catalog.Seals.end() && !Untrusted.contains(Window.CaptureId) &&
                     static_cast<std::int64_t>(Window.Events.size()) == Seal->second.Recorded)
                Result.Coverage[Window.CaptureId] = {Seal->second.ElapsedMs,
                                                     static_cast<std::size_t>(Seal->second.Dropped)};
            Result.Data.Windows.push_back(std::move(Window));
        }
        return EStatus::Ok;
    }

    static EStatus Load(const FCatalog& Catalog, const FPolicy& Policy, const std::string& Project,
                        bool bBuild, const std::atomic<bool>& Stop, FIndexResult& Result)
    {
        FDatabase Db;
        const auto Path = Catalog.Studio / (bBuild ? "index.next" : "index.sqlite");
        if (!Db.Open(Utf8(Path)) || !Db.Execute("PRAGMA trusted_schema=OFF")) return Failure(Db);
        auto Status = bBuild ? Build(Db, Catalog, Stop) : EStatus::Ok;
        if (Status == EStatus::Ok) Status = Query(Db, Catalog, Policy, Project, Stop, Result);
        if (!Db.Close()) return EStatus::DatabaseError;
        if (Status != EStatus::Ok) return Status;
        if (Stop.load()) return EStatus::Cancelled;
        Status = Catalog.CheckFence();
        if (Status != EStatus::Ok) return Status;
        if (bBuild)
        {
            // All handles have closed. A crash in this replacement window can only
            // remove a disposable index. The authoritative files remain independent.
            if (!Catalog.RemoveDatabase("index.sqlite")) return EStatus::FileError;
            std::error_code Error;
            FS::rename(Path, Catalog.Studio / "index.sqlite", Error);
            if (Error) return EStatus::FileError;
        }
        return Catalog.CheckFence();
    }

    static EStatus Run(FCatalog& Catalog, const FIndexRequest& Request, const FPolicy& Policy,
                       const std::atomic<bool>& Stop, const FSnapshot* Preview, FIndexResult& Result)
    {
        // A content-free SQLite write lease serializes editor processes and is released
        // by the OS after a crash. The runtime never takes this lock.
        FDatabase Lease;
        if (!Lease.Open(Utf8(Catalog.Studio / "writer.sqlite")) || !Lease.Execute("PRAGMA trusted_schema=OFF"))
            return Failure(Lease);
        FTransaction Guard(Lease);
        if (!Guard.bActive || !Lease.Execute("CREATE TABLE IF NOT EXISTS writer(id INTEGER PRIMARY KEY)") ||
            !Lease.Execute("INSERT OR REPLACE INTO writer VALUES(1)")) return Failure(Lease);
        auto Status = Catalog.Discover(Request, Policy, Stop, Preview);
        const bool bQuery = Request.Action == EIndexAction::Query;
        const std::string Filter = bQuery ? Request.ProjectId : std::string{};
        if (Status == EStatus::Ok && bQuery)
        {
            std::error_code Error;
            if (FS::exists(Catalog.Studio / "index.sqlite", Error))
            {
                Status = Load(Catalog, Policy, Filter, false, Stop, Result);
                if (Status == EStatus::Ok) return EStatus::Ok;
                if (Status == EStatus::DatabaseError)
                {
                    Result = {};
                    Status = EStatus::Ok; // Stale, missing schema or corrupt cache. Rebuild from sources.
                }
            }
            else if (Error) Status = EStatus::FileError;
        }
        if (Status == EStatus::Ok) Status = Load(Catalog, Policy, Filter, true, Stop, Result);
        if (Status != EStatus::Ok)
        {
            if (!Catalog.RemoveDatabase("index.next")) return EStatus::FileError;
            if (Status != EStatus::Erased && Catalog.CheckFence() == EStatus::Erased) Status = EStatus::Erased;
            if ((Status == EStatus::Erased || Status == EStatus::Invalid || Status == EStatus::FileError) &&
                !Catalog.RemoveDatabase("index.sqlite")) return EStatus::FileError;
            if (Status == EStatus::Erased) return Catalog.ResumeErasure();
        }
        return Status;
    }
}

namespace ExtendedAnalytics
{
    FIndexResult RunIndex(const FIndexRequest& Request, const FPolicy& Policy, const std::atomic<bool>& Stop,
                          const FSnapshot* Preview)
    {
        IndexPrivate::FCatalog Catalog;
        FIndexResult Result;
        auto Status = Stop.load() ? EIndexStatus::Cancelled : Catalog.Prepare(Request);
        if (Status == EIndexStatus::Ok)
        {
            // Managed copies already use canonical role names. Never remap an accepted row.
            FPolicy StoredPolicy;
            StoredPolicy.ExtraEventNames = Policy.ExtraEventNames;
            Status = IndexPrivate::Run(Catalog, Request, StoredPolicy, Stop, Preview, Result);
        }
        if (Status != EIndexStatus::Ok) Result = {};
        Result.Status = Status;
        return Result;
    }
}
