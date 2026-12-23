// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLChannel.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "Engine/World.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Tests/AutomationCommon.h"

// Map changes and lost actors at any moment, and game code that ends its own session from inside a watcher,
// an answer or the packet hook. The guest must survive all of it and end on the newest rows.
namespace ESQL::GuestTravel
{
	struct FTrip
	{
		FAutomationTestBase& Test;
		FRandomStream Random;
		TSharedRef<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
		FTestWorldWrapper Wrapper;
		TSharedRef<FESQLGuest> Guest = MakeShared<FESQLGuest>();
		FESQLStreamServer Host;
		FESQLProjection Rows;
		TWeakObjectPtr<AESQLChannel> Channel, Previous;
		TWeakPtr<FESQLSession> Watched;
		TArray<TArray<uint8>> Down;
		int64 OldStream = 0, OldBatch = 0, Epoch = 1;
		int32 Step = 0, Seed = 0, Actors = 0, Events = 0, Attacks = 0, Next = 0;
		bool bLive = false, bAttack = false;

		FTrip(FAutomationTestBase& InTest, int32 InSeed) : Test(InTest), Random(InSeed), Seed(InSeed) {}
		~FTrip()
		{
			bAttack = false;
			AActor::ProcessEventDelegate.Unbind();
			Guest->InspectReceived = {};
			Guest->Forget();
			if (Wrapper.GetTestWorld()) Wrapper.DestroyTestWorld(true);
		}

		bool Fail(const TCHAR* Reason)
		{
			Test.AddError(FString::Printf(TEXT("Seed %d step %d. %s Guest error '%s'."), Seed, Step, Reason, *Guest->Error));
			return false;
		}

