// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStream.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Misc/AutomationTest.h"
#include "Misc/Crc.h"
#include "Serialization/VarInt.h"
#include <limits>

namespace ESQL::StreamTests
{
	static FESQLProjectedRow Pilot(const TCHAR* Id, int64 Balance, int32 BlobBytes = 0)
	{
		FESQLProjectedRow Row;
		Row.Table = TEXT("pilot");
		Row.Key.Parts = {FESQLValue::Text(Id), FESQLValue::Integer(9007199254740993LL)};
		Row.Values = Row.Key.Parts;
		Row.Values.Add(FESQLValue::Integer(Balance));
		Row.Values.Add(FESQLValue::Text(TEXT("private_token")));
		TArray<uint8> Blob;
		Blob.Init(0x7b, BlobBytes);
		Row.Values.Add(FESQLValue::Blob(MoveTemp(Blob)));
		Row.Values.Add(FESQLValue::Real(2.5));
		Row.Values.Add(FESQLValue::Null());
		Row.Shown = 127;
		return Row;
	}

	static bool Contains(const TArray<uint8>& Bytes, const ANSICHAR* Marker)
	{
		const int32 Len = FCStringAnsi::Strlen(Marker);
		for (int32 I = 0; I + Len <= Bytes.Num(); ++I)
			if (!FMemory::Memcmp(Bytes.GetData() + I, Marker, Len)) return true;
		return false;
	}

	static FESQLProjectedRow Stock(int64 Zone, int64 Slot, int64 Amount)
	{
		FESQLProjectedRow Row;
		Row.Table = TEXT("stock");
		Row.Key.Parts = {FESQLValue::Integer(Zone), FESQLValue::Integer(Slot)};
		Row.Values = Row.Key.Parts;
		Row.Values.Add(FESQLValue::Integer(Amount));
		Row.Shown = 7;
		return Row;
	}

	struct FPeer
	{
		FESQLStreamServer Server;
		FESQLStreamClient Client;
		TArray<uint8> Receipt, Confirmation, Capture;
		int32 Calls = 0;

		bool Read(const TArray<uint8>& Packet, bool bCommit = true)
		{
			Capture.Append(Packet);
			return Client.Receive(Packet, [&](const FESQLProjection&) { ++Calls; return bCommit; }, Receipt, Confirmation);
		}

		bool Reply()
		{
			return !Receipt.IsEmpty() && Server.Acknowledge(Receipt) &&
				(Confirmation.IsEmpty() || Server.Acknowledge(Confirmation));
		}

