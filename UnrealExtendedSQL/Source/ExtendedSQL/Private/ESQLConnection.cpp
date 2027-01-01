// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLConnection.h"

#include "ESQLFileLayer.h"
#include "ESQLStorageInternal.h"
#if ESQL_WITH_LINUX_VFS
#include "ESQLLinuxStorage.h"
#include "Misc/Guid.h"
#endif
#if WITH_EDITOR
#include "ESQLFeed.h"
#include "ESQLPIECatalog.h"
#endif
#include "IncludeSQLite.h"
#include "HAL/FileManager.h"
#include "Hash/xxhash.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESQL
{
	namespace
	{
		// Only game-thread opens use this map. Private worker worlds never share
		// a mutable cache or expose their connections to a session.
		TMultiMap<FString, TWeakPtr<TArray<uint8>>> LoadedImages;

		FESQLResult Failure(int Code, const TCHAR* Context)
		{
			EESQLStatus Status = EESQLStatus::StorageFailed;
			switch (Code & 255)
			{
			case SQLITE_BUSY:
			case SQLITE_LOCKED: Status = EESQLStatus::InUse; break;
			case SQLITE_CORRUPT:
			case SQLITE_NOTADB: Status = EESQLStatus::Damaged; break;
			case SQLITE_READONLY:
			case SQLITE_PERM: Status = EESQLStatus::AccessDenied; break;
			case SQLITE_TOOBIG: Status = EESQLStatus::TooLarge; break;
			case SQLITE_FULL: return FESQLResult::Error(Status, FString(Context) + TEXT(" The disk is full."), Code);
			}
			return FESQLResult::Error(Status, Context, Code);
		}

		bool Exec(sqlite3* Db, const char* Sql)
		{
			return sqlite3_exec(Db, Sql, nullptr, nullptr, nullptr) == SQLITE_OK;
		}

		// Ask SQLite to delimit statements, including complete trigger bodies.
		// Report the statement's position without returning SQL, data or paths.
		FESQLResult InitializeSchema(sqlite3* Db,const FString& Schema)
		{
#if ESQL_WITH_MEMORY_VFS
			// ATTACH can select another VFS in a URI. The only attachment on this backend
			// is the catalog we already installed before running the project's schema.
			const int Guard = sqlite3_set_authorizer(Db, [](void*, int Action, const char*, const char*, const char*, const char*)
			{
				return Action == SQLITE_ATTACH || Action == SQLITE_DETACH ? SQLITE_DENY : SQLITE_OK;
			}, nullptr);
			if (Guard != SQLITE_OK) return Failure(Guard, TEXT("Cannot protect memory schema."));
			ON_SCOPE_EXIT { sqlite3_set_authorizer(Db, nullptr, nullptr); };
#endif
			const FTCHARToUTF8 Text(*Schema);
			const char* Cursor=Text.Get();
			const char* End=Cursor+Text.Length();
			int32 Index=0,Line=1;
			int Code=sqlite3_exec(Db,"BEGIN",nullptr,nullptr,nullptr);
			if (Code!=SQLITE_OK)
				return FESQLResult::Error(EESQLStatus::SchemaMismatch,TEXT("Initial schema failed at BEGIN."),Code);
			while (Cursor<End)
			{
				while (Cursor<End && (*Cursor==' ' || *Cursor=='\t' || *Cursor=='\n' || *Cursor=='\r'))
					if (*Cursor++=='\n') ++Line;
				if (Cursor==End) break;
				const char* Tail=nullptr;
				sqlite3_stmt* Statement=nullptr;
				Code=sqlite3_prepare_v2(Db,Cursor,static_cast<int>(End-Cursor),&Statement,&Tail);
				if (Code!=SQLITE_OK) { ++Index; break; }
				if (Statement)
				{
					++Index;
					do { Code=sqlite3_step(Statement); } while (Code==SQLITE_ROW);
					const int Final=sqlite3_finalize(Statement);
					if (Code!=SQLITE_DONE) break;
					Code=Final;
					if (Code!=SQLITE_OK) break;
				}
				if (!Tail || Tail<=Cursor) { Code=SQLITE_ERROR; break; }
				while (Cursor<Tail) if (*Cursor++=='\n') ++Line;
			}
			if (Code==SQLITE_OK)
			{
				// Deferred constraints can fail after every statement has succeeded.
				Code=sqlite3_exec(Db,"COMMIT",nullptr,nullptr,nullptr);
				if (Code==SQLITE_OK) return FESQLResult();
				Exec(Db,"ROLLBACK");
				return FESQLResult::Error(EESQLStatus::SchemaMismatch,TEXT("Initial schema failed at COMMIT."),Code);
			}
			Exec(Db,"ROLLBACK");
			return FESQLResult::Error(EESQLStatus::SchemaMismatch,FString::Printf(
				TEXT("Initial schema failed at statement %d (starting line %d)."),Index,Line),Code);
		}

		bool CheckValue(sqlite3* Db, const char* Sql, const char* Expected)
		{
			sqlite3_stmt* Statement = nullptr;
			if (sqlite3_prepare_v2(Db, Sql, -1, &Statement, nullptr) != SQLITE_OK) return false;
			const bool bMatch = sqlite3_step(Statement) == SQLITE_ROW &&
				sqlite3_column_type(Statement, 0) != SQLITE_NULL &&
				FCStringAnsi::Strcmp(reinterpret_cast<const char*>(sqlite3_column_text(Statement, 0)), Expected) == 0;
			return sqlite3_finalize(Statement) == SQLITE_OK && bMatch;
		}

		FESQLResult Connect(const FString& File, int Flags, sqlite3*& Out)
		{
#if ESQL_WITH_LINUX_VFS
			// Reject a URI before SQLite can interpret its VFS or immutable options.
			if (!File.Equals(TEXT(":memory:"), ESearchCase::CaseSensitive) &&
				(File.Len() != FCString::Strlen(*File) || !LinuxFiles::ValidPath(TCHAR_TO_UTF8(*File))))
				return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected an absolute Linux database path."));
#endif
			if (!FileLayer::IsRuntimeReady())
				return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQLite file layer unavailable."));
			if (!FileLayer::IsSupported() && !File.Equals(TEXT(":memory:"), ESearchCase::CaseSensitive))
				return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("Native SQL files unavailable."));
			const int Code = sqlite3_open_v2(TCHAR_TO_UTF8(*File), &Out, Flags | SQLITE_OPEN_PRIVATECACHE, FileLayer::Name());
			if (Code != SQLITE_OK) return Failure(Code, TEXT("Database open failed."));
			if ((Flags & SQLITE_OPEN_READWRITE) && sqlite3_db_readonly(Out, "main") == 1)
				return Failure(SQLITE_READONLY, TEXT("Write access was refused."));
			if (!FileLayer::Configure(Out) || !Exec(Out, "PRAGMA temp_store=MEMORY; PRAGMA trusted_schema=OFF;"))
				return Failure(sqlite3_errcode(Out), TEXT("Connection setup failed."));
			return {};
		}

		/** For a connection that only reads a file from outside. Call before its first statement, which already reads the schema. */
		bool Protect(sqlite3* Db)
		{
			const char* AllowedModules[] = {"json_each", "json_tree", nullptr};
			return sqlite3_db_config(Db, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr) == SQLITE_OK &&
				sqlite3_drop_modules(Db, AllowedModules) == SQLITE_OK &&
				Exec(Db, "PRAGMA cell_size_check=ON; PRAGMA mmap_size=0;");
		}

		FESQLResult Backup(sqlite3* Source, sqlite3* Target, const TAtomic<bool>* Cancelled = nullptr)
		{
			sqlite3_backup* Copy = sqlite3_backup_init(Target, "main", Source, "main");
			if (!Copy) return Failure(sqlite3_errcode(Target), TEXT("Cannot start a database copy."));
			// The writer owns the source between groups, so page runs still copy a single commit.
			int Step;
			do Step = sqlite3_backup_step(Copy, Cancelled ? 256 : -1);
			while (Step == SQLITE_OK && !(Cancelled && Cancelled->Load()));
			const int Finish = sqlite3_backup_finish(Copy);
			if (Step == SQLITE_OK) return Slots::Dropped();
			if (Step != SQLITE_DONE || Finish != SQLITE_OK)
				return Failure(Step == SQLITE_DONE ? Finish : Step, TEXT("Database copy was incomplete."));
			return {};
		}

		/** Lies beside a world that was closed normally: ESQL1|world|epoch|revision|time of the last write|checksum of all bytes|
		 * checksum of this text. The last one makes a damaged or half written proof no proof. */
		FString ProofPath(const FString& World)
		{
			return World + TEXT(".proof");
		}

		FString TextChecksum(const FString& Text)
		{
			const FTCHARToUTF8 Utf8(*Text);
			return World::Fingerprint(Utf8.Get(), Utf8.Length());
		}

		/** Empty for a database without a world identity. */
		FString WorldState(sqlite3* Db)
		{
			FESQLUpgradeReport Meta;
			if (!FESQLWorld::ReadMeta(Db, Meta).IsSuccess()) return {};
			return FString::Printf(TEXT("ESQL1|%s|%lld|%lld|"), *Meta.WorldId, Meta.Epoch, Meta.Revision);
		}

		/** Read through SQLite's own handle, because a session shares its file with nobody. Empty for an unreadable file. */
#if ESQL_WITH_LINUX_VFS
		FString FileChecksum(sqlite3* Db, bool* Standalone = nullptr)
#else
		FString FileChecksum(sqlite3* Db)
#endif
		{
			sqlite3_file* File = nullptr;
			sqlite3_int64 Size = 0;
			if (sqlite3_file_control(Db, "main", SQLITE_FCNTL_FILE_POINTER, &File) != SQLITE_OK || !File || !File->pMethods ||
				File->pMethods->xFileSize(File, &Size) != SQLITE_OK || Size < 100) return {};
			TArray<uint8> Block;
			Block.SetNumUninitialized(256 * 1024);
			FXxHash128Builder Builder;
			for (sqlite3_int64 At = 0; At < Size; At += Block.Num())
			{
				const int32 Count = static_cast<int32>(FMath::Min<sqlite3_int64>(Size - At, Block.Num()));
				if (File->pMethods->xRead(File, Block.GetData(), Count, At) != SQLITE_OK) return {};
				// A session leaves its world in WAL mode. DELETE mode means that a finished copy has taken the name since.
#if ESQL_WITH_LINUX_VFS
				if (At == 0 && Block[18] == 1 && Block[19] == 1)
				{
					if (Standalone) *Standalone = true;
					return {};
				}
#else
				if (At == 0 && Block[18] == 1 && Block[19] == 1) return {};
#endif
				Builder.Update(Block.GetData(), Count);
			}
			return Slots::Hex(Builder.Finalize());
		}
	}

	void BoundFileChecks(sqlite3* Db, int64 FileBytes, int32 MaxValueBytes, int64& StepsLeft)
	{
		// A stored value is smaller than its file. The ceiling also keeps the largest concat_ws() call below the 32-bit size
		// that overflows in SQLite 3.47.
		sqlite3_limit(Db, SQLITE_LIMIT_LENGTH, static_cast<int>(FMath::Max<int64>(MaxValueBytes, FMath::Min<int64>(FileBytes * 2, 16 * 1024 * 1024))));
		// A full check of a dense table takes about ten steps per byte.
		StepsLeft = 10000000 + FileBytes * 256;
		sqlite3_progress_handler(Db, 1000, [](void* Left) -> int { return (*static_cast<int64*>(Left) -= 1000) < 0; }, &StepsLeft);
	}

	FESQLResult FConnection::Inspect(const FESQLProfile& Profile, const FString& Path)
	{
#if ESQL_WITH_LINUX_VFS
		int64 Size;
		if (!LinuxStorage::Size(Path, Size)) return Failure(SQLITE_IOERR, TEXT("Cannot inspect database."));
		if (Size < 0)
#else
		if (!IFileManager::Get().FileExists(*Path))
#endif
			return FESQLResult::Error(EESQLStatus::NotFound, TEXT("Missing database."));
		sqlite3* Source = nullptr;
		ON_SCOPE_EXIT { if (Source) sqlite3_close_v2(Source); };
		FESQLResult Result = Connect(Path, SQLITE_OPEN_READONLY, Source);
		if (!Result.IsSuccess()) return Result;
		sqlite3_limit(Source, SQLITE_LIMIT_LENGTH, Profile.Limits.MaxValueBytes);
		sqlite3_limit(Source, SQLITE_LIMIT_SQL_LENGTH, Profile.Limits.MaxSqlBytes);
		if (!Exec(Source, "PRAGMA query_only=ON; PRAGMA cell_size_check=ON; PRAGMA mmap_size=0;"))
			return Failure(sqlite3_errcode(Source), TEXT("Cannot protect inspection source."));
#if ESQL_WITH_LINUX_VFS
		if (!LinuxStorage::Size(Path, Size)) return Failure(SQLITE_IOERR, TEXT("Cannot measure snapshot."));
		FileBytes = Size;
		if (Size < 100 || Size > int64(Profile.MaxImageMB) * 1024 * 1024)
#else
		if (sqlite3_int64 Size = IFileManager::Get().FileSize(*Path);
			Size < 100 || Size > int64(Profile.MaxImageMB) * 1024 * 1024)
#endif
			return Failure(Size < 100 ? SQLITE_NOTADB : SQLITE_TOOBIG, TEXT("Snapshot size outside profile limits."));
		// Everything after the copy happens on the private image. It needs the protection, not only the source.
		if (Profile.Role == EESQLRole::Inspector && !Protect(Db))
			return Failure(sqlite3_errcode(Db), TEXT("Cannot protect the inspected copy."));
		Result = Backup(Source, Db);
		bool bProven;
		return Result.IsSuccess() ? CheckClosed(Source, Path, bProven) : Result;
	}

	FESQLResult FConnection::CheckClosed(sqlite3* Source, const FString& World, bool& bProven)
	{
		bProven = false;
		const FString Proof = ProofPath(World);
#if ESQL_WITH_LINUX_VFS
		// The world handle excludes other writers until this check completes.
		// An absent or incomplete advisory proof always falls back to quick_check.
		const bool bWriter = sqlite3_db_readonly(Source, "main") == 0;
		const FTCHARToUTF8 Name(*Proof);
		LinuxFiles::FDescriptor File(LinuxFiles::Open(Name.Get(), bWriter ? LinuxFiles::EOpen::Write : LinuxFiles::EOpen::Read));
		if (File.Get() < 0)
		{
			if (errno == ENOENT) return {};
			return Failure(SQLITE_IOERR, TEXT("Cannot open the world checksum."));
		}
		struct stat Info{};
		char Buffer[1025]{};
		if (::fstat(File.Get(), &Info)) return Failure(SQLITE_IOERR, TEXT("Cannot measure the world checksum."));
		if (Info.st_size <= 0 || Info.st_size >= 1025) return {};
		if (LinuxFiles::ReadAt(File.Get(), Buffer, Info.st_size, 0) != Info.st_size)
			return Failure(SQLITE_IOERR, TEXT("Cannot read the world checksum."));
		if (::memchr(Buffer, 0, Info.st_size)) return {};
		FString Text(UTF8_TO_TCHAR(Buffer)), Body, Own;
		if (!Text.Split(TEXT("|"), &Body, &Own, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || !Own.Equals(TextChecksum(Body))) return {};
#else
		const int64 Size = IFileManager::Get().FileSize(*Proof);
		FString Text, Body, Own;
		if (Size <= 0 || Size > 1024 || FileLayer::NeedsRecovery(World) ||
			!FFileHelper::LoadFileToString(Text, *Proof, FFileHelper::EHashOptions::None, FILEREAD_Silent) ||
			!Text.Split(TEXT("|"), &Body, &Own, ESearchCase::CaseSensitive, ESearchDir::FromEnd) || !Own.Equals(TextChecksum(Body))) return {};
#endif
		TArray<FString> Fields;
		Body.ParseIntoArray(Fields, TEXT("|"), false);
#if ESQL_WITH_LINUX_VFS
		if (Fields.Num() != 6 || !Fields[0].Equals(TEXT("ESQL1"))) return {};
		// A restored standalone backup or a recovered world may have a stale
		// proof. Retire only recognized records, under both locks, before WAL.
		const auto Accept = [&]() -> FESQLResult
		{
			if (bWriter && !LinuxFiles::Remove(Name.Get(), File.Get()))
				return Failure(SQLITE_IOERR, TEXT("Cannot retire the previous world checksum."));
			return {};
		};
		int64 Wal, Journal;
		if (!LinuxStorage::Size(World + TEXT("-wal"), Wal) || !LinuxStorage::Size(World + TEXT("-journal"), Journal))
			return Failure(SQLITE_IOERR, TEXT("Cannot check world recovery files."));
		if (Wal > 0 || Journal > 0) return Accept();
		bool bStandalone = false;
		const FString Checksum = FileChecksum(Source, &bStandalone);
		if (bStandalone) return Accept();
		if (Checksum.IsEmpty()) return Failure(SQLITE_IOERR, TEXT("Cannot verify the world checksum."));
		bProven = Fields[5].Equals(Checksum);
		if (bProven) return Accept();
#else
		const FString Checksum = FileChecksum(Source);
		if (Checksum.IsEmpty() || Fields.Num() != 6 || !Fields[0].Equals(TEXT("ESQL1"))) return {};
		bProven = Fields[5].Equals(Checksum);
		if (bProven) return {};
#endif
		// Another state of the world is no damage, such as an older backup or the work of a build that does not know this file.
		// It has another revision. When nobody has written the file since the close, the revision itself is what changed.
		BoundFile();
		const FString State = WorldState(Db);
		const uint64 Written = FileLayer::LastWrite(World);
		if ((State.IsEmpty() || !Body.StartsWith(State, ESearchCase::CaseSensitive)) &&
#if ESQL_WITH_LINUX_VFS
			(!Written || !Fields[4].Equals(LexToString(Written)))) return Accept();
#else
			(!Written || !Fields[4].Equals(LexToString(Written)))) return {};
#endif
		return FESQLResult::Error(EESQLStatus::Damaged, FString::Printf(
			TEXT("The world file changed after it was closed. If that was intended, delete %s beside it."), *FPaths::GetCleanFilename(Proof)),
			SQLITE_CORRUPT);
	}

	static FESQLResult LoadImage(const FString& Path, int32 MaxMB, TSharedPtr<TArray<uint8>>& Image)
	{
		const int64 Limit = int64(MaxMB) * 1024 * 1024;
		if (!Image)
		{
			TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
			if (!File) return FESQLResult::Error(EESQLStatus::NotFound, TEXT("Catalog image unavailable."));
			const int64 Size = File->TotalSize();
			if (Size < 100 || Size > Limit)
				return Failure(Size < 100 ? SQLITE_NOTADB : SQLITE_TOOBIG, TEXT("Invalid catalog size."));
			Image = MakeShared<TArray<uint8>>();
			Image->SetNumUninitialized(static_cast<int32>(Size));
			File->Serialize(Image->GetData(), Size);
			if (!File->Close() || File->IsError() || FMemory::Memcmp(Image->GetData(), "SQLite format 3", 16) != 0
				|| (*Image)[18] != 1 || (*Image)[19] != 1)
				return Failure(SQLITE_NOTADB, TEXT("Expected a standalone catalog in DELETE journal mode."));
		}
		if (Image->Num() > Limit) return Failure(SQLITE_TOOBIG, TEXT("Catalog exceeds image budget."));
		return {};
	}

	static FESQLResult InstallImage(sqlite3* Db, const TSharedPtr<TArray<uint8>>& Image, bool bMain)
	{
		if (!bMain && !Exec(Db, "ATTACH ':memory:' AS catalog"))
			return Failure(sqlite3_errcode(Db), TEXT("Cannot attach catalog."));
		const int Code = sqlite3_deserialize(Db, bMain ? "main" : "catalog", Image->GetData(),
			Image->Num(), Image->Num(), SQLITE_DESERIALIZE_READONLY);
		if (Code != SQLITE_OK) return Failure(Code, TEXT("Cannot load catalog image."));
		if (!Exec(Db, bMain ? "PRAGMA main.mmap_size=2000000000" : "PRAGMA catalog.mmap_size=2000000000")
			|| !CheckValue(Db, bMain ? "PRAGMA main.quick_check(1)" : "PRAGMA catalog.quick_check(1)", "ok"))
			return Failure(SQLITE_CORRUPT, TEXT("Catalog integrity check failed."));
		return {};
	}

