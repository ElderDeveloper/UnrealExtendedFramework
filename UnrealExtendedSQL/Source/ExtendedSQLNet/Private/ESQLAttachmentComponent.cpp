// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAttachmentComponent.h"

#include "ESQLSubsystem.h"
#include "GameFramework/PlayerController.h"

namespace ESQL::Attachments
{
	static constexpr int32 PartSize = 8192;

	static int32 NextSize(int32 Offset, int32 Total)
	{
		return FMath::Min(PartSize, Total - Offset);
	}

	static TArray<uint8> Part(const TArray<uint8>& Source, int32 Offset)
	{
		return TArray<uint8>(Source.GetData() + Offset, NextSize(Offset, Source.Num()));
	}
}

UESQLAttachmentComponent::UESQLAttachmentComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

void UESQLAttachmentComponent::SetAttachmentSession(TSharedRef<FESQLSession> Session)
{
	NativeSession = Session;
	bUseNativeSession = true;
	if (Host.Id && ActiveSession.Pin().Get() != &Session.Get()) Reply(EESQLAttachmentStatus::Disconnected);
}

bool UESQLAttachmentComponent::AuthorizeAttachment_Implementation(APlayerController* Requester, const FString& Key,
	bool bUpload, int64 Revision, int32 ByteCount) const
{
	return NativePolicy ? NativePolicy(Requester, Key, bUpload, Revision, ByteCount) : bSessionApproved;
}

bool UESQLAttachmentComponent::ValidateAttachmentUpload_Implementation(APlayerController*, const FString&, const TArray<uint8>&) const
{
	return true;
}

int32 UESQLAttachmentComponent::Limit() const
{
	return FMath::Clamp(MaxAttachmentBytes, 1, FESQLAttachmentStore::MaxBytes);
}

void UESQLAttachmentComponent::Arm(FTransfer& Transfer)
{
	Transfer.Deadline = FPlatformTime::Seconds() + FMath::Clamp(IdleTimeoutSeconds, 1.f, 120.f);
	SetComponentTickEnabled(true);
}

int64 UESQLAttachmentComponent::DownloadAttachment(const FString& Key, int64 Revision)
{
	return Start(Key, Revision, {});
}

int64 UESQLAttachmentComponent::UploadAttachment(const FString& Key, int64 BaseRevision, const TArray<uint8>& Bytes)
{
	if (Bytes.IsEmpty() || Bytes.Num() > Limit() || BaseRevision == MAX_int64) return 0;
	return Start(Key, BaseRevision, Bytes);
}

int64 UESQLAttachmentComponent::Start(const FString& Key, int64 Revision, const TArray<uint8>& Bytes, bool bCheckpoint)
{
	const auto* Controller = Cast<APlayerController>(GetOwner());
	if (bEnding || Guest.Id || !Controller || !Controller->IsLocalController() || !IsRegistered() ||
		(!bCheckpoint && !FESQLAttachmentStore::ValidKey(Key)) || Revision < 0 || NextRequest == MAX_int64) return 0;

	const int64 Id = ++NextRequest;
	Guest.Id = Id;
	Guest.Key = Key;
	Guest.Revision = Revision;
	Guest.Bytes = Bytes;
	Guest.Total = Bytes.Num();
	Guest.bUpload = !Bytes.IsEmpty();
	Guest.bCheckpoint = bCheckpoint;
	if (!bCheckpoint && !Guest.bUpload && Cache.Key.Equals(Key, ESearchCase::CaseSensitive)) Guest.Stamp = Cache.Stamp;
	Arm(Guest);
	ServerStartAttachment(Id, Key, Revision, Guest.Total, Guest.Stamp);
	return Id;
}

void UESQLAttachmentComponent::ClearAttachmentCache()
{
	Cache = {};
}

