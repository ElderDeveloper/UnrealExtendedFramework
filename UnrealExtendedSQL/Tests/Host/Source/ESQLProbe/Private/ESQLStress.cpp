// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLProbeRequest.h"

#if WITH_EDITOR

#include "ESQLHostStream.h"
#include "ESQLReplica.h"
#include "ESQLStream.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace ESQLProbe::Stress
{
	constexpr int32 Buckets = 128, Rounds = 16, SparseEdits = 32, Queued = 128;

	// Run after the guest measurements so the host comparison uses the same
	// process without changing the timing or payload of any guest operation.
	struct FHostTrial
	{
		TSharedPtr<FESQLSession> Authority;
		TSharedRef<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
		FESQLViewer Viewer;
		FESQLHostStream Sender;
		FESQLStreamClient Receiver;
		TArray<double> ActiveUs;
		double Start = 0, SyncUs = 0, WallUs = 0, WorkerUs = 0, TotalUs = 0, PeakUs = 0;
		int32 Population = 0, Checked = 0, Hidden = 0;
		bool bReady = false, bDone = false;

		bool Open(int32 Count, bool bSyncReference)
		{
			Population = Count;
			Viewer.Player = TEXT("ada");
			const FString Schema = TEXT("CREATE TABLE wallet(id INTEGER PRIMARY KEY,site INTEGER NOT NULL,")
				TEXT("credits INTEGER NOT NULL,pilot TEXT NOT NULL) STRICT;CREATE INDEX by_pilot ON wallet(pilot);");
			const FString Rule = TEXT(R"({
				"table":"wallet","version":1,"key":["id"],"columns":["id","site","credits"],
				"audience":{"kind":"everyone","owner_column":"pilot","group_columns":{}},
				"column_audiences":{"site":"everyone","credits":"owner"},"json_columns":[],"fields":[],"branch_limits":[]
			})");
			FESQLProfile Profile;
			Profile.Id = TEXT("host_stress");
			Profile.InitialSchema = Schema + FString::Printf(
				TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) ")
				TEXT("INSERT INTO wallet SELECT i,i %% 16,1000+i,CASE i %% 2 WHEN 0 THEN 'ada' ELSE 'bo' END FROM ids;"), Count);
			Profile.Resident.Add({TEXT("wallet"), {}, false});
			if (!Policy->Compile(Schema, {Rule}).IsSuccess() || !FESQLSession::Open(Profile, Authority).IsSuccess()) return false;
			if (bSyncReference)
			{
				TArray<FESQLTableImage> Images;
				FESQLProjection Rows;
				FESQLStreamServer Direct;
				const double Before = FPlatformTime::Seconds();
				if (!Authority->CaptureResidents({TEXT("wallet")}, Images) ||
					!Policy->Project(Images, Viewer, Rows).IsSuccess() || Rows.Num() != Count ||
					!Direct.Begin(TEXT("host"), Rows)) return false;
				SyncUs = (FPlatformTime::Seconds() - Before) * 1e6;
			}
			return true;
		}

		bool CheckRows(const FESQLProjection& Rows)
		{
			if (Rows.Num() != Population || Checked) return false;
			TBitArray<> Seen(false, Population);
			for (const auto& Row : Rows)
			{
				if (Row.Table != TEXT("wallet") || Row.Values.Num() != 3 || Row.Values[0].Type != EESQLType::Integer ||
					Row.Key.Parts.Num() != 1 || !(Row.Key.Parts[0] == Row.Values[0])) return false;
				const int64 Id = Row.Values[0].IntegerValue;
				if (Id < 0 || Id >= Population || Seen[int32(Id)]) return false;
				Seen[int32(Id)] = true;
				const bool bOwner = Id % 2 == 0;
				const auto Credits = bOwner ? FESQLValue::Integer(1000 + Id) : FESQLValue::Null();
				if (Row.Shown != (bOwner ? 7u : 3u) || !(Row.Values[1] == FESQLValue::Integer(Id % 16)) ||
					!(Row.Values[2] == Credits)) return false;
				++Checked;
				if (!bOwner) ++Hidden;
			}
			return Hidden == Population / 2;
		}

		bool Tick()
		{
			const double Before = FPlatformTime::Seconds();
			if (!IsInGameThread() || (Start > 0 && Before - Start > 30)) return false;
			if (!bReady)
			{
				if (Start == 0)
				{
					Start = Before;
					const auto Cut = Authority->PinResidents({TEXT("wallet")});
					if (!Cut || !Sender.Begin(TEXT("host"), Policy, Cut.ToSharedRef(), Viewer) ||
						!Sender.Pending() || Sender.Idle()) return false;
				}
				else if (!Sender.Pump()) return false;
				const double End = FPlatformTime::Seconds();
				const double Active = (End - Before) * 1e6;
				ActiveUs.Add(Active);
				TotalUs += Active;
				PeakUs = FMath::Max(PeakUs, Active);
				if (Sender.Pending()) return true;
				WorkerUs = Sender.LastWorkerUs();
				WallUs = (End - Start) * 1e6;
				bReady = Sender.IsBaseline() && WorkerUs > 0;
				return bReady;
			}

			// Transport and an independent guest oracle run after the timed handoff.
			if (Sender.Pending() && !Sender.Pump()) return false;
			TArray<uint8> Packet, Receipt, Confirmation;
			while (!Sender.Pending() && Sender.Pop(Packet))
			{
				if (!Receiver.Receive(Packet, [this](const FESQLProjection& Rows){ return CheckRows(Rows); },
					Receipt, Confirmation) || !Sender.Acknowledge(Receipt) ||
					(!Confirmation.IsEmpty() && !Sender.Acknowledge(Confirmation))) return false;
			}
			if (Sender.Pending()) return true;
			bDone = Sender.Idle() && Sender.Confirmed() == 1 && Receiver.Applied() == 1 &&
				!Receiver.Stale() && Checked == Population && Authority->Close().IsSuccess();
			return bDone;
		}
	};

	// Standalone diagnostics only. Both polling methods request a full
	// millisecond even if the worker finishes earlier. Neither spins nor
	// changes the process or system timer resolution.
	struct FPollWait : FNoncopyable
	{
		bool bEnabled = false;
		TArray<double> Host, Initial, Sparse, Replacement;
#if PLATFORM_WINDOWS
		HANDLE Timer = nullptr;

		~FPollWait()
		{
			if (Timer) ::CloseHandle(Timer);
		}
#endif

		bool Open(bool bTimed)
		{
			bEnabled = true;
			Host.Reserve(32);
			Initial.Reserve(32);
			Sparse.Reserve(128);
			Replacement.Reserve(32);
			if (!bTimed) return true;
#if PLATFORM_WINDOWS
			// CREATE_WAITABLE_TIMER_HIGH_RESOLUTION is gated by the SDK's
			// target version. An unsupported OS must fail this test, not fall
			// back to a different timer.
			constexpr uint32 HighResolution = 0x00000002;
			Timer = ::CreateWaitableTimerExW(nullptr, nullptr, HighResolution, TIMER_MODIFY_STATE | SYNCHRONIZE);
			return Timer != nullptr;
#else
			return false;
#endif
		}

		bool Wait(TArray<double>* Samples)
		{
			const double Start = FPlatformTime::Seconds();
#if PLATFORM_WINDOWS
			if (Timer)
			{
				LARGE_INTEGER Due;
				Due.QuadPart = -10000; // Relative delay in 100 ns units.
				if (!::SetWaitableTimer(Timer, &Due, 0, nullptr, nullptr, false) ||
					::WaitForSingleObject(Timer, 1000) != WAIT_OBJECT_0) return false;
			}
			else
#endif
			{
				FPlatformProcess::SleepNoStats(.001f);
			}
			if (Samples) Samples->Add((FPlatformTime::Seconds() - Start) * 1e6);
			return true;
		}
	};

	struct FTrial
	{
		FPollWait Poll;
		FString Stage;
		int32 Watched = 1024, Population = 8192;
		int64 WatchSteps = 0;
		TMap<FString, TArray<double>> Timings;
		int32 RowsSeen = 0, ListEvents = 0, TablesSeen = 0;
		int32 PeakBytes = 0, PeakPackets = 0, Applied = 0, Checked = 0;
		int64 Down = 0, Up = 0;
		FHostTrial Host;

		bool ProjectHost()
		{
			Stage = TEXT("host_projection");
			if (!Host.Open(Population, true)) return false;
			while (!Host.bDone)
			{
				if (!Host.Tick()) return false;
				if (Host.Sender.Pending())
				{
					if (Poll.bEnabled)
					{
						// Transport and the final ACK run outside host_wall.
						if (!Poll.Wait(Host.bReady ? nullptr : &Poll.Host)) return false;
					}
					else if (!Host.Sender.WaitForProbe(30 - (FPlatformTime::Seconds() - Host.Start))) return false;
				}
			}
			Timings.FindOrAdd(TEXT("host_sync_game_thread")).Add(Host.SyncUs);
			Timings.FindOrAdd(TEXT("host_game_thread")).Add(Host.TotalUs);
			Timings.FindOrAdd(TEXT("host_peak_game_thread")).Add(Host.PeakUs);
			Timings.FindOrAdd(TEXT("host_worker")).Add(Host.WorkerUs);
			Timings.FindOrAdd(TEXT("host_wall")).Add(Host.WallUs);
			Stage = TEXT("complete");
			return true;
		}

		void Record(const TCHAR* Metric, double Start)
		{
			Timings.FindOrAdd(Metric).Add((FPlatformTime::Seconds() - Start) * 1e6);
		}

		bool Observers()
		{
			Stage = TEXT("open_watchers");
			FESQLProfile Profile;
			Profile.Id = TEXT("stress");
			Profile.Limits.MaxCommandSteps = 2000000;
			Profile.InitialSchema = FString::Printf(
				TEXT("CREATE TABLE slots(id INTEGER PRIMARY KEY,lane INTEGER NOT NULL,n INTEGER NOT NULL) STRICT;")
				TEXT("WITH RECURSIVE ids(i) AS (VALUES(0) UNION ALL SELECT i+1 FROM ids WHERE i+1<%d) ")
				TEXT("INSERT INTO slots SELECT i, i %% %d, 0 FROM ids;"), Watched, Buckets);
			Profile.Resident.Add({TEXT("slots"), {TEXT("lane")}, false});
			TSharedPtr<FESQLSession> Session;
			if (!FESQLSession::Open(Profile, Session).IsSuccess()) return false;
			Stage = TEXT("watcher_seed");
			if (!Session->FindRow(TEXT("slots"), FESQLKey({FESQLValue::Integer(Watched - 1)}))) return false;
			bool bValid = true;
			int32 Round = 0;
			for (int32 I = 0; I < Watched; ++I)
			{
				if (!Session->WatchRow(TEXT("slots"), FESQLKey({FESQLValue::Integer(I)}),
					[&, I](int64 Revision, TConstArrayView<FESQLDelta> Batch)
				{
					bValid &= Revision == Round && Batch.Num() == 1 && Batch[0].After.Num() == 3 &&
						Batch[0].After[0].IntegerValue == I && Batch[0].After[2].IntegerValue == Round && Batch[0].Mask == 6;
					++RowsSeen;
				})) return false;
			}
			for (int32 Lane = 0; Lane < Buckets; ++Lane)
			{
				if (!Session->WatchList(TEXT("slots"), TEXT("lane"), FESQLValue::Integer(Lane),
					[&, Lane](int64 Revision, TConstArrayView<FESQLDelta> Batch)
				{
					int32 In = 0, Out = 0;
					for (const auto& Delta : Batch)
					{
						const bool bEntered = Delta.Before.IsEmpty();
						const auto& Row = bEntered ? Delta.After : Delta.Before;
						bValid &= Row.Num() == 3 && Row[1].IntegerValue == Lane && Row[2].IntegerValue == Round - !bEntered &&
							(bEntered || Delta.After.IsEmpty());
						if (bEntered) ++In;
						else ++Out;
						++ListEvents;
					}
					bValid &= Revision == Round && In == Watched / Buckets && Out == In;
				})) return false;
			}
			if (!Session->WatchTable(TEXT("slots"), [&](int64 Revision, TConstArrayView<FESQLDelta> Batch)
			{
				bValid &= Revision == Round && Batch.Num() == Watched;
				++TablesSeen;
			})) return false;
			Stage = TEXT("watch_publication");
			const int64 Resident = Session->ResidentBytes();
			for (Round = 1; Round <= Rounds; ++Round)
			{
				double Active = 0;
				const auto Result = Await(*Session, [&](FESQLSession::FCallback Done)
				{
					FESQLCommand Command;
					auto& Part = Command.Statements.AddDefaulted_GetRef();
					Part.Sql = TEXT("UPDATE slots SET n=n+1,lane=(lane+1) % :buckets");
					Part.Parameters.Add(TEXT("buckets"), FESQLValue::Integer(Buckets));
					Part.ExpectedChanges = Watched;
					Session->Write(MoveTemp(Command), MoveTemp(Done));
				}, &Active);
				Timings.FindOrAdd(TEXT("watch_game_thread")).Add(Active * 1e6);
				WatchSteps = FMath::Max(WatchSteps, Result.Steps);
				if (!Result.IsSuccess())
				{
					Stage = FString::Printf(TEXT("write failed (%d, SQLite %d, %lld steps) %s"), int32(Result.Status),
						Result.SQLiteCode, Result.Steps, *Result.Message);
					return false;
				}
				if (!bValid || RowsSeen != Watched * Round || TablesSeen != Round ||
					ListEvents != 2 * Watched * Round || Session->ResidentBytes() != Resident) return false;
			}
			return Session->Close().IsSuccess();
		}

		FESQLStreamServer Sender;
		FESQLStreamClient Receiver;
		FESQLReplica Replica;
		FESQLProjection Stock;

		int32 ProbeIndex = 0, ReplacementRows = 0;
		int64 OldAmount = 0, ReplacementDown = 0, ReplacementUp = 0;
		bool bReplacing = false;

		void Edit(int32 Index, int64 Amount)
		{
			ProbeIndex = Index;
			OldAmount = Stock[Index].Values[2].IntegerValue;
			Stock[Index].Values[2] = FESQLValue::Integer(Amount);
		}

		bool BeginReplacement()
		{
			Stage = TEXT("populated_replacement");
			bReplacing = true;
			ProbeIndex = Population - 1;
			OldAmount = Stock.Last().Values[2].IntegerValue;
			for (int32 I = 0; I < Population; ++I)
				Stock[I].Values[2] = FESQLValue::Integer(100000 + I);
			return Sender.Begin(TEXT("replacement"), Stock) && Sender.IsBaseline();
		}

		bool PublishedAmount(int64 Expected) const
		{
			const auto& Row = Stock[ProbeIndex];
			const auto* Stored = Replica.Session()->FindRow(Row.Table, Row.Key);
			return Receiver.Rows().Num() == Population && Receiver.Rows()[ProbeIndex].Values.Num() == 3 &&
				Receiver.Rows()[ProbeIndex].Values[2].IntegerValue == Expected &&
				Stored && Stored->Num() == 4 && (*Stored)[2].IntegerValue == Expected;
		}

		bool PreviousCutVisible() const
		{
			const auto Session = Replica.Session();
			const int32 Batch = bReplacing ? 0 : Applied;
			if (Sender.Confirmed() != Batch || Receiver.Applied() != Batch ||
				!Session || Session->GetRevision() != Applied) return false;
			if (Applied > 0) return PublishedAmount(OldAmount);
			return Receiver.Stale() && Receiver.Rows().IsEmpty() && Session->ResidentBytes() == 0 &&
				!Session->FindRow(Stock[0].Table, Stock[0].Key);
		}

		bool ReceivePacket(const TArray<uint8>& Packet, TArray<uint8>& Receipt, TArray<uint8>& Confirmation,
			bool bHeld = false)
		{
			const double Start = FPlatformTime::Seconds();
			if (!Receiver.ReceiveReplica(Packet, Replica, Receipt, Confirmation)) return false;
			const double Submit = FPlatformTime::Seconds() - Start;
			if (!Confirmation.IsEmpty() || !Sender.Acknowledge(Receipt) || !PreviousCutVisible()) return false;
			if (!Receiver.PendingReplica()) return true;

			// Only the last fragment starts the job. Charge every pump, including
			// publication, but leave the host's polling interval out of active time.
			double Active = Submit, PeakPump = 0;
			for (;;)
			{
				const double Before = FPlatformTime::Seconds();
				if (Before - Start > 30 || !Receiver.PumpReplica(Replica, Confirmation)) return false;
				const double End = FPlatformTime::Seconds();
				const double Pump = End - Before;
				Active += Pump;
				PeakPump = FMath::Max(PeakPump, Pump);
				if (Receiver.PendingReplica())
				{
					if (!Confirmation.IsEmpty() || !PreviousCutVisible()) return false;
					if (Poll.bEnabled)
					{
						auto& Samples = bReplacing ? Poll.Replacement : (Applied ? Poll.Sparse : Poll.Initial);
						if (!Poll.Wait(bHeld ? nullptr : &Samples)) return false;
					}
					else if (!Replica.Session()->WaitForReplicaProbe(30 - (FPlatformTime::Seconds() - Start))) return false;
					continue;
				}
				const auto Session = Replica.Session();
				const double WorkerUs = Replica.LastApplyWorkerUs();
				const int32 Batch = bReplacing ? 0 : Applied;
				if (!IsInGameThread() || WorkerUs <= 0 || Confirmation.IsEmpty() || Receiver.Stale() ||
					Receiver.Applied() != Batch + 1 || !Session || Session->GetRevision() != Applied + 1 ||
					Sender.Confirmed() != Batch) return false;
				// Keep the original 32 sparse samples plus the coalesced catch-up.
				if (!bHeld)
				{
					const FString Prefix = bReplacing ? TEXT("replacement_") : (Applied ? TEXT("sparse_") : TEXT("initial_"));
					Timings.FindOrAdd(Prefix + TEXT("submit_game_thread")).Add(Submit * 1e6);
					Timings.FindOrAdd(Prefix + TEXT("publish_game_thread")).Add(Pump * 1e6);
					Timings.FindOrAdd(Prefix + TEXT("peak_pump")).Add(PeakPump * 1e6);
					Timings.FindOrAdd(Prefix + TEXT("game_thread")).Add(Active * 1e6);
					Timings.FindOrAdd(Prefix + TEXT("worker")).Add(WorkerUs);
					Timings.FindOrAdd(Prefix + TEXT("wall")).Add((End - Start) * 1e6);
					if (Applied && !bReplacing) Timings.FindOrAdd(TEXT("sparse_apply")).Add(Active * 1e6);
				}
				++Applied;
				return true;
			}
		}

		bool Drain()
		{
			TArray<uint8> Packet, Receipt, Confirmation;
			while (Sender.Pop(Packet))
			{
				Down += Packet.Num();
				PeakBytes = FMath::Max(PeakBytes, Sender.UnansweredBytes());
				PeakPackets = FMath::Max(PeakPackets, Sender.UnansweredCount());
				if (Packet.Num() > 2048 || Sender.UnansweredCount() > 32 ||
					Sender.UnansweredBytes() > (Sender.IsBaseline() ? 65536 : 16384)) return false;
				if (!ReceivePacket(Packet, Receipt, Confirmation)) return false;
				if (!Confirmation.IsEmpty() && !Sender.Acknowledge(Confirmation)) return false;
				Up += Receipt.Num() + Confirmation.Num();
			}
			return CheckCut();
		}

		bool CheckCut()
		{
			if (!Sender.Idle() || Sender.UnansweredBytes() || Receiver.Stale() || Receiver.Rows().Num() != Population ||
				Sender.Confirmed() != (bReplacing ? 1 : Applied) || Receiver.Applied() != Sender.Confirmed() ||
				!Replica.Session() || Replica.Session()->GetRevision() != Applied) return false;
			for (int32 I = 0; I < Population; ++I)
			{
				const auto& Row = Stock[I];
				const auto& Received = Receiver.Rows()[I];
				const auto* Stored = Replica.Session()->FindRow(Row.Table, Row.Key);
				if (!Stored || Stored->Num() != 4 || Stored->Last().IntegerValue != 7 || Row.Values != Received.Values ||
					Row.Shown != Received.Shown || !(Row.Key == Received.Key)) return false;
				for (int32 C = 0; C < 3; ++C)
					if (!((*Stored)[C] == Row.Values[C])) return false;
				++Checked;
			}
			return true;
		}

		bool BeginStream()
		{
			Stage = TEXT("guest_schema");
			auto Policy = MakeShared<FESQLPolicy>();
			const FString Schema = TEXT("CREATE TABLE stock(zone INTEGER NOT NULL,slot INTEGER NOT NULL,amount INTEGER NOT NULL,")
				TEXT("PRIMARY KEY(zone,slot)) STRICT;");
			const FString Rule = TEXT(R"({
				"table":"stock","version":1,"key":["zone","slot"],"columns":["zone","slot","amount"],
				"audience":{"kind":"everyone"},"column_audiences":{"amount":"everyone"},
				"json_columns":[],"fields":[],"branch_limits":[]
			})");
			const auto Compiled = Policy->Compile(Schema, {Rule});
			if (!Compiled.IsSuccess()) { Stage += TEXT(" ") + Compiled.Message; return false; }
			if (!Replica.Open(Policy).IsSuccess()) return false;
			Stock.Reserve(Population);
			for (int32 I = 0; I < Population; ++I)
			{
				auto& Row = Stock.AddDefaulted_GetRef();
				Row.Table = TEXT("stock");
				Row.Values = {FESQLValue::Integer(I / 256), FESQLValue::Integer(I % 256), FESQLValue::Integer(0)};
				Row.Key = FESQLKey({Row.Values[0], Row.Values[1]});
				Row.Shown = 7;
			}
			Stage = TEXT("initial_projection");
			return Sender.Begin(TEXT("warehouse"), Stock);
		}

		bool Streams()
		{
			if (!BeginStream() || !Drain() || Applied != 1) return false;
			Stage = TEXT("single_edits");
			for (int32 I = 0; I < SparseEdits; ++I)
			{
				double Start = FPlatformTime::Seconds();
				if (!Sender.Publish(Stock) || !Sender.Idle()) return false;
				Record(TEXT("unchanged_publish"), Start);
				Edit((I * 257) % Population, I + 1);
				Start = FPlatformTime::Seconds();
				if (!Sender.Publish(Stock) || Sender.IsBaseline()) return false;
				Record(TEXT("sparse_publish"), Start);
				if (!Drain() || Applied != I + 2) return false;
			}
			Stage = TEXT("blocked_guest");
			Edit(Population - 1, 1);
			if (!Sender.Publish(Stock)) return false;
			TArray<uint8> Held;
			if (!Sender.Pop(Held) || Held.Num() > 2048 || Sender.IsBaseline()) return false;
			Down += Held.Num();
			for (int32 I = 0; I < Queued; ++I)
			{
				Stock.Last().Values[2] = FESQLValue::Integer(I + 2);
				const double Start = FPlatformTime::Seconds();
				if (!Sender.Publish(Stock)) return false;
				Record(TEXT("queued_publish"), Start);
				if (Sender.UnansweredCount() != 1 || Sender.UnansweredBytes() != Held.Num()) return false;
			}
			Stage = TEXT("catch_up");
			TArray<uint8> Receipt, Confirmation;
			if (!ReceivePacket(Held, Receipt, Confirmation, true) || !PublishedAmount(1) ||
				!Sender.Acknowledge(Confirmation)) return false;
			Up += Receipt.Num() + Confirmation.Num();
			OldAmount = 1;
			if (!Drain() || Applied != SparseEdits + 3) return false;

			const int64 BeforeDown = Down, BeforeUp = Up;
			const int32 BeforeChecked = Checked;
			if (!BeginReplacement() || !Drain() || Applied != SparseEdits + 4) return false;
			ReplacementDown = Down - BeforeDown;
			ReplacementUp = Up - BeforeUp;
			ReplacementRows = Checked - BeforeChecked;
			Replica.Reset();
			Stage = TEXT("complete");
			return true;
		}
	};

	// One sender window per engine tick. The server fills it outside guest timing,
	// and the next tick after publication closes the last measured frame interval.
	static FString ResultFolder(const TCHAR* Name, int32 Cycle)
	{
		const FString Folder = FPaths::ProjectSavedDir() / Name;
		return Cycle == INDEX_NONE ? Folder : Folder / FString::FromInt(Cycle);
	}

	struct FFrameTrial : FTrial
	{
		int32 Cycle = INDEX_NONE;
		bool bSucceeded = false;
		TArray<TArray<uint8>> Window;
		TArray<uint8> Confirmation;
		FString Json;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Json);
		int32 Phase = 0;
		TArray<double> ActiveUs, GapUs;
		double Start = 0, LastTick = 0, WallUs = 0, MaxActiveUs = 0, MaxGapUs = 0, TotalUs = 0;
		int32 Warmup = 10, Fragments = 0, Polls = 0, Width = 0, Height = 0;

		bool FillWindow()
		{
			Window.Reset();
			TArray<uint8> Packet;
			while (Sender.Pop(Packet)) Window.Add(MoveTemp(Packet));
			PeakBytes = FMath::Max(PeakBytes, Sender.UnansweredBytes());
			PeakPackets = FMath::Max(PeakPackets, Sender.UnansweredCount());
			return !Window.IsEmpty() && PeakPackets <= 32 && PeakBytes <= (Sender.IsBaseline() ? 65536 : 16384);
		}

		bool GuestTick()
		{
			TArray<uint8> Receipt;
			if (Receiver.PendingReplica())
			{
				++Polls;
				if (!Receiver.PumpReplica(Replica, Confirmation)) return false;
				if (Receiver.PendingReplica()) return Confirmation.IsEmpty();
				// Confirm on the verification tick so freeing the sender's old projection
				// does not charge the guest's publication frame.
				if (Confirmation.IsEmpty()) return false;
				Up += Confirmation.Num();
				++Applied;
				return true;
			}
			for (const auto& Packet : Window)
			{
				if (Receiver.PendingReplica() || !Receiver.ReceiveReplica(Packet, Replica, Receipt, Confirmation) ||
					!Confirmation.IsEmpty() || !Sender.Acknowledge(Receipt)) return false;
				Down += Packet.Num();
				Up += Receipt.Num();
				++Fragments;
			}
			return true;
		}

		bool Tick()
		{
			if (Warmup > 0)
			{
				if (Phase == 0 && Warmup == 10)
				{
					Writer->WriteObjectStart();
					Stage = TEXT("render_setup");
					FParse::Value(FCommandLine::Get(), TEXT("ResX="), Width);
					FParse::Value(FCommandLine::Get(), TEXT("ResY="), Height);
					if (!FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("RenderOffScreen")) ||
						FParse::Param(FCommandLine::Get(), TEXT("NullRHI")) || Width <= 0 || Height <= 0 ||
						!BeginStream() || !FillWindow()) return Finish(false);
					Stage = TEXT("frame_delivery");
				}
				--Warmup;
				return true;
			}
			if (Phase == 3)
			{
				if (!Host.Tick()) return Finish(false);
				if (!Host.bDone) return true;
				Writer->WriteObjectStart(TEXT("host"));
				Writer->WriteValue(TEXT("rows_checked"), Host.Checked);
				Writer->WriteValue(TEXT("hidden_rows"), Host.Hidden);
				Writer->WriteValue(TEXT("ticks"), Host.ActiveUs.Num());
				Writer->WriteValue(TEXT("worker_us"), Host.WorkerUs);
				Writer->WriteValue(TEXT("wall_us"), Host.WallUs);
				Writer->WriteValue(TEXT("total_game_thread_us"), Host.TotalUs);
				Writer->WriteValue(TEXT("max_game_thread_us"), Host.PeakUs);
				Writer->WriteValue(TEXT("game_thread_us"), Host.ActiveUs);
				Writer->WriteObjectEnd();
				return Finish(true);
			}
			const double Now = FPlatformTime::Seconds();
			if (LastTick > 0)
			{
				const double Gap = (Now - LastTick) * 1e6;
				GapUs.Add(Gap);
				MaxGapUs = FMath::Max(MaxGapUs, Gap);
			}
			LastTick = Now;
			if (Applied == Phase + 1)
			{
				Stage = TEXT("frame_verification");
				if (Polls <= 0 || Replica.LastApplyWorkerUs() <= 0 || !Sender.Acknowledge(Confirmation) ||
					!CheckCut() || Checked != Population * Applied) return Finish(false);
				WritePhase();
				if (++Phase == 3)
				{
					Stage = TEXT("frame_host_projection");
					Warmup = 10;
					if (!Host.Open(Population, false)) return Finish(false);
					return true;
				}

				// Stage the next sender window and let the verification tick finish
				// before starting another independent sequence of frame intervals.
				Confirmation.Reset();
				ActiveUs.Reset();
				GapUs.Reset();
				Start = LastTick = WallUs = MaxActiveUs = MaxGapUs = TotalUs = 0;
				Down = Up = PeakBytes = PeakPackets = Fragments = Polls = 0;
				Warmup = 10;
				if (Phase == 1)
				{
					Stage = TEXT("frame_sparse");
					Edit(Population - 1, 1);
					if (!Sender.Publish(Stock) || Sender.IsBaseline()) return Finish(false);
				}
				else if (!BeginReplacement()) return Finish(false);
				if (!FillWindow()) return Finish(false);
				return true;
			}
			const double Before = FPlatformTime::Seconds();
			if (Start == 0) Start = Before;
			if (!IsInGameThread() || Before - Start > 30 || !GuestTick()) return Finish(false);
			const double End = FPlatformTime::Seconds();
			const double Active = (End - Before) * 1e6;
			ActiveUs.Add(Active);
			TotalUs += Active;
			MaxActiveUs = FMath::Max(MaxActiveUs, Active);
			if (Applied == Phase + 1) WallUs = (End - Start) * 1e6;
			else if (!PreviousCutVisible() || (!Receiver.PendingReplica() && !FillWindow())) return Finish(false);
			return true;
		}

		void WritePhase()
		{
			Writer->WriteObjectStart(Phase == 0 ? TEXT("initial") : (Phase == 1 ? TEXT("sparse") : TEXT("replacement")));
			Writer->WriteValue(TEXT("ticks"), ActiveUs.Num());
			Writer->WriteValue(TEXT("polls"), Polls);
			Writer->WriteValue(TEXT("fragments"), Fragments);
			Writer->WriteValue(TEXT("guest_bytes"), Down);
			Writer->WriteValue(TEXT("ack_bytes"), Up);
			Writer->WriteValue(TEXT("max_outstanding_bytes"), PeakBytes);
			Writer->WriteValue(TEXT("max_outstanding_packets"), PeakPackets);
			Writer->WriteValue(TEXT("worker_us"), Replica.LastApplyWorkerUs());
			Writer->WriteValue(TEXT("wall_us"), WallUs);
			Writer->WriteValue(TEXT("total_game_thread_us"), TotalUs);
			Writer->WriteValue(TEXT("max_game_thread_us"), MaxActiveUs);
			Writer->WriteValue(TEXT("max_frame_gap_us"), MaxGapUs);
			Writer->WriteValue(TEXT("game_thread_us"), ActiveUs);
			Writer->WriteValue(TEXT("frame_gap_us"), GapUs);
			Writer->WriteObjectEnd();
		}

		bool Finish(bool bPassed)
		{
			if (bPassed) Stage = TEXT("complete");
			Writer->WriteValue(TEXT("stage"), Stage);
			Writer->WriteValue(TEXT("passed"), bPassed);
			Writer->WriteValue(TEXT("requested_width"), Width);
			Writer->WriteValue(TEXT("requested_height"), Height);
			Writer->WriteValue(TEXT("projection_rows"), Population);
			Writer->WriteValue(TEXT("replica_rows_checked"), Checked);
			Writer->WriteValue(TEXT("applied_transactions"), Applied);
			Writer->WriteObjectEnd();
			Replica.Reset();
			const FString Folder = ResultFolder(TEXT("ESQLStressFrames"), Cycle);
			const bool bSaved = Writer->Close() && IFileManager::Get().MakeDirectory(*Folder, true) &&
				FFileHelper::SaveStringToFile(Json, *(Folder / TEXT("Results.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			bSucceeded = bPassed && bSaved;
			return false;
		}
	};

	static bool RunHeadless(int32 Cycle, bool bSleep, bool bTimed)
	{
		FTrial Trial;
		if (FParse::Param(FCommandLine::Get(), TEXT("ESQLStressSmall")))
		{
			Trial.Watched = 256;
			Trial.Population = 256;
		}
		Trial.Stage = TEXT("high_resolution_timer_unavailable");
		const bool bPassed = (!(bSleep || bTimed) || Trial.Poll.Open(bTimed)) &&
			Trial.Observers() && Trial.Streams() && Trial.ProjectHost();
		FString Json;
		const auto Writer = TJsonWriterFactory<>::Create(&Json);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("stage"), Trial.Stage);
		Writer->WriteValue(TEXT("poll_interval_ms"), Trial.Poll.bEnabled ? 1 : 0);
		if (Trial.Poll.bEnabled)
		{
			Writer->WriteValue(TEXT("poll_method"), bTimed ? TEXT("timer") : TEXT("sleep"));
			Writer->WriteObjectStart(TEXT("poll_waits"));
			const auto WriteWaits = [&](const TCHAR* Phase, const TArray<double>& Samples)
			{
				Writer->WriteObjectStart(Phase);
				Writer->WriteValue(TEXT("count"), Samples.Num());
				Writer->WriteValue(TEXT("microseconds"), Samples);
				Writer->WriteObjectEnd();
			};
			WriteWaits(TEXT("host"), Trial.Poll.Host);
			WriteWaits(TEXT("initial"), Trial.Poll.Initial);
			WriteWaits(TEXT("sparse"), Trial.Poll.Sparse);
			WriteWaits(TEXT("replacement"), Trial.Poll.Replacement);
			Writer->WriteObjectEnd();
		}
		Writer->WriteValue(TEXT("passed"), bPassed);
		Writer->WriteValue(TEXT("projection_rows"), Trial.Population);
		Writer->WriteValue(TEXT("host_rows_checked"), Trial.Host.Checked);
		Writer->WriteValue(TEXT("host_hidden_rows"), Trial.Host.Hidden);
		Writer->WriteValue(TEXT("watched_rows"), Trial.Watched);
		Writer->WriteValue(TEXT("max_watch_steps"), Trial.WatchSteps);
		Writer->WriteValue(TEXT("row_notifications"), Trial.RowsSeen);
		Writer->WriteValue(TEXT("list_entries_and_exits"), Trial.ListEvents);
		Writer->WriteValue(TEXT("table_notifications"), Trial.TablesSeen);
		Writer->WriteValue(TEXT("queued_edits"), Queued);
		Writer->WriteValue(TEXT("applied_transactions"), Trial.Applied - (Trial.ReplacementRows ? 1 : 0));
		Writer->WriteValue(TEXT("replica_rows_checked"), Trial.Checked - Trial.ReplacementRows);
		Writer->WriteValue(TEXT("guest_bytes"), Trial.Down - Trial.ReplacementDown);
		Writer->WriteValue(TEXT("ack_bytes"), Trial.Up - Trial.ReplacementUp);
		Writer->WriteValue(TEXT("replacement_transactions"), Trial.ReplacementRows ? 1 : 0);
		Writer->WriteValue(TEXT("replacement_rows_checked"), Trial.ReplacementRows);
		Writer->WriteValue(TEXT("replacement_guest_bytes"), Trial.ReplacementDown);
		Writer->WriteValue(TEXT("replacement_ack_bytes"), Trial.ReplacementUp);
		Writer->WriteValue(TEXT("max_outstanding_bytes"), Trial.PeakBytes);
		Writer->WriteValue(TEXT("max_outstanding_packets"), Trial.PeakPackets);
		Writer->WriteObjectStart(TEXT("microseconds"));
		for (const auto& Pair : Trial.Timings)
		{
			Writer->WriteArrayStart(Pair.Key);
			for (double Measurement : Pair.Value) Writer->WriteValue(Measurement);
			Writer->WriteArrayEnd();
		}
		Writer->WriteObjectEnd();
		Writer->WriteObjectEnd();
		const FString Folder = ResultFolder(TEXT("ESQLStress"), Cycle);
		const bool bSaved = Writer->Close() && IFileManager::Get().MakeDirectory(*Folder, true) &&
			FFileHelper::SaveStringToFile(Json, *(Folder / TEXT("Results.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		return bPassed && bSaved;
	}

	static void Run()
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("ESQLStress"))) return;
		int32 Cycles = 1;
		const bool bIndexed = FParse::Value(FCommandLine::Get(), TEXT("ESQLStressCycles="), Cycles);
		if (Cycles < 1 || Cycles > 32)
		{
			FPlatformMisc::RequestExitWithStatus(false, 1, TEXT("ESQLStressCycles"));
			return;
		}
		const bool bFrames = FParse::Param(FCommandLine::Get(), TEXT("ESQLStressFrames"));
		const bool bSleep = FParse::Param(FCommandLine::Get(), TEXT("ESQLStressPoll"));
		const bool bTimed = FParse::Param(FCommandLine::Get(), TEXT("ESQLStressTimedPoll"));
		if ((bSleep && bTimed) || (bFrames && (bSleep || bTimed)))
		{
			FPlatformMisc::RequestExitWithStatus(false, 1, TEXT("Conflicting ESQL stress timing modes"));
			return;
		}
		if (bFrames)
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Frames = MakeShared<FFrameTrial>(), Cycles, bIndexed, Index = 0](float) mutable
			{
				Frames->Cycle = bIndexed ? Index : INDEX_NONE;
				if (Frames->Tick()) return true;
				if (!Frames->bSucceeded || ++Index >= Cycles)
				{
					FPlatformMisc::RequestExitWithStatus(false, Frames->bSucceeded ? 0 : 1, TEXT("ESQLStressFrames"));
					return false;
				}
				Frames = MakeShared<FFrameTrial>();
				return true;
			}));
			return;
		}
		bool bPassed = true;
		for (int32 Index = 0; Index < Cycles && bPassed; ++Index)
		{
			bPassed = RunHeadless(bIndexed ? Index : INDEX_NONE, bSleep, bTimed);
		}
		FPlatformMisc::RequestExitWithStatus(false, bPassed ? 0 : 1, TEXT("ESQLStress"));
	}

	static const FDelegateHandle Startup = FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&Run);
}

#endif
