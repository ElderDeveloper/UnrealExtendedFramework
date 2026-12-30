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
		TSharedRef<TArray<uint8>> Bytes;
		bool bOver = false;
	};
	/** Only the game thread uses it. */
	TArray<TWeakPtr<FWriting>> Writing;

	/** How long WaitForWrites waits. Only a write that failed takes this long. */
	constexpr double MaxWaitSeconds = 3.0;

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

	// A slot in format 2. Whoever adds something here raises the format, and reads the older one without it.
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

	void Serialize(FArchive& Ar, FESaveSlotInfo& Info)
	{
		Ar << Info.bSealed << Info.SlotName << Info.DisplayName;
		Serialize(Ar, Info.SaveTimeUtc);
		Ar << Info.PlayTimeSeconds << Info.LevelName << Info.SchemaVersion << Info.FileFormat << Info.BuildVersion;
		Ar << Info.SaveSequence << Info.Revision << Info.Thumbnail << Info.Extra;
	}

	void Serialize(FArchive& Ar, FESaveBuild& Build)
	{
		Ar << Build.Versions;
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
			if (Count < 0 || Count > Ar.TotalSize() - Ar.Tell())
			{
				Ar.SetError();
				return;
			}
			List.SetNum(Count);
		}
		for (T& Item : List)
		{
			Serialize(Ar, Item);
		}
	}

	void Serialize(FArchive& Ar, FESaveRecord& Record)
	{
		Ar << Record.Id << Record.World;
		Serialize(Ar, Record.ActorClass);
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
		Ar << Data.Values;
		int32 Count = Data.Records.Num();
		Ar << Count;
		if (Ar.IsLoading())
		{
			for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
			{
				FESaveRecord Record;
				Serialize(Ar, Record);
				const FName Id = Record.Id;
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
	FString Compression = bPacked ? TEXT("Zlib") : TEXT("");
	int32 PlainSize = Plain.Num();
	Serialize(Writer, Data.Info);
	Writer << Compression << PlainSize << (bPacked ? Packed : Plain);
	return Bytes;
}

UESaveGameData* ESaveFile::Unpack(const TArray<uint8>& Bytes)
{
	using namespace ESaveFilePrivate;

	UESaveGameData* Data = NewObject<UESaveGameData>();
	FMemoryReader Reader(Bytes, /*bIsPersistent*/ true);
	FString Compression;
	int32 PlainSize = 0;
	TArray<uint8> Packed;
	Serialize(Reader, Data->Info);
	Reader << Compression << PlainSize << Packed;
	if (Reader.IsError() || PlainSize < 0)
	{
		return nullptr;
	}

	TArray<uint8> Plain;
	if (Compression.IsEmpty())
	{
		Plain = MoveTemp(Packed);
	}
	else
	{
		const FName Format(*Compression);
		Plain.SetNumUninitialized(PlainSize);
		if (!FCompression::IsFormatValid(Format) || !FCompression::UncompressMemory(Format, Plain.GetData(), Plain.Num(), Packed.GetData(), Packed.Num()))
		{
			return nullptr;
		}
	}
	FMemoryReader PlainReader(Plain, /*bIsPersistent*/ true);
	Serialize(PlainReader, *Data);
	return PlainReader.IsError() ? nullptr : Data;
}

bool ESaveFile::UnpackInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo)
{
	FMemoryReader Reader(Bytes, /*bIsPersistent*/ true);
	ESaveFilePrivate::Serialize(Reader, OutInfo);
	return !Reader.IsError();
}

void ESaveFile::Seal(TArray<uint8>& Bytes, const FESaveSeal& NewSeal)
{
	using namespace ESaveFilePrivate;

	FESaveSeal Existing;
	if (Check(Bytes, Existing) == EState::Intact)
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

ESaveFile::EState ESaveFile::Check(const TArray<uint8>& Bytes, FESaveSeal& OutSeal)
{
	using namespace ESaveFilePrivate;

	OutSeal = FESaveSeal();
	const int32 DataSize = Bytes.Num() - SealSize;
	if (DataSize < 0)
	{
		return EState::Unsealed;
	}

	FMemoryReader Reader(Bytes);
	Reader.Seek(DataSize);
	FFields Fields;
	Fields.Serialize(Reader);
	uint32 SealChecksum = 0;
	uint32 End = 0;
	Reader << SealChecksum << End;
	if (Fields.Start != StartMark || End != EndMark)
	{
		return EState::Unsealed;
	}

	if (SealChecksum != FCrc::MemCrc32(Bytes.GetData() + DataSize, ChecksummedSize)
		|| Fields.DataSize != DataSize
		|| Fields.DataChecksum != FCrc::MemCrc32(Bytes.GetData(), DataSize))
	{
		return EState::Damaged;
	}

	OutSeal.Format = Fields.Format;
	OutSeal.Sequence = Fields.Sequence;
	OutSeal.Revision = Fields.Revision;
	OutSeal.TimeUtc = FDateTime(Fields.TimeTicks);
	OutSeal.bDeleted = (Fields.Flags & FlagDeleted) != 0;
	return EState::Intact;
}

FGuid ESaveFile::MakeRevision(const TArray<uint8>& Bytes)
{
	const uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
	return FGuid(0x45536176, Bytes.Num(), Checksum, FCrc::MemCrc32(Bytes.GetData(), Bytes.Num(), Checksum));
}

TArray<uint8> ESaveFile::MakeDeletedMark(const FGuid& Revision)
{
	// Starts like a save of a class that does not exist: a build without seals then reads it as an
	// unknown save, instead of taking its first bytes for the length of a string.
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FString MissingClass = TEXT("/Script/ExtendedSave.DeletedSlot");
	Writer << MissingClass;

	FESaveSeal Deleted;  // of the first format: there is no data in it that a build could not read
	Deleted.Revision = Revision;
	Deleted.TimeUtc = FDateTime::UtcNow();
	Deleted.bDeleted = true;
	Seal(Bytes, Deleted);
	return Bytes;
}

bool ESaveFile::Holds(const TArray<uint8>& Bytes, const UClass* Class)
{
	// The engine's header names the class within the first few kilobytes, one byte per character.
	const FString Name = Class->GetPathName();
	const int32 Last = FMath::Min(Bytes.Num(), 32 * 1024) - Name.Len();
	for (int32 Start = 0; Start <= Last; ++Start)
	{
		int32 Matching = 0;
		while (Matching < Name.Len() && FChar::ToLower(static_cast<TCHAR>(Bytes[Start + Matching])) == FChar::ToLower(Name[Matching]))
		{
			++Matching;
		}
		if (Matching == Name.Len())
		{
			return true;
		}
	}
	return false;
}

bool ESaveFile::IsExtendedSave(const TArray<uint8>& Bytes)
{
	FESaveSeal Ignored;
	return Check(Bytes, Ignored) != EState::Unsealed || Holds(Bytes, UESaveGameData::StaticClass());
}

void ESaveFile::Write(const FString& FileName, const TSharedRef<TArray<uint8>>& Bytes, TFunction<void(bool bWritten)> OnDone)
{
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	if (!SaveSystem)
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone)]() { OnDone(false); });
		return;
	}
	const TSharedRef<ESaveFilePrivate::FWriting> Entry = MakeShared<ESaveFilePrivate::FWriting>(ESaveFilePrivate::FWriting{ FileName, Bytes });
	ESaveFilePrivate::Writing.RemoveAll([](const TWeakPtr<ESaveFilePrivate::FWriting>& Candidate) { return !Candidate.IsValid(); });
	ESaveFilePrivate::Writing.Add(Entry);
	SaveSystem->SaveGameAsync(/*bAttemptToUseUI*/ false, *FileName, FPlatformMisc::GetPlatformUserForUserIndex(UESaveSettings::Get()->UserIndex), Bytes,
		[Entry, OnDone = MoveTemp(OnDone)](const FString&, FPlatformUserId, bool bWritten)
		{
			Entry->bOver = true;
			OnDone(bWritten);
		});
}

