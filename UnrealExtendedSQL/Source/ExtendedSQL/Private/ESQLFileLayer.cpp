// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFileLayer.h"
#include "ESQLFunctionsInternal.h"

#include "IncludeSQLite.h"
#if ESQL_WITH_LINUX_VFS
#include "ESQLLinuxVfs.h"
#endif
#include "Containers/StringConv.h"
#include "HAL/PlatformProcess.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Paths.h"

#if ESQL_WITH_WIN32_VFS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <bcrypt.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#elif ESQL_WITH_MEMORY_VFS
#include "Misc/DateTime.h"
#if ESQL_WITH_CONSOLE_MEMORY
#include "CoreGlobals.h"
#include "HAL/UnrealMemory.h"
#else
THIRD_PARTY_INCLUDES_START
#if PLATFORM_LINUX
#include <errno.h>
#include <sys/random.h>
#else
#include <stdlib.h>
#endif
THIRD_PARTY_INCLUDES_END
#endif
#endif

namespace ESQL::FileLayer
{
	const char* Name()
	{
		return "esql-fs";
	}

	bool IsSupported()
	{
#if ESQL_WITH_LINUX_VFS
		return true;
#else
		return ESQL_WITH_WIN32_VFS != 0;
#endif
	}

#if ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS
	namespace
	{
		sqlite3_vfs Layer{};
#if ESQL_WITH_CONSOLE_MEMORY
		FConsoleRandomSource ConsoleRandom = nullptr;
#endif

#if ESQL_WITH_WIN32_VFS
		// Windows sharing modes enforce ownership across processes and path aliases.
		// In particular OpenWrite(bAppend=true) would create a missing database on
		// an open-existing request, and would also let unrelated readers in.
		struct FWalWrites;
		struct FDiskFile final : sqlite3_file
		{
			HANDLE Handle;
			int Level;
			bool bReadOnly;
			bool bCreatedMain;
			bool bWal;
			FWalWrites* Pending;
		};

		bool SharingError(DWORD Error)
		{
			return Error == ERROR_SHARING_VIOLATION || Error == ERROR_LOCK_VIOLATION;
		}

		// While a scanner looks at a fresh file, Windows can also report a missing right for a moment. SQLite's own layer
		// repeats that error for the same reason. A right that is really missing is reported a second later.
		bool Transient(DWORD Error)
		{
			return SharingError(Error) || Error == ERROR_ACCESS_DENIED;
		}

		bool Retry(TFunctionRef<bool()> Call)
		{
			for (int32 Attempt = 0; Attempt < 10; ++Attempt)
			{
				if (Call()) return true;
				if (!Transient(::GetLastError())) return false;
				FPlatformProcess::SleepNoStats(0.1f);
			}
			return Call();
		}

		// Windows refuses paths from 260 characters unless the program and the system both opt in, or the
		// path has this prefix. The prefix turns off all parsing, so supply a complete path with single
		// backslashes. The engine's own file functions do the same.
		FString Native(FString Path)
		{
			if (Path.Len() >= MAX_PATH && !Path.StartsWith(TEXT("\\\\?\\")))
			{
				Path = FPaths::ConvertRelativePathToFull(Path);
				const bool bShare = Path.StartsWith(TEXT("//"));
				FPaths::RemoveDuplicateSlashes(Path);
				Path.ReplaceCharInline('/', '\\');
				Path.InsertAt(0, bShare ? TEXT("\\\\?\\UNC") : TEXT("\\\\?\\"));
			}
			return Path;
		}

		int WriteError(int Fallback)
		{
			const DWORD Error = ::GetLastError();
			return Error == ERROR_DISK_FULL || Error == ERROR_HANDLE_DISK_FULL ? SQLITE_FULL : Fallback;
		}

		int WriteNow(FDiskFile* File, const void* Buffer, int Size, sqlite3_int64 Offset)
		{
			OVERLAPPED At{};
			At.Offset = static_cast<DWORD>(Offset);
			At.OffsetHigh = static_cast<DWORD>(Offset >> 32);
			DWORD Written = 0;
			if (!::WriteFile(File->Handle, Buffer, Size, &Written, &At))
			{
				return WriteError(SQLITE_IOERR_WRITE);
			}
			return Written == static_cast<DWORD>(Size) ? SQLITE_OK : SQLITE_IOERR_WRITE;
		}

