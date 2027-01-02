// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveFile.h"

#include "Async/Async.h"
#include "CoreGlobals.h"
#include "ESaveGameData.h"
#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "ExtendedSaveModule.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Compression.h"
#include "Misc/Crc.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace ESaveFilePrivate
{
	/** What Write has given to the platform. It exists until the platform has answered. */
	struct FWriting
	{
		FString FileName;
		int32 UserIndex;
		TSharedRef<TArray<uint8>> Bytes;
		bool bOver = false;
	};
	/** Only the game thread uses it. */
	TArray<TWeakPtr<FWriting>> Writing;

	/** The platform I/O and the readback share this deadline. */
	constexpr double MaxWaitSeconds = 3.0;

	/** The generic platform queues writes on this pipe, but posts their callbacks to the game thread. */
	struct FSaveIO : ISaveGameSystem
	{
		static bool HasWork() { return AsyncTaskPipe.HasWork(); }

		static bool WaitForPendingIO()
		{
			// A task with no prerequisites follows the writes already queued. Later saves need not finish.
			return !AsyncTaskPipe.HasWork()
				|| AsyncTaskPipe.Launch(UE_SOURCE_LOCATION, []() {}).Wait(FTimespan::FromSeconds(MaxWaitSeconds));
		}
	};

	/** This platform writes on that pipe. Some have a way of their own. */
	bool bWritesOnPipe = false;

	/** The first bytes of a slot's file: ESAV. */
	constexpr uint32 FileMark = 0x56415345;

	/** Around the seal. */
	constexpr uint32 StartMark = 0x5345534C;
	constexpr uint32 EndMark = 0x4C534553;
	constexpr int32 FlagDeleted = 1;

	/** Start mark, format, flags, data size, data checksum, sequence, revision, time, seal checksum, end mark. */
	constexpr int32 SealSize = 4 + 4 + 4 + 4 + 4 + 8 + 16 + 8 + 4 + 4;

	/** The seal's fields, in file order. */
	struct FFields
	{
		uint32 Start = StartMark;
		int32 Format = 0;
		int32 Flags = 0;
		int32 DataSize = 0;
		uint32 DataChecksum = 0;
		int64 Sequence = 0;
		FGuid Revision;
		int64 TimeTicks = 0;

		void Serialize(FArchive& Ar)
		{
			Ar << Start << Format << Flags << DataSize << DataChecksum << Sequence << Revision << TimeTicks;
		}
	};

	/** The checksum covers everything but itself and the end mark. */
	constexpr int32 ChecksummedSize = SealSize - 8;

	// A slot. Whoever adds something here raises ESaveFormat::Slot, and reads the older format without it.
	// The test UnrealExtendedSave.SlotFile fails when a variable of these structs is not written.

	void Serialize(FArchive& Ar, FDateTime& Time)
	{
		int64 Ticks = Time.GetTicks();
		Ar << Ticks;
		Time = FDateTime(Ticks);
	}

	void Serialize(FArchive& Ar, FTransform& Transform)
	{
		FQuat Rotation = Transform.GetRotation();
		FVector Location = Transform.GetLocation();
		FVector Scale = Transform.GetScale3D();
		double* const Numbers[] = { &Rotation.X, &Rotation.Y, &Rotation.Z, &Rotation.W, &Location.X, &Location.Y, &Location.Z, &Scale.X, &Scale.Y, &Scale.Z };
		for (double* Number : Numbers)
		{
			Ar << *Number;
		}
		if (Ar.IsLoading())
		{
			if (Rotation.ContainsNaN() || Location.ContainsNaN() || Scale.ContainsNaN())
			{
				Ar.SetError();
				return;
			}
			Transform = FTransform(Rotation, Location, Scale);
		}
	}

	void Serialize(FArchive& Ar, FSoftClassPath& Class)
	{
		FString Path = Class.ToString();
		Ar << Path;
		if (Ar.IsLoading())
		{
			Class = FSoftClassPath(Path);
		}
	}

	void Serialize(FArchive& Ar, FESaveSlotInfo& Info, const int32 FileFormat)
	{
		Ar << Info.SlotName << Info.DisplayName;
		Serialize(Ar, Info.SaveTimeUtc);
		Ar << Info.PlayTimeSeconds << Info.LevelName << Info.SchemaVersion << Info.FileFormat << Info.BuildVersion;
		Ar << Info.SaveSequence << Info.Revision << Info.Thumbnail << Info.Extra;
		if (FileFormat >= 4)
		{
			Ar << Info.EarlierRevisions;
		}
		if (Ar.IsLoading())
		{
			Info.bHasThumbnail = Info.Thumbnail.Num() > 0;  // the file holds the image itself
		}
	}

	/** The seal knows some of it better: a save from another machine gets its place in this machine's order through it. */
	void Apply(const FESaveSeal& Seal, FESaveSlotInfo& Info)
	{
		Info.SaveTimeUtc = Seal.TimeUtc;
		Info.FileFormat = Seal.Format;
		Info.SaveSequence = Seal.Sequence;
		Info.Revision = Seal.Revision;
	}

	/** Pack writes a TArray<uint8>: its count is followed by exactly that many bytes, then the seal. */
	struct FPayload
	{
		bool bCompressed = false;
		int32 PlainSize = 0;
		int32 PackedSize = 0;

		bool ReadHeader(FArchive& Reader, const FESaveSeal& Seal, FESaveSlotInfo& Info)
		{
			uint32 Mark = 0;
			Reader << Mark;
			if (Mark != FileMark)
			{
				return false;
			}
			Serialize(Reader, Info, Seal.Format);
			FString Compression;
			Reader << Compression << PlainSize << PackedSize;
			// Names, builds and records each have at least a count. Never borrow bytes from the seal.
			if (Reader.IsError() || PlainSize < 12 || PackedSize <= 0 || PackedSize != Reader.TotalSize() - Reader.Tell())
			{
				return false;
			}
			bCompressed = !Compression.IsEmpty();
			// DEFLATE can encode at most 258 bytes with two bits. Check before allocating the output buffer.
			return bCompressed ? Compression == TEXT("Zlib") && PlainSize <= 1032LL * PackedSize : PlainSize == PackedSize;
		}
	};

	void Serialize(FArchive& Ar, FESaveBuild& Build)
	{
		Ar << Build.Versions;
		if (Ar.IsLoading() && !Ar.IsError())
		{
			FESaveBoundedReader Probe(Build.Versions);
			if (FESaveBuild::Prepare(Probe, &Build).IsError())
			{
				Ar.SetError();
			}
		}
	}

	void Serialize(FArchive& Ar, FESaveComponentRecord& Component)
	{
		Ar << Component.Name << Component.Values;
	}

	void Serialize(FArchive& Ar, FESaveInnerObject& Inner)
	{
		Serialize(Ar, Inner.Class);
		Ar << Inner.Path << Inner.Owner << Inner.Values;
	}

	template <typename T>
	void SerializeList(FArchive& Ar, TArray<T>& List)
	{
		int32 Count = List.Num();
		Ar << Count;
		if (Ar.IsLoading())
		{
			// Even an empty build has a four-byte size. Grow only as items are read successfully.
			if (Ar.IsError() || Count < 0 || Count > (Ar.TotalSize() - Ar.Tell()) / 4)
			{
				Ar.SetError();
				return;
			}
			List.Reset();
			for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
			{
				Serialize(Ar, List.AddDefaulted_GetRef());
			}
			return;
		}
		for (T& Item : List)
		{
			Serialize(Ar, Item);
		}
	}

	void Serialize(FArchive& Ar, FESaveRecord& Record)
	{
		Ar << Record.Id << Record.World;
		Serialize(Ar, Record.Class);
		Ar << Record.bSpawned << Record.bPlayer << Record.bDestroyed << Record.bHasTransform;
		Serialize(Ar, Record.Transform);
		Ar << Record.Version << Record.Build << Record.Values;
		SerializeList(Ar, Record.Components);
		SerializeList(Ar, Record.Inner);
	}

	/** Everything but the info. */
	template <typename Slot>
	void SerializeBody(FArchive& Ar, Slot& Data)
	{
		Data.Names.Serialize(Ar);
		SerializeList(Ar, Data.Builds);
		int32 Count = Data.Records.Num();
		Ar << Count;
		if (Ar.IsLoading())
		{
			if (Count < 0)
			{
				Ar.SetError();
				return;
			}
			for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
			{
				FESaveRecord Record;
				Serialize(Ar, Record);
				const FName Id = Record.Id;
				if (Ar.IsError() || Id.IsNone() || Data.Records.Contains(Id)
					|| (Record.Build != INDEX_NONE && !Data.Builds.IsValidIndex(Record.Build)))
				{
					Ar.SetError();
					return;
				}
				Data.Records.Add(Id, MoveTemp(Record));
			}
			return;
		}
		for (TPair<FName, FESaveRecord>& Pair : Data.Records)
		{
			Serialize(Ar, Pair.Value);
		}
	}
}

