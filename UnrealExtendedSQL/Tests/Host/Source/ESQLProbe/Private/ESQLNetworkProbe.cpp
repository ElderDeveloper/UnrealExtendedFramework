// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLNetworkProbe.h"

#include "ESQLChannel.h"
#include "ESQLAttachmentComponent.h"
#include "ESQLWorld.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"

namespace ESQLProbe::Network
{
static const FString Schema =
	TEXT("CREATE TABLE pilot(id TEXT PRIMARY KEY,crew TEXT NOT NULL,credits INTEGER NOT NULL,profile TEXT,note TEXT) STRICT;")
	TEXT("CREATE INDEX pilot_crew ON pilot(crew);")
	TEXT("CREATE TABLE crate(id TEXT PRIMARY KEY,owner TEXT,label TEXT) STRICT;CREATE INDEX crate_owner ON crate(owner);")
	TEXT("CREATE TABLE news(id INTEGER PRIMARY KEY,stage INTEGER NOT NULL,payload TEXT NOT NULL) STRICT;");

static const FString Seed =
	TEXT(R"(INSERT INTO pilot VALUES('ada','orion',100,'{"tools":[{"id":"gavel","hidden":"NESTED_FORBIDDEN"}]}','PRIVATE_CANARY'),)")
	TEXT(R"(('bo','orion',150,'{"tools":[{"id":"lens"}]}','PRIVATE_CANARY') ON CONFLICT(id) DO NOTHING;)")
	TEXT("INSERT INTO crate VALUES('one','ada','travel_kit') ON CONFLICT(id) DO NOTHING;")
	TEXT("INSERT INTO news VALUES(1,0,printf('%012000d',1)) ON CONFLICT(id) DO NOTHING;");

static TArray<FString> Rules()
{
	return {
		TEXT(R"({"table":"pilot","version":1,"key":["id"],"columns":["id","credits","profile"],
			"audience":{"kind":"everyone","owner_column":"id","group_columns":{"crew":"crew"}},
			"column_audiences":{"credits":"owner","profile":"everyone"},"json_columns":["profile"],
			"fields":[{"column":"profile","path":["tools",null,"id"],"type":"string","audience":"crew"}],"branch_limits":[]})"),
		TEXT(R"({"table":"crate","version":1,"key":["id"],"columns":["id","label"],
			"audience":{"kind":"owner","owner_column":"owner","group_columns":{}},
			"column_audiences":{"label":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})"),
		TEXT(R"({"table":"news","version":1,"key":["id"],"columns":["id","stage","payload"],
			"audience":{"kind":"everyone","group_columns":{}},
			"column_audiences":{"stage":"everyone","payload":"everyone"},"json_columns":[],"fields":[],"branch_limits":[]})")
	};
}

static void Add(FESQLCommand& Cmd, const FString& Sql)
{
	auto& Step = Cmd.Statements.AddDefaulted_GetRef();
	Step.Sql = Sql;
	Step.ExpectedChanges = 1;
}

