// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLChannel.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"

#include <map>
#include <set>
#include <string>

// Damaged and hostile transaction bodies against a second reader, written from Streams.md without the plugin's codec.
// Both must refuse the same bodies and agree on every row of the ones they accept.
namespace ESQL::WireStress
{
	constexpr int32 Header = 29, Payload = 2048 - Header;

	struct FRow
	{
		std::string Table;
		TArray<FESQLValue> Key, Values;
		uint64 Shown = 0;
	};
	using FRows = std::map<std::string, FRow>;

	static void Spell(std::string& Out, const FESQLValue& Value, bool bKey)
	{
		char Text[40];
		switch (Value.Type)
		{
		case EESQLType::Integer: FCStringAnsi::Snprintf(Text, sizeof(Text), "i%lld;", Value.IntegerValue); break;
		case EESQLType::Real:
		{
			uint64 Bits;
			FMemory::Memcpy(&Bits, &Value.RealValue, sizeof(Bits));
			const double Number = Value.RealValue;
			if (bKey && Number >= -9223372036854775808.0 && Number < 9223372036854775808.0 && double(int64(Number)) == Number)
				FCStringAnsi::Snprintf(Text, sizeof(Text), "i%lld;", int64(Number));
			else FCStringAnsi::Snprintf(Text, sizeof(Text), "r%016llx;", Bits);
			break;
		}
		case EESQLType::Text:
		{
			const FTCHARToUTF8 Bytes(*Value.TextValue, Value.TextValue.Len());
			Out += "t" + std::to_string(Bytes.Length()) + ":" + std::string(Bytes.Get(), Bytes.Length()) + ";";
			return;
		}
		case EESQLType::Blob:
			Out += "b" + std::to_string(Value.BlobValue.Num()) + ":" +
				std::string(reinterpret_cast<const char*>(Value.BlobValue.GetData()), Value.BlobValue.Num()) + ";";
			return;
		default: Out += "n;"; return;
		}
		Out += Text;
	}

	static std::string Identity(const std::string& Table, const TArray<FESQLValue>& Key)
	{
		std::string Out = Table + '\0';
		for (const auto& Part : Key) Spell(Out, Part, true);
		return Out;
	}

	static std::string Spelled(const FRows& Rows)
	{
		std::string Out;
		for (const auto& Item : Rows)
		{
			Out += Item.second.Table + "/";
			for (const auto& Part : Item.second.Key) Spell(Out, Part, false);
			for (const auto& Value : Item.second.Values) Spell(Out, Value, false);
			Out += std::to_string(Item.second.Shown) + "\n";
		}
		return Out;
	}

	static FRows From(const FESQLProjection& Rows)
	{
		FRows Out;
		for (const auto& Row : Rows)
		{
			const std::string Table(TCHAR_TO_UTF8(*Row.Table));
			Out[Identity(Table, Row.Key.Parts)] = {Table, Row.Key.Parts, Row.Values, Row.Shown};
		}
		return Out;
	}

	struct FReader
	{
		const uint8* At;
		int64 Left;
		bool bBad = false;

		const uint8* Take(int64 Size)
		{
			if (Size < 0 || Size > Left) { bBad = true; return nullptr; }
			const uint8* Out = At;
			At += Size;
			Left -= Size;
			return Out;
		}
		uint8 Byte() { const auto* Data = Take(1); return Data ? *Data : 0; }
		int32 Int() { int32 Out = 0; if (const auto* Data = Take(4)) FMemory::Memcpy(&Out, Data, 4); return Out; }

		// The leading one bits of the first byte count the bytes that follow. Only the shortest form is legal.
		uint64 Unsigned()
		{
			const uint8 First = Byte();
			int32 More = 0;
			while (More < 8 && (First & (0x80 >> More))) ++More;
			uint64 Out = More < 7 ? First & (0x7f >> More) : 0;
			const uint8* Data = Take(More);
			if (!Data) return 0;
			for (int32 I = 0; I < More; ++I) Out = (Out << 8) | Data[I];
			if (More && Out < (uint64(1) << (7 * More))) bBad = true;
			return Out;
		}
		int64 Signed() { const uint64 Raw = Unsigned(); return int64(Raw >> 1) ^ -int64(Raw & 1); }

