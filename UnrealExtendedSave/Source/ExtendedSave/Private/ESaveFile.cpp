// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveFile.h"

#include "ESaveGameData.h"
#include "ESaveInternal.h"
#include "ESaveSettings.h"
#include "HAL/PlatformMisc.h"
#include "Misc/Crc.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace ESaveFilePrivate
{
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
	SaveSystem->SaveGameAsync(/*bAttemptToUseUI*/ false, *FileName, FPlatformMisc::GetPlatformUserForUserIndex(UESaveSettings::Get()->UserIndex), Bytes,
		[OnDone = MoveTemp(OnDone)](const FString&, FPlatformUserId, bool bWritten)
		{
			OnDone(bWritten);
		});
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
