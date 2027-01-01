// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLChannel.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "ESQLSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Hash/Blake3.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
#include "Messages/EFMessageSubsystem.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESQLCatalogMismatch, "Extended.SQL.CatalogMismatch");
#endif

namespace ESQL::Net
{
	constexpr int32 Protocol = 2;
	static bool Same(const FString& A, const FString& B)
	{
		return !A.IsEmpty() && A.Len() <= 128 && A.Len() == FCString::Strlen(*A) && A.Equals(B, ESearchCase::CaseSensitive);
	}
}

FString FESQLJoin::Mismatch(const FESQLJoin& Guest) const
{
	using namespace ESQL::Net;
	if (!Same(Guest.Projection, Projection)) return TEXT("projection");
	if (!Same(Guest.Commands, Commands)) return TEXT("commands");
	if (!Same(Guest.Catalog, Catalog)) return TEXT("catalog");
	if (!Same(Guest.Packs, Packs)) return TEXT("packs");
	return {};
}

FString FESQLJoin::LobbyTag() const
{
	if (!Mismatch(*this).IsEmpty()) return {};
	FString Joined = FString::FromInt(ESQL::Net::Protocol);
	for (const auto* Part : {&Projection, &Commands, &Catalog, &Packs})
		Joined += FString::Printf(TEXT("|%d|%s"), Part->Len(), **Part);
	FTCHARToUTF8 Bytes(*Joined);
	return LexToString(FBlake3::HashBuffer(Bytes.Get(), Bytes.Length())).Left(24);
}

void FESQLGuest::Disconnect()
{
	// A worker may already have committed without publishing. A replacement
	// channel must obtain a fresh baseline if it takes over during this interval.
	if (Receiver.bApplying) DropView();
	else Receiver.Disconnect();
}

void FESQLGuest::Forget()
{
	DropView();
	Unanswered.Reset();
}

void FESQLGuest::DropView()
{
	Receiver.Disconnect(true);
	Replica.Reset();
	LayoutTag.Reset();
	World.Reset();
	Epoch = 0;
}

void FESQLGuest::Answer(int64 Number, EESQLStatus Status, const FString& Reason)
{
	// The project may replace its callback from inside it. Keep the running one alive.
	const auto Reply = OnReply;
	if (Reply) Reply(Number, Status, Reason);
}

AESQLChannel::AESQLChannel()
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	SetReplicateMovement(false);
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	// Calls still arrive while the world is paused. A menu or a command reply may wait for their data.
	PrimaryActorTick.bTickEvenWhenPaused = true;
}

bool AESQLChannel::SetCatalogDiagnostics(const FESQLCatalogManifest& Manifest)
{
	if (bBound || !Manifest.IsValid()) return false;
	Join.Diagnostics = Manifest;
	return true;
}

bool AESQLChannel::BindHost(TSharedRef<FESQLAuthority> Authority, uint64 Handle, TSharedRef<FESQLPeer> Peer,
	const FESQLJoin& Identity, const FString& World, int64 Epoch, uint64& Evicted)
{
	Evicted = 0;
	if (!HasAuthority() || bBound || !Cast<APlayerController>(GetOwner()) || !ESQL::Net::Same(World, World) ||
		Epoch < 1 || !Identity.Mismatch(Identity).IsEmpty() || Identity.Commands != Authority->Fingerprint()) return false;
	FString Player;
	if (!Authority->Connect(Handle, Player, Evicted)) return false;
	if (!Peer->Player.IsEmpty() && !Peer->Player.Equals(Player, ESearchCase::CaseSensitive))
	{
		Authority->Disconnect(Handle);
		return false;
	}
	Peer->Player = Player;
	Remote = Peer;
	Gate = Authority;
	ConnectionId = Handle;
	auto Diagnostics = MoveTemp(Join.Diagnostics);
	Join = Identity;
	if (Join.Diagnostics.Tables.IsEmpty()) Join.Diagnostics = MoveTemp(Diagnostics);
	WorldId = World;
	WorldEpoch = Epoch;
	bBound = true;
	return true;
}