		std::string Text(int32 Limit)
		{
			const int32 Size = Int();
			if (Size > Limit) bBad = true;
			const uint8* Data = bBad ? nullptr : Take(Size);
			if (!Data) return {};
			for (int32 I = 0; I < Size;)
			{
				const uint8 Lead = Data[I];
				const int32 Length = Lead < 0x80 ? 1 : (Lead >> 5) == 6 ? 2 : (Lead >> 4) == 14 ? 3 : (Lead >> 3) == 30 ? 4 : 0;
				if (!Length || I + Length > Size) { bBad = true; return {}; }
				uint32 Code = Length == 1 ? Lead : Lead & (0x7f >> Length);
				for (int32 J = 1; J < Length; ++J)
				{
					if ((Data[I + J] & 0xc0) != 0x80) { bBad = true; return {}; }
					Code = (Code << 6) | (Data[I + J] & 0x3f);
				}
				static constexpr uint32 Shortest[] = {0, 1, 0x80, 0x800, 0x10000};
				// Unreal strings cannot carry a zero, a lone surrogate or the two noncharacters.
				if (Code < Shortest[Length] || Code > 0x10ffff || (Code >= 0xd800 && Code < 0xe000) || Code == 0xfffe || Code == 0xffff)
				{
					bBad = true;
					return {};
				}
				I += Length;
			}
			return std::string(reinterpret_cast<const char*>(Data), Size);
		}

		FESQLValue Cell()
		{
			switch (Byte())
			{
			case 0: return FESQLValue::Null();
			case 1: return FESQLValue::Integer(Signed());
			case 2:
			{
				double Out = 0;
				if (const auto* Data = Take(8)) FMemory::Memcpy(&Out, Data, 8);
				if (!FMath::IsFinite(Out)) bBad = true;
				return FESQLValue::Real(Out);
			}
			case 3: return FESQLValue::Text(UTF8_TO_TCHAR(Text(1024 * 1024).c_str()));
			case 4:
			{
				const int32 Size = Int();
				const uint8* Data = Size > 1024 * 1024 ? nullptr : Take(Size);
				if (!Data) { bBad = true; return {}; }
				return FESQLValue::Blob(TArray<uint8>(Data, Size));
			}
			default: bBad = true; return {};
			}
		}
	};

	// False for a body that the document forbids. Rows holds the prior image and receives the next one.
	static bool Read(const TArray<uint8>& Body, bool bFull, FRows& Rows)
	{
		FReader In{Body.GetData(), Body.Num()};
		if (bFull) Rows.clear();
		const bool bEmpty = Rows.empty();
		const int32 Count = In.Int();
		if (In.bBad || Count < 0 || Count > (bEmpty ? 8192 : 16384)) return false;
		std::set<std::string> Touched;
		std::string Table;
		for (int32 I = 0; I < Count; ++I)
		{
			const uint8 Kind = In.Byte();
			const int32 Parts = Kind & 0x7f;
			if (In.bBad || Parts < 1 || Parts > 63) return false;
			if (!(Kind & 0x80)) Table = In.Text(256);
			if (In.bBad || Table.empty()) return false;
			FRow Next;
			Next.Table = Table;
			for (int32 K = 0; K < Parts; ++K)
			{
				Next.Key.Add(In.Cell());
				if (In.bBad || Next.Key.Last().Type == EESQLType::Null) return false;
			}
			const std::string Id = Identity(Table, Next.Key);
			if (!Touched.insert(Id).second) return false;
			const auto Known = Rows.find(Id);
			const int32 Width = In.Byte();
			if (In.bBad || Width > 63) return false;
			if (!Width)
			{
				if (Known == Rows.end()) return false;
				Rows.erase(Known);
				continue;
			}
			Next.Shown = In.Unsigned();
			const uint64 Sent = In.Unsigned();
			const uint64 Before = Known == Rows.end() ? 0 : Known->second.Shown;
			if (In.bBad || Width < Parts || !Next.Shown || (Next.Shown >> Width) || (Sent & ~Next.Shown) || (Next.Shown & ~Before & ~Sent) ||
				(Known != Rows.end() && Known->second.Values.Num() != Width)) return false;
			Next.Values.SetNum(Width);
			for (int32 Column = 0; Column < Width; ++Column)
			{
				const uint64 Bit = uint64(1) << Column;
				if (Sent & Bit) Next.Values[Column] = In.Cell();
				else if (Next.Shown & Bit) Next.Values[Column] = Known->second.Values[Column];
				if (In.bBad) return false;
			}
			Rows[Id] = MoveTemp(Next);
		}
		return In.Left == 0;
	}