		// SQLite sends each WAL frame as a header followed by a page. Combine
		// adjacent writes only inside one FULL commit on its exclusive handle.
		// Never carry bytes across a read, a seek, a sync or a transaction.
		struct FWalWrites
		{
			static constexpr int32 Capacity = 256 * 1024;
			FDiskFile* File;
			TArray<uint8> Bytes;
			sqlite3_int64 First = 0;
			int Error = SQLITE_OK;

			explicit FWalWrites(FDiskFile* InFile) : File(InFile) { File->Pending = this; }
			void Detach()
			{
				if (File) File->Pending = nullptr;
				File = nullptr;
			}
			~FWalWrites() { Detach(); }

			int Send(const void* Data, int Size, sqlite3_int64 Offset)
			{
				Error = WriteNow(File, Data, Size, Offset);
				// SQLite can read the old WAL pages to roll back before
				// sqlite3_exec returns. Do not replay a write error on reads.
				if (Error != SQLITE_OK) Detach();
				return Error;
			}

			int Drain()
			{
				if (Bytes.Num())
				{
					Send(Bytes.GetData(), Bytes.Num(), First);
					Bytes.Reset();
				}
				return Error;
			}

			int Append(const void* Data, int Size, sqlite3_int64 Offset)
			{
				if (Error != SQLITE_OK) return Error;
				if (Bytes.Num() && (Offset - First != Bytes.Num() || Size > Capacity - Bytes.Num()))
				{
					if (Drain() != SQLITE_OK) return Error;
				}
				if (Size >= Capacity) return Send(Data, Size, Offset);
				if (!Bytes.Num())
				{
					First = Offset;
					Bytes.Reserve(Capacity);
				}
				Bytes.Append(static_cast<const uint8*>(Data), Size);
				return SQLITE_OK;
			}
		};

		int Drain(sqlite3_file* Raw, bool bDetach = false)
		{
			auto* Pending = static_cast<FDiskFile*>(Raw)->Pending;
			if (!Pending) return SQLITE_OK;
			const int Code = Pending->Drain();
			if (bDetach) Pending->Detach();
			return Code;
		}

		int CloseFile(sqlite3_file* Raw)
		{
			auto* File = static_cast<FDiskFile*>(Raw);
			const int Code = Drain(Raw, true);
			const bool bClosed = ::CloseHandle(File->Handle) != 0;
			File->pMethods = nullptr;
			if (Code != SQLITE_OK) return Code;
			return bClosed ? SQLITE_OK : SQLITE_IOERR_CLOSE;
		}

		int ReadAt(sqlite3_file* Raw, void* Buffer, int Size, sqlite3_int64 Offset)
		{
			if (const int Code = Drain(Raw)) return Code;
			OVERLAPPED At{};
			At.Offset = static_cast<DWORD>(Offset);
			At.OffsetHigh = static_cast<DWORD>(Offset >> 32);
			DWORD Received = 0;
			if (!::ReadFile(static_cast<FDiskFile*>(Raw)->Handle, Buffer, Size, &Received, &At)
				&& ::GetLastError() != ERROR_HANDLE_EOF)
			{
				return SQLITE_IOERR_READ;
			}
			if (Received < static_cast<DWORD>(Size))
			{
				// SQLite requires every unread byte to be zero, including reads past EOF.
				FMemory::Memzero(static_cast<uint8*>(Buffer) + Received, Size - Received);
				return SQLITE_IOERR_SHORT_READ;
			}
			return SQLITE_OK;
		}

		int WriteAt(sqlite3_file* Raw, const void* Buffer, int Size, sqlite3_int64 Offset)
		{
			auto* File = static_cast<FDiskFile*>(Raw);
			if (File->bReadOnly) return SQLITE_READONLY;
			return File->Pending ? File->Pending->Append(Buffer, Size, Offset) : WriteNow(File, Buffer, Size, Offset);
		}

		int TruncateFile(sqlite3_file* Raw, sqlite3_int64 Size)
		{
			const auto* File = static_cast<FDiskFile*>(Raw);
			if (File->bReadOnly)
			{
				return SQLITE_READONLY;
			}
			if (const int Code = Drain(Raw)) return Code;
			LARGE_INTEGER End;
			End.QuadPart = Size;
			if (!::SetFilePointerEx(File->Handle, End, nullptr, FILE_BEGIN) || !::SetEndOfFile(File->Handle))
			{
				return WriteError(SQLITE_IOERR_TRUNCATE);
			}
			return SQLITE_OK;
		}