		bool Start()
		{
			if (!Policy->Compile(TEXT("CREATE TABLE stock(id INTEGER PRIMARY KEY,amount INTEGER,note TEXT) STRICT;"),
				{TEXT(R"({"table":"stock","version":1,"key":["id"],"columns":["id","amount","note"],"audience":{"kind":"everyone"},
					"column_audiences":{"amount":"everyone","note":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})")}).IsSuccess() ||
				!Wrapper.CreateTestWorld(EWorldType::Game) || !Wrapper.BeginPlayInTestWorld()) return Fail(TEXT("No test world."));
			// A standalone world absorbs the server calls of a proxy. This is the host's end of them.
			AActor::ProcessEventDelegate.BindLambda([this](AActor* Actor, UFunction* Function, void* Parameters)
			{
				if (!Actor->IsA<AESQLChannel>() || !Function->HasAnyFunctionFlags(FUNC_NetServer)) return false;
				if (Actor != Channel.Get()) return true;
				if (Function->GetFName() == TEXT("ServerHello"))
				{
					OldStream = *FindFProperty<FInt64Property>(Function, TEXT("OldStream"))->ContainerPtrToValuePtr<int64>(Parameters);
					OldBatch = *FindFProperty<FInt64Property>(Function, TEXT("OldBatch"))->ContainerPtrToValuePtr<int64>(Parameters);
				}
				else if (Function->GetFName() == TEXT("ServerReceipt") && !Host.Acknowledge(*static_cast<TArray<uint8>*>(Parameters))) bLive = false;
				return true;
			});
			Guest->InspectReceived = [this](const TArray<uint8>&) { Attack(); };
			return true;
		}

		void Attack()
		{
			++Events;
			if (!bAttack) return;
			switch (Random.RandHelper(60))
			{
			case 0: if (Channel.IsValid()) Channel->Destroy(); break;
			case 1: Guest->Forget(); break;
			case 2: if (const auto Session = Guest->Replica.Session()) Session->Close(); break;
			case 3: Guest->Disconnect(); break;
			case 4: Connect(); return;
			case 5: Ask(); return;
			default: return;
			}
			++Attacks;
			bLive = false;
		}

		void Ask()
		{
			const auto Session = Guest->Replica.Session();
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT count(*) FROM stock");
			if (Session) Session->Read(MoveTemp(Query), [this](FESQLResult Result) { if (Result.Status != EESQLStatus::Busy) Attack(); });
		}

		void Change()
		{
			for (int32 I = 1 + Random.RandHelper(4); I > 0; --I)
			{
				if (Rows.Num() > 40 || (Rows.Num() && Random.RandHelper(3) == 0)) Rows.RemoveAt(Random.RandHelper(Rows.Num()));
				else if (Rows.Num() && Random.RandHelper(2)) Rows[Random.RandHelper(Rows.Num())].Values[1] = FESQLValue::Integer(++Next);
				else
				{
					auto& Row = Rows.AddDefaulted_GetRef();
					Row.Table = TEXT("stock");
					Row.Key.Parts = {FESQLValue::Integer(++Next)};
					// Some rows need several fragments.
					Row.Values = {Row.Key.Parts[0], FESQLValue::Integer(0), FESQLValue::Text(FString::ChrN(Random.RandHelper(6) ? 3 : 5000, TEXT('n')))};
					Row.Shown = 7;
				}
			}
		}

		void Connect()
		{
			// During travel the old actor may outlive the new one for some frames.
			if (Previous.IsValid()) Previous->Destroy();
			Previous = Channel;
			if (Previous.IsValid() && Random.RandHelper(2)) Previous->Destroy();
			Channel = Wrapper.GetTestWorld()->SpawnActor<AESQLChannel>();
			Channel->SetRole(ROLE_AutonomousProxy);
			++Actors;
			Down.Reset();
			if (Random.RandHelper(8) == 0) ++Epoch;
			const auto Bound = Channel;
			if (!Bound->BindGuest(Guest, {Policy->Fingerprint, TEXT("commands"), TEXT("catalog"), TEXT("packs")}, Policy)) return;
			const FString Scope = LexToString(Epoch);
			if (!Host.Begin(Scope, Rows, OldStream, OldBatch, Random.RandHelper(5) ? 1 : 61)) return;
			struct { FString Problem, World{TEXT("trip")}; int64 Epoch; } Welcome;
			Welcome.Epoch = Epoch;
			Bound->ProcessEvent(Bound->FindFunctionChecked(TEXT("ClientWelcome")), &Welcome);
			if (Channel != Bound || !Bound->Ready()) return;
			bLive = true;
			const auto Session = Guest->Replica.Session();
			if (Session == Watched.Pin()) return;
			Watched = Session;
			Session->WatchTable(TEXT("stock"), [this](int64, TConstArrayView<FESQLDelta>) { Attack(); });
		}

		void Deliver(int32 Count)
		{
			for (TArray<uint8> Packet; Host.Pop(Packet);) Down.Add(Packet);
			while (Count-- > 0 && Down.Num() && Channel.IsValid())
			{
				auto Packet = Down[0];
				Down.RemoveAt(0);
				// A late call to the actor of the previous map.
				if (Previous.IsValid() && Random.RandHelper(4) == 0)
				{
					auto Late = Packet;
					Previous->ProcessEvent(Previous->FindFunctionChecked(TEXT("ClientFragment")), &Late);
				}
				if (Channel.IsValid()) Channel->ProcessEvent(Channel->FindFunctionChecked(TEXT("ClientFragment")), &Packet);
			}
		}

		bool Settle()
		{
			bAttack = false;
			for (int32 Attempt = 0; Attempt < 6; ++Attempt)
			{
				if (!bLive || !Channel.IsValid() || Attempt) Connect();
				for (int32 Frame = 0; Frame < 3000 && bLive && !Host.Idle(); ++Frame)
				{
					Deliver(100);
					Wrapper.TickTestWorld(0.016f);
					if (!Host.Idle()) FPlatformProcess::SleepNoStats(0.0005f);
				}
				if (!bLive || !Host.Idle()) continue;
				const auto Session = Guest->Replica.Session();
				TArray<FESQLTableImage> Images;
				if (!Session || !Session->CaptureResidents({TEXT("stock")}, Images) || Guest->Receiver.Stale()) return Fail(TEXT("Idle without a view."));
				if (Images[0].Rows.Num() != Rows.Num() || Guest->Receiver.Rows().Num() != Rows.Num()) return Fail(TEXT("The view has too many or too few rows."));
				for (const auto& Row : Rows)
				{
					const auto* Stored = Session->FindRow(TEXT("stock"), Row.Key);
					if (!Stored || !((*Stored)[1] == Row.Values[1]) || !((*Stored)[2] == Row.Values[2])) return Fail(TEXT("The view differs from the host."));
				}
				bAttack = true;
				return true;
			}
			return Fail(TEXT("The guest never settled."));
		}

		bool Run(int32 Steps)
		{
			if (!Start() || !Settle()) return false;
			for (Step = 1; Step <= Steps; ++Step)
			{
				if ((!bLive || !Channel.IsValid()) && Random.RandHelper(2)) Connect();
				if (Random.RandHelper(3) == 0)
				{
					Change();
					if (Host.Stream() && !Host.Publish(Rows)) return Fail(TEXT("The host refused its own rows."));
				}
				if (Random.RandHelper(6) == 0) Ask();
				if (Random.RandHelper(120) == 0) Connect();
				Deliver(Random.RandHelper(6));
				Wrapper.TickTestWorld(0.016f);
				if (Random.RandHelper(4) == 0) FPlatformProcess::SleepNoStats(0.0003f);
				if (Step % 250 == 0 && !Settle()) return false;
			}
			Test.AddInfo(FString::Printf(TEXT("Seed %d. %d steps, %d actors, %d callbacks, %d of them ended the session or its actor."), Seed, Steps, Actors, Events, Attacks));
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressGuestTravelTest, "UnrealExtendedSQL.Stress.Guest.Travel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressGuestTravelTest::RunTest(const FString&)
{
	int32 Seed = 77, Scale = 1;
	FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Seed);
	FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Scale);
	for (int32 I = 0; I < 3 * Scale; ++I)
	{
		ESQL::GuestTravel::FTrip Trip(*this, Seed + I);
		if (!Trip.Run(1500)) return false;
	}
	return true;
}
#endif