	struct FMaker
	{
		FRandomStream Random;
		int32 Roll(int32 Count) { return Random.RandHelper(Count); }

		FESQLValue Cell(bool bKey)
		{
			switch (Roll(bKey ? 5 : 6))
			{
			case 0: return FESQLValue::Integer(Roll(4));
			case 1: return FESQLValue::Integer(int64((uint64(Random.GetUnsignedInt()) << 32) | Random.GetUnsignedInt()) >> Roll(64));
			case 2: return FESQLValue::Real(Roll(2) ? double(Roll(4)) : Roll(1000) / 7.0);
			case 3:
			{
				static const TCHAR* Texts[] = {TEXT(""), TEXT("a"), TEXT("A"), TEXT("0"), TEXT("\u00e9\u4e16"), TEXT("\U0001F600 end")};
				return FESQLValue::Text(Texts[Roll(UE_ARRAY_COUNT(Texts))]);
			}
			case 4: { TArray<uint8> Bytes; Bytes.Init(uint8(Roll(256)), Roll(5)); return FESQLValue::Blob(MoveTemp(Bytes)); }
			default: return FESQLValue::Null();
			}
		}

		FESQLProjectedRow Row()
		{
			static const TCHAR* Names[] = {TEXT("stock"), TEXT("Stock"), TEXT("\u00f6"), TEXT("t")};
			FESQLProjectedRow Out;
			Out.Table = Names[Roll(UE_ARRAY_COUNT(Names))];
			for (int32 I = 1 + (Roll(3) == 0); I > 0; --I) Out.Key.Parts.Add(Cell(true));
			Out.Values = Out.Key.Parts;
			for (int32 I = Roll(4) + (Roll(20) == 0 ? 50 : 0); I > 0; --I) Out.Values.Add(Cell(false));
			for (int32 I = 0; I < Out.Values.Num(); ++I)
				if (I < Out.Key.Parts.Num() || Roll(5)) Out.Shown |= uint64(1) << I;
				else Out.Values[I] = FESQLValue::Null();
			return Out;
		}

		FESQLProjection Next(FESQLProjection Rows)
		{
			std::set<std::string> Used;
			for (int32 I = Rows.Num() - 1; I >= 0; --I)
			{
				if (Roll(6) == 0) { Rows.RemoveAt(I); continue; }
				auto& Item = Rows[I];
				const int32 Keys = Item.Key.Parts.Num();
				if (Roll(2) && Item.Values.Num() > Keys)
				{
					const int32 Column = Keys + Roll(Item.Values.Num() - Keys);
					Item.Shown |= uint64(1) << Column;
					Item.Values[Column] = Cell(false);
					if (Roll(4) == 0) { Item.Shown &= ~(uint64(1) << Column); Item.Values[Column] = FESQLValue::Null(); }
				}
				Used.insert(Identity(TCHAR_TO_UTF8(*Item.Table), Item.Key.Parts));
			}
			for (int32 I = Roll(4); I > 0; --I)
			{
				auto Item = Row();
				if (Used.insert(Identity(TCHAR_TO_UTF8(*Item.Table), Item.Key.Parts)).second) Rows.Add(MoveTemp(Item));
			}
			return Rows;
		}