static bool Store(const FString& Name, const FString& Text)
{
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("ESQLNet");
	return IFileManager::Get().MakeDirectory(*Dir, true) &&
		FFileHelper::SaveStringToFile(Text, *(Dir / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

static bool ContainsBytes(const TArray<uint8>& Bytes, const ANSICHAR* Text)
{
	const int32 Length = FCStringAnsi::Strlen(Text);
	for (int32 I = 0; I + Length <= Bytes.Num(); ++I)
		if (Bytes[I] == uint8(Text[0]) && FMemory::Memcmp(Bytes.GetData() + I, Text, Length) == 0) return true;
	return false;
}

struct FRemote
{
	TWeakObjectPtr<AESQLChannel> Actor;
	TSharedRef<FESQLPeer> Peer = MakeShared<FESQLPeer>();
	int64 ProjectedAt = -1;
	double StartedAt = 0;
};

struct FRun : TSharedFromThis<FRun>
{
	TSharedRef<FESQLPolicy> Policy = MakeShared<FESQLPolicy>();
	FESQLJoin Identity;
	TSharedPtr<FESQLSession> Server;
	TSharedPtr<FESQLAuthority> Authority;
	TArray<FRemote> Peers;
	TArray<FString> Logins;
	TWeakObjectPtr<UWorld> FirstMap;
	int64 RetiredBytes = 0;
	bool bChangingMap = false;
	int32 Channels = 0;
	int32 ReadsAtJoin = 0;
	TSharedRef<FESQLGuest> Guest = MakeShared<FESQLGuest>();
	TWeakObjectPtr<AESQLChannel> GuestActor;
	FString Role, Player;
	bool bDone = false, bInitialized = false, bIris = false, bBusy = false, bJoinWrite = false;
	int64 Epoch = 0, Bytes = 0, HiddenBefore = -1, HiddenBytes = -1;
	int32 PeakBytes = 0, PeakMessages = 0, Replies = 0, LastStage = -1;
	int64 Batches = 0, SqlRevisions = 0;
	double Lag = 0;
	TArray<uint8> Received;
	TWeakObjectPtr<UESQLAttachmentComponent> Attachment;
	FESQLGuestCheckpointOptions Checkpoints;
	FString SavedProfile;
	bool bCheckpointVerified = false;
	double AttachDeadline = 0;
	TArray<uint8> AttachmentPayload;
	bool bAttachmentDenied = false, bAttachmentCached = false;
	bool bMismatch = false;
	int32 Loss = 5, Delay = 60;

	void Finish(const FString& Error = {})
	{
		if (bDone) return;
		bDone = true;
		auto Data = MakeShared<FJsonObject>();
		Data->SetBoolField(TEXT("passed"), Error.IsEmpty());
		Data->SetStringField(TEXT("error"), Error);
		Data->SetStringField(TEXT("role"), Role);
		Data->SetBoolField(TEXT("iris"), bIris);
		Data->SetNumberField(TEXT("bytes"), Bytes);
		Data->SetNumberField(TEXT("channels"), Channels);
		if (bMismatch) Data->SetBoolField(TEXT("catalog_rejected"), Error.IsEmpty());
		if (Role == TEXT("client"))
		{
			Data->SetStringField(TEXT("player"), Player);
			Data->SetNumberField(TEXT("batches"), Batches);
			Data->SetNumberField(TEXT("sql_revisions"), SqlRevisions);
			Data->SetNumberField(TEXT("stage"), LastStage);
			Data->SetNumberField(TEXT("buy_replies"), Replies);
			Data->SetNumberField(TEXT("overlapping_reads"), ReadsAtJoin);
			Data->SetNumberField(TEXT("pre_flush_polls"), Guest->FlushPolls);
			Data->SetNumberField(TEXT("pre_flush_applies"), Guest->FlushApplies);
			Data->SetNumberField(TEXT("attachment_bytes"), AttachmentPayload.Num());
			Data->SetBoolField(TEXT("attachment_denied"), bAttachmentDenied);
			Data->SetBoolField(TEXT("attachment_cached"), bAttachmentCached);
			Data->SetBoolField(TEXT("checkpoint_verified"), bCheckpointVerified);
		}
		else
		{
			Data->SetNumberField(TEXT("peak_bytes"), PeakBytes);
			Data->SetNumberField(TEXT("peak_messages"), PeakMessages);
			int32 Polls = 0, Sends = 0;
			for (const auto& Remote : Peers)
			{
				Polls += Remote.Peer->FlushPolls;
				Sends += Remote.Peer->FlushSends;
			}
			Data->SetNumberField(TEXT("pre_flush_polls"), Polls);
			Data->SetNumberField(TEXT("pre_flush_sends"), Sends);
			Data->SetNumberField(TEXT("lag_ms"), Lag);
			Data->SetNumberField(TEXT("hidden_bytes"), HiddenBytes);
			Data->SetBoolField(TEXT("join_write"), bJoinWrite);
			Data->SetNumberField(TEXT("loss_percent"), Loss);
			Data->SetNumberField(TEXT("delay_ms"), Delay);
		}
		FString Json;
		FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Json));
		Store(TEXT("Result.json"), Json);
	}

	void Start(UWorld& World, UNetDriver& Driver)
	{
		bInitialized = true;
		Role = World.GetNetMode() == NM_Client ? TEXT("client") :
			(World.GetNetMode() == NM_ListenServer ? TEXT("listen") : TEXT("dedicated"));
		bIris = Driver.IsUsingIrisReplication();
		const auto Compiled = Policy->Compile(Schema, Rules());
		if (!Compiled.IsSuccess()) return Finish(TEXT("Policy ") + Compiled.Message);
		Identity = {Policy->Fingerprint, FESQLAuthority::Fingerprint({
			{TEXT("buy"), 1, {EESQLType::Integer}}, {TEXT("finish"), 1, {}}}), TEXT("fixture-v1"), TEXT("none")};
		bMismatch = FParse::Param(FCommandLine::Get(), TEXT("ESQLCatalogMismatch"));
		if (bMismatch)
		{
			const bool bClient = Role == TEXT("client");
			if (bClient) Identity.Catalog = TEXT("fixture-v2");
			FESQLProfile Catalog;
			Catalog.Id = TEXT("mismatch");
			Catalog.InitialSchema = TEXT("CREATE TABLE prices(id INTEGER PRIMARY KEY) STRICT;");
			Catalog.InitialSchema += bClient ? TEXT("INSERT INTO prices VALUES(2);") :
				TEXT("INSERT INTO prices VALUES(1);CREATE INDEX price_id ON prices(id);");
			TArray<FString> Tables{TEXT("prices"), bClient ? TEXT("retired") : TEXT("new_table")};
			// Exercise a manifest spanning several owner-only fragments.
			for (int32 I = 0; I < 30; ++I) Tables.Add(FString::Printf(TEXT("public_%d"), I));
			for (int32 I = 1; I < Tables.Num(); ++I)
				Catalog.InitialSchema += TEXT("CREATE TABLE ") + Tables[I] + TEXT("(id INTEGER PRIMARY KEY) STRICT;");
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Fixture.db"));
			TSharedPtr<FESQLSession> Source;
			const auto Opened = FESQLSession::Open(Catalog, Source);
			if (!Opened.IsSuccess()) return Finish(Opened.Message);
			bool bCopied = false;
			Source->CopyTo(Path, [&](FESQLResult Value){ bCopied = Value.IsSuccess(); });
			Source->Close();
			FString Error;
			if (!bCopied || !UESQLCompatibility::FingerprintSQLCatalog(Path, Tables, Identity.Diagnostics, Error))
				return Finish(TEXT("Catalog fixture ") + Error);
		}
		auto& Plan = Checkpoints.Plan;
		Plan.ProfileId = TEXT("network");
		Plan.Players = {TEXT("ada"), TEXT("bo")};
		auto& Release = Plan.Releases.AddDefaulted_GetRef();
		Release.Version = 1;
		Release.Schema = Schema + FESQLAttachmentStore::Schema();
		Release.WorldSeed = Seed;
		Release.PlayerSeed = TEXT("INSERT INTO pilot(id,crew,credits) VALUES(:player,'orion',0) ON CONFLICT(id) DO NOTHING;");
		Checkpoints.Tables.Add({TEXT("pilot"), TEXT("id"), {TEXT("crew"), TEXT("credits")}});
		if (Role == TEXT("client")) return;
		FESQLProfile Profile;
		Profile.Id = Plan.ProfileId;
		Profile.Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Network.db"));
		Profile.Storage = EESQLStorage::Durable;
		Profile.OpenMode = EESQLOpenMode::OpenExisting;
		Profile.bManagedWorld = true;
		for (const TCHAR* Name : {TEXT("pilot"), TEXT("crate"), TEXT("news")})
			Profile.Resident.Add({Name, {}, false});
		FESQLUpgradeReport Meta;
		auto Status = FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta);
		if (Status.IsSuccess()) Status = FESQLSession::Open(Profile, Server);
		if (!Status.IsSuccess()) return Finish(TEXT("World ") + Status.Message);
		Epoch = Meta.Epoch;
		// Trusted local fixture only. Neither identity nor account comes from a guest RPC.
		Authority = MakeShared<FESQLAuthority>(Server.ToSharedRef(), Epoch, [](uint64 Handle, FString& Id, bool& Spectator)
		{
			Spectator = false;
			Id = Handle % 2 == 1 ? TEXT("ada") : TEXT("bo");
			return Handle >= 1 && Handle <= 4;
		});
		const bool Buy = Authority->Register(TEXT("buy"), 1, {EESQLType::Integer},
			[](const FString& Id, const TArray<FESQLValue>& Args, FESQLCommand& Cmd)
			{
				if (Args[0].IntegerValue != 35) return false;
				Add(Cmd, TEXT("UPDATE pilot SET credits=credits-35 WHERE id=:id AND credits>=35"));
				Cmd.Statements.Last().Parameters.Add(TEXT("id"), FESQLValue::Text(Id));
				Add(Cmd, TEXT("UPDATE news SET stage=2 WHERE stage=1"));
				return true;
			});
		const bool Done = Authority->Register(TEXT("finish"), 1, {},
			[](const FString& Id, const TArray<FESQLValue>&, FESQLCommand& Cmd)
			{
				if (Id != TEXT("ada")) return false;
				Add(Cmd, TEXT("UPDATE news SET stage=3 WHERE stage=2"));
				return true;
			});
		if (!Buy || !Done || !Store(TEXT("Ready.txt"), Role)) return Finish(TEXT("Registration"));
	}

	void Write(std::initializer_list<const TCHAR*> Sql)
	{
		FESQLCommand Cmd;
		for (const auto* Text : Sql) Add(Cmd, Text);
		bBusy = true;
		Server->Write(MoveTemp(Cmd), [this](FESQLResult Result)
		{
			bBusy = false;
			if (!Result.IsSuccess()) Finish(TEXT("Write ") + Result.Message);
		});
	}

	bool Emulate(UNetDriver& Driver)
	{
#if DO_ENABLE_NET_TEST
		FParse::Value(FCommandLine::Get(), TEXT("ESQLLoss="), Loss);
		FParse::Value(FCommandLine::Get(), TEXT("ESQLDelay="), Delay);
		FPacketSimulationSettings Settings;
		Settings.PktLoss = Loss;
		Settings.PktLag = Delay;
		Driver.SetPacketSimulationSettings(Settings);
		return Driver.PacketSimulationSettings.PktLoss == Loss && Driver.PacketSimulationSettings.PktLag == Delay;
#else
		return false;
#endif
	}

	void Host(UWorld& World, UNetDriver& Driver)
	{
		Server->Update();
		if (bChangingMap && FirstMap.Get() == &World) return;
		if (Peers.IsEmpty() || bChangingMap)
		{
			TArray<APlayerController*> Controllers;
			for (auto It = World.GetPlayerControllerIterator(); It; ++It)
				if (It->IsValid() && It->Get()->GetNetConnection()) Controllers.Add(It->Get());
			if (Controllers.Num() != 2) return;
			if (!Emulate(Driver)) return Finish(TEXT("Packet simulation unavailable"));
			for (auto* PC : Controllers)
			{
				const auto* State = PC->GetPlayerState<APlayerState>();
				if (!State || !State->GetUniqueId().IsValid()) return Finish(TEXT("Missing loopback identity"));
				const FString Login = State->GetUniqueId().ToString();
				const int32 Index = Logins.AddUnique(Login);
				if (Index >= 2 || (!bChangingMap && Index != Peers.Num())) return Finish(TEXT("Changed loopback identity"));
				FActorSpawnParameters Spawn;
				Spawn.Owner = PC;
				auto* Channel = World.SpawnActor<AESQLChannel>(Spawn);
				auto& Peer = bChangingMap ? Peers[Index] : Peers.AddDefaulted_GetRef();
				const uint64 Handle = Index + (bChangingMap ? 3 : 1);
				Peer.Actor = Channel;
				Peer.ProjectedAt = -1;
				uint64 Evicted = 0;
				if (!Channel || !Channel->BindHost(Authority.ToSharedRef(), Handle, Peer.Peer, Identity,
					Server->GetWorldId(), Epoch, Evicted) || Evicted) return Finish(TEXT("Connection proof"));
				++Channels;
			}
			bChangingMap = false;
		}
		if (bMismatch)
		{
			if (!Authority->IsConnected(1) && !Authority->IsConnected(2)) Finish();
			return;
		}
		for (auto& Peer : Peers)
		{
			if (!Peer.Actor.IsValid()) return Finish(TEXT("Actor lost"));
			if (!Peer.Actor->Ready()) return;
		}
		bool AllIdle = true;
		Bytes = RetiredBytes;
		const auto* News = Server->FindRow(TEXT("news"), FESQLKey({FESQLValue::Integer(1)}));
		if (!News) return Finish(TEXT("Authority missing stage"));
		const int32 Stage = int32((*News)[1].IntegerValue);
		if (Stage != LastStage) { LastStage = Stage; Store(TEXT("Stage.txt"), LexToString(Stage)); }
		TSharedPtr<const FESQLResidentCut> Cut;
		for (auto& Peer : Peers)
		{
			auto* Channel = Peer.Actor.Get();
			if (Peer.ProjectedAt != Server->GetRevision())
			{
				if (!Cut) Cut = Server->PinResidents({TEXT("news"), TEXT("pilot"), TEXT("crate")});
				FESQLViewer Viewer;
				Viewer.Player = Peer.Peer->Player;
				const auto* Self = Server->FindRow(TEXT("pilot"), FESQLKey({FESQLValue::Text(Viewer.Player)}));
				if (!Self || !Cut)
					return Finish(TEXT("Authority capture"));
				Viewer.Groups.Add(TEXT("crew"), (*Self)[1].TextValue);
				if (!Channel->Publish(Policy, Cut.ToSharedRef(), MoveTemp(Viewer))) return Finish(TEXT("Projection"));
				Peer.ProjectedAt = Server->GetRevision();
				if (!Channel->Idle() && !Peer.StartedAt) Peer.StartedAt = FPlatformTime::Seconds();
			}
			Channel->Pump();
			Bytes += Channel->BytesSent;
			PeakBytes = FMath::Max(PeakBytes, Channel->PeakBytes);
			PeakMessages = FMath::Max(PeakMessages, Channel->PeakMessages);
			if (!Channel->Idle()) AllIdle = false;
			else if (Peer.StartedAt > 0)
			{
				Lag = FMath::Max(Lag, 1000. * (FPlatformTime::Seconds() - Peer.StartedAt));
				Peer.StartedAt = 0;
			}
		}
		if (bBusy || bDone) return;
		if (Stage == 0 && !bJoinWrite)
		{
			if (AllIdle) return Finish(TEXT("Missing join overlap"));
			if (!Bytes) return;
			bJoinWrite = true;
			Write({TEXT("UPDATE news SET stage=1")});
			return;
		}
		if (!AllIdle) return;
		if (Stage == 3 && HiddenBefore < 0)
		{
			HiddenBefore = Bytes;
			Write({TEXT("UPDATE pilot SET note='HIDDEN_CHANGE',profile=replace(profile,'NESTED_FORBIDDEN','INNER_CHANGE') WHERE id='ada'")});
		}
		else if (Stage == 3 && Channels == 2)
		{
			HiddenBytes = Bytes - HiddenBefore;
			if (HiddenBytes != 0) return Finish(TEXT("Hidden-only traffic"));
			RetiredBytes = Bytes;
			FirstMap = &World;
			bChangingMap = true;
			if (!World.ServerTravel(TEXT("/Engine/Maps/Entry?esql_return=1"))) Finish(TEXT("Server travel rejected"));
		}
		else if (Stage == 3)
		{
			if (Channels != 4 || Peers[0].Peer->Sender.Stream() < 2 || Peers[1].Peer->Sender.Stream() < 2)
				return Finish(TEXT("Missing replacement stream"));
			Write({TEXT("UPDATE crate SET owner='bo'"), TEXT("UPDATE pilot SET crew='zenith' WHERE id='bo'"), TEXT("UPDATE news SET stage=4")});
		}
		else if (Stage == 4)
		{
			const auto* Wallet = Server->FindRow(TEXT("pilot"), FESQLKey({FESQLValue::Text(TEXT("ada"))}));
			if (!Wallet || (*Wallet)[2].IntegerValue != 65 || !bJoinWrite || HiddenBytes || PeakBytes > 65536 || PeakMessages > 32)
				return Finish(TEXT("Final state"));
			// Start after the existing stream measurements. The controller's own
			// replicated component keeps attachment traffic off the SQL channel.
			for (const auto& Peer : Peers)
			{
				auto* PC = CastChecked<APlayerController>(Peer.Actor->GetOwner());
				auto* Component = NewObject<UESQLAttachmentComponent>(PC);
				PC->AddInstanceComponent(Component);
				Component->SetAttachmentSession(Server.ToSharedRef());
				Component->NativePolicy = [PlayerId = Peer.Peer->Player](APlayerController*, const FString& Key, bool, int64, int32)
				{
					return PlayerId == TEXT("ada") && Key == TEXT("ada_portrait");
				};
				Component->RegisterComponent();
				Component->NativeGuestPolicy = [PlayerId = Peer.Peer->Player](APlayerController*) { return PlayerId; };
				FString Error;
				if (!Component->ConfigureGuestCheckpoints(Checkpoints, Error)) return Finish(Error);
				PC->ForceNetUpdate();
			}
			Finish();
		}
	}

	void AttachmentReply(const FESQLAttachmentResult& Result)
	{
		if (bDone) return;
		if (Player == TEXT("bo"))
		{
			bAttachmentDenied = !Result.bUpload && Result.Status == EESQLAttachmentStatus::Denied && Result.Bytes.IsEmpty();
			if (!bAttachmentDenied) return Finish(TEXT("Expected private attachment denial"));
			return RequestCheckpoint();
		}
		if (Result.Status != EESQLAttachmentStatus::Completed || Result.Revision != 1 || !Attachment.IsValid())
			return Finish(FString::Printf(TEXT("Attachment request %lld returned status %d"), Result.Request, int32(Result.Status)));
		if (Result.bUpload)
		{
			if (Result.Request != 1 || !Attachment->DownloadAttachment(TEXT("ada_portrait"), 1))
				Finish(TEXT("Attachment upload reply"));
			return;
		}
		if (Result.Bytes != AttachmentPayload) return Finish(TEXT("Attachment payload differs"));
		if (Result.Request == 2 && !Result.bFromCache)
		{
			if (!Attachment->DownloadAttachment(TEXT("ada_portrait"), 1)) Finish(TEXT("Attachment cache request"));
			return;
		}
		bAttachmentCached = Result.Request == 3 && Result.bFromCache;
		if (!bAttachmentCached) return Finish(TEXT("Missing attachment cache confirmation"));
		RequestCheckpoint();
	}

	void RequestCheckpoint()
	{
		if (!Attachment.IsValid()) return Finish(TEXT("Missing checkpoint component"));
		Checkpoints.LocalPlayerId = Player;
		Checkpoints.Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Guest"));
		FString Error;
		if (!Attachment->ConfigureGuestCheckpoints(Checkpoints, Error)) return Finish(Error);
		Attachment->OnGuestCheckpointFinishedNative.AddSP(AsShared(), &FRun::CheckpointReply);
		if (!Attachment->RequestGuestCheckpoint()) Finish(TEXT("Checkpoint request refused"));
	}

	void CheckpointReply(const FESQLGuestCheckpointResult& Result)
	{
		if (Result.Status != EESQLAttachmentStatus::Completed || Result.Rows != 1 || Result.Path.IsEmpty() || !Attachment.IsValid())
			return Finish(FString::Printf(TEXT("Checkpoint %d. %s"), int32(Result.Status), *Result.Error));
		if (!Result.bLookup)
		{
			SavedProfile = Result.Path;
			if (!Attachment->FindLatestGuestCheckpointAsync()) Finish(TEXT("Checkpoint lookup refused"));
			return;
		}
		if (SavedProfile != Result.Path) return Finish(TEXT("Background lookup returned the wrong checkpoint"));
		bCheckpointVerified = true;
		Finish();
	}

	void TestAttachment(UWorld& World)
	{
		if (FPlatformTime::Seconds() >= AttachDeadline) return Finish(TEXT("Attachment component or response timeout"));
		if (Attachment.IsValid()) return;
		auto* PC = World.GetFirstPlayerController();
		auto* Component = PC ? PC->FindComponentByClass<UESQLAttachmentComponent>() : nullptr;
		if (!Component || !Component->IsRegistered()) return;
		Attachment = Component;
		Component->OnAttachmentFinishedNative.AddSP(AsShared(), &FRun::AttachmentReply);
		if (Player == TEXT("bo"))
		{
			if (!Component->DownloadAttachment(TEXT("ada_portrait"))) Finish(TEXT("Attachment denial request"));
			return;
		}
		for (int32 I = 0; I < 2 * 8192 + 37; ++I) AttachmentPayload.Add(uint8(I * 17 + I / 256));
		if (!Component->UploadAttachment(TEXT("ada_portrait"), 0, AttachmentPayload)) Finish(TEXT("Attachment upload request"));
	}

	void Client(UWorld& World)
	{
		if (AttachDeadline > 0) return TestAttachment(World);
		if (!GuestActor.IsValid())
		{
			for (TActorIterator<AESQLChannel> It(&World); It; ++It)
			{
				if (!It->GetOwner() || !It->HasActorBegunPlay()) continue;
				GuestActor = *It;
				++Channels;
				Guest->InspectReceived = [this](const TArray<uint8>& Packet)
				{
					if (ReadsAtJoin < Channels)
					{
						++ReadsAtJoin;
						FESQLStatement Read;
						Read.Sql = TEXT("SELECT count(*) FROM pilot");
						Guest->Replica.Session()->Read(Read, [this](FESQLResult Answer)
						{
							if (!Answer.IsSuccess() || Answer.Rows.Num() != 1 ||
								Answer.Rows[0][0].IntegerValue != (Channels == 1 ? 0 : 2))
								Finish(TEXT("Read crossed a replica transaction"));
						});
					}
					Bytes += Packet.Num();
					Received.Append(Packet);
					if (Bytes > 128 * 1024) Finish(TEXT("Payload bound"));
				};
				Guest->OnReply = [this](int64 Number, EESQLStatus Status, const FString& Reason)
				{
					if (Status != EESQLStatus::Completed || !Reason.IsEmpty()) return Finish(TEXT("Command refused"));
					if (Number == 1)
					{
						// Observe the installed data directly, even if both RPCs arrived in this frame.
						auto View = Guest->Replica.Session();
						const auto* Wallet = View->FindRow(TEXT("pilot"), FESQLKey({FESQLValue::Text(TEXT("ada"))}));
						if (!Wallet || (*Wallet)[1].IntegerValue != 65) return Finish(TEXT("Reply before purchase"));
						// Treat the first result as lost. Reuse the exact request and price.
						if (++Replies == 1) GuestActor->Request(1, TEXT("buy"), 1, {FESQLValue::Integer(35)});
						else if (Replies == 2) GuestActor->Request(2, TEXT("finish"), 1, {});
						else Finish(TEXT("Duplicate reply"));
					}
				};
				if (!It->BindGuest(Guest, Identity, Policy)) return Finish(TEXT("Guest bind"));
				break;
			}
			return;
		}
		if (bMismatch)
		{
			if (GuestActor->Ready() || Guest->Replica.Session() || Bytes) return Finish(TEXT("Rejected guest received data"));
			if (Guest->Error.IsEmpty()) return;
			const auto& Report = Guest->CatalogReport;
			if (Guest->Error != TEXT("catalog") || !Report.bComparedSchema ||
				Report.ChangedIndexes != TArray<FString>{TEXT("prices")} || Report.ChangedRows != TArray<FString>{TEXT("prices")} ||
				Report.Changed != TArray<FString>{TEXT("prices")} ||
				Report.ExtraOnGuest != TArray<FString>{TEXT("retired")} ||
				Report.MissingOnGuest != TArray<FString>{TEXT("new_table")})
				return Finish(TEXT("Missing or incorrect catalog comparison"));
			return Finish();
		}
		if (!Guest->Error.IsEmpty()) return Finish(Guest->Error);
		if (Guest->Receiver.Stale() || !Guest->Replica.Session()) return;
		auto SQL = Guest->Replica.Session();
		// The resume handshake confirms one unchanged cut. Count it on the stream,
		// while also proving it did not rewrite the committed SQL replica.
		if (Guest->Receiver.Applied() == Batches) return;
		Batches = Guest->Receiver.Applied();
		SqlRevisions = SQL->GetRevision();
		const auto* News = SQL->FindRow(TEXT("news"), FESQLKey({FESQLValue::Integer(1)}));
		const auto* Ada = SQL->FindRow(TEXT("pilot"), FESQLKey({FESQLValue::Text(TEXT("ada"))}));
		const auto* Bo = SQL->FindRow(TEXT("pilot"), FESQLKey({FESQLValue::Text(TEXT("bo"))}));
		const auto* Crate = SQL->FindRow(TEXT("crate"), FESQLKey({FESQLValue::Text(TEXT("one"))}));
		if (!News || !Ada || !Bo || News->Num() != 4 || Ada->Num() != 4 || Bo->Num() != 4 || (*News)[2].TextValue.Len() != 12000)
			return Finish(TEXT("Incomplete transaction"));
		const int32 Stage = int32((*News)[1].IntegerValue);
		if (Stage < LastStage || Stage > 4) return Finish(TEXT("Stage order"));
		const bool bAda = (*Ada)[1].Type == EESQLType::Integer;
		const auto& Self = bAda ? *Ada : *Bo;
		const auto& Other = bAda ? *Bo : *Ada;
		const int64 Expected = bAda ? (Stage >= 2 ? 65 : 100) : 150;
		const bool HasOtherTool = Other[2].TextValue.Contains(bAda ? TEXT("lens") : TEXT("gavel"));
		if (Self[1].IntegerValue != Expected || !(Self[3].IntegerValue & 2) || Other[1].Type != EESQLType::Null ||
			(Other[3].IntegerValue & 2) || HasOtherTool != (Stage < 4) || (!!Crate != (bAda != (Stage == 4))) ||
			!Self[2].TextValue.Contains(bAda ? TEXT("gavel") : TEXT("lens"))) return Finish(TEXT("Incorrect recipient view"));
		Player = bAda ? TEXT("ada") : TEXT("bo");
		for (auto* Hidden : {"PRIVATE_CANARY", "NESTED_FORBIDDEN", "HIDDEN_CHANGE", "INNER_CHANGE"})
			if (ContainsBytes(Received, Hidden)) return Finish(TEXT("Private payload"));
		if (Stage == 1 && LastStage < 1 && bAda) GuestActor->Request(1, TEXT("buy"), 1, {FESQLValue::Integer(35)});
		LastStage = Stage;
		Store(TEXT("Stage.txt"), LexToString(Stage));
		if (Stage == 4)
		{
			if (Batches != SqlRevisions + 1) return Finish(TEXT("Expected one unchanged resume"));
			if (Replies != (bAda ? 2 : 0) || Batches < 5 || Channels != 2 || Guest->Receiver.Stream() < 2)
				return Finish(TEXT("Incomplete replay or reconnect"));
			AttachDeadline = FPlatformTime::Seconds() + 60;
		}
	}
};
}