bool AESQLChannel::BindGuest(TSharedRef<FESQLGuest> Guest, const FESQLJoin& Identity,
	TSharedRef<const FESQLPolicy> Policy, const FString& CatalogPath)
{
	if (HasAuthority() || bBound || Identity.Projection != Policy->Fingerprint || !Identity.Mismatch(Identity).IsEmpty()) return false;
	bBound = true;
	Local = Guest;
	// During travel the previous actor may still receive a tick or EndPlay.
	GuestBinding = ++Local->Binding;
	auto Diagnostics = MoveTemp(Join.Diagnostics);
	Join = Identity;
	if (Join.Diagnostics.Tables.IsEmpty()) Join.Diagnostics = MoveTemp(Diagnostics);
	Local->CatalogReport = {};
	if (Local->LayoutTag != Join.LobbyTag()) Local->DropView();
	else Local->Disconnect();
	Local->Error.Reset();
	GuestPolicy = Policy;
	GuestCatalog = CatalogPath;
	ServerHello(ESQL::Net::Protocol, Identity.Projection, Identity.Commands, Identity.Catalog, Identity.Packs,
		Local->Receiver.Stream(), Local->Receiver.Applied());
	return true;
}

bool AESQLChannel::Connected() const
{
	return Gate && Gate->IsConnected(ConnectionId);
}

void AESQLChannel::Reject(const FString& Problem)
{
	CancelFlushPoll();
	bAccepted = false;
	Pending.Reset();
	if (Connected()) Gate->Disconnect(ConnectionId);
	ClientWelcome(Problem, {}, 0);
}

void AESQLChannel::ServerHello_Implementation(int32 Protocol, const FString& Projection, const FString& Commands,
	const FString& Catalog, const FString& Packs, int64 OldStream, int64 OldBatch)
{
	if (!Connected() || bAccepted) return;
	const auto Error = Join.Mismatch({Projection, Commands, Catalog, Packs});
	if (Protocol != ESQL::Net::Protocol || OldStream < 0 || OldBatch < 0) return Reject(TEXT("protocol"));
	if (!Error.IsEmpty())
	{
		if (Error == TEXT("catalog") && Join.Diagnostics.IsValid())
		{
			const FString Wire = Join.Diagnostics.Encode();
			for (int32 Offset = 0; Offset < Wire.Len(); Offset += 8192)
				ClientCatalogDetails(Wire.Mid(Offset, 8192));
		}
		return Reject(Error);
	}
	ResumeStream = OldStream;
	ResumeBatch = OldBatch;
	bAccepted = true;
	ClientWelcome({}, WorldId, WorldEpoch);
}

void AESQLChannel::ClientCatalogDetails_Implementation(const FString& Manifest)
{
	if (!OwnsGuest() || bAccepted || !Join.Diagnostics.IsValid()) return;
	if (Manifest.Len() <= FESQLCatalogManifest::MaxWireCharacters - CatalogDetails.Len()) CatalogDetails += Manifest;
	else CatalogDetails = TEXT("!");
}

void AESQLChannel::ClientWelcome_Implementation(const FString& Problem, const FString& World, int64 Epoch)
{
	if (!OwnsGuest()) return;
	bAccepted = false;
	if (!Problem.IsEmpty())
	{
		Local->Error = Problem;
		Local->DropView();
		if (Problem == TEXT("catalog"))
		{
			FESQLCatalogManifest Host;
			if (FESQLCatalogManifest::Decode(CatalogDetails, Host))
				Local->CatalogReport = UESQLCompatibility::CompareSQLTables(Host, Join.Diagnostics);
			CatalogDetails.Empty();
			const FESQLCatalogReport Report = Local->CatalogReport;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
			// BindGuest is one-shot. Claim the notice before an owner callback can re-enter.
			const bool bFirstMismatch = !bCatalogMismatchReported;
			bCatalogMismatchReported = true;
#endif
			OnCatalogMismatch.Broadcast(Report);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
			if (bFirstMismatch && IsValid(this) && !IsActorBeingDestroyed() && OwnsGuest())
			{
				if (auto* Bus = UEFMessageSubsystem::Get(this))
				{
					FESQLCatalogMismatchMessage Event;
					Event.bCompared = Report.bCompared;
					Event.Missing = Report.MissingOnGuest.Num();
					Event.Extra = Report.ExtraOnGuest.Num();
					Event.Changed = Report.Changed.Num();
					Bus->PublishFrom(this, TAG_ESQLCatalogMismatch, Event);
				}
			}
#endif
		}
		return;
	}
	if (!Local->World.Equals(World, ESearchCase::CaseSensitive) || Local->Epoch != Epoch) Local->DropView();
	if (!Local->Replica.Session() && !Local->Replica.Open(GuestPolicy.ToSharedRef(), GuestCatalog).IsSuccess())
	{
		Local->Error = TEXT("replica");
		return;
	}
#if WITH_EDITOR
	if (auto* Play = UGameInstance::GetSubsystem<UESQLSubsystem>(GetGameInstance())) Play->ShowPlaySession(Local->Replica.Session().ToSharedRef(), EESQLRole::Replica);
#endif
	Local->World = World;
	Local->LayoutTag = Join.LobbyTag();
	Local->Epoch = Epoch;
	bAccepted = true;
	if (Local->AskedEpoch == Epoch && Local->AskedWorld.Equals(World)) return;
	// Another save has its own request numbers. Sent again here, an old request could spend a second time.
	const TArray<int64> Lost = MoveTemp(Local->Unanswered);
	for (const int64 Number : Lost)
		if (OwnsGuest()) Local->Answer(Number, EESQLStatus::OutcomeUnknown);
}