		int SyncFile(sqlite3_file* Raw, int)
		{
			const auto* File = static_cast<FDiskFile*>(Raw);
			// A new or restarted WAL syncs its 32-byte header before the
			// first frame. Flush it on its own, then batch the frames too.
			// At any other boundary detach so writes to the remainder of a
			// padding frame still get their immediate error result.
			auto* Pending = File->Pending;
			const bool bHeader = Pending && Pending->First == 0 && Pending->Bytes.Num() == 32;
			if (const int Code = Drain(Raw, !bHeader)) return Code;
			if (File->bReadOnly || ::FlushFileBuffers(File->Handle)) return SQLITE_OK;
			const int Error = WriteError(SQLITE_IOERR_FSYNC);
			if (bHeader) Pending->Detach();
			return Error;
		}

		int FileSize(sqlite3_file* Raw, sqlite3_int64* Out)
		{
			if (const int Code = Drain(Raw)) return Code;
			LARGE_INTEGER Bytes;
			if (!::GetFileSizeEx(static_cast<FDiskFile*>(Raw)->Handle, &Bytes))
			{
				return SQLITE_IOERR_FSTAT;
			}
			*Out = Bytes.QuadPart;
			return SQLITE_OK;
		}

		// The handle already excludes any competing writer. A shared lock must
		// still allow the pager to detect and recover a hot rollback journal.
		int LockFileLevel(sqlite3_file* Raw, int Level)
		{
			auto* File = static_cast<FDiskFile*>(Raw);
			if (File->bReadOnly && Level > SQLITE_LOCK_SHARED)
			{
				return SQLITE_READONLY;
			}
			File->Level = Level;
			return SQLITE_OK;
		}

		int ReservedLock(sqlite3_file* Raw, int* Out)
		{
			*Out = static_cast<FDiskFile*>(Raw)->Level >= SQLITE_LOCK_RESERVED;
			return SQLITE_OK;
		}

		int FileControl(sqlite3_file* Raw, int Op, void* Arg)
		{
			if (Op == SQLITE_FCNTL_LOCKSTATE)
			{
				*static_cast<int*>(Arg) = static_cast<FDiskFile*>(Raw)->Level;
				return SQLITE_OK;
			}
			return SQLITE_NOTFOUND;
		}

		// Version 1 deliberately omits shared memory. Set locking_mode=EXCLUSIVE
		// before touching a durable file, including one left in WAL after a crash.
		const sqlite3_io_methods Methods{
			1, CloseFile, ReadAt, WriteAt, TruncateFile, SyncFile, FileSize,
			LockFileLevel, LockFileLevel, ReservedLock, FileControl,
			[](sqlite3_file*) { return 4096; },
			[](sqlite3_file* Raw)
			{
				return static_cast<FDiskFile*>(Raw)->bReadOnly ? SQLITE_IOCAP_IMMUTABLE : SQLITE_IOCAP_UNDELETABLE_WHEN_OPEN;
			},
			nullptr, nullptr, nullptr, nullptr, nullptr, nullptr
		};

