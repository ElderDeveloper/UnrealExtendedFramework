// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSaveEnvelope.h"

#if ESQL_WITH_PLATFORM_SAVES

#include "Hash/Blake3.h"

namespace ESQL::PlatformSave::Envelope
{
	// Little-endian integers, ASCII identifiers, uncompressed payloads and a
	// BLAKE3 checksum over the entire preceding record. The provider owns trust.
	constexpr uint32 Magic = 0x50515345; // ESQP
	constexpr uint32 FormatVersion = 1;
	constexpr uint32 Deleted = 1;
	constexpr uint32 HasCatalog = 2;
	constexpr int32 HeaderBytes = 7 * 4 + 3 * 8 + 2 * 16;
	constexpr int32 DigestBytes = sizeof(FBlake3Hash::ByteArray);
	constexpr int32 MaxDatabase = 1024 * 1024 * 1024;
	constexpr int32 MaxPaired = 64 * 1024 * 1024;

	static bool ValidKey(const FString& Key)
	{
		if (Key.IsEmpty() || Key.Len() > 256) return false;
		for (const TCHAR C : Key)
			if (C < 33 || C > 126) return false;
		return true;
	}

	static bool HexId(const FString& Id)
	{
		if (Id.Len() != 32) return false;
		for (const TCHAR C : Id)
			if (!(C >= '0' && C <= '9') && !(C >= 'a' && C <= 'f') && !(C >= 'A' && C <= 'F')) return false;
		return true;
	}

	static bool Valid(const FEnvelope& Save, int32 DatabaseBytes, int32 PairedBytes)
	{
		if (Save.Sequence <= 0 || !Save.Generation.IsValid() || Save.Generation == Save.Parent ||
			Save.Parent.IsValid() != (Save.Sequence > 1)) return false;
		if (Save.bDeleted)
			return !DatabaseBytes && !PairedBytes && Save.WorldId.IsEmpty() && Save.CatalogHash.IsEmpty() &&
				!Save.Epoch && !Save.Revision && !Save.Version;
		FGuid World;
		return DatabaseBytes > 0 && Save.Epoch > 0 && Save.Revision >= 0 && Save.Version > 0 &&
			HexId(Save.WorldId) && FGuid::ParseExact(Save.WorldId, EGuidFormats::Digits, World) && World.IsValid() &&
			(Save.CatalogHash.IsEmpty() || HexId(Save.CatalogHash));
	}

	static FESQLResult Damaged()
	{
		return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Invalid SQL save data or checksum."));
	}

	static FESQLResult TooLarge()
	{
		return FESQLResult::Error(EESQLStatus::TooLarge, TEXT("SQL save exceeds its byte limit."));
	}
}

FESQLResult ESQL::PlatformSave::Encode(const FString& Key, const FEnvelope& Save, int32 MaxBytes, TArray<uint8>& Out)
{
	using namespace Envelope;
	if (!ValidKey(Key) || MaxBytes <= 0 || !Valid(Save, Save.Database.Num(), Save.Paired.Num()))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid SQL save identity or payload."));
	const int64 Size = int64(HeaderBytes) + Key.Len() + Save.WorldId.Len() + Save.CatalogHash.Len() +
		Save.Database.Num() + Save.Paired.Num() + DigestBytes;
	if (Size > MaxBytes || Save.Database.Num() > MaxDatabase || Save.Paired.Num() > MaxPaired) return TooLarge();

	TArray<uint8> Data;
	Data.Reserve(static_cast<int32>(Size));
	const auto Put = [&Data](uint64 Value, int32 Count = 4)
	{
		for (int32 I = 0; I < Count; ++I) Data.Add(static_cast<uint8>(Value >> (8 * I)));
	};
	const auto PutGuid = [&Put](const FGuid& Id) { Put(Id.A); Put(Id.B); Put(Id.C); Put(Id.D); };
	Put(Magic);
	Put(FormatVersion);
	Put((Save.bDeleted ? Deleted : 0) | (Save.CatalogHash.IsEmpty() ? 0 : HasCatalog));
	Put(Save.Sequence, 8);
	PutGuid(Save.Generation);
	check(Data.Num() == GenerationPrefixBytes);
	PutGuid(Save.Parent);
	Put(Save.Epoch, 8);
	Put(Save.Revision, 8);
	Put(Save.Version);
	Put(Key.Len());
	Put(Save.Database.Num());
	Put(Save.Paired.Num());
	check(Data.Num() == HeaderBytes);
	for (const TCHAR C : Key) Data.Add(static_cast<uint8>(C));
	for (const TCHAR C : Save.WorldId) Data.Add(static_cast<uint8>(C));
	for (const TCHAR C : Save.CatalogHash) Data.Add(static_cast<uint8>(C));
	Data.Append(Save.Database);
	Data.Append(Save.Paired);
	const auto Hash = FBlake3::HashBuffer(Data.GetData(), Data.Num());
	Data.Append(Hash.GetBytes(), DigestBytes);
	Out = MoveTemp(Data);
	return {};
}

