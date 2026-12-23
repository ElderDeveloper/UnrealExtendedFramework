// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCommandStorm.h"

#include "ESQLAttachmentComponent.h"
#include "ESQLChannel.h"
#include "ESQLWorld.h"
#include "Dom/JsonObject.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Math/RandomStream.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace ESQLProbe::Storm
{
static const FString Schema =
	TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY,credits INTEGER NOT NULL CHECK(credits>=0),secret TEXT NOT NULL DEFAULT 'PRIVATE') STRICT;")
	TEXT("CREATE TABLE pulse(id INTEGER PRIMARY KEY,beat INTEGER NOT NULL) STRICT;");
static const TArray<FString> Names = {TEXT("ada"), TEXT("bo"), TEXT("mallory")};

// Parameters in the order of the remote calls. A modified client can send anything that serializes.
struct FRequestCall { FString World; int64 Epoch; int64 Number; FString Name; int32 Version; TArray<FESQLValue> Arguments; };
struct FHelloCall { int32 Protocol; FString Projection, Commands, Catalog, Packs; int64 OldStream, OldBatch; };
struct FBytesCall { TArray<uint8> Bytes; };
struct FStartCall { int64 Request; FString Key; int64 Revision; int32 UploadSize; FGuid Stamp; };
struct FPullCall { int64 Request; int32 Offset; };
struct FPartCall { int64 Request; int32 Offset; TArray<uint8> Bytes; };

template<class T> static void Call(UObject& Target, const TCHAR* Function, T Params)
{
	Target.ProcessEvent(Target.FindFunctionChecked(Function), &Params);
}

struct FRun : TSharedFromThis<FRun>
{
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("ESQLStorm");
	FString Role;
	bool bDone = false, bStarted = false;
	double Seconds = 15, Start = 0;
	TSharedRef<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
	FESQLJoin Identity;
	FESQLGuestCheckpointOptions Checkpoints;
	FRandomStream Random{7};

	// Host
	struct FLink
	{
		FString Player;
		TWeakObjectPtr<APlayerController> Controller;
		TWeakObjectPtr<AESQLChannel> Channel;
		TSharedRef<FESQLPeer> Peer = MakeShared<FESQLPeer>();
		uint64 Handle = 0;
		int64 Published = -1;
	};
	TArray<FLink> Links;
	TSharedPtr<FESQLSession> Server;
	TSharedPtr<FESQLAuthority> Gate;
	TMap<uint64, FString> Logins;
	int64 Epoch = 0;
	int32 HostWrites = 0, HostRefused = 0, MostPending = 0;
	double NextReport = 0;

	// Guest
	struct FOrder { int64 Number; double Sent; bool bResend; };
	TSharedRef<FESQLGuest> Guest = MakeShared<FESQLGuest>();
	TWeakObjectPtr<AESQLChannel> Channel;
	TWeakObjectPtr<UESQLAttachmentComponent> Files;
	TArray<FOrder> Open;
	int64 Next = 1, Completed = 0, Revision = 0, Junk = 0;
	int32 Busy = 0, Uploads = 0, Downloads = 0, Saves = 0;
	double NextOrder = 0, WaitUntil = 0, Slowest = 0, NextSave = 0, NextFile = 0;
	bool bTransfer = false;
	TArray<uint8> Payload;