		bool Drain(int32* Bytes = nullptr)
		{
			TArray<uint8> Chunk;
			for (int32 I = 0; I < 4096 && Server.Pop(Chunk); ++I)
			{
				if (Chunk.Num() > 2048 || !Read(Chunk) || !Reply()) return false;
				if (Bytes) *Bytes += Chunk.Num() + Receipt.Num() + Confirmation.Num();
			}
			return Server.Idle() && !Client.Stale() && Server.Confirmed() == Client.Applied();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkStreamTest, "UnrealExtendedSQL.Network.Stream",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkStreamTest::RunTest(const FString&)
{
	using namespace ESQL::StreamTests;
	FPeer Peer;
	auto& Server = Peer.Server;
	auto& Client = Peer.Client;
	FESQLProjection Cut{Pilot(TEXT("Ada"), 100, 96000), Pilot(TEXT("ada"), 70)};
	if (!TestTrue(TEXT("Admit baseline"), Server.Begin(TEXT("world"), Cut))) return false;
	TArray<TArray<uint8>> Sent;
	TArray<uint8> Packet;
	while (Server.Pop(Packet))
	{
		if (Packet.Num() > 2048 || Sent.Num() >= 32) return false;
		Sent.Add(Packet);
	}
	if (!TestTrue(TEXT("Join window reaches its byte and packet caps"),
		Sent.Num() == 32 && Server.UnansweredCount() == 32 && Server.UnansweredBytes() == 65536)) return false;
	for (const auto& Chunk : Sent)
	{
		if (!Peer.Read(Chunk) || !Peer.Confirmation.IsEmpty() || !Peer.Reply()) return false;
	}
	TestTrue(TEXT("Partial baseline changes no data"), Peer.Calls == 0 && Client.Rows().IsEmpty() && Client.Stale());
	TestTrue(TEXT("Fragment receipts release only capacity"), Server.Confirmed() == 0 && Server.UnansweredCount() == 0);
	TArray<uint8> BadAck = Peer.Receipt;
	BadAck.Last() = 0x7f;
	TestFalse(TEXT("Reject a future receipt"), Server.Acknowledge(BadAck));
	TestFalse(TEXT("Reject missing ack fields"), Server.Acknowledge({0}));
	if (!TestTrue(TEXT("Reassemble complete baseline"), Peer.Drain() && Peer.Calls == 1 && Client.Rows().Num() == 2))
		return false;
	TestTrue(TEXT("Typed composite keys and values"), Client.Rows()[0].Values == Cut[0].Values &&
		Client.Rows()[1].Values == Cut[1].Values && Contains(Peer.Capture, "private_token"));
	const int64 First = Server.Confirmed();
	Cut.Swap(0, 1);
	TestTrue(TEXT("Identical projection despite order or hidden changes emits nothing"),
		Server.Publish(Cut) && !Server.Pop(Packet) && Server.Confirmed() == First);

	Cut[0].Values[2] = FESQLValue::Integer(65);
	if (!TestTrue(TEXT("Send only the changed column"), Server.Publish(Cut) && Server.Pop(Packet) &&
		Packet.Num() < 256 && !Contains(Packet, "private_token") && Peer.Read(Packet))) return false;
	TestFalse(TEXT("An applied batch cannot free transport capacity"), Server.Acknowledge(Peer.Confirmation));
	TestTrue(TEXT("Receipt alone cannot prune changed keys"), Server.Acknowledge(Peer.Receipt) &&
		Server.UnansweredBytes() == 0 && Server.Confirmed() == First && Client.Applied() == First + 1 && !Server.Idle());

	// A disconnected reader could already have committed this delta. Collapse its backlog by key.
	const auto Lost = Peer.Confirmation;
	for (int32 I = 0; I < 100; ++I)
	{
		Cut[0].Values[2] = FESQLValue::Integer(I);
		if (!Server.Publish(Cut) || Server.Pop(Packet)) return false;
	}
	if (!TestTrue(TEXT("Confirm then apply one merged catch-up"),
		Server.Acknowledge(Lost) && Peer.Drain() && Peer.Calls == 3)) return false;
	TestTrue(TEXT("Case-sensitive identity and last value"), Client.Rows()[0].Values[2].IntegerValue == 100 &&
		Client.Rows()[1].Values[2].IntegerValue == 99);
	TestTrue(TEXT("Duplicate confirmation harmless"), Server.Acknowledge(Lost));

	Cut.RemoveAt(1);
	Cut[0].Values[3] = FESQLValue::Null();
	Cut[0].Shown &= ~uint64(8);
	Peer.Capture.Reset();
	if (!TestTrue(TEXT("Revoke owner field and row in one apply"), Server.Publish(Cut) &&
		Peer.Drain() && Peer.Calls == 4 && Client.Rows().Num() == 1)) return false;
	const auto& Row = Client.Rows()[0];
	TestTrue(TEXT("Withheld distinct from NULL"), Row.Values[3].Type == EESQLType::Null && !Row.IsShown(3) &&
		Row.Values[6].Type == EESQLType::Null && Row.IsShown(6) && !Contains(Peer.Capture, "private_token"));
	Cut[0].Values[4].BlobValue.Init(0x42, 60000);
	if (!Server.Publish(Cut)) return false;
	Sent.Reset();
	while (Server.Pop(Packet))
	{
		if (Sent.Num() >= 32) return false;
		Sent.Add(Packet);
	}
	TestTrue(TEXT("Play traffic is byte bounded"), Server.UnansweredBytes() == 16384);
	for (const auto& Chunk : Sent)
		if (!Peer.Read(Chunk) || !Peer.Reply()) return false;
	if (!Peer.Drain()) return false;
	TestTrue(TEXT("Old batch ignored"), Peer.Read(Sent[0]) && Peer.Calls == 5);
	Cut[0].Values[3] = FESQLValue::Text(TEXT("secret"));
	TestFalse(TEXT("Refuse malformed hidden value"), Server.Publish(Cut));
	TestFalse(TEXT("Invalid input clears pending bytes"), Server.Pop(Packet));
	Cut = {Pilot(TEXT("ada"), 20)};
	Cut[0].Values[5].RealValue = std::numeric_limits<double>::infinity();
	TestFalse(TEXT("Reject infinite values"), Server.Begin(TEXT("world"), Cut));
	TestFalse(TEXT("Reject oversized blobs"), Server.Begin(TEXT("world"), {Pilot(TEXT("ada"), 5, 1048577)}));
	TestFalse(TEXT("Reject duplicate keys"), Server.Begin(TEXT("world"), {Pilot(TEXT("ada"), 1), Pilot(TEXT("ada"), 2)}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkBackpressureTest, "UnrealExtendedSQL.Network.Backpressure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkBackpressureTest::RunTest(const FString&)
{
	using namespace ESQL::StreamTests;
	FPeer Peer;
	FESQLProjection Cut;
	for (int32 Slot = 0; Slot < 2048; ++Slot) Cut.Add(Stock(0, Slot, 0));
	if (!Peer.Server.Begin(TEXT("world"), Cut) || !Peer.Drain()) return false;

	TArray<TArray<uint8>> Held;
	TArray<uint8> Packet;
	const auto Stall = [&]()
	{
		Held.Reset();
		if (!Peer.Server.Publish(Cut) || Peer.Server.IsBaseline()) return false;
		while (Peer.Server.Pop(Packet))
		{
			if (Packet.Num() != 2048 || Held.Num() >= 8) return false;
			Held.Add(Packet);
		}
		return Held.Num() == 8 && Peer.Server.UnansweredBytes() == 16384;
	};
	const auto Release = [&]()
	{
		for (const auto& Chunk : Held)
			if (!Peer.Read(Chunk) || !Peer.Confirmation.IsEmpty() || !Peer.Reply()) return false;
		return Peer.Drain() && Peer.Server.UnansweredCount() == 0 && Peer.Server.UnansweredBytes() == 0;
	};
	const auto Matches = [&]()
	{
		const auto& Applied = Peer.Client.Rows();
		if (Applied.Num() != Cut.Num()) return false;
		for (int32 I = 0; I < Cut.Num(); ++I)
			if (!(Applied[I].Key == Cut[I].Key) || Applied[I].Values != Cut[I].Values ||
				Applied[I].Shown != Cut[I].Shown) return false;
		return true;
	};

	for (auto& Row : Cut) Row.Values[2] = FESQLValue::Integer(1);
	if (!TestTrue(TEXT("Withhold all eight play-window receipts"), Stall())) return false;
	const int64 Original = Peer.Server.Stream();
	for (int32 Update = 0; Update < 256; ++Update)
	{
		Cut[Update % 128].Values[2] = FESQLValue::Integer(10 + Update);
		if (!Peer.Server.Publish(Cut) || Peer.Server.Pop(Packet) || Peer.Server.UnansweredCount() != 8 ||
			Peer.Server.UnansweredBytes() != 16384 || Peer.Server.Stream() != Original) return false;
	}
	if (!TestTrue(TEXT("256 publications behind a full window become one catch-up and preserve every key"),
		Peer.Calls == 1 && Release() && Peer.Calls == 3 && Matches())) return false;

	// Put a private addition after the unsent stock rows, then withdraw it before releasing the window.
	Peer.Capture.Reset();
	for (auto& Row : Cut) Row.Values[2] = FESQLValue::Integer(500);
	Cut.Add(Pilot(TEXT("ada"), 65));
	if (!Stall()) return false;
	Cut.Pop();
	if (!TestTrue(TEXT("Revoke an unsent row without freeing older transport tickets"),
		Peer.Server.Publish(Cut) && Peer.Server.IsBaseline() && Peer.Server.Stream() > Original &&
		Peer.Server.UnansweredCount() == 8 && Peer.Server.UnansweredBytes() == 16384)) return false;
	Cut[0].Values[2] = FESQLValue::Integer(501);
	if (!Peer.Server.Publish(Cut)) return false;
	Cut[0].Values[2] = FESQLValue::Integer(500);
	if (!TestTrue(TEXT("Reverting the queued edit leaves only a clean replacement baseline"),
		Peer.Server.Publish(Cut) && Release() && Peer.Calls == 4 && Matches() &&
		!Contains(Peer.Capture, "private_token"))) return false;

	Cut.Last().Key = Cut[0].Key;
	return TestFalse(TEXT("A duplicate in the final slot cannot bypass key validation"), Peer.Server.Publish(Cut));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkCompactRowsTest, "UnrealExtendedSQL.Network.CompactRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkCompactRowsTest::RunTest(const FString&)
{
	using namespace ESQL::StreamTests;
	// Check the wire independently of our decoder, including both boundaries
	// of the one-byte ZigZag range and their two-byte neighbours.
	for (int64 Value = -65; Value <= 64; ++Value)
	{
		uint8 Reference[9];
		const int32 Size = int32(WriteVarInt(Value, Reference));
		FPeer Trial;
		if (!TestTrue(TEXT("Small integer payload matches Unreal VarInt"),
			Trial.Server.Begin(TEXT("short"), {Stock(1, 2, Value)}) && Trial.Drain() &&
			Trial.Capture.Num() >= Size && !FMemory::Memcmp(Trial.Capture.GetData() + Trial.Capture.Num() - Size, Reference, Size) &&
			Trial.Client.Rows().Num() == 1 && Trial.Client.Rows()[0].Values[2] == FESQLValue::Integer(Value))) return false;
	}
	FPeer Peer;
	FESQLProjection Cut{Stock(MIN_int64, MAX_int64, -64), Stock(-1, -65, MAX_int64),
		Stock(-1, -65, MIN_int64), Stock(0, 64, -1)};
	Cut[2].Table = TEXT("Stock");
	Cut[3].Values.SetNum(63);
	Cut[3].Values[62] = FESQLValue::Integer(MIN_int64);
	Cut[3].Shown = MAX_uint64 >> 1;
	if (!TestTrue(TEXT("Decode repeated and case-sensitive table names"),
		Peer.Server.Begin(TEXT("world"), Cut) && Peer.Drain() && Peer.Client.Rows().Num() == Cut.Num())) return false;
	for (int32 I = 0; I < Cut.Num(); ++I)
	{
		const auto& Row = Peer.Client.Rows()[I];
		TestTrue(TEXT("Exact signed keys, values and 63-bit masks"), Row.Table.Equals(Cut[I].Table, ESearchCase::CaseSensitive)
			&& Row.Key == Cut[I].Key && Row.Values == Cut[I].Values && Row.Shown == Cut[I].Shown);
	}
	Cut.RemoveAt(0, 2);
	Cut[0].Values[2] = FESQLValue::Integer(-1);
	Cut[1].Values[62] = FESQLValue::Integer(MAX_int64);
	if (!TestTrue(TEXT("Delete two rows before changing tables in the same delta"),
		Peer.Server.Publish(Cut) && Peer.Drain() && Peer.Calls == 2 && Peer.Client.Rows().Num() == 2)) return false;
	TestTrue(TEXT("Case-distinct key survives and only the highest visible bit changes in the wide row"),
		Peer.Client.Rows()[0].Table.Equals(TEXT("Stock"), ESearchCase::CaseSensitive)
		&& Peer.Client.Rows()[0].Values == Cut[0].Values && Peer.Client.Rows()[1].Values == Cut[1].Values);

	FPeer Guest;
	Cut.Reset();
	for (int32 Slot = 0; Slot < 200; ++Slot) Cut.Add(Stock(0, Slot, 63));
	if (!Guest.Server.Begin(TEXT("world"), Cut) || !Guest.Drain()) return false;
	for (auto& Row : Cut) Row.Values[2] = FESQLValue::Integer(64);
	int32 Bytes = 0;
	if (!TestTrue(TEXT("200 changes crossing the one-byte boundary fit under 8000 bytes with all replies"),
		Guest.Server.Publish(Cut) && !Guest.Server.IsBaseline() && Guest.Drain(&Bytes) && Bytes > 0 && Bytes < 8000
		&& Guest.Calls == 2 && Guest.Client.Rows().Num() == Cut.Num())) return false;
	for (int32 I = 0; I < Cut.Num(); ++I)
		TestTrue(TEXT("Every changed row arrives"), Guest.Client.Rows()[I].Values == Cut[I].Values);
	Cut.Last().Values[2] = FESQLValue::Integer(-65);
	Guest.Capture.Reset();
	TestTrue(TEXT("A sparse change starts its own table reference after 199 skipped rows"),
		Guest.Server.Publish(Cut) && Guest.Drain() && Guest.Calls == 3 && Contains(Guest.Capture, "stock")
		&& Guest.Client.Rows().Num() == Cut.Num() && Guest.Client.Rows().Last().Values == Cut.Last().Values);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkMalformedRowsTest, "UnrealExtendedSQL.Network.MalformedRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkMalformedRowsTest::RunTest(const FString&)
{
	using namespace ESQL::StreamTests;
	FPeer Peer;
	const FESQLProjection Before{Stock(0, 0, 1), Stock(0, 1, 1)};
	TArray<uint8> Packet;
	if (!Peer.Server.Begin(TEXT("world"), Before) || !Peer.Server.Pop(Packet) || Packet[0] != 0x71) return false;
	Packet[0] = 0x61;
	TestTrue(TEXT("Reject the old baseline tag before staging"), !Peer.Read(Packet) && Peer.Receipt.IsEmpty() && !Peer.Calls);
	Packet[0] = 0x71;
	if (!Peer.Read(Packet) || !Peer.Reply() || !Peer.Server.Publish({Stock(0, 0, 2), Stock(0, 1, 2)})
		|| !Peer.Server.Pop(Packet) || Packet[0] != 0x72) return false;
	Packet[0] = 0x62;
	TestTrue(TEXT("Reject the old delta tag before staging"), !Peer.Read(Packet) && Peer.Receipt.IsEmpty() && Peer.Calls == 1);
	Packet[0] = 0x72;

	// Keep the fragment header and CRC valid so these cases exercise the body decoder.
	constexpr int32 Header = 29;
	constexpr int32 FirstId = Header + 4;
	constexpr int32 TableBytes = 4 + 5; // length and UTF-8 "stock"
	constexpr int32 RowBytes = 10; // key count, two typed keys, width, masks and one typed value
	if (!TestTrue(TEXT("Only the first identity carries the table name"),
		Packet.Num() == FirstId + TableBytes + RowBytes * 2 && Packet[FirstId] == 2
		&& Packet[FirstId + TableBytes + RowBytes] == 0x82 && Packet.Last() == 4)) return false;
	const auto Reject = [&](const TCHAR* Label, TArray<uint8> Invalid)
	{
		const int32 Size = Invalid.Num() - Header;
		const uint32 Checksum = FCrc::MemCrc32(Invalid.GetData() + Header, Size);
		FMemory::Memcpy(Invalid.GetData() + Header - 8, &Size, sizeof(Size));
		FMemory::Memcpy(Invalid.GetData() + Header - 4, &Checksum, sizeof(Checksum));
		FPeer Trial = Peer;
		const auto& Rows = Trial.Client.Rows();
		const int64 ExpectedBatch = Invalid[0] == 0x71 ? 0 : 1;
		TestTrue(Label, !Trial.Read(Invalid) && Trial.Client.Stale() && Trial.Calls == 1 && Trial.Client.Applied() == ExpectedBatch
			&& !Trial.Receipt.IsEmpty() && !Trial.Confirmation.IsEmpty() && Rows.Num() == 2
			&& Rows[0].Values == Before[0].Values && Rows[1].Values == Before[1].Values);
	};
	auto Bad = Packet;
	Bad[FirstId] |= 0x80;
	Bad.RemoveAt(FirstId + 1, TableBytes);
	Reject(TEXT("Table reference cannot cross a transaction boundary"), Bad);
	Bad = Packet;
	Bad[FirstId] |= 0x40;
	Reject(TEXT("Reserved identity bit"), Bad);
	constexpr int32 SecondSlot = FirstId + TableBytes + RowBytes + 4;
	Bad = Packet;
	Bad[SecondSlot] = 0;
	Reject(TEXT("Duplicate updates to a prior slot"), Bad);
	Bad = Packet;
	Bad[SecondSlot - 1] = uint8(EESQLType::Real);
	Bad[SecondSlot] = 0;
	Bad.InsertZeroed(SecondSlot, 7);
	Reject(TEXT("Numeric-equivalent updates to a prior slot"), Bad);
	// With a fresh stream, the same duplicate is also refused when decoding
	// an empty candidate. A full row carries two more typed integer values.
	FESQLStreamServer Replacement;
	if (!Replacement.Begin(TEXT("replacement"), Before, Peer.Client.Stream(), 0) || !Replacement.Pop(Bad) ||
		Bad.Num() != FirstId + TableBytes + (RowBytes + 4) * 2) return false;
	constexpr int32 FullSlot = SecondSlot + 4;
	const auto Aligned = Bad;
	Bad[FullSlot] = 0;
	Reject(TEXT("Duplicate keys in a complete replacement"), Bad);
	Bad = Aligned;
	Bad[FullSlot - 1] = uint8(EESQLType::Real);
	Bad[FullSlot] = 0;
	Bad.InsertZeroed(FullSlot, 7);
	Reject(TEXT("Numeric-equivalent duplicate at the end of a replacement"), Bad);
	// Match both prior keys but supply only one value for the second composite key.
	Bad = Aligned;
	Bad[FullSlot + 1] = Bad[FullSlot + 2] = Bad[FullSlot + 3] = 1;
	Bad.SetNum(Bad.Num() - 4);
	Reject(TEXT("An aligned replacement must still validate its row widths"), Bad);
	Bad = Aligned;
	Bad[FullSlot + 2] = 15;
	Reject(TEXT("The final aligned row cannot show a column past its width"), Bad);
	Bad = Aligned;
	Bad[FullSlot + 3] = 3;
	Reject(TEXT("The final aligned row must supply every visible value"), Bad);
	Bad = Aligned;
	Bad.Pop();
	Reject(TEXT("An incomplete final value cannot publish an aligned replacement"), Bad);
	FPeer Fresh = Peer;
	FESQLProjection After{Stock(0, 0, 3), Stock(0, 1, 4)};
	if (!TestTrue(TEXT("A replacement with the same keys installs the new values"),
		Fresh.Server.Begin(TEXT("replacement"), After) && Fresh.Drain() && Fresh.Client.Rows().Num() == 2 &&
		Fresh.Client.Rows()[0].Values == After[0].Values && Fresh.Client.Rows()[1].Values == After[1].Values)) return false;
	After.Swap(0, 1);
	if (!TestTrue(TEXT("Reordered unique replacement keys are valid"),
		Fresh.Server.Begin(TEXT("reordered"), After) && Fresh.Drain() && Fresh.Client.Rows().Num() == 2 &&
		Fresh.Client.Rows()[0].Key == After[0].Key && Fresh.Client.Rows()[1].Key == After[1].Key)) return false;
	{
		// 2,048 rows with two key cells and 62 value cells exactly fill the
		// projection limit. Withheld columns still count towards that limit.
		FPeer Limit;
		FESQLProjection Wide;
		for (int32 I = 2047; I >= 0; --I) Wide.Add_GetRef(Stock(0, I, 0)).Values.SetNum(62);
		if (!TestTrue(TEXT("The inclusive cell limit accepts an aligned replacement"),
			Limit.Server.Begin(TEXT("wide"), Wide) && Limit.Drain() &&
			Limit.Server.Begin(TEXT("same"), Wide) && Limit.Drain() && Limit.Calls == 2 &&
			Limit.Server.Begin(TEXT("extra"), MoveTemp(Wide)))) return false;
		TArray<TArray<uint8>> Fragments;
		TArray<uint8> Chunk, Body;
		while (Limit.Server.Pop(Chunk)) Fragments.Add(MoveTemp(Chunk));
		// The final row ends with two one-byte masks and three typed zeroes.
		if (Fragments.IsEmpty() || Fragments.Last().Num() < Header + 9 || Fragments.Last().Last(8) != 62) return false;
		Fragments.Last().Last(8) = 63;
		for (const auto& Part : Fragments) Body.Append(Part.GetData() + Header, Part.Num() - Header);
		const uint32 Digest = FCrc::MemCrc32(Body.GetData(), Body.Num());
		for (int32 I = 0; I < Fragments.Num(); ++I)
		{
			auto& Part = Fragments[I];
			FMemory::Memcpy(Part.GetData() + Header - 4, &Digest, sizeof(Digest));
			if (Limit.Read(Part) != (I + 1 < Fragments.Num())) return false;
		}
		if (!TestTrue(TEXT("One extra cell at the final aligned key refuses the entire cut"),
			Limit.Client.Stale() && Limit.Calls == 2 && Limit.Client.Rows().Num() == 2048 &&
			Limit.Client.Rows().Last().Values.Num() == 62 && !Limit.Confirmation.IsEmpty())) return false;
	}
	Bad = Packet;
	Bad.Last() = 0xff;
	Reject(TEXT("Truncated nine-byte integer"), Bad);
	Bad = Packet;
	Bad.Insert(uint8(0x80), Bad.Num() - 1);
	Reject(TEXT("Overlong signed integer"), Bad);
	Bad = Packet;
	Bad.Insert(uint8(0x80), Bad.Num() - 3);
	Reject(TEXT("Overlong changed mask"), Bad);
	Bad = Packet;
	Bad.Last(3) = 15;
	Reject(TEXT("Shown mask exceeds row width"), Bad);

	// A fixed v2 body catches layout changes even when sender and receiver agree
	// with each other. Column 6 is a visible NULL and column 7 is withheld.
	FESQLProjectedRow Typed = Stock(-65, 0, 64);
	Typed.Values.Add(FESQLValue::Real(-2.5));
	Typed.Values.Add(FESQLValue::Text(TEXT("\u03a9")));
	Typed.Values.Add(FESQLValue::Blob({0, 0xff}));
	Typed.Values.Add(FESQLValue::Null());
	Typed.Values.Add(FESQLValue::Null());
	Typed.Values.Add(FESQLValue::Text(TEXT("")));
	Typed.Values.Add(FESQLValue::Blob({}));
	Typed.Shown = 0x37f;
	const uint8 Expected[] = {
		1, 0, 0, 0, 2, 5, 0, 0, 0, 's', 't', 'o', 'c', 'k',
		1, 0x80, 0x81, 1, 0, 10, 0x83, 0x7f, 0x83, 0x7f,
		1, 0x80, 0x81, 1, 0, 1, 0x80, 0x80,
		2, 0, 0, 0, 0, 0, 0, 4, 0xc0,
		3, 2, 0, 0, 0, 0xce, 0xa9, 4, 2, 0, 0, 0, 0, 0xff,
		0, 3, 0, 0, 0, 0, 4, 0, 0, 0, 0
	};
	TArray<uint8> Full;
	FPeer Reader = Peer;
	if (!TestTrue(TEXT("Version 2 keeps exact mixed-type bytes and visibility"),
		Replacement.Begin(TEXT("typed"), {Typed}, Peer.Client.Stream(), 0) && Replacement.Pop(Full) &&
		Full.Num() == Header + int32(sizeof(Expected)) && !FMemory::Memcmp(Full.GetData() + Header, Expected, sizeof(Expected)) &&
		Reader.Read(Full) && Reader.Client.Rows().Num() == 1 && Reader.Client.Rows()[0].Values == Typed.Values &&
		Reader.Client.Rows()[0].Shown == Typed.Shown)) return false;
	for (int32 Length = FirstId; Length < Full.Num(); ++Length)
	{
		Bad = Full;
		Bad.SetNum(Length);
		Reject(TEXT("Every incomplete mixed-type body is refused"), Bad);
	}
	Bad = Full;
	Bad.Last() = 0xff;
	Reject(TEXT("Negative blob size"), Bad);
	Bad = Full;
	Bad[FirstId + 5] = 0xff;
	Reject(TEXT("Invalid UTF-8 table name"), Bad);
	Bad = Full;
	Bad.Add(0);
	Reject(TEXT("Trailing data after a complete body"), Bad);
	return TestTrue(TEXT("Unmodified transaction applies once"), Peer.Read(Packet) && Peer.Reply() && Peer.Calls == 2);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLNetworkResumeTest, "UnrealExtendedSQL.Network.Resume",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLNetworkResumeTest::RunTest(const FString&)
{
	using namespace ESQL::StreamTests;
	FPeer Peer;
	auto& Server = Peer.Server;
	auto& Client = Peer.Client;
	const FString World = TEXT("voyage");
	FESQLProjection Cut{Pilot(TEXT("ada"), 85, 72000)};
	TArray<uint8> First, Second;
	if (!Server.Begin(World, Cut) || !Server.Pop(First) || !Peer.Read(First)) return false;
	const int64 OldStream = Server.Stream();
	Cut[0].Values[2] = FESQLValue::Integer(83);
	TestTrue(TEXT("A balance change waits behind the original cut"), Server.Publish(Cut) && Server.Stream() == OldStream);
	// A new commit removes the only row while a baseline is being sent.
	Cut.Reset();
	if (!TestTrue(TEXT("A revocation supersedes the transfer"), Server.Publish(Cut) &&
		Server.Stream() > OldStream && Server.UnansweredBytes() == First.Num() && Peer.Reply())) return false;
	Peer.Capture.Reset();
	if (!TestTrue(TEXT("No further private chunks"), Peer.Drain() && Peer.Calls == 1 &&
		Client.Rows().IsEmpty() && Peer.Capture.Num() < 100)) return false;
	TestTrue(TEXT("An earlier stream cannot restart staging"), Peer.Read(First) && Peer.Reply() && !Client.Stale());
	Cut = {Pilot(TEXT("ada"), 85, 72000)};
	if (!Server.Publish(Cut) || !Server.Pop(First) || !Server.Pop(Second)) return false;
	TestFalse(TEXT("Gap leaves complete data intact"), Peer.Read(Second));
	if (!TestTrue(TEXT("Recovery request replaces interrupted stream"), Client.Stale() && Client.Rows().IsEmpty() &&
		!Peer.Confirmation.IsEmpty() && Peer.Reply() && Peer.Drain() && Client.Rows().Num() == 1)) return false;
	TestTrue(TEXT("Delayed fragment ignored"), Peer.Read(First) && Peer.Reply() && Peer.Calls == 2);

	Cut[0].Values[2] = FESQLValue::Integer(80);
	if (!Server.Publish(Cut) || !Server.Pop(First) || !Peer.Read(First) || !Server.Acknowledge(Peer.Receipt)) return false;
	const int64 Applied = Client.Applied();
	Client.Disconnect();
	Cut[0].Values[2] = FESQLValue::Integer(75);
	if (!TestTrue(TEXT("Reconnect after lost applied confirmation"), Client.Stale() && Server.Confirmed() < Applied &&
		Server.Begin(World, Cut, Client.Stream(), Client.Applied(), 1) && Peer.Drain())) return false;
	TestTrue(TEXT("Merged delta includes the replacement"), Client.Rows()[0].Values[2].IntegerValue == 75 &&
		Client.Applied() == Applied + 1);

	Client.Disconnect();
	Peer.Capture.Reset();
	if (!TestTrue(TEXT("Map travel retains the replica"), Server.Begin(World, Cut, Client.Stream(), Client.Applied()) &&
		Peer.Drain() && Peer.Capture.Num() < 100)) return false;
	if (!TestTrue(TEXT("Long absence requires a complete baseline"),
		Server.Begin(World, Cut, Client.Stream(), Client.Applied(), 61) && Server.Pop(First) && Peer.Read(First))) return false;
	Client.Disconnect();
	if (!TestTrue(TEXT("Interrupted baseline restarts at latest cut"),
		Server.Begin(World, Cut, Client.Stream(), Client.Applied()) && Peer.Drain() && Client.Applied() == 1)) return false;
	if (!TestTrue(TEXT("Forged resume point forces baseline"), Server.Begin(World, Cut, Client.Stream(), 99) &&
		Peer.Drain() && Client.Applied() == 1)) return false;

	const int64 PreviousStream = Client.Stream();
	const int64 PreviousBatch = Client.Applied();
	Client.Disconnect(true);
	Cut = {Pilot(TEXT("bo"), 35)};
	if (!TestTrue(TEXT("World switch discards old rows"), Client.Rows().IsEmpty() &&
		Server.Begin(TEXT("other"), Cut, PreviousStream, PreviousBatch) && Peer.Drain() &&
		Client.Rows().Num() == 1 && Client.Rows()[0].Key == Cut[0].Key && Client.Applied() == 1)) return false;
	TestTrue(TEXT("No cross-world access"), Peer.Read(First) && Client.Rows()[0].Key == Cut[0].Key);

	FPeer Broken;
	if (!Broken.Server.Begin(World, Cut) || !Broken.Server.Pop(First)) return false;
	First.Last() ^= 1;
	TestFalse(TEXT("A damaged batch never reaches the caller"), Broken.Read(First));
	if (!TestTrue(TEXT("Damage recovery"), Broken.Calls == 0 && Broken.Client.Stale() &&
		Broken.Reply() && Broken.Drain() && Broken.Calls == 1)) return false;
	Cut[0].Values[2] = FESQLValue::Integer(12);
	if (!Broken.Server.Publish(Cut) || !Broken.Server.Pop(First)) return false;
	TestFalse(TEXT("Local transaction refuses the batch"), Broken.Read(First, false));
	TestTrue(TEXT("Failed apply preserves the last committed rows and cursor"),
		Broken.Client.Stale() && Broken.Client.Rows()[0].Values[2].IntegerValue == 35 &&
		Broken.Client.Applied() == Broken.Server.Confirmed());
	TestFalse(TEXT("No immediate baseline retry loop"), Broken.Reply());
	return true;
}
#endif
