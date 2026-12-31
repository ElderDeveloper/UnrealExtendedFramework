// Copyright Moon Punch Games. All Rights Reserved.
#include "EAIndexSources.h"

#include "EASessionReader.h"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <utility>
#ifdef _WIN32
#include <io.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ExtendedAnalytics::IndexPrivate
{
    constexpr std::size_t MaxFiles = 8192, MaxRows = 200000, MaxBytes = 128 * 1024 * 1024;

    std::string Utf8(const FS::path& Path)
    {
        const auto Value = Path.u8string();
        return {reinterpret_cast<const char*>(Value.data()), Value.size()};
    }

    // No concatenated value is trusted for persistence. Acceptance requires an exact round
    // trip through the reader, including all attributes, before writing any preview data.
    std::string Encode(const FEvent& E)
    {
        std::string Text = "{\"sessionId\":\"" + E.SessionId + "\",\"timestamp\":\"" + E.Timestamp +
                           "\",\"name\":\"" + E.Name + "\",\"sequence\":";
        if (E.bLegacy)
            Text += std::to_string(E.Sequence);
        else
            Text += "\"" + std::to_string(E.Sequence) + "\",\"schemaVersion\":1,\"projectId\":\"" +
                    E.ProjectId + "\",\"captureId\":\"" + E.CaptureId + "\",\"build\":\"" + E.Build +
                    "\",\"environment\":\"" + E.Environment + "\",\"platform\":\"" + E.Platform + "\"";
        Text += ",\"attributes\":{";
        auto Append = [&](const std::string& Name, const std::string& Value)
        {
            if (Text.back() != '{') Text += ',';
            Text += "\"" + Name + "\":\"" + Value + "\"";
        };
        if (E.bLegacy)
        {
            Append("project", E.ProjectId);
            if (!E.Build.empty()) Append("build", E.Build);
            if (!E.Platform.empty()) Append("platform", E.Platform);
        }
        for (const auto& Pair : E.Attributes) Append(Pair.first, Pair.second);
        return Text + "}}";
    }

    void FChoice::Observe(FEvent&& Value, int Rank)
    {
        if (Rank < Priority)
        {
            ++LowerAuthority;
            return;
        }
        if (Rank > Priority)
        {
            LowerAuthority += EqualAuthority;
            Priority = Rank;
            EqualAuthority = 1;
            Event = std::move(Value);
            bConflict = false;
            return;
        }
        ++EqualAuthority;
        if (Value != Event) bConflict = true;
    }

    // The trusted root is supplied by the editor. Never follow a link in a managed path.
    static bool Missing(const FS::path& Path)
    {
        std::error_code Error;
        return FS::symlink_status(Path, Error).type() == FS::file_type::not_found;
    }

    static bool Folder(const FS::path& Path)
    {
        std::error_code Error;
        return FS::is_directory(FS::symlink_status(Path, Error)) && !Error;
    }

    static bool Regular(const FS::path& Path)
    {
        std::error_code Error;
        return FS::is_regular_file(FS::symlink_status(Path, Error)) && !Error &&
               FS::hard_link_count(Path, Error) == 1 && !Error;
    }

    static bool Ensure(const FS::path& Path)
    {
        std::error_code Error;
        return Folder(Path) || (Missing(Path) && FS::create_directory(Path, Error) && !Error);
    }

    static bool PrivateFolder(const FS::path& Path)
    {
#ifdef _WIN32
        return Ensure(Path);
#else
        std::error_code Error;
        const bool bCreated = FS::create_directory(Path, Error);
        if (Error || !Folder(Path)) return false;
        const auto Mode = FS::status(Path, Error).permissions();
        constexpr auto Shared = FS::perms::group_all | FS::perms::others_all;
        // Honor restrictions on existing directories, including a read-only store.
        if (Error || (!bCreated && (Mode & FS::perms::owner_all) != FS::perms::owner_all)) return false;
        if (bCreated)
            FS::permissions(Path, FS::perms::owner_all, FS::perm_options::replace, Error);
        else if ((Mode & Shared) != FS::perms::none)
            FS::permissions(Path, Shared, FS::perm_options::remove, Error);
        return !Error && (FS::status(Path, Error).permissions() & Shared) == FS::perms::none && !Error;
#endif
    }

    static bool Entries(const FS::path& Path, std::vector<FS::path>& Out)
    {
        if (Missing(Path)) return true;
        if (!Folder(Path)) return false;
        std::error_code Error;
        FS::directory_iterator It(Path, Error);
        for (; !Error && It != FS::directory_iterator(); It.increment(Error))
        {
            if (Out.size() >= MaxFiles) return false;
            Out.push_back(It->path());
        }
        std::sort(Out.begin(), Out.end());
        return !Error;
    }

    static bool ReadSmall(const FS::path& Path, std::string& Out, std::size_t Limit)
    {
        if (!Regular(Path)) return false;
        std::error_code Error;
        const auto Size = FS::file_size(Path, Error);
        if (Error || Size > Limit) return false;
        Out.resize(static_cast<std::size_t>(Size));
        std::ifstream Input(Path, std::ios::binary);
        return Input.read(Out.data(), static_cast<std::streamsize>(Size)) && Input.peek() == EOF && !Input.bad();
    }

    static bool Create(const FS::path& Path, const std::string& Content)
    {
        // Exclusive creation prevents replacement of a link or another writer's marker.
#ifdef _WIN32
        std::FILE* Output = nullptr;
        if (_wfopen_s(&Output, Path.c_str(), L"wbx") != 0 || !Output) return false;
#else
        auto* Output = std::fopen(Path.c_str(), "wbx");
        if (!Output) return false;
        if (fchmod(fileno(Output), S_IRUSR | S_IWUSR) != 0)
        {
            std::fclose(Output);
            return false;
        }
#endif
        const bool bWritten = std::fwrite(Content.data(), 1, Content.size(), Output) == Content.size() &&
                              std::fflush(Output) == 0;
#ifdef _WIN32
        const bool bSynced = bWritten && _commit(_fileno(Output)) == 0;
#else
        const bool bSynced = bWritten && fsync(fileno(Output)) == 0;
#endif
        return std::fclose(Output) == 0 && bSynced;
    }

    static bool RemoveFile(const FS::path& Path)
    {
        std::error_code Error;
        return Missing(Path) || (Regular(Path) && FS::remove(Path, Error) && !Error);
    }

    // Only flat directories owned by this plugin. Remove the seal last so cleanup can resume.
    static bool JournalFile(std::string Name)
    {
        if (Name == "manifest.json" || Name == "manifest.json.tmp" ||
            Name == "checkpoint.json" || Name == "checkpoint.json.tmp") return true;
        if (Name.ends_with(".part")) Name.resize(Name.size() - 5);
        return Name.size() == 12 && Name.ends_with(".jsonl") && Name.substr(0, 6) != "000000" &&
               std::all_of(Name.begin(), Name.begin() + 6, EARecording::Digit);
    }

    static bool RemoveFlat(const FS::path& Path, bool bJournal = false)
    {
        if (Missing(Path)) return true;
        std::vector<FS::path> Children;
        if (!Entries(Path, Children)) return false;
        for (const auto& Child : Children)
            if (!Regular(Child) || (bJournal ? !JournalFile(Utf8(Child.filename())) :
                                     Child.extension() != ".jsonl")) return false;
        for (const auto& Child : Children)
            if (Child.filename() != "manifest.json" && !RemoveFile(Child)) return false;
        std::error_code Error;
        return RemoveFile(Path / "manifest.json") && FS::remove(Path, Error) && !Error;
    }

    bool FCatalog::SafeDatabase(const std::string& Name) const
    {
        for (auto Suffix : {"", "-journal", "-wal", "-shm"})
        {
            const auto Path = Studio / (Name + Suffix);
            if (!Missing(Path) && !Regular(Path)) return false;
        }
        return true;
    }

    bool FCatalog::RemoveDatabase(const std::string& Name) const
    {
        for (auto Suffix : {"", "-journal", "-wal", "-shm"})
            if (!RemoveFile(Studio / (Name + Suffix))) return false;
        return true;
    }

    static bool ProjectName(std::string_view Name)
    {
        if (Name.empty() || Name.size() > 64 || Name.back() == '.' || Name.find("..") != Name.npos) return false;
        for (char C : Name)
            if (!EARecording::Digit(C) && !EARecording::Lower(C) && !(C >= 'A' && C <= 'Z') &&
                C != '-' && C != '_' && C != '.') return false;
        return true;
    }

    // Encode case-sensitive legacy project labels into a single safe filesystem component.
    static std::string ProjectCode(const std::string& Id)
    {
        constexpr char Hex[] = "0123456789abcdef";
        std::string Key = "p";
        for (unsigned char C : Id)
        {
            Key += Hex[C / 16];
            Key += Hex[C % 16];
        }
        return Key + "_";
    }

    static bool DecodeCopy(const FS::path& Path, FSource& Source)
    {
        if (Path.extension() != ".jsonl") return false;
        const auto Label = Utf8(Path.stem());
        const auto End = Label.find('_');
        if (End == Label.npos || End < 3 || End > 129 || End % 2 == 0 || Label.size() < End + 39) return false;
        constexpr std::string_view Hex = "0123456789abcdef";
        for (std::size_t I = 1; I < End; I += 2)
        {
            const auto Hi = Hex.find(Label[I]), Lo = Hex.find(Label[I + 1]);
            if (Hi == Hex.npos || Lo == Hex.npos) return false;
            Source.Project += static_cast<char>(Hi * 16 + Lo);
        }
        Source.Session = Label.substr(End + 1, 36);
        Source.Capture = Label.substr(End + 38);
        Source.Path = Path;
        return ProjectName(Source.Project) && EARecording::Guid(Source.Session) &&
               (Source.Capture == "legacy" || EARecording::Guid(Source.Capture)) &&
               Label == ProjectCode(Source.Project) + Source.Session + "_" + Source.Capture;
    }

    EStatus FCatalog::Prepare(const FIndexRequest& Request)
    {
        if (Request.Root.empty() || Request.Root.find('\0') != std::string::npos) return EStatus::Invalid;
#if defined(__cpp_char8_t)
        auto Input = FS::path(std::u8string(Request.Root.begin(), Request.Root.end()));
#else
        auto Input = FS::u8path(Request.Root);
#endif
        if (!Input.is_absolute()) return EStatus::Invalid;
        for (const auto& Part : Input)
            if (Part == "..") return EStatus::Invalid;
        Root = Input.lexically_normal();
        if (Root == Root.root_path()) return EStatus::Invalid;
        Studio = Root / ".studio";
        FS::path Parent = Root.root_path();
        for (const auto& Part : Root.relative_path())
        {
            Parent /= Part;
            if (Parent == Root && Missing(Parent))
            {
                if (!PrivateFolder(Parent)) return EStatus::FileError;
            }
            else if (!Ensure(Parent)) return EStatus::FileError;
        }
        return PrivateFolder(Studio) && Ensure(Studio / "copies") && Ensure(Studio / "deleted") &&
               Ensure(Studio / "captures") &&
               SafeDatabase("writer.sqlite") && SafeDatabase("index.sqlite") ? EStatus::Ok : EStatus::FileError;
    }

    static bool ScanMarkers(FCatalog& Catalog)
    {
        std::vector<FS::path> Markers, Projects;
        if (!Entries(Catalog.Studio / "deleted", Markers) || !Entries(Catalog.Root, Projects)) return false;
        for (const auto& Marker : Markers)
        {
            FSource Check;
            if (!Regular(Marker) || Marker.extension() != ".gone" ||
                !DecodeCopy(Utf8(Marker.stem()) + "_legacy.jsonl", Check)) return false;
            Catalog.Deleted.insert(Utf8(Marker.stem()));
        }
        for (const auto& Project : Projects)
        {
            const auto Id = Utf8(Project.filename());
            if (!EARecording::ValidProject(Id)) continue;
            if (!Folder(Project)) return false;
            std::vector<FS::path> Revoked;
            if (!Entries(Project / "Erased", Revoked)) return false;
            for (const auto& Marker : Revoked)
            {
                if (Marker.extension() != ".erased") continue;
                const auto Capture = Utf8(Marker.stem());
                std::string Session;
                if (!EARecording::Guid(Capture) || !ReadSmall(Marker, Session, 37)) return false;
                Catalog.Revoked.insert(ProjectCode(Id) + Capture);
                // A recorder may have erased the journal before it could recover an owner.
                // The outside-cache ledger still identifies previously indexed captures.
                if (Session.empty())
                {
                    const auto Known = Catalog.Studio / "captures" / (ProjectCode(Id) + Capture + ".session");
                    if (!Missing(Known) && !ReadSmall(Known, Session, 36)) return false;
                }
                if (!Session.empty())
                {
                    if (Session.back() == '\n') Session.pop_back();
                    if (!EARecording::Guid(Session)) return false;
                    Catalog.ExcludedLegacy.insert(ProjectCode(Id) + Session);
                }
                if (Catalog.Revoked.size() > MaxFiles) return false;
            }
        }
        return true;
    }

    static bool Blocked(const FCatalog& Catalog, const std::string& Project, const std::string& Session,
                        const std::string& Capture)
    {
        const auto Code = ProjectCode(Project);
        return Catalog.Deleted.contains(Code + Session) || Catalog.Revoked.contains(Code + Capture) ||
               (Capture == "legacy" && Catalog.ExcludedLegacy.contains(Code + Session));
    }

    static EStatus Accept(const FCatalog& Catalog, const FPolicy& Policy, const FSnapshot& Preview,
                          const std::atomic<bool>& Stop, FS::path& Published)
    {
        if (Preview.bLimitReached || Preview.Windows.empty() || Preview.Accepted == 0) return EStatus::Invalid;
        if (Preview.Windows.size() > MaxFiles || Preview.Accepted > MaxRows) return EStatus::Limit;
        std::map<std::string, std::string> Files;
        std::size_t Bytes = 0, Rows = 0;
        for (const auto& W : Preview.Windows)
        {
            if (W.Events.empty() || !ProjectName(W.ProjectId) || !EARecording::Guid(W.SessionId) ||
                (W.CaptureId != "legacy" && !EARecording::Guid(W.CaptureId))) return EStatus::Invalid;
            if (Blocked(Catalog, W.ProjectId, W.SessionId, W.CaptureId)) return EStatus::Erased;
            auto& Text = Files[ProjectCode(W.ProjectId) + W.SessionId + "_" + W.CaptureId + ".jsonl"];
            for (const auto& Event : W.Events)
            {
                if (Stop.load()) return EStatus::Cancelled;
                if (Event.ProjectId != W.ProjectId || Event.SessionId != W.SessionId ||
                    Event.CaptureId != W.CaptureId || Event.bLegacy != W.bLegacy) return EStatus::Invalid;
                const auto Line = Encode(Event);
                FEvent Checked;
                std::size_t Ignored = 0;
                if (ReadEvent(Line, Policy, Checked, Ignored) != EReadError::None || Ignored || Event != Checked)
                    return EStatus::Invalid;
                if (++Rows > MaxRows || Line.size() + 1 > MaxBytes - Bytes) return EStatus::Limit;
                Bytes += Line.size() + 1;
                Text += Line;
                Text += '\n';
            }
        }
        if (Rows != Preview.Accepted) return EStatus::Invalid;

        // A content hint makes a repeated acceptance idempotent. Verify all bytes on a
        // collision. No hash serves as event identity, deletion authority or proof of origin.
        std::uint64_t Hint = 14695981039346656037ULL;
        for (const auto& Pair : Files)
            for (unsigned char C : Pair.second) Hint = (Hint ^ C) * 1099511628211ULL;
        const auto Batch = Catalog.Studio / "copies" / std::to_string(Hint);
        if (!Missing(Batch))
        {
            if (!Folder(Batch)) return EStatus::FileError;
            for (const auto& Pair : Files)
            {
                std::string Stored;
                if (!ReadSmall(Batch / Pair.first, Stored, Pair.second.size()) || Stored != Pair.second)
                    return EStatus::FileError;
            }
            return EStatus::Ok;
        }
        const auto Pending = Catalog.Studio / "pending";
        if (!Ensure(Pending)) return EStatus::FileError;
        for (const auto& Pair : Files)
        {
            if (Stop.load()) return EStatus::Cancelled;
            if (!Create(Pending / Pair.first, Pair.second)) return EStatus::FileError;
        }
        std::error_code Error;
        FS::rename(Pending, Batch, Error);
        if (Error) return EStatus::FileError;
        Published = Batch;
        return EStatus::Ok;
    }

    static EStatus Journals(FCatalog& Catalog, const std::atomic<bool>& Stop)
    {
        std::vector<FS::path> Projects;
        if (!Entries(Catalog.Root, Projects)) return EStatus::FileError;
        for (const auto& Project : Projects)
        {
            const auto Id = Utf8(Project.filename());
            if (!EARecording::ValidProject(Id)) continue;
            std::vector<FS::path> Captures;
            if (!Folder(Project) || !Entries(Project / "Sessions", Captures)) return EStatus::FileError;
            for (const auto& Path : Captures)
            {
                if (Stop.load()) return EStatus::Cancelled;
                const auto Capture = Utf8(Path.filename());
                if (!EARecording::Guid(Capture)) continue;
                if (!Folder(Path)) return EStatus::FileError;
                if (Missing(Path / "manifest.json")) continue; // Never inspect active .part data.
                std::string Text;
                EARecording::FManifest Seal;
                if (!ReadSmall(Path / "manifest.json", Text, 1024) || !EARecording::ParseManifest(Text, Seal) ||
                    Seal.ProjectId != Id || Seal.CaptureId != Capture) return EStatus::Invalid;
                const auto Known = Catalog.Studio / "captures" / (ProjectCode(Id) + Capture + ".session");
                if (Missing(Known))
                {
                    if (!Create(Known, Seal.SessionId)) return EStatus::FileError;
                }
                else if (!ReadSmall(Known, Text, 36) || Text != Seal.SessionId) return EStatus::Invalid;
                if (Blocked(Catalog, Id, Seal.SessionId, Capture))
                {
                    const auto Marker = Project / "Erased" / (Capture + ".erased");
                    if (!PrivateFolder(Project / "Erased") || (Missing(Marker) && !Create(Marker, Seal.SessionId + "\n")) ||
                        !RemoveFlat(Path, true)) return EStatus::FileError;
                    continue;
                }
                if (Seal.SegmentCount > static_cast<std::int64_t>(MaxFiles - Catalog.Sources.size()))
                    return EStatus::Limit;
                Catalog.Seals.emplace(FWindowKey{Id, Seal.SessionId, Capture}, Seal);
                for (std::int64_t N = 1; N <= Seal.SegmentCount; ++N)
                {
                    FSource File;
                    File.Path = Path / EARecording::SegmentName(N);
                    File.Project = Id;
                    File.Session = Seal.SessionId;
                    File.Capture = Capture;
                    File.bManaged = true;
                    Catalog.Sources.push_back(std::move(File));
                }
            }
        }
        return EStatus::Ok;
    }

    // This receipt is only an optimization. The tombstones and the authoritative sources
    // are re-read independently on every request, including when this file is absent.
    static bool InvalidateDeleted(const FCatalog& Catalog)
    {
        std::string State;
        for (const auto& Key : Catalog.Deleted) State += "D" + Key + "\n";
        for (const auto& Key : Catalog.Revoked) State += "R" + Key + "\n";
        for (const auto& Key : Catalog.ExcludedLegacy) State += "L" + Key + "\n";
        const auto Receipt = Catalog.Studio / "deletion.state";
        std::string Previous;
        if (!Missing(Catalog.Studio / "index.sqlite-wal") || !Missing(Catalog.Studio / "index.sqlite-shm") ||
            !Missing(Catalog.Studio / "index.sqlite-journal") ||
            (!State.empty() && (!ReadSmall(Receipt, Previous, State.size()) || State != Previous)))
            return Catalog.RemoveDatabase("index.sqlite") && RemoveFile(Receipt) && Create(Receipt, State);
        return true;
    }

    static EStatus Copies(FCatalog& Catalog)
    {
        std::vector<FS::path> Batches;
        if (!Entries(Catalog.Studio / "copies", Batches)) return EStatus::FileError;
        for (const auto& Batch : Batches)
        {
            const auto Id = Utf8(Batch.filename());
            if (Id.empty() || Id.size() > 20 || !std::all_of(Id.begin(), Id.end(), EARecording::Digit))
                return EStatus::FileError;
            std::vector<FS::path> Files;
            if (!Entries(Batch, Files)) return EStatus::FileError;
            for (const auto& Path : Files)
            {
                FSource Source;
                if (!DecodeCopy(Path, Source) || !Regular(Path)) return EStatus::FileError;
                if (Blocked(Catalog, Source.Project, Source.Session, Source.Capture))
                {
                    if (!RemoveFile(Path)) return EStatus::FileError;
                    continue;
                }
                if (Catalog.Sources.size() == MaxFiles) return EStatus::Limit;
                Catalog.Sources.push_back(std::move(Source));
            }
        }
        return EStatus::Ok;
    }

    static EStatus ReadSources(FCatalog& Catalog, const FPolicy& Policy, const std::atomic<bool>& Stop)
    {
        std::array<char, MaxLineBytes + 2> Buffer{};
        std::size_t Bytes = 0, Rows = 0;
        std::map<FWindowKey, std::int64_t> Counts;
        for (auto& File : Catalog.Sources)
        {
            if (!Regular(File.Path)) return EStatus::FileError;
            std::error_code Error;
            const auto Size = FS::file_size(File.Path, Error);
            if (Error || Size == 0) return EStatus::FileError;
            if (Size > MaxBytes - Bytes) return EStatus::Limit;
            Bytes += static_cast<std::size_t>(Size);
            File.Bytes = static_cast<std::int64_t>(Size);
            File.Modified = FS::last_write_time(File.Path, Error);
            if (Error) return EStatus::FileError;
            std::ifstream Input(File.Path, std::ios::binary);
            if (!Input) return EStatus::FileError;
            std::int64_t Offset = 0;
            while (Offset < File.Bytes)
            {
                if (Stop.load()) return EStatus::Cancelled;
                if (++Rows > MaxRows) return EStatus::Limit;
                if (!Input.getline(Buffer.data(), static_cast<std::streamsize>(Buffer.size())) ||
                    Input.eof() || Input.gcount() < 2) return EStatus::Invalid;
                Offset += Input.gcount();
                const std::string_view Line(Buffer.data(), static_cast<std::size_t>(Input.gcount() - 1));
                FEvent Event;
                std::size_t Ignored = 0;
                if (ReadEvent(Line, Policy, Event, Ignored) != EReadError::None || Ignored ||
                    Event.ProjectId != File.Project || Event.SessionId != File.Session ||
                    Event.CaptureId != File.Capture) return EStatus::Invalid;
                File.Sequences.push_back(Event.Sequence);
                const int Rank = File.bManaged ? 3 : Event.bLegacy ? 1 : 2;
                Catalog.Choices[{Event.ProjectId, Event.SessionId, Event.Sequence}].Observe(std::move(Event), Rank);
            }
            if (Offset != File.Bytes || Input.peek() != EOF || Input.bad()) return EStatus::FileError;
            if (File.bManaged)
                Counts[{File.Project, File.Session, File.Capture}] += static_cast<std::int64_t>(File.Sequences.size());
        }
        for (const auto& Seal : Catalog.Seals)
            if (Counts[Seal.first] != Seal.second.Recorded) return EStatus::Invalid;
        return EStatus::Ok;
    }

    EStatus FCatalog::Discover(const FIndexRequest& Request, const FPolicy& Policy,
                               const std::atomic<bool>& Stop, const FSnapshot* Preview)
    {
        if (!RemoveFlat(Studio / "pending") || !RemoveDatabase("index.next")) return EStatus::FileError;
        if (Request.Action == EIndexAction::EraseSession)
        {
            if (!ProjectName(Request.ProjectId) || !EARecording::Guid(Request.SessionId)) return EStatus::Invalid;
            const auto Marker = Studio / "deleted" / (ProjectCode(Request.ProjectId) + Request.SessionId + ".gone");
            if (Missing(Marker) && !Create(Marker, {})) return EStatus::FileError;
        }
        if (!ScanMarkers(*this) || !InvalidateDeleted(*this)) return EStatus::FileError;
        auto Status = Journals(*this, Stop);
        if (Status != EStatus::Ok) return Status;
        if (!ScanMarkers(*this) || !InvalidateDeleted(*this)) return EStatus::FileError;
        // A revoke can arrive between enumeration and the second marker scan.
        // Do not allow the new marker to become the baseline for a stale source.
        for (const auto& File : Sources)
            if (Blocked(*this, File.Project, File.Session, File.Capture)) return EStatus::Erased;

        FS::path Added;
        if (Request.Action == EIndexAction::Accept)
        {
            if (!Preview) return EStatus::Invalid;
            Status = Accept(*this, Policy, *Preview, Stop, Added);
            if (Status != EStatus::Ok) return RemoveFlat(Studio / "pending") ? Status : EStatus::FileError;
        }
        Status = Copies(*this);
        if (Status == EStatus::Ok) Status = ReadSources(*this, Policy, Stop);
        if (Status != EStatus::Ok && !Added.empty() && !RemoveFlat(Added)) return EStatus::FileError;
        return Status;
    }

    EStatus FCatalog::ResumeErasure() const
    {
        FCatalog Recovery;
        Recovery.Root = Root;
        Recovery.Studio = Studio;
        const std::atomic<bool> Continue{false};
        if (!ScanMarkers(Recovery) || Journals(Recovery, Continue) != EStatus::Ok ||
            !ScanMarkers(Recovery) || Copies(Recovery) != EStatus::Ok) return EStatus::FileError;
        return EStatus::Erased;
    }

    EStatus FCatalog::CheckFence() const
    {
        FCatalog Current;
        Current.Root = Root;
        Current.Studio = Studio;
        if (!ScanMarkers(Current)) return EStatus::FileError;
        if (Deleted != Current.Deleted || Revoked != Current.Revoked || ExcludedLegacy != Current.ExcludedLegacy)
            return EStatus::Erased;
        for (const auto& File : Sources)
        {
            std::error_code Error;
            if (!Regular(File.Path) || FS::file_size(File.Path, Error) != static_cast<std::uintmax_t>(File.Bytes) ||
                Error || FS::last_write_time(File.Path, Error) != File.Modified || Error) return EStatus::FileError;
        }
        for (const auto& Entry : Seals)
        {
            const auto& M = Entry.second;
            std::string Seal;
            if (!ReadSmall(Root / M.ProjectId / "Sessions" / M.CaptureId / "manifest.json", Seal, 1024) ||
                Seal != EARecording::WriteManifest(M)) return EStatus::FileError;
        }
        return EStatus::Ok;
    }
}
