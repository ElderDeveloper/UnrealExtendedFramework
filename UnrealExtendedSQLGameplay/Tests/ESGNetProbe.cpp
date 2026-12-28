// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGNetProbe.h"

#include "ESGPlan.h"
#include "ESQLSubsystem.h"
#include "ESQLWorld.h"
#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#if ESG_PROBE_ACTIONS
#include "ESGActionView.h"
#endif
#if ESG_PROBE_EFFECTS
#include "ESGEffectAction.h"
#include "ESGEffectTimer.h"
#endif
#if ESG_PROBE_ATTRIBUTES
#include "ESGAttributeWatch.h"
#include "ESQLWrites.h"
#endif

namespace ESQLProbe::GameplayNet
{
// One probe world per process. Require the live driver to acknowledge the impairment.
static bool bIris = false;
static FString Role;
static int32 PolicyCalls = 0;
static int32 Connections = 0;
static bool bCommitted = false, bLost = false;
static bool Reconnect() { return FParse::Param(FCommandLine::Get(), TEXT("ESGReconnect")); }
static bool LostGuest() { return FParse::Param(FCommandLine::Get(), TEXT("ESGLostGuest")); }
static bool ConfigureTransport(UWorld* World)
{
	auto* Driver = World ? World->GetNetDriver() : nullptr;
	if (!Driver) return false;
	Role = World->GetNetMode() == NM_Client ? TEXT("guest") :
		World->GetNetMode() == NM_ListenServer ? TEXT("listen") : TEXT("dedicated");
	bIris = Driver->IsUsingIrisReplication();
#if DO_ENABLE_NET_TEST
	FPacketSimulationSettings Settings;
	Settings.PktLoss = 5;
	Settings.PktLag = 60;
	Driver->SetPacketSimulationSettings(Settings);
	return Driver->PacketSimulationSettings.PktLoss == 5 && Driver->PacketSimulationSettings.PktLag == 60;
#else
	return false;
#endif
}

static FString Directory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ESGNet"));
}

static void Store(const FString& File, const FString& Data)
{
	IFileManager::Get().MakeDirectory(*Directory(), true);
	FFileHelper::SaveStringToFile(Data, *(Directory() / File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

static void Finish(const FString& Error, int32 Calls = 0, int64 Balance = -1, const FString& PublicCode = {})
{
	FJsonObject Result;
	Result.SetBoolField(TEXT("iris"), bIris);
	Result.SetStringField(TEXT("role"), Role);
	Result.SetBoolField(TEXT("passed"), Error.IsEmpty());
	Result.SetStringField(TEXT("error"), Error);
	Result.SetNumberField(TEXT("calls"), Calls);
	Result.SetNumberField(TEXT("balance"), Balance);
	Result.SetStringField(TEXT("public_reason"), PublicCode);
	Result.SetNumberField(TEXT("connections"), Connections);
	Result.SetBoolField(TEXT("disconnected"), bLost);
	Store(TEXT("Result.json"), ESG::Json(Result));
}
}

#include "ESGChestProbe.inl"
#include "ESGInventoryProbe.inl"
#if ESG_PROBE_NARRATIVE
#include "ESGNarrativeProbe.inl"
#else
void AESGProbeController::ServerNarrativeStep_Implementation(int32) {}
void AESGProbeController::ClientNarrativeView_Implementation(int32, int64, const FString&) {}
#endif
#include "ESGWorldProbe.inl"
#include "ESGViewProbe.inl"
#include "ESGLaneProbe.inl"
#include "ESGExpeditionProbe.inl"
#if ESG_PROBE_SCENARIOS
#include "ESGScenarioAuthority.h"
#include "ESGScenarioProbe.inl"
#endif
#if ESG_PROBE_ACTIONS
#include "ESGActionProbe.inl"
#endif
#if ESG_PROBE_EFFECTS
#include "ESGEffectProbe.inl"
#endif
#if ESG_PROBE_ATTRIBUTES
#include "ESGAttributeProbe.inl"
#endif

// UHT sees the same disposable controller in every module selection.
void AESGProbeController::ServerScenarioJoin_Implementation()
{
#if ESG_PROBE_SCENARIOS
	if (ScenarioNet.Enabled()) ScenarioNet.Join(this);
#endif
}

void AESGProbeController::ServerScenarioAck_Implementation(FGuid Grant, int32 Offset)
{
#if ESG_PROBE_SCENARIOS
	if (ScenarioNet.Enabled()) ScenarioNet.Ack(this,Grant,Offset);
#endif
}

void AESGProbeController::ClientScenarioPart_Implementation(FGuid Grant, int32 OfferId, int32 Offset, const TArray<uint8>& Payload, bool Final)
{
#if ESG_PROBE_SCENARIOS
	if (ScenarioNet.Enabled()) ScenarioNet.Part(this,Grant,OfferId,Offset,Payload,Final);
#endif
}

void AESGProbeController::ClientScenarioSeal_Implementation(FGuid Grant, bool Apply)
{
#if ESG_PROBE_SCENARIOS
	if (ScenarioNet.Enabled()) ScenarioNet.Resolve(this,Grant,Apply);
#endif
}

void AESGProbeController::ServerActionJoin_Implementation()
{
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) ActionNet.Join(this);
#endif
}

void AESGProbeController::ClientActionOffer_Implementation(FGuid Grant, int64 OfferedRevision)
{
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) ActionNet.Offer(this,Grant,OfferedRevision);
#endif
}

