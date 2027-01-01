// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#if ESQL_WITH_LINUX_VFS

// Include after SQLiteCore's IncludeSQLite.h (sqlite3.h for the standalone probes).
#include "ESQLLinuxFiles.h"
#include <cerrno>
#include <cstring>
#include <limits.h>
#include <new>
#include <sys/stat.h>
#include <unistd.h>

namespace ESQL::LinuxVfs
{
	struct FDiskFile : sqlite3_file
	{
		const char* Path = nullptr; // Owned by SQLite until xClose returns.
		int Fd = -1;
		int Level = SQLITE_LOCK_NONE;
		bool bReadOnly = false;
		bool bCreatedMain = false;
		bool bDiscard = false;
	};

	inline int WriteError(int Error, int Fallback)
	{
		return Error == ENOSPC || Error == EDQUOT || Error == EFBIG ? SQLITE_FULL : Fallback;
	}

	inline int CloseFile(sqlite3_file* Raw)
	{
		auto* File = static_cast<FDiskFile*>(Raw);
		const bool bRemoved = !File->bDiscard || LinuxFiles::Remove(File->Path, File->Fd);
		// close(2) may release the descriptor even on EINTR. Never retry it.
		const int Result = ::close(File->Fd);
		File->pMethods = nullptr;
		return !bRemoved ? SQLITE_IOERR_DELETE : Result == 0 ? SQLITE_OK : SQLITE_IOERR_CLOSE;
	}

	inline int ReadFile(sqlite3_file* Raw, void* Data, int Count, sqlite3_int64 Offset)
	{
		if (Count < 0 || Offset < 0 || Offset > INT64_MAX - Count)
		{
			return SQLITE_IOERR_READ;
		}
		const ssize_t Read = LinuxFiles::ReadAt(static_cast<FDiskFile*>(Raw)->Fd, Data, Count, Offset);
		if (Read < 0)
		{
			return SQLITE_IOERR_READ;
		}
		if (Read != Count)
		{
			std::memset(static_cast<char*>(Data) + Read, 0, Count - Read);
			return SQLITE_IOERR_SHORT_READ;
		}
		return SQLITE_OK;
	}

	inline int WriteFile(sqlite3_file* Raw, const void* Data, int Count, sqlite3_int64 Offset)
	{
		if (Count < 0 || Offset < 0 || Offset > INT64_MAX - Count)
		{
			return SQLITE_IOERR_WRITE;
		}
		return LinuxFiles::WriteAt(static_cast<FDiskFile*>(Raw)->Fd, Data, Count, Offset)
			? SQLITE_OK : WriteError(errno, SQLITE_IOERR_WRITE);
	}

	inline int TruncateFile(sqlite3_file* Raw, sqlite3_int64 Size)
	{
		const int Fd = static_cast<FDiskFile*>(Raw)->Fd;
		while (::ftruncate(Fd, Size) != 0)
		{
			if (errno != EINTR)
			{
				return WriteError(errno, SQLITE_IOERR_TRUNCATE);
			}
		}
		return SQLITE_OK;
	}

	inline int SyncFile(sqlite3_file* Raw, int)
	{
		return LinuxFiles::Sync(static_cast<FDiskFile*>(Raw)->Fd) ? SQLITE_OK : SQLITE_IOERR_FSYNC;
	}

	inline int FileSize(sqlite3_file* Raw, sqlite3_int64* Out)
	{
		struct stat Info{};
		if (::fstat(static_cast<FDiskFile*>(Raw)->Fd, &Info) != 0)
		{
			return SQLITE_IOERR_FSTAT;
		}
		*Out = Info.st_size;
		return SQLITE_OK;
	}

	// The open file description owns the flock for its entire lifetime. Track
	// pager locks separately so SQLite can still recognize a hot journal.
	inline int LockFileLevel(sqlite3_file* Raw, int Level)
	{
		auto* File = static_cast<FDiskFile*>(Raw);
		if (File->bReadOnly && Level > SQLITE_LOCK_SHARED)
		{
			return SQLITE_READONLY;
		}
		File->Level = Level;
		return SQLITE_OK;
	}

	inline int FileControl(sqlite3_file* Raw, int Op, void* Arg)
	{
		auto* File = static_cast<FDiskFile*>(Raw);
		if (Op == SQLITE_FCNTL_LOCKSTATE)
		{
			*static_cast<int*>(Arg) = File->Level;
			return SQLITE_OK;
		}
		if (Op == SQLITE_FCNTL_HAS_MOVED)
		{
			struct stat Opened{}, Named{};
			*static_cast<int*>(Arg) = ::fstat(File->Fd, &Opened) != 0 || !LinuxFiles::Stat(File->Path, Named)
				|| Opened.st_dev != Named.st_dev || Opened.st_ino != Named.st_ino;
			return SQLITE_OK;
		}
		return SQLITE_NOTFOUND;
	}

