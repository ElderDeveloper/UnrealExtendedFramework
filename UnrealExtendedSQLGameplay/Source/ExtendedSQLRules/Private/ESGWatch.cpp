// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGWatch.h"

#include "Engine/World.h"
#include "ESGContext.h"
#include "ESGStorage.h"

UESGWatch* UESGWatch::WatchRule(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
	const FString& Issuer, const FString& Condition)
{
	auto* Node = NewObject<UESGWatch>();
	Node->InitAsyncAction(WorldContextObject);
	Node->ProfileId = Profile;
	Node->ScopeId = Scope;
	Node->IssuerId = Issuer;
	Node->Input = Condition;
	return Node;
}

UESGWatch* UESGWatch::WatchOffer(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
	const FString& Issuer, const FString& Condition)
{
	auto* Node = WatchRule(WorldContextObject, Profile, Scope, Issuer, Condition);
	Node->bOffer = true;
	return Node;
}

void UESGWatch::ScopeChanged()
{
	// A host offer is only valid for its exact published revision. Do not leak
	// unrelated private commits to WatchForViewer or interrupt ordinary watches.
	if (!bOffer || bProjected || LastAnswer != TEXT("true") || !IsActive()) return;
	LastAnswer.Reset();
	const int64 Withdrawn = DeliveredRevision;
	OnNativeAnswer.Broadcast(false, false, Withdrawn);
	if (IsActive()) OnAnswer.Broadcast(false, false, Withdrawn, FEFResult::Success(GetResultSource()));
}

UESGWatch* UESGWatch::AskRule(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
	const FString& Issuer, const FString& Condition)
{
	auto* Node = WatchRule(WorldContextObject, Profile, Scope, Issuer, Condition);
	Node->bOnce = true;
	return Node;
}

UESGWatch* UESGWatch::WatchForViewer(UObject* WorldContextObject, const FString& Profile, const FString& Scope,
	const FString& Issuer, const FString& Condition, const TArray<FString>& ApprovedQuestions)
{
	auto* Node = WatchRule(WorldContextObject, Profile, Scope, Issuer, Condition);
	Node->bProjected = true;
	Node->SetGameplayVisibility(ApprovedQuestions);
	return Node;
}

bool UESGWatch::SetGameplayVisibility(const TArray<FString>& ApprovedQuestions)
{
	if (!bProjected || IsFinished()) return false;
	TArray<FString> Parsed;
	int32 Remaining = 131072;
	bool bValid = ApprovedQuestions.Num() <= 128;
	if (bValid)
	{
		for (const FString& Question : ApprovedQuestions)
		{
			TSharedPtr<FJsonObject> Value;
			if (Question.Len() > Remaining || !ESG::Decode(Question, Value) || !ESG::Id(ESG::Str(*Value,TEXT("ask"))) ||
				Value->HasField(TEXT("do")))
			{
				bValid = false;
				break;
			}
			Remaining -= Question.Len();
			Parsed.Add(ESG::Json(*Value));
		}
	}
	Grants.Reset();
	if (bValid) Grants = MoveTemp(Parsed);
	++PolicyRevision;
	if (OwnerSession.IsValid()) RefreshGameplayRule();
	return bValid;
}

void UESGWatch::ExecuteAction()
{
	if (!ESG::Id(IssuerId) ||
		Input.Len() > 131072 || !ESG::Decode(Input, Predicate))
	{
		FailInvalidArgument(TEXT("A host, valid scope and issuer, and one rule condition are required."));
		return;
	}
	StartScopeWatch();
}

void UESGScopeWatch::StartScopeWatch()
{
	UWorld* World = GetWorldContextObject() ? GetWorldContextObject()->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_Client || !ESG::Id(ScopeId))
	{
		FailInvalidArgument(TEXT("A host and a valid scope are required."));
		return;
	}
	const auto Session = OpenWatch(ProfileId);
	if (!Session) return;
	OwnerSession = Session;
	ClosedHandle = Session->OnClosed().AddUObject(this, &UESGScopeWatch::Closed);
	if (StartSharedWatch()) return;
	if (!bOnce)
	{
		// Subscribe first. The initial read may already be queued behind a write.
		WatchId = Session->WatchRow(TEXT("rule_scope"), FESQLKey({FESQLValue::Text(ScopeId)}),
			MakeWeakCallback<int64, TConstArrayView<FESQLDelta>>([this](int64 Revision, TConstArrayView<FESQLDelta>)
			{
				RequiredRevision = Revision;
				ScopeChanged();
				if (IsActive()) Refresh();
			}));
		if (!WatchId)
		{
			CancelWork();
			FailInvalidArgument(TEXT("Track rule_scope and check the SQL watcher limit."));
			return;
		}
	}
	Refresh();
}

void UESGWatch::RefreshGameplayRule()
{
	if (bOnce || !IsActive() || !OwnerSession.IsValid()) return;
	bRefreshLive = true;
	Refresh();
}

void UESGWatch::PollClock()
{
	if (auto Session=OwnerSession.Pin(); Session && Session->GetWorldTimeUs()/1000 - LastClock >= 100)
		RefreshGameplayRule();
}