bool ESaveFile::CanRead(const int32 Format)
{
	return Format >= ESaveFormat::OldestSlot && Format <= ESaveFormat::Slot;
}

FESaveSnapshot::FESaveSnapshot(UESaveGameData& Data)
	: Info(Data.Info)
{
	FMemoryWriter Writer(Body, /*bIsPersistent*/ true);
	ESaveFilePrivate::SerializeBody(Writer, Data);
}

namespace ESaveFilePrivate
{
	/** The parts of a slot's file, before they are packed. */
	struct FUnpackedFile
	{
		TArray<uint8> Header;
		TArray<uint8> Plain;

		explicit FUnpackedFile(FESaveSnapshot&& Snapshot)
			: Plain(MoveTemp(Snapshot.Body))
		{
			FMemoryWriter Writer(Header, /*bIsPersistent*/ true);
			uint32 Mark = FileMark;
			Writer << Mark;
			Serialize(Writer, Snapshot.Info, ESaveFormat::Slot);
		}
	};

	TArray<uint8> PackFile(FUnpackedFile File)
	{
		TArray<uint8>& Plain = File.Plain;
		TArray<uint8>& Bytes = File.Header;
		FMemoryWriter Writer(Bytes, /*bIsPersistent*/ true);
		Writer.Seek(Bytes.Num());

		// Compress straight into the file. The existing format stores the compressed array
		// as its int32 byte count followed by raw bytes. Backfill the count on success.
		const int32 HeaderEnd = Bytes.Num();
		FString Compression = TEXT("Zlib");
		int32 PlainSize = Plain.Num();
		int32 PackedSize = FCompression::CompressMemoryBound(NAME_Zlib, PlainSize);
		Writer << Compression << PlainSize << PackedSize;
		const int32 PayloadStart = Bytes.Num();
		bool bPacked = false;
		if (PackedSize > 0 && PackedSize <= MAX_int32 - SealSize - PayloadStart)
		{
			Bytes.Reserve(PayloadStart + PackedSize + SealSize);
			Bytes.SetNumUninitialized(PayloadStart + PackedSize);
			bPacked = FCompression::CompressMemory(NAME_Zlib, Bytes.GetData() + PayloadStart, PackedSize,
				Plain.GetData(), PlainSize, COMPRESS_BiasSpeed) && PackedSize > 0 && PackedSize < PlainSize;
		}
		if (bPacked)
		{
			Writer.Seek(PayloadStart - static_cast<int32>(sizeof(int32)));
			Writer << PackedSize;
			Plain.Empty();
			// Give back significant unused compression capacity, keeping space for the seal.
			Bytes.SetNumUninitialized(PayloadStart + PackedSize + SealSize);
			Bytes.SetNum(PayloadStart + PackedSize, EAllowShrinking::No);
		}
		else
		{
			// Incompressible data uses the same allocation with the shorter, empty codec name.
			Bytes.SetNum(HeaderEnd, EAllowShrinking::No);
			Writer.Seek(HeaderEnd);
			Compression.Reset();
			Writer << Compression << PlainSize << Plain;
		}
		return MoveTemp(Bytes);
	}

