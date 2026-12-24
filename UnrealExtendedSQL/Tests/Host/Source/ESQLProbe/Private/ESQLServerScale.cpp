// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLProbeRequest.h"

#if WITH_EDITOR

#include "ESQLAuthority.h"
#include "ESQLHostStream.h"
#include "ESQLReplica.h"
#include "ESQLStream.h"
#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonWriter.h"

namespace ESQLProbe::ServerScale
{
	constexpr int32 GuestCount = 64;
	constexpr int32 WorldCount = 3;

	static FString Player(int32 Handle)
	{
		return FString::Printf(TEXT("pilot_%02d"), Handle);
	}

	struct FGuest
	{
		FESQLReplica Replica;
		FESQLStreamClient Receiver;
		FESQLHostStream Sender;
	};

	struct FTrial
	{
		FESQLProfile Profiles[WorldCount];
		TSharedPtr<FESQLSession> Worlds[WorldCount];
		TUniquePtr<FESQLAuthority> Authority;
		TSharedRef<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
		TArray<FGuest> Guests;
		int64 Epoch = 0;
		int64 Bytes = 0;
		int32 Replies = 0, SideReplies = 0, Verified = 0, Restored = 0;
		int32 AsyncLoads = 0;
		int32 AsyncUpdates = 0;
		int32 AsyncHostJoins = 0;
		int32 AsyncHostUpdates = 0;
		bool bWrongWorldDenied = false;
		FString Step;

		~FTrial()
		{
			for (auto& Guest : Guests) Guest.Replica.Reset();
			for (auto& Session : Worlds) if (Session) Session->Close();
		}