#if ESQL_WITH_LINUX_VFS
	static FESQLResult CopyImage(sqlite3* Target, const FString& Path, int32 MaxMB, const FESQLLimits* Limits = nullptr,
		int64* SeedBytes = nullptr)
	{
		TSharedPtr<TArray<uint8>> Source;
		if (SeedBytes)
		{
			// A native seed must remain standalone for the entire read. Use
			// the locked descriptor, without packaged-path remapping.
			const FTCHARToUTF8 Name(*Path);
			LinuxFiles::FDescriptor Seed(LinuxFiles::Open(Name.Get(), LinuxFiles::EOpen::Read, true));
			if (Seed.Get() < 0)
			{
				if (errno == ENOENT) return FESQLResult::Error(EESQLStatus::NotFound, TEXT("Missing initial image."));
				if (errno == EBUSY || errno == EAGAIN) return Failure(SQLITE_BUSY, TEXT("An initial image must be standalone."));
				return Failure(errno == EACCES ? SQLITE_PERM : SQLITE_IOERR, TEXT("Cannot open initial image."));
			}
			struct stat Info{};
			if (::fstat(Seed.Get(), &Info)) return Failure(SQLITE_IOERR, TEXT("Cannot measure initial image."));
			if (Info.st_size < 100 || Info.st_size > int64(MaxMB) * 1024 * 1024)
				return Failure(Info.st_size < 100 ? SQLITE_NOTADB : SQLITE_TOOBIG, TEXT("Invalid initial image size."));
			*SeedBytes = Info.st_size;
			Source = MakeShared<TArray<uint8>>();
			Source->SetNumUninitialized(static_cast<int32>(Info.st_size));
			if (LinuxFiles::ReadAt(Seed.Get(), Source->GetData(), Info.st_size, 0) != Info.st_size)
				return Failure(SQLITE_IOERR, TEXT("Cannot read initial image."));
			if (FMemory::Memcmp(Source->GetData(), "SQLite format 3", 16) || (*Source)[18] != 1 || (*Source)[19] != 1)
				return Failure(SQLITE_NOTADB, TEXT("Expected a standalone initial image in DELETE journal mode."));
		}
#else
	static FESQLResult CopyImage(sqlite3* Target, const FString& Path, int32 MaxMB, const FESQLLimits* Limits = nullptr)
	{
		TSharedPtr<TArray<uint8>> Source;
#endif
		FESQLResult Result = LoadImage(Path, MaxMB, Source);
		int64 Steps = 0;
		sqlite3* Reader = nullptr;
		ON_SCOPE_EXIT { if (Reader) sqlite3_close_v2(Reader); };
		if (Result.IsSuccess()) Result = Connect(TEXT(":memory:"), SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, Reader);
		if (Result.IsSuccess() && Limits)
		{
			if (!Protect(Reader)) return Failure(sqlite3_errcode(Reader), TEXT("Cannot protect the initial image."));
			BoundFileChecks(Reader, Source->Num(), Limits->MaxValueBytes, Steps);
		}
		if (Result.IsSuccess()) Result = InstallImage(Reader, Source, true);
		return Result.IsSuccess() ? Backup(Reader, Target) : Result;
	}

	FESQLResult FConnection::OpenCatalogCopy(const FString& Path, int32 MaxMB)
	{
		const auto Result = Open(FESQLProfile{});
		return Result.IsSuccess() ? CopyImage(Db, Path, MaxMB) : Result;
	}

	FESQLResult FConnection::AttachImage(const FString& Path, int32 MaxMB, bool bMain)
	{
#if ESQL_WITH_PLATFORM_SAVES
		// A verifier uses the exact read-only catalog pinned by its writer. Do not reopen UFS.
		if (!bMain && Image) return InstallImage(Db, Image, false);
#endif
		// A publication can replace the file while earlier sessions still own their immutable bytes.
		TSharedPtr<TArray<uint8>> Candidate;
		const auto Result = LoadImage(Path, MaxMB, Candidate);
		if (!Result.IsSuccess()) return Result;
		if (IsInGameThread())
		{
#if ESQL_WITH_LINUX_VFS
			const FString Key = LinuxStorage::Key(Path);
			const auto Case = ESearchCase::CaseSensitive;
#else
			// Match the native owner map on Windows. Packaged paths may differ only in case.
			const bool bNative = FileLayer::IsSupported();
			const FString Key = bNative ? FPaths::ConvertRelativePathToFull(Path).ToLower() : FPaths::ConvertRelativePathToFull(Path);
			const auto Case = bNative ? ESearchCase::IgnoreCase : ESearchCase::CaseSensitive;
#endif
			TSharedPtr<TArray<uint8>> Match;
			for (auto It = LoadedImages.CreateIterator(); It; ++It)
			{
				if (!It.Value().IsValid()) It.RemoveCurrent();
				else if (!Match && It.Key().Equals(Key, Case))
				{
					auto Active = It.Value().Pin();
					if (Active && *Active == *Candidate) Match = MoveTemp(Active);
				}
			}
			if (Match) Candidate = MoveTemp(Match);
			else LoadedImages.Add(Key, Candidate);
		}
		Image = MoveTemp(Candidate);
		return InstallImage(Db, Image, bMain);
	}

	FString FConnection::CatalogFingerprint() const
	{
		return Image ? World::Fingerprint(Image->GetData(), Image->Num()) : FString();
	}

#if ESQL_WITH_PLATFORM_SAVES
	FESQLResult FConnection::OpenMemoryImage(TArray<uint8>& Source, int32 MaxBytes, int32 ValueLimit)
	{
		if (Db || MaxBytes <= 0 || ValueLimit <= 0)
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid platform save reader."));
		if (Source.Num() > MaxBytes)
			return Failure(SQLITE_TOOBIG, TEXT("Platform save exceeds the database budget."));
		if (Source.Num() < 100 || FMemory::Memcmp(Source.GetData(), "SQLite format 3", 16) != 0 ||
			Source[18] != 1 || Source[19] != 1)
			return Failure(SQLITE_NOTADB, TEXT("Expected a standalone platform save."));
		// Require a complete image. SQLite can otherwise accept trailing bytes or
		// infer a different page count from a damaged header.
		const int32 Encoded = (Source[16] << 8) | Source[17];
		const int32 PageSize = Encoded == 1 ? 65536 : Encoded;
		const uint32 Pages = (uint32(Source[28]) << 24) | (Source[29] << 16) | (Source[30] << 8) | Source[31];
		if (PageSize < 512 || (PageSize & (PageSize - 1)) || int64(Pages) * PageSize != Source.Num())
			return Failure(SQLITE_CORRUPT, TEXT("Invalid platform save length."));

		auto Result = Connect(TEXT(":memory:"), SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, Db);
		if (!Result.IsSuccess()) return Result;
		FileBytes = Source.Num();
		MaxValueBytes = ValueLimit;
		BoundFile();
		if (!Protect(Db) || sqlite3_db_config(Db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, nullptr) != SQLITE_OK ||
			sqlite3_db_config(Db, SQLITE_DBCONFIG_ENABLE_VIEW, 0, nullptr) != SQLITE_OK)
			return Failure(SQLITE_ERROR, TEXT("Cannot protect the platform save reader."));
		const int Code = sqlite3_deserialize(Db, "main", Source.GetData(), FileBytes, FileBytes, SQLITE_DESERIALIZE_READONLY);
		if (Code != SQLITE_OK) return Failure(Code, TEXT("Cannot load the platform save."));
		// The reader runs only internal inspection queries. Migration scripts and
		// project triggers run on the newly constructed database, never on these pages.
		if (!Exec(Db, "PRAGMA query_only=ON") || !CheckValue(Db, "PRAGMA query_only", "1") ||
			sqlite3_set_authorizer(Db, [](void*, int Action, const char*, const char*, const char*, const char*)
			{
				return Action == SQLITE_SELECT || Action == SQLITE_READ || Action == SQLITE_FUNCTION ||
					Action == SQLITE_PRAGMA ? SQLITE_OK : SQLITE_DENY;
			}, nullptr) != SQLITE_OK)
			return Failure(SQLITE_ERROR, TEXT("Cannot restrict platform save inspection."));
		return {};
	}

	FESQLResult FConnection::CaptureMemory(int32 MaxBytes, TArray<uint8>& Out) const
	{
		Out.Reset();
		if (!Db || bDurable || MaxBytes <= 0 || sqlite3_db_readonly(Db, "main") != 0)
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected a writable memory world."));
		if (!sqlite3_get_autocommit(Db))
			return FESQLResult::Error(EESQLStatus::Busy, TEXT("Finish the transaction before saving."));

		// For a private :memory: pager NOCOPY returns the length without allocating
		// a contiguous image. The serialized session worker owns both calls.
		sqlite3_int64 Size = -1;
		sqlite3_serialize(Db, "main", &Size, SQLITE_SERIALIZE_NOCOPY);
		if (Size < 100) return Failure(SQLITE_ERROR, TEXT("Cannot measure the platform save."));
		if (Size > MaxBytes) return Failure(SQLITE_TOOBIG, TEXT("World exceeds the platform save budget."));
		sqlite3_int64 Written = 0;
		uint8* Buffer = sqlite3_serialize(Db, "main", &Written, 0);
		if (!Buffer || Written != Size)
		{
			sqlite3_free(Buffer);
			return Failure(SQLITE_ERROR, TEXT("Cannot serialize the memory world."));
		}
		TArray<uint8> Candidate(Buffer, static_cast<int32>(Size));
		sqlite3_free(Buffer);

		FConnection Reader;
		ON_SCOPE_EXIT { Reader.Close(); };
		auto Result = Reader.OpenMemoryImage(Candidate, MaxBytes, MaxValueBytes);
		if (!Result.IsSuccess()) return Result;
		if (!CheckValue(Reader.Db, "PRAGMA main.integrity_check(1)", "ok"))
			return Failure(SQLITE_CORRUPT, TEXT("Platform save integrity check failed."));
		sqlite3_stmt* Keys = nullptr;
		ON_SCOPE_EXIT { sqlite3_finalize(Keys); };
		if (sqlite3_prepare_v2(Reader.Db, "PRAGMA main.foreign_key_check", -1, &Keys, nullptr) != SQLITE_OK ||
			sqlite3_step(Keys) != SQLITE_DONE)
			return Failure(SQLITE_CORRUPT, TEXT("Platform save foreign key check failed."));
		Out = MoveTemp(Candidate);
		return {};
	}
#endif

#if WITH_EDITOR
	FESQLResult FConnection::OpenReportImages(const FString& WorldPath, const FString& WorldHash, const FString& CatalogPath,
		const FString& CatalogHash, const FESQLLimits& Limits)
	{
		// Keep the precise checked bytes for the life of the read view. Never use a cached active image
		// or open a second connection to the player's original world.
		if (!CatalogHash.IsEmpty())
		{
			auto Result = LoadImage(CatalogPath, 64, Image);
			if (!Result.IsSuccess()) return Result;
			if (!CatalogFingerprint().Equals(CatalogHash))
				return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Choose the archived catalog matching the report."));
		}
		auto Result = LoadImage(WorldPath, 64, ReportWorld);
		if (!Result.IsSuccess()) return Result;
		if (!World::Fingerprint(ReportWorld->GetData(), ReportWorld->Num()).Equals(WorldHash))
			return FESQLResult::Error(EESQLStatus::Damaged, TEXT("The report's world copy has changed."));
		Result = Connect(TEXT(":memory:"), SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, Db);
		if (!Result.IsSuccess()) return Result;
		sqlite3_limit(Db, SQLITE_LIMIT_LENGTH, Limits.MaxValueBytes);
		sqlite3_limit(Db, SQLITE_LIMIT_SQL_LENGTH, Limits.MaxSqlBytes);
		if (!Protect(Db)) return Failure(sqlite3_errcode(Db), TEXT("Cannot protect the report."));
		double Deadline = FPlatformTime::Seconds() + 5.;
		sqlite3_progress_handler(Db, 1000, [](void* Limit) -> int
		{
			return FPlatformTime::Seconds() >= *static_cast<double*>(Limit);
		}, &Deadline);
		ON_SCOPE_EXIT { sqlite3_progress_handler(Db, 0, nullptr, nullptr); };
		Result = InstallImage(Db, ReportWorld, true);
		if (Result.IsSuccess() && Image) Result = InstallImage(Db, Image, false);
		if (Result.IsSuccess() && (!Exec(Db, "PRAGMA query_only=ON") || !CheckValue(Db, "PRAGMA query_only", "1")))
			return Failure(SQLITE_READONLY, TEXT("Read-only protection failed."));
		return Result;
	}

	FESQLResult FConnection::Capture(FConnection& Target, int32 MaxMB) const
	{
		if (!Db || Target.Db) return Failure(SQLITE_MISUSE, TEXT("Invalid snapshot source or target."));
		const FString Check = FString::Printf(TEXT("SELECT page_count*page_size<=%lld FROM pragma_page_count,pragma_page_size"),
			int64(MaxMB) * 1024 * 1024);
		if (!CheckValue(Db, TCHAR_TO_UTF8(*Check), "1"))
			return Failure(SQLITE_TOOBIG, TEXT("The PIE snapshot exceeds the image limit."));
		auto Result = Connect(TEXT(":memory:"), SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, Target.Db);
		if (Result.IsSuccess()) Result = Backup(Db, Target.Db);
		if (Result.IsSuccess() && Image && sqlite3_db_readonly(Db, "catalog") != -1)
		{
			Target.Image = Image;
			Result = InstallImage(Target.Db, Target.Image, false);
		}
		if (Result.IsSuccess() && (!Exec(Target.Db, "PRAGMA query_only=ON") ||
			!CheckValue(Target.Db, "PRAGMA query_only", "1") || !CheckValue(Target.Db, "PRAGMA quick_check(1)", "ok")))
			return Failure(SQLITE_CORRUPT, TEXT("The private snapshot failed verification."));
		return Result;
	}

	FESQLResult FConnection::SwapCatalog(const FString& Path, const FESQLProfile& CatalogProfile,
		FFeed& Feed, TArray<FESQLDelta>& Deltas)
	{
		// Do all fallible checks on a private pair. The new bytes never replace a live pager's buffer.
		if (!Db || !Image || !sqlite3_get_autocommit(Db) || sqlite3_next_stmt(Db, nullptr))
			return FESQLResult::Error(EESQLStatus::Busy, TEXT("Cannot detach a catalog with active statements."));
		// A standalone catalog must carry all committed pages in the main file.
		const auto SidecarPresent = [&Path]
		{
			for (const TCHAR* Suffix : {TEXT("-journal"), TEXT("-wal"), TEXT("-shm")})
				if (IFileManager::Get().FileExists(*(Path + Suffix))) return true;
			return false;
		};
		if (SidecarPresent()) return FESQLResult::Error(EESQLStatus::InUse, TEXT("Publish a standalone catalog without sidecars."));
		TSharedPtr<TArray<uint8>> Candidate;
		auto Result = LoadImage(Path, CatalogProfile.MaxImageMB, Candidate);
		if (SidecarPresent()) return FESQLResult::Error(EESQLStatus::InUse, TEXT("The catalog was being edited during preparation."));
		sqlite3* Pair = nullptr;
		ON_SCOPE_EXIT { if (Pair) sqlite3_close_v2(Pair); };
		if (Result.IsSuccess()) Result = Connect(TEXT(":memory:"), SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, Pair);
		if (Result.IsSuccess()) Result = InstallImage(Pair, Image, true);
		if (Result.IsSuccess()) Result = InstallImage(Pair, Candidate, false);
		if (!Result.IsSuccess()) return Result;
		TArray<FESQLDelta> Changes;
		int64 Bytes = Feed.CommittedBytes;
		Result = PIE::PrepareReplacement(Pair, Db, CatalogProfile, Bytes, Changes);
		if (!Result.IsSuccess()) return Result;
		if (!Exec(Db, "DETACH catalog")) return Failure(sqlite3_errcode(Db), TEXT("Cannot detach current catalog."));
		Result = InstallImage(Db, Candidate, false);
		if (!Result.IsSuccess())
		{
			if ((sqlite3_db_readonly(Db, "catalog") != -1 && !Exec(Db, "DETACH catalog")) ||
				!InstallImage(Db, Image, false).IsSuccess())
			{
				// Keep any buffer still referenced by SQLite alive until close.
				FailedImage = Candidate;
				return FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Catalog recovery failed. Reopen this PIE session."));
			}
			return Result;
		}
		sqlite3_close_v2(Pair);
		Pair = nullptr;
		Image = MoveTemp(Candidate);
		Feed.CommittedBytes = Bytes;
		Deltas = MoveTemp(Changes);
		return {};
	}
#endif

	FESQLResult FConnection::Open(const FESQLProfile& Profile)
	{
		// Private connections also open directly, outside FESQLSession.
		if (Profile.RequiresNativeFiles() && !FileLayer::IsNativeReady())
			return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("This SQL profile requires native file storage."));
		const bool bDisk = Profile.Storage == EESQLStorage::Durable;
		const bool bCreate = Profile.OpenMode == EESQLOpenMode::Create;
		const bool bInitialImage = !Profile.InitialImagePath.IsEmpty();
		const FString& File = bInitialImage ? Profile.InitialImagePath :
			(Profile.SnapshotPath.IsEmpty() ? Profile.Path : Profile.SnapshotPath);
		const bool bFromFile = !bCreate || !Profile.SnapshotPath.IsEmpty() || bInitialImage;
#if !ESQL_WITH_LINUX_VFS
		// After a crash most of a world can still be in its log.
		if (bFromFile && FileLayer::IsSupported())
			FileBytes = IFileManager::Get().FileSize(*File) + FMath::Max<int64>(IFileManager::Get().FileSize(*(File + TEXT("-wal"))), 0);
#endif
		MaxValueBytes = Profile.Limits.MaxValueBytes;
		if (bDisk)
		{
#if ESQL_WITH_LINUX_VFS
			const FString Key = LinuxStorage::Key(Profile.Path);
#else
			const FString Key = FPaths::ConvertRelativePathToFull(Profile.Path).ToLower();
#endif
			for (auto It = LoadedImages.CreateConstKeyIterator(Key); It; ++It)
				if (It.Value().IsValid()) return FESQLResult::Error(EESQLStatus::InUse, TEXT("This catalog is in use."));
#if ESQL_WITH_LINUX_VFS
			int64 Size;
			if (!LinuxStorage::Size(Profile.Path, Size)) return Failure(SQLITE_IOERR, TEXT("Cannot inspect durable world."));
			const bool bPresent = Size >= 0;
#else
			const bool bPresent = IFileManager::Get().FileExists(*Profile.Path);
#endif
			if (bCreate && bPresent) return FESQLResult::Error(EESQLStatus::InUse, TEXT("Create refuses existing files."));
			if (!bCreate && !bPresent) return FESQLResult::Error(EESQLStatus::NotFound, TEXT("Missing database."));
#if !ESQL_WITH_LINUX_VFS
			if (!bCreate && IFileManager::Get().FileSize(*Profile.Path) == 0)
				return Failure(SQLITE_NOTADB, TEXT("An empty file is not an existing database."));
#endif
			if (bCreate)
			{
				// A killed start must not leave a file without its tables under the final name. The next start would
				// take it for an existing world. Build the first content in memory and publish it like any copy.
				FESQLProfile Draft = Profile;
				Draft.Storage = EESQLStorage::Memory;
				Draft.Path.Reset();
				FConnection Blank;
				FESQLResult Built = Blank.Open(Draft);
				if (Built.IsSuccess()) Built = Blank.CopyTo(Profile.Path);
				Blank.Close();
				if (!Built.IsSuccess()) return Built;
			}
		}
		// The replica's private handle belongs to the FIFO or the one apply
		// worker. Transfer requires an idle FIFO and rejects reads until
		// publication. Avoid taking a connection lock for each bound cell.
		const bool bExclusiveReplica = Profile.Role == EESQLRole::Replica && Profile.Storage == EESQLStorage::Memory;
		FESQLResult Result = Connect(bDisk ? Profile.Path : FString(TEXT(":memory:")),
			SQLITE_OPEN_READWRITE | (bDisk ? 0 : SQLITE_OPEN_CREATE) |
			(bExclusiveReplica ? SQLITE_OPEN_NOMUTEX : 0), Db);
		if (!Result.IsSuccess()) return Result;
#if !ESQL_WITH_LINUX_VFS
		if (bDisk && bCreate) Created = Profile.Path;
#endif
		bool bOpened = false, bProven = false;
		ON_SCOPE_EXIT { if (!bOpened) Discard(); };
		if (bDisk)
		{
			if (!CheckValue(Db, "PRAGMA locking_mode=EXCLUSIVE", "exclusive"))
				return Failure(sqlite3_errcode(Db), TEXT("Exclusive WAL unavailable."));
#if ESQL_WITH_LINUX_VFS
			// Measure only after acquiring the lifetime lock, before replaying a hot log.
			int64 LogBytes;
			if (!LinuxStorage::Size(Profile.Path, FileBytes) || !LinuxStorage::Size(Profile.Path + TEXT("-wal"), LogBytes))
				return Failure(SQLITE_IOERR, TEXT("Cannot measure durable database."));
			if (FileBytes < 100) return Failure(SQLITE_NOTADB, TEXT("Incomplete durable database."));
			if (FileBytes > MAX_int64 / 1024 || LogBytes > MAX_int64 / 1024)
				return Failure(SQLITE_TOOBIG, TEXT("Database exceeds validation limits."));
			if (LogBytes > 0) FileBytes += LogBytes;
#endif
			Result = CheckClosed(Db, Profile.Path, bProven);
			if (!Result.IsSuccess()) return Result;
#if !ESQL_WITH_LINUX_VFS
			// An outdated checksum has to go before the next line turns a finished copy into a file like the one it describes.
			if (!bProven) FileLayer::Remove(ProofPath(Profile.Path));
#endif
			if (!CheckValue(Db, "PRAGMA journal_mode=WAL", "wal")
				|| !Exec(Db, "PRAGMA synchronous=NORMAL; PRAGMA wal_autocheckpoint=0; PRAGMA cache_size=-32768;")
				|| !CheckValue(Db, "PRAGMA synchronous", "1") || !CheckValue(Db, "PRAGMA wal_autocheckpoint", "0"))
				return Failure(sqlite3_errcode(Db), TEXT("Exclusive WAL unavailable."));
			bDurable = true;
			sqlite3_wal_hook(Db, [](void* Context, sqlite3*, const char*, int Frames) -> int
			{
				static_cast<FConnection*>(Context)->WalFrames = Frames;
				return SQLITE_OK;
			}, this);
		}
		if (bInitialImage)
		{
#if ESQL_WITH_LINUX_VFS
			Result = CopyImage(Db, File, Profile.MaxImageMB, &Profile.Limits, &FileBytes);
#else
			// Never open the source through a writable VFS or recover a journal into it.
			for (const TCHAR* Suffix : {TEXT("-wal"), TEXT("-journal")})
				if (IFileManager::Get().FileSize(*(File + Suffix)) > 0)
					return FESQLResult::Error(EESQLStatus::InUse, TEXT("An initial image must be standalone."));
			Result = CopyImage(Db, File, Profile.MaxImageMB, &Profile.Limits);
#endif
			if (!Result.IsSuccess()) return Result;
			if (!CheckValue(Db, "SELECT count(*) FROM main.sqlite_schema WHERE name='esql_meta' COLLATE NOCASE", "0"))
				return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("A managed world cannot seed an unmanaged session."));
			if (!CheckForeignKeys()) return Failure(SQLITE_CORRUPT, TEXT("Initial image foreign key check failed."));
		}
		else if (!Profile.SnapshotPath.IsEmpty())
		{
			Result = Inspect(Profile, Profile.SnapshotPath);
			if (!Result.IsSuccess()) return Result;
			if (!CheckForeignKeys()) return Failure(SQLITE_CORRUPT, TEXT("Snapshot foreign key check failed."));
		}
		if (Profile.Role == EESQLRole::Inspector) Result = Inspect(Profile, Profile.Path);
		else if (Profile.Storage == EESQLStorage::Image) Result = AttachImage(Profile.Path, Profile.MaxImageMB, true);
		else if (!Profile.CatalogPath.IsEmpty()) Result = AttachImage(Profile.CatalogPath, Profile.MaxImageMB, false);
		if (!Result.IsSuccess()) return Result;

		if (!Exec(Db, "PRAGMA foreign_keys=ON; PRAGMA recursive_triggers=ON; PRAGMA temp_store=MEMORY;")
			|| !CheckValue(Db, "PRAGMA foreign_keys", "1") || !CheckValue(Db, "PRAGMA recursive_triggers", "1")
			|| !CheckValue(Db, "PRAGMA temp_store", "2"))
			return Failure(sqlite3_errcode(Db), TEXT("Connection settings did not take effect."));
		if (bCreate && !bDisk && !Profile.InitialSchema.IsEmpty())
		{
			Result=InitializeSchema(Db,Profile.InitialSchema);
			if (!Result.IsSuccess()) return Result;
		}
		if (Profile.Role != EESQLRole::Authority &&
			(!Exec(Db, "PRAGMA query_only=ON") || !CheckValue(Db, "PRAGMA query_only", "1")))
		{
			return Failure(SQLITE_READONLY, TEXT("Read-only protection failed."));
		}
		if (bFromFile)
		{
			// A packaged catalog is one bounded image. No filesystem metadata or WAL is required.
#if ESQL_WITH_LINUX_VFS
			if (Profile.Role == EESQLRole::Catalog && Image) FileBytes = Image->Num();
#else
			if (!FileLayer::IsSupported() && Image) FileBytes = Image->Num();
#endif
			BoundFile();
		}
		// The checksum covers every byte, so the structure is as sound as it was at the last close.
		if (Profile.Role != EESQLRole::Catalog && !bProven && !CheckValue(Db, "PRAGMA main.quick_check(1)", "ok"))
			return Failure(SQLITE_CORRUPT, TEXT("Integrity check failed."));
		bOpened = true;
		return {};
	}

	void FConnection::BoundFile()
	{
		StepsLeft = MakeUnique<int64>();
		BoundFileChecks(Db, FileBytes, MaxValueBytes, *StepsLeft);
	}

	void FConnection::StartPlay()
	{
#if !ESQL_WITH_LINUX_VFS
		if (bDurable) FileLayer::Remove(ProofPath(UTF8_TO_TCHAR(sqlite3_db_filename(Db, "main"))));
#endif
		if (!StepsLeft) return;
		sqlite3_progress_handler(Db, 0, nullptr, nullptr);
		sqlite3_limit(Db, SQLITE_LIMIT_LENGTH, MAX_int32);
		StepsLeft.Reset();
	}

	bool FConnection::CheckForeignKeys()
	{
		const bool bPlaying = !StepsLeft;
		if (bPlaying) BoundFile();
		const bool bValid = CheckValue(Db, "SELECT count(*) FROM pragma_foreign_key_check", "0");
		if (bPlaying) StartPlay();
		return bValid;
	}

	bool FConnection::CheckpointIfNeeded()
	{
		// About 4 MiB at 4 KiB per page. Run on the serialized writer between
		// groups so a checkpoint error cannot change a completed commit's result.
		if (WalFrames < 1024) return true;
		if (sqlite3_wal_checkpoint_v2(Db, "main", SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr) != SQLITE_OK)
			return false;
		WalFrames = 0;
		return true;
	}

	FESQLResult FConnection::CopyTo(const FString& Destination, const TAtomic<bool>* Cancelled) const
	{
		if (!FileLayer::IsNativeReady())
			return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("Database copies require native file storage."));
		if (Destination.IsEmpty() || FPaths::IsRelative(Destination) || Destination.Len() != FCString::Strlen(*Destination))
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("An absolute destination is required."));
#if ESQL_WITH_LINUX_VFS
		int64 Size;
		if (!LinuxStorage::Size(Destination, Size)) return Failure(SQLITE_IOERR, TEXT("Cannot inspect copy destination."));
		if (Size >= 0) return Failure(SQLITE_BUSY, TEXT("Copy refuses existing files."));
		// Use a unique sibling, never clear a shared scratch name. An interrupted
		// copy can leave only this uncommitted file and its own sidecars.
		const FString Candidate = FPaths::GetPath(Destination) / (TEXT(".esql-") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp"));
		const FESQLResult Result = WriteTo(Candidate, Cancelled, true);
		if (!Result.IsSuccess()) return Result;
		const FTCHARToUTF8 From(*Candidate), To(*Destination);
		const auto Published = LinuxFiles::Publish(From.Get(), To.Get(), true);
		if (Published == LinuxFiles::EPublish::Published) return {};
		if (Published == LinuxFiles::EPublish::Unknown)
			return FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Copy publication uncertain. Check the destination before retrying."));
		const int Error = errno;
		LinuxFiles::Remove(From.Get());
		return Failure(Error == EEXIST || Error == EBUSY || Error == EAGAIN ? SQLITE_BUSY : SQLITE_IOERR,
			TEXT("Cannot publish a standalone copy without replacing a file or sidecar."));
#else
		if (IFileManager::Get().FileExists(*Destination))
			return FESQLResult::Error(EESQLStatus::InUse, TEXT("Copy refuses existing files."));
		// An interrupted copy may only leave this name behind. A partial file under the final name would pass for a world.
		const FString Candidate = Destination + TEXT(".esql-tmp");
		const auto Clear = [&Candidate]
		{
			bool bGone = true;
			for (const TCHAR* Suffix : {TEXT(""), TEXT("-journal"), TEXT("-wal"), TEXT("-shm")})
				bGone &= FileLayer::Remove(Candidate + Suffix);
			return bGone;
		};
		if (!Clear()) return FESQLResult::Error(EESQLStatus::InUse, TEXT("An interrupted copy is in the way."));
		FESQLResult Result = WriteTo(Candidate, Cancelled, true);
		if (Result.IsSuccess() && !FileLayer::Rename(Candidate, Destination))
			Result = IFileManager::Get().FileExists(*Destination)
				? FESQLResult::Error(EESQLStatus::InUse, TEXT("Copy refuses existing files."))
				: FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot name the finished copy."));
		if (!Result.IsSuccess()) Clear();
		return Result;
#endif
	}

	FESQLResult FConnection::WriteTo(const FString& Destination, const TAtomic<bool>* Cancelled, bool bCheck) const
	{
		sqlite3* Target = nullptr;
		FESQLResult Result = Connect(Destination, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, Target);
		const bool bCreated = Result.IsSuccess();
		// The source's first page can mark the destination as WAL. Acquire exclusive
		// locking before the backup so SQLite can transition it back without shared memory.
		if (Result.IsSuccess() && !CheckValue(Target, "PRAGMA locking_mode=EXCLUSIVE", "exclusive"))
			Result = Failure(sqlite3_errcode(Target), TEXT("Cannot acquire exclusive copy destination."));
		if (Result.IsSuccess()) Result = Backup(Db, Target, Cancelled);
		if (Result.IsSuccess() && bCheck) Slots::StopWhen(Target, Cancelled);
		if (Result.IsSuccess() && (!CheckValue(Target, "PRAGMA journal_mode=DELETE", "delete")
			|| (bCheck && !CheckValue(Target, "PRAGMA quick_check(1)", "ok"))))
			Result = Cancelled && Cancelled->Load() ? Slots::Dropped()
				: Failure(sqlite3_errcode(Target), TEXT("Standalone copy verification failed."));
		if (bCreated && !Result.IsSuccess()) FileLayer::DiscardNewFile(Target);
		if (Target && sqlite3_close(Target) != SQLITE_OK)
			return Failure(SQLITE_BUSY, TEXT("Could not close copy."));
		return Result;
	}

	FESQLResult FConnection::Close(bool bSign)
	{
		FESQLResult Result;
		if (Db)
		{
			FString World, Body, Checksum;
			if (bDurable)
			{
				const int Code = sqlite3_wal_checkpoint_v2(Db, "main", SQLITE_CHECKPOINT_TRUNCATE, nullptr, nullptr);
				if (Code != SQLITE_OK) Result = Failure(Code, TEXT("Final WAL checkpoint failed."));
				else if (bSign)
				{
					World = UTF8_TO_TCHAR(sqlite3_db_filename(Db, "main"));
					Body = WorldState(Db);
					if (!Body.IsEmpty()) Checksum = FileChecksum(Db);
				}
			}
#if !ESQL_WITH_LINUX_VFS
			sqlite3_close_v2(Db);
			Db = nullptr;
#endif
			if (!Checksum.IsEmpty())
			{
				// A world without a proof gets its structure checked instead, so
				// a full disk or a held proof file is no error here.
				Body += LexToString(FileLayer::LastWrite(World)) + TEXT("|") + Checksum;
#if ESQL_WITH_LINUX_VFS
				// The checkpoint has truncated the log. Keep the main lock until
				// the new proof is complete, even if another opener is waiting.
				Slots::WriteText(ProofPath(World), Body + TEXT("|") + TextChecksum(Body));
#else
				const FTCHARToUTF8 Utf8(*(Body + TEXT("|") + TextChecksum(Body)));
				const TArray<uint8> Data(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
				const FString Proof = ProofPath(World);
				if (FileLayer::Remove(Proof) && !Slots::Flush(Proof, &Data)) FileLayer::Remove(Proof);
#endif
			}
#if ESQL_WITH_LINUX_VFS
			// A successful rename is the publication point. Another process
			// may have acquired the file between publication and our reopen.
			sqlite3_close_v2(Db);
			Db = nullptr;
#else
			if (bDiscard && !Created.IsEmpty())
				for (const TCHAR* Suffix : {TEXT(""), TEXT("-wal"), TEXT("-journal")}) FileLayer::Remove(Created + Suffix);
#endif
		}
		Image.Reset();
#if WITH_EDITOR
		FailedImage.Reset();
		ReportWorld.Reset();
#endif
		return Result;
	}
}