		void Damage(TArray<uint8>& Body, const TArray<uint8>& Other)
		{
			const auto At = [&]{ return Roll(FMath::Max(1, Body.Num())); };
			switch (Roll(9))
			{
			case 0:
			case 1: if (Body.Num()) Body[At()] ^= uint8(1 << Roll(8)); return;
			case 2:
			{
				static constexpr uint8 Edges[] = {0, 1, 2, 3, 4, 5, 63, 64, 0x7f, 0x80, 0x81, 0xbf, 0xc0, 0xfe, 0xff};
				if (Body.Num()) Body[At()] = Edges[Roll(UE_ARRAY_COUNT(Edges))];
				return;
			}
			case 3: Body.SetNum(At()); return;
			case 4: { const int32 Where = At(); for (int32 I = Roll(9); I >= 0; --I) Body.Insert(uint8(Roll(256)), FMath::Min(Where, Body.Num())); return; }
			case 5: { const int32 Where = At(); Body.RemoveAt(Where, FMath::Min(1 + Roll(12), Body.Num() - Where)); return; }
			case 6:
			{
				static constexpr int32 Edges[] = {0, 1, 2, -1, MAX_int32, MIN_int32, 255, 256, 257, 8192, 8193, 16384, 16385, 1048576, 1048577, 4194304};
				const int32 Where = At(), Value = Edges[Roll(UE_ARRAY_COUNT(Edges))];
				if (Where + 4 <= Body.Num()) FMemory::Memcpy(Body.GetData() + Where, &Value, 4);
				return;
			}
			case 7:
				if (Other.Num() && Body.Num())
				{
					const int32 Where = Roll(Other.Num());
					Body.SetNum(At());
					Body.Append(Other.GetData() + Where, Other.Num() - Where);
				}
				return;
			default:
				if (Body.Num())
				{
					const int32 Where = At(), Size = FMath::Min(1 + Roll(40), Body.Num() - Where);
					const TArray<uint8> Copy(Body.GetData() + Where, Size);
					Body.Insert(Copy, Where);
				}
			}
		}
	};

	static TArray<TArray<uint8>> Pack(const TArray<uint8>& Body, bool bFull, int64 Stream, int64 Batch)
	{
		TArray<TArray<uint8>> Out;
		const int32 Total = Body.Num();
		const uint32 Digest = FCrc::MemCrc32(Body.GetData(), Total);
		for (int32 At = 0; At < Total; At += Payload)
		{
			auto& Packet = Out.AddDefaulted_GetRef();
			Packet.Add(bFull ? 0x71 : 0x72);
			Packet.Append(reinterpret_cast<const uint8*>(&Stream), 8);
			Packet.Append(reinterpret_cast<const uint8*>(&Batch), 8);
			Packet.Append(reinterpret_cast<const uint8*>(&At), 4);
			Packet.Append(reinterpret_cast<const uint8*>(&Total), 4);
			Packet.Append(reinterpret_cast<const uint8*>(&Digest), 4);
			Packet.Append(Body.GetData() + At, FMath::Min(Payload, Total - At));
		}
		return Out;
	}

