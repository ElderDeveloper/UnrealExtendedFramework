// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGIntentComponent.h"
#include "ESGPlan.h"
#include "ESQLSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace ESG::GuestRequests
{
	// Account for work across controller changes, until the submission callback.
	struct FWindow
	{
		static constexpr int32 MaxStarts = 20;
		static constexpr int32 MaxPending = 16;
		TArray<double, TInlineAllocator<MaxStarts>> Starts;
		int32 Pending = 0;
	};

	struct FPlayers
	{
		TMap<FString, TSharedPtr<FWindow>> Active;
		double NextSweep = 0;
	};
	static TMap<FESQLSession*, FPlayers> Sessions;

	static TSharedPtr<FWindow> Start(FESQLSession& Db, const FString& Issuer, double Now)
	{
		check(IsInGameThread());
		if (!Db.IsOpen()) return {};
		const int32 Limit = Db.MaxPending();
		if (Db.NumPending() >= Limit - Limit / 4) return {};
		if (!Sessions.Contains(&Db))
		{
			Db.OnClosed().AddLambda([Key = &Db]() { Sessions.Remove(Key); });
			Sessions.Add(&Db);
		}
		FPlayers& Players = Sessions.FindChecked(&Db);
		if (Now >= Players.NextSweep)
		{
			Players.NextSweep = Now + 1;
			for (auto It = Players.Active.CreateIterator(); It; ++It)
			{
				const FWindow& W = *It.Value();
				if (!W.Pending && W.Starts.Last() <= Now - 1) It.RemoveCurrent();
			}
		}
		TSharedPtr<FWindow>& Window = Players.Active.FindOrAdd(Issuer);
		if (!Window) Window = MakeShared<FWindow>();
		Window->Starts.RemoveAll([Now](double Time){ return Time <= Now - 1; });
		if (Window->Pending >= FWindow::MaxPending || Window->Starts.Num() >= FWindow::MaxStarts) return {};
		Window->Starts.Add(Now);
		++Window->Pending;
		return Window;
	}
}

static FString GameplayGuestKey(int64 Epoch, FGuid RequestId)
{
	return TEXT("guest_") + LexToString(Epoch) + TEXT("_") + RequestId.ToString(EGuidFormats::Digits);
}

void ESG::PruneGuestReceipt(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer,
	FGuid RequestId, TFunction<void(FESQLResult)> Reply)
{
	check(IsInGameThread());
	if (!Session->IsManagedAuthority() || !Id(Scope) || !Id(Issuer) || !RequestId.IsValid())
		return Reply(FESQLResult::Error(EESQLStatus::InvalidArgument,TEXT("A bound guest receipt and managed authority are required.")));
	// Preserve the original canonical intent, acceptance and revision. Deleting a guest
	// request outright would allow a second debit under the same operation ID.
	FESQLCommand Work;
	Work.bFullSync=true;
	Work.DebugName=TEXT("gameplay_prune_guest");
	auto& S=Work.Statements.AddDefaulted_GetRef();
	S.Sql=TEXT("UPDATE rule_receipt SET outcome=json_set(outcome,'$.step',0,'$.reason','private','$.output','') ")
		TEXT("WHERE scope=:scope AND issuer=:issuer AND request=:request AND json_type(outcome,'$.accepted') IN ('true','false')");
	S.Parameters.Add(TEXT("scope"),FESQLValue::Text(Scope));
	S.Parameters.Add(TEXT("issuer"),FESQLValue::Text(Issuer));
	S.Parameters.Add(TEXT("request"),FESQLValue::Text(GameplayGuestKey(Session->GetWorldEpoch(),RequestId)));
	S.ExpectedChanges=1;
	S.RefusalReason=TEXT("missing_guest_receipt");
	Session->Write(MoveTemp(Work),MoveTemp(Reply));
}

bool FESGIntent::IsValid() const
{
	return (WorldId.IsValid() ? Epoch > 0 : Epoch == 0) && RequestId.IsValid() && ESG::Id(Verb) && ESG::Id(Target) && Version > 0 && Selection >= 0 &&
		Selection <= 65535 && OfferedRevision >= 0 && OfferedRevision <= 9007199254740991LL;
}

