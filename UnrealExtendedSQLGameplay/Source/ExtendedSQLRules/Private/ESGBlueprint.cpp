// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGBlueprint.h"
#include "ESGPlan.h"
#include "Messages/EFGameplayTrace.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Misc/Paths.h"

bool UESGBlueprint::IsGameplayFeatureLoaded(const FString& Feature)
{
	return ESG::IsFeatureLoaded(Feature);
}

EESGDenial UESGBlueprint::ClassifyGameplayReceipt(const FESGReceipt& Receipt)
{
	if (Receipt.Accepted) return EESGDenial::None;
	const FString& Code = Receipt.Reason;
	if (Code == TEXT("permission_denied") || Code == TEXT("denied")) return EESGDenial::Permission;
	if (Code == TEXT("permission_expired")) return EESGDenial::Expired;
	if (Code == TEXT("stale_permission") || Code == TEXT("stale_revision") || Code == TEXT("stale_cursor") ||
		Code == TEXT("stale_clock") || Code == TEXT("stale_delivery") || Code == TEXT("stale_offer")) return EESGDenial::Stale;
	if (Code == TEXT("request_conflict") || Code == TEXT("permission_conflict") || Code == TEXT("stream_conflict"))
		return EESGDenial::Conflict;
	if (Code == TEXT("plan_too_large") || Code == TEXT("receipt_too_large") || Code == TEXT("scope_too_large") ||
		Code == TEXT("reader_behind") || Code == TEXT("action_budget") || Code == TEXT("event_budget")) return EESGDenial::Capacity;
	if (Code == TEXT("outcome_unknown") || Code == TEXT("reconcile_first")) return EESGDenial::Uncertain;
	if (Code == TEXT("unavailable") || Code == TEXT("authority_unavailable") || Code == TEXT("busy") ||
		Code == TEXT("closed") || Code == TEXT("read_timeout") || Code == TEXT("read_failed") || Code == TEXT("write_failed")) return EESGDenial::Unavailable;
	return EESGDenial::Rejected;
}

bool UESGBlueprint::OpenGameplayWorld(UObject* WorldContextObject, const FString& Profile, const FString& Slot,
	FString& Error, bool CreateIfMissing)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	auto* Owner = World && World->GetNetMode() != NM_Client && World->GetGameInstance()
		? World->GetGameInstance()->GetSubsystem<UESQLSubsystem>() : nullptr;
	if (!Owner)
	{
		Error = TEXT("Gameplay requires an authority world.");
		return false;
	}
	const auto History = ESG::Releases();
	const auto Result = Owner->OpenCheckedBundle(Profile, Slot, CreateIfMissing, &ESG::CheckCatalog,History);
	Error = Result.Message;
	return Result.IsSuccess();
}

bool UESGBlueprint::UpgradeGameplayWorld(UObject* WorldContextObject, const FString& Profile, const FString& SourceSlot,
	const FString& CandidateSlot, FString& Error)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	auto* Owner = World && World->GetNetMode() != NM_Client && World->GetGameInstance()
		? World->GetGameInstance()->GetSubsystem<UESQLSubsystem>() : nullptr;
	if (!Owner || Owner->FindSession(Profile) || !ESG::Id(Profile) || !ESG::Id(SourceSlot) ||
		!ESG::Id(CandidateSlot) || SourceSlot == CandidateSlot)
	{
		Error = TEXT("Use a closed authority profile and two distinct slot IDs.");
		return false;
	}
	const FString From = Owner->GetDurableProfilePath(Profile,SourceSlot);
	const FString To = Owner->GetDurableProfilePath(Profile,CandidateSlot);
	FESQLWorldPlan Plan;
	Plan.ProfileId = Profile;
	Plan.Releases = ESG::Releases();
	// A world that was played for long is larger than the default image. The upgrade needs that much memory for a moment.
	Plan.MaxImageMB = 1024;
	FESQLRelease Staged;
	if (From.IsEmpty() || To.IsEmpty() || !Owner->LoadBundleRelease(Profile,Staged,Error) ||
		!Staged.Schema.Replace(TEXT("\r\n"),TEXT("\n")).Equals(Plan.Releases.Last().Schema) || !Staged.WorldSeed.IsEmpty())
	{
		Error = TEXT("The target gameplay bundle or slot is unavailable.");
		return false;
	}
	FESQLUpgradeReport Report;
	const auto Result = FESQLWorld::Prepare(Plan,From,To,Report);
	Error = Result.Message;
	return Result.IsSuccess();
}

bool UESGBlueprint::OpenGameplaySandbox(UObject* WorldContextObject, const FString& Profile, const FString& Content)
{
	UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_Client || !World->GetGameInstance()) return false;
	auto* Owner = World->GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	FESQLProfile P;
	P.Id = Profile;
	P.InitialSchema = ESG::Schema();
	ESG::SetSessionLimits(P.Limits);
	P.Tracked = {TEXT("rule_scope")};
	if (!Content.IsEmpty()) P.CatalogPath = FPaths::ConvertRelativePathToFull(FPaths::IsRelative(Content) ? FPaths::ProjectDir() / Content : Content);
	TSharedPtr<FESQLSession> Db;
	return Owner && Owner->OpenSession(P,Db).IsSuccess() && Db->ConfigureCaches(128);
}

