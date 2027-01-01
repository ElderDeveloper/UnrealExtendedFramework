// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Host tests for the production Linux VFS and publication primitives. See run.sh.
#include <sqlite3.h>
#include "ESQLLinuxFiles.h"
#include "ESQLLinuxVfs.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
namespace Files = ESQL::LinuxFiles;

#define CHECK(Test) do { if (!(Test)) { std::fprintf(stderr, "Probe.cpp:%d: %s\n", __LINE__, #Test); _exit(2); } } while (false)

// GNU ld redirects the calls in the production headers. Faults are process local.
enum class EFault { None, ShortIO, NoSpace, FileSync, DirectorySync, PublishedSync };
static EFault Fault;
static int Reads, Writes, FileSyncs;
static fs::path Published;

extern "C" ssize_t __real_pread(int, void*, size_t, off_t);
extern "C" ssize_t __real_pwrite(int, const void*, size_t, off_t);
extern "C" int __real_fsync(int);
extern "C" int __real_fdatasync(int);

extern "C" ssize_t __wrap_pread(int Fd, void* Data, size_t Size, off_t Offset)
{
	if (Fault == EFault::ShortIO)
	{
		if (++Reads == 1) { errno = EINTR; return -1; }
		Size = std::min<size_t>(Size, 2);
	}
	return __real_pread(Fd, Data, Size, Offset);
}

extern "C" ssize_t __wrap_pwrite(int Fd, const void* Data, size_t Size, off_t Offset)
{
	if (Fault == EFault::NoSpace) { errno = ENOSPC; return -1; }
	if (Fault == EFault::ShortIO)
	{
		if (++Writes == 1) { errno = EINTR; return -1; }
		Size = std::min<size_t>(Size, 2);
	}
	return __real_pwrite(Fd, Data, Size, Offset);
}

static bool FailSync(int Fd)
{
	struct stat Info{};
	CHECK(fstat(Fd, &Info) == 0);
	const bool bDirectory = S_ISDIR(Info.st_mode);
	if (!bDirectory) ++FileSyncs;
	if ((!bDirectory && Fault == EFault::FileSync) ||
		(bDirectory && Fault == EFault::DirectorySync) ||
		(bDirectory && Fault == EFault::PublishedSync && fs::exists(Published)))
	{
		Fault = EFault::None;
		errno = EIO;
		return true;
	}
	return false;
}

extern "C" int __wrap_fsync(int Fd) { return FailSync(Fd) ? -1 : __real_fsync(Fd); }
extern "C" int __wrap_fdatasync(int Fd) { return FailSync(Fd) ? -1 : __real_fdatasync(Fd); }

static sqlite3_vfs Vfs;
constexpr int Create = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
constexpr int Write = SQLITE_OPEN_READWRITE;
constexpr int Read = SQLITE_OPEN_READONLY;

static int TryOpen(const fs::path& File, int Flags)
{
	sqlite3* Db = nullptr;
	const int Result = sqlite3_open_v2(File.c_str(), &Db, Flags, Vfs.zName);
	CHECK(sqlite3_close(Db) == SQLITE_OK);
	return Result;
}

struct FDatabase
{
	sqlite3* Db = nullptr;

	FDatabase(const fs::path& File, int Flags)
	{
		CHECK(sqlite3_open_v2(File.c_str(), &Db, Flags, Vfs.zName) == SQLITE_OK);
	}
	FDatabase(const FDatabase&) = delete;
	~FDatabase() { CHECK(sqlite3_close(Db) == SQLITE_OK); }

	void Exec(const char* Sql)
	{
		if (sqlite3_exec(Db, Sql, nullptr, nullptr, nullptr) != SQLITE_OK)
		{
			std::fprintf(stderr, "%s: %s\n", Sql, sqlite3_errmsg(Db));
			_exit(2);
		}
	}

	void Expect(const char* Sql, const char* Value)
	{
		sqlite3_stmt* Stmt = nullptr;
		CHECK(sqlite3_prepare_v2(Db, Sql, -1, &Stmt, nullptr) == SQLITE_OK);
		CHECK(sqlite3_step(Stmt) == SQLITE_ROW);
		const auto* Actual = reinterpret_cast<const char*>(sqlite3_column_text(Stmt, 0));
		CHECK(Actual && std::strcmp(Actual, Value) == 0);
		CHECK(sqlite3_step(Stmt) == SQLITE_DONE);
		CHECK(sqlite3_finalize(Stmt) == SQLITE_OK);
	}

	void EnableWal()
	{
		Expect("PRAGMA locking_mode=EXCLUSIVE", "exclusive");
		Expect("PRAGMA journal_mode=WAL", "wal");
		Exec("PRAGMA synchronous=NORMAL; PRAGMA wal_autocheckpoint=0");
		Expect("PRAGMA synchronous", "1");
	}
};

