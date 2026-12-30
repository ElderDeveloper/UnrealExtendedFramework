// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgInspect.h"

#if EXTENDED_DEBUG_ENABLED
#include "EDbgSettings.h"
#include "EDbgSubsystem.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"

bool FEDbgInspect::RegisterActor(const FString& Alias, AActor* Target, TMap<FString, FEDbgActorField> AllowedFields)
{
	if (bShutdown || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled || !IsValid(Target)
		|| !EDbgScenario::IsIdentifier(Alias) || AllowedFields.IsEmpty() || AllowedFields.Num() > 32) return false;
	for (const auto& Field : AllowedFields)
	{
		if (!Field.Value || !EDbgScenario::IsIdentifier(Field.Key, true)) return false;
	}
	Choices.RemoveAll([&](const FChoice& Row) { return !Row.Target.IsValid() || Row.Alias == Alias; });
	if (Choices.Num() == 16) return false;
	if (SelectedAlias == Alias) ClearActor();
	Choices.Add(FChoice{Alias, TWeakObjectPtr<AActor>(Target), MoveTemp(AllowedFields)});
	return true;
}

bool FEDbgInspect::NextActor(UEDbgSubsystem* Debug)
{
	if (!IsInGameThread() || !Debug || Debug->GetInspector().Get() != this) return false;
	Choices.RemoveAll([&](const FChoice& Row) { return !Row.Target.IsValid() || Row.Target->GetWorld() != Debug->GetWorld(); });
	if (Choices.IsEmpty()) return false;
	const int32 Current = Choices.IndexOfByPredicate([this](const FChoice& Row) { return Row.Alias == SelectedAlias; });
	const auto& Next = Choices[(Current + 1) % Choices.Num()];
	if (!SelectActor(Next.Target.Get(), Next.Fields)) return false;
	SelectedAlias = Next.Alias;
	return true;
}

bool FEDbgInspect::SelectActor(AActor* Target, TMap<FString, FEDbgActorField> AllowedFields)
{
	if (bShutdown || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled || !IsValid(Target)
		|| AllowedFields.IsEmpty() || AllowedFields.Num() > 32) return false;
	for (const auto& Field : AllowedFields)
	{
		if (!Field.Value || !EDbgScenario::IsIdentifier(Field.Key, true)) return false;
	}
	ClearActor();
	Actor = Target;
	for (auto& Field : AllowedFields) Fields.Add(Field.Key).Read = MoveTemp(Field.Value);
	return true;
}

void FEDbgInspect::ClearActor()
{
	++Selection;
	SelectedAlias.Reset();
	Actor.Reset();
	Fields.Reset();
	NextSample = 0;
}

bool FEDbgInspect::AddSaveSample(const FEDbgSaveSummary& Snapshot)
{
	if (bShutdown || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled || Snapshot.SchemaVersion < 0
		|| Snapshot.FileFormat < INDEX_NONE || Snapshot.Sequence < 0 || !EDbgScenario::IsIdentifier(Snapshot.Map)) return false;
	if (Saves.Num() == 2) Saves.RemoveAt(0);
	Saves.Add(Snapshot);
	return true;
}

bool FEDbgInspect::ObserveRequest(const FGuid& OccurrenceId, EEDbgRequestStage Stage, double LocalSeconds)
{
	if (bShutdown || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled || !OccurrenceId.IsValid()
		|| Stage > EEDbgRequestStage::Disconnected || !FMath::IsFinite(LocalSeconds) || LocalSeconds < 0) return false;
	auto* Row = Requests.FindByPredicate([&](const FRequest& Item) { return Item.Id == OccurrenceId; });
	if (!Row)
	{
		if (Requests.Num() == 64) Requests.RemoveAt(0);
		Row = &Requests.AddDefaulted_GetRef();
		Row->Id = OccurrenceId;
	}
	switch (Stage)
	{
	case EEDbgRequestStage::Sent:
		if (Row->Sent.IsSet() || (Row->Applied.IsSet() && LocalSeconds > Row->Applied.GetValue())
			|| (Row->Disconnected.IsSet() && LocalSeconds > Row->Disconnected.GetValue())) return false;
		Row->Sent = LocalSeconds;
		return true;
	case EEDbgRequestStage::Accepted:
	case EEDbgRequestStage::Rejected:
		if (Row->Decision.IsSet() || (Stage == EEDbgRequestStage::Rejected
			&& (Row->Applied.IsSet() || Row->Disconnected.IsSet()))) return false;
		Row->Decision = LocalSeconds;
		Row->bRejected = Stage == EEDbgRequestStage::Rejected;
		return true;
	case EEDbgRequestStage::Applied:
		if (Row->Applied.IsSet() || Row->bRejected || Row->Disconnected.IsSet() || (Row->Sent.IsSet() && LocalSeconds < Row->Sent.GetValue())) return false;
		Row->Applied = LocalSeconds;
		return true;
	case EEDbgRequestStage::Disconnected:
		if (Row->Disconnected.IsSet() || Row->Applied.IsSet() || Row->bRejected
			|| (Row->Sent.IsSet() && LocalSeconds < Row->Sent.GetValue())) return false;
		Row->Disconnected = LocalSeconds;
		return true;
	default: return false;
	}
}