bool AESQLChannel::Publish(const FESQLPolicy& Policy, const TArray<FESQLTableImage>& Images, FESQLViewer Viewer)
{
	auto Cut = MakeShared<FESQLResidentCut>();
	Cut->Images = Images;
	return Publish(MakeShared<FESQLPolicy>(Policy), Cut, MoveTemp(Viewer));
}

bool AESQLChannel::Publish(TSharedRef<const FESQLPolicy> Policy,
	TSharedRef<const FESQLResidentCut> Cut, FESQLViewer Viewer)
{
	if (!bAccepted || !Connected()) return false;
	// A newer view needs its own explicit pump after the authority update.
	CancelFlushPoll();
	Viewer.Player = Gate->ViewerId(ConnectionId);
	if (!Join.Projection.Equals(Policy->Fingerprint))
	{
		Reject(TEXT("invalid projection"));
		return false;
	}
	auto& Sender = Remote->Sender;
	if (!bFirst)
	{
		if (Sender.Publish(Policy, Cut, MoveTemp(Viewer))) return true;
		Reject(TEXT("projection budget"));
		return false;
	}
	bFirst = false;
	const FString Scope = WorldId + TEXT("|") + LexToString(WorldEpoch) + TEXT("|") + Join.LobbyTag();
	const double Away = Remote->DetachedAt > 0 ? FPlatformTime::Seconds() - Remote->DetachedAt : 0;
	if (!Sender.Begin(Scope, Policy, Cut, MoveTemp(Viewer), ResumeStream, ResumeBatch, Away))
	{
		Reject(TEXT("baseline"));
		return false;
	}
	return true;
}

bool AESQLChannel::Idle() const
{
	return Connected() && bAccepted && !bFirst && Remote->Sender.Idle() && Pending.IsEmpty();
}

void AESQLChannel::Pump()
{
	PumpHost(false);
}

void AESQLChannel::RequestFlushPoll()
{
	UWorld* World = GetWorld();
	if (!World || !World->bInTick || World->bIsTearingDown || FlushHandle.IsValid()) return;
	FlushWorld = World;
	FlushHandle = World->OnPreTickFlush().AddUObject(this, &AESQLChannel::PollBeforeFlush, uint64(GFrameCounter));
}

void AESQLChannel::CancelFlushPoll()
{
	if (!FlushHandle.IsValid()) return;
	if (UWorld* World = FlushWorld.Get()) World->OnPreTickFlush().Remove(FlushHandle);
	FlushHandle.Reset();
	FlushWorld.Reset();
}

void AESQLChannel::PollBeforeFlush(float, uint64 Frame)
{
	// A short job may finish between the regular pump and network flush.
	// Never carry permission to send into another frame or a replacement world.
	UWorld* World = FlushWorld.Get();
	CancelFlushPoll();
	if (!World || World != GetWorld() || World->bIsTearingDown || GFrameCounter != Frame ||
		!bAccepted || IsActorBeingDestroyed() || !IsValid(GetOwner())) return;
	if (Remote && Remote->Sender.Pending() && DispatchedFrame != Frame && !InspectSent)
	{
		PumpHost(true);
	}
	else if (OwnsGuest() && Local->Receiver.PendingReplica())
	{
		// Do not drain a second fragment window or deliver ordinary reads here.
		if (PumpGuest() && Deferred.IsEmpty() && Unsent.IsEmpty() && !Local->Receiver.PendingReplica()) SetActorTickEnabled(false);
	}
}