bool UESQLNetworkProbe::ShouldCreateSubsystem(UObject* Outer) const
{
	return FParse::Param(FCommandLine::Get(), TEXT("ESQLNetProbe")) && Super::ShouldCreateSubsystem(Outer);
}

void UESQLNetworkProbe::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TickHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &UESQLNetworkProbe::TickWorld);
}

void UESQLNetworkProbe::TickWorld(UWorld* World, ELevelTick, float)
{
	if (!World || World != GetWorld() || World->bIsTearingDown || !World->HasBegunPlay() ||
		!World->GetNetDriver() || World->GetNetMode() == NM_Standalone) return;
	if (FParse::Param(FCommandLine::Get(), TEXT("ESQLSoak"))) return TickSoak(*World);
	if (!Run) Run = MakeShared<ESQLProbe::Network::FRun>();
	if (!Run->bInitialized) Run->Start(*World, *World->GetNetDriver());
	if (Run->bDone)
	{
		// Preserve the stream report and keep delivering the authority's
		// attachment callbacks while the two guest processes finish.
		if (Run->Server) Run->Server->Update();
		return;
	}
	if (World->GetNetMode() == NM_Client) Run->Client(*World);
	else Run->Host(*World, *World->GetNetDriver());
}

void UESQLNetworkProbe::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle);
	StopSoak();
	if (Run && Run->Server) Run->Server->Close();
	Run.Reset();
	Super::Deinitialize();
}