	void Store(const FString& Name, const TSharedRef<FJsonObject>& Data) const
	{
		FString Json;
		FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Json));
		const FString Temp = Folder / (Name + TEXT(".new"));
		if (FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			IFileManager::Get().Move(*(Folder / Name), *Temp, true, true, false, true);
	}

	void Finish(const FString& Error = {})
	{
		if (bDone) return;
		bDone = true;
		auto Data = MakeShared<FJsonObject>();
		Data->SetBoolField(TEXT("passed"), Error.IsEmpty());
		Data->SetStringField(TEXT("error"), Error);
		Data->SetStringField(TEXT("role"), Role);
		Data->SetNumberField(TEXT("orders"), Next - 1);
		Data->SetNumberField(TEXT("completed"), Completed);
		Data->SetNumberField(TEXT("busy"), Busy);
		Data->SetNumberField(TEXT("slowest_ms"), FMath::RoundToInt(Slowest * 1000));
		Data->SetNumberField(TEXT("uploads"), Uploads);
		Data->SetNumberField(TEXT("downloads"), Downloads);
		Data->SetNumberField(TEXT("checkpoints"), Saves);
		Data->SetNumberField(TEXT("junk_calls"), Junk);
		Store(TEXT("Result.json"), Data);
	}

	bool Setup(UWorld& World)
	{
		IFileManager::Get().MakeDirectory(*Folder, true);
		FParse::Value(FCommandLine::Get(), TEXT("StormSeconds="), Seconds);
		FParse::Value(FCommandLine::Get(), TEXT("StormRole="), Role);
		const auto Rule = [](const TCHAR* Table, const TCHAR* Column, const TCHAR* Owner, const TCHAR* Audience)
		{
			return FString::Printf(TEXT(R"({"table":"%s","version":1,"key":["id"],"columns":["id","%s"],)")
				TEXT(R"("audience":{"kind":"everyone",%s"group_columns":{}},"column_audiences":{"%s":"%s"},)")
				TEXT(R"("json_columns":[],"fields":[],"branch_limits":[]})"), Table, Column, Owner, Column, Audience);
		};
		const auto Compiled = Policy->Compile(Schema, {
			Rule(TEXT("wallet"), TEXT("credits"), TEXT(R"("owner_column":"id",)"), TEXT("owner")),
			Rule(TEXT("pulse"), TEXT("beat"), TEXT(""), TEXT("everyone"))});
		if (!Compiled.IsSuccess()) { Finish(TEXT("Policy ") + Compiled.Message); return false; }
		Identity = {Policy->Fingerprint, FESQLAuthority::Fingerprint({{TEXT("buy"), 1, {EESQLType::Integer}}}), TEXT("storm"), TEXT("none")};
		auto& Plan = Checkpoints.Plan;
		Plan.ProfileId = TEXT("storm");
		auto& Release = Plan.Releases.AddDefaulted_GetRef();
		Release.Version = 1;
		Release.Schema = Schema + FESQLAttachmentStore::Schema();
		Release.WorldSeed = TEXT("INSERT INTO wallet(id,credits) VALUES('ada',100000),('bo',100000),('mallory',100000) ON CONFLICT(id) DO NOTHING;")
			TEXT("INSERT INTO pulse VALUES(1,0) ON CONFLICT(id) DO NOTHING;");
		Checkpoints.Tables.Add({TEXT("wallet"), TEXT("id"), {TEXT("credits")}});
		if (World.GetNetMode() == NM_Client) return true;
		Role = TEXT("host");
		FESQLProfile Profile;
		Profile.Id = Plan.ProfileId;
		Profile.Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Storm.db"));
		Profile.Storage = EESQLStorage::Durable;
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
		Profile.bManagedWorld = true;
		Profile.Resident = {{TEXT("wallet")}, {TEXT("pulse")}};
		FESQLUpgradeReport Meta;
		auto Status = FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta);
		if (Status.IsSuccess()) Status = FESQLSession::Open(Profile, Server);
		if (!Status.IsSuccess()) { Finish(TEXT("World ") + Status.Message); return false; }
		Epoch = Meta.Epoch;
		// Trusted local fixture only. A real game resolves the handle through its own verified login.
		Gate = MakeShared<FESQLAuthority>(Server.ToSharedRef(), Epoch, [this](uint64 Handle, FString& Id, bool& bSpectator)
		{
			bSpectator = false;
			Id = Logins.FindRef(Handle);
			return !Id.IsEmpty();
		});
		if (!Gate->Register(TEXT("buy"), 1, {EESQLType::Integer}, [](const FString& Id, const TArray<FESQLValue>& Args, FESQLCommand& Out)
			{
				if (Args[0].IntegerValue < 1) return false;
				auto& Step = Out.Statements.AddDefaulted_GetRef();
				Step.Sql = TEXT("UPDATE wallet SET credits=credits-:price WHERE id=:id AND credits>=:price");
				Step.ExpectedChanges = 1;
				Step.Parameters.Add(TEXT("id"), FESQLValue::Text(Id));
				Step.Parameters.Add(TEXT("price"), FESQLValue::Integer(Args[0].IntegerValue));
				return true;
			}, 20, TEXT("insufficient_credits"))) { Finish(TEXT("Register")); return false; }
#if DO_ENABLE_NET_TEST
		FPacketSimulationSettings Net;
		Net.PktLoss = 5;
		Net.PktLag = 60;
		FParse::Value(FCommandLine::Get(), TEXT("StormLoss="), Net.PktLoss);
		FParse::Value(FCommandLine::Get(), TEXT("StormDelay="), Net.PktLag);
		World.GetNetDriver()->SetPacketSimulationSettings(Net);
