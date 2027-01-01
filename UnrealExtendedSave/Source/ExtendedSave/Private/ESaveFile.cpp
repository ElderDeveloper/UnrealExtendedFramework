// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveFile.h"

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
		static bool WaitForPendingIO()
		{
			// A task with no prerequisites follows the writes already queued. Later saves need not finish.
			return !AsyncTaskPipe.HasWork()
				|| AsyncTaskPipe.Launch(UE_SOURCE_LOCATION, []() {}).Wait(FTimespan::FromSeconds(MaxWaitSeconds));
		}
	};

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
	void Serialize(FArchive& Ar, UESaveGameData& Data)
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

TArray<uint8> ESaveFile::Pack(UESaveGameData& Data)
{
	using namespace ESaveFilePrivate;

	TArray<uint8> Plain;
	FMemoryWriter PlainWriter(Plain, /*bIsPersistent*/ true);
	Serialize(PlainWriter, Data);

	// Zlib is there on every platform and in every build. Fast rather than small: the game waits for this.
	int32 PackedSize = FCompression::CompressMemoryBound(NAME_Zlib, Plain.Num());
	TArray<uint8> Packed;
	Packed.SetNumUninitialized(PackedSize);
	const bool bPacked = FCompression::CompressMemory(NAME_Zlib, Packed.GetData(), PackedSize, Plain.GetData(), Plain.Num(), COMPRESS_BiasSpeed) && PackedSize < Plain.Num();
	Packed.SetNum(bPacked ? PackedSize : 0);

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, /*bIsPersistent*/ true);
	uint32 Mark = FileMark;
	FString Compression = bPacked ? TEXT("Zlib") : TEXT("");
	int32 PlainSize = Plain.Num();
	Writer << Mark;
	Serialize(Writer, Data.Info, ESaveFormat::Slot);
	Writer << Compression << PlainSize << (bPacked ? Packed : Plain);
	return Bytes;
}

UESaveGameData* ESaveFile::Unpack(const TArray<uint8>& Bytes)
{
	using namespace ESaveFilePrivate;

	FESaveSeal Found;
	if (!Check(Bytes, Found) || Found.bDeleted || !CanRead(Found.Format))
	{
		return nullptr;
	}

	UESaveGameData* Data = NewObject<UESaveGameData>();
	FESaveBoundedReader Reader(Bytes, SealSize);
	FPayload Payload;
	if (!Payload.ReadHeader(Reader, Found, Data->Info))
	{
		return nullptr;
	}

	const uint8* Packed = Bytes.GetData() + Reader.Tell();
	TArray<uint8> Plain;
	if (Payload.bCompressed)
	{
		Plain.SetNumUninitialized(Payload.PlainSize);
		if (!FCompression::UncompressMemory(NAME_Zlib, Plain.GetData(), Plain.Num(), Packed, Payload.PackedSize))
		{
			return nullptr;
		}
	}
	else
	{
		Plain.Append(Packed, Payload.PlainSize);
	}
	FESaveBoundedReader PlainReader(Plain);
	Serialize(PlainReader, *Data);
	Apply(Found, Data->Info);
	return PlainReader.IsError() || PlainReader.Tell() != Plain.Num() ? nullptr : Data;
}

bool ESaveFile::UnpackInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo)
{
	using namespace ESaveFilePrivate;

	OutInfo = FESaveSlotInfo();
	FESaveSeal Found;
	if (!Check(Bytes, Found) || Found.bDeleted || (Found.Format == ESaveFormat::List && !Found.Revision.IsValid()))
	{
		return false;
	}
	if (CanRead(Found.Format))
	{
		FESaveBoundedReader Reader(Bytes, SealSize);
		FPayload Payload;
		if (!Payload.ReadHeader(Reader, Found, OutInfo))
		{
			OutInfo = FESaveSlotInfo();
			return false;
		}
	}
	Apply(Found, OutInfo);
	return true;
}

void ESaveFile::Seal(TArray<uint8>& Bytes, const FESaveSeal& NewSeal)
{
	using namespace ESaveFilePrivate;

	FESaveSeal Existing;
	if (Check(Bytes, Existing))
	{
		Bytes.SetNum(Bytes.Num() - SealSize);
	}

	FFields Fields;
	Fields.Format = NewSeal.Format;
	Fields.Flags = NewSeal.bDeleted ? FlagDeleted : 0;
	Fields.DataSize = Bytes.Num();
	Fields.DataChecksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
	Fields.Sequence = NewSeal.Sequence;
	Fields.Revision = NewSeal.Revision;
	Fields.TimeTicks = NewSeal.TimeUtc.GetTicks();

	TArray<uint8> SealBytes;
	FMemoryWriter Writer(SealBytes);
	Fields.Serialize(Writer);
	uint32 SealChecksum = FCrc::MemCrc32(SealBytes.GetData(), SealBytes.Num());
	uint32 End = EndMark;
	Writer << SealChecksum << End;
	check(SealBytes.Num() == SealSize);
	Bytes.Append(SealBytes);
}

bool ESaveFile::Check(const TArray<uint8>& Bytes, FESaveSeal& OutSeal)
{
	using namespace ESaveFilePrivate;

	OutSeal = FESaveSeal();
	const int32 DataSize = Bytes.Num() - SealSize;
	if (DataSize < 0)
	{
		return false;
	}

	FMemoryReader Reader(Bytes);
	Reader.Seek(DataSize);
	FFields Fields;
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
			|| DataSize != static_cast<int32>(sizeof(FileMark)) || !IsOurs(Bytes)))
		|| Fields.DataChecksum != FCrc::MemCrc32(Bytes.GetData(), DataSize))
	{
		return false;
	}

	OutSeal.Format = Fields.Format;
	OutSeal.Sequence = Fields.Sequence;
	OutSeal.Revision = Fields.Revision;
	OutSeal.TimeUtc = FDateTime(Fields.TimeTicks);
	OutSeal.bDeleted = (Fields.Flags & FlagDeleted) != 0;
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
	SaveSystem->SaveGameAsync(/*bAttemptToUseUI*/ false, *FileName, FPlatformMisc::GetPlatformUserForUserIndex(UserIndex), Bytes,
		[Entry, OnDone = MoveTemp(OnDone)](const FString&, FPlatformUserId, bool bWritten)
		{
			Entry->bOver = true;
			OnDone(bWritten);
		});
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
			// Verify the bytes as well. Some platforms implement saves outside the generic pipe.
			Entry->bOver = UGameplayStatics::DoesSaveGameExist(Entry->FileName, UserIndex)
				&& UGameplayStatics::LoadDataFromSlot(Bytes, Entry->FileName, UserIndex) && Bytes == *Entry->Bytes;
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

void ESaveFile::Read(const FString& FileName, TFunction<void(const TArray<uint8>& Bytes)> OnDone)
{
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	if (!SaveSystem)
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone)]() { OnDone(TArray<uint8>()); });
		return;
	}
	SaveSystem->LoadGameAsync(/*bAttemptToUseUI*/ false, *FileName, FPlatformMisc::GetPlatformUserForUserIndex(UESaveSettings::Get()->UserIndex),
		[OnDone = MoveTemp(OnDone)](const FString&, FPlatformUserId, bool bRead, const TArray<uint8>& Bytes)
		{
			OnDone(bRead ? Bytes : TArray<uint8>());
		});
}
