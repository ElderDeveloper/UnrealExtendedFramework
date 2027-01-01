// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAttachmentComponent.h"

#include "ESQLFileLayer.h"
#include "ESQLFormat.h"
#include "ESQLGuestWork.h"
#include "ESQLSubsystem.h"
#include "ESQLWireBuffer.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Hash/Blake3.h"
#include "IncludeSQLite.h"
#include "Misc/Compression.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tasks/Pipe.h"
#include "Tasks/Task.h"

// The worker owns these outputs until Ready. Dropping the transfer invalidates
// publication without waiting. An abandoned candidate never becomes a generation.
struct FESQLGuestWork
{
	TAtomic<bool> Ready{false};
	TAtomic<bool> Abandoned{false};
	bool bSucceeded = false;
	FESQLGuestCheckpointResult Result;
	TArray<uint8> Bytes;
	FString Temp;
	TArray<FString> Retire;
	double GiveUp = 0;

	~FESQLGuestWork()
	{
		// A file that is still held goes with the next checkpoint that finds it an hour old.
		if (!Temp.IsEmpty()) IFileManager::Get().Delete(*Temp, false, false, true);
	}
};

namespace ESQL::Guest
{
	using namespace Wire;

	// Serialize private SQLite builds and bound the number of retained buffers.
	// The game thread is the only producer and never waits during play.
	static UE::Tasks::FPipe Workers{TEXT("ExtendedSQL guest profiles")};
	static TAtomic<int32> Outstanding{0};

	void Drain()
	{
		Workers.WaitUntilEmpty();
	}

	template<class F>
	static TSharedPtr<FESQLGuestWork> Submit(F&& Task)
	{
		check(IsInGameThread());
		if (Outstanding.Load() >= 16) return {};
		++Outstanding;
		auto Work = MakeShared<FESQLGuestWork>();
		Workers.Launch(UE_SOURCE_LOCATION, [Work, Task = MoveTemp(Task)]() mutable
		{
			Work->bSucceeded = Task(*Work);
			--Outstanding;
			Work->Ready.Store(true);
		}, UE::Tasks::ETaskPriority::BackgroundNormal);
		return Work;
	}