void AESGProbeController::ServerActionAck_Implementation(int32 Step)
{
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) ActionNet.Ack(this,Step);
#endif
}

void AESGProbeController::ClientActionRow_Implementation(FGuid Grant, int64 Revision, int64 ActionRevision, int64 Sequence, int64 Pulse, uint8 Phase)
{
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) ActionNet.Row(this,Grant,Revision,ActionRevision,Sequence,Pulse,Phase);
#endif
}

void AESGProbeController::ClientActionCorrect_Implementation(FGuid Grant, int64 Revision, int64 Sequence)
{
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) ActionNet.Correct(this,Grant,Revision,Sequence);
#endif
}

void AESGProbeController::ClientPickCue_Implementation()
{
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) ActionNet.Cue(this);
#endif
}

void AESGProbeController::ServerEffectJoin_Implementation()
{
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) EffectNet.Join(this);
#endif
}

void AESGProbeController::ClientEffectOffer_Implementation(FGuid Grant, int64 OfferedRevision)
{
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) EffectNet.Offer(this,Grant,OfferedRevision);
#endif
}

void AESGProbeController::ServerEffectPing_Implementation(int32 Exchange)
{
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) EffectNet.Ping(this,Exchange);
#endif
}

void AESGProbeController::ClientEffectPong_Implementation(int32 Exchange, int64 HostMs)
{
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) EffectNet.Pong(this,Exchange,HostMs);
#endif
}

void AESGProbeController::ServerEffectStep_Implementation(int32 Step)
{
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) EffectNet.Step(this,Step);
#endif
}

void AESGProbeController::ClientEffectAnchor_Implementation(FGuid Grant, int32 Step, const TArray<int64>& Fields)
{
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) EffectNet.Anchor(this,Grant,Step,Fields);
#endif
}

void AESGProbeController::ServerAttributeJoin_Implementation()
{
#if ESG_PROBE_ATTRIBUTES
	if (AttributeNet.Enabled()) AttributeNet.Join(this);
#endif
}

void AESGProbeController::ClientAttributeView_Implementation(int32 Phase, const TArray<int32>& Changes, int64 OfferRevision)
{
#if ESG_PROBE_ATTRIBUTES
	if (AttributeNet.Enabled()) AttributeNet.Apply(this, Phase, Changes, OfferRevision);
#endif
}

void AESGProbeController::ServerAttributeAck_Implementation(int32 Phase)
{
#if ESG_PROBE_ATTRIBUTES
	if (AttributeNet.Enabled()) AttributeNet.Ack(this, Phase);
#endif
}

