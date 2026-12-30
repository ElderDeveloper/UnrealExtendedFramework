// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAssetDiagnostics.h"

#if !UE_BUILD_SHIPPING
#include "Assets/EFAssetDiagnosticsInternal.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"

EFAssets::FOnAssetEvent& EFAssets::OnAssetEvent()
{
	static FOnAssetEvent Observers;
	return Observers;
}

namespace EFAssetLoadingPrivate
{
	static bool bEmitting = false;

	bool Observed()
	{
		return IsInGameThread() && !bEmitting && EFAssets::OnAssetEvent().IsBound();
	}

	void Emit(const UGameInstance* Game, FEFAssetLoadEvent Event)
	{
		if (!Observed()) return;
		TGuardValue<bool> Guard(bEmitting, true);
		Event.Time = FDateTime::UtcNow().ToIso8601();
		EFAssets::OnAssetEvent().Broadcast(Game, Event);
	}
}

FString EFAssets::ToJson(const TArray<FEFAssetLoadEvent>& Events, int32 Dropped)
{
	FString Json;
	auto W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	W->WriteObjectStart();
	W->WriteValue(TEXT("schema"), TEXT("Extended.Assets.1"));
	W->WriteValue(TEXT("droppedEvents"), Dropped);
	W->WriteArrayStart(TEXT("events"));
	for (const auto& E : Events)
	{
		W->WriteObjectStart();
		W->WriteValue(TEXT("time"), E.Time);
		W->WriteValue(TEXT("stage"), E.Stage);
		W->WriteValue(TEXT("session"), E.Session.IsValid() ? E.Session.ToString() : FString());
		// Keep counters lossless in tools that parse JSON numbers as doubles.
		W->WriteValue(TEXT("requestId"), LexToString(E.RequestId));
		W->WriteValue(TEXT("leaseId"), LexToString(E.LeaseId));
		W->WriteValue(TEXT("transitionId"), LexToString(E.TransitionId));
		W->WriteValue(TEXT("group"), E.Group);
		W->WriteValue(TEXT("world"), E.World);
		W->WriteValue(TEXT("netMode"), E.NetMode);
		W->WriteValue(TEXT("owner"), E.Owner);
		W->WriteValue(TEXT("scope"), E.Scope);
		W->WriteValue(TEXT("code"), E.Code);
		W->WriteValue(TEXT("priority"), E.Priority);
		W->WriteValue(TEXT("durationMs"), E.DurationMs);
		if (E.QueueMs >= 0) W->WriteValue(TEXT("queueMs"), E.QueueMs);
		W->WriteValue(TEXT("playtest"), E.Playtest);
		W->WriteValue(TEXT("attempt"), E.Attempt);
		W->WriteValue(TEXT("step"), E.Step);
		W->WriteValue(TEXT("totalItems"), E.TotalItems);
		W->WriteValue(TEXT("omittedItems"), FMath::Max(0, E.TotalItems - E.Items.Num()));
		W->WriteArrayStart(TEXT("items"));
		for (const auto& Row : E.Items)
		{
			W->WriteObjectStart();
			W->WriteValue(TEXT("path"), Row.Path);
			W->WriteValue(TEXT("expected"), Row.Expected);
			W->WriteValue(TEXT("actual"), Row.Actual);
			W->WriteValue(TEXT("code"), Row.Code);
			W->WriteValue(TEXT("required"), Row.bRequired);
			W->WriteValue(TEXT("classReference"), Row.bClassReference);
			W->WriteObjectEnd();
		}
		W->WriteArrayEnd();
		W->WriteObjectEnd();
	}
	W->WriteArrayEnd();
	W->WriteObjectEnd();
	W->Close();
	return Json;
}
#endif