	// A process that dies leaves its unfinished files behind. No step takes an hour, so an older file has no owner.
	static void Sweep(const FString& Pattern)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *Pattern, true, false);
		for (const FString& File : Files)
		{
			const FString Path = FPaths::GetPath(Pattern) / File;
			if (IFileManager::Get().GetFileAgeSeconds(*Path) > 3600) IFileManager::Get().Delete(*Path, false, false, true);
		}
	}

	// This digest detects corruption and mismatched selections. Authentication belongs to the connection.
	static void Field(FBlake3& Hash, const FString& Value)
	{
		const FTCHARToUTF8 Encoded(*Value);
		Hash.Update(Encoded.Get(), Encoded.Length() + 1);
	}

	static FBlake3Hash Digest(const FESQLGuestCheckpointOptions& Options, const FString& Player,
		const FString& Signature, const TArray<FESQLPlayerTable>& Layout, const uint8* Data, int32 Size)
	{
		FBlake3 Hash;
		Field(Hash, TEXT("guest_v1"));
		Field(Hash, Options.Plan.ProfileId);
		Field(Hash, Player);
		Field(Hash, Signature);
		for (const auto& Table : Layout)
		{
			Field(Hash, Table.Table);
			Field(Hash, Table.OwnerColumn);
			Field(Hash, Table.ParentTable);
			Field(Hash, Table.ParentColumn);
			for (const auto& Column : Table.Columns) Field(Hash, Column);
			Field(Hash, FString());
		}
		Hash.Update(Data, Size);
		return Hash.Finalize();
	}

	static bool EncodeCell(FBodyWriter& Writer, sqlite3_stmt* Read, int32 Column)
	{
		const uint8 Type = uint8(sqlite3_column_type(Read, Column));
		if (!Writer.Scalar(Type)) return false;
		switch (Type)
		{
		case SQLITE_NULL: return true;
		case SQLITE_INTEGER: return Writer.Scalar(sqlite3_column_int64(Read, Column));
		case SQLITE_FLOAT: return Writer.Scalar(sqlite3_column_double(Read, Column));
		case SQLITE_TEXT:
		case SQLITE_BLOB:
		{
			const void* Data = Type == SQLITE_TEXT ? sqlite3_column_text(Read, Column) : sqlite3_column_blob(Read, Column);
			const int32 Size = sqlite3_column_bytes(Read, Column);
			return (!Size || Data) && Writer.Scalar(Size) && Writer.Write(Data, Size);
		}
		default: return false;
		}
	}

	static bool DecodeCell(FBodyReader& Reader, sqlite3_stmt* Write, int32 Index)
	{
		uint8 Type;
		if (!Reader.Scalar(Type)) return false;
		switch (Type)
		{
		case SQLITE_NULL: return sqlite3_bind_null(Write, Index) == SQLITE_OK;
		case SQLITE_INTEGER:
		{
			int64 Number;
			return Reader.Scalar(Number) && sqlite3_bind_int64(Write, Index, Number) == SQLITE_OK;
		}
		case SQLITE_FLOAT:
		{
			double Number;
			return Reader.Scalar(Number) && FMath::IsFinite(Number) && sqlite3_bind_double(Write, Index, Number) == SQLITE_OK;
		}
		case SQLITE_TEXT:
		case SQLITE_BLOB:
		{
			int32 Size;
			if (!Reader.Scalar(Size)) return false;
			const uint8* Data = Reader.Take(Size);
			if (!Data) return false;
			// Reader owns the entire body until every statement has been finalized.
			return (Type == SQLITE_TEXT
				? sqlite3_bind_text(Write, Index, reinterpret_cast<const char*>(Data), Size, SQLITE_STATIC)
				: sqlite3_bind_blob(Write, Index, Data, Size, SQLITE_STATIC)) == SQLITE_OK;
		}
		default: return false;
		}
	}

	// Serialize typed values only. The receiver builds its own schema and binds the data.
	// No remote database pages, SQL, table names or file names reach SQLite.
	template<class TBuffer>
	static bool Rows(const FString& File, const FESQLGuestCheckpointOptions& Options,
		const TArray<FESQLPlayerTable>& Layout, TBuffer& Buffer, FString& Error)
	{
		constexpr bool bReceive = TBuffer::bReading;
		sqlite3* Db = nullptr;
		ON_SCOPE_EXIT { if (Db) sqlite3_close_v2(Db); };
		const int Flags = bReceive ? SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE : SQLITE_OPEN_READONLY;
		if (!UESQLSubsystem::SupportsSQLNativeFiles() ||
			sqlite3_open_v2(TCHAR_TO_UTF8(*File), &Db, Flags | SQLITE_OPEN_PRIVATECACHE, FileLayer::Name()) != SQLITE_OK ||
			!FileLayer::Configure(Db) || sqlite3_exec(Db, "PRAGMA trusted_schema=OFF;PRAGMA temp_store=MEMORY;", nullptr, nullptr, nullptr) != SQLITE_OK)
			return false;
		if constexpr (bReceive)
		{
			if (!UESQLPersistenceLibrary::CreateSQLPlayerLayout(Db, Options.Plan, Options.LocalPlayerId, Options.Tables, Error) ||
				sqlite3_exec(Db, "BEGIN", nullptr, nullptr, nullptr) != SQLITE_OK) return false;
		}
		int32 Count = 0;
		for (const auto& Spec : Layout)
		{
			if (!Format::ValidName(Spec.Table)) return false;
			const int32 Width = 1 + Spec.Columns.Num();
			FString Sql = FString::Printf(TEXT("SELECT * FROM \"%s\""), *Spec.Table);
			if constexpr (bReceive)
			{
				Sql = FString::Printf(TEXT("INSERT INTO \"%s\" VALUES(?"), *Spec.Table);
				for (int32 I = 1; I < Width; ++I) Sql += TEXT(",?");
				Sql += TEXT(")");
			}
			sqlite3_stmt* Statement = nullptr;
			ON_SCOPE_EXIT { sqlite3_finalize(Statement); };
			if (sqlite3_prepare_v2(Db, TCHAR_TO_UTF8(*Sql), -1, &Statement, nullptr) != SQLITE_OK || !Statement) return false;
			for (;;)
			{
				uint8 Marker = 0;
				if constexpr (!bReceive)
				{
					const int Code = sqlite3_step(Statement);
					if (Code != SQLITE_ROW && Code != SQLITE_DONE) return false;
					Marker = Code == SQLITE_ROW ? 1 : 0;
				}
				if (!Buffer.Scalar(Marker)) return false;
				if (!Marker) break;
				if (Marker != 1 || ++Count > 65536) return false;
				for (int32 I = 0; I < Width; ++I)
				{
					if constexpr (bReceive)
					{
						if (!DecodeCell(Buffer, Statement, I + 1)) return false;
					}
					else if (!EncodeCell(Buffer, Statement, I)) return false;
				}
				if constexpr (bReceive)
				{
					if (sqlite3_step(Statement) != SQLITE_DONE || sqlite3_reset(Statement) != SQLITE_OK) return false;
				}
			}
		}
		if constexpr (bReceive)
			return !Buffer.Remaining && sqlite3_exec(Db, "COMMIT", nullptr, nullptr, nullptr) == SQLITE_OK;
		return true;
	}

	constexpr int32 DigestSize = sizeof(FBlake3Hash::ByteArray);
	constexpr int32 HeaderSize = DigestSize + sizeof(int32);

	static bool Pack(const FString& Snapshot, const FESQLGuestCheckpointOptions& Options, const FString& Player,
		TArray<uint8>& Payload)
	{
		const FString File = Snapshot + TEXT(".portable");
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*File); };
		FString Signature, Error;
		TArray<FESQLPlayerTable> Layout;
		int64 Count = 0;
		TArray<uint8> Body;
		FBodyWriter Writer{Body};
		if (!UESQLPersistenceLibrary::GetSQLPlayerLayout(Options.Plan, Options.Tables, Layout, Signature, Error) ||
			!UESQLPersistenceLibrary::ExportSQLPlayerProfile(Options.Plan, Snapshot, File, Player, Options.Tables, Count, Error) ||
			!Rows(File, Options, Layout, Writer, Error)) return false;
		int32 Size = FCompression::CompressMemoryBound(NAME_Zlib, Writer.Offset);
		if (Size <= 0) return false;
		Payload.SetNumUninitialized(HeaderSize + Size);
		if (!FCompression::CompressMemory(NAME_Zlib, Payload.GetData() + HeaderSize, Size, Body.GetData(), Writer.Offset)) return false;
		Payload.SetNum(HeaderSize + Size);
		FMemory::Memcpy(Payload.GetData() + DigestSize, &Writer.Offset, sizeof(int32));
		const auto Hash = Digest(Options, Player, Signature, Layout, Payload.GetData() + DigestSize, Payload.Num() - DigestSize);
		FMemory::Memcpy(Payload.GetData(), Hash.GetBytes(), DigestSize);
		return true;
	}

	static bool Unpack(const FString& File, const FESQLGuestCheckpointOptions& Options,
		const TArray<uint8>& Payload, FString& Error)
	{
		FString Signature;
		TArray<FESQLPlayerTable> Layout;
		if (Payload.Num() <= HeaderSize ||
			!UESQLPersistenceLibrary::GetSQLPlayerLayout(Options.Plan, Options.Tables, Layout, Signature, Error)) return false;
		const auto Hash = Digest(Options, Options.LocalPlayerId, Signature, Layout, Payload.GetData() + DigestSize, Payload.Num() - DigestSize);
		if (FMemory::Memcmp(Payload.GetData(), Hash.GetBytes(), DigestSize)) return false;
		int32 Size;
		FMemory::Memcpy(&Size, Payload.GetData() + DigestSize, sizeof(Size));
		if (Size <= 0 || Size > MaxBody) return false;
		TArray<uint8> Body;
		Body.SetNumZeroed(Size);
		if (!FCompression::UncompressMemory(NAME_Zlib, Body.GetData(), Size, Payload.GetData() + HeaderSize, Payload.Num() - HeaderSize)) return false;
		FBodyReader Reader{Body.GetData(), Size};
		return Rows(File, Options, Layout, Reader, Error);
	}

	static FString Prefix(const FESQLGuestCheckpointOptions& Options)
	{
		FBlake3 Hash;
		Field(Hash, Options.Plan.ProfileId);
		Field(Hash, Options.LocalPlayerId);
		return TEXT("guest_") + LexToString(Hash.Finalize()) + TEXT("_");
	}

	static TArray<FString> Generations(const FESQLGuestCheckpointOptions& Options)
	{
		TArray<FString> Files;
		const FString Base = Prefix(Options);
		const FString LastStamp = FString::Printf(TEXT("%020lld"), FDateTime::MaxValue().GetTicks());
		IFileManager::Get().FindFiles(Files, *(Options.Directory / (Base + TEXT("*.db"))), true, false);
		Files.RemoveAll([&](const FString& File)
		{
			FGuid Id;
			if (File.Len() != Base.Len() + 20 + 1 + 32 + 3 || File[Base.Len() + 20] != '_' ||
				!FGuid::ParseExact(File.Mid(Base.Len() + 21, 32), EGuidFormats::Digits, Id)) return true;
			const FString Stamp = File.Mid(Base.Len(), 20);
			for (const TCHAR C : Stamp) if (C < '0' || C > '9') return true;
			return Stamp > LastStamp;
		});
		Files.Sort([](const FString& A, const FString& B) { return A > B; });
		return Files;
	}

	static bool Verify(const FESQLGuestCheckpointOptions& Options, const FString& Path, int64& Count, FString& Error)
	{
		FESQLUpgradeReport Report;
		return UESQLPersistenceLibrary::PreviewSQLPlayerImport(Options.Plan, {}, Path, Options.LocalPlayerId,
			Options.Tables, Count, Report, Error, true);
	}

	static bool FindLatest(const FESQLGuestCheckpointOptions& Options, FESQLGuestCheckpointResult& Result)
	{
		if (!UESQLSubsystem::SupportsSQLNativeFiles()) return false;
		const auto Files = Generations(Options);
		for (const FString& File : Files)
		{
			const FString Path = Options.Directory / File;
			if (!Verify(Options, Path, Result.Rows, Result.Error)) continue;
			Result.Path = Path;
			Result.Error.Reset();
			return true;
		}
		Result.Error = TEXT("No verified guest checkpoint was found.");
		return false;
	}

	static bool Stage(const FESQLGuestCheckpointOptions& Options, const TArray<uint8>& Payload, FESQLGuestWork& Work)
	{
		if (!UESQLSubsystem::SupportsSQLNativeFiles()) return false;
		auto& Result = Work.Result;
		Sweep(Options.Directory / TEXT("*.partial*"));
		const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Work.Temp = Options.Directory / (Id + TEXT(".partial"));
		if (!Unpack(Work.Temp, Options, Payload, Result.Error) || !Verify(Options, Work.Temp, Result.Rows, Result.Error)) return false;
		const auto Existing = Generations(Options);
		const FString Base = Prefix(Options);
		int64 Ticks = FDateTime::UtcNow().GetTicks();
		if (Existing.Num()) Ticks = FMath::Max(Ticks, FCString::Atoi64(*Existing[0].Mid(Base.Len(), 20)) + int64(1));
		Result.Path = Options.Directory / (Base + FString::Printf(TEXT("%020lld_"), Ticks) + Id + TEXT(".db"));
		// Only verified files count, like the new one. A damaged file must not push out a good one.
		int32 Kept = 1;
		for (int32 Index = 0; Existing.Num() >= Options.Retain && Index < Existing.Num(); ++Index)
		{
			const FString Path = Options.Directory / Existing[Index];
			int64 Rows = 0;
			FString Unused;
			if (Kept == Options.Retain) Work.Retire.Add(Path);
			else if (Verify(Options, Path, Rows, Unused)) ++Kept;
		}
		return true;
	}

	static bool Publish(FESQLGuestWork& Work)
	{
		if (!UESQLSubsystem::SupportsSQLNativeFiles()) return false;
		// Same-directory rename only after the current transfer survives cancellation,
		// travel, disconnect and timeout checks on the game thread.
		if (!FPlatformFileManager::Get().GetPlatformFile().MoveFile(*Work.Result.Path, *Work.Temp)) return false;
		Work.Temp.Reset();
		if (Work.Retire.Num())
		{
			Workers.Launch(UE_SOURCE_LOCATION, [Files = MoveTemp(Work.Retire)]
			{
				for (const auto& File : Files) IFileManager::Get().Delete(*File);
			}, UE::Tasks::ETaskPriority::BackgroundNormal);
		}
		return true;
	}
}