UESGIntentComponent::UESGIntentComponent()
{
	SetIsReplicatedByDefault(true);
}

bool UESGIntentComponent::BindGameplayPlayer(const FString& Profile, const FString& Scope, const FString& Player)
{
	if (!Cast<APlayerController>(GetOwner()) || !GetOwner()->HasAuthority()) return false;
	Current.Invalidate();
	ClearLane();
	BoundSession.Reset();
	auto Db = UESQLSubsystem::FindOpenSession(this,Profile);
	if (Db && Db->IsManagedAuthority() && ESG::Id(Scope) && ESG::Id(Player) &&
		Db->GetWorldEpoch() > 0 && FGuid::Parse(Db->GetWorldId(),BoundWorld))
	{
		Current = FGuid::NewGuid();
		BoundEpoch = Db->GetWorldEpoch();
		ProfileId = Profile;
		StateScope = Scope;
		Issuer = Player;
		BoundSession = Db;
	}
	ClientBound(Current,BoundWorld,BoundEpoch);
	return Current.IsValid();
}

void UESGIntentComponent::ClientBound_Implementation(FGuid Binding, FGuid WorldId, int64 Epoch)
{
	ClearLane();
	Current = Binding;
	BoundWorld = WorldId;
	BoundEpoch = Epoch;
	// Controller RPCs can arrive before this subobject update under Iris.
	// Notify listeners from the component only after local invalidation.
	OnNativeBinding.Broadcast(Binding.IsValid());
	if (IsValid(this) && Binding == Current) OnGameplayBinding.Broadcast(Binding.IsValid());
}

void UESGIntentComponent::ClearLane()
{
	if (Backoff.IsValid() && GetWorld()) GetWorld()->GetTimerManager().ClearTimer(Backoff);
	BoundWorld.Invalidate();
	BoundEpoch = 0;
	Pending.Reset();
	Lane.Reset();
	BusyCount = 0;
	bBlocked = false;
}

bool UESGIntentComponent::PinGameplayIntent(FESGIntent& Intent) const
{
	if (!Current.IsValid() || !Intent.IsValid()) return false;
	if (!Intent.WorldId.IsValid())
	{
		Intent.WorldId = BoundWorld;
		Intent.Epoch = BoundEpoch;
	}
	return Intent.WorldId == BoundWorld && Intent.Epoch <= BoundEpoch;
}

bool UESGIntentComponent::QueueGameplayIntent(const FESGIntent& Intent)
{
	if (bBlocked || Lane.Num() >= ESG::GuestRequests::FWindow::MaxPending || Pending.Contains(Intent.RequestId) ||
		Lane.ContainsByPredicate([&](const auto& Entry){ return Entry.RequestId == Intent.RequestId; })) return false;
	FESGIntent Pinned = Intent;
	if (!PinGameplayIntent(Pinned)) return false;
	Lane.Add(MoveTemp(Pinned));
	PumpLane();
	return true;
}

void UESGIntentComponent::PumpLane()
{
	if (Lane.IsEmpty() || bBlocked || Pending.Contains(Lane[0].RequestId) || !GetWorld() ||
		GetWorld()->GetTimerManager().IsTimerActive(Backoff)) return;
	// A local listen player can receive an immediate busy reply during Dispatch.
	const FESGIntent Head = Lane[0];
	Dispatch(Head);
}

bool UESGIntentComponent::SendGameplayIntent(const FESGIntent& Intent)
{
	if (Lane.ContainsByPredicate([&](const auto& Entry){ return Entry.RequestId == Intent.RequestId; })) return false;
	FESGIntent Pinned = Intent;
	return PinGameplayIntent(Pinned) && Dispatch(Pinned);
}

bool UESGIntentComponent::Dispatch(const FESGIntent& Intent)
{
	if (!Current.IsValid() || !Intent.IsValid() || Pending.Contains(Intent.RequestId) || Pending.Num() >= ESG::GuestRequests::FWindow::MaxPending) return false;
	Pending.Add(Intent.RequestId);
	ServerIntent(Current, Intent);
	return true;
}

FString UESGIntentComponent::BuildGameplayPlan_Implementation(const FString& Player, const FString& Scope, const FESGIntent& Intent) const
{
	const FBuildPlan Policy = NativePolicy;
	return Policy.IsBound() ? Policy.Execute(Player, Scope, Intent) : FString();
}