FESQLResult ESQL::PlatformSave::Decode(const FString& Key, const TArray<uint8>& Bytes, int32 MaxBytes, FEnvelope& Out,
	bool bMetadataOnly)
{
	using namespace Envelope;
	if (!ValidKey(Key) || MaxBytes <= 0)
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid SQL save key or byte limit."));
	if (Bytes.Num() > MaxBytes) return TooLarge();
	if (Bytes.Num() < 8) return Damaged();
	const uint8* Cursor = Bytes.GetData();
	const auto Get = [&Cursor](int32 Count = 4)
	{
		uint64 Value = 0;
		for (int32 I = 0; I < Count; ++I) Value |= uint64(*Cursor++) << (8 * I);
		return Value;
	};
	if (Get() != Magic) return Damaged();
	const uint64 Format = Get();
	if (Format > FormatVersion)
		return FESQLResult::Error(EESQLStatus::TooNew, TEXT("SQL save requires a newer reader."));
	if (Format != FormatVersion || Bytes.Num() < HeaderBytes + DigestBytes) return Damaged();
	const int32 BodyBytes = Bytes.Num() - DigestBytes;
	const auto Hash = FBlake3::HashBuffer(Bytes.GetData(), BodyBytes);
	if (FMemory::Memcmp(Hash.GetBytes(), Bytes.GetData() + BodyBytes, DigestBytes)) return Damaged();

	const auto GetGuid = [&Get](FGuid& Id)
	{
		Id.A = static_cast<uint32>(Get());
		Id.B = static_cast<uint32>(Get());
		Id.C = static_cast<uint32>(Get());
		Id.D = static_cast<uint32>(Get());
	};
	FEnvelope Save;
	const uint64 Flags = Get();
	if (Flags > (Deleted | HasCatalog)) return Damaged();
	Save.bDeleted = (Flags & Deleted) != 0;
	Save.Sequence = static_cast<int64>(Get(8));
	GetGuid(Save.Generation);
	GetGuid(Save.Parent);
	Save.Epoch = static_cast<int64>(Get(8));
	Save.Revision = static_cast<int64>(Get(8));
	Save.Version = static_cast<int32>(Get());
	const uint64 KeyBytes = Get();
	const uint64 DatabaseBytes = Get();
	const uint64 PairedBytes = Get();
	check(Cursor == Bytes.GetData() + HeaderBytes);

	// Prove the complete layout in wide arithmetic before any variable-size read or allocation.
	const uint64 WorldBytes = Save.bDeleted ? 0 : 32;
	const uint64 CatalogBytes = (Flags & HasCatalog) ? 32 : 0;
	if (KeyBytes + WorldBytes + CatalogBytes + DatabaseBytes + PairedBytes != uint64(BodyBytes - HeaderBytes))
		return Damaged();
	if (DatabaseBytes > MaxDatabase || PairedBytes > MaxPaired) return TooLarge();
	bool bMatches = KeyBytes == uint64(Key.Len());
	if (bMatches)
	{
		for (const TCHAR C : Key)
			if (*Cursor++ != C) { bMatches = false; break; }
	}
	if (!bMatches)
		return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("SQL save belongs to a different user, profile or slot."));
	for (uint64 I = 0; I < WorldBytes; ++I) Save.WorldId.AppendChar(*Cursor++);
	for (uint64 I = 0; I < CatalogBytes; ++I) Save.CatalogHash.AppendChar(*Cursor++);
	const int32 SqlSize = static_cast<int32>(DatabaseBytes);
	const int32 PairSize = static_cast<int32>(PairedBytes);
	if (!Valid(Save, SqlSize, PairSize)) return Damaged();
	if (bMetadataOnly) Save.bPairedOmitted = PairSize != 0;
	else
	{
		Save.Database.Append(Cursor, SqlSize);
		Save.Paired.Append(Cursor + SqlSize, PairSize);
	}
	Out = MoveTemp(Save);
	return {};
}

#endif
