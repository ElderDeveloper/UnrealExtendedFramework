// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionCheckpoint.h"
#include "ESGDynamicCheckpoint.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"

UESGActionCheckpoint* UESGActionCheckpoint::OpenActionCheckpoint(UObject* WorldContextObject, const FString& Profile, const FString& Scope, const FString& Issuer,
	const FString& Resource, const FString& Source, int64 StartUnits, int64 WindowMs)
{
	auto* Object = NewObject<UESGActionCheckpoint>(WorldContextObject ? WorldContextObject : GetTransientPackage());
	Object->Context = WorldContextObject;
	Object->Profile = Profile;
	Object->Scope = Scope;
	Object->Issuer = Issuer;
	Object->Resource = Resource;
	Object->Source = Source;
	Object->StartUnits = StartUnits;
	Object->WindowMs = WindowMs;
	Object->Open(true);
	return Object;
}

int64 UESGActionCheckpoint::Now() const
{
	const auto Session = UESQLSubsystem::FindOpenSession(Context.Get(), Profile);
	return Session ? Session->GetWorldTimeUs() / 1000 : 0;
}

// Read what an earlier session saved. Only a resource that is not there yet is bound.
void UESGActionCheckpoint::Open(bool bRead)
{
	const auto Session = UESQLSubsystem::FindOpenSession(Context.Get(), Profile);
	if (!Session)
	{
		OnCheckpointReady.Broadcast(false, 0, TEXT("session"));
		return;
	}
	FJsonObject Plan;
	Plan.SetStringField(TEXT("do"), bRead ? TEXT("dynamic_checkpoint_read") : TEXT("dynamic_checkpoint_bind"));
	Plan.SetStringField(TEXT("resource"), Resource);
	if (!bRead)
	{
		Plan.SetStringField(TEXT("source"), Source);
		Plan.SetNumberField(TEXT("units"), StartUnits);
		Plan.SetNumberField(TEXT("revision"), 1);
		Plan.SetNumberField(TEXT("window_ms"), WindowMs);
	}
	FESGRequest Request;
	Request.Scope = Scope;
	Request.Issuer = Issuer;
	Request.Request = TEXT("checkpoint_") + FGuid::NewGuid().ToString(EGuidFormats::DigitsLower);
	Request.Now = Session->GetWorldTimeUs() / 1000;
	Request.Input = ESG::Json(Plan);
	ESG::Submit(Session.ToSharedRef(), MoveTemp(Request), [Self = TWeakObjectPtr<UESGActionCheckpoint>(this), bRead](FESGResult Result)
	{
		if (!Self.IsValid()) return;
		if (bRead && !Result.bAccepted && Result.Reason == TEXT("missing_resource")) return Self->Open(false);
		Self->Writer = FESGDynamicCheckpoint::Restore(Result);
		Self->OnCheckpointReady.Broadcast(Self->Writer.IsValid(), Self->GetCheckpointUnits(), Result.Reason);
	});
}

bool UESGActionCheckpoint::SpendCheckpointUnits(int64 Amount) { return Writer && Writer->Spend(Amount, Now()); }
bool UESGActionCheckpoint::SetCheckpointUnits(int64 Units) { return Writer && Writer->Stage(Units, Now()); }
int64 UESGActionCheckpoint::GetCheckpointUnits() const { return Writer ? Writer->GetUnits() : 0; }
bool UESGActionCheckpoint::IsCheckpointDirty() const { return Writer && Writer->IsDirty(); }

void UESGActionCheckpoint::Saved(const FESGResult& Result)
{
	OnCheckpointSaved.Broadcast(Result.bAccepted, GetCheckpointUnits(), Result.Reason);
}

bool UESGActionCheckpoint::SaveCheckpoint(const FString& NextSource)
{
	const auto Session = UESQLSubsystem::FindOpenSession(Context.Get(), Profile);
	if (!Session || !Writer) return false;
	FESGRequest Request;
	Request.Request = TEXT("checkpoint_") + FGuid::NewGuid().ToString(EGuidFormats::DigitsLower);
	Request.Now = Now();
	return Writer->Flush(Session.ToSharedRef(), MoveTemp(Request), NextSource, [Self = TWeakObjectPtr<UESGActionCheckpoint>(this)](FESGResult Result)
	{
		if (Self.IsValid()) Self->Saved(Result);
	});
}

bool UESGActionCheckpoint::SaveCheckpointIfDue()
{
	const auto Session = UESQLSubsystem::FindOpenSession(Context.Get(), Profile);
	if (!Session || !Writer || Writer->IsBusy()) return false;
	if (Writer->NeedsRetry())
		return Writer->Retry(Session.ToSharedRef(), [Self = TWeakObjectPtr<UESGActionCheckpoint>(this)](FESGResult Result)
		{
			if (Self.IsValid()) Self->Saved(Result);
		});
	return Writer->Due(Now()) && SaveCheckpoint();
}