static void TestIO(const fs::path& File)
{
	auto* Raw = static_cast<sqlite3_file*>(sqlite3_malloc(Vfs.szOsFile));
	CHECK(Raw && Vfs.xOpen(&Vfs, File.c_str(), Raw, Create | SQLITE_OPEN_MAIN_DB, nullptr) == SQLITE_OK);
	const sqlite3_io_methods* IO = Raw->pMethods;
	constexpr sqlite3_int64 Offset = (1LL << 32) + 7;
	Fault = EFault::ShortIO;
	CHECK(IO->xWrite(Raw, "abcd", 4, Offset) == SQLITE_OK);
	char Bytes[6] = {'?', '?', '?', '?', '?', '?'};
	CHECK(IO->xRead(Raw, Bytes, 6, Offset) == SQLITE_IOERR_SHORT_READ);
	CHECK(std::memcmp(Bytes, "abcd\0\0", 6) == 0 && Reads >= 3 && Writes >= 3);
	Fault = EFault::NoSpace;
	CHECK(IO->xWrite(Raw, "x", 1, 0) == SQLITE_FULL);
	Fault = EFault::None;
	sqlite3_int64 Size = 0;
	CHECK(IO->xFileSize(Raw, &Size) == SQLITE_OK && Size == Offset + 4);
	CHECK(IO->xTruncate(Raw, 4) == SQLITE_OK);
	CHECK(IO->xFileSize(Raw, &Size) == SQLITE_OK && Size == 4);
	CHECK(IO->xClose(Raw) == SQLITE_OK);
	sqlite3_free(Raw);
	CHECK(Vfs.xDelete(&Vfs, File.c_str(), 1) == SQLITE_OK && !fs::exists(File));
}

static void TestOwnership(const fs::path& Root)
{
	const auto File = Root / "World.db";
	CHECK(TryOpen(File, Write) != SQLITE_OK && !fs::exists(File));
	Fault = EFault::DirectorySync;
	CHECK(TryOpen(File, Create) != SQLITE_OK && Fault == EFault::None && !fs::exists(File));
	{
		FDatabase Candidate(File, Create);
		ESQL::LinuxVfs::DiscardNewFile(Candidate.Db);
	}
	CHECK(!fs::exists(File));
	{
		FDatabase Owner(File, Create);
		Owner.Exec("CREATE TABLE world(id); INSERT INTO world VALUES(7)");
		CHECK(TryOpen(File, Read) == SQLITE_BUSY && TryOpen(File, Write) == SQLITE_BUSY);
		CHECK(!Files::Remove(File.c_str()));
		FDatabase Other(Root / "world.db", Create);
		Other.Exec("CREATE TABLE world(id); INSERT INTO world VALUES(8)");
	}
	CHECK(TryOpen(File, Create) != SQLITE_OK);
	{
		FDatabase Existing(File, Write);
		ESQL::LinuxVfs::DiscardNewFile(Existing.Db);
	}
	{
		FDatabase Reader(File, Read);
		Reader.Expect("SELECT id FROM world", "7");
		CHECK(TryOpen(File, Read) == SQLITE_OK && TryOpen(File, Write) == SQLITE_BUSY);
		CHECK(sqlite3_exec(Reader.Db, "DELETE FROM world", nullptr, nullptr, nullptr) == SQLITE_READONLY);
	}
	fs::create_directory_symlink(Root, Root / "alias");
	fs::create_symlink(File, Root / "link.db");
	CHECK(TryOpen(Root / "./World.db", Read) != SQLITE_OK);
	CHECK(TryOpen(Root / "alias/World.db", Read) != SQLITE_OK);
	CHECK(TryOpen(Root / "link.db", Write) != SQLITE_OK);
	fs::create_hard_link(File, Root / "hard.db");
	CHECK(TryOpen(Root / "hard.db", Read) != SQLITE_OK && TryOpen(File, Write) != SQLITE_OK);
}