void FEDbgInspect::Tick(UEDbgSubsystem* Debug, double Now)
{
	if (bShutdown || !Debug) return;
	if (bPending) TickVisual(Debug, Now);
	if (Fields.IsEmpty() || Now < NextSample || !Actor.IsValid() || !UEDbgSettings::Get()->bEnabled) return;
	NextSample = Now + 0.2;
	if (Actor->GetWorld() != Debug->GetWorld())
	{
		Actor.Reset();
		return;
	}
	const uint64 Before = Selection;
	for (auto& Field : Fields)
	{
		auto Reader = Field.Value.Read;
		const TOptional<FEDbgValue> NewValue = Reader(*Actor.Get());
		// A project probe may synchronously clear the selection or destroy the actor.
		if (Selection != Before || !Actor.IsValid()) return;
		FSample& Sample = Field.Value;
		if (Sample.Updated > 0 && (Sample.Value.IsSet() != NewValue.IsSet()
			|| (Sample.Value.IsSet() && !(Sample.Value.GetValue() == NewValue.GetValue()))))
		{
			++Sample.Changes;
		}
		Sample.Value = NewValue;
		Sample.Updated = Now;
	}
}

FString FEDbgInspect::Describe() const
{
	FString Text = TEXT("ACTOR   •   5 Hz\n");
	if (!SelectedAlias.IsEmpty()) Text += SelectedAlias + TEXT("\n");
	if (Fields.IsEmpty()) Text += TEXT("No project selection.\n");
	for (const auto& Field : Fields)
	{
		const FSample& Row = Field.Value;
		const FString Value = !Actor.IsValid() ? FString(TEXT("invalid actor"))
			: Row.Value.IsSet() ? Row.Value.GetValue().ToString() : FString(TEXT("unavailable"));
		Text += FString::Printf(TEXT("%s   %s   |   changes %d   |   sample %.3f s\n"), *Field.Key, *Value, Row.Changes, Row.Updated);
	}
	Text += TEXT("\nSAVE CHECKPOINTS   •   metadata only\n");
	for (const auto& Row : Saves)
	{
		const FString Format = Row.FileFormat == INDEX_NONE ? FString(TEXT("unknown")) : FString::FromInt(Row.FileFormat);
		Text += FString::Printf(TEXT("Schema %d   |   format %s   |   %s   |   sequence %lld\n"),
			Row.SchemaVersion, *Format, *Row.Map, Row.Sequence);
	}
	if (Saves.Num() == 2)
	{
		const TCHAR* FormatChange = Saves[0].FileFormat == INDEX_NONE || Saves[1].FileFormat == INDEX_NONE
			? TEXT("unknown") : (Saves[0].FileFormat == Saves[1].FileFormat ? TEXT("unchanged") : TEXT("changed"));
		Text += FString::Printf(TEXT("Schema %s   |   format %s   |   map %s   |   sequence change %lld\n"),
			Saves[0].SchemaVersion == Saves[1].SchemaVersion ? TEXT("unchanged") : TEXT("changed"),
			FormatChange,
			Saves[0].Map == Saves[1].Map ? TEXT("unchanged") : TEXT("changed"), Saves[1].Sequence - Saves[0].Sequence);
	}
	else Text += TEXT("Waiting for two project samples.\n");
	Text += TEXT("\nREQUESTS   •   elapsed time on this client only\n");
	for (const auto& Row : Requests)
	{
		const FString Elapsed = Row.Sent.IsSet() && Row.Applied.IsSet()
			? FString::Printf(TEXT("%.2f ms"), (Row.Applied.GetValue() - Row.Sent.GetValue()) * 1000.0)
			: FString(TEXT("unavailable"));
		Text += FString::Printf(TEXT("%s   |   %s   |   %s   |   %s   |   %s\n"),
			*Row.Id.ToString(EGuidFormats::Digits), Row.Sent.IsSet() ? TEXT("sent") : TEXT("no request sample"),
			Row.Decision.IsSet() ? (Row.bRejected ? TEXT("rejected") : TEXT("accepted")) : TEXT("no decision"),
			Row.Disconnected.IsSet() ? TEXT("disconnected") : Row.Applied.IsSet() ? TEXT("applied") : TEXT("no application sample"), *Elapsed);
	}
	if (Requests.IsEmpty()) Text += TEXT("No request samples.\n");
	return Text;
}

void FEDbgInspect::Shutdown()
{
	bShutdown = true;
	if (bPending) EndCapture();
	ClearActor();
	Choices.Reset();
	Ready = nullptr;
	Requests.Reset();
	Saves.Reset();
	Candidate.Empty();
	Reference.Empty();
	Comparison = FEDbgImageComparison();
}
#endif
