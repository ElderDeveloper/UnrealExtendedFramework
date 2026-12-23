// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLNetworkProbe.h"

#include "ESQLChannel.h"
#include "ESQLWorld.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ESQLProbe::Network
{
// One public row makes a complete, independently replayable logical digest.
// The owner-only badge also checks the loss of access on each handoff.
struct FSoak
{
	struct FLink
	{
		TWeakObjectPtr<APlayerController> PC;
		TWeakObjectPtr<AESQLChannel> Actor;
		TSharedRef<FESQLPeer> Stream = MakeShared<FESQLPeer>();
		int64 Published = -1;
	};
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("ESQLNet");
	TSharedRef<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
	TSharedRef<FESQLGuest> Guest = MakeShared<FESQLGuest>();
	TSharedPtr<FESQLSession> Server;
	TSharedPtr<FESQLAuthority> Gate;
	FESQLJoin Identity;
	TArray<FLink> Links;
	int32 Seed = 0, Start = -1, Count = 0, Last = -1;
	bool bBound = false, bBusy = false, bDone = false, bDrop = false;
	double LastWrite = 0, WaitingSince = 0;

	void Store(const TCHAR* Name, const FString& Value)
	{
		for (int32 Attempt = 0; Attempt < 5; ++Attempt)
		{
			if (FFileHelper::SaveStringToFile(Value, *(Folder / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return;
			FPlatformProcess::SleepNoStats(.002f);
		}
		FFileHelper::SaveStringToFile(FString(TEXT("Failed to publish ")) + Name, *(Folder / TEXT("Failure.txt")),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		bDone = true;
	}
	void StateAt(int32 Step, const FString& State)
	{
		// A concurrent Windows reader must never prevent replacement of an older checkpoint.
		Store(*FString::Printf(TEXT("State-%d.txt"), Step), State);
	}
	void Fail(const FString& Why)
	{
		bDone = true;
		Store(TEXT("Failure.txt"), Why);
	}

	void Init(bool bHost)
	{
		IFileManager::Get().MakeDirectory(*Folder, true);
		if (!FParse::Value(FCommandLine::Get(), TEXT("SoakSeed="), Seed) ||
			!FParse::Value(FCommandLine::Get(), TEXT("SoakCount="), Count) || Count < 8 || Count > 100000)
			return Fail(TEXT("Missing seed or invalid count"));
		const FString Schema = TEXT("CREATE TABLE relay(id INTEGER PRIMARY KEY,step INTEGER NOT NULL,holder TEXT NOT NULL,total INTEGER NOT NULL) STRICT;")
			TEXT("CREATE TABLE seat(player TEXT PRIMARY KEY) STRICT;")
			TEXT("CREATE TABLE badge(id INTEGER PRIMARY KEY,owner TEXT NOT NULL) STRICT;CREATE INDEX badge_owner ON badge(owner);");
		const auto Compiled = Policy->Compile(Schema, {
			TEXT(R"({"table":"seat","version":1,"key":["player"],"columns":["player"],"audience":{"kind":"owner","owner_column":"player","group_columns":{}},"column_audiences":{},"json_columns":[],"fields":[],"branch_limits":[]})"),
			TEXT(R"({"table":"relay","version":1,"key":["id"],"columns":["id","step","holder","total"],"audience":{"kind":"everyone","group_columns":{}},"column_audiences":{"step":"everyone","holder":"everyone","total":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})"),
			TEXT(R"({"table":"badge","version":1,"key":["id"],"columns":["id"],"audience":{"kind":"owner","owner_column":"owner","group_columns":{}},"column_audiences":{},"json_columns":[],"fields":[],"branch_limits":[]})")});
		if (!Compiled.IsSuccess()) return Fail(Compiled.Message);
		Identity = {Policy->Fingerprint, FESQLAuthority::Fingerprint({}), TEXT("relay-v1"), TEXT("none")};
		if (!bHost) return;
		FESQLProfile Profile;
		Profile.Id = TEXT("soak");
		Profile.Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Soak.db"));
		Profile.Storage = EESQLStorage::Durable;
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
		Profile.bManagedWorld = true;
		Profile.Resident = {{TEXT("relay"), {}, false}, {TEXT("badge"), {}, false}, {TEXT("seat"), {}, false}};
		if (!FPaths::FileExists(Profile.Path))
		{
			FESQLWorldPlan Plan;
			Plan.ProfileId = Profile.Id;
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = Schema;
			Release.WorldSeed = TEXT("INSERT INTO seat VALUES('p1'),('p2'),('p3'),('p4');")
				TEXT("INSERT INTO relay VALUES(1,0,'p1',0);INSERT INTO badge VALUES(1,'p1');");
			FESQLUpgradeReport Meta;
			auto Result = FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta);
			if (!Result.IsSuccess() || Meta.Epoch != 1) return Fail(TEXT("Create ") + Result.Message);
		}
		auto Result = FESQLSession::Open(Profile, Server);
		if (!Result.IsSuccess()) return Fail(TEXT("Reopen ") + Result.Message);
		// Only this local test binds the connection order to synthetic players.
		Gate = MakeShared<FESQLAuthority>(Server.ToSharedRef(), 1, [](uint64 Handle, FString& Player, bool& Spectator)
		{
			Player = FString::Printf(TEXT("p%d"), int32(Handle));
			Spectator = false;
			return Handle >= 1 && Handle <= 4;
		});
		Store(TEXT("Ready.txt"), TEXT("ready"));
	}

	void Tick(UWorld& World)
	{
		if (bDone) return;
		if (!Server && !bBound)
		{
			for (TActorIterator<AESQLChannel> It(&World); It; ++It)
			{
				if (!It->GetOwner() || !It->HasActorBegunPlay()) continue;
				if (!It->BindGuest(Guest, Identity, Policy)) return Fail(TEXT("Guest bind"));
				bBound = true;
				break;
			}
		}
		if (Server) Server->Update();
		if (!Guest->Error.IsEmpty()) return Fail(Guest->Error);
		auto View = Server ? Server : Guest->Replica.Session();
		if (!View || (!Server && Guest->Receiver.Stale())) return;
		const FESQLKey Key({FESQLValue::Integer(1)});
		const auto* Row = View->FindRow(TEXT("relay"), Key);
		if (!Row || Row->Num() < 4) return Fail(TEXT("Missing public state"));
		const int32 Step = int32((*Row)[1].IntegerValue);
		const FString Holder = (*Row)[2].TextValue;
		const FString State = FString::Printf(TEXT("%d|%s|%lld"), Step, *Holder, (*Row)[3].IntegerValue);
		if (Step < Last) return Fail(TEXT("Out of order"));
		if (!Server)
		{
			if (Step != Last)
			{
				const bool bBadge = View->FindRow(TEXT("badge"), Key) != nullptr;
				TArray<FESQLTableImage> Seats;
				if (!View->CaptureResidents({TEXT("seat")}, Seats) || Seats.Num() != 1 || Seats[0].Rows.Num() != 1 ||
					Seats[0].Rows[0].IsEmpty() || bBadge != (Seats[0].Rows[0][0].TextValue == Holder))
					return Fail(TEXT("Incorrect owner projection"));
				StateAt(Step, State + (bBadge ? TEXT("|1") : TEXT("|0")));
				Last = Step;
			}
			return;
		}
		if (Start < 0)
		{
			Start = Step;
			Store(TEXT("Initial.txt"), State);
		}
		if (!bDrop)
		{
			for (auto It = World.GetPlayerControllerIterator(); It; ++It)
			{
				auto* PC = It->Get();
				if (!PC || !PC->GetNetConnection() || Links.ContainsByPredicate([PC](const FLink& L){ return L.PC == PC; })) continue;
				FActorSpawnParameters Spawn;
				Spawn.Owner = PC;
				auto& Link = Links.AddDefaulted_GetRef();
				Link.PC = PC;
				Link.Actor = World.SpawnActor<AESQLChannel>(Spawn);
				uint64 Evicted = 0;
				if (!Link.Actor.IsValid() || !Link.Actor->BindHost(Gate.ToSharedRef(), Links.Num(), Link.Stream, Identity,
					Server->GetWorldId(), 1, Evicted) || Evicted) return Fail(TEXT("Host bind"));
			}
		}
		if (bDrop && (!Links[3].PC.IsValid() || !Links[3].PC->GetNetConnection()))
		{
			Store(TEXT("Finished.txt"), State);
			bDone = true;
			return;
		}
		bool bIdle = true;
		TSharedPtr<const FESQLResidentCut> Cut;
		for (int32 Index = 0; Index < Links.Num() - (bDrop ? 1 : 0); ++Index)
		{
			auto& Link = Links[Index];
			auto* Actor = Link.Actor.Get();
			if (!Actor) return Fail(TEXT("Unexpected disconnect"));
			if (!Actor->Ready()) return;
			if (Link.Published != Server->GetRevision())
			{
				if (!Cut) Cut = Server->PinResidents({TEXT("relay"), TEXT("badge"), TEXT("seat")});
				if (!Cut || !Actor->Publish(Policy, Cut.ToSharedRef(), FESQLViewer())) return Fail(TEXT("Publish"));
				Link.Published = Server->GetRevision();
			}
			Actor->Pump();
			bIdle &= Actor->Idle();
		}
		if (Links.Num() == 4 && (bBusy || !bIdle))
		{
			const double Current = FPlatformTime::Seconds();
			if (WaitingSince == 0) WaitingSince = Current;
			if (Current - WaitingSince > 90)
			{
				FString Why = FString::Printf(TEXT("Blocked at %d, writer=%d"), Step, int32(bBusy));
				for (const auto& Link : Links)
					Why += FString::Printf(TEXT(", %s awaiting=%d"), *Link.Stream->Player, Link.Stream->Sender.UnansweredCount());
				return Fail(Why);
			}
		}
		else WaitingSince = 0;
		if (bDrop || bBusy || !bIdle || Links.Num() < 3) return;
		if (Last != Step)
		{
			StateAt(Step, State);
			Last = Step;
		}
		if (Step > Start && Links.Num() < 4) return;
		if (Step == Start + Count)
		{
			// The driver first checks all four recipients, then requests one real channel loss.
			if (FPaths::FileExists(Folder / TEXT("Disconnect.txt")))
			{
				bDrop = true;
				auto* PC = Links[3].PC.Get();
				if (!PC || !PC->GetNetConnection()) return Fail(TEXT("Missing connection before requested loss"));
				PC->GetNetConnection()->Close();
			}
			return;
		}
		const double Now = FPlatformTime::Seconds();
		if (Now - LastWrite < 0.05) return;
		LastWrite = Now;
		const uint32 Choice = (uint32(Seed) ^ uint32(Step + 1) * 2654435761u) * 1664525u + 1013904223u;
		const int32 Delta = int32((Choice >> 12) % 99) + 1;
		const int32 Owner = (Step + 1) % 4 + 1;
		FESQLCommand Change;
		auto& Update = Change.Statements.AddDefaulted_GetRef();
		Update.Sql = FString::Printf(TEXT("UPDATE relay SET step=step+1,holder='p%d',total=total+%d WHERE id=1"), Owner, Delta);
		Update.ExpectedChanges = 1;
		auto& Badge = Change.Statements.AddDefaulted_GetRef();
		Badge.Sql = FString::Printf(TEXT("UPDATE badge SET owner='p%d' WHERE id=1"), Owner);
		Badge.ExpectedChanges = 1;
		bBusy = true;
		Server->Write(MoveTemp(Change), [this](FESQLResult Answer)
		{
			bBusy = false;
			if (!Answer.IsSuccess()) Fail(Answer.Message);
		});
	}
};
}

void UESQLNetworkProbe::TickSoak(UWorld& World)
{
	if (!Soak)
	{
		Soak = MakeShared<ESQLProbe::Network::FSoak>();
		Soak->Init(World.GetNetMode() != NM_Client);
	}
	Soak->Tick(World);
}

void UESQLNetworkProbe::StopSoak()
{
	if (Soak && Soak->Server) Soak->Server->Close();
	Soak.Reset();
}
