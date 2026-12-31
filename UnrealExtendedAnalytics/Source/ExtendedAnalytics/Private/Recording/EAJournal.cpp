// Copyright Moon Punch Games. All Rights Reserved.
#include "Recording/EAJournal.h"
#if EA_DESKTOP_JOURNAL

#ifndef EA_RECORDER_STANDALONE
#include "ProfilingDebugging/CpuProfilerTrace.h"
#endif
#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>
#include <vector>
#ifdef _WIN32
#include <io.h>
#include <thread>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace EARecording
{
    namespace FS = std::filesystem;

    static bool Label(std::string_view S, std::size_t Limit = 64, bool Build = false)
    {
        if (S.empty() || S.size() > Limit || S.back() == '.' || S.find("..") != S.npos) return false;
        for (char C : S)
            if (!Lower(C) && !Digit(C) && !(C >= 'A' && C <= 'Z') && C != '_' && C != '-' && C != '.' &&
                !(Build && C == '+')) return false;
        return true;
    }

    bool FConfig::Valid(bool EraseOnly) const
    {
        if (!Root.is_absolute() || !Guid(Capture)) return false;
        if (EraseOnly) return ValidProject(Project) && (Session.empty() || Guid(Session));
        return Guid(Session) && Utc(StartedUtc) && Cutoff >= 0 && ValidSettings();
    }

    bool FConfig::ValidSettings() const
    {
        if (!ValidProject(Project) || !Label(Build, 64, true) || !Label(Platform) ||
            !Label(Environment) || ExtraNames.size() > 128) return false;
        for (const auto& Name : ExtraNames) if (!Label(Name, 128)) return false;
        return QueueCount && QueueCount <= 16384 && QueueBytes >= EventBytes && QueueBytes <= (64u << 20) &&
            EventBytes >= 512 && EventBytes <= 8192 && SegmentBytes >= EventBytes && SegmentBytes <= (16u << 20) &&
            HistoryBytes >= SegmentBytes && HistoryBytes <= (4ULL << 30) && RetentionDays >= 1 && RetentionDays <= 365;
    }

    static bool Measurement(std::string_view S)
    {
        if (S.empty() || S.size() > 64) return false;
        std::size_t I = S[0] == '-' ? 1 : 0;
        auto Digits = [&]()
        {
            const auto Begin = I;
            while (I < S.size() && Digit(S[I])) ++I;
            return I > Begin;
        };
        if (I < S.size() && S[I] == '0') ++I;
        else if (!Digits()) return false;
        if (I < S.size() && S[I] == '.') { ++I; if (!Digits()) return false; }
        if (I < S.size() && (S[I] == 'e' || S[I] == 'E'))
        {
            ++I;
            if (I < S.size() && (S[I] == '+' || S[I] == '-')) ++I;
            if (!Digits()) return false;
        }
        if (I != S.size()) return false;
        std::istringstream Input{std::string(S)};
        Input.imbue(std::locale::classic());
        double Value = 0;
        return (Input >> Value) && Input.eof() && std::isfinite(Value);
    }

    static bool Allowed(std::string_view Key, const std::string& Value)
    {
        if (Key == "value") return Measurement(Value);
        if (Key != "amount" && Key != "score" && Key != "scale" &&
            Key != "durationSeconds" && Key != "duration_ms") return Label(Value);
        if (Value.empty() || Value.size() > 20 || Value.starts_with("-0") ||
            (Value.size() > 1 && Value[0] == '0')) return false;
        std::int64_t N = 0;
        const auto End = Value.data() + Value.size();
        const auto Result = std::from_chars(Value.data(), End, N);
        return Result.ec == std::errc{} && Result.ptr == End && (Key == "score" || N >= 0) &&
            (Key != "amount" || N > 0) && (Key != "scale" || N <= 18);
    }

    static std::string Encode(const FConfig& C, const FRow& Row)
    {
        const auto& N = Row.Name;
        if (!Utc(Row.Timestamp) || (N != "session_start" && N != "session_end" && N != "level_started" &&
            N != "level_completed" && N != "level_failed" && N != "resource_source" && N != "resource_sink" &&
            N != "design_event" && !C.ExtraNames.contains(N))) return {};
        // Every substituted string has already passed an ASCII grammar excluding quotes and backslashes.
        std::string Line = "{\"schemaVersion\":1,\"projectId\":\"" + C.Project + "\",\"sessionId\":\"" + C.Session +
            "\",\"captureId\":\"" + C.Capture + "\",\"sequence\":\"" + std::to_string(Row.Sequence) +
            "\",\"timestamp\":\"" + Row.Timestamp + "\",\"build\":\"" + C.Build + "\",\"platform\":\"" +
            C.Platform + "\",\"environment\":\"" + C.Environment + "\",\"name\":\"" + N + "\",\"attributes\":{";
        bool First = true;
        for (const char* Key : Columns)
        {
            const auto It = Row.Fields.find(Key);
            if (It == Row.Fields.end()) continue;
            if (!Allowed(Key, It->second)) return {};
            if (!First) Line += ',';
            First = false;
            Line += '"';
            Line += Key;
            Line += "\":\"" + It->second + "\"";
        }
        return Line + "}}\n";
    }

    FJournal::FJournal(FConfig Config, bool EraseOnly) : Policy(std::move(Config))
    {
        if (!Policy.Valid(EraseOnly))
        {
            State.Error = "Invalid configuration";
            State.Phase = EraseOnly ? EPhase::EraseFailed : EPhase::Failed;
            return;
        }
        Manifest = {Policy.Project, Policy.Session, Policy.Capture, Policy.StartedUtc, {}};
        Project = Policy.Root / Policy.Project;
        Sessions = Project / "Sessions";
        Erased = Project / "Erased";
        Folder = Sessions / Policy.Capture;
        EraseRequested = EraseOnly;
        if (EraseOnly) State.Phase = EPhase::Revoking;
    }

    FJournal::~FJournal() { if (Stream) std::fclose(Stream); }

    FSnapshot FJournal::Snapshot() const
    {
        std::lock_guard Lock(Gate);
        return State;
    }

    // Merge adjacent ranges, including N+1 delivered before N. Bound memory under sparse input.
    bool FJournal::Remember(std::int64_t N)
    {
        auto Next = Seen.upper_bound(N);
        auto Prev = Next == Seen.begin() ? Seen.end() : std::prev(Next);
        if (Prev != Seen.end() && Prev->second >= N) return false;
        const bool JoinLeft = Prev != Seen.end() && Prev->second == N - 1;
        const bool JoinRight = Next != Seen.end() && Next->first - 1 == N;
        if (!JoinLeft && !JoinRight && Seen.size() >= 4096) return false;
        const auto Last = JoinRight ? Next->second : N;
        if (JoinRight) Seen.erase(Next);
        if (JoinLeft) Prev->second = Last;
        else Seen.emplace(N, Last);
        return true;
    }

    bool FJournal::Enqueue(const FRow& Row)
    {
        if (Row.Sequence <= Policy.Cutoff || Snapshot().Phase != EPhase::Open) return false;
        auto Bytes = Encode(Policy, Row);
        std::lock_guard Lock(Gate);
        if (State.Phase != EPhase::Open) return false;
        if (Bytes.empty() || Bytes.size() > Policy.EventBytes || State.Queued >= Policy.QueueCount ||
            State.QueuedBytes + Bytes.size() > Policy.QueueBytes || !Remember(Row.Sequence))
        {
            ++State.Dropped;
            return false;
        }
        ++State.Queued;
        State.QueuedBytes += Bytes.size();
        Queue.emplace_back(std::move(Bytes));
        return true;
    }

    void FJournal::Stop(std::string EndedUtc)
    {
        std::lock_guard Lock(Gate);
        if (State.Phase != EPhase::Open) return;
        Manifest.EndedUtc = std::move(EndedUtc);
        Manifest.ElapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(FClock::now() - StartedAt).count();
        State.Phase = EPhase::Stopping;
    }

    bool FJournal::Revoke()
    {
        std::lock_guard Lock(Gate);
        if (!State.Pending()) return false;
        State.Phase = EPhase::Revoking;
        State.Dropped += State.Queued;
        Queue.clear();
        State.Queued = State.QueuedBytes = 0;
        return true;
    }

    void FJournal::Fail(const char* Why)
    {
        if (Stream) { std::fclose(Stream); Stream = nullptr; }
        // Unsealed data after an IO error cannot be trusted. Best effort purge, then
        // explicitly expose a failed cleanup so the host can retry when storage recovers.
        const bool Removed = !Initialized || Erase(Policy.Capture, Policy.Session);
        std::lock_guard Lock(Gate);
        if (State.Phase == EPhase::Revoking) return;
        State.Phase = Removed ? EPhase::Failed : EPhase::EraseFailed;
        State.Error = Why;
        State.Dropped += State.Queued;
        Queue.clear();
        State.Queued = State.QueuedBytes = 0;
    }

    static FS::file_type Type(const FS::path& File)
    {
        std::error_code Ec;
        return FS::symlink_status(File, Ec).type();
    }

    static bool Directory(const FS::path& Dir, bool Exclusive = false)
    {
        std::error_code Ec;
        const bool Created = FS::create_directory(Dir, Ec);
        if (Ec || (Exclusive && !Created) || Type(Dir) != FS::file_type::directory) return false;
#ifndef _WIN32
        const auto Current = FS::status(Dir, Ec).permissions();
        if (Ec) return false;
        if (!Created && (Current & FS::perms::owner_all) != FS::perms::owner_all) return false;
        if (Created || (Current & (FS::perms::group_all | FS::perms::others_all)) != FS::perms::none)
            FS::permissions(Dir, FS::perms::owner_all, FS::perm_options::replace, Ec);
        if (Ec) return false;
        const auto Mode = FS::status(Dir, Ec).permissions();
        if (Ec || (Mode & (FS::perms::group_all | FS::perms::others_all)) != FS::perms::none) return false;
#endif
        return true;
    }

    static std::FILE* OpenFile(const FS::path& Path, bool Write)
    {
#ifdef _WIN32
        std::FILE* File = nullptr;
        return _wfopen_s(&File, Path.c_str(), Write ? L"wbx" : L"rb") == 0 ? File : nullptr;
#else
        auto* File = std::fopen(Path.c_str(), Write ? "wbx" : "rb");
        if (Write && File && fchmod(fileno(File), S_IRUSR | S_IWUSR) != 0)
        {
            std::fclose(File);
            return nullptr;
        }
        return File;
#endif
    }

    static bool Sync(std::FILE* File)
    {
        if (std::fflush(File) != 0) return false;
#ifdef _WIN32
        return _commit(_fileno(File)) == 0;
#else
        return fsync(fileno(File)) == 0;
#endif
    }

    static bool Move(const FS::path& From, const FS::path& To, bool Replace = false)
    {
        if (Type(From) != FS::file_type::regular) return false;
        const auto Kind = Type(To);
        if (Kind != FS::file_type::not_found && (!Replace || Kind != FS::file_type::regular)) return false;
        std::error_code Ec;
        FS::rename(From, To, Ec);
        return !Ec;
    }

    static bool AtomicFile(const FS::path& Path, const std::string& Bytes, bool Replace = false)
    {
        FS::path Temp = Path;
        Temp += ".tmp";
        auto* File = OpenFile(Temp, true);
        if (!File) return false;
        const bool Ok = std::fwrite(Bytes.data(), 1, Bytes.size(), File) == Bytes.size() && Sync(File);
        if (std::fclose(File) == 0 && Ok && Move(Temp, Path, Replace)) return true;
        std::error_code Ec;
        FS::remove(Temp, Ec);
        return false;
    }

    static bool ReadSeal(const FS::path& Dir, FManifest& Out)
    {
        const auto Path = Dir / "manifest.json";
        std::error_code Ec;
        if (Type(Path) != FS::file_type::regular || FS::hard_link_count(Path, Ec) != 1 || Ec) return false;
        auto* File = OpenFile(Path, false);
        if (!File) return false;
        char Bytes[1025];
        const auto Count = std::fread(Bytes, 1, sizeof(Bytes), File);
        const bool Complete = std::feof(File) && !std::ferror(File);
        return std::fclose(File) == 0 && Complete && ParseManifest({Bytes, Count}, Out);
    }

    static std::string AsciiName(const FS::path& Path)
    {
        const auto Name = Path.filename().native();
        std::string Out;
        for (const auto C : Name)
        {
            if (static_cast<unsigned>(C) > 127) return {};
            Out += static_cast<char>(C);
        }
        return Out;
    }

    static bool Managed(std::string Name)
    {
        if (Name == "manifest.json" || Name == "manifest.json.tmp" ||
            Name == "checkpoint.json" || Name == "checkpoint.json.tmp") return true;
        if (Name.ends_with(".part")) Name.resize(Name.size() - 5);
        return Name.size() == 12 && Name.ends_with(".jsonl") && Name.substr(0, 6) != "000000" &&
            std::all_of(Name.begin(), Name.begin() + 6, Digit);
    }

    static bool Scan(const FS::path& Dir, std::uintmax_t& Bytes, bool Delete)
    {
        std::error_code Ec;
        FS::directory_iterator It(Dir, Ec);
        while (!Ec && It != FS::directory_iterator{})
        {
            const auto File = It->path();
            It.increment(Ec);
            if (Ec || !Managed(AsciiName(File)) || Type(File) != FS::file_type::regular ||
                FS::hard_link_count(File, Ec) != 1 || Ec) return false;
            if (Delete)
            {
                if (!FS::remove(File, Ec) || Ec) return false;
            }
            else
            {
                const auto Size = FS::file_size(File, Ec);
                if (Ec || Size > (4ULL << 30) || Bytes > (4ULL << 30)) return false;
                Bytes += Size;
            }
        }
        return !Ec;
    }

    bool FJournal::EnsureLayout()
    {
        // The host's Saved directory is the trust boundary. Never traverse linked children.
        std::error_code Ec;
        FS::create_directories(Policy.Root.parent_path(), Ec);
        return !Ec && Directory(Policy.Root) && Directory(Project) && Directory(Sessions) && Directory(Erased);
    }

    static bool SessionErased(const FConfig& C)
    {
        const auto Studio = C.Root / ".studio";
        const auto Deleted = Studio / "deleted";
        if (Type(Studio) == FS::file_type::not_found) return false;
        if (Type(Studio) != FS::file_type::directory) return true;
        if (Type(Deleted) == FS::file_type::not_found) return false;
        if (Type(Deleted) != FS::file_type::directory) return true;
        std::string Key = "p";
        constexpr char Hex[] = "0123456789abcdef";
        for (const unsigned char Ch : C.Project)
        {
            Key += Hex[Ch / 16];
            Key += Hex[Ch % 16];
        }
        return Type(Deleted / (Key + "_" + C.Session + ".gone")) != FS::file_type::not_found;
    }

    bool FJournal::Writable()
    {
        return Type(Policy.Root) == FS::file_type::directory && Type(Project) == FS::file_type::directory &&
            Type(Sessions) == FS::file_type::directory && Type(Folder) == FS::file_type::directory &&
            Type(Erased) == FS::file_type::directory && Type(Erased / (Policy.Capture + ".erased")) == FS::file_type::not_found &&
            !SessionErased(Policy);
    }

    bool FJournal::Erase(const std::string& Capture, const std::string& Session)
    {
        if (!Guid(Capture) || !EnsureLayout()) return false;
        const auto Dir = Sessions / Capture;
        const auto Marker = Erased / (Capture + ".erased");
        const auto Kind = Type(Dir);
        std::string Id = Session;
        if (Id.empty() && Kind == FS::file_type::directory)
        {
            FManifest M;
            if (ReadSeal(Dir, M) && M.ProjectId == Policy.Project && M.CaptureId == Capture) Id = M.SessionId;
        }
        // A durable suppression marker precedes any unlink. A failed unlink remains retryable.
        if (Type(Marker) == FS::file_type::not_found)
        {
            auto Temp = Marker;
            Temp += ".tmp";
            std::error_code TempError;
            // Retry a crash between creating and publishing a marker, without following links.
            if (Type(Temp) == FS::file_type::regular && (!FS::remove(Temp, TempError) || TempError)) return false;
            if (!AtomicFile(Marker, Id.empty() ? "" : Id + "\n")) return false;
        }
        if (Type(Marker) != FS::file_type::regular) return false;
        if (Kind == FS::file_type::not_found) return true;
        std::error_code Ec;
        std::uintmax_t Ignored = 0;
        if (Kind != FS::file_type::directory || !Scan(Dir, Ignored, true)) return false;
        if (FS::remove(Dir, Ec)) return true;
#ifdef _WIN32
        // Windows can return ERROR_DIR_NOT_EMPTY while a just-unlinked segment is still
        // delete-pending. On the writer only, retry the empty directory, never its contents.
        for (int Attempt = 0; Attempt < 5 && Ec.value() == 145; ++Attempt)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (Type(Dir) != FS::file_type::directory) return false;
            if (FS::remove(Dir, Ec)) return true;
        }
#endif
        return false;
    }

    bool FJournal::ReserveSegment()
    {
        struct FCandidate
        {
            std::string Capture, Session;
            FS::file_time_type Time;
            std::uintmax_t Bytes;
        };
        std::vector<FCandidate> History;
        std::uintmax_t Total = Policy.SegmentBytes;
        std::error_code Ec;
        FS::directory_iterator It(Sessions, Ec);
        while (!Ec && It != FS::directory_iterator{})
        {
            const auto Dir = It->path();
            It.increment(Ec);
            const auto Id = AsciiName(Dir);
            if (!Guid(Id)) continue;
            std::uintmax_t Size = 0;
            if (Ec || Type(Dir) != FS::file_type::directory || !Scan(Dir, Size, false)) return false;
            Total += Size;
            FManifest M;
            if (Id != Policy.Capture && ReadSeal(Dir, M) && M.ProjectId == Policy.Project && M.CaptureId == Id)
            {
                const auto Time = FS::last_write_time(Dir / "manifest.json", Ec);
                if (Ec || History.size() >= 65536) return false;
                History.push_back({Id, M.SessionId, Time, Size});
            }
        }
        if (Ec) return false;
        std::sort(History.begin(), History.end(), [](const FCandidate& A, const FCandidate& B){ return A.Time < B.Time; });
        const auto Oldest = FS::file_time_type::clock::now() - std::chrono::hours(24 * Policy.RetentionDays);
        for (const auto& Entry : History)
        {
            if (Entry.Time >= Oldest && Total <= Policy.HistoryBytes) break;
            if (!Erase(Entry.Capture, Entry.Session)) return false;
            Total -= Entry.Bytes;
        }
        return Total <= Policy.HistoryBytes;
    }

    bool FJournal::OpenNext()
    {
        if (!Initialized)
        {
            // Reject tombstones before recreating a just-erased directory. Windows can keep a
            // removed directory pending while another handle closes. Writable rechecks after creation.
            if (!EnsureLayout() || Type(Erased / (Policy.Capture + ".erased")) != FS::file_type::not_found ||
                SessionErased(Policy) || !Directory(Folder, true)) return false;
            Initialized = true;
        }
        if (!Writable() || Manifest.SegmentCount >= 999999 || !ReserveSegment()) return false;
        Part = Folder / (SegmentName(Manifest.SegmentCount + 1) + ".part");
        Stream = OpenFile(Part, true);
        if (!Stream) return false;
        ++Manifest.SegmentCount;
        Offset = 0;
        OpenedAt = FClock::now();
        return true;
    }

    bool FJournal::Checkpoint()
    {
#ifndef EA_RECORDER_STANDALONE
        TRACE_CPUPROFILER_EVENT_SCOPE(EAStudio_CheckpointIO);
#endif
        if (!Stream) return false;
#ifdef EA_RECORDER_STANDALONE
        if (!(SyncForTest ? SyncForTest(Stream) : Sync(Stream))) return false;
#else
        if (!Sync(Stream)) return false;
#endif
        // A revoke can arrive while the filesystem is blocked. Do not advance the
        // recoverable prefix after it returns. Keep disk operations outside Gate.
        if (!Writable() || Snapshot().Phase == EPhase::Revoking) return false;
        const std::string Data = "{\"schemaVersion\":1,\"sessionId\":\"" + Policy.Session +
            "\",\"segment\":" + std::to_string(Manifest.SegmentCount) + ",\"offset\":" + std::to_string(Offset) + "}\n";
        if (!AtomicFile(Folder / "checkpoint.json", Data, true)) return false;
        std::lock_guard Lock(Gate);
        State.LastFlushUnix = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        State.Recorded = Manifest.Recorded;
        return true;
    }

    bool FJournal::Rotate()
    {
        if (!Stream) return true;
        if (!Checkpoint()) return false;
        auto* Closing = Stream;
        Stream = nullptr;
        return std::fclose(Closing) == 0 && Move(Part, Folder / SegmentName(Manifest.SegmentCount));
    }

    bool FJournal::Publish()
    {
        if (!Rotate() || !Writable()) return false;
        const auto Current = Snapshot();
        if (Current.Phase != EPhase::Stopping) return false;
        Manifest.Dropped = Current.Dropped;
        const auto Seal = WriteManifest(Manifest);
        return !Seal.empty() && AtomicFile(Folder / "manifest.json", Seal);
    }

    void FJournal::Pump()
    {
        auto Current = Snapshot();
        if (!Current.Pending()) return;
        if (Current.Phase == EPhase::Revoking)
        {
            if (Stream) { std::fclose(Stream); Stream = nullptr; }
            // A newly granted capture revoked before its first write never reached disk.
            const bool Ok = (!Initialized && !EraseRequested) || Erase(Policy.Capture, Policy.Session);
            std::lock_guard Lock(Gate);
            State.Phase = Ok ? EPhase::Erased : EPhase::EraseFailed;
            State.Error = Ok ? "" : "Erase failed; retry required";
            return;
        }

        if (Initialized && !Writable()) { Fail("Storage inaccessible or capture blocked"); return; }
        bool Dirty = false;
        // Limit work per visit. Quota accounts for the one record in flight until its write returns.
        for (std::size_t I = 0; I < 512; ++I)
        {
            std::string Line;
            {
                std::lock_guard Lock(Gate);
                if (State.Phase == EPhase::Revoking) return;
                if (Queue.empty()) break;
                Line = std::move(Queue.front());
                Queue.pop_front();
            }
            if (Stream && (Offset + Line.size() > Policy.SegmentBytes ||
                FClock::now() - OpenedAt >= std::chrono::minutes(1)))
            {
                if (!Rotate()) { Fail("Segment flush or rotation failed"); return; }
            }
            if (!Stream && !OpenNext()) { Fail("Open failed; check permissions, path or quota"); return; }
#ifdef EA_RECORDER_STANDALONE
            if (BeforeWrite) BeforeWrite(*this);
#endif
            if (Snapshot().Phase == EPhase::Revoking) return;
#ifdef EA_RECORDER_STANDALONE
            const auto Written = WriteForTest(Line.data(), 1, Line.size(), Stream);
#else
            const auto Written = std::fwrite(Line.data(), 1, Line.size(), Stream);
#endif
            if (Written != Line.size()) { Fail("Write failed"); return; }
            ++Manifest.Recorded;
            Offset += Line.size();
            Dirty = true;
            std::lock_guard Lock(Gate);
            if (State.Phase == EPhase::Revoking) return;
            --State.Queued;
            State.QueuedBytes -= Line.size();
        }

        Current = Snapshot();
        if (Current.Phase == EPhase::Revoking) return;
        if (Current.Phase == EPhase::Stopping && !Current.Queued)
        {
            if (Initialized && !Publish()) { Fail("Failed to seal capture"); return; }
            std::lock_guard Lock(Gate);
            if (State.Phase == EPhase::Stopping) State.Phase = Initialized ? EPhase::Sealed : EPhase::Empty;
        }
        else if (Stream && FClock::now() - OpenedAt >= std::chrono::minutes(1))
        {
            if (!Rotate()) Fail("Timer rotation failed");
        }
        else if (Dirty && !Checkpoint()) Fail("Checkpoint flush failed");
    }
}
#endif