	// Version 1, no shared-memory callbacks. The connection sets EXCLUSIVE
	// locking before the first access to a WAL database, including recovery.
	inline const sqlite3_io_methods Methods{
		1, CloseFile, ReadFile, WriteFile, TruncateFile, SyncFile, FileSize,
		LockFileLevel, LockFileLevel,
		[](sqlite3_file* Raw, int* Out)
		{
			*Out = static_cast<FDiskFile*>(Raw)->Level >= SQLITE_LOCK_RESERVED;
			return SQLITE_OK;
		},
		FileControl, [](sqlite3_file*) { return 4096; },
		[](sqlite3_file* Raw) { return static_cast<FDiskFile*>(Raw)->bReadOnly ? SQLITE_IOCAP_IMMUTABLE : 0; },
		nullptr, nullptr, nullptr, nullptr, nullptr, nullptr
	};

	inline int OpenFile(sqlite3_vfs*, const char* Path, sqlite3_file* Raw, int Flags, int* OutFlags)
	{
		auto* File = new (Raw) FDiskFile{};
		const bool bMain = (Flags & SQLITE_OPEN_MAIN_DB) != 0;
		if (!Path || (Flags & SQLITE_OPEN_DELETEONCLOSE) || (!bMain && !(Flags & (SQLITE_OPEN_MAIN_JOURNAL | SQLITE_OPEN_WAL))))
		{
			return SQLITE_CANTOPEN;
		}
		using LinuxFiles::EOpen;
		File->Path = Path;
		File->bReadOnly = (Flags & SQLITE_OPEN_READONLY) != 0;
		const EOpen Mode = File->bReadOnly ? EOpen::Read : !(Flags & SQLITE_OPEN_CREATE) ? EOpen::Write
			: bMain || (Flags & SQLITE_OPEN_EXCLUSIVE) ? EOpen::Create : EOpen::OpenOrCreate;
		File->Fd = LinuxFiles::Open(Path, Mode, bMain);
		if (File->Fd < 0)
		{
			const int Error = errno;
			if (Error == EAGAIN || Error == EBUSY || Error == EEXIST)
			{
				return SQLITE_BUSY;
			}
			return WriteError(Error, Error == EROFS || Error == EACCES ? SQLITE_READONLY : SQLITE_CANTOPEN);
		}
		File->bCreatedMain = bMain && Mode == EOpen::Create;
		File->pMethods = &Methods;
		if (OutFlags)
		{
			*OutFlags = Flags;
		}
		return SQLITE_OK;
	}

	inline void DiscardNewFile(sqlite3* Db)
	{
		sqlite3_file* Raw = nullptr;
		if (sqlite3_file_control(Db, "main", SQLITE_FCNTL_FILE_POINTER, &Raw) == SQLITE_OK && Raw && Raw->pMethods == &Methods)
		{
			auto* File = static_cast<FDiskFile*>(Raw);
			File->bDiscard = File->bCreatedMain;
		}
	}

	inline int PathAccess(sqlite3_vfs*, const char* Path, int Mode, int* Out)
	{
		struct stat Info{};
		*Out = 0;
		if (!LinuxFiles::Stat(Path, Info))
		{
			return errno == ENOENT ? SQLITE_OK : SQLITE_IOERR_ACCESS;
		}
		*Out = Mode == SQLITE_ACCESS_EXISTS ? Info.st_size != 0
			: ::access(Path, Mode == SQLITE_ACCESS_READWRITE ? R_OK | W_OK : R_OK) == 0;
		return SQLITE_OK;
	}

	inline int FullPath(sqlite3_vfs*, const char* Path, int Capacity, char* Out)
	{
		if (!LinuxFiles::ValidPath(Path) || Capacity <= 0 || std::strlen(Path) >= static_cast<size_t>(Capacity))
		{
			return SQLITE_CANTOPEN;
		}
		std::memcpy(Out, Path, std::strlen(Path) + 1);
		return SQLITE_OK;
	}

	inline void Install(sqlite3_vfs& Vfs)
	{
		static_assert(sizeof(off_t) >= sizeof(sqlite3_int64));
		Vfs.szOsFile = sizeof(FDiskFile);
		Vfs.mxPathname = PATH_MAX - 1;
		Vfs.xOpen = OpenFile;
		Vfs.xDelete = [](sqlite3_vfs*, const char* Path, int) { return LinuxFiles::Remove(Path) ? SQLITE_OK : SQLITE_IOERR_DELETE; };
		Vfs.xAccess = PathAccess;
		Vfs.xFullPathname = FullPath;
	}
}

#endif