void ESaveFile::WaitForWrites()
{
	using namespace ESaveFilePrivate;

	const double GiveUp = FPlatformTime::Seconds() + MaxWaitSeconds;
	for (const TWeakPtr<FWriting>& Weak : Writing)
	{
		const TSharedPtr<FWriting> Entry = Weak.Pin();
		TArray<uint8> Bytes;
		while (Entry && !Entry->bOver)
		{
			// The platform's answer needs the game thread, which is here. The file shows it as well.
			Entry->bOver = UGameplayStatics::LoadDataFromSlot(Bytes, Entry->FileName, UESaveSettings::Get()->UserIndex) && Bytes == *Entry->Bytes;
			if (!Entry->bOver && FPlatformTime::Seconds() > GiveUp)
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("%s is not written after %.0f seconds; the game goes on without it."), *Entry->FileName, MaxWaitSeconds);
				break;
			}
			if (!Entry->bOver)
			{
				FPlatformProcess::Sleep(0.005f);
			}
		}
	}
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

void ESaveFile::Delete(const FString& FileName)
{
	if (ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem())
	{
		SaveSystem->DeleteGameAsync(/*bAttemptToUseUI*/ false, *FileName, FPlatformMisc::GetPlatformUserForUserIndex(UESaveSettings::Get()->UserIndex),
			[](const FString&, FPlatformUserId, bool) {});
	}
}