#endif
		FFileHelper::SaveStringToFile(TEXT("ready"), *(Folder / TEXT("Ready.txt")));
		return true;
	}

	void Host(UWorld& World)
	{
		// Send what is finished, then update the authority, publish and pump again. An answer must not pass its data.
		for (auto& Link : Links) if (Link.Channel.IsValid() && Link.Channel->Ready()) Link.Channel->Pump();
		Server->Update();
		for (auto It = World.GetPlayerControllerIterator(); It; ++It)
		{
			auto* PC = It->Get();
			if (!PC || !PC->GetNetConnection() || Links.ContainsByPredicate([PC](const FLink& Link){ return Link.Controller == PC; })) continue;
			const FString& Url = PC->GetNetConnection()->RequestURL;
			const FString Player = UGameplayStatics::ParseOption(Url.Mid(FMath::Max(0, Url.Find(TEXT("?")))), TEXT("StormRole"));
			if (!Names.Contains(Player)) return Finish(TEXT("Unknown role in ") + Url);
			auto& Link = Links.AddDefaulted_GetRef();
			Link.Player = Player;
			Link.Controller = PC;
			Link.Handle = Links.Num();
			Logins.Add(Link.Handle, Player);
			FActorSpawnParameters Spawn;
			Spawn.Owner = PC;
			auto* Actor = World.SpawnActor<AESQLChannel>(Spawn);
			Link.Channel = Actor;
			uint64 Evicted = 0;
			if (!Actor || !Actor->BindHost(Gate.ToSharedRef(), Link.Handle, Link.Peer, Identity, Server->GetWorldId(), Epoch, Evicted))
				return Finish(TEXT("Host bind"));
			auto* Component = NewObject<UESQLAttachmentComponent>(PC);
			PC->AddInstanceComponent(Component);
			Component->SetAttachmentSession(Server.ToSharedRef());
			Component->NativePolicy = [Player](APlayerController*, const FString& Key, bool, int64, int32) { return Key == Player && Player != TEXT("mallory"); };
			Component->NativeGuestPolicy = [Player](APlayerController*) { return Player; };
			Component->RegisterComponent();
			FString Error;
			if (!Component->ConfigureGuestCheckpoints(Checkpoints, Error)) return Finish(Error);
			PC->ForceNetUpdate();
		}
		const double Now = FPlatformTime::Seconds();
		if (Links.Num() == Names.Num() && !Start) Start = Now;
		// The world never rests while the guests play.
		if (Start && Now - Start < Seconds + 5)
		{
			++HostWrites;
			FESQLCommand Beat;
			auto& Step = Beat.Statements.AddDefaulted_GetRef();
			Step.Sql = TEXT("UPDATE pulse SET beat=beat+1");
			Step.ExpectedChanges = 1;
			Server->Write(MoveTemp(Beat), [this](FESQLResult Result) { if (!Result.IsSuccess()) ++HostRefused; });
		}
		MostPending = FMath::Max(MostPending, Server->NumPending());
		TSharedPtr<const FESQLResidentCut> Cut;
		for (auto& Link : Links)
		{
			auto* Actor = Link.Channel.Get();
			if (!Actor || !Actor->Ready() || !Gate->IsConnected(Link.Handle)) continue;
			if (Link.Published != Server->GetRevision())
			{
				if (!Cut) Cut = Server->PinResidents({TEXT("wallet"), TEXT("pulse")});
				if (Cut && Actor->Publish(Policy, Cut.ToSharedRef(), {})) Link.Published = Server->GetRevision();
			}
			Actor->Pump();
		}
		if (Now < NextReport) return;
		NextReport = Now + 0.5;
		auto Data = MakeShared<FJsonObject>();
		Data->SetNumberField(TEXT("host_writes"), HostWrites);
		Data->SetNumberField(TEXT("host_refused"), HostRefused);
		Data->SetNumberField(TEXT("most_pending"), MostPending);
		Data->SetBoolField(TEXT("iris"), World.GetNetDriver()->IsUsingIrisReplication());
		for (const auto& Link : Links)
		{
			const auto* Row = Server->FindRow(TEXT("wallet"), FESQLKey({FESQLValue::Text(Link.Player)}));
			Data->SetNumberField(Link.Player + TEXT("_spent"), Row ? 100000 - (*Row)[1].IntegerValue : -1);
			Data->SetBoolField(Link.Player + TEXT("_connected"), Gate->IsConnected(Link.Handle));
		}
		Store(TEXT("State.json"), Data);
	}

	bool Bind(UWorld& World)
	{
		if (Channel.IsValid()) return true;
		for (TActorIterator<AESQLChannel> It(&World); It; ++It)
		{
			if (!It->GetOwner() || !It->HasActorBegunPlay()) continue;
			Channel = *It;
			Guest->OnReply = [this](int64 Number, EESQLStatus Status, const FString&) { Answer(Number, Status); };
			if (!It->BindGuest(Guest, Identity, Policy)) Finish(TEXT("Guest bind"));
			return false;
		}
		return false;
	}

	void Answer(int64 Number, EESQLStatus Status)
	{
		const double Now = FPlatformTime::Seconds();
		const int32 Index = Open.IndexOfByPredicate([Number](const FOrder& Order){ return Order.Number == Number; });
		if (Index == INDEX_NONE) return Finish(FString::Printf(TEXT("Second answer for %lld"), Number));
		if (Status == EESQLStatus::Busy)
		{
			++Busy;
			Open[Index].bResend = true;
			WaitUntil = Now + 1.1;
			return;
		}
		Slowest = FMath::Max(Slowest, Now - Open[Index].Sent);
		Open.RemoveAt(Index);
		if (Status != EESQLStatus::Completed) return Finish(FString::Printf(TEXT("Order %lld returned %d"), Number, int32(Status)));
		++Completed;
		const auto View = Guest->Replica.Session();
		const auto* Row = View ? View->FindRow(TEXT("wallet"), FESQLKey({FESQLValue::Text(Role)})) : nullptr;
		if (!Row || (*Row)[1].IntegerValue > 100000 - Number) Finish(FString::Printf(TEXT("Order %lld was answered before its data"), Number));
	}

	void Honest(UWorld& World)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Guest->Error.IsEmpty()) return Finish(TEXT("Disconnected, ") + Guest->Error);
		if (Start && Now - Start > Seconds + 60)
			return Finish(FString::Printf(TEXT("%d orders open, first %lld, transfer %d"), Open.Num(), Open.Num() ? Open[0].Number : 0, int32(bTransfer)));
		const bool bPlaying = !Start || Now - Start < Seconds;
		if (!Files.IsValid())
		{
			auto* PC = World.GetFirstPlayerController();
			auto* Component = PC ? PC->FindComponentByClass<UESQLAttachmentComponent>() : nullptr;
			if (Component && Component->IsRegistered())
			{
				Files = Component;
				Component->OnAttachmentFinishedNative.AddSP(AsShared(), &FRun::Transferred);
				Component->OnGuestCheckpointFinishedNative.AddSP(AsShared(), &FRun::Saved);
				Checkpoints.LocalPlayerId = Role;
				Checkpoints.Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Guest"));
				FString Error;
				if (!Component->ConfigureGuestCheckpoints(Checkpoints, Error)) return Finish(Error);
			}
		}
		if (Channel->Ready() && !Guest->Receiver.Stale())
		{
			if (!Start) Start = Now;
			if (Now >= WaitUntil)
				for (auto& Order : Open)
					if (Order.bResend) { Order.bResend = false; Channel->Request(Order.Number, TEXT("buy"), 1, {FESQLValue::Integer(1)}); }
			if (bPlaying && Now >= NextOrder && Now >= WaitUntil && Open.Num() < 12)
			{
				NextOrder = Now + 0.12;
				Open.Add({Next, Now, false});
				Channel->Request(Next++, TEXT("buy"), 1, {FESQLValue::Integer(1)});
			}
		}
		if (Start && Files.IsValid() && !bTransfer && bPlaying && Now >= NextFile)
		{
			NextFile = Now + 0.25;
			if (Now >= NextSave)
			{
				NextSave = Now + 2;
				bTransfer = Files->RequestGuestCheckpoint() != 0;
			}
			else if (Payload.IsEmpty())
			{
				for (int32 I = 0, Count = Random.RandRange(1, 40000); I < Count; ++I) Payload.Add(uint8(Random.RandHelper(256)));
				bTransfer = Files->UploadAttachment(Role, Revision, Payload) != 0;
			}
			else bTransfer = Files->DownloadAttachment(Role, Revision) != 0;
			if (!bTransfer) return Finish(TEXT("Transfer refused locally"));
		}
		if (Start && !bPlaying && Open.IsEmpty() && !bTransfer) Finish();
	}

	void Transferred(const FESQLAttachmentResult& Result)
	{
		bTransfer = false;
		if (Result.Status == EESQLAttachmentStatus::Busy) return;
		if (Result.Status != EESQLAttachmentStatus::Completed) return Finish(FString::Printf(TEXT("Transfer returned %d"), int32(Result.Status)));
		if (Result.bUpload)
		{
			++Uploads;
			Revision = Result.Revision;
			return;
		}
		++Downloads;
		if (Result.Bytes != Payload || Result.Revision != Revision) return Finish(TEXT("Downloaded bytes differ"));
		Payload.Reset();
	}

	void Saved(const FESQLGuestCheckpointResult& Result)
	{
		bTransfer = false;
		if (Result.Status == EESQLAttachmentStatus::Completed && Result.Rows == 1) ++Saves;
		else if (Result.Status != EESQLAttachmentStatus::Busy) Finish(FString::Printf(TEXT("Checkpoint returned %d. %s"), int32(Result.Status), *Result.Error));
	}

	int64 Odd()
	{
		static constexpr int64 Values[] = {0, 1, 2, -1, 16, 8192, MAX_int32, MIN_int32, MAX_int64, MAX_int64 - 1, MIN_int64};
		return Values[Random.RandHelper(UE_ARRAY_COUNT(Values))];
	}

	/** Every remote call of both classes with odd values, about 1,000 a second, long after the host has closed the channel. */
	void Hostile(UWorld& World)
	{
		const double Now = FPlatformTime::Seconds();
		auto* PC = World.GetFirstPlayerController();
		auto* Component = PC ? PC->FindComponentByClass<UESQLAttachmentComponent>() : nullptr;
		if (!Start && Channel->Ready() && !Guest->Receiver.Stale()) Start = Now;
		if (!Start) return;
		if (Now - Start > Seconds) return Finish();
		for (int32 I = 0; I < 30; ++I)
		{
			++Junk;
			TArray<uint8> Bytes;
			for (int32 Count = Random.RandHelper(3) ? 21 : Random.RandHelper(3000); Count > 0; --Count) Bytes.Add(uint8(Random.RandHelper(256)));
			switch (Random.RandHelper(Component ? 7 : 3))
			{
			case 0:
			{
				FRequestCall Order{Random.RandHelper(2) ? Guest->World : TEXT("x"), Random.RandHelper(2) ? Guest->Epoch : Odd(), Odd(),
					Random.RandHelper(2) ? TEXT("buy") : TEXT("drop"), int32(Random.RandRange(0, 2)), {}};
				for (int32 Arg = Random.RandHelper(4); Arg > 0; --Arg) Order.Arguments.Add(Random.RandHelper(2) ? FESQLValue::Integer(Odd()) : FESQLValue::Blob(Bytes));
				Call(*Channel, TEXT("ServerRequest"), MoveTemp(Order));
				break;
			}
			case 1: if (Bytes.Num()) Bytes[0] = uint8(0x62 + Random.RandHelper(5)); Call(*Channel, TEXT("ServerReceipt"), FBytesCall{Bytes}); break;
			case 2: Call(*Channel, TEXT("ServerHello"), FHelloCall{int32(Odd()), Identity.Projection, Identity.Commands, TEXT("other"), TEXT("none"), Odd(), Odd()}); break;
			case 3: Call(*Component, TEXT("ServerStartAttachment"), FStartCall{Junk, Random.RandHelper(2) ? TEXT("") : TEXT("ada"), Random.RandHelper(2) ? 0 : Odd(), Random.RandHelper(2) ? 0 : int32(Odd()), FGuid()}); break;
			case 4: Call(*Component, TEXT("ServerRequestDownloadPart"), FPullCall{Junk - 1, Random.RandHelper(2) ? INDEX_NONE : int32(Odd())}); break;
			case 5: Call(*Component, TEXT("ServerUploadPart"), FPartCall{Junk - 1, int32(Odd()), Bytes}); break;
			default: Call(*Component, TEXT("ServerStartAttachment"), FStartCall{Junk, TEXT(""), 0, 0, FGuid()}); break;
			}
		}
	}

	void Tick(UWorld& World)
	{
		if (!bStarted)
		{
			bStarted = true;
			if (!Setup(World)) return;
		}
		if (Server) return Host(World);
		if (bDone || !Bind(World) || bDone) return;
		if (Role == TEXT("mallory")) Hostile(World);
		else Honest(World);
	}
};
}

bool UESQLCommandStorm::ShouldCreateSubsystem(UObject* Outer) const
{
	return FParse::Param(FCommandLine::Get(), TEXT("ESQLStorm")) && Super::ShouldCreateSubsystem(Outer);
}

void UESQLCommandStorm::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UESQLCommandStorm::TickWorld);
}

void UESQLCommandStorm::TickWorld(UWorld* World, ELevelTick, float)
{
	if (!World || World != GetWorld() || World->bIsTearingDown || !World->HasBegunPlay() ||
		!World->GetNetDriver() || World->GetNetMode() == NM_Standalone) return;
	if (!Run) Run = MakeShared<ESQLProbe::Storm::FRun>();
	Run->Tick(*World);
}

void UESQLCommandStorm::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle);
	if (Run && Run->Server) Run->Server->Close();
	Run.Reset();
	Super::Deinitialize();
}