	// The body of the next transaction, as the host really sends it.
	static bool Send(FESQLStreamServer& Server, FESQLStreamClient* Client, TArray<uint8>& Body, bool& bFull)
	{
		Body.Reset();
		TArray<uint8> Packet, Receipt, Reply;
		while (Server.Pop(Packet))
		{
			bFull = Packet[0] == 0x71;
			Body.Append(Packet.GetData() + Header, Packet.Num() - Header);
			if (!Client) continue;
			if (!Client->Receive(Packet, [](const FESQLProjection&){ return true; }, Receipt, Reply) || !Server.Acknowledge(Receipt) ||
				(!Reply.IsEmpty() && !Server.Acknowledge(Reply))) return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestDecoderTest, "UnrealExtendedSQL.Stress.Guest.Decoder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestDecoderTest::RunTest(const FString&)
{
	using namespace ESQL::WireStress;
	int32 Seed = 7, Scale = 1;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	FMaker Maker;
	Maker.Random.Initialize(Seed);
	int32 Accepted = 0, Refused = 0;

	// The prior state never moves, so every case starts from the same published rows.
	const auto Try = [&](const FESQLStreamClient& Prior, const TArray<uint8>& Body, bool bFull, const TCHAR* What, int32 Step)
	{
		if (Body.Num() < 4) return true;
		FESQLStreamClient Client = Prior;
		FRows Expected = From(Prior.Rows());
		const std::string Before = Spelled(Expected);
		const bool bValid = Read(Body, bFull, Expected);
		int32 Calls = 0;
		bool bApplied = false;
		TArray<uint8> Receipt, Reply;
		for (const auto& Packet : Pack(Body, bFull, Prior.Stream() + 1, bFull ? 1 : Prior.Applied() + 1))
			bApplied = Client.Receive(Packet, [&](const FESQLProjection& Rows)
			{
				++Calls;
				return Spelled(From(Rows)) == Spelled(Expected) && From(Rows).size() == size_t(Rows.Num());
			}, Receipt, Reply) && Calls == 1;
		(bValid ? Accepted : Refused)++;
		const bool bSame = Spelled(From(Client.Rows())) == (bValid ? Spelled(Expected) : Before);
		if (bApplied == bValid && Calls == int32(bValid) && bSame && Client.Stale() == !bValid && Reply.Num() == 21) return true;
		AddError(FString::Printf(TEXT("%s, seed %d step %d. The document says %s, the guest applied %d (calls %d, rows %s). Body %s"), What, Seed, Step,
			bValid ? TEXT("valid") : TEXT("invalid"), bApplied, Calls, bSame ? TEXT("right") : TEXT("wrong"),
			*BytesToHex(Body.GetData(), FMath::Min(Body.Num(), 400))));
		return false;
	};

	TArray<uint8> Other;
	for (int32 Step = 0; Step < 6000 * Scale; ++Step)
	{
		FESQLStreamServer Server;
		FESQLStreamClient Client;
		TArray<uint8> Body;
		bool bFull = false;
		const auto Rows = Maker.Next({});
		if (!Server.Begin(TEXT("wire"), Rows) || !Send(Server, &Client, Body, bFull) || Spelled(From(Client.Rows())) != Spelled(From(Rows)))
		{
			AddError(FString::Printf(TEXT("Seed %d step %d. The guest does not hold the baseline."), Seed, Step));
			return false;
		}
		const auto Next = Maker.Next(Rows);
		const bool bBegin = Maker.Roll(2) == 0;
		if (!(bBegin ? Server.Begin(TEXT("other"), Next) : Server.Publish(Next)) || !Send(Server, nullptr, Body, bFull)) return false;
		if (!Try(Client, Body, bFull, TEXT("Genuine body"), Step)) return false;
		if (Step < 4 * Scale)
		{
			// Every truncation and every single damaged bit of a few bodies.
			for (int32 Size = 4; Size < Body.Num(); ++Size)
				if (!Try(Client, TArray<uint8>(Body.GetData(), Size), bFull, TEXT("Truncated body"), Step)) return false;
			for (int32 Bit = 0; Bit < Body.Num() * 8; ++Bit)
			{
				auto Bad = Body;
				Bad[Bit / 8] ^= uint8(1 << (Bit % 8));
				if (!Try(Client, Bad, bFull, TEXT("Flipped bit"), Step)) return false;
			}
		}
		for (int32 I = 0; I < 12; ++I)
		{
			auto Bad = Body;
			for (int32 J = Maker.Roll(3); J >= 0; --J) Maker.Damage(Bad, Other);
			if (!Try(Client, Bad, Maker.Roll(12) ? bFull : !bFull, TEXT("Damaged body"), Step)) return false;
		}
		Other = MoveTemp(Body);
	}
	AddInfo(FString::Printf(TEXT("%d bodies accepted and %d refused by both readers."), Accepted, Refused));
	return TestTrue(TEXT("Both outcomes were exercised"), Accepted > 1000 && Refused > 1000);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestHostileSqlTest, "UnrealExtendedSQL.Stress.Guest.HostileRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestHostileSqlTest::RunTest(const FString&)
{
	// The same damage in front of the worker and SQLite. A body that is legal on the wire can still break the compiled layout.
	using namespace ESQL::WireStress;
	int32 Seed = 11, Scale = 1;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	auto Policy = MakeShared<FESQLPolicy>();
	if (!TestTrue(TEXT("Compile the hostile rows policy"), Policy->Compile(
		TEXT("CREATE TABLE stock(id ANY PRIMARY KEY,amount INTEGER,price REAL,label TEXT,data BLOB) STRICT;"),
		{TEXT(R"({"table":"stock","version":1,"key":["id"],"columns":["id","amount","price","label","data"],"audience":{"kind":"everyone"},
			"column_audiences":{"amount":"everyone","price":"everyone","label":"everyone","data":"everyone"},
			"json_columns":[],"fields":[],"branch_limits":[]})")}).IsSuccess())) return false;
	const auto Conforms = [](const FRows& Rows)
	{
		for (const auto& Item : Rows)
		{
			const auto& Row = Item.second;
			static constexpr EESQLType Types[] = {EESQLType::Null, EESQLType::Integer, EESQLType::Real, EESQLType::Text, EESQLType::Blob};
			if (Row.Table != "stock" || Row.Key.Num() != 1 || Row.Values.Num() != 5 || !(Row.Shown & 1)) return false;
			std::string Key, Cell;
			Spell(Key, Row.Key[0], false);
			Spell(Cell, Row.Values[0], false);
			if (Key != Cell) return false;
			for (int32 I = 1; I < 5; ++I)
				if (Row.Values[I].Type != EESQLType::Null && Row.Values[I].Type != Types[I]) return false;
		}
		return true;
	};
	FMaker Maker;
	Maker.Random.Initialize(Seed);
	FESQLGuest Guest;
	ON_SCOPE_EXIT { Guest.Forget(); };
	if (!TestTrue(TEXT("Open the hostile rows guest"), Guest.Replica.Open(Policy).IsSuccess())) return false;
	const auto Session = Guest.Replica.Session();
	int32 Accepted = 0, Refused = 0;
	TArray<uint8> Other;
	const auto Deliver = [&](const TArray<uint8>& Body, bool bFull)
	{
		TArray<uint8> Receipt, Reply;
		bool bOk = false;
		for (const auto& Packet : Pack(Body, bFull, Guest.Receiver.Stream() + 1, bFull ? 1 : Guest.Receiver.Applied() + 1))
			Guest.Receiver.ReceiveReplica(Packet, Guest.Replica, Receipt, Reply);
		for (const double Until = FPlatformTime::Seconds() + 20; Guest.Receiver.PendingReplica() && FPlatformTime::Seconds() < Until; FPlatformProcess::YieldThread())
			bOk = Guest.Receiver.PumpReplica(Guest.Replica, Reply);
		return bOk;
	};
	if (!TestTrue(TEXT("Join with an empty baseline"), Deliver({0, 0, 0, 0}, true))) return false;
	for (int32 Step = 0; Step < 6000 * Scale; ++Step)
	{
		const auto Prior = Guest.Receiver.Rows();
		FESQLProjection Next = Prior;
		for (int32 I = Next.Num() - 1; I >= 0; --I)
			if (Maker.Roll(8) == 0) Next.RemoveAt(I);
			else if (Maker.Roll(3) == 0) Next[I].Values[1] = FESQLValue::Integer(Maker.Roll(100));
		const int32 Id = Maker.Roll(12);
		if (!Next.ContainsByPredicate([&](const auto& Row){ return Row.Values[0] == FESQLValue::Integer(Id) || Row.Values[0] == FESQLValue::Real(Id); }))
		{
			auto& Row = Next.AddDefaulted_GetRef();
			Row.Table = TEXT("stock");
			Row.Key.Parts = {FESQLValue::Integer(Id)};
			Row.Values = {Row.Key.Parts[0], FESQLValue::Integer(Step), FESQLValue::Real(Step * 0.5), FESQLValue::Text(TEXT("box")), FESQLValue::Blob({1, 2})};
			Row.Shown = 31;
		}
		// Let a scratch sender encode the step, then damage most of them.
		FESQLStreamServer Server;
		FESQLStreamClient Scratch;
		TArray<uint8> Body, Ignored;
		bool bFull = true;
		if (!Server.Begin(TEXT("wire"), Prior) || !Send(Server, &Scratch, Ignored, bFull) ||
			!(Maker.Roll(4) ? Server.Publish(Next) : Server.Begin(TEXT("full"), Next)) || !Send(Server, nullptr, Body, bFull)) return false;
		if (Body.IsEmpty()) continue;
		const auto Clean = Body;
		if (Maker.Roll(4)) for (int32 J = Maker.Roll(3); J >= 0; --J) Maker.Damage(Body, Other);
		Other = Clean;
		if (Body.Num() < 4) continue;
		FRows Expected = From(Prior);
		const std::string Before = Spelled(Expected);
		const bool bValid = Read(Body, bFull, Expected) && Conforms(Expected);
		const int64 Revision = Session->GetRevision();
		// A refused baseline leaves its rows visible but no batch to build on.
		if (!bFull && !Guest.Receiver.Applied()) continue;
		const bool bOk = Deliver(Body, bFull);
		(bValid ? Accepted : Refused)++;
		TArray<FESQLTableImage> Images;
		std::string Stored, Wanted;
		std::map<std::string, std::string> Sorted;
		Session->CaptureResidents({TEXT("stock")}, Images);
		for (const auto& Row : Images[0].Rows)
		{
			std::string Text;
			for (const auto& Cell : Row) Spell(Text, Cell.Type == EESQLType::Real && Cell.RealValue == 0 ? FESQLValue::Real(0) : Cell, false);
			Sorted[Identity("stock", {Row[0]})] = Text;
		}
		for (const auto& Item : Sorted) Stored += Item.second;
		for (const auto& Item : bValid ? Expected : From(Prior))
		{
			for (const auto& Cell : Item.second.Values) Spell(Wanted, Cell.Type == EESQLType::Real && Cell.RealValue == 0 ? FESQLValue::Real(0) : Cell, false);
			Spell(Wanted, FESQLValue::Integer(int64(Item.second.Shown)), false);
		}
		if (bOk == bValid && Stored == Wanted && Spelled(From(Guest.Receiver.Rows())) == (bValid ? Spelled(Expected) : Before) &&
			(bValid || Session->GetRevision() == Revision) && Session->IsOpen()) continue;
		AddError(FString::Printf(TEXT("Seed %d step %d. Expected %s, the guest applied %d. Body %s"), Seed, Step, bValid ? TEXT("valid") : TEXT("invalid"), bOk,
			*BytesToHex(Body.GetData(), FMath::Min(Body.Num(), 400))));
		return false;
	}
	AddInfo(FString::Printf(TEXT("%d transactions applied and %d refused."), Accepted, Refused));
	return TestTrue(TEXT("Both outcomes reached SQLite"), Accepted > 500 && Refused > 500);
}
#endif
