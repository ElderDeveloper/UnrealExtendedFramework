// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGIntentComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "ESGNetProbe.generated.h"

/** Disposable host only. Selected explicitly by ESGNetProbe.py's game URL. */
UCLASS()
class AESGProbeMode final : public AGameModeBase
{
	GENERATED_BODY()
public:
	AESGProbeMode();
	void StartPlay() override;
	void PostLogin(APlayerController* NewPlayer) override;
	void Logout(AController* Exiting) override;
};

UCLASS()
class AESGProbeController final : public APlayerController
{
	GENERATED_BODY()
public:
	AESGProbeController();
	void BindRemote();
	void BeginPlay() override;
private:
	friend struct FESGScenarioNet;
	UFUNCTION(Server, Reliable) void ServerScenarioJoin();
	UFUNCTION(Client, Reliable) void ClientScenarioPart(FGuid Grant, int32 OfferId, int32 Offset, const TArray<uint8>& Payload, bool Final);
	UFUNCTION(Server, Reliable) void ServerScenarioAck(FGuid Grant, int32 Offset);
	UFUNCTION(Client, Reliable) void ClientScenarioSeal(FGuid Grant, bool Apply);
	friend struct FESGActionNet;
	UFUNCTION(Server, Reliable) void ServerActionJoin();
	UFUNCTION(Client, Reliable) void ClientActionOffer(FGuid Grant, int64 OfferedRevision);
	UFUNCTION(Server, Reliable) void ServerActionAck(int32 Step);
	UFUNCTION(Client, Reliable) void ClientActionRow(FGuid Grant, int64 Revision, int64 ActionRevision, int64 Sequence, int64 Pulse, uint8 Phase);
	UFUNCTION(Client, Reliable) void ClientActionCorrect(FGuid Grant, int64 Revision, int64 Sequence);
	UFUNCTION(Client, Reliable) void ClientPickCue();
	friend struct FESGEffectNet;
	UFUNCTION(Server, Reliable) void ServerEffectJoin();
	UFUNCTION(Client, Reliable) void ClientEffectOffer(FGuid Grant, int64 OfferedRevision);
	UFUNCTION(Server, Reliable) void ServerEffectPing(int32 Exchange);
	UFUNCTION(Client, Reliable) void ClientEffectPong(int32 Exchange, int64 HostMs);
	UFUNCTION(Server, Reliable) void ServerEffectStep(int32 Step);
	UFUNCTION(Client, Reliable) void ClientEffectAnchor(FGuid Grant, int32 Step, const TArray<int64>& Fields);
	friend struct FESGAttributeNet;
	UFUNCTION(Server, Reliable) void ServerAttributeJoin();
	UFUNCTION(Client, Reliable) void ClientAttributeView(int32 Phase, const TArray<int32>& Changes, int64 OfferRevision);
	UFUNCTION(Server, Reliable) void ServerAttributeAck(int32 Phase);
	UFUNCTION(Server, Reliable) void ServerExpeditionReady();
	UFUNCTION(Client, Reliable) void ClientExpeditionSettled(int32 Crew, int32 Samples, bool Discovered);
	UFUNCTION(Server, Reliable) void ServerExpeditionAck();
	bool bExpeditionReady = false;
	bool bExpeditionSettled = false;
	friend struct FESGLaneNet;
	friend struct FESGViewNet;
	UFUNCTION(Server, Reliable) void ServerLaneStep(int32 Step);
	friend struct FESGWorldNet;
	UFUNCTION(Server, Reliable) void ServerWorldAck(int32 Step);
	UFUNCTION(Client, Reliable) void ClientWorldView(int32 Step, const FString& View);
	friend struct FESGInventoryNet;
	UFUNCTION(Server, Reliable) void ServerInventoryJoin(int32 Seat);
	UFUNCTION(Server, Reliable) void ServerInventoryChoice(int32 Turn, int64 Revision);
	UFUNCTION(Client, Reliable) void ClientInventoryView(int32 Turn, int64 Revision, const FString& Snapshot);
	friend struct FESGNarrativeNet;
	UFUNCTION(Server, Reliable) void ServerNarrativeStep(int32 Step);
	UFUNCTION(Client, Reliable) void ClientNarrativeView(int32 Step, int64 Revision, const FString& Snapshot);
	friend struct FESGChestRace;
	UFUNCTION(Server, Reliable) void ServerChestJoin(int32 Seat);
	UFUNCTION(Client, Reliable) void ClientChestView(int32 Round, int64 Revision, const FString& Snapshot, bool Final);
	UFUNCTION(Client, Reliable) void ClientChestAccess(bool Open);
	UFUNCTION(Server, Reliable) void ServerChestChoice(int32 Round, int64 Revision);
	int32 ChestSeat = 0;
	int32 LastChestRound = -1;
	int64 LastChestRevision = 0;
	bool bChestClosed = false;
	bool bSawChestClose = false;
	UPROPERTY() TObjectPtr<UESGIntentComponent> IntentChannel;
	FString Resolve(const FString& BoundPlayer, const FString& BoundScope, const FESGIntent& Offer);
	void TrySend();
	UFUNCTION(Server, Reliable) void ServerArmInterruption();
	UFUNCTION(Client, Reliable) void ClientArmInterruption();
	bool bCutReady = false;
	void WatchCommit();
	void Receive(FGuid RequestId, const FESGReceipt& Receipt);
	UFUNCTION(Server, Reliable) void ServerWithdraw();
	UFUNCTION(Client, Reliable) void ClientRetry();
	UFUNCTION(Server, Reliable) void ServerRevoke();
	void BindingChanged(bool bBound);
	UFUNCTION(Server, Reliable) void ServerVerify();
	FESGIntent OfferToSend;
	FTimerHandle Retry;
	int32 Replies = 0;
	bool bWaiting = false;
	bool bRevoked = false;
	bool bDone = false;
};