AESGProbeMode::AESGProbeMode()
{
	PlayerControllerClass = AESGProbeController::StaticClass();
}

void AESGProbeMode::StartPlay()
{
	Super::StartPlay();
	using namespace ESQLProbe::GameplayNet;
	if (!FParse::Param(FCommandLine::Get(), TEXT("ESGNetProbe"))) return;
	IFileManager::Get().MakeDirectory(*Directory(), true);
	FESQLProfile Profile;
	Profile.Id = TEXT("intent");
	Profile.Path = Directory() / TEXT("host.db");
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	if (FParse::Param(FCommandLine::Get(), TEXT("ESGScenarios")))
	{
#if ESG_PROBE_SCENARIOS
		if (ESG::OwnerOf(TEXT("scenario_read"))!=TEXT("scenarios")) return Finish(TEXT("enable Scenarios"));
		Profile.Tracked={TEXT("rule_scope")};
		Profile.Limits.ReadTimeoutMs=500;
#else
		return Finish(TEXT("build this probe with Scenarios"));
#endif
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ESGActions")))
	{
#if ESG_PROBE_ACTIONS
		if (!Reconnect() || ESG::OwnerOf(TEXT("dynamic_start"))!=TEXT("dynamic_actions"))
			return Finish(TEXT("enable Dynamic Actions and the reconnect harness"));
		Profile.Limits.ReadTimeoutMs=500;
#else
		return Finish(TEXT("build this probe with Dynamic Actions"));
#endif
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ESGEffects")))
	{
#if ESG_PROBE_EFFECTS
		if (ESG::OwnerOf(TEXT("effect_cancel_use"))!=TEXT("effects")) return Finish(TEXT("enable Effects in this profile"));
		Profile.Limits.ReadTimeoutMs=500;
#else
		return Finish(TEXT("build this probe with Effects"));
#endif
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("ESGAttributes")))
	{
#if ESG_PROBE_ATTRIBUTES
		if (!AttributeNet.Configure(Profile)) return Finish(TEXT("enable Attributes in this profile"));
#else
		return Finish(TEXT("build this probe with Attributes"));
#endif
	}
	if (ViewNet.Enabled())
	{
		Profile.Tracked = {TEXT("rule_scope")};
		Profile.Limits.MaxRows = 1024;
		Profile.Limits.ReadTimeoutMs = 500;
	}
	if (InventoryNet.Enabled() || ChestRace.Enabled())
	{
		Profile.Limits.MaxRows = 1024; // Full 512-event history plus item rows.
		// Five local processes share a scheduler. This is a network conservation test.
		// Keep the worker step budget and allow descheduling during each read.
		Profile.Limits.ReadTimeoutMs = 500;
	}
	FESQLWorldPlan Plan;
	Plan.ProfileId = Profile.Id;
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = ESG::Schema();
	FESQLUpgradeReport Upgrade;
#if ESG_PROBE_NARRATIVE
	if (!NarrativeNet.Enabled() || !NarrativeNet.Recovery())
#endif
	{
		const auto Prepared = FESQLWorld::Prepare(Plan, {}, Profile.Path, Upgrade);
		if (!Prepared.IsSuccess()) return Finish(TEXT("prepare ") + Prepared.Message);
	}
	auto* SQL = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	if (!SQL) return Finish(TEXT("subsystem"));
	TSharedPtr<FESQLSession> Db;
	const auto Opened = SQL->OpenSession(Profile, Db);
	if (!Opened.IsSuccess()) return Finish(TEXT("open ") + Opened.Message);
#if ESG_PROBE_SCENARIOS
	if (ScenarioNet.Enabled()) ScenarioNet.Session=Db;
#endif
	if (ChestRace.Enabled()) ChestRace.Session = Db;
	if (InventoryNet.Enabled()) InventoryNet.Session = Db;
	if (WorldNet.Enabled()) WorldNet.Session = Db;
#if ESG_PROBE_NARRATIVE
	if (NarrativeNet.Enabled()) NarrativeNet.Session = Db;
#endif
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) ActionNet.Session = Db;
#endif
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) EffectNet.Session = Db;
#endif
#if ESG_PROBE_ATTRIBUTES
	if (AttributeNet.Enabled()) AttributeNet.Session = Db;