static void TestPublication(const fs::path& Root)
{
	using Files::EPublish;
	const auto Draft = Root / "candidate.db";
	Published = Root / "slot.db";
	FDatabase(Draft, Create).Exec("CREATE TABLE slot(id); INSERT INTO slot VALUES(1)");
	for (const char* Suffix : {"-wal", "-journal", "-shm"})
	{
		const auto Sidecar = Published.string() + Suffix;
		CHECK(TryOpen(Sidecar, Create) != SQLITE_OK);
		const int Fd = Files::Open(Sidecar.c_str(), Files::EOpen::Create);
		CHECK(Fd >= 0 && close(Fd) == 0);
		CHECK(TryOpen(Published, Create) != SQLITE_OK);
		CHECK(Files::Publish(Draft.c_str(), Published.c_str(), true) == EPublish::Failed);
		CHECK(!fs::exists(Published) && fs::exists(Sidecar));
		const auto DraftSidecar = Draft.string() + Suffix;
		fs::rename(Sidecar, DraftSidecar);
		CHECK(Files::Publish(Draft.c_str(), Published.c_str(), true) == EPublish::Failed);
		CHECK(fs::remove(DraftSidecar));
	}
	Fault = EFault::PublishedSync;
	CHECK(Files::Publish(Draft.c_str(), Published.c_str(), true) == EPublish::Unknown);
	CHECK(Fault == EFault::None && !fs::exists(Draft));
	FDatabase(Draft, Create).Exec("CREATE TABLE slot(id); INSERT INTO slot VALUES(2)");
	CHECK(Files::Publish(Draft.c_str(), Published.c_str(), true) == EPublish::Failed);
	FDatabase(Published, Read).Expect("SELECT id FROM slot", "1");
	FDatabase(Draft, Read).Expect("SELECT id FROM slot", "2");
	const auto Target = Root / "slots/next.db";
	const int Slots = Files::Directory(Target.parent_path().c_str(), true);
	CHECK(Slots >= 0 && close(Slots) == 0);
	CHECK(Files::Publish(Draft.c_str(), Target.c_str(), true) == EPublish::Published);
	FDatabase(Target, Read).Expect("SELECT id FROM slot", "2");
}

static void TestRace(const fs::path& File)
{
	int Gate[2];
	CHECK(pipe(Gate) == 0);
	const pid_t Child = fork();
	CHECK(Child >= 0);
	if (!Child)
	{
		close(Gate[1]);
		char Start;
		CHECK(read(Gate[0], &Start, 1) == 1);
		_exit(TryOpen(File, Create) == SQLITE_OK ? 0 : 1);
	}
	close(Gate[0]);
	CHECK(write(Gate[1], "!", 1) == 1);
	close(Gate[1]);
	const bool bCreated = TryOpen(File, Create) == SQLITE_OK;
	int Status;
	CHECK(waitpid(Child, &Status, 0) == Child && WIFEXITED(Status));
	CHECK(WEXITSTATUS(Status) == (bCreated ? 1 : 0) && fs::exists(File));
}

static void CrashOwner(const fs::path& File, void (*WriteGroup)(FDatabase&))
{
	// No connection is open at fork. Signal readiness with the owner's handle still live.
	int Ready[2];
	CHECK(pipe(Ready) == 0);
	const pid_t Child = fork();
	CHECK(Child >= 0);
	if (!Child)
	{
		close(Ready[0]);
		alarm(30);
		FDatabase Owner(File, Create);
		WriteGroup(Owner);
		CHECK(write(Ready[1], "!", 1) == 1);
		for (;;) pause();
	}
	close(Ready[1]);
	char Done;
	CHECK(read(Ready[0], &Done, 1) == 1);
	close(Ready[0]);
	CHECK(TryOpen(File, Write) == SQLITE_BUSY && TryOpen(File, Read) == SQLITE_BUSY);
	CHECK(kill(Child, SIGKILL) == 0);
	int Status;
	CHECK(waitpid(Child, &Status, 0) == Child && WIFSIGNALED(Status) && WTERMSIG(Status) == SIGKILL);
	CHECK(TryOpen(File, Read) != SQLITE_OK);
}

static void TestRollbackJournals(const fs::path& Live)
{
	// SQLite can replay another database's WAL against a DELETE-mode main
	// file and still pass quick_check. Reject the mismatch at open.
	const auto Standalone = Live.parent_path() / "standalone.db";
	FDatabase(Standalone, Create).Exec("PRAGMA journal_mode=DELETE; CREATE TABLE world(total); INSERT INTO world VALUES(999)");
	const auto Wal = Live.string() + "-wal";
	const auto StrayWal = Standalone.string() + "-wal";
	fs::copy_file(Wal, StrayWal);
	CHECK(TryOpen(Standalone, Write) == SQLITE_BUSY);
	CHECK(fs::file_size(StrayWal) == fs::file_size(Wal) && fs::remove(StrayWal));
	FDatabase(Standalone, Read).Expect("SELECT total FROM world", "999");

	const auto File = Live.parent_path() / "rollback.db";
	CrashOwner(File, [](FDatabase& Owner)
	{
		Owner.Expect("PRAGMA journal_mode=DELETE", "delete");
		Owner.Exec("PRAGMA synchronous=FULL; PRAGMA cache_size=1; PRAGMA cache_spill=ON");
		Owner.Exec("CREATE TABLE world(total); INSERT INTO world VALUES(10); CREATE TABLE payload(data)");
		// Force uncommitted changes out of the pager cache before killing the writer.
		FileSyncs = 0;
		Owner.Exec("BEGIN IMMEDIATE; UPDATE world SET total=15; INSERT INTO payload VALUES(zeroblob(1048576))");
		CHECK(FileSyncs > 0);
	});
	const auto Journal = File.string() + "-journal";
	const auto StrayJournal = Live.string() + "-journal";
	CHECK(fs::file_size(Journal) > 0);
	fs::copy_file(Journal, StrayJournal);
	CHECK(TryOpen(Live, Write) == SQLITE_BUSY);
	CHECK(fs::file_size(StrayJournal) == fs::file_size(Journal) && fs::remove(StrayJournal));
	// With each file beside its own sidecar, both databases must still recover.
	FDatabase Recovered(File, Write);
	Recovered.EnableWal();
	Recovered.Expect("PRAGMA integrity_check", "ok");
	Recovered.Expect("SELECT total FROM world", "10");
	Recovered.Expect("SELECT count(*) FROM payload", "0");
}