		bool Initialize(const FString& Folder)
		{
			const FString Schema = TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,site INTEGER NOT NULL,")
				TEXT("credits INTEGER NOT NULL CHECK(credits>=0),note TEXT NOT NULL) STRICT;");
			const FString Access = TEXT(R"({
				"table":"wallet","version":1,"key":["id"],"columns":["id","site","credits"],
				"audience":{"kind":"everyone","owner_column":"id","group_columns":{}},
				"column_audiences":{"site":"everyone","credits":"owner"},"json_columns":[],"fields":[],"branch_limits":[]
			})");
			Step = TEXT("policy");
			if (!Policy->Compile(Schema, {Access}).IsSuccess()) return false;
			FESQLWorldPlan Plan;
			Plan.ProfileId = TEXT("scale");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = Schema;
			TSet<FString> Ids;
			for (int32 Index = 0; Index < WorldCount; ++Index)
			{
				Step = TEXT("open_world");
				auto& Profile = Profiles[Index];
				Profile.Id = Plan.ProfileId;
				Profile.Storage = EESQLStorage::Durable;
				Profile.OpenMode = EESQLOpenMode::OpenExisting;
				Profile.bManagedWorld = true;
				Profile.Path = Folder / FString::Printf(TEXT("server_%d.db"), Index);
				Profile.Resident.Add({TEXT("wallet"), {}, false});
				Release.WorldSeed = TEXT("INSERT INTO wallet VALUES ");
				for (int32 Handle = 1; Handle <= GuestCount; ++Handle)
				{
					if (Handle > 1) Release.WorldSeed += TEXT(",");
					Release.WorldSeed += FString::Printf(TEXT("('%s',%d,%d,'private')"), *Player(Handle), Index, 1000 + 100 * Index);
				}
				Release.WorldSeed += TEXT(" ON CONFLICT(id) DO NOTHING;");
				FESQLUpgradeReport Meta;
				if (!FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta).IsSuccess() ||
					!FESQLSession::Open(Profile, Worlds[Index]).IsSuccess() || Ids.Contains(Meta.WorldId)) return false;
				Ids.Add(Meta.WorldId);
				if (!Index) Epoch = Meta.Epoch;
			}
			Step = TEXT("admission");
			Authority = MakeUnique<FESQLAuthority>(Worlds[0].ToSharedRef(), Epoch,
				[](uint64 Handle, FString& Id, bool& Spectator)
				{
					if (!Handle || Handle > GuestCount) return false;
					Spectator = false;
					Id = Player(int32(Handle));
					return true;
				});
			if (!Authority->Register(TEXT("spend"), 1, {EESQLType::Integer},
				[](const FString& Id, const TArray<FESQLValue>& Args, FESQLCommand& Out)
				{
					const int64 Amount = Args[0].IntegerValue;
					if (Amount < 1 || Amount > GuestCount) return false;
					auto& Change = Out.Statements.AddDefaulted_GetRef();
					Change.Sql = TEXT("UPDATE wallet SET credits=credits-:amount WHERE id=:id AND credits>=:amount");
					Change.ExpectedChanges = 1;
					Change.Parameters.Add(TEXT("id"), FESQLValue::Text(Id));
					Change.Parameters.Add(TEXT("amount"), FESQLValue::Integer(Amount));
					return true;
				})) return false;
			Guests.SetNum(GuestCount);
			for (int32 Handle = 1; Handle <= GuestCount; ++Handle)
			{
				FString Login;
				uint64 Evicted = 0;
				if (!Authority->Connect(Handle, Login, Evicted) || Login != Player(Handle) || Evicted ||
					!Guests[Handle - 1].Replica.Open(Policy).IsSuccess()) return false;
			}
			return true;
		}

		bool Distribute(bool bBaseline)
		{
			Step = TEXT("capture");
			const auto Cut = Worlds[0]->PinResidents({TEXT("wallet")});
			if (!Cut) return false;
			Step = TEXT("project");
			// Submit all viewers against the same cut before pumping any host.
			for (int32 Handle = 1; Handle <= GuestCount; ++Handle)
			{
				auto& Sender = Guests[Handle - 1].Sender;
				FESQLViewer Viewer;
				Viewer.Player = Authority->ViewerId(Handle);
				if (Viewer.Player != Player(Handle)) return false;
				if (bBaseline)
				{
					if (!Authority->BeginBaseline(Handle) ||
						!Sender.Begin(Worlds[0]->GetWorldId(), Policy, Cut.ToSharedRef(), MoveTemp(Viewer))) return false;
				}
				else if (!Sender.Publish(Policy, Cut.ToSharedRef(), MoveTemp(Viewer))) return false;
				if (!Sender.Pending() || Sender.Idle()) return false;
			}

			const double Deadline = FPlatformTime::Seconds() + 30;
			const auto AwaitHost = [Deadline](FESQLHostStream& Sender)
			{
				while (Sender.Pending())
				{
					if (FPlatformTime::Seconds() >= Deadline || !Sender.Pump()) return false;
					if (Sender.Pending()) FPlatformProcess::SleepNoStats(.001f);
				}
				return true;
			};
			for (auto& Guest : Guests)
			{
				Step = TEXT("await_projection");
				if (!AwaitHost(Guest.Sender) || Guest.Sender.LastWorkerUs() <= 0 ||
					Guest.Sender.IsBaseline() != bBaseline) return false;
				if (bBaseline) ++AsyncHostJoins;
				else ++AsyncHostUpdates;
				Step = TEXT("send");
				TArray<uint8> Packet, Ack, Confirmation;
				while (Guest.Sender.Pop(Packet))
				{
					Bytes += Packet.Num();
					if (!Guest.Receiver.ReceiveReplica(Packet, Guest.Replica, Ack, Confirmation) ||
						!Confirmation.IsEmpty() || !Guest.Sender.Acknowledge(Ack) || !AwaitHost(Guest.Sender)) return false;
				}
				if (!Guest.Receiver.PendingReplica() || Guest.Sender.Idle() ||
					Guest.Replica.Session()->GetRevision() != (bBaseline ? 0 : 1)) return false;
			}

			// Submit every cut before pumping any completion. Each worker owns a
			// different memory database even though all viewers share one policy.
			for (int32 Handle = 1; Handle <= GuestCount; ++Handle)
			{
				auto& Guest = Guests[Handle - 1];
				Step = TEXT("await_replica");
				TArray<uint8> Confirmation;
				while (Guest.Receiver.PendingReplica())
				{
					if (FPlatformTime::Seconds() >= Deadline ||
						!Guest.Receiver.PumpReplica(Guest.Replica, Confirmation)) return false;
					if (Guest.Receiver.PendingReplica()) FPlatformProcess::SleepNoStats(.001f);
				}
				if (Guest.Replica.LastApplyWorkerUs() <= 0 || !Guest.Sender.Acknowledge(Confirmation) ||
					!AwaitHost(Guest.Sender)) return false;
				if (bBaseline) ++AsyncLoads;
				else ++AsyncUpdates;
				if (!Guest.Sender.Idle() || Guest.Receiver.Stale() || Guest.Receiver.Rows().Num() != GuestCount) return false;
				if (bBaseline) Authority->EndBaseline(Handle);
				Step = TEXT("verify_replica");
				const auto Local = Guest.Replica.Session();
				for (int32 Row = 1; Row <= GuestCount; ++Row)
				{
					const auto* Data = Local->FindRow(TEXT("wallet"), FESQLKey({FESQLValue::Text(Player(Row))}));
					const auto Expected = Handle == Row ? FESQLValue::Integer(1000 - (bBaseline ? 0 : Handle)) : FESQLValue::Null();
					if (!Data || Data->Num() != 4 || !((*Data)[1] == FESQLValue::Integer(0)) || !((*Data)[2] == Expected) ||
						(*Data)[3].IntegerValue != (Handle == Row ? 7 : 3)) return false;
					++Verified;
				}
			}
			return true;
		}

		bool Exercise(const FString& Folder)
		{
			Step = TEXT("dedicated_server");
			if (!IsRunningDedicatedServer() || !Initialize(Folder) || !Distribute(true)) return false;
			Step = TEXT("wrong_world");
			Authority->Submit(1, Worlds[1]->GetWorldId(), Epoch, 1, TEXT("spend"), 1, {FESQLValue::Integer(1)},
				[this](EESQLStatus Status, FString){ bWrongWorldDenied = Status == EESQLStatus::Refused; });
			if (!bWrongWorldDenied) return false;
			Step = TEXT("submit");
			// Keep all three independent writers active before pumping any completion.
			for (int32 Index = 1; Index < WorldCount; ++Index)
			{
				FESQLCommand Command;
				auto& Change = Command.Statements.AddDefaulted_GetRef();
				Change.Sql = TEXT("UPDATE wallet SET credits=credits-site");
				Change.ExpectedChanges = GuestCount;
				if (!Worlds[Index]->Write(MoveTemp(Command), [this](FESQLResult Result)
					{ if (Result.IsSuccess()) ++SideReplies; })) return false;
			}
			for (int32 Handle = 1; Handle <= GuestCount; ++Handle)
			{
				if (!Authority->Submit(Handle, Worlds[0]->GetWorldId(), Epoch, 1, TEXT("spend"), 1,
					{FESQLValue::Integer(Handle)}, [this](EESQLStatus Status, FString)
					{ if (Status == EESQLStatus::Completed) ++Replies; })) return false;
			}
			Step = TEXT("drain");
			const double Deadline = FPlatformTime::Seconds() + 30;
			for (;;)
			{
				int32 Pending = 0;
				for (auto& Session : Worlds)
				{
					Session->Update();
					Pending += Session->NumPending();
				}
				if (!Pending) break;
				if (FPlatformTime::Seconds() >= Deadline) return false;
				FPlatformProcess::SleepNoStats(.001f);
			}
			if (Replies != GuestCount || SideReplies != WorldCount - 1 || !Distribute(false)) return false;
			Step = TEXT("reopen");
			for (int32 Handle = 1; Handle <= GuestCount; ++Handle) Authority->Disconnect(Handle);
			Authority.Reset();
			for (int32 Index = 0; Index < WorldCount; ++Index)
			{
				auto& Session = Worlds[Index];
				const FString Identity = Session->GetWorldId();
				const int64 Revision = Session->GetRevision();
				if (Revision < 1 || !Session->Close().IsSuccess()) return false;
				Session.Reset();
				if (!FESQLSession::Open(Profiles[Index], Session).IsSuccess() || Session->GetWorldId() != Identity ||
					Session->GetRevision() != Revision) return false;
				for (int32 Handle = 1; Handle <= GuestCount; ++Handle)
				{
					const auto* Data = Session->FindRow(TEXT("wallet"), FESQLKey({FESQLValue::Text(Player(Handle))}));
					const int64 Expected = 1000 + 100 * Index - (Index ? Index : Handle);
					if (!Data || Data->Num() != 4 || (*Data)[1].IntegerValue != Index || (*Data)[2].IntegerValue != Expected)
						return false;
				}
				++Restored;
			}
			Step = TEXT("complete");
			return true;
		}
	};

	static void Run()
	{
		if (!FParse::Param(FCommandLine::Get(), TEXT("ESQLServerScale"))) return;
		bool bOk = false;
		{
			FTrial Trial;
			const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ESQLServerScale"));
			const bool bPassed = IFileManager::Get().MakeDirectory(*Folder, true) && Trial.Exercise(Folder);
			FString Json;
			const auto Writer = TJsonWriterFactory<>::Create(&Json);
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("passed"), bPassed);
			Writer->WriteValue(TEXT("step"), Trial.Step);
			Writer->WriteValue(TEXT("dedicated_server"), IsRunningDedicatedServer());
			Writer->WriteValue(TEXT("simulated_guests"), Trial.Guests.Num());
			Writer->WriteValue(TEXT("async_initial_loads"), Trial.AsyncLoads);
			Writer->WriteValue(TEXT("async_updates"), Trial.AsyncUpdates);
			Writer->WriteValue(TEXT("async_host_joins"), Trial.AsyncHostJoins);
			Writer->WriteValue(TEXT("async_host_updates"), Trial.AsyncHostUpdates);
			Writer->WriteValue(TEXT("guest_commands"), Trial.Replies);
			Writer->WriteValue(TEXT("wrong_world_refused"), Trial.bWrongWorldDenied);
			Writer->WriteValue(TEXT("parallel_world_writes"), Trial.SideReplies);
			Writer->WriteValue(TEXT("worlds_reopened"), Trial.Restored);
			Writer->WriteValue(TEXT("replica_rows_checked"), Trial.Verified);
			Writer->WriteValue(TEXT("payload_bytes"), Trial.Bytes);
			Writer->WriteObjectEnd();
			bOk = Writer->Close() && FFileHelper::SaveStringToFile(Json, *(Folder / TEXT("Results.json")),
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) && bPassed;
		}
		FPlatformMisc::RequestExitWithStatus(false, bOk ? 0 : 1, TEXT("ESQLServerScale"));
	}

	static const FDelegateHandle Startup = FCoreDelegates::OnFEngineLoopInitComplete.AddStatic(&Run);
}

#endif