bool UESQLAttachmentComponent::Authorized()
{
	auto* Controller = Cast<APlayerController>(GetOwner());
	const auto Session = ActiveSession.Pin();
	const int64 Id = Host.Id;
	if (!Id || bEnding || !Controller || !Controller->HasAuthority() || !Session || !Session->IsOpen()) return false;
	if (!Host.bCheckpoint)
	{
		// Copy before invoking project code. Revocation can replace a policy or
		// disconnect this transfer from inside the callback.
		const auto Guard = NativeSessionPolicy;
		if (Guard && (!Guard(*Session,Controller,Host.Key,Host.bUpload,Host.Revision,Host.Total) ||
			Host.Id!=Id || bEnding || !Session->IsOpen() || ActiveSession.Pin()!=Session)) return false;
		TGuardValue<bool> Approval(bSessionApproved,bool(Guard));
		return AuthorizeAttachment(Controller, Host.Key, Host.bUpload, Host.Revision, Host.Total) &&
			Host.Id==Id && !bEnding && Session->IsOpen() && ActiveSession.Pin()==Session;
	}
	if (!bCheckpointsEnabled || !Session->IsManagedAuthority() ||
		!Session->GetId().Equals(Checkpoints.Plan.ProfileId, ESearchCase::CaseSensitive)) return false;
	const FString Player = IdentifyCheckpointGuest(Controller);
	if (bEnding || Id != Host.Id || Player.IsEmpty() || Player.Len() > 256 || Player.Len() != FCString::Strlen(*Player)) return false;
	if (Host.Key.IsEmpty()) Host.Key = Player;
	return Player.Equals(Host.Key, ESearchCase::CaseSensitive);
}

void UESQLAttachmentComponent::ServerStartAttachment_Implementation(int64 Request, const FString& Key, int64 Revision,
	int32 UploadSize, FGuid CacheStamp)
{
	if (bEnding || Request <= LastHostRequest) return;
	LastHostRequest = Request;
	const double Now = FPlatformTime::Seconds();
	if (Now >= StartWindow + 1.0)
	{
		StartWindow = Now;
		StartsInWindow = 0;
	}
	// Bound both admission cost and the number of reliable replies to a flooding client.
	if (++StartsInWindow > 16) return;
	if (Host.Id || SqlTicket || StartsInWindow > 8) return ClientAttachmentResult(Request, EESQLAttachmentStatus::Busy, 0);
	// The empty key is reserved for a server-selected profile. No arbitrary key, revision, stamp or upload is accepted.
	const bool bCheckpoint = Key.IsEmpty();
	if (bCheckpoint && (UploadSize || Revision || CacheStamp.IsValid()))
		return ClientAttachmentResult(Request, EESQLAttachmentStatus::Invalid, 0);
	if (bCheckpoint && (Now < NextHostCheckpoint || Packing.IsValid()))
		return ClientAttachmentResult(Request, EESQLAttachmentStatus::Busy, 0);
	if ((!bCheckpoint && !FESQLAttachmentStore::ValidKey(Key)) || Revision < 0 || UploadSize < 0 || UploadSize > Limit() ||
		(UploadSize && Revision == MAX_int64)) return ClientAttachmentResult(Request, EESQLAttachmentStatus::Invalid, 0);

	Host.Id = Request;
	Host.bCheckpoint = bCheckpoint;
	Host.Key = Key;
	Host.Revision = Revision;
	Host.Total = UploadSize;
	Host.bUpload = UploadSize != 0;
	Host.Stamp = CacheStamp;
	ActiveSession = bUseNativeSession ? NativeSession.Pin() : UESQLSubsystem::FindOpenSession(this, ProfileId);
	Arm(Host);
	if (!Authorized())
	{
		if (Host.Id == Request) Reply(EESQLAttachmentStatus::Denied);
		return;
	}
	if (bCheckpoint)
	{
		NextHostCheckpoint = Now + 1.0;
		BeginCheckpoint();
	}
	else if (Host.bUpload) ClientRequestUploadPart(Request, 0);
	else BeginRead();
}