static void TestBackup(FDatabase& Writer, const fs::path& Root)
{
	const auto Draft = Root / "snapshot.tmp";
	const auto Snapshot = Root / "snapshot.db";
	{
		FDatabase Copy(Draft, Create);
		Copy.Expect("PRAGMA locking_mode=EXCLUSIVE", "exclusive");
		auto* Backup = sqlite3_backup_init(Copy.Db, "main", Writer.Db, "main");
		CHECK(Backup && sqlite3_backup_step(Backup, -1) == SQLITE_DONE);
		CHECK(sqlite3_backup_finish(Backup) == SQLITE_OK);
		Copy.Expect("PRAGMA journal_mode=DELETE", "delete");
		Copy.Expect("PRAGMA quick_check(1)", "ok");
	}
	CHECK(Files::Publish(Draft.c_str(), Snapshot.c_str(), true) == Files::EPublish::Published);
	FDatabase Check(Snapshot, Read);
	Check.Expect("PRAGMA journal_mode", "delete");
	Check.Expect("SELECT total FROM world", "15");
	Check.Expect("SELECT count(*) FROM receipt", "1");
}

static void TestWalRecovery(const fs::path& File)
{
	CrashOwner(File, [](FDatabase& Owner)
	{
		Owner.EnableWal();
		Owner.Exec("CREATE TABLE world(total); INSERT INTO world VALUES(10); CREATE TABLE receipt(id PRIMARY KEY)");
		Owner.Expect("PRAGMA wal_checkpoint(TRUNCATE)", "0");
		Owner.Exec("PRAGMA synchronous=FULL; BEGIN IMMEDIATE; UPDATE world SET total=15; INSERT INTO receipt VALUES(1)");
		FileSyncs = 0;
		Owner.Exec("COMMIT");
		CHECK(FileSyncs > 0);
	});
	CHECK(fs::file_size(File.string() + "-wal") > 0);
	TestRollbackJournals(File);
	const auto Stale = File.parent_path() / "main-only.db";
	fs::copy_file(File, Stale);
	FDatabase(Stale, Read).Expect("SELECT total FROM world", "10");
	{
		FDatabase Recovered(File, Write);
		Recovered.EnableWal();
		Recovered.Expect("PRAGMA integrity_check", "ok");
		Recovered.Expect("SELECT total FROM world", "15");
		Recovered.Expect("SELECT count(*) FROM receipt WHERE id=1", "1");
		TestBackup(Recovered, File.parent_path());
		Recovered.Exec("PRAGMA synchronous=FULL; BEGIN; INSERT INTO receipt VALUES(2)");
		Fault = EFault::FileSync;
		CHECK(sqlite3_exec(Recovered.Db, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_IOERR);
		CHECK(Fault == EFault::None);
	}
	// The failed commit has an unknown outcome. Only the acknowledged group must survive.
	FDatabase Reopened(File, Write);
	Reopened.EnableWal();
	Reopened.Expect("PRAGMA integrity_check", "ok");
	Reopened.Expect("SELECT total FROM world", "15");
	Reopened.Expect("SELECT count(*) FROM receipt WHERE id=1", "1");
}

int main()
{
	const auto Root = fs::current_path() / "data";
	CHECK(fs::create_directory(Root));
	Vfs = *sqlite3_vfs_find(nullptr);
	Vfs.zName = "ESQL Linux probe";
	Vfs.pNext = nullptr;
	Vfs.mxPathname = 4096;
	ESQL::LinuxVfs::Install(Vfs);
	CHECK(sqlite3_vfs_register(&Vfs, 0) == SQLITE_OK);
	TestIO(Root / "io.db");
	TestOwnership(Root);
	TestPublication(Root);
	TestRace(Root / "race.db");
	TestWalRecovery(Root / "live.db");
	CHECK(sqlite3_vfs_unregister(&Vfs) == SQLITE_OK);
	std::printf("ESQL Linux VFS tests passed with SQLite %s\n", sqlite3_libversion());
}