		bool EmptyOrMissing(const FString& Path)
		{
			const FString Target = Native(Path);
			WIN32_FILE_ATTRIBUTE_DATA Info;
			if (::GetFileAttributesExW(*Target, GetFileExInfoStandard, &Info))
			{
				return (Info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 && Info.nFileSizeLow == 0 && Info.nFileSizeHigh == 0;
			}
			return ::GetLastError() == ERROR_FILE_NOT_FOUND;
		}

		int OpenFileHandle(sqlite3_vfs*, const char* NameUtf8, sqlite3_file* Raw, int Flags, int* OutFlags)
		{
			auto* File = new (Raw) FDiskFile{};
			// The session sets temp_store=MEMORY. Never create anonymous files in
			// the installation directory when a query exceeds the configured limits.
			if (!NameUtf8 || (Flags & SQLITE_OPEN_DELETEONCLOSE))
			{
				return SQLITE_CANTOPEN;
			}
			const FString Path(UTF8_TO_TCHAR(NameUtf8));
			File->bReadOnly = (Flags & SQLITE_OPEN_READONLY) != 0;
			const bool bMain = (Flags & SQLITE_OPEN_MAIN_DB) != 0;
			const bool bNewDatabase = bMain && (Flags & SQLITE_OPEN_CREATE);
			// CreateWorld reserves a new generation. It must never revive an old
			// sidecar or silently open an existing file after a path check raced.
			if (bNewDatabase && (NeedsRecovery(Path) || !EmptyOrMissing(Path + TEXT("-shm"))))
			{
				return SQLITE_BUSY;
			}
			File->bCreatedMain = bNewDatabase;
			File->bWal = (Flags & SQLITE_OPEN_WAL) != 0;
			const DWORD Access = File->bReadOnly ? GENERIC_READ : (GENERIC_READ | GENERIC_WRITE | (bNewDatabase ? DELETE : 0));
			const DWORD Disposition = !(Flags & SQLITE_OPEN_CREATE) ? OPEN_EXISTING :
				(bNewDatabase || (Flags & SQLITE_OPEN_EXCLUSIVE)) ? CREATE_NEW : OPEN_ALWAYS;
			File->Handle = OpenHandle(Path, Access, File->bReadOnly ? FILE_SHARE_READ : 0, Disposition);
			if (File->Handle == INVALID_HANDLE_VALUE)
			{
				return SharingError(::GetLastError()) ? SQLITE_BUSY : WriteError(SQLITE_CANTOPEN);
			}
			// Check sidecars after claiming the handle. Another process can no
			// longer change the database between this check and the snapshot.
			if (File->bReadOnly && bMain && NeedsRecovery(Path))
			{
				::CloseHandle(File->Handle);
				return SQLITE_BUSY;
			}
			File->pMethods = &Methods;
			if (OutFlags)
			{
				*OutFlags = Flags;
			}
			return SQLITE_OK;
		}

		int DeletePath(sqlite3_vfs*, const char* NameUtf8, int)
		{
			const FString Path = Native(UTF8_TO_TCHAR(NameUtf8));
			if (Retry([&Path] { return ::DeleteFileW(*Path) != 0; }))
			{
				return SQLITE_OK;
			}
			const DWORD Error = ::GetLastError();
			return Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND ? SQLITE_IOERR_DELETE_NOENT : SQLITE_IOERR_DELETE;
		}

		int PathAccess(sqlite3_vfs*, const char* NameUtf8, int Mode, int* Out)
		{
			// Keep the converted name alive until GetLastError has read the
			// result, since freeing its allocation may change it.
			const FString Path = Native(UTF8_TO_TCHAR(NameUtf8));
			WIN32_FILE_ATTRIBUTE_DATA Info;
			if (!::GetFileAttributesExW(*Path, GetFileExInfoStandard, &Info))
			{
				const DWORD Error = ::GetLastError();
				*Out = 0;
				return Error == ERROR_FILE_NOT_FOUND || Error == ERROR_PATH_NOT_FOUND ? SQLITE_OK : SQLITE_IOERR_ACCESS;
			}
			// Match SQLite's Win32 VFS when probing for a journal after truncation.
			*Out = Mode == SQLITE_ACCESS_EXISTS ? (Info.nFileSizeHigh != 0 || Info.nFileSizeLow != 0)
				: Mode != SQLITE_ACCESS_READWRITE || !(Info.dwFileAttributes & FILE_ATTRIBUTE_READONLY);
			return SQLITE_OK;
		}

		int FullPath(sqlite3_vfs*, const char* NameUtf8, int Capacity, char* Out)
		{
			const FString Path = FPaths::ConvertRelativePathToFull(UTF8_TO_TCHAR(NameUtf8));
			const FTCHARToUTF8 Utf8(*Path);
			if (Utf8.Length() >= Capacity)
			{
				return SQLITE_CANTOPEN;
			}
			FMemory::Memcpy(Out, Utf8.Get(), Utf8.Length() + 1);
			return SQLITE_OK;
		}

		sqlite3_int64 UtcMilliseconds()
		{
			FILETIME Ticks;
			::GetSystemTimeAsFileTime(&Ticks);
			// Convert 100 ns since 1601-01-01 to milliseconds since Julian day zero.
			return ((static_cast<sqlite3_int64>(Ticks.dwHighDateTime) << 32) | Ticks.dwLowDateTime)
				/ 10000 + 199222286400000LL;
		}

		bool RandomBytes(void* Out, int Count)
		{
			return ::BCryptGenRandom(nullptr, static_cast<PUCHAR>(Out), Count, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
		}
#else
		sqlite3_int64 UtcMilliseconds()
		{
			const FDateTime Now = FDateTime::UtcNow();
			// SQLite counts milliseconds from Julian day zero, 2440587.5 days before Unix time.
			return Now.ToUnixTimestamp() * 1000 + Now.GetMillisecond() + 210866760000000LL;
		}

		bool RandomBytes(void* Out, int Count)
		{
#if ESQL_WITH_CONSOLE_MEMORY
			// A licensed target supplies its own default SQLiteCore VFS. Never call
			// sqlite3_randomness from a VFS callback (it can recurse while seeding).
			// SQLite itself can still call the default VFS when a project supplies
			// our SQL functions with a separate source. Require a valid callback.
			sqlite3_vfs* Source = sqlite3_vfs_find(nullptr);
			if (!Source || Source == &Layer || !Source->xRandomness || Source->xRandomness == Layer.xRandomness)
				return false;
			// VFS randomness is a seed interface. Some implementations require a
			// minimum buffer even when SQL asks for just one byte.
			auto* Cursor = static_cast<uint8*>(Out);
			while (Count > 0)
			{
				constexpr int BlockSize = 32;
				uint8 Block[BlockSize]{};
				if (ConsoleRandom)
				{
					if (!ConsoleRandom(Block, BlockSize)) return false;
				}
				else if (Source->xRandomness(Source, BlockSize, reinterpret_cast<char*>(Block)) != BlockSize) return false;
				// Reject disabled providers that report success but only return zeros.
				bool bAny = false;
				for (const uint8 Byte : Block) bAny |= Byte != 0;
				if (!bAny) return false;
				const int Take = Count < BlockSize ? Count : BlockSize;
				FMemory::Memcpy(Cursor, Block, Take);
				Cursor += Take;
				Count -= Take;
			}
#elif PLATFORM_LINUX
			auto* Cursor = static_cast<uint8*>(Out);
			while (Count > 0)
			{
				const auto Read = ::getrandom(Cursor, Count, 0);
				if (Read < 0 && errno == EINTR) continue;
				if (Read <= 0) return false;
				Cursor += Read;
				Count -= static_cast<int>(Read);
			}
#else
			::arc4random_buf(Out, Count);
#endif
			return true;
		}
#endif

		void RandomNumber(sqlite3_context* Context, int, sqlite3_value**)
		{
			sqlite3_int64 Value;
			if (!RandomBytes(&Value, sizeof(Value)))
			{
				sqlite3_result_error(Context, "System randomness unavailable", -1);
				return;
			}
			// Preserve SQLite's guarantee that abs(random()) cannot overflow.
			sqlite3_result_int64(Context, Value == MIN_int64 ? 0 : Value);
		}

		void RandomBlob(sqlite3_context* Context, int, sqlite3_value** Args)
		{
			const sqlite3_int64 Requested = sqlite3_value_int64(Args[0]);
			if (Requested > sqlite3_limit(sqlite3_context_db_handle(Context), SQLITE_LIMIT_LENGTH, -1))
			{
				sqlite3_result_error_toobig(Context);
				return;
			}
			const int Size = Requested < 1 ? 1 : static_cast<int>(Requested);
			void* Data = sqlite3_malloc(Size);
			if (!Data)
			{
				sqlite3_result_error_nomem(Context);
			}
			else if (!RandomBytes(Data, Size))
			{
				sqlite3_free(Data);
				sqlite3_result_error(Context, "System randomness unavailable", -1);
			}
			else
			{
				sqlite3_result_blob(Context, Data, Size, sqlite3_free);
			}
		}

		template<bool bUpper>
		void AsciiCase(sqlite3_context* Context, int, sqlite3_value** Args)
		{
			const unsigned char* Text = sqlite3_value_text(Args[0]);
			if (!Text)
			{
				return;
			}
			const int Size = sqlite3_value_bytes(Args[0]);
			char* Data = static_cast<char*>(sqlite3_malloc(Size + 1));
			if (!Data)
			{
				sqlite3_result_error_nomem(Context);
				return;
			}
			constexpr int First = bUpper ? 'a' : 'A';
			for (int Index = 0; Index < Size; ++Index)
			{
				const int Byte = Text[Index];
				Data[Index] = static_cast<char>(Byte >= First && Byte < First + 26 ? Byte + (bUpper ? -32 : 32) : Byte);
			}
			Data[Size] = 0;
			sqlite3_result_text(Context, Data, Size, sqlite3_free);
		}

		enum class EMathOp { Power, Root, Ceiling, Truncate };

		template<EMathOp Op>
		void MathValue(sqlite3_context* Context, int Count, sqlite3_value** Args)
		{
			for (int I = 0; I < Count; ++I)
			{
				const int Type = sqlite3_value_numeric_type(Args[I]);
				if (Type != SQLITE_INTEGER && Type != SQLITE_FLOAT) return;
			}
			if constexpr (Op == EMathOp::Ceiling || Op == EMathOp::Truncate)
			{
				if (sqlite3_value_type(Args[0]) == SQLITE_INTEGER)
				{
					sqlite3_result_value(Context, Args[0]);
					return;
				}
			}
			const double Value = sqlite3_value_double(Args[0]);
			if constexpr (Op == EMathOp::Power) sqlite3_result_double(Context, FMath::Pow(Value, sqlite3_value_double(Args[1])));
			if constexpr (Op == EMathOp::Root) { if (Value >= 0) sqlite3_result_double(Context, FMath::Sqrt(Value)); }
			if constexpr (Op == EMathOp::Ceiling) sqlite3_result_double(Context, FMath::CeilToDouble(Value));
			if constexpr (Op == EMathOp::Truncate) sqlite3_result_double(Context, FMath::TruncToDouble(Value));
		}

		void FloorValue(sqlite3_context* Context, int, sqlite3_value** Args)
		{
			const int Type = sqlite3_value_numeric_type(Args[0]);
			if (Type == SQLITE_INTEGER)
			{
				sqlite3_result_int64(Context, sqlite3_value_int64(Args[0]));
			}
			else if (Type == SQLITE_FLOAT)
			{
				sqlite3_result_double(Context, FMath::FloorToDouble(sqlite3_value_double(Args[0])));
			}
		}
	}
#endif

	int CommitFull(sqlite3* Db)
	{
		const auto Commit = [Db] { return sqlite3_exec(Db, "COMMIT", nullptr, nullptr, nullptr); };
#if ESQL_WITH_WIN32_VFS
		sqlite3_file* Journal = nullptr;
		if (sqlite3_file_control(Db, "main", SQLITE_FCNTL_JOURNAL_POINTER, &Journal) == SQLITE_OK &&
			Journal && Journal->pMethods == &Methods)
		{
			auto* File = static_cast<FDiskFile*>(Journal);
			if (File->bWal && !File->bReadOnly && !File->Pending)
			{
				FWalWrites Writes(File);
				const int Code = Commit();
				// A failed commit must never write its buffered tail during rollback.
				if (Code != SQLITE_OK) return Code;
				if (Writes.Error != SQLITE_OK) return Writes.Error;
				// A FULL commit normally drained at xSync. Guard against any
				// unexpected unsynced tail before acknowledging success.
				if (Writes.File && Writes.Bytes.Num()) return SyncFile(Writes.File, SQLITE_SYNC_FULL);
				return SQLITE_OK;
			}
		}
#endif
		return Commit();
	}

	void* OpenHandle(const FString& Path, uint32 Access, uint32 Share, uint32 Disposition)
	{
#if ESQL_WITH_WIN32_VFS
		HANDLE File = INVALID_HANDLE_VALUE;
		DWORD Error;
		{
			const FString Target = Native(Path);
			Retry([&]
			{
				File = ::CreateFileW(*Target, Access, Share, nullptr, Disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
				return File != INVALID_HANDLE_VALUE;
			});
			Error = ::GetLastError();
		}
		// Freeing the name may have replaced the reason.
		::SetLastError(Error);
		return File;
#else
		return nullptr;
#endif
	}

	bool Rename(const FString& From, const FString& To)
	{
#if ESQL_WITH_WIN32_VFS
		bool bDone;
		DWORD Error;
		{
			const FString Source = Native(From), Target = Native(To);
			bDone = Retry([&] { return ::MoveFileExW(*Source, *Target, MOVEFILE_WRITE_THROUGH) != 0; });
			Error = ::GetLastError();
		}
		::SetLastError(Error);
		return bDone;
#elif ESQL_WITH_LINUX_VFS
		return LinuxFiles::Publish(TCHAR_TO_UTF8(*From), TCHAR_TO_UTF8(*To)) == LinuxFiles::EPublish::Published;
#else
		return false;
#endif
	}

	bool Remove(const FString& Path)
	{
#if ESQL_WITH_WIN32_VFS
		bool bGone;
		DWORD Error;
		{
			const FString Target = Native(Path);
			bGone = ::GetFileAttributesW(*Target) == INVALID_FILE_ATTRIBUTES
				? ::GetLastError() == ERROR_FILE_NOT_FOUND || ::GetLastError() == ERROR_PATH_NOT_FOUND
				: Retry([&Target] { return ::DeleteFileW(*Target) != 0; });
			Error = ::GetLastError();
		}
		::SetLastError(Error);
		return bGone;
#elif ESQL_WITH_LINUX_VFS
		return LinuxFiles::Remove(TCHAR_TO_UTF8(*Path));
#else
		return false;
#endif
	}

	bool NeedsRecovery(const FString& Path)
	{
#if ESQL_WITH_WIN32_VFS
		return !EmptyOrMissing(Path + TEXT("-wal")) || !EmptyOrMissing(Path + TEXT("-journal"));
#elif ESQL_WITH_LINUX_VFS
		return LinuxFiles::NeedsRecovery(TCHAR_TO_UTF8(*Path));
#else
		return false;
#endif
	}

	uint64 LastWrite(const FString& Path)
	{
#if ESQL_WITH_WIN32_VFS
		WIN32_FILE_ATTRIBUTE_DATA Info;
		if (::GetFileAttributesExW(*Native(Path), GetFileExInfoStandard, &Info))
			return (static_cast<uint64>(Info.ftLastWriteTime.dwHighDateTime) << 32) | Info.ftLastWriteTime.dwLowDateTime;
#elif ESQL_WITH_LINUX_VFS
		struct stat Info{};
		if (LinuxFiles::Stat(TCHAR_TO_UTF8(*Path), Info))
			return static_cast<uint64>(Info.st_mtim.tv_sec) * 1000000000ULL + Info.st_mtim.tv_nsec;
#endif
		return 0;
	}

	bool Register()
	{
		return IsSupported() && RegisterRuntime();
	}

	bool IsRuntimeReady()
	{
#if ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS
		return sqlite3_vfs_find(Name()) == &Layer;
#else
		return false;
#endif
	}

	bool RegisterRuntime()
	{
#if ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS
		if (sqlite3_vfs* Existing = sqlite3_vfs_find(Name()))
		{
			return Existing == &Layer;
		}
		Layer = {};
		Layer.iVersion = 2;
		Layer.mxPathname = 4096;
		Layer.zName = Name();
#if ESQL_WITH_WIN32_VFS
		Layer.szOsFile = sizeof(FDiskFile);
		Layer.xOpen = OpenFileHandle;
		Layer.xAccess = PathAccess;
		Layer.xDelete = DeletePath;
		Layer.xFullPathname = FullPath;
#else
		// The first registered VFS becomes the process default even with makeDflt=0.
		// Leave that role to SQLiteCore. Our connections can run on separate workers.
		if (!sqlite3_vfs_find(nullptr) || !sqlite3_threadsafe()) return false;
#if ESQL_WITH_LINUX_VFS
		LinuxVfs::Install(Layer);
#else
		// SQLite handles :memory: internally. Catalog bytes arrive through IFileManager
		// and sqlite3_deserialize. A native open, journal or temp spill must fail closed.
		Layer.szOsFile = sizeof(sqlite3_file);
		Layer.xOpen = [](sqlite3_vfs*, const char*, sqlite3_file* File, int, int*)
		{
			File->pMethods = nullptr;
			return SQLITE_CANTOPEN;
		};
		Layer.xAccess = [](sqlite3_vfs*, const char*, int, int* Out)
		{
			*Out = 0;
			return SQLITE_OK;
		};
		Layer.xDelete = [](sqlite3_vfs*, const char*, int) { return SQLITE_IOERR_DELETE; };
		Layer.xFullPathname = [](sqlite3_vfs*, const char*, int Size, char* Out)
		{
			if (Size > 0) *Out = 0;
			return SQLITE_CANTOPEN;
		};
#endif
#endif
		Layer.xSleep = [](sqlite3_vfs*, int Microseconds)
		{
			FPlatformProcess::SleepNoStats(Microseconds / 1000000.0f);
			return Microseconds;
		};
		Layer.xRandomness = [](sqlite3_vfs*, int Size, char* Out)
		{
			return Size > 0 && RandomBytes(Out, Size) ? Size : 0;
		};
#if ESQL_WITH_CONSOLE_MEMORY
		// Assign our callback first so the probe can reject a copy of our own VFS.
		uint8 Probe;
		if (!RandomBytes(&Probe, 1)) return false;
#endif
		Layer.xCurrentTime = [](sqlite3_vfs*, double* Out)
		{
			*Out = UtcMilliseconds() / 86400000.0;
			return SQLITE_OK;
		};
		Layer.xCurrentTimeInt64 = [](sqlite3_vfs*, sqlite3_int64* Out)
		{
			*Out = UtcMilliseconds();
			return SQLITE_OK;
		};
		return sqlite3_vfs_register(&Layer, 0) == SQLITE_OK;
#else
		return false;
#endif
	}

#if ESQL_WITH_CONSOLE_MEMORY
	bool TryRegisterConsoleMemory(FConsoleRandomSource Fill)
	{
		// Never swap a provider under a live connection or take over a foreign VFS.
		if (!IsInGameThread() || !Fill || ConsoleRandom || sqlite3_vfs_find(Name())) return false;
		ConsoleRandom = Fill;
		if (RegisterRuntime()) return true;
		ConsoleRandom = nullptr;
		return false;
	}
#endif

	void Unregister()
	{
#if ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS
		if (IsRuntimeReady())
		{
			sqlite3_vfs_unregister(&Layer);
		}
#if ESQL_WITH_CONSOLE_MEMORY
		ConsoleRandom = nullptr;
#endif
#endif
	}

	void DiscardNewFile(sqlite3* Db)
	{
#if ESQL_WITH_WIN32_VFS
		// Only mark our own CREATE_NEW handle for deletion. A failed open can
		// mean someone else owns the path. Never unlink by name on that path.
		sqlite3_file* Raw = nullptr;
		if (Db && sqlite3_file_control(Db, "main", SQLITE_FCNTL_FILE_POINTER, &Raw) == SQLITE_OK &&
			Raw && Raw->pMethods == &Methods && static_cast<FDiskFile*>(Raw)->bCreatedMain)
		{
			FILE_DISPOSITION_INFO Disposition{1};
			::SetFileInformationByHandle(static_cast<FDiskFile*>(Raw)->Handle, FileDispositionInfo,
				&Disposition, sizeof(Disposition));
		}
#elif ESQL_WITH_LINUX_VFS
		if (Db) LinuxVfs::DiscardNewFile(Db);
#endif
	}

	bool Configure(sqlite3* Db)
	{
#if ESQL_WITH_WIN32_VFS || ESQL_WITH_MEMORY_VFS
		// SQLite normally takes its global random seed from the default VFS.
		// Override the two SQL functions on our own connections instead.
		using FScalar = void (*)(sqlite3_context*, int, sqlite3_value**);
		const auto Add = [Db](const char* Function, int Arity, int Flags, FScalar Scalar)
		{
			return sqlite3_create_function_v2(Db, Function, Arity, SQLITE_UTF8 | SQLITE_INNOCUOUS | Flags,
				nullptr, Scalar, nullptr, nullptr, nullptr) == SQLITE_OK;
		};
		return Db && ESQL::Functions::Install(Db) && Add("random", 0, 0, RandomNumber) && Add("randomblob", 1, 0, RandomBlob)
			&& Add("lower", 1, SQLITE_DETERMINISTIC, AsciiCase<false>)
			&& Add("upper", 1, SQLITE_DETERMINISTIC, AsciiCase<true>)
			&& Add("floor", 1, SQLITE_DETERMINISTIC, FloorValue)
			&& Add("power", 2, SQLITE_DETERMINISTIC, MathValue<EMathOp::Power>)
			&& Add("pow", 2, SQLITE_DETERMINISTIC, MathValue<EMathOp::Power>)
			&& Add("sqrt", 1, SQLITE_DETERMINISTIC, MathValue<EMathOp::Root>)
			&& Add("ceil", 1, SQLITE_DETERMINISTIC, MathValue<EMathOp::Ceiling>)
			&& Add("ceiling", 1, SQLITE_DETERMINISTIC, MathValue<EMathOp::Ceiling>)
			&& Add("trunc", 1, SQLITE_DETERMINISTIC, MathValue<EMathOp::Truncate>)
			&& sqlite3_exec(Db, "PRAGMA case_sensitive_like=OFF", nullptr, nullptr, nullptr) == SQLITE_OK;
#else
		return false;
#endif
	}
}