	template <typename Observer>
	TFuture<void> QueuePack(FESaveSnapshot&& Snapshot, const FESaveSeal& NewSeal, const TSharedRef<TArray<uint8>>& OutBytes, Observer BeforeCompression)
	{
		check(IsInGameThread());
		FUnpackedFile File(MoveTemp(Snapshot));
		// Avoid dispatch overhead for small bodies, and never enqueue work during engine teardown.
		constexpr int32 AsyncThreshold = 256 * 1024;
		const bool bUsePool = File.Plain.Num() >= AsyncThreshold && FPlatformProcess::SupportsMultithreading()
			&& GThreadPool != nullptr && !IsEngineExitRequested();
		auto Finish = [Owned = MoveTemp(File), NewSeal, OutBytes, Observe = MoveTemp(BeforeCompression)]() mutable
		{
			Observe();
			TArray<uint8> Bytes = PackFile(MoveTemp(Owned));
			ESaveFile::Seal(Bytes, NewSeal);
			*OutBytes = MoveTemp(Bytes);
		};
		if (bUsePool)
		{
			return Async(EAsyncExecution::ThreadPool, MoveTemp(Finish));
		}
		Finish();
		return TFuture<void>();
	}
}

TArray<uint8> ESaveFile::Pack(UESaveGameData& Data)
{
	return ESaveFilePrivate::PackFile(ESaveFilePrivate::FUnpackedFile(FESaveSnapshot(Data)));
}