FString UESQLAttachmentComponent::IdentifyCheckpointGuest_Implementation(APlayerController* Requester) const
{
	return NativeGuestPolicy ? NativeGuestPolicy(Requester) : FString();
}

bool UESQLAttachmentComponent::ConfigureGuestCheckpoints(const FESQLGuestCheckpointOptions& Options, FString& Error)
{
	Error.Reset();
	const auto* Controller = Cast<APlayerController>(GetOwner());
	if (bEnding || !Controller || Guest.bCheckpoint || Host.bCheckpoint || !FMath::IsFinite(Options.IntervalSeconds) ||
		(Options.IntervalSeconds != 0 && Options.IntervalSeconds < 1) || Options.Retain < 2)
	{
		Error = TEXT("Use an idle controller, retain at least two generations and specify zero or at least one second.");
		return false;
	}
	if (!UESQLSubsystem::SupportsSQLNativeFiles())
	{
		Error = TEXT("Guest checkpoints require native SQL file storage.");
		return false;
	}
	FString Signature;
	TArray<FESQLPlayerTable> Layout;
	if (!UESQLPersistenceLibrary::GetSQLPlayerLayout(Options.Plan, Options.Tables, Layout, Signature, Error)) return false;
	const bool bLocal = Controller->IsLocalController();
	if (bLocal && (Options.LocalPlayerId.IsEmpty() || Options.LocalPlayerId.Len() > 256 ||
		Options.LocalPlayerId.Len() != FCString::Strlen(*Options.LocalPlayerId) || Options.Directory.IsEmpty() ||
		Options.Directory.Len() != FCString::Strlen(*Options.Directory) ||
		FPaths::IsRelative(Options.Directory) || !IFileManager::Get().MakeDirectory(*Options.Directory, true)))
	{
		Error = TEXT("Supply an expected local player ID and a writable absolute directory.");
		return false;
	}
	Checkpoints = Options;
	if (!bLocal)
	{
		Checkpoints.LocalPlayerId.Reset();
		Checkpoints.Directory.Reset();
	}
	bCheckpointsEnabled = true;
	NextCheckpoint = bLocal && Options.IntervalSeconds > 0 ? FPlatformTime::Seconds() + Options.IntervalSeconds : 0;
	if (NextCheckpoint) SetComponentTickEnabled(true);
	return true;
}

