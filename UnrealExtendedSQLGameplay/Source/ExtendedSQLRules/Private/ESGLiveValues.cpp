// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLiveValues.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"

UESGLiveValues* UESGLiveValues::OpenLiveValues(UObject* WorldContextObject, const FString& Profile, const FString& Scope, const FString& Family,
	EESGLiveSaving Saving, int32 MaxDelayMs, int32 MaxChanges, const FString& Issuer)
{
	const UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	const auto Db = World && World->GetNetMode() != NM_Client ? UESQLSubsystem::FindOpenSession(WorldContextObject, Profile) : nullptr;
	if (!Db) return nullptr;
	FESGLiveConfig Config{Scope, Issuer, Family};
	Config.Policy = Saving == EESGLiveSaving::EveryFrame ? EESGLivePolicy::Frame : Saving == EESGLiveSaving::Checkpoint ? EESGLivePolicy::Checkpoint : EESGLivePolicy::Transient;
	Config.MaxDelayMs = MaxDelayMs;
	Config.MaxChanges = MaxChanges;
	auto Writer = FESGLive::Open(Db.ToSharedRef(), Config);
	if (!Writer) return nullptr;
	auto* Out = NewObject<UESGLiveValues>(WorldContextObject);
	Out->Writer = Writer;
	Out->Session = Db;
	Out->Pulse = Db->OnUpdated().AddUObject(Out, &UESGLiveValues::Pump);
	Writer->OnSettled.AddUObject(Out, &UESGLiveValues::Settled);
	return Out;
}

void UESGLiveValues::Settled(const FESGResult& Result)
{
	if (Result.Reason == TEXT("live_refused") || Result.Reason == TEXT("live_left_behind")) OnLeftOut.Broadcast(Result.Reason, Result.Where);
}

void UESGLiveValues::Pump()
{
	const auto Db = Session.Pin();
	if (!Db || !Db->IsOpen() || !Writer) return;
	const int64 Now = Db->GetWorldTimeUs() / 1000;
	if (!bReady && Writer->IsReady())
	{
		bReady = true;
		// Reading the values again gives the changes that are left other numbers.
		SaveThrough = Writer->CurrentRevision();
		OnReady.Broadcast();
	}
	if (!Writer) return;
	Writer->Tick(Now);
	const FString Reason = Writer->LastError();
	if (!Reason.IsEmpty() && !bRefused)
	{
		bRefused = true;
		OnRefused.Broadcast(Reason);
	}
	else if (Reason.IsEmpty()) bRefused = false;
	// Everything that was staged at the call. Later changes do not hold it up.
	if (Writer && bSaving && bReady && !bRefused && Writer->CommittedRevision() >= SaveThrough)
	{
		bSaving = false;
		OnSaved.Broadcast();
	}
}

const FESGLiveHandle* UESGLiveValues::Handle(const FString& Owner)
{
	if (const auto* Known = Handles.Find(Owner)) return Known;
	if (!Writer) return nullptr;
	const auto Fresh = Writer->Attach(Owner);
	return Fresh.Generation.IsValid() ? &Handles.Add(Owner, Fresh) : nullptr;
}

bool UESGLiveValues::SetLiveValue(const FString& Owner, int32 Value)
{
	const auto Db = Session.Pin();
	const auto* Known = Db ? Handle(Owner) : nullptr;
	return Known && Writer->Set(*Known, Value, Db->GetWorldTimeUs() / 1000);
}

int32 UESGLiveValues::GetLiveValue(const FString& Owner, bool& Known)
{
	int32 Value = 0;
	const auto* Entry = Handle(Owner);
	Known = Entry && Writer->Read(*Entry, Value);
	return Value;
}

bool UESGLiveValues::AddLiveValue(const FString& Owner, int32 Amount, int32& NewValue)
{
	bool bKnown = false;
	NewValue = GetLiveValue(Owner, bKnown);
	const int64 Next = int64(NewValue) + Amount;
	if (!bKnown || Next < 0 || Next > MAX_int32 || !SetLiveValue(Owner, int32(Next))) return false;
	NewValue = int32(Next);
	return true;
}

bool UESGLiveValues::SaveLiveValues()
{
	const auto Db = Session.Pin();
	if (!Db || !Writer || !Writer->Flush(Db->GetWorldTimeUs() / 1000)) return false;
	SaveThrough = Writer->CurrentRevision();
	bSaving = true;
	return true;
}

bool UESGLiveValues::ReloadLiveValues()
{
	if (!Writer || !Writer->Reload()) return false;
	bReady = false;
	return true;
}

bool UESGLiveValues::DiscardLiveValue(const FString& Owner)
{
	const auto* Known = Handle(Owner);
	return Known && Writer->Discard(*Known);
}

void UESGLiveValues::Release()
{
	if (const auto Db = Session.Pin(); Db && Pulse.IsValid()) Db->OnUpdated().Remove(Pulse);
	Pulse.Reset();
	if (Writer) Writer->OnSettled.RemoveAll(this);
	const auto Db = Session.Pin();
	FESGLive::Leave(Writer, Db ? Db->GetWorldTimeUs() / 1000 : 0);
}

void UESGLiveValues::BeginDestroy()
{
	Release();
	Super::BeginDestroy();
}