TFuture<void> ESaveFile::PackForWrite(FESaveSnapshot&& Snapshot, const FESaveSeal& NewSeal, const TSharedRef<TArray<uint8>>& OutBytes)
{
	return ESaveFilePrivate::QueuePack(MoveTemp(Snapshot), NewSeal, OutBytes, []() {});
}

#if WITH_DEV_AUTOMATION_TESTS
TFuture<void> ESaveFile::PackForWrite(FESaveSnapshot&& Snapshot, const FESaveSeal& NewSeal, const TSharedRef<TArray<uint8>>& OutBytes,
	TFunction<void()> BeforeCompression)
{
	return ESaveFilePrivate::QueuePack(MoveTemp(Snapshot), NewSeal, OutBytes, MoveTemp(BeforeCompression));
}
#endif

namespace ESaveFilePrivate
{
	/** Constant-size validation. This alone cannot authorize a load or a replacement. */
	bool ReadFooter(const TArray<uint8>& Bytes, FFields& Fields)
	{
		const int32 DataSize = Bytes.Num() - SealSize;
		if (DataSize < 0)
		{
			return false;
		}

		FMemoryReader Reader(Bytes);
		Reader.Seek(DataSize);
		Fields.Serialize(Reader);
		uint32 SealChecksum = 0;
		uint32 End = 0;
		Reader << SealChecksum << End;
		if (Fields.Start != StartMark || End != EndMark
			|| SealChecksum != FCrc::MemCrc32(Bytes.GetData() + DataSize, ChecksummedSize)
			|| Fields.DataSize != DataSize || Fields.Sequence < 0 || Fields.Sequence == MAX_int64
			|| Fields.TimeTicks < 0 || Fields.TimeTicks > FDateTime::MaxValue().GetTicks()
			|| (Fields.Format >= ESaveFormat::OldestSlot && !Fields.Revision.IsValid())
			|| (Fields.Flags != 0 && (Fields.Flags != FlagDeleted || Fields.Format < ESaveFormat::OldestSlot
				|| DataSize != static_cast<int32>(sizeof(FileMark)) || !ESaveFile::IsOurs(Bytes)))
			|| Reader.IsError())
		{
			return false;
		}

		return true;
	}

	bool VerifyFile(const TArray<uint8>& Bytes, FFields& Fields)
	{
		return ReadFooter(Bytes, Fields) && Fields.DataChecksum == FCrc::MemCrc32(Bytes.GetData(), Fields.DataSize);
	}

	/** Require the same footer as a previous full Check, including its payload length and checksum. */
	bool MatchesVerified(const TArray<uint8>& Bytes, FFields& Fields, const FESaveSeal& Verified)
	{
		return ReadFooter(Bytes, Fields) && Verified.VerifiedSize == Fields.DataSize && Verified.VerifiedChecksum == Fields.DataChecksum
			&& Verified.Revision == Fields.Revision && Verified.Format == Fields.Format
			&& Verified.Sequence == Fields.Sequence && Verified.TimeUtc.GetTicks() == Fields.TimeTicks
			&& Verified.bDeleted == (Fields.Flags == FlagDeleted);
	}