int64 UESQLAttachmentComponent::RequestGuestCheckpoint()
{
	if (!bCheckpointsEnabled || Checkpoints.Directory.IsEmpty() || Checkpoints.LocalPlayerId.IsEmpty()) return 0;
	return Start({}, 0, {}, true);
}

void UESQLAttachmentComponent::StopGuestCheckpoints()
{
	bCheckpointsEnabled = false;
	NextCheckpoint = 0;
	const int64 Id = Guest.Id;
	if (Host.bCheckpoint) Reply(EESQLAttachmentStatus::Disconnected);
	else if (Guest.bCheckpoint && !Guest.bLookup && !Guest.Work && !bEnding) ServerRequestDownloadPart(Id, INDEX_NONE);
	if (Guest.bCheckpoint && Guest.Id == Id) FinishCheckpoint(EESQLAttachmentStatus::Disconnected);
}

FString UESQLAttachmentComponent::LatestGuestCheckpoint() const
{
	if (Checkpoints.Directory.IsEmpty() || Checkpoints.LocalPlayerId.IsEmpty()) return {};
	FESQLGuestCheckpointResult Result;
	ESQL::Guest::FindLatest(Checkpoints, Result);
	return Result.Path;
}

int64 UESQLAttachmentComponent::FindLatestGuestCheckpointAsync()
{
	if (bEnding || Guest.Id || !IsRegistered() || NextRequest == MAX_int64 ||
		Checkpoints.Directory.IsEmpty() || Checkpoints.LocalPlayerId.IsEmpty()) return 0;
	Guest.Work = ESQL::Guest::Submit([Options = Checkpoints](FESQLGuestWork& Work)
	{
		return ESQL::Guest::FindLatest(Options, Work.Result);
	});
	if (!Guest.Work) return 0;
	Guest.Id = ++NextRequest;
	Guest.bCheckpoint = Guest.bLookup = true;
	Arm(Guest);
	return Guest.Id;
}