UESGTransaction* UESGTransaction::RunGameplayPlan(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
	const FString& Issuer, const FString& RequestId, const FString& Plan, int64 WorldMilliseconds, int64 ExpectedRevision, bool Preview)
{
	auto* Node = NewObject<UESGTransaction>();
	Node->Context = WorldContextObject;
	Node->ProfileId = Profile;
	Node->StateScope = Scope;
	Node->ActorId = Issuer;
	Node->Key = RequestId;
	Node->Input = Plan;
	Node->Time = WorldMilliseconds;
	Node->Revision = ExpectedRevision;
	Node->bPreview = Preview;
	if (WorldContextObject) Node->RegisterWithGameInstance(WorldContextObject);
	return Node;
}

UESGTransaction* UESGTransaction::ExplainGameplayPlan(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
	const FString& Issuer, const FString& Plan, int64 WorldMilliseconds)
{
	auto* Node = RunGameplayPlan(WorldContextObject,Profile,Scope,Issuer,TEXT("explain_") + FGuid::NewGuid().ToString(EGuidFormats::Digits),Plan,WorldMilliseconds,-1,true);
	Node->bExplain = true;
	return Node;
}

/** One readable text for a tool. */
static FString Explanation(const FESGResult& R)
{
	FJsonObject Out;
	if (!R.Output.IsEmpty()) Out.SetObjectField(TEXT("output"),ESG::Parse(R.Output));
	Out.SetArrayField(TEXT("steps"),R.Trace);
	Out.SetArrayField(TEXT("changes"),R.Changes);
	Out.SetArrayField(TEXT("events"),R.Events);
	auto Cost = MakeShared<FJsonObject>();
	Cost->SetNumberField(TEXT("statements"),R.Cost.Statements);
	Cost->SetNumberField(TEXT("read_steps"),R.Cost.ReadSteps);
	Cost->SetNumberField(TEXT("write_steps"),R.Cost.WriteSteps);
	Cost->SetNumberField(TEXT("bytes"),R.Cost.BoundBytes);
	Cost->SetNumberField(TEXT("ms"),R.Cost.ElapsedMs);
	Out.SetObjectField(TEXT("cost"),Cost);
	return ESG::Json(Out);
}

void UESGTransaction::Activate()
{
	UWorld* World = Context.IsValid() ? Context->GetWorld() : nullptr;
	const auto Session = World && World->GetNetMode() != NM_Client ? UESQLSubsystem::FindOpenSession(Context.Get(),ProfileId) : nullptr;
	if (!Session)
	{
		FESGReceipt Missing;
		Missing.Reason = TEXT("authority_unavailable");
#if !UE_BUILD_SHIPPING
		const auto Trace = Context.IsStale() ? EFGameplayTrace::FContinuation{} : EFGameplayTrace::Capture(Context.Get());
		EFGameplayTrace::FScope Scope(Trace);
		if (Trace.Id) Trace.Emit(TEXT("SQL.Result"), EEFTraceOutcome::Rejected, TEXT("authority_unavailable"), this);
#endif
		return Deliver(Missing);
	}
	FESGRequest R;
#if !UE_BUILD_SHIPPING
	R.TraceContext = Context.Get();
#endif
	R.Scope = StateScope;
	R.Issuer = ActorId;
	R.Request = Key;
	R.Now = Time;
	R.ExpectedRevision = Revision;
	R.Input = Input;
	R.bPreview = bPreview;
	R.bExplain = R.bTrace = bExplain;
	ESG::Submit(Session.ToSharedRef(), MoveTemp(R), [Weak=TWeakObjectPtr<UESGTransaction>(this), Db=TWeakPtr<FESQLSession>(Session)](FESGResult Answer)
	{
		if (!Weak.IsValid()) return;
		FESGReceipt Receipt;
		if (auto Open = Db.Pin()) Receipt.WorldTimeUs = Open->GetWorldTimeUs();
		Receipt.Accepted = Answer.bAccepted;
		Receipt.Replay = Answer.bReplay;
		Receipt.Terminal = Answer.bTerminal;
		Receipt.Revision = Answer.Revision;
		Receipt.FailedStep = Answer.Step;
		Receipt.HasFailedStep = Answer.Step > 0;
		Receipt.Output = Weak->bExplain ? Explanation(Answer) : MoveTemp(Answer.Output);
		Receipt.Reason = MoveTemp(Answer.Reason);
		Receipt.Where = MoveTemp(Answer.Where);
		Weak->Deliver(Receipt);
	});
}

void UESGTransaction::Deliver(const FESGReceipt& Receipt)
{
	if (Receipt.Accepted) Completed.Broadcast(Receipt);
	else Refused.Broadcast(Receipt);
	SetReadyToDestroy();
}