#endif
	Store(TEXT("Ready.txt"), TEXT("ready"));
}

void AESGProbeMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	if (FParse::Param(FCommandLine::Get(), TEXT("ESGNetProbe")) && NewPlayer && !NewPlayer->IsLocalController())
		if (auto* Remote = Cast<AESGProbeController>(NewPlayer)) Remote->BindRemote();
}

void AESGProbeMode::Logout(AController* Exiting)
{
	using namespace ESQLProbe::GameplayNet;
#if ESG_PROBE_ATTRIBUTES
	if (AttributeNet.Enabled() && Exiting && !Exiting->IsLocalController()) AttributeNet.Left(Cast<AESGProbeController>(Exiting));
#endif
	if (InventoryNet.Enabled() && Exiting && !Exiting->IsLocalController()) InventoryNet.Left(Cast<AESGProbeController>(Exiting));
	if (ChestRace.Enabled() && Exiting && !Exiting->IsLocalController()) ChestRace.Left(Cast<AESGProbeController>(Exiting));
	if (Reconnect() && Connections == 1 && Exiting && !Exiting->IsLocalController())
	{
		bLost = true;
		Store(TEXT("Logout.txt"), TEXT("disconnected"));
	}
	Super::Logout(Exiting);
}

AESGProbeController::AESGProbeController()
{
	IntentChannel = CreateDefaultSubobject<UESGIntentComponent>(TEXT("GameplayIntents"));
}

void AESGProbeController::BindRemote()
{
	using namespace ESQLProbe::GameplayNet;
	if (!ESQLProbe::GameplayNet::ConfigureTransport(GetWorld()))
		return ESQLProbe::GameplayNet::Finish(TEXT("host transport"));
	++Connections;
	if (LaneNet.Enabled() || ViewNet.Enabled() || ExpeditionEnabled()) return;
#if ESG_PROBE_NARRATIVE
	if (NarrativeNet.Enabled()) return;
#endif
#if ESG_PROBE_SCENARIOS
	if (ScenarioNet.Enabled()) return;
#endif
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled())
	{
		GetWorld()->GetNetDriver()->ConnectionTimeout = 10.f;
		GetWorld()->GetNetDriver()->TimeoutMultiplierForUnoptimizedBuilds = 1.f;
		return;
	}
#endif
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) return;
#endif
#if ESG_PROBE_ATTRIBUTES
	if (AttributeNet.Enabled())
	{
		GetWorld()->GetNetDriver()->ConnectionTimeout = 15.f;
		GetWorld()->GetNetDriver()->TimeoutMultiplierForUnoptimizedBuilds = 1.f;
		return;
	}
#endif
	if (WorldNet.Enabled() || InventoryNet.Enabled() || ChestRace.Enabled())
	{
		GetWorld()->GetNetDriver()->ConnectionTimeout = 15.f;
		GetWorld()->GetNetDriver()->TimeoutMultiplierForUnoptimizedBuilds = 1.f;
		return;
	}
	if (Reconnect())
	{
		if (Connections > 2 || (Connections == 2 && (!bLost || !bCommitted))) return Finish(TEXT("unexpected login"));
		GetWorld()->GetNetDriver()->ConnectionTimeout = 10.f;
		GetWorld()->GetNetDriver()->InitialConnectTimeout = 15.f;
		GetWorld()->GetNetDriver()->TimeoutMultiplierForUnoptimizedBuilds = 1.f;
		if (Connections == 1)
			GetWorldTimerManager().SetTimer(Retry, this, &AESGProbeController::WatchCommit, .2f, true);
		else
			IntentChannel->NativePublicAction.BindLambda([](const FESGIntent& Offer, const FString& Reason, int32 Step)
			{
				return Offer.Verb == TEXT("spend") && Reason == TEXT("insufficient") && Step == 2 ? 1 : INDEX_NONE;
			});
	}
	IntentChannel->NativePolicy.BindUObject(this, &AESGProbeController::Resolve);
	if (!IntentChannel->BindGameplayPlayer(TEXT("intent"), TEXT("camp"), TEXT("ada")))
		ESQLProbe::GameplayNet::Finish(TEXT("binding"));
}