void UESQLAttachmentComponent::BeginCheckpoint()
{
	const auto Session = ActiveSession.Pin();
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedSQL/GuestScratch"));
	if (!Session || !UESQLSubsystem::SupportsSQLNativeFiles() || !IFileManager::Get().MakeDirectory(*Directory, true))
		return Reply(EESQLAttachmentStatus::Unavailable);
	const FString Snapshot = Directory / (FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".db"));
	bWaitingOnSql = true;
	const int64 Ticket = Session->CopyTo(Snapshot, [Weak = TWeakObjectPtr<UESQLAttachmentComponent>(this), Id = Host.Id, Snapshot](FESQLResult Result)
	{
		bool bSubmitted = false;
		ON_SCOPE_EXIT { if (!bSubmitted) IFileManager::Get().Delete(*Snapshot); };
		auto* Self = Weak.Get();
		if (!Self) return;
		Self->SqlTicket = 0;
		if (Self->Host.Id != Id) return;
		if (!Self->Authorized())
		{
			if (Self->Host.Id == Id) Self->Reply(EESQLAttachmentStatus::Denied);
			return;
		}
		if (!Result.IsSuccess()) return Self->Reply(EESQLAttachmentStatus::Unavailable);
		Self->Host.Work = ESQL::Guest::Submit([Snapshot, Options = Self->Checkpoints, Player = Self->Host.Key](FESQLGuestWork& Work)
		{
			ON_SCOPE_EXIT { IFileManager::Get().Delete(*Snapshot); };
			if (!UESQLSubsystem::SupportsSQLNativeFiles()) return false;
			ESQL::Guest::Sweep(FPaths::GetPath(Snapshot) / TEXT("*"));
			return !Work.Abandoned.Load() && ESQL::Guest::Pack(Snapshot, Options, Player, Work.Bytes);
		});
		Self->Packing = Self->Host.Work;
		bSubmitted = Self->Host.Work.IsValid();
		if (!bSubmitted) return Self->Reply(EESQLAttachmentStatus::Busy);
		Self->Arm(Self->Host);
	});
	if (Ticket) SqlTicket = Ticket;
}