void AESQLChannel::PumpHost(bool bLate)
{
	if (!bAccepted || bFirst || !Connected()) return;
	auto& Sender = Remote->Sender;
	if (!Sender.Pump()) return Reject(TEXT("invalid projection or receipt"));
	// Commands completed since the regular pump may need a newer view.
	if (!bLate) SendReplies();
	if (Sender.Pending())
	{
		// Retry only a pump that could not send. Keep packet hooks synchronous.
		if (!bLate && !InspectSent && DispatchedFrame != GFrameCounter) RequestFlushPoll();
		return;
	}
	// The guest pays for a baseline that it causes, with a join or a recovery. Admit it exactly once before the
	// first fragment leaves the host. A revocation restarts a transfer too, but that is the work of other players.
	if (BudgetedStream != Sender.Stream())
	{
		const bool bRequested = !BudgetedStream || BudgetedRecovery != Sender.LastRecovery();
		BudgetedStream = Sender.Stream();
		BudgetedRecovery = Sender.LastRecovery();
		if (bRequested && Sender.IsBaseline())
		{
			if (bJoining) Gate->EndBaseline(ConnectionId);
			bJoining = true;
			if (!Gate->BeginBaseline(ConnectionId)) return Reject(TEXT("baseline budget"));
		}
	}
	TArray<uint8> Packet;
	while (Sender.Pop(Packet))
	{
		DispatchedFrame = GFrameCounter;
		PeakBytes = FMath::Max(PeakBytes, Sender.UnansweredBytes());
		PeakMessages = FMath::Max(PeakMessages, Sender.UnansweredCount());
		BytesSent += Packet.Num();
		if (InspectSent) InspectSent(Packet);
		ClientFragment(Packet);
	}
	if (Sender.Idle())
	{
		if (bJoining) Gate->EndBaseline(ConnectionId);
		bJoining = false;
	}
}

void AESQLChannel::SendReplies()
{
	// Each reply follows its own data. A stream in a busy world never becomes idle.
	const auto& Sender = Remote->Sender;
	int32 Count = 0;
	for (; Count < Pending.Num(); ++Count)
	{
		const auto& Reply = Pending[Count];
		if (Reply.After >= Sender.AppliedCut() && !(Sender.Idle() && Reply.Frame != GFrameCounter)) break;
		ClientResult(Reply.Number, uint8(Reply.Status), Reply.Reason);
	}
	Pending.RemoveAt(0, Count, EAllowShrinking::No);
}

bool AESQLChannel::CheckGuestSession(const TSharedPtr<FESQLSession>& Bound)
{
	// Packet hooks, queued reads and watchers may each end play or change worlds.
	// Never drain the old channel into a replacement session.
	if (!OwnsGuest() || !bAccepted) return false;
	const auto Current = Local->Replica.Session();
	if (Current && Current == Bound && Current->IsOpen()) return true;
	bAccepted = false;
	Deferred.Reset();
	SetActorTickEnabled(false);
	if (Current && Current == Bound)
	{
		Local->Error = TEXT("replica closed");
		Local->DropView();
	}
	Local.Reset();
	return false;
}

bool AESQLChannel::CanDeliver() const
{
	return OwnsGuest() && bAccepted && !Local->Receiver.PendingReplica();
}

void AESQLChannel::ClientFragment_Implementation(const TArray<uint8>& Bytes)
{
	const auto Guest = Local;
	if (!OwnsGuest() || !bAccepted) return;
	const auto Session = Guest->Replica.Session();
	if (Session && Guest->InspectReceived) Guest->InspectReceived(Bytes);
	if (!CheckGuestSession(Session)) return;
	if (Deferred.IsEmpty() && CanDeliver()) return Deliver(Bytes);
	// No receipt until delivery. The sender's existing 32-message window bounds this queue.
	if (Bytes.Num() > 2048 || Deferred.Num() >= 32)
	{
		bAccepted = false;
		Guest->Error = TEXT("receive budget");
		Guest->Disconnect();
		Deferred.Reset();
		return;
	}
	Deferred.Add(Bytes);
	SetActorTickEnabled(true);
}

bool AESQLChannel::PumpGuest()
{
	const auto Guest = Local;
	const auto Session = Guest->Replica.Session();
	TArray<uint8> Confirmation;
	const bool Ok = Guest->Receiver.PumpReplica(Guest->Replica, Confirmation);
	if (!CheckGuestSession(Session)) return false;
	if (!Confirmation.IsEmpty()) ServerReceipt(Confirmation);
	else if (!Ok)
	{
		bAccepted = false;
		if (!Guest->LayoutTag.IsEmpty()) Guest->Error = TEXT("replica closed");
		Guest->DropView();
		Deferred.Reset();
		SetActorTickEnabled(false);
		return false;
	}
	return OwnsGuest() && bAccepted;
}