void AESGProbeController::WatchCommit()
{
	using namespace ESQLProbe::GameplayNet;
	auto Db = UESQLSubsystem::FindOpenSession(this, TEXT("intent"));
	if (!Db || bCommitted || Db->NumPending() || !PolicyCalls) return;
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT outcome FROM rule_receipt WHERE scope='camp' AND issuer='ada'");
	Db->Read(MoveTemp(Query), [](FESQLResult Data)
	{
		if (Data.IsSuccess() && Data.Rows.Num() == 1 && ESG::Bool(*ESG::Parse(Data.Rows[0][0].TextValue), TEXT("accepted")))
		{
			bCommitted = true;
			Store(TEXT("Committed.txt"), TEXT("accepted"));
		}
	});
}

FString AESGProbeController::Resolve(const FString& BoundPlayer, const FString& BoundScope, const FESGIntent& Offer)
{
	++ESQLProbe::GameplayNet::PolicyCalls;
	if (BoundPlayer != TEXT("ada") || BoundScope != TEXT("camp") || Offer.Target != TEXT("badge") ||
		Offer.Version != 1 || Offer.Selection != 0) return {};
	if (Offer.Verb == TEXT("claim")) return TEXT(R"({"when":{"ask":"rule_read","key":"badges","is":0},
		"do":[{"do":"rule_change","key":"badges","amount":1},{"do":"rule_change","key":"visits","amount":1}]})");
	// Exercise a real private insufficient-balance refusal. The component must redact this.
	if (Offer.Verb == TEXT("spend")) return TEXT(R"({"do":[{"do":"rule_change","key":"badges","amount":1},{"do":"rule_change","key":"badges","amount":-3}]})");
	return {};
}

void AESGProbeController::BeginPlay()
{
	Super::BeginPlay();
	if (GetNetMode() != NM_Client || !IsLocalController() || !FParse::Param(FCommandLine::Get(), TEXT("ESGNetProbe"))) return;
	if (!ESQLProbe::GameplayNet::ConfigureTransport(GetWorld()))
		return ESQLProbe::GameplayNet::Finish(TEXT("guest transport"));
	if (WorldNet.Enabled()) return ServerWorldAck(0);
	if (LaneNet.Enabled()) return LaneNet.Client(this);
	if (ViewNet.Enabled()) return ViewNet.Client(this);
	if (ExpeditionEnabled()) return ServerExpeditionReady();
#if ESG_PROBE_NARRATIVE
	if (NarrativeNet.Enabled()) return NarrativeNet.StartClient(this);
#endif
	if (InventoryNet.Enabled()) return InventoryNet.StartClient(this);
#if ESG_PROBE_SCENARIOS
	if (ScenarioNet.Enabled()) return ServerScenarioJoin();
#endif
#if ESG_PROBE_ACTIONS
	if (ActionNet.Enabled()) return ActionNet.StartClient(this);
#endif
#if ESG_PROBE_EFFECTS
	if (EffectNet.Enabled()) return EffectNet.StartClient(this);
#endif
#if ESG_PROBE_ATTRIBUTES
	if (AttributeNet.Enabled()) return AttributeNet.StartClient(this);
#endif
	if (ChestRace.Enabled())
	{
		if (!FParse::Value(FCommandLine::Get(), TEXT("ESGSeat="), ChestSeat) || ChestSeat < 1 || ChestSeat > 4)
			return ESQLProbe::GameplayNet::Finish(TEXT("invalid chest seat"));
		ServerChestJoin(ChestSeat);
		return;
	}
	OfferToSend.RequestId = FGuid::NewGuid();
	if (ESQLProbe::GameplayNet::Reconnect())
	{
		FString Guid;
		if (!FParse::Value(FCommandLine::Get(), TEXT("ESGRequest="), Guid) || !FGuid::Parse(Guid, OfferToSend.RequestId))
			return ESQLProbe::GameplayNet::Finish(TEXT("missing reconnect request"));
	}
	OfferToSend.Verb = TEXT("claim");
	OfferToSend.Target = TEXT("badge");
	IntentChannel->OnNativeReceipt.AddUObject(this, &AESGProbeController::Receive);
	IntentChannel->OnNativeBinding.AddUObject(this, &AESGProbeController::BindingChanged);
	if (ESQLProbe::GameplayNet::LostGuest()) ServerArmInterruption();
	GetWorldTimerManager().SetTimer(Retry, this, &AESGProbeController::TrySend, .05f, true);
}