void UESQLAttachmentComponent::BeginRead()
{
	const auto Session = ActiveSession.Pin();
	if (!Session) return Reply(EESQLAttachmentStatus::Unavailable);
	bWaitingOnSql = true;
	const int64 Ticket = Session->Read(FESQLAttachmentStore::Fetch(Host.Key, Host.Revision, Limit(), Host.Stamp),
		[Weak = TWeakObjectPtr<UESQLAttachmentComponent>(this), Id = Host.Id](FESQLResult Result)
		{
			auto* Self = Weak.Get();
			if (!Self) return;
			Self->SqlTicket = 0;
			if (Self->Host.Id == Id) Self->ReadFinished(MoveTemp(Result));
		});
	// Zero means that the callback has already run, and it may have started another transfer.
	if (Ticket) SqlTicket = Ticket;
}

void UESQLAttachmentComponent::ReadFinished(FESQLResult Result)
{
	bWaitingOnSql = false;
	if (!Result.IsSuccess() || Result.Rows.Num() != 1) return Reply(EESQLAttachmentStatus::Unavailable);
	auto& Row = Result.Rows[0];
	FGuid Stamp;
	if (Row.Num() != 4 || Row[0].Type != EESQLType::Integer || Row[0].IntegerValue <= 0 ||
		Row[1].Type != EESQLType::Text || !FGuid::Parse(Row[1].TextValue, Stamp) || !Stamp.IsValid() ||
		Row[2].Type != EESQLType::Integer || Row[2].IntegerValue <= 0 || Row[2].IntegerValue > Limit() ||
		(Stamp == Host.Stamp ? Row[3].Type != EESQLType::Null :
			(Row[3].Type != EESQLType::Blob || Row[3].BlobValue.Num() != Row[2].IntegerValue)))
		return Reply(EESQLAttachmentStatus::Unavailable);

	Host.Revision = Row[0].IntegerValue;
	Host.Stamp = Stamp;
	Host.Total = int32(Row[2].IntegerValue);
	Host.Bytes = MoveTemp(Row[3].BlobValue);
	SendDownloadPart();
}

void UESQLAttachmentComponent::SendDownloadPart()
{
	const int64 Id = Host.Id;
	if (!Authorized())
	{
		if (Host.Id == Id) Reply(EESQLAttachmentStatus::Denied);
		return;
	}
	const int64 Revision = Host.Revision;
	const FGuid Stamp = Host.Stamp;
	const int32 Offset = Host.Offset;
	const int32 Total = Host.Total;
	const auto Bytes = Host.Bytes.IsEmpty() ? TArray<uint8>() : ESQL::Attachments::Part(Host.Bytes, Offset);
	Host.Offset += Bytes.Num();
	if (Host.Offset == Total || Bytes.IsEmpty()) Host = {};
	else Arm(Host);
	ClientDownloadPart(Id, Revision, Stamp, Total, Offset, Bytes);
}

void UESQLAttachmentComponent::ServerRequestDownloadPart_Implementation(int64 Request, int32 Offset)
{
	if (!Request || Host.Id != Request || Host.bUpload) return;
	// A stopped guest can release the current transfer before its next pull,
	// including while a private snapshot or projection is in flight.
	if (Host.bCheckpoint && Offset == INDEX_NONE) return Reply(EESQLAttachmentStatus::Disconnected);
	if (bWaitingOnSql) return;
	if (bHostPartPending || Offset != Host.Offset || Offset >= Host.Total) return Reply(EESQLAttachmentStatus::Invalid);
	bHostPartPending = true;
}