void AESQLChannel::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const auto Guest = Local;
	if (OwnsGuest() && bAccepted)
	{
		if (!Guest->Receiver.bApplying)
		{
			// A received cut waits for the reads queued before it.
			const auto Session = Guest->Replica.Session();
			if (Session) Session->Update();
			if (!CheckGuestSession(Session)) return;
		}
		if (Guest->Receiver.PendingReplica())
		{
			if (!PumpGuest()) return;
			if (Guest->Receiver.PendingReplica()) RequestFlushPoll();
		}
		while (Local == Guest && !Deferred.IsEmpty() && CanDeliver())
		{
			auto Packet = MoveTemp(Deferred[0]);
			Deferred.RemoveAt(0, 1, EAllowShrinking::No);
			Deliver(Packet);
		}
	}
	const TArray<int64> Refused = MoveTemp(Unsent);
	for (const int64 Number : Refused)
		if (OwnsGuest()) Local->Answer(Number, EESQLStatus::Busy);
	if (Unsent.IsEmpty() && (!OwnsGuest() || !bAccepted || (Deferred.IsEmpty() && !Local->Receiver.PendingReplica())))
		SetActorTickEnabled(false);
}

void AESQLChannel::Deliver(const TArray<uint8>& Bytes)
{
	const auto Guest = Local;
	const auto Session = Guest->Replica.Session();
	TArray<uint8> Receipt, Confirmation;
	const bool Ok = Guest->Receiver.ReceiveReplica(Bytes, Guest->Replica, Receipt, Confirmation);
	if (!CheckGuestSession(Session)) return;
	if (Guest->Receiver.PendingReplica())
	{
		SetActorTickEnabled(true);
		RequestFlushPoll();
	}
	if (!Receipt.IsEmpty()) ServerReceipt(Receipt);
	if (!Confirmation.IsEmpty()) ServerReceipt(Confirmation);
	if (!Ok && Receipt.IsEmpty() && Confirmation.IsEmpty()) Guest->Error = TEXT("invalid fragment");
}

void AESQLChannel::ServerReceipt_Implementation(const TArray<uint8>& Bytes)
{
	if (!Connected() || !bAccepted || bFirst) return;
	if (Bytes.Num() > 128 || !Remote->Sender.Acknowledge(Bytes)) return Reject(TEXT("invalid receipt"));
}

void AESQLChannel::Request(int64 Number, const FString& Name, int32 Version, const TArray<FESQLValue>& Arguments)
{
	if (!OwnsGuest()) return;
	if (bAccepted && !Local->Receiver.Stale())
	{
		Local->AskedWorld = Local->World;
		Local->AskedEpoch = Local->Epoch;
		Local->Unanswered.AddUnique(Number);
		return ServerRequest(Local->World, Local->Epoch, Number, Name, Version, Arguments);
	}
	// Answer from the tick, so a caller that asks again at once cannot recurse.
	Unsent.Add(Number);
	SetActorTickEnabled(true);
}

void AESQLChannel::ServerRequest_Implementation(const FString& World, int64 Epoch, int64 Number,
	const FString& Name, int32 Version, const TArray<FESQLValue>& Arguments)
{
	if (!Connected() || !bAccepted || bFirst) return;
	if (Pending.Num() >= 32) return Reject(TEXT("reply budget"));
	Gate->Submit(ConnectionId, World, Epoch, Number, Name, Version, Arguments,
		[Weak = TWeakObjectPtr<AESQLChannel>(this), Number](EESQLStatus Status, FString Reason)
		{
			auto* Channel = Weak.Get();
			if (!Channel || !Channel->Connected()) return;
			if (Channel->Pending.Num() >= 32) return Channel->Reject(TEXT("reply budget"));
			Channel->Pending.Add({Number, Status, MoveTemp(Reason), Channel->Remote->Sender.SubmittedCut(), GFrameCounter});
		});
	if (!Connected()) Reject(TEXT("admission"));
}

void AESQLChannel::ClientResult_Implementation(int64 Number, uint8 Status, const FString& Reason)
{
	if (!OwnsGuest() || !bAccepted) return;
	// A busy retry says nothing about an earlier attempt.
	if (EESQLStatus(Status) != EESQLStatus::Busy) Local->Unanswered.Remove(Number);
	Local->Answer(Number, EESQLStatus(Status), Reason);
}

void AESQLChannel::EndPlay(const EEndPlayReason::Type Reason)
{
	CancelFlushPoll();
	if (Connected())
	{
		Remote->DetachedAt = FPlatformTime::Seconds();
		Gate->Disconnect(ConnectionId);
	}
	if (OwnsGuest()) Local->Disconnect();
	Deferred.Reset();
	Local.Reset();
	Remote.Reset();
	Gate.Reset();
	bAccepted = false;
	Super::EndPlay(Reason);
}