bool UESQLAttachmentComponent::Withdraw()
{
	// True if nothing of the current transfer can happen any more.
	if (Host.Work) Host.Work->Abandoned.Store(true);
	const auto Session = ActiveSession.Pin();
	return !SqlTicket || !Session || Session->Cancel(SqlTicket);
}

void UESQLAttachmentComponent::FinishCheckpoint(EESQLAttachmentStatus Status)
{
	if (Status == EESQLAttachmentStatus::Completed)
	{
		Guest.Work = ESQL::Guest::Submit([Options = Checkpoints, Payload = MoveTemp(Guest.Bytes)](FESQLGuestWork& Work)
		{
			return ESQL::Guest::Stage(Options, Payload, Work);
		});
		if (Guest.Work) return Arm(Guest);
		Status = EESQLAttachmentStatus::Busy;
	}
	FESQLGuestCheckpointResult Result;
	Result.Status = Status;
	DeliverCheckpoint(MoveTemp(Result));
}

void UESQLAttachmentComponent::PumpCheckpoints()
{
	if (Host.Work && Host.Work->Ready.Load())
	{
		auto Work = MoveTemp(Host.Work);
		Packing.Reset();
		bWaitingOnSql = false;
		if (!Work->bSucceeded || Work->Bytes.Num() > Limit()) return Reply(EESQLAttachmentStatus::Unavailable);
		Host.Bytes = MoveTemp(Work->Bytes);
		Host.Total = Host.Bytes.Num();
		Host.Revision = 1;
		Host.Stamp = FGuid::NewGuid();
		SendDownloadPart();
	}
	if (!Guest.Work || !Guest.Work->Ready.Load()) return;
	if (Guest.Work->bSucceeded && !Guest.bLookup && !ESQL::Guest::Publish(*Guest.Work))
	{
		// A virus scanner can still read the fresh file. Try again on the next ticks for a second instead of waiting here.
		const double Now = FPlatformTime::Seconds();
		if (!Guest.Work->GiveUp) Guest.Work->GiveUp = Now + 1;
		if (Now < Guest.Work->GiveUp) return;
		Guest.Work->bSucceeded = false;
	}
	auto Work = MoveTemp(Guest.Work);
	auto& Result = Work->Result;
	if (Work->bSucceeded) Result.Status = EESQLAttachmentStatus::Completed;
	else
	{
		Result.Status = Guest.bLookup ? EESQLAttachmentStatus::Unavailable : EESQLAttachmentStatus::Invalid;
		Result.Rows = 0;
		Result.Path.Reset();
		if (Result.Error.IsEmpty()) Result.Error = TEXT("The local checkpoint failed validation or publication.");
	}
	DeliverCheckpoint(MoveTemp(Result));
}

void UESQLAttachmentComponent::DeliverCheckpoint(FESQLGuestCheckpointResult Result)
{
	Result.Request = Guest.Id;
	Result.bLookup = Guest.bLookup;
	const int32 Total = Guest.Total;
	Guest = {};
	bNextPart = false;
	if (!Result.bLookup && Result.Status == EESQLAttachmentStatus::Completed) OnAttachmentProgress.Broadcast(Result.Request, Total, Total);
	OnGuestCheckpointFinishedNative.Broadcast(Result);
	OnGuestCheckpointFinished.Broadcast(Result);
}