void UESQLAttachmentComponent::ClientDownloadPart_Implementation(int64 Request, int64 Revision, FGuid Stamp,
	int32 Total, int32 Offset, const TArray<uint8>& Bytes)
{
	if (!Request || Guest.Id != Request || Guest.bUpload || Guest.Work) return;
	if (!Stamp.IsValid() || Revision <= 0 || (Guest.Revision && Guest.Revision != Revision) ||
		Total < 1 || Total > Limit() || Guest.Offset != Offset || Offset >= Total ||
		(Offset && (Guest.Stamp != Stamp || Guest.Total != Total))) return Finish(EESQLAttachmentStatus::Invalid);
	if (Bytes.IsEmpty())
	{
		if (Guest.bCheckpoint || Offset || Stamp != Cache.Stamp || !Cache.Key.Equals(Guest.Key, ESearchCase::CaseSensitive) ||
			Cache.Bytes.Num() != Total) return Finish(EESQLAttachmentStatus::Unavailable);
		Guest.Bytes = Cache.Bytes;
		return Finish(EESQLAttachmentStatus::Completed, Revision, true);
	}
	if (Bytes.Num() != ESQL::Attachments::NextSize(Offset, Total)) return Finish(EESQLAttachmentStatus::Invalid);
	Guest.Revision = Revision;
	Guest.Total = Total;
	Guest.Stamp = Stamp;
	Guest.Bytes.Append(Bytes);
	Guest.Offset = Guest.Bytes.Num();
	if (Guest.Offset == Total)
	{
		if (!Guest.bCheckpoint) Cache = {Guest.Key, Guest.Stamp, Guest.Bytes};
		return Finish(EESQLAttachmentStatus::Completed, Revision);
	}
	Arm(Guest);
	bNextPart = true;
	OnAttachmentProgress.Broadcast(Request, Guest.Offset, Total);
}

void UESQLAttachmentComponent::ClientRequestUploadPart_Implementation(int64 Request, int32 Offset)
{
	if (!Request || Guest.Id != Request || !Guest.bUpload) return;
	if (bNextPart || Offset != Guest.Offset || Offset >= Guest.Total) return Finish(EESQLAttachmentStatus::Invalid);
	Arm(Guest);
	bNextPart = true;
	OnAttachmentProgress.Broadcast(Request, Offset, Guest.Total);
}

void UESQLAttachmentComponent::ServerUploadPart_Implementation(int64 Request, int32 Offset, const TArray<uint8>& Bytes)
{
	if (!Request || Host.Id != Request || !Host.bUpload || bWaitingOnSql) return;
	if (bHostPartPending || Offset != Host.Offset || Offset >= Host.Total || Bytes.Num() != ESQL::Attachments::NextSize(Offset, Host.Total))
		return Reply(EESQLAttachmentStatus::Invalid);
	Host.Bytes.Append(Bytes);
	Host.Offset = Host.Bytes.Num();
	Arm(Host);
	if (Host.Offset == Host.Total) CommitUpload();
	else bHostPartPending = true;
}

void UESQLAttachmentComponent::CommitUpload()
{
	if (!Authorized() || !ValidateAttachmentUpload(Cast<APlayerController>(GetOwner()), Host.Key, Host.Bytes) || bEnding)
		return Reply(EESQLAttachmentStatus::Denied);

	const auto Session = ActiveSession.Pin();
	FESQLCommand Command;
	if (!Session || !FESQLAttachmentStore::AppendPut(Command, Host.Key, Host.Revision, MoveTemp(Host.Bytes)))
		return Reply(EESQLAttachmentStatus::Unavailable);
	bWaitingOnSql = true;
	const int64 Ticket = Session->Write(MoveTemp(Command),
		[Weak = TWeakObjectPtr<UESQLAttachmentComponent>(this), Id = Host.Id](FESQLResult Result)
		{
			auto* Self = Weak.Get();
			if (!Self) return;
			Self->SqlTicket = 0;
			if (Self->Host.Id != Id) return;
			if (Result.IsSuccess()) Self->Reply(EESQLAttachmentStatus::Completed);
			else Self->Reply(Result.Status == EESQLStatus::Refused ? EESQLAttachmentStatus::Conflict : EESQLAttachmentStatus::Unavailable);
		});
	if (Ticket) SqlTicket = Ticket;
}