FString UESGIntentComponent::GameplayPublicReason_Implementation(const FESGIntent&, const FString&) const
{
	return TEXT("refused");
}

int32 UESGIntentComponent::GameplayPublicAction_Implementation(const FESGIntent& Intent, const FString& PrivateReason, int32 PrivateStep) const
{
	const FPublicAction Policy = NativePublicAction;
	return Policy.IsBound() ? Policy.Execute(Intent, PrivateReason, PrivateStep) : INDEX_NONE;
}

void UESGIntentComponent::ServerIntent_Implementation(FGuid Binding, const FESGIntent& Intent)
{
	if (!Binding.IsValid() || Binding != Current || !Intent.IsValid()) return;
	auto Db = BoundSession.Pin();
	if (!Db || Db != UESQLSubsystem::FindOpenSession(this, ProfileId))
	{
		FESGReceipt Busy;
		Busy.Reason = TEXT("unavailable");
		ClientAnswer(Binding, Intent.RequestId, Busy);
		return;
	}
	auto Window = ESG::GuestRequests::Start(*Db, Issuer, FPlatformTime::Seconds());
	if (!Window)
	{
		FESGReceipt Busy;
		Busy.Reason = TEXT("busy");
		ClientAnswer(Binding, Intent.RequestId, Busy);
		return;
	}
	FESGRequest R;
	R.Scope = StateScope;
	R.Issuer = Issuer;
	if (Intent.WorldId != BoundWorld || Intent.Epoch < 1 || Intent.Epoch > Db->GetWorldEpoch())
	{
		--Window->Pending;
		FESGReceipt Unknown;
		Unknown.Reason = TEXT("outcome_unknown");
		ClientAnswer(Binding, Intent.RequestId, Unknown);
		return;
	}
	R.Request = GameplayGuestKey(Intent.Epoch,Intent.RequestId);
	R.bReceiptOnly = Intent.Epoch != Db->GetWorldEpoch();
	R.ExpectedRevision = Intent.OfferedRevision;
	R.Now = Db->GetWorldTimeUs() / 1000;
	FJsonObject Input;
	Input.SetStringField(TEXT("verb"),Intent.Verb);
	Input.SetStringField(TEXT("target"),Intent.Target);
	Input.SetStringField(TEXT("world"),Db->GetWorldId());
	Input.SetNumberField(TEXT("selection"),Intent.Selection);
	Input.SetNumberField(TEXT("version"),Intent.Version);
	R.Input = ESG::Json(Input);
	const TWeakObjectPtr<UESGIntentComponent> Weak(this);
	R.Resolve = [Weak, Binding, Intent](const FJsonObject&,const FJsonObject&)
	{
		TSharedPtr<FJsonObject> Plan;
		if (auto* Channel = Weak.Get(); Channel && Channel->Current == Binding)
		{
			const FString Body = Channel->BuildGameplayPlan(Channel->Issuer,Channel->StateScope,Intent);
			if (Body.Len() <= 131072 && ESG::Decode(Body, Plan) && Weak.IsValid() && Channel->Current == Binding) return Plan;
		}
		return TSharedPtr<FJsonObject>();
	};
	ESG::Submit(Db.ToSharedRef(),MoveTemp(R),[Weak, Binding, Intent, Window](FESGResult Answer)
	{
		--Window->Pending;
		auto* Channel = Weak.Get();
		if (!Channel || Channel->Current != Binding || !Channel->BoundSession.IsValid() ||
			Channel->BoundSession.Pin() != UESQLSubsystem::FindOpenSession(Channel, Channel->ProfileId)) return;
		FESGReceipt Public;
		Public.WorldTimeUs = Channel->BoundSession.Pin()->GetWorldTimeUs();
		Public.Accepted = Answer.bAccepted;
		Public.Terminal = Answer.bTerminal;
		Public.Replay = Answer.bReplay;
		Public.Revision = Answer.Revision;
		if (!Answer.bTerminal && (Answer.Reason == TEXT("outcome_unknown") || Answer.Reason == TEXT("busy")))
			Public.Reason = Answer.Reason;
		else if (!Answer.bAccepted && Answer.Reason == TEXT("private")) Public.Reason = TEXT("refused");
		else if (!Answer.bAccepted)
		{
			const FString Code = Channel->GameplayPublicReason(Intent,Answer.Reason);
			Public.Reason = ESG::Id(Code) ? Code : TEXT("refused");
			if (!Weak.IsValid() || Channel->Current != Binding) return;
			if (Answer.bTerminal && Answer.Step > 0)
			{
				const int32 Index = Channel->GameplayPublicAction(Intent, Answer.Reason, Answer.Step);
				if (Index >= 0 && Index < 256)
				{
					Public.HasFailedStep = true;
					Public.FailedStep = Index;
				}
			}
		}
		if (Weak.IsValid() && Channel->Current == Binding) Channel->ClientAnswer(Binding, Intent.RequestId, Public);
	});
}