	FESaveSeal Describe(const FFields& Fields)
	{
		FESaveSeal Result;
		Result.Format = Fields.Format;
		Result.Sequence = Fields.Sequence;
		Result.Revision = Fields.Revision;
		Result.TimeUtc = FDateTime(Fields.TimeTicks);
		Result.bDeleted = (Fields.Flags & FlagDeleted) != 0;
		return Result;
	}

	void WriteSeal(TArray<uint8>& Bytes, const FESaveSeal& NewSeal, FFields& Fields)
	{
		Fields.Format = NewSeal.Format;
		Fields.Flags = NewSeal.bDeleted ? FlagDeleted : 0;
		Fields.Sequence = NewSeal.Sequence;
		Fields.Revision = NewSeal.Revision;
		Fields.TimeTicks = NewSeal.TimeUtc.GetTicks();

		// Overwrite a previous seal in place, without shrinking and growing the payload.
		FMemoryWriter Writer(Bytes);
		Writer.Seek(Fields.DataSize);
		Fields.Serialize(Writer);
		uint32 SealChecksum = FCrc::MemCrc32(Bytes.GetData() + Fields.DataSize, ChecksummedSize);
		uint32 End = EndMark;
		Writer << SealChecksum << End;
		check(Bytes.Num() - Fields.DataSize == SealSize);
	}
}

UESaveGameData* ESaveFile::Unpack(const TArray<uint8>& Bytes)
{
	FESaveSeal Found;
	return Check(Bytes, Found) ? UnpackVerified(Bytes, Found) : nullptr;
}

namespace ESaveFilePrivate
{
	/** Keep decoded data scoped until the whole file is accepted. Index repair and cloud checks
	 * may inspect many slots in a row without ever needing a live game object. */
	struct FDecodedSlot
	{
		FESaveSlotInfo Info;
		FESaveNames Names;
		TArray<FESaveBuild> Builds;
		TMap<FName, FESaveRecord> Records;
	};

	bool Decode(const TArray<uint8>& Bytes, const FESaveSeal& Verified, FDecodedSlot& Data)
	{
		FFields Fields;
		if (Verified.bDeleted || !ESaveFile::CanRead(Verified.Format) || !MatchesVerified(Bytes, Fields, Verified))
		{
			return false;
		}

		FESaveBoundedReader Reader(Bytes, SealSize);
		FPayload Payload;
		if (!Payload.ReadHeader(Reader, Verified, Data.Info))
		{
			return false;
		}

		if (Payload.bCompressed)
		{
			const uint8* Packed = Bytes.GetData() + Reader.Tell();
			TArray<uint8> Plain;
			Plain.SetNumUninitialized(Payload.PlainSize);
			if (!FCompression::UncompressMemory(NAME_Zlib, Plain.GetData(), Plain.Num(), Packed, Payload.PackedSize))
			{
				return false;
			}
			FESaveBoundedReader PlainReader(Plain);
			SerializeBody(PlainReader, Data);
			if (PlainReader.IsError() || PlainReader.Tell() != Plain.Num()) return false;
		}
		else
		{
			// The reader already ends immediately before the seal. Plain records can be
			// decoded from that window without a second payload-sized array.
			Reader.BoundAllocationsToRemainingBytes();
			SerializeBody(Reader, Data);
			if (Reader.IsError() || Reader.Tell() != Reader.TotalSize()) return false;
		}
		Apply(Verified, Data.Info);
		return true;
	}
}

UESaveGameData* ESaveFile::UnpackVerified(const TArray<uint8>& Bytes, const FESaveSeal& Verified)
{
	ESaveFilePrivate::FDecodedSlot Decoded;
	if (!ESaveFilePrivate::Decode(Bytes, Verified, Decoded)) return nullptr;

	UESaveGameData* Data = NewObject<UESaveGameData>();
	Data->Info = MoveTemp(Decoded.Info);
	Data->Names = MoveTemp(Decoded.Names);
	Data->Builds = MoveTemp(Decoded.Builds);
	Data->Records = MoveTemp(Decoded.Records);
	return Data;
}