void AESGProbeController::ServerArmInterruption_Implementation()
{
	using namespace ESQLProbe::GameplayNet;
	if (Reconnect() && Connections == 1 && !bCommitted) ClientArmInterruption();
}

void AESGProbeController::ClientArmInterruption_Implementation()
{
#if DO_ENABLE_NET_TEST
	if (!ESQLProbe::GameplayNet::LostGuest() || bCutReady) return;
	// Complete a reliable round trip before isolating the reply. The request
	// itself must be sent with no outgoing loss, even if the RPC flushes now.
	auto* Driver = GetWorld()->GetNetDriver();
	auto Settings = Driver->PacketSimulationSettings;
	Settings.PktLoss = 0;
	Driver->SetPacketSimulationSettings(Settings);
	bCutReady = Driver->PacketSimulationSettings.PktLoss == 0;
	if (!bCutReady) ESQLProbe::GameplayNet::Finish(TEXT("outgoing request loss"));
#endif
}

void AESGProbeController::TrySend()
{
	if (bWaiting || bDone || (ESQLProbe::GameplayNet::LostGuest() && !bCutReady)) return;
	if (!IntentChannel->SendGameplayIntent(OfferToSend)) return; // Wait for ClientBound.
	bWaiting = true;
#if DO_ENABLE_NET_TEST
	if (ESQLProbe::GameplayNet::LostGuest())
	{
		// A one-way cut also loses the NAK needed to resend a dropped request.
		auto* Driver = GetWorld()->GetNetDriver();
		auto Settings = Driver->PacketSimulationSettings;
		Settings.PktLoss = 0;
		Settings.PktIncomingLoss = 100;
		Driver->SetPacketSimulationSettings(Settings);
		if (Driver->PacketSimulationSettings.PktIncomingLoss != 100)
			return ESQLProbe::GameplayNet::Finish(TEXT("failed to cut incoming packets"));
		ESQLProbe::GameplayNet::Store(TEXT("Waiting.txt"), TEXT("incoming loss"));
	}
#endif
	if (IntentChannel->SendGameplayIntent(OfferToSend))
	{
		bDone = true;
		ESQLProbe::GameplayNet::Finish(TEXT("duplicate pending intent"));
	}
}

void AESGProbeController::Receive(FGuid RequestId, const FESGReceipt& Receipt)
{
	using namespace ESQLProbe::GameplayNet;
	if (bDone) return;
	bWaiting = false;
	++Replies;
	if (LostGuest()) return Finish(TEXT("first connection received an answer"));
	const bool bGrant = Replies <= (Reconnect() ? 1 : 2);
	const bool bReplay = Reconnect() ? Replies != 2 : Replies == 2;
	const bool bStep = Reconnect() && Replies == 2;
	if (RequestId != OfferToSend.RequestId || !Receipt.Terminal || Receipt.Accepted != bGrant ||
		Receipt.Replay != bReplay || Receipt.Revision != 1 || !Receipt.Output.IsEmpty() ||
		Receipt.HasFailedStep != bStep || Receipt.FailedStep != int32(bStep) ||
		(bGrant ? !Receipt.Reason.IsEmpty() : Receipt.Reason != TEXT("refused")))
	{
		bDone = true;
		return Finish(TEXT("unexpected receipt ") + LexToString(Replies), Replies, -1, Receipt.Reason);
	}
	if (!Reconnect() && Replies == 1) return; // Same key and old revision. Only the receipt can accept this.
	if (Replies == (Reconnect() ? 1 : 2))
	{
		OfferToSend.RequestId = FGuid::NewGuid();
		OfferToSend.Verb = TEXT("spend");
		OfferToSend.OfferedRevision = 1;
		return;
	}
	if (Reconnect())
	{
		bWaiting = true;
		if (Replies == 2) ServerWithdraw();
		else ServerRevoke();
		return;
	}
	bDone = true;
	GetWorldTimerManager().ClearTimer(Retry);
	Finish({}, Replies, -1, Receipt.Reason);
	ServerVerify();
}

