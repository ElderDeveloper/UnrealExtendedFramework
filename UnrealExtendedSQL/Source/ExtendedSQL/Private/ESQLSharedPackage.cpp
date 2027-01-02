// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSharedPackage.h"

#include "ESQLConnection.h"
#include "ESQLFileLayer.h"
#include "HAL/FileManager.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ESQL::Shared
{
	namespace
	{
		// "ESQZ", format, size of the envelope, then one zlib stream. Integers are little-endian.
		constexpr uint32 Magic = 0x5a515345;
		constexpr uint32 FormatVersion = 1;
		constexpr int32 HeaderBytes = 12;

		FString EnvelopeKey(const FString& ProfileId)
		{
			// The storage decides which shared world a copy belongs to. The key only keeps other kinds of saves out.
			return TEXT("shared|") + ProfileId;
		}

		void PutNumber(TArray<uint8>& Out, uint32 Value)
		{
			for (int32 I = 0; I < 4; ++I) Out.Add(static_cast<uint8>(Value >> (8 * I)));
		}

		uint32 GetNumber(const TArray<uint8>& Bytes, int32 At)
		{
			uint32 Value = 0;
			for (int32 I = 0; I < 4; ++I) Value |= uint32(Bytes[At + I]) << (8 * I);
			return Value;
		}
	}

	FESQLResult Pack(const FString& ProfileId, const PlatformSave::FEnvelope& Save, int32 MaxBytes, TArray<uint8>& Out)
	{
		TArray<uint8> Plain;
		const auto Result = PlatformSave::Encode(EnvelopeKey(ProfileId), Save, MaxBytes, Plain);
		if (!Result.IsSuccess()) return Result;
		TArray<uint8> Small;
		Small.Reserve(HeaderBytes + Plain.Num());
		PutNumber(Small, Magic);
		PutNumber(Small, FormatVersion);
		PutNumber(Small, Plain.Num());
		int32 Size = FCompression::CompressMemoryBound(NAME_Zlib, Plain.Num());
		Small.AddUninitialized(Size);
		const bool bCompressed = FCompression::CompressMemory(NAME_Zlib, Small.GetData() + HeaderBytes, Size, Plain.GetData(), Plain.Num());
		if (bCompressed && HeaderBytes + Size < Plain.Num())
		{
			Small.SetNum(HeaderBytes + Size);
			Out = MoveTemp(Small);
		}
		else Out = MoveTemp(Plain);
		return {};
	}

	FESQLResult Unpack(const FString& ProfileId, const TArray<uint8>& Bytes, int32 MaxBytes, PlatformSave::FEnvelope& Out)
	{
		if (Bytes.Num() < HeaderBytes || GetNumber(Bytes, 0) != Magic)
			return PlatformSave::Decode(EnvelopeKey(ProfileId), Bytes, MaxBytes, Out);
		if (GetNumber(Bytes, 4) > FormatVersion)
			return FESQLResult::Error(EESQLStatus::TooNew, TEXT("This copy of the shared world needs a newer game."));
		const uint32 Size = GetNumber(Bytes, 8);
		if (GetNumber(Bytes, 4) != FormatVersion || !Size)
			return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Invalid copy of the shared world."));
		if (Size > uint32(MaxBytes))
			return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("This copy of the shared world exceeds the size limit."));
		TArray<uint8> Plain;
		Plain.SetNumUninitialized(static_cast<int32>(Size));
		if (!FCompression::UncompressMemory(NAME_Zlib, Plain.GetData(), Plain.Num(), Bytes.GetData() + HeaderBytes, Bytes.Num() - HeaderBytes))
			return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Cannot unpack this copy of the shared world."));
		return PlatformSave::Decode(EnvelopeKey(ProfileId), Plain, MaxBytes, Out);
	}

	static FESQLResult ReadBytes(const FString& Path, int32 MaxBytes, TArray<uint8>& Out)
	{
		const int64 Size = IFileManager::Get().FileSize(*Path);
		if (Size < 0) return FESQLResult::Error(EESQLStatus::NotFound, TEXT("Missing world file."));
		if (Size > MaxBytes) return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("The world file exceeds the size limit."));
		if (!FFileHelper::LoadFileToArray(Out, *Path, FILEREAD_Silent))
			return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot read the world file."));
		return {};
	}

	FESQLResult ReadWorldFile(const FString& Path, int32 MaxBytes, TArray<uint8>& Out, FESQLUpgradeReport& Meta, bool* bFinished)
	{
		if (Path.IsEmpty() || FPaths::IsRelative(Path) || Path.Len() != FCString::Strlen(*Path))
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Expected an absolute path to a world file."));
		if (!FileLayer::IsNativeReady())
			return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("World files require native file storage."));
		auto Result = ReadBytes(Path, MaxBytes, Out);
		if (Result.Status == EESQLStatus::NotFound || Result.Status == EESQLStatus::TooLarge) return Result;
		const bool bCopy = Result.IsSuccess() && Out.Num() >= 100 && Out[18] == 1 && Out[19] == 1 && !FileLayer::NeedsRecovery(Path);
		if (bFinished) *bFinished = bCopy;
		if (!bCopy)
		{
			// A session leaves its file in WAL mode. Open it like a session would. That needs the file for itself, finishes what a
			// crash has interrupted and leaves an empty log, so the file alone is complete.
			FESQLProfile Profile;
			Profile.Id = TEXT("shared_source");
			Profile.Path = Path;
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			FConnection Source;
			Result = Source.Open(Profile);
			const auto Closed = Source.Close();
			if (Result.IsSuccess()) Result = Closed;
			if (Result.IsSuccess()) Result = ReadBytes(Path, MaxBytes, Out);
			if (!Result.IsSuccess()) return Result;
			// SQLite only loads an image from memory when its header names the other journal mode.
			if (Out.Num() >= 100) Out[18] = Out[19] = 1;
		}
		FConnection Reader;
		Result = Reader.OpenMemoryImage(Out, MaxBytes, FESQLLimits().MaxValueBytes);
		if (Result.IsSuccess()) Result = FESQLWorld::ReadMeta(Reader.Get(), Meta);
		Reader.Close();
		return Result;
	}
}
