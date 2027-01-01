// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSaveEnvelope.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_PLATFORM_SAVES

#include "Hash/Blake3.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLSaveEnvelopeTest, "UnrealExtendedSQL.Portable.SaveEnvelope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ServerContext |
	EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLSaveEnvelopeTest::RunTest(const FString&)
{
	using namespace ESQL::PlatformSave;
	const FString Key = TEXT("slot_A");
	constexpr int32 Limit = 1024;
	FEnvelope Save;
	Save.Sequence = 1;
	Save.Generation = FGuid::NewGuid();
	Save.WorldId = FGuid::NewGuid().ToString();
	Save.Epoch = 1;
	Save.Revision = 0x0102030405060708LL;
	Save.Version = 3;
	Save.CatalogHash = TEXT("00112233445566778899AABBCCDDEEFF");
	// These payloads are opaque to the envelope. The world loader checks SQLite separately.
	Save.Database = {0, 1, 255, 2};
	Save.Paired = {3, 0, 4};
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Encode paired generation"), Encode(Key, Save, Limit, Bytes).IsSuccess())) return false;
	if (!TestEqual(TEXT("Fixed overhead and exact payload sizes"), Bytes.Num(), 116 + Key.Len() + 64 + 7)) return false;
	TestTrue(TEXT("Portable header and little-endian revision"),
		FMemory::Memcmp(Bytes.GetData(), "ESQP", 4) == 0 && Bytes[4] == 1 && Bytes[60] == 8 && Bytes[67] == 1);
	FEnvelope Read;
	if (!TestTrue(TEXT("Read at exact limit"), Decode(Key, Bytes, Bytes.Num(), Read).IsSuccess())) return false;
	TestTrue(TEXT("Metadata and payloads round trip"),
		Read.Generation == Save.Generation && Read.Sequence == Save.Sequence && !Read.Parent.IsValid() &&
		Read.WorldId.Equals(Save.WorldId) && Read.CatalogHash.Equals(Save.CatalogHash) && !Read.bDeleted &&
		Read.Epoch == Save.Epoch && Read.Version == Save.Version && Read.Revision == Save.Revision &&
		Read.Database == Save.Database && Read.Paired == Save.Paired);
	FEnvelope Metadata;
	TestTrue(TEXT("Inspect paired metadata without copying the payloads"), Decode(Key, Bytes, Limit, Metadata, true).IsSuccess() &&
		Metadata.Generation == Save.Generation && Metadata.HasPair() && Metadata.Database.IsEmpty() && Metadata.Paired.IsEmpty());
	TestTrue(TEXT("Slot match is case sensitive"), Decode(TEXT("slot_a"), Bytes, Limit, Read).Status == EESQLStatus::AccessDenied);
	TestTrue(TEXT("Read limit"), Decode(Key, Bytes, Bytes.Num() - 1, Read).Status == EESQLStatus::TooLarge);
	TestTrue(TEXT("Write limit"), Encode(Key, Save, Bytes.Num() - 1, Bytes).Status == EESQLStatus::TooLarge);
	TArray<uint8> Bad = Bytes;
	Bad[4] = 2;
	TestTrue(TEXT("Preserve future data before interpreting its checksum"), Decode(Key, Bad, Limit, Read).Status == EESQLStatus::TooNew);
	for (int32 I = 0; I < Bytes.Num(); ++I)
	{
		Bad = Bytes;
		Bad[I] ^= 1;
		if (!TestFalse(TEXT("Reject changes to any byte"), Decode(Key, Bad, Limit, Read).IsSuccess())) return false;
		Bad.SetNum(I);
		if (!TestFalse(TEXT("Reject truncation at any byte"), Decode(Key, Bad, Limit, Read).IsSuccess())) return false;
	}
	// Valid checksum, deliberately impossible database length. Do not allocate from it.
	Bad = Bytes;
	FMemory::Memset(Bad.GetData() + 76, 255, 4);
	constexpr int32 DigestBytes = sizeof(FBlake3Hash::ByteArray);
	const auto Hash = FBlake3::HashBuffer(Bad.GetData(), Bad.Num() - DigestBytes);
	FMemory::Memcpy(Bad.GetData() + Bad.Num() - DigestBytes, Hash.GetBytes(), DigestBytes);
	TestTrue(TEXT("Untrusted lengths cannot wrap"), Decode(Key, Bad, Limit, Read).Status == EESQLStatus::Damaged);
	TestTrue(TEXT("Refused reads do not publish partial output"), !Read.bDeleted &&
		Read.Generation == Save.Generation && Read.Database == Save.Database && Read.Paired == Save.Paired);

	FEnvelope Deleted;
	Deleted.bDeleted = true;
	Deleted.Sequence = 2;
	Deleted.Generation = FGuid::NewGuid();
	TestFalse(TEXT("Later generations require a parent"), Encode(Key, Deleted, Limit, Bytes).IsSuccess());
	Deleted.Parent = Deleted.Generation;
	TestFalse(TEXT("Cannot parent itself"), Encode(Key, Deleted, Limit, Bytes).IsSuccess());
	Deleted.Parent = Save.Generation;
	Deleted.Paired = Save.Paired;
	TestFalse(TEXT("Tombstones cannot include gameplay data"), Encode(Key, Deleted, Limit, Bytes).IsSuccess());
	Deleted.Paired.Reset();
	TestTrue(TEXT("Tombstone retains lineage only"), Encode(Key, Deleted, Limit, Bytes).IsSuccess() &&
		Decode(Key, Bytes, Limit, Read).IsSuccess() && Read.bDeleted && Read.Sequence == 2 &&
		Read.Parent == Save.Generation && Read.Generation == Deleted.Generation &&
		Read.Database.IsEmpty() && Read.Paired.IsEmpty() && Read.WorldId.IsEmpty());
	return !HasAnyErrors();
}

#endif