void UESGIntentComponent::ClientAnswer_Implementation(FGuid Binding, FGuid RequestId, const FESGReceipt& Result)
{
	if (Binding != Current || !Pending.Remove(RequestId)) return;
	if (!Lane.IsEmpty() && Lane[0].RequestId == RequestId)
	{
		if (Result.Terminal)
		{
			Lane.RemoveAt(0);
			BusyCount = 0;
		}
		else if (Result.Reason == TEXT("busy") && GetWorld())
		{
			const float Delay = 0.125f * (1 << BusyCount);
			BusyCount = FMath::Min(3,BusyCount + 1);
			GetWorld()->GetTimerManager().SetTimer(Backoff, FTimerDelegate::CreateWeakLambda(this,[this]()
			{
				Backoff.Invalidate();
				PumpLane();
			}), Delay, false);
		}
		else bBlocked = true;
	}
	OnNativeReceipt.Broadcast(RequestId, Result);
	if (IsValid(this) && Binding == Current) OnGameplayReceipt.Broadcast(RequestId, Result);
	if (IsValid(this) && Binding == Current) PumpLane();
}

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGSQLFixture.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGIntentWindowTest, "UnrealExtendedSQLGameplay.Rules.IntentWindow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGIntentWindowTest::RunTest(const FString&)
{
	using namespace ESG::GuestRequests;
	ESG::Tests::FSQLFixture Host(*this);
	if (!Host.Open()) return false;
	TSharedPtr<FWindow> First;
	for (int32 I = 0; I < 16; ++I)
	{
		auto Ticket = Start(*Host.Db, TEXT("ada"), I < 8 ? 10.0 : 10.75);
		if (!TestTrue(TEXT("Shared pending window"), Ticket && (!First || Ticket == First))) return false;
		First = Ticket;
	}
	TestFalse(TEXT("Another binding cannot exceed pending cap"), Start(*Host.Db, TEXT("ada"), 10.75).IsValid());
	TestTrue(TEXT("Independent player"), Start(*Host.Db, TEXT("bea"), 10.75).IsValid());
	First->Pending -= 16;
	for (int32 I = 0; I < 4; ++I)
		if (!TestTrue(TEXT("Twenty starts"), Start(*Host.Db, TEXT("ada"), 10.875) == First)) return false;
	TestFalse(TEXT("Twenty-first is busy"), Start(*Host.Db, TEXT("ada"), 10.99).IsValid());
	for (int32 I = 0; I < 8; ++I)
		if (!TestTrue(TEXT("Only the first eight expire"), Start(*Host.Db, TEXT("ada"), 11.0) == First)) return false;
	TestFalse(TEXT("Later starts still count"), Start(*Host.Db, TEXT("ada"), 11.0).IsValid());
	TestEqual(TEXT("Refusals cost no pending slot"), First->Pending, 12);
	TestTrue(TEXT("Unfinished work survives a sweep"), Start(*Host.Db, TEXT("ada"), 12.0) == First);
	First->Pending = 0;
	TestTrue(TEXT("Idle entries retire"), Start(*Host.Db, TEXT("ada"), 13.0) != First);
	auto* Key = Host.Db.Get();
	Host.Db->Close();
	TestFalse(TEXT("No admission state after close"), Sessions.Contains(Key));
	return true;
}
#endif
