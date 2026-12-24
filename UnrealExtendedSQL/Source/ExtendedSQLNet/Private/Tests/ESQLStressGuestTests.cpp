// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLChannel.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "IncludeSQLite.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"

#include <map>
#include <string>
#include <vector>

// Random co-op sessions against an independent expected state. A guest may only ever show a cut
// that the host published, never go back to an older one, and must end on the newest.
namespace ESQL::GuestStress
{
	struct FRun
	{
		int32 Seed = 23122026;
		int32 Scale = 1;
		FRun()
		{
			FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
			FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
			Scale = FMath::Clamp(Scale, 1, 1000);
		}
	};

	// Rows spelled as bytes. The plugin's own equality never decides a comparison here.
	using FImage = std::map<std::string, std::string>;

	static void Spell(std::string& Out, const FESQLValue& Value, bool bKey = false)
	{
		char Text[40];
		switch (Value.Type)
		{
		case EESQLType::Integer:
			FCStringAnsi::Snprintf(Text, sizeof(Text), "i%lld;", Value.IntegerValue);
			break;
		case EESQLType::Real:
		{
			// SQLite may drop the sign of zero, and an integral REAL key is the same key as the INTEGER.
			const double Number = Value.RealValue == 0 ? 0 : Value.RealValue;
			uint64 Bits;
			FMemory::Memcpy(&Bits, &Number, sizeof(Bits));
			if (bKey && Number >= -9223372036854775808.0 && Number < 9223372036854775808.0 && double(int64(Number)) == Number)
				FCStringAnsi::Snprintf(Text, sizeof(Text), "i%lld;", int64(Number));
			else FCStringAnsi::Snprintf(Text, sizeof(Text), "r%016llx;", Bits);
			break;
		}
		case EESQLType::Text:
		{
			const FTCHARToUTF8 Bytes(*Value.TextValue, Value.TextValue.Len());
			Out += "t" + std::to_string(Bytes.Length()) + ":";
			Out.append(Bytes.Get(), Bytes.Length());
			Out += ";";
			return;
		}
		case EESQLType::Blob:
			Out += "b" + std::to_string(Value.BlobValue.Num()) + ":";
			Out.append(reinterpret_cast<const char*>(Value.BlobValue.GetData()), Value.BlobValue.Num());
			Out += ";";
			return;
		default: Out += "n;"; return;
		}
		Out += Text;
	}

	static std::string Identity(const FString& Table, const TArray<FESQLValue>& Key)
	{
		std::string Out = std::string(TCHAR_TO_UTF8(*Table)) + "/";
		for (const auto& Part : Key) Spell(Out, Part, true);
		return Out;
	}

	static std::string Body(TConstArrayView<FESQLValue> Values, int64 Shown)
	{
		std::string Out;
		for (const auto& Value : Values) Spell(Out, Value);
		return Out + "|" + std::to_string(Shown);
	}

	static bool ImageOf(const FESQLProjection& Rows, FImage& Out)
	{
		Out.clear();
		for (const auto& Row : Rows)
			if (!Out.emplace(Identity(Row.Table, Row.Key.Parts), Body(Row.Values, int64(Row.Shown))).second) return false;
		return true;
	}

	static bool AddStored(const FString& Table, const TArray<FESQLValue>& Row, const TArray<int32>& Keys, FImage& Out)
	{
		TArray<FESQLValue> Key;
		for (int32 Index : Keys) Key.Add(Row[Index]);
		return Row.Last().Type == EESQLType::Integer &&
			Out.emplace(Identity(Table, Key), Body(MakeArrayView(Row).LeftChop(1), Row.Last().IntegerValue)).second;
	}

	struct FTable
	{
		FString Name;
		TArray<int32> Keys;
	};

	// Alpha has keys of every storage class. Beta has a composite key and gamma a REAL one.
	static const TArray<FTable>& Tables()
	{
		static const TArray<FTable> All{{TEXT("alpha"), {1}}, {TEXT("beta"), {0, 1}}, {TEXT("gamma"), {0}}};
		return All;
	}