void AESGProbeController::ServerWithdraw_Implementation()
{
	if (!ESQLProbe::GameplayNet::Reconnect()) return;
	IntentChannel->NativePublicAction.Unbind();
	ClientRetry();
}

void AESGProbeController::ClientRetry_Implementation()
{
	bWaiting = false;
}

void AESGProbeController::ServerRevoke_Implementation()
{
	if (!ESQLProbe::GameplayNet::Reconnect()) return;
	bRevoked = !IntentChannel->BindGameplayPlayer(TEXT("intent"), TEXT("camp"), {});
}

void AESGProbeController::BindingChanged(bool bBound)
{
	using namespace ESQLProbe::GameplayNet;
	if (bBound || bDone) return;
	if (!Reconnect() || !bWaiting || Replies != 3) return Finish(TEXT("unexpected revocation"));
	bDone = true;
	GetWorldTimerManager().ClearTimer(Retry);
	OfferToSend.RequestId = FGuid::NewGuid();
	if (IntentChannel->SendGameplayIntent(OfferToSend)) return Finish(TEXT("revoked submission"));
	Finish({}, Replies, -1, TEXT("refused"));
	ServerVerify();
}

void AESGProbeController::ServerVerify_Implementation()
{
	using namespace ESQLProbe::GameplayNet;
	if (bDone || !FParse::Param(FCommandLine::Get(), TEXT("ESGNetProbe"))) return;
	bDone = true;
	auto Db = UESQLSubsystem::FindOpenSession(this, TEXT("intent"));
	if (!Db || PolicyCalls != 2) return Finish(TEXT("expected two policy calls"), PolicyCalls);
	if (Reconnect() && (!bRevoked || !bLost || Connections != 2)) return Finish(TEXT("reconnect or revocation"));
	// Verify both durable receipts, including the real private refusal, and the saved balance.
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT request,outcome FROM rule_receipt WHERE scope='camp' AND issuer='ada' ")
		TEXT("UNION ALL SELECT fact,CAST(amount AS TEXT) FROM rule_fact WHERE scope='camp' AND owner='ada' AND fact IN ('badges','visits')");
	Db->Read(MoveTemp(Query), [Calls = PolicyCalls](FESQLResult Data)
	{
		int32 Accepted = 0, Refused = 0;
		int64 Balance = -1, Visits = -1;
		for (const auto& Row : Data.Rows)
		{
			if (Row[0].TextValue == TEXT("visits"))
			{
				Visits = FCString::Atoi64(*Row[1].TextValue);
				continue;
			}
			if (Row[0].TextValue == TEXT("badges"))
			{
				Balance = FCString::Atoi64(*Row[1].TextValue);
				continue;
			}
			const auto Body = ESG::Parse(Row[1].TextValue);
			if (ESG::Bool(*Body, TEXT("accepted"))) ++Accepted;
			else if (ESG::Str(*Body, TEXT("reason")) == TEXT("insufficient") && ESG::Int(*Body, TEXT("step")) == 2) ++Refused;
		}
		const bool Passed = Data.IsSuccess() && Data.Rows.Num() == 4 && Balance == 1 && Visits == 1 && Accepted == 1 && Refused == 1;
		Finish(Passed ? TEXT("") : TEXT("receipt or balance mismatch ") + Data.Message, Calls, Balance);
	});
}