FESQLStatement UESGWatch::Snapshot() const
{
	return ESG::Storage::WatchQuery(ScopeId,IssuerId,*Predicate);
}

void UESGScopeWatch::InvalidateSnapshot()
{
	bInvalidated = true;
	Refresh();
}

void UESGScopeWatch::Refresh()
{
	const auto Session = OwnerSession.Pin();
	if (!Session || !Session->IsOpen() || !IsActive() || Ticket) return;
	if (RetryHandle.IsValid())
	{
		Session->OnUpdated().Remove(RetryHandle);
		RetryHandle.Reset();
	}
	// Read revision, time and the required dependencies in one SQLite snapshot.
	bInvalidated = false;
	FESQLStatement Query = Snapshot();
	Ticket = Session->Read(MoveTemp(Query), [Weak = TWeakObjectPtr<UESGScopeWatch>(this)](FESQLResult Result)
	{
		if (auto* Node = Weak.Get(); Node && Node->IsActive()) Node->Receive(MoveTemp(Result));
	});
}

void UESGScopeWatch::Receive(FESQLResult Data)
{
	Ticket = 0;
	const auto Session = OwnerSession.Pin();
	if (!Session || !Session->IsOpen()) return; // OnClosed follows the final drain.
	if (!GetWorldContextObject())
	{
		CancelWork();
		FinishAction();
		return;
	}
	if (Data.Status == EESQLStatus::Busy)
	{
		RetryHandle = Session->OnUpdated().AddUObject(this, &UESGScopeWatch::Refresh);
		return;
	}
	if (!Data.IsSuccess())
	{
		CancelWork();
		FailAction(Data.ToEFResult());
		return;
	}
	if (bInvalidated || Data.Revision < RequiredRevision) return Refresh();
	Publish(Data);
}

void UESGWatch::Publish(const FESQLResult& Data)
{
	const auto Session = OwnerSession.Pin();
	FESGContext Context;
	Context.Issuer = IssuerId;
	Context.Scope = ScopeId;
	ESG::Storage::FImage Image;
	if (!Image.DecodeRows(Data))
	{
		CancelWork();
		FailInvalidArgument(TEXT("Incompatible gameplay state."));
		return;
	}
	Context.Root = Image.Root;
	Context.Authority = Session;
	Context.Now = FMath::Max(Image.Clock,Session->GetWorldTimeUs()/1000);
	const int64 Revision = Image.Revision;
	if (!IsActive() || (Revision <= DeliveredRevision && !bRefreshLive)) return;
	bRefreshLive = false;
	LastClock = Context.Now;
	const int64 Policy = PolicyRevision;
	if (bProjected) Context.VisibleQuestions = &Grants;
	FJsonObject Query;
	Query.SetObjectField(TEXT("when"), Predicate);
	const bool bEvaluated = Context.Run(TEXT("rule_evaluate"), Query);
	// A live provider may refresh or revoke access during the call.
	if (!IsActive() || Policy != PolicyRevision) return;
	if (!bEvaluated)
	{
		CancelWork();
		FailInvalidArgument(Context.Error);
		return;
	}
	if (!IsActive()) return;
	if (Context.bLiveQuestion && !bOnce && !ClockHandle.IsValid())
		ClockHandle = Session->OnUpdated().AddUObject(this, &UESGWatch::PollClock);
	const FString Answer = ESG::Str(*Context.Output, TEXT("answer"));
	const bool bUnchanged = LastAnswer == Answer && (bProjected || Revision == DeliveredRevision);
	LastAnswer = Answer;
	DeliveredRevision = Revision;
	if (bUnchanged) return;
	const int64 AnswerRevision = bProjected ? ++PublicRevision : Revision;
	if (bOnce)
	{
		CancelWork();
		if (!FinishAction()) return;
	}
	const bool bKnown = Answer != TEXT("unknown"), bPass = Answer == TEXT("true");
	OnNativeAnswer.Broadcast(bKnown, bPass, AnswerRevision);
	if ((bOnce || IsActive()) && Policy == PolicyRevision)
		OnAnswer.Broadcast(bKnown, bPass, AnswerRevision, FEFResult::Success(GetResultSource()));
}

void UESGScopeWatch::Closed()
{
	CancelWork();
	if (GetWorldContextObject()) FailAction(FESQLResult::Error(EESQLStatus::Closed, TEXT("Gameplay session closed.")).ToEFResult());
	else FinishAction();
}

void UESGWatch::CancelWork()
{
	if (const auto Session = OwnerSession.Pin(); Session && ClockHandle.IsValid())
		Session->OnUpdated().Remove(ClockHandle);
	Super::CancelWork();
}

void UESGScopeWatch::CancelWork()
{
	if (const auto Session = OwnerSession.Pin())
	{
		if (WatchId) Session->Unwatch(WatchId);
		Session->OnClosed().Remove(ClosedHandle);
		if (RetryHandle.IsValid()) Session->OnUpdated().Remove(RetryHandle);
		const int64 Pending = Ticket;
		Ticket = WatchId = 0;
		OwnerSession.Reset();
		if (Pending) Session->Cancel(Pending);
	}
}

void UESGWatch::BroadcastFailure(const FEFResult& Result)
{
	OnFailure.Broadcast(false, false, 0, Result);
}