	static TSharedRef<FESQLPolicy> MakePolicy(FAutomationTestBase& Test, bool bMany, bool bRefuse)
	{
		auto Policy = MakeShared<FESQLPolicy>();
		FString Schema = TEXT("CREATE TABLE alpha(amount INTEGER,id ANY PRIMARY KEY,price REAL,label TEXT,data BLOB,extra ANY) STRICT;")
			TEXT("CREATE INDEX alpha_label ON alpha(label);");
		TArray<FString> Rules{TEXT(R"({"table":"alpha","version":1,"key":["id"],"columns":["amount","id","price","label","data","extra"],
			"audience":{"kind":"everyone"},"column_audiences":{"amount":"everyone","price":"everyone","label":"everyone",
			"data":"everyone","extra":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})")};
		if (bMany)
		{
			Schema += TEXT("CREATE TABLE beta(owner TEXT,slot INTEGER,item ANY,PRIMARY KEY(owner,slot)) STRICT;")
				TEXT("CREATE TABLE gamma(at REAL PRIMARY KEY,note TEXT) STRICT;");
			Rules.Add(TEXT(R"({"table":"beta","version":1,"key":["owner","slot"],"columns":["owner","slot","item"],
				"audience":{"kind":"everyone"},"column_audiences":{"item":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})"));
			Rules.Add(TEXT(R"({"table":"gamma","version":1,"key":["at"],"columns":["at","note"],
				"audience":{"kind":"everyone"},"column_audiences":{"note":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})"));
		}
		const auto Result = Policy->Compile(Schema, Rules);
		if (!Result.IsSuccess()) Test.AddError(TEXT("Compile the stress policy. ") + Result.Message);
		// A project trigger makes SQLite refuse one value late in the transaction.
		if (bRefuse)
			Policy->GuestSchema += TEXT("CREATE TRIGGER refuse BEFORE INSERT ON alpha WHEN NEW.amount=666 BEGIN SELECT RAISE(ABORT,'no'); END;");
		return Policy;
	}

	struct FHost
	{
		FRandomStream Random;
		bool bMany = false, bRefuse = false;
		int32 Target = 20;
		int64 Counter = 0;
		FESQLProjection Rows;

		int32 Roll(int32 Count) { return Random.RandHelper(Count); }

		FESQLValue Cell(int32 Type, bool bAny = false)
		{
			if (Roll(8) == 0) return FESQLValue::Null();
			switch (Type)
			{
			case 0:
			{
				static constexpr int64 Edges[] = {0, 1, -1, 63, 64, -64, -65, 8191, 8192, MAX_int32, MIN_int64, MAX_int64, 1LL << 53};
				if (bRefuse && Roll(30) == 0) return FESQLValue::Integer(666);
				return FESQLValue::Integer(Roll(2) ? Edges[Roll(UE_ARRAY_COUNT(Edges))] : Roll(1000));
			}
			case 1:
			{
				// A REAL column drops the sign of zero. Only an ANY column would keep it, so leave it out there.
				static constexpr double Edges[] = {-0.0, 0.0, 1.0, -1.0, 0.5, 1e300, -1e-300, 5e-324, 9007199254740993.0, 1e18};
				return FESQLValue::Real(Edges[Roll(UE_ARRAY_COUNT(Edges) - bAny) + bAny]);
			}
			case 2:
			{
				static const TCHAR* Edges[] = {TEXT(""), TEXT("a"), TEXT("A"), TEXT("0"), TEXT("1.0"), TEXT("\u00e9"), TEXT("\u03a9\u4e16"),
					TEXT("line\nbreak"), TEXT("it's"), TEXT("\U0001F600")};
				if (Roll(40) == 0) return FESQLValue::Text(FString::ChrN(1 + Roll(9000), TEXT('a') + Roll(26)));
				return FESQLValue::Text(Edges[Roll(UE_ARRAY_COUNT(Edges))]);
			}
			case 3:
			{
				TArray<uint8> Bytes;
				Bytes.Init(uint8(Roll(256)), Roll(4) ? Roll(4) : Roll(600));
				return FESQLValue::Blob(MoveTemp(Bytes));
			}
			default: return Cell(Roll(4), true);
			}
		}

		// The number alone decides the identity. An integral key may switch its storage class later.
		FESQLValue AlphaKey(int32 Number)
		{
			switch (Number % 4)
			{
			case 0: return FESQLValue::Integer(Number);
			case 1: return Roll(2) ? FESQLValue::Integer(Number) : FESQLValue::Real(Number);
			case 2: return FESQLValue::Text(FString::Printf(TEXT("k%d"), Number));
			default: return FESQLValue::Blob({uint8(Number), uint8(Number >> 8)});
			}
		}

		FESQLProjectedRow Fresh(int32 Table, int32 Number)
		{
			FESQLProjectedRow Row;
			Row.Table = Tables()[Table].Name;
			if (Table == 0)
			{
				Row.Key.Parts = {AlphaKey(Number)};
				Row.Values = {Cell(0), Row.Key.Parts[0], Cell(1), Cell(2), Cell(3), FESQLValue::Integer(++Counter)};
			}
			else if (Table == 1)
			{
				Row.Key.Parts = {FESQLValue::Text(Number % 3 ? TEXT("ada") : TEXT("Ada")), FESQLValue::Integer(Number)};
				Row.Values = {Row.Key.Parts[0], Row.Key.Parts[1], Cell(4)};
			}
			else
			{
				Row.Key.Parts = {FESQLValue::Real(Number * 0.5)};
				Row.Values = {Row.Key.Parts[0], Cell(2)};
			}
			Row.Shown = (uint64(1) << Row.Values.Num()) - 1;
			if (Roll(5) == 0) Withhold(Row);
			return Row;
		}

		static bool IsKey(const FESQLProjectedRow& Row, int32 Column)
		{
			return Tables().FindByPredicate([&](const FTable& T){ return T.Name == Row.Table; })->Keys.Contains(Column);
		}

		void Withhold(FESQLProjectedRow& Row)
		{
			const int32 Column = Roll(Row.Values.Num());
			if (IsKey(Row, Column)) return;
			if (Row.Shown & (uint64(1) << Column))
			{
				Row.Shown &= ~(uint64(1) << Column);
				Row.Values[Column] = FESQLValue::Null();
			}
			else Row.Shown |= uint64(1) << Column;
		}

		void Edit(FESQLProjectedRow& Row)
		{
			const int32 Column = Roll(Row.Values.Num());
			if (IsKey(Row, Column) || !(Row.Shown & (uint64(1) << Column))) return;
			static constexpr int32 Types[3][6] = {{0, 0, 1, 2, 3, 4}, {2, 0, 4, 0, 0, 0}, {1, 2, 0, 0, 0, 0}};
			const int32 Table = Tables().IndexOfByPredicate([&](const FTable& T){ return T.Name == Row.Table; });
			Row.Values[Column] = Cell(Types[Table][Column]);
		}

		void Add(int32 Count)
		{
			FImage Used;
			ImageOf(Rows, Used);
			for (int32 I = 0; I < Count; ++I)
			{
				auto Row = Fresh(bMany ? Roll(3) : 0, Roll(3 * Target));
				if (Used.emplace(Identity(Row.Table, Row.Key.Parts), "").second) Rows.Add(MoveTemp(Row));
			}
		}

		void Mutate()
		{
			if (Rows.Num() < Target * 3 / 4) return Add(Target);
			// Large tables mostly see the rewrites that have a path of their own in the guest.
			switch (Target >= 256 && Roll(2) ? 3 : Roll(16))
			{
			case 0: return;
			case 1: return Add(1 + Roll(5));
			case 2: for (int32 I = 1 + Roll(5); I > 0 && Rows.Num(); --I) Rows.RemoveAt(Roll(Rows.Num())); return;
			case 3:
			case 4:
			case 5:
			{
				// Every row, every row but one, or most rows change their payload.
				const int32 Kind = Roll(3);
				const int32 Keep = Kind == 1 ? Roll(Rows.Num()) : INDEX_NONE;
				for (int32 I = 0; I < Rows.Num(); ++I)
				{
					auto& Row = Rows[I];
					if (I == Keep || (Kind == 2 && Roll(4) == 0)) continue;
					const int32 Last = Row.Values.Num() - 1;
					if (Row.Table == TEXT("gamma")) Row.Values[Last] = FESQLValue::Text(LexToString(++Counter));
					else Row.Values[Last] = FESQLValue::Integer(++Counter);
					Row.Shown |= uint64(1) << Last;
				}
				return;
			}
			case 6: for (int32 I = 1 + Roll(4); I > 0; --I) Withhold(Rows[Roll(Rows.Num())]); return;
			case 7: for (auto& Row : Rows) Withhold(Row); return;
			case 8: for (int32 I = Roll(Rows.Num()); I >= 0; --I) Rows.Swap(Roll(Rows.Num()), Roll(Rows.Num())); return;
			case 9:
				// The same key in another storage class.
				for (auto& Row : Rows)
				{
					auto& Part = Row.Key.Parts[0];
					if (Row.Table != TEXT("alpha") || Roll(3) || (Part.Type != EESQLType::Integer && Part.Type != EESQLType::Real)) continue;
					Part = Part.Type == EESQLType::Integer ? FESQLValue::Real(double(Part.IntegerValue)) : FESQLValue::Integer(int64(Part.RealValue));
					Row.Values[1] = Part;
				}
				return;
			case 10: if (Roll(6) == 0) Rows.Reset(); return;
			case 11: Rows.SetNum(FMath::Max(1, Rows.Num() - Roll(Roll(4) ? 9 : Rows.Num()))); return;
			default: for (int32 I = 1 + Roll(6); I > 0; --I) Edit(Rows[Roll(Rows.Num())]); return;
			}
		}
	};

	struct FShadow
	{
		int64 Handle = 0;
		std::string Prefix;
		FImage Rows;
	};

	// A pinned view has to survive every later cut, and the session itself.
	struct FPin
	{
		TSharedPtr<const FESQLResidentCut> Cut;
		FImage Rows;
	};

	struct FMatch
	{
		FAutomationTestBase& Test;
		FString Label;
		TSharedRef<FESQLPolicy> Policy;
		FHost Host;
		FESQLStreamServer Server;
		FESQLGuest Guest;
		TArray<TArray<uint8>> Down, Up, Old;
		std::vector<FImage> Cuts;
		size_t Reached = 0;
		FImage Visible;
		TArray<TSharedPtr<FShadow>> Shadows;
		TArray<FPin> Pins;
		int32 Step = 0, World = 0, Applies = 0, Refusals = 0, Reconnects = 0, Answers = 0;
		bool bFailed = false, bStarve = false;

		FMatch(FAutomationTestBase& InTest, const TCHAR* InLabel, int32 Seed, int32 Target, bool bMany, bool bRefuse)
			: Test(InTest), Label(FString::Printf(TEXT("%s seed %d"), InLabel, Seed)), Policy(MakePolicy(InTest, bMany, bRefuse))
		{
			Host.Random.Initialize(Seed);
			Host.bMany = bMany;
			Host.bRefuse = bRefuse;
			Host.Target = Target;
		}
		~FMatch()
		{
			Relieve();
			Guest.Forget();
		}

		// Any statement of the transaction may run out of memory. SQLite reports it like every other failure.
		void Starve()
		{
			if (bStarve && Host.Roll(2)) sqlite3_hard_heap_limit64(sqlite3_memory_used() + Host.Roll(Host.Roll(2) ? 20000 : 400000));
		}
		void Relieve()
		{
			if (!bStarve) return;
			sqlite3_hard_heap_limit64(0);
			sqlite3_soft_heap_limit64(0);
		}

		bool Fail(const FString& Reason)
		{
			if (!bFailed) Test.AddError(FString::Printf(TEXT("%s step %d. %s"), *Label, Step, *Reason));
			bFailed = true;
			return false;
		}
		bool Check(bool bCondition, const TCHAR* Reason) { return bCondition || Fail(Reason); }

		TArray<FString> Names() const
		{
			TArray<FString> Out;
			for (const auto& Table : Tables()) if (Host.bMany || Out.IsEmpty()) Out.Add(Table.Name);
			return Out;
		}

		bool Resident(FImage& Out)
		{
			Out.clear();
			TArray<FESQLTableImage> Images;
			const auto Session = Guest.Replica.Session();
			if (!Session || !Session->CaptureResidents(Names(), Images)) return false;
			int64 Bytes = 0;
			for (int32 I = 0; I < Images.Num(); ++I)
				for (const auto& Row : Images[I].Rows)
				{
					Bytes += ESQLResidentCost(Row, Tables()[I].Keys.Num(), 0);
					if (!AddStored(Images[I].Table, Row, Tables()[I].Keys, Out)) return false;
				}
			return Bytes == Session->ResidentBytes();
		}

		// The rows SQLite holds, read through the public API in pages.
		bool Stored(FImage& Out)
		{
			Out.clear();
			const auto Session = Guest.Replica.Session();
			for (int32 T = 0; T < Names().Num(); ++T)
				for (int32 Page = 0;;)
				{
					FESQLStatement Query;
					Query.Sql = FString::Printf(TEXT("SELECT * FROM %s LIMIT 128 OFFSET %d"), *Tables()[T].Name, Page * 128);
					TOptional<FESQLResult> Answer;
					Session->Read(MoveTemp(Query), [&](FESQLResult Result){ Answer = MoveTemp(Result); });
					for (const double Until = FPlatformTime::Seconds() + 20; !Answer && FPlatformTime::Seconds() < Until; FPlatformProcess::YieldThread())
						Session->Update();
					if (!Answer) { Session->Close(); return false; }
					// A loaded PC can use up the wall-clock allowance of a read.
					if (Answer->Status == EESQLStatus::TimedOut) continue;
					if (!Answer->IsSuccess()) return false;
					for (const auto& Row : Answer->Rows)
						if (!AddStored(Tables()[T].Name, Row, Tables()[T].Keys, Out)) return false;
					if (Answer->Rows.Num() < 128) break;
					++Page;
				}
			return true;
		}

		static FImage Part(const FImage& All, const std::string& Prefix)
		{
			if (Prefix.empty()) return All;
			FImage Out;
			for (const auto& Item : All) if (Item.first.compare(0, Prefix.size(), Prefix) == 0) Out.insert(Item);
			return Out;
		}

		void Watch()
		{
			const auto Session = Guest.Replica.Session();
			if (!Session) return;
			auto Shadow = MakeShared<FShadow>();
			const FString Table = Names()[Host.Roll(Names().Num())];
			const auto& Rows = Guest.Receiver.Rows();
			const int32 Kind = Host.Roll(4);
			const bool bRow = Kind == 0 && Rows.Num();
			const auto Apply = [this, Raw = &Shadow.Get(), bRow](int64 Revision, TConstArrayView<FESQLDelta> Changes)
			{
				Check(IsInGameThread() && Revision == Guest.Replica.Session()->GetRevision(), TEXT("A watcher ran at another revision."));
				Check(bRow ? Changes.Num() == 1 : Changes.Num() > 0, TEXT("A watcher got a wrong number of changes."));
				for (const auto& Delta : Changes)
				{
					const std::string Id = Identity(Delta.Table, Delta.Key);
					const auto Known = Raw->Rows.find(Id);
					const auto Spelled = [](const TArray<FESQLValue>& Row) { return Body(MakeArrayView(Row).LeftChop(1), Row.Last().IntegerValue); };
					Check(Delta.Before.IsEmpty() ? Known == Raw->Rows.end() : Known != Raw->Rows.end() && Known->second == Spelled(Delta.Before),
						TEXT("A watcher got a before image that it never saw."));
					uint64 Mask = 0;
					for (int32 I = 0; I < FMath::Max(Delta.Before.Num(), Delta.After.Num()); ++I)
					{
						std::string A, B;
						if (Delta.Before.IsValidIndex(I)) Spell(A, Delta.Before[I]);
						if (Delta.After.IsValidIndex(I)) Spell(B, Delta.After[I]);
						if (A != B) Mask |= uint64(1) << I;
					}
					Check(Mask != 0 && Mask == Delta.Mask, TEXT("A watcher got a wrong column mask."));
					if (Delta.After.IsEmpty()) Raw->Rows.erase(Id);
					else Raw->Rows[Id] = Spelled(Delta.After);
				}
			};
			if (bRow)
			{
				const auto& Row = Rows[Host.Roll(Rows.Num())];
				Shadow->Prefix = Identity(Row.Table, Row.Key.Parts);
				Shadow->Handle = Session->WatchRow(Row.Table, Row.Key, Apply);
			}
			else if (Kind == 1) Shadow->Handle = Session->WatchAll(Apply);
			else
			{
				Shadow->Prefix = std::string(TCHAR_TO_UTF8(*Table)) + "/";
				Shadow->Handle = Session->WatchTable(Table, Apply);
			}
			Shadow->Rows = Part(Visible, Shadow->Prefix);
			if (Check(Shadow->Handle != 0, TEXT("A watcher was refused."))) Shadows.Add(Shadow);
		}

		bool Pinned(const FPin& Pin)
		{
			FImage Rows;
			for (const auto& Table : Tables())
				if (const auto* View = Pin.Cut->Pinned.Find(Table.Name))
					for (const auto& Bucket : (*View)->Buckets)
						if (Bucket)
							for (const auto& Item : *Bucket)
								if (!AddStored(Table.Name, Item.Value, Table.Keys, Rows)) return false;
			return Rows == Pin.Rows;
		}

		// Nothing that the game can see may move while a transfer or a worker is unfinished.
		bool Unchanged()
		{
			FImage Now, Wire;
			return Check(Resident(Now) && Now == Visible, TEXT("Resident rows moved before publication.")) &&
				Check(ImageOf(Guest.Receiver.Rows(), Wire) && Wire == Visible, TEXT("Receiver rows moved before publication."));
		}

		bool Published(int64 Before)
		{
			++Applies;
			FImage Wire, Now;
			if (!Check(ImageOf(Guest.Receiver.Rows(), Wire), TEXT("The receiver holds a key twice."))) return false;
			size_t Found = Reached;
			while (Found < Cuts.size() && Cuts[Found] != Wire) ++Found;
			if (!Check(Found < Cuts.size(), TEXT("The guest shows a state that the host never published, or an older one."))) return false;
			while (Reached < Found) Cuts[Reached++].clear();
			if (!Check(Resident(Now) && Now == Wire, TEXT("Resident rows or their cost differ from the published cut."))) return false;
			const int64 Revision = Guest.Replica.Session()->GetRevision();
			if (!Check(Revision == Before + int64(Wire != Visible), TEXT("The revision does not count changed cuts."))) return false;
			const int32 Capacity = Guest.Replica.Session()->GetHistoryCapacity();
			if (Capacity && Wire != Visible)
			{
				int32 Changed = 0, Recorded = 0;
				for (const auto& Item : Wire) { const auto Was = Visible.find(Item.first); Changed += Was == Visible.end() || Was->second != Item.second; }
				for (const auto& Item : Visible) Changed += Wire.find(Item.first) == Wire.end();
				for (const auto& Entry : Guest.Replica.Session()->GetHistory(Capacity)) Recorded += Entry.Revision == Revision;
				// The byte limit of the ring may drop some of a very large cut.
				if (!Check(Recorded == FMath::Min(Changed, Capacity) || Changed > 1000, TEXT("The history does not hold the latest changes."))) return false;
			}
			Visible = MoveTemp(Wire);
			for (const auto& Shadow : Shadows)
				if (!Check(Shadow->Rows == Part(Visible, Shadow->Prefix), TEXT("A watcher missed or invented a change."))) return false;
			if (Host.Roll(Visible.size() > 400 ? 6 : 12) == 0)
				if (!Check(Stored(Now) && Now == Visible, TEXT("SQLite rows differ from the published cut."))) return false;
			return !bFailed;
		}

		// Everything a game can call while the worker owns the connection.
		bool Poke()
		{
			const auto Session = Guest.Replica.Session();
			if (!Session) return true;
			const bool bPending = Guest.Receiver.PendingReplica();
			switch (Host.Roll(12))
			{
			case 0: Watch(); return !bFailed;
			case 1:
				if (Shadows.Num())
				{
					const int32 Index = Host.Roll(Shadows.Num());
					Check(Session->Unwatch(Shadows[Index]->Handle), TEXT("A watcher was lost."));
					Shadows.RemoveAt(Index);
				}
				return !bFailed;
			case 2: { static constexpr int32 Sizes[] = {0, 0, 1, 7, 300, 4096}; return Check(Session->SetHistoryCapacity(Sizes[Host.Roll(6)]), TEXT("History capacity refused.")); }
			case 3: Session->ClearHistory(); return true;
			case 4: Session->Update(); return true;
			case 5:
			{
				const bool bIdle = !Session->NumPending();
				return Check(Session->ConfigureCaches(Host.Roll(4), Host.Roll(4)) == bIdle, TEXT("Caches changed under a worker."));
			}
			case 6:
			{
				// An ordinary read may be in flight when the last fragment arrives. It still sees the old cut.
				FESQLStatement Query;
				Query.Sql = TEXT("SELECT count(*) FROM alpha");
				const int32 Before = Answers;
				Session->Read(MoveTemp(Query), [this, bPending](FESQLResult Result)
				{
					++Answers;
					if (bPending) Check(Result.Status == EESQLStatus::Busy, TEXT("A read reached the private image."));
					else Check(Result.IsSuccess() ? Result.Rows[0][0].IntegerValue == int64(Part(Visible, "alpha/").size()) : bStarve,
						TEXT("A queued read failed or saw another cut."));
				});
				return Check(!bPending || Answers == Before + 1, TEXT("A read waited behind the worker."));
			}
			case 7: return Check(!bPending || !Guest.Replica.Apply({}), TEXT("Apply ran beside the worker."));
			case 8:
			{
				const bool bBusy = Session->NumPending() != 0;
				const auto Result = Session->ReadFrame(TEXT("rows"));
				return Check(Result.IsSuccess() ? !bBusy && Result.Rows[0][0].IntegerValue == int64(Part(Visible, "alpha/").size()) :
					Result.Status == EESQLStatus::Busy, TEXT("A frame read ran beside a worker or saw another cut."));
			}
			case 9:
				return Check(!Session->NumPending() || Session->LoadContract(TEXT("SELECT 1 AS n"), TEXT("{}")).Status == EESQLStatus::Busy,
					TEXT("A contract was prepared beside a worker."));
			case 10:
				if (Pins.Num() < 4) Pins.Add({Session->PinResidents(Names()), Visible});
				else if (!Check(Pinned(Pins[Host.Roll(4)]), TEXT("A pinned view changed."))) return false;
				else Pins.RemoveAt(Host.Roll(4));
				return true;
			default: return Unchanged();
			}
		}

		bool Pump()
		{
			const int64 Before = Guest.Replica.Session()->GetRevision();
			TArray<uint8> Reply;
			Guest.Replica.Session()->Update();
			const bool bOk = Guest.Receiver.PumpReplica(Guest.Replica, Reply);
			if (Guest.Receiver.PendingReplica()) return Check(bOk && Reply.IsEmpty(), TEXT("An unfinished apply replied."));
			Relieve();
			if (!Reply.IsEmpty()) Up.Add(Reply);
			if (bOk) return Published(Before);
			++Refusals;
			if (bStarve && !Guest.Replica.Session()->IsOpen()) return (Guest.Forget(), Connect());
			return Check(Reply.Num() == 21, TEXT("A refused cut did not ask for a baseline.")) && Unchanged();
		}

		void Open()
		{
			if (Guest.Replica.Session()) return;
			Shadows.Reset();
			Visible.clear();
			auto Result = Guest.Replica.Open(Policy);
			if (Result.IsSuccess())
				Result = Guest.Replica.Session()->LoadContract(TEXT("SELECT count(*) AS n FROM alpha"), TEXT(R"({"id":"rows","version":1,
					"mode":"read","cardinality":"one","parameters":[],"columns":[{"id":"n","alias":"n","type":"int64"}],
					"budget":{"class":"frame","max_rows":1,"max_steps":1500,"fixtures":[{}]}})"));
			Check(Result.IsSuccess(), *Result.Message);
		}

		bool Connect()
		{
			Relieve();
			Down.Reset();
			Up.Reset();
			++Reconnects;
			const bool bOther = World == 0 || Host.Roll(25) == 0;
			if (bOther || Host.Roll(12) == 0) Guest.Forget();
			else Guest.Disconnect();
			if (bOther)
			{
				++World;
				Cuts.clear();
				Reached = 0;
			}
			Open();
			if (bFailed || !Unchanged()) return false;
			// The world went on while nobody was connected.
			if (Host.Roll(2)) Host.Mutate();
			FImage Image;
			ImageOf(Host.Rows, Image);
			Cuts.push_back(MoveTemp(Image));
			static constexpr double Away[] = {0, 5, 61};
			return Check(Server.Begin(FString::FromInt(World), Host.Rows, Guest.Receiver.Stream(), Guest.Receiver.Applied(), Away[Host.Roll(3)]),
				TEXT("The host refused a valid cut."));
		}

		bool Publish()
		{
			Host.Mutate();
			FImage Image;
			if (!Check(ImageOf(Host.Rows, Image), TEXT("The generator repeated a key."))) return false;
			if (Cuts.empty() || Cuts.back() != Image) Cuts.push_back(MoveTemp(Image));
			return Check(Server.Publish(Host.Rows), TEXT("The host refused a valid cut."));
		}

		bool Deliver(const TArray<uint8>& Packet, bool bGenuine)
		{
			TArray<uint8> Receipt, Reply;
			Starve();
			const bool bOk = Guest.Receiver.ReceiveReplica(Packet, Guest.Replica, Receipt, Reply);
			if (!Guest.Receiver.PendingReplica()) Relieve();
			if (!Receipt.IsEmpty()) Up.Add(Receipt);
			if (!Reply.IsEmpty()) Up.Add(Reply);
			return !bGenuine || Check(bOk && Receipt.Num() == 21, TEXT("The guest refused a genuine packet."));
		}

		bool Tick(bool bHostile)
		{
			++Step;
			const int32 Event = Host.Roll(100);
			// Usually wait for the previous cut, sometimes pile up more behind it.
			if (Event < (Server.Idle() ? 60 : 3)) return Publish();
			if (Event < (Server.Idle() ? 62 : 4)) return Connect();
			if (Event < (Server.Idle() ? 80 : 16)) return Poke();
			// Dense cuts fill several windows. Move those in larger steps.
			const int32 Burst = Host.Roll(Host.Target >= 256 ? 8 : 2) ? 64 : 1;
			if (Event % 4 == 0)
			{
				TArray<uint8> Packet;
				for (int32 I = Burst; I > 0 && Server.Pop(Packet); --I) Down.Add(Packet);
				return true;
			}
			if (Event % 4 == 1 || (Down.IsEmpty() && !Guest.Receiver.PendingReplica()))
			{
				for (int32 I = Burst; I > 0 && Up.Num(); --I)
				{
					const auto Reply = Up[0];
					Up.RemoveAt(0);
					// The host limits recovery requests. A refusal ends that connection.
					if (!Server.Acknowledge(Reply))
						return Check(bHostile || Reply[0] == 0x65, TEXT("The host refused a genuine reply.")) && Connect();
				}
				return true;
			}
			if (Guest.Receiver.PendingReplica())
			{
				if (Host.Roll(150) == 0)
				{
					Relieve();
					// A game may close the session under the stream.
					Guest.Replica.Session()->Close();
					TArray<uint8> Reply;
					return Check(!Guest.Receiver.PumpReplica(Guest.Replica, Reply) && Reply.IsEmpty() && Guest.Receiver.Rows().IsEmpty(),
						TEXT("A closed session still produced a view.")) && (Guest.Forget(), Connect());
				}
				if (Host.Roll(3) == 0) return Pump();
				for (const double Until = FPlatformTime::Seconds() + 60; Guest.Receiver.PendingReplica(); FPlatformProcess::YieldThread())
					if (!Check(FPlatformTime::Seconds() < Until, TEXT("The worker never finished.")) || !Pump()) return false;
				return true;
			}
			if (bHostile && Host.Roll(12) == 0 && Down.Num())
			{
				// A late packet of any earlier connection, a packet ahead of its turn, or a damaged one.
				const bool bLate = Host.Roll(3) == 0 && Old.Num();
				auto Packet = bLate ? Old[Host.Roll(Old.Num())] : Down[Host.Roll(Down.Num())];
				if (!bLate && Host.Roll(2)) Packet[Host.Roll(Packet.Num())] ^= uint8(1 << Host.Roll(8));
				if (!bLate && Host.Roll(6) == 0) Packet.SetNum(Host.Roll(Packet.Num()) + 1);
				if (!Deliver(Packet, false)) return false;
				return Guest.Receiver.PendingReplica() || Unchanged();
			}
			for (int32 I = Burst; I > 0 && Down.Num() && !Guest.Receiver.PendingReplica(); --I)
			{
				const auto Packet = Down[0];
				Down.RemoveAt(0);
				if (Old.Num() < 64) Old.Add(Packet);
				else Old[Host.Roll(64)] = Packet;
				if (!Deliver(Packet, !bHostile)) return false;
			}
			return true;
		}

		bool Settle()
		{
			for (int32 Attempt = 0; Attempt < 8; ++Attempt)
			{
				for (const double Until = FPlatformTime::Seconds() + 60; FPlatformTime::Seconds() < Until;)
				{
					TArray<uint8> Packet;
					while (Server.Pop(Packet)) Down.Add(Packet);
					if (Guest.Receiver.PendingReplica())
					{
						if (!Pump()) return false;
						FPlatformProcess::YieldThread();
						continue;
					}
					if (Down.IsEmpty() && Up.IsEmpty()) break;
					if (Down.Num())
					{
						Packet = Down[0];
						Down.RemoveAt(0);
						if (!Deliver(Packet, false)) return false;
					}
					bool bRefused = false;
					while (Up.Num() && !bRefused)
					{
						const auto Reply = Up[0];
						Up.RemoveAt(0);
						bRefused = !Server.Acknowledge(Reply);
					}
					if (bRefused) break;
				}
				if (Server.Idle() && !Guest.Receiver.Stale())
					return Check(Reached + 1 == Cuts.size() || Cuts.back() == Visible, TEXT("The guest settled on an older cut."));
				for (auto& Row : Host.Rows) if (Row.Table == TEXT("alpha") && Row.Values[0] == FESQLValue::Integer(666)) Row.Values[0] = FESQLValue::Integer(0);
				if (!Connect()) return false;
			}
			return Fail(TEXT("The guest never settled."));
		}

		bool Play(int32 Steps, bool bHostile)
		{
			if (!Connect()) return false;
			for (int32 I = 0; I < Steps && !bFailed; ++I)
			{
				if (!Tick(bHostile)) return false;
				if (I % 500 == 499 && !Settle()) return false;
			}
			FImage Rows;
			if (bFailed || !Settle() || !Check(Stored(Rows) && Rows == Visible, TEXT("SQLite rows differ after the last cut."))) return false;
			Test.AddInfo(FString::Printf(TEXT("%s. %d steps, %d cuts applied, %d refused, %d connections, %d reads, %d rows at the end."),
				*Label, Step, Applies, Refusals, Reconnects, Answers, int32(Visible.size())));
			return !bFailed;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestModelTest, "UnrealExtendedSQL.Stress.Guest.Model",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestModelTest::RunTest(const FString&)
{
	using namespace ESQL::GuestStress;
	const FRun Run;
	const auto Play = [&](const TCHAR* Label, int32 Steps, int32 Target, bool bMany, bool bRefuse, bool bHostile, bool bStarve = false)
	{
		const double Start = FPlatformTime::Seconds();
		for (int32 I = 0; I < Run.Scale; ++I)
		{
			FMatch Match(*this, Label, Run.Seed + I, Target, bMany, bRefuse);
			Match.bStarve = bStarve;
			if (!Match.Play(Steps, bHostile)) return false;
		}
		AddInfo(FString::Printf(TEXT("%s took %.1f s."), Label, FPlatformTime::Seconds() - Start));
		return true;
	};
	return Play(TEXT("One small table"), 9000, 12, false, false, false) &&
		Play(TEXT("Three small tables"), 9000, 24, true, false, false) &&
		Play(TEXT("Damaged packets"), 9000, 16, true, false, true) &&
		Play(TEXT("Refused rows"), 4000, 16, false, true, false) &&
		Play(TEXT("Exhausted memory"), 4000, 24, true, false, false, true) &&
		Play(TEXT("Exhausted dense memory"), 1400, 420, false, false, false, true) &&
		Play(TEXT("Dense table"), 1800, 420, false, false, false) &&
		Play(TEXT("Dense tables"), 1500, 700, true, false, false) &&
		Play(TEXT("Parallel images"), 800, 2600, false, false, false);
}
#endif