bool ESaveFile::ValidateBodyVerified(const TArray<uint8>& Bytes, const FESaveSeal& Verified, FESaveSlotInfo* OutInfo)
{
	ESaveFilePrivate::FDecodedSlot Decoded;
	if (!ESaveFilePrivate::Decode(Bytes, Verified, Decoded)) return false;
	if (OutInfo) *OutInfo = MoveTemp(Decoded.Info);
	return true;
}

bool ESaveFile::UnpackInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo)
{
	FESaveSeal Found;
	return UnpackInfo(Bytes, OutInfo, Found);
}

bool ESaveFile::UnpackInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo, FESaveSeal& OutSeal)
{
	if (!Check(Bytes, OutSeal))
	{
		OutInfo = FESaveSlotInfo();
		return false;
	}
	return UnpackInfoVerified(Bytes, OutSeal, OutInfo);
}

bool ESaveFile::UnpackInfoVerified(const TArray<uint8>& Bytes, const FESaveSeal& Verified, FESaveSlotInfo& OutInfo)
{
	using namespace ESaveFilePrivate;

	OutInfo = FESaveSlotInfo();
	FFields Fields;
	if (Verified.bDeleted || (Verified.Format == ESaveFormat::List && !Verified.Revision.IsValid()) || !MatchesVerified(Bytes, Fields, Verified))
	{
		return false;
	}
	if (CanRead(Verified.Format))
	{
		FESaveBoundedReader Reader(Bytes, SealSize);
		FPayload Payload;
		if (!Payload.ReadHeader(Reader, Verified, OutInfo))
		{
			OutInfo = FESaveSlotInfo();
			return false;
		}
	}
	Apply(Verified, OutInfo);
	return true;
}

void ESaveFile::Seal(TArray<uint8>& Bytes, const FESaveSeal& NewSeal)
{
	using namespace ESaveFilePrivate;

	FFields Fields;
	if (!VerifyFile(Bytes, Fields))
	{
		Fields.Start = StartMark;
		Fields.DataSize = Bytes.Num();
		Fields.DataChecksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
	}
	WriteSeal(Bytes, NewSeal, Fields);
}

bool ESaveFile::ResealVerified(TArray<uint8>& Bytes, const FESaveSeal& Verified, const FESaveSeal& NewSeal)
{
	ESaveFilePrivate::FFields Fields;
	if (!ESaveFilePrivate::MatchesVerified(Bytes, Fields, Verified))
	{
		return false;
	}
	ESaveFilePrivate::WriteSeal(Bytes, NewSeal, Fields);
	return true;
}

bool ESaveFile::ReadSeal(const TArray<uint8>& Bytes, FESaveSeal& OutSeal)
{
	using namespace ESaveFilePrivate;

	OutSeal = FESaveSeal();
	FFields Fields;
	if (!ReadFooter(Bytes, Fields))
	{
		return false;
	}
	OutSeal = Describe(Fields);
	return true;
}

bool ESaveFile::Check(const TArray<uint8>& Bytes, FESaveSeal& OutSeal)
{
	using namespace ESaveFilePrivate;

	OutSeal = FESaveSeal();
	FFields Fields;
	if (!VerifyFile(Bytes, Fields))
	{
		return false;
	}
	OutSeal = Describe(Fields);
	OutSeal.VerifiedSize = Fields.DataSize;
	OutSeal.VerifiedChecksum = Fields.DataChecksum;
	return true;
}

TArray<uint8> ESaveFile::MakeDeletedMark(const FGuid& Revision)
{
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	uint32 Mark = ESaveFilePrivate::FileMark;
	Writer << Mark;

	FESaveSeal Deleted;
	Deleted.Format = ESaveFormat::Slot;
	Deleted.Revision = Revision;
	Deleted.TimeUtc = FDateTime::UtcNow();
	Deleted.bDeleted = true;
	Seal(Bytes, Deleted);
	return Bytes;
}