void UESQLAttachmentComponent::Reply(EESQLAttachmentStatus Status)
{
	if (!Host.Id) return;
	const int64 Id = Host.Id;
	const int64 Revision = Status == EESQLAttachmentStatus::Completed ? Host.Revision + 1 : 0;
	Withdraw();
	Host = {};
	bWaitingOnSql = false;
	bHostPartPending = false;
	ClientAttachmentResult(Id, Status, Revision);
}

void UESQLAttachmentComponent::ClientAttachmentResult_Implementation(int64 Request, EESQLAttachmentStatus Status, int64 Revision)
{
	if (!Request || Guest.Id != Request || Guest.Work) return;
	if (Status == EESQLAttachmentStatus::Completed)
	{
		if (!Guest.bUpload || Revision != Guest.Revision + 1) return Finish(EESQLAttachmentStatus::Invalid);
		if (Cache.Key.Equals(Guest.Key, ESearchCase::CaseSensitive)) ClearAttachmentCache();
	}
	Finish(Status, Revision);
}

void UESQLAttachmentComponent::Finish(EESQLAttachmentStatus Status, int64 Revision, bool bCached)
{
	if (!Guest.Id) return;
	if (Guest.bCheckpoint) return FinishCheckpoint(Status);
	FESQLAttachmentResult Result;
	Result.Request = Guest.Id;
	Result.Key = MoveTemp(Guest.Key);
	Result.bUpload = Guest.bUpload;
	Result.Status = Status;
	Result.Revision = Revision;
	Result.bFromCache = bCached;
	if (!Guest.bUpload && Status == EESQLAttachmentStatus::Completed) Result.Bytes = MoveTemp(Guest.Bytes);
	const int32 Total = bCached ? Result.Bytes.Num() : Guest.Total;
	Guest = {};
	bNextPart = false;
	if (Status == EESQLAttachmentStatus::Completed) OnAttachmentProgress.Broadcast(Result.Request, Total, Total);
	OnAttachmentFinishedNative.Broadcast(Result);
	OnAttachmentFinished.Broadcast(Result);
}

void UESQLAttachmentComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const double Now = FPlatformTime::Seconds();
	if (Host.Id && Now >= Host.Deadline)
	{
		// An upload that the writer has already begun still gets its real answer.
		if (Withdraw() || !Host.bUpload) Reply(EESQLAttachmentStatus::TimedOut);
		else Arm(Host);
	}
	if (Guest.Id && Now >= Guest.Deadline) Finish(EESQLAttachmentStatus::TimedOut);
	PumpCheckpoints();
	// The host enforces pacing independently. A remote caller cannot queue a whole
	// file of reliable responses in one server frame by guessing the next offsets.
	if (bHostPartPending && Host.Id)
	{
		bHostPartPending = false;
		if (Host.bUpload) ClientRequestUploadPart(Host.Id, Host.Offset);
		else SendDownloadPart();
	}
	if (bNextPart && Guest.Id)
	{
		// Pull at most one part per tick, including on a listen server where an RPC can execute inline.
		bNextPart = false;
		const int32 Offset = Guest.Offset;
		if (Guest.bUpload)
		{
			const auto Bytes = ESQL::Attachments::Part(Guest.Bytes, Offset);
			Guest.Offset += Bytes.Num();
			ServerUploadPart(Guest.Id, Offset, Bytes);
		}
		else ServerRequestDownloadPart(Guest.Id, Offset);
	}
	if (NextCheckpoint > 0 && !Guest.Id && Now >= NextCheckpoint)
	{
		NextCheckpoint = Now + Checkpoints.IntervalSeconds;
		RequestGuestCheckpoint();
	}
	if (!Host.Id && !Guest.Id && !NextCheckpoint) SetComponentTickEnabled(false);
}

void UESQLAttachmentComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	bEnding = true;
	// Nobody waits for a copy or a read any more. A complete upload may still be stored.
	if (!Host.bUpload) Withdraw();
	Host = {};
	ClearAttachmentCache();
	Finish(EESQLAttachmentStatus::Disconnected);
	Super::EndPlay(Reason);
}