bool ESaveFile::IsOurs(const TArray<uint8>& Bytes)
{
	uint32 Mark = 0;
	if (Bytes.Num() >= static_cast<int32>(sizeof(Mark)))
	{
		FMemoryReader Reader(Bytes);
		Reader << Mark;
	}
	return Mark == ESaveFilePrivate::FileMark;
}

bool ESaveFile::IsBlank(const TArray<uint8>& Bytes)
{
	return !Bytes.ContainsByPredicate([](const uint8 Byte) { return Byte != 0; });
}

void ESaveFile::Write(const FString& FileName, const TSharedRef<TArray<uint8>>& Bytes, TFunction<void(bool bWritten)> OnDone)
{
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	if (!SaveSystem)
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone)]() { OnDone(false); });
		return;
	}
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	const TSharedRef<ESaveFilePrivate::FWriting> Entry = MakeShared<ESaveFilePrivate::FWriting>(ESaveFilePrivate::FWriting{ FileName, UserIndex, Bytes });
	ESaveFilePrivate::Writing.RemoveAll([](const TWeakPtr<ESaveFilePrivate::FWriting>& Candidate) { return !Candidate.IsValid(); });
	ESaveFilePrivate::Writing.Add(Entry);
	const bool bIdle = !ESaveFilePrivate::FSaveIO::HasWork();
	SaveSystem->SaveGameAsync(/*bAttemptToUseUI*/ false, *FileName, FPlatformMisc::GetPlatformUserForUserIndex(UserIndex), Bytes,
		[Entry, OnDone = MoveTemp(OnDone)](const FString&, FPlatformUserId, bool bWritten)
		{
			Entry->bOver = true;
			OnDone(bWritten);
		});
	ESaveFilePrivate::bWritesOnPipe |= bIdle && ESaveFilePrivate::FSaveIO::HasWork();
}

bool ESaveFile::WaitForWrites()
{
	using namespace ESaveFilePrivate;

	const double GiveUp = FPlatformTime::Seconds() + MaxWaitSeconds;
	bool bWaitedForIO = false;
	for (const TWeakPtr<FWriting>& Weak : Writing)
	{
		const TSharedPtr<FWriting> Entry = Weak.Pin();
		if (!Entry || Entry->bOver)
		{
			continue;
		}
		if (!bWaitedForIO)
		{
			if (!FSaveIO::WaitForPendingIO())
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("Pending save I/O did not finish within %.0f seconds."), MaxWaitSeconds);
				return false;
			}
			bWaitedForIO = true;
		}
		TArray<uint8> Bytes;
		const int32 UserIndex = Entry->UserIndex;
		while (!Entry->bOver)
		{
			// With nothing left on the pipe it was carried out, or has failed. Without the pipe only the bytes in the file tell.
			Entry->bOver = (bWritesOnPipe && !FSaveIO::HasWork()) || (UGameplayStatics::DoesSaveGameExist(Entry->FileName, UserIndex)
				&& UGameplayStatics::LoadDataFromSlot(Bytes, Entry->FileName, UserIndex) && Bytes == *Entry->Bytes);
			if (!Entry->bOver && FPlatformTime::Seconds() > GiveUp)
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("%s is not written after %.0f seconds; the game goes on without it."), *Entry->FileName, MaxWaitSeconds);
				return false;
			}
			if (!Entry->bOver)
			{
				FPlatformProcess::Sleep(0.005f);
			}
		}
	}
	return true;
}

void ESaveFile::Read(const FString& FileName, TFunction<void(bool bRead, const TArray<uint8>& Bytes)> OnDone)
{
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	if (!SaveSystem)
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone)]() { OnDone(false, TArray<uint8>()); });
		return;
	}
	SaveSystem->LoadGameAsync(/*bAttemptToUseUI*/ false, *FileName, FPlatformMisc::GetPlatformUserForUserIndex(UESaveSettings::Get()->UserIndex),
		[OnDone = MoveTemp(OnDone)](const FString&, FPlatformUserId, bool bRead, const TArray<uint8>& Bytes)
		{
			OnDone(bRead, Bytes);
		});
}
