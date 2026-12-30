// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGIntentComponent.h"
#include "ESGPlan.h"
#include "ESGStorage.h"
#include "ESGWorkerDispatch.h"
#include "ESQLSubsystem.h"
#include "Hash/CityHash.h"
#include "Misc/Compression.h"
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
				if (!W.Pending && (W.Starts.IsEmpty() || W.Starts.Last() <= Now - 1)) It.RemoveCurrent();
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

namespace ESG::Timelines
{
	// A restored file continues with the epoch after its source, so two restores of one save count the same. The
	// first session of an epoch therefore writes a mark of its own. It lies outside every scope and grammar.
	struct FKnown
	{
		FGuid Id;
		TArray<TFunction<void(FGuid)>> Waiting;
	};
	static TMap<FESQLSession*,FKnown> Sessions;

	/** Replies once, with nothing if the file did not answer. The next question tries again. */
	static void Find(TSharedRef<FESQLSession> Db, TFunction<void(FGuid)> Reply)
	{
		check(IsInGameThread());
		auto* Key = &Db.Get();
		if (auto* Known = Sessions.Find(Key))
		{
			if (Known->Id.IsValid()) return Reply(Known->Id);
			Known->Waiting.Add(MoveTemp(Reply));
			return;
		}
		Sessions.Add(Key).Waiting.Add(MoveTemp(Reply));
		Db->OnClosed().AddLambda([Key]() { Sessions.Remove(Key); });
		FESQLCommand Mark;
		Mark.DebugName = TEXT("gameplay_timeline");
		auto& S = Mark.Statements.AddDefaulted_GetRef();
		S.Sql = TEXT("INSERT INTO rule_receipt(scope,issuer,request,input,outcome) VALUES('~world','~timeline',:epoch,:mark,'{}') ON CONFLICT DO NOTHING");
		S.Parameters.Add(TEXT("epoch"),FESQLValue::Text(LexToString(Db->GetWorldEpoch())));
		S.Parameters.Add(TEXT("mark"),FESQLValue::Text(FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		Db->Write(MoveTemp(Mark),[Key,Weak=Db.ToWeakPtr()](FESQLResult)
		{
			const auto Open = Weak.Pin();
			if (!Open || !Open->IsOpen()) return;
			FESQLStatement Q;
			Q.Sql = TEXT("SELECT input FROM rule_receipt WHERE scope='~world' AND issuer='~timeline' AND request=:epoch");
			Q.Parameters.Add(TEXT("epoch"),FESQLValue::Text(LexToString(Open->GetWorldEpoch())));
			Open->Read(MoveTemp(Q),[Key](FESQLResult Result)
			{
				auto* Known = Sessions.Find(Key);
				if (!Known) return;
				const auto Waiting = MoveTemp(Known->Waiting);
				Known->Waiting.Reset();
				FGuid Id;
				if (Result.IsSuccess() && Result.Rows.Num() == 1 && FGuid::Parse(Result.Rows[0][0].TextValue,Id)) Known->Id = Id;
				else
				{
					Id.Invalidate();
					Sessions.Remove(Key);
				}
				for (const auto& Next : Waiting) Next(Id);
			});
		});
	}

}

namespace ESG
{
	const FProvider* FindProvider(const FString& Action);
}
namespace ESG::Views
{
	// Reliable calls that a connection cannot take in time end it. So few parts are on their way at any time, and the
	// next ones follow when the client has them. A client that opens windows faster than any player slows itself down.
	static constexpr int32 MaxOpen = 32, MaxFlight = 16, PartBytes = 8192;
	static constexpr int32 MaxContent = 256 * 1024, MaxBatch = 2 * MaxContent, MaxPass = 32 * MaxContent;
	static constexpr double MaxOpenings = 64, OpeningsPerSecond = 32;

	/** One number for one content, exact in JSON and never zero. */
	static int64 Mark(const FString& Text)
	{
		return FMath::Max<int64>(1,int64(CityHash64(reinterpret_cast<const char*>(*Text),Text.Len() * sizeof(TCHAR)) & ((uint64(1) << 53) - 1)));
	}

	// One pass of updates travels as text, compressed when that helps. The first four bytes hold the full size, or zero.
	static TArray<uint8> Pack(const FJsonObject& Pass)
	{
		const FString Text = Json(Pass);
		const FTCHARToUTF8 Plain(*Text);
		int32 Full = Plain.Length(), Size = FCompression::CompressMemoryBound(NAME_Zlib,Full);
		TArray<uint8> Out;
		Out.SetNumUninitialized(sizeof(int32) + FMath::Max(Size,Full));
		if (Full < 256 || !FCompression::CompressMemory(NAME_Zlib,Out.GetData() + sizeof(int32),Size,Plain.Get(),Full) || Size >= Full)
		{
			FMemory::Memcpy(Out.GetData() + sizeof(int32),Plain.Get(),Full);
			Size = Full;
			Full = 0;
		}
		FMemory::Memcpy(Out.GetData(),&Full,sizeof(int32));
		Out.SetNum(sizeof(int32) + Size);
		return Out;
	}

	static TSharedPtr<FJsonObject> Unpack(const TArray<uint8>& Bytes)
	{
		int32 Full = 0;
		if (Bytes.Num() <= int32(sizeof(int32))) return {};
		FMemory::Memcpy(&Full,Bytes.GetData(),sizeof(int32));
		const uint8* Body = Bytes.GetData() + sizeof(int32);
		int32 Size = Bytes.Num() - sizeof(int32);
		TArray<uint8> Plain;
		if (Full)
		{
			if (Full < 0 || Full > MaxPass) return {};
			Plain.SetNumUninitialized(Full);
			if (!FCompression::UncompressMemory(NAME_Zlib,Plain.GetData(),Full,Body,Size)) return {};
			Body = Plain.GetData();
			Size = Full;
		}
		const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Body),Size);
		TSharedPtr<FJsonObject> Out;
		return Decode(FString(Text.Length(),Text.Get()),Out) ? Out : nullptr;
	}
}

static FString GameplayGuestKey(int64 Epoch, FGuid RequestId)
{
	return TEXT("guest_") + LexToString(Epoch) + TEXT("_") + RequestId.ToString(EGuidFormats::Digits);
}

void ESG::PruneGuestReceipt(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer,
	FGuid RequestId, TFunction<void(FESQLResult)> Reply, int64 Epoch)
{
	check(IsInGameThread());
	if (!Session->IsManagedAuthority() || !Id(Scope) || !Id(Issuer) || !RequestId.IsValid() || Epoch < 0 || Epoch > Session->GetWorldEpoch())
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
	S.Parameters.Add(TEXT("request"),FESQLValue::Text(GameplayGuestKey(Epoch ? Epoch : Session->GetWorldEpoch(),RequestId)));
	S.ExpectedChanges=1;
	S.RefusalReason=TEXT("missing_guest_receipt");
	Session->Write(MoveTemp(Work),MoveTemp(Reply));
}

bool FESGIntent::IsValid() const
{
	return (WorldId.IsValid() ? Epoch > 0 : Epoch == 0) && RequestId.IsValid() && ESG::Id(Verb) && ESG::Id(Target) && Version > 0 && Selection >= 0 &&
		Selection <= 65535 && OfferedRevision >= 0 && OfferedRevision <= 9007199254740991LL && View.Len() <= 1024;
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
	UnwatchViews();
	Shown.Reset();
	Outgoing.Reset();
	OutgoingAt = PartsSent = PartsSeen = 0;
	Cramped.Reset();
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
	const FGuid Binding = Current;
	if (!Binding.IsValid())
	{
		ClientBound(Binding,BoundWorld,BoundEpoch,FGuid());
		return false;
	}
	// A client hears of its binding together with the mark of this restore, so it can pin a decision from then on. The first one
	// after a world has opened waits for an answer of the file. The player of the host uses this very object and may decide
	// on something in this frame, so nothing waits here.
	const auto bTold = MakeShared<bool>(false);
	auto Tell = [Weak=TWeakObjectPtr<UESGIntentComponent>(this),Binding,bTold](FGuid Timeline)
	{
		auto* Self = Weak.Get();
		if (!Self || Self->Current != Binding) return;
		if (*bTold) { Self->BoundTimeline = Timeline; return; }
		*bTold = true;
		Self->ClientBound(Binding,Self->BoundWorld,Self->BoundEpoch,Timeline);
	};
	ESG::Timelines::Find(Db.ToSharedRef(),Tell);
	if (!*bTold && CastChecked<APlayerController>(GetOwner())->IsLocalController()) Tell({});
	return Binding == Current;
}

void UESGIntentComponent::ClientBound_Implementation(FGuid Binding, FGuid WorldId, int64 Epoch, FGuid Timeline)
{
	// On a listen server this is the same object, and its player may have decided on something already.
	if (Current != Binding) ClearLane();
	Current = Binding;
	BoundWorld = WorldId;
	BoundEpoch = Epoch;
	BoundTimeline = Timeline;
	// Nothing of the earlier player, scope or world stays on the screen. The open views ask again.
	const auto Earlier = MoveTemp(Seen);
	Seen.Reset();
	ViewParts.Reset();
	PartsReceived = 0;
	if (Current.IsValid())
		for (const FString& Key : TArray<FString>(Wanted)) AskForView(Key);
	// Controller RPCs can arrive before this subobject update under Iris.
	// Notify listeners from the component only after local invalidation.
	OnNativeBinding.Broadcast(Binding.IsValid());
	if (IsValid(this) && Binding == Current) OnGameplayBinding.Broadcast(Binding.IsValid());
	for (const auto& Pair : Earlier)
		if (Pair.Value.View.Known && IsValid(this) && Binding == Current) Publish(Pair.Value.Key,{});
}

void UESGIntentComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	UnwatchViews();
	Super::EndPlay(Reason);
}

void UESGIntentComponent::Publish(const FString& Key, const FESGView& View)
{
	OnNativeView.Broadcast(Key,View);
	if (IsValid(this)) OnGameplayView.Broadcast(Key,View);
}

bool UESGIntentComponent::OpenGameplayView(const FString& Question)
{
	const FString Key = ESG::QuestionKey(Question);
	if (Key.IsEmpty()) return false;
	if (Wanted.Contains(Key)) return true;
	if (Wanted.Num() >= ESG::Views::MaxOpen) return false;
	Wanted.Add(Key);
	if (Current.IsValid()) AskForView(Key);
	return true;
}

void UESGIntentComponent::AskForView(const FString& Key)
{
	const int32 Id = ++NextViewId;
	Seen.Add(Id).Key = Key;
	ServerView(Current,Id,Key);
}

void UESGIntentComponent::CloseGameplayView(const FString& Question)
{
	const FString Key = ESG::QuestionKey(Question);
	if (Wanted.Remove(Key) == 0) return;
	for (auto It = Seen.CreateIterator(); It; ++It)
		if (It.Key() > 0 && It.Value().Key == Key)
		{
			const int32 Id = It.Key();
			It.RemoveCurrent();
			ServerView(Current,Id,{});
			break;
		}
}

bool UESGIntentComponent::ReadGameplayView(const FString& Question, FESGView& View) const
{
	View = {};
	const FString Key = ESG::QuestionKey(Question);
	bool bOpen = false;
	// The client and the host may both have opened it. What is known counts.
	for (const auto& Pair : Seen)
		if (Pair.Value.Key == Key && (!bOpen || Pair.Value.View.Known)) { View = Pair.Value.View; bOpen = true; }
	return bOpen;
}

bool UESGIntentComponent::AllowGameplayView_Implementation(const FString&, const FString&, const FString& Question) const { return ESG::IsView(Question); }
bool UESGIntentComponent::GameplayNeedsOffer_Implementation(const FESGIntent&) const { return true; }

bool UESGIntentComponent::HostShows(const FString& Key) const
{
	return Shown.ContainsByPredicate([&](const FShown& V) { return V.Id < 0 && V.Key == Key; });
}

/** Decide whether the client may see an open view. A question that is not allowed stays open without content, and the
 * client learns nothing about the reason. */
void UESGIntentComponent::Permit(FShown& View)
{
	const bool bAllowed = !View.Key.IsEmpty() && (View.Id < 0 || HostShows(View.Key) || AllowGameplayView(Issuer,StateScope,View.Key));
	if (bAllowed == View.Question.IsValid()) return;
	View.Question = bAllowed ? TSharedPtr<FJsonObject>(ESG::Parse(View.Key)) : nullptr;
	View.bLive = false;
	View.LookedAt = -1;
	bViewsDue = true;
}

void UESGIntentComponent::RecheckGameplayViews()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Current.IsValid()) return;
	const FGuid Binding = Current;
	TArray<int32> Ids;
	for (const auto& View : Shown) if (View.Id > 0) Ids.Add(View.Id);
	for (const int32 Id : Ids)
	{
		// The project may close or show views while it is asked.
		FShown Copy;
		if (const auto* Known = Shown.FindByPredicate([Id](const FShown& V) { return V.Id == Id; })) Copy = *Known;
		else continue;
		Permit(Copy);
		if (!IsValid(this) || Binding != Current) return;
		if (auto* Known = Shown.FindByPredicate([Id](const FShown& V) { return V.Id == Id; })) *Known = MoveTemp(Copy);
	}
}

void UESGIntentComponent::ServerView_Implementation(FGuid Binding, int32 Id, const FString& Question)
{
	if (!Binding.IsValid() || Binding != Current || Id <= 0) return;
	if (Question.IsEmpty())
	{
		Shown.RemoveAll([Id](const FShown& V) { return V.Id == Id; });
		return;
	}
	int32 Open = 0;
	for (const auto& V : Shown)
	{
		if (V.Id == Id) return;
		Open += V.Id > 0;
	}
	if (Open >= ESG::Views::MaxOpen) return;
	const double Clock = FPlatformTime::Seconds();
	Openings = FMath::Min(ESG::Views::MaxOpenings,Openings + (Clock - OpeningsAt) * ESG::Views::OpeningsPerSecond);
	OpeningsAt = Clock;
	if (Openings >= 1) --Openings;
	else NextLook = FMath::Max(NextLook,Clock + .25);
	FShown View;
	View.Id = Id;
	View.Key = ESG::QuestionKey(Question);
	Permit(View);
	if (!IsValid(this) || Binding != Current) return;
	Shown.Add(MoveTemp(View));
	WatchViews();
}

bool UESGIntentComponent::ShowGameplayView(const FString& Question)
{
	const FString Key = ESG::QuestionKey(Question);
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Current.IsValid() || Key.IsEmpty() || !ESG::FindProvider(ESG::Str(*ESG::Parse(Key),TEXT("ask")))) return false;
	if (HostShows(Key)) return true;
	int32 Own = 0;
	for (const auto& V : Shown) Own += V.Id < 0;
	if (Own >= ESG::Views::MaxOpen) return false;
	FShown View;
	View.Id = --NextShownId;
	View.Key = Key;
	Permit(View);
	Shown.Add(MoveTemp(View));
	WatchViews();
	RecheckGameplayViews();
	return true;
}

void UESGIntentComponent::HideGameplayView(const FString& Question)
{
	const FString Key = ESG::QuestionKey(Question);
	const int32 Index = Shown.IndexOfByPredicate([&](const FShown& V) { return V.Id < 0 && V.Key == Key; });
	if (Index == INDEX_NONE) return;
	auto Update = MakeShared<FJsonObject>();
	Update->SetNumberField(TEXT("id"),Shown[Index].Id);
	Update->SetBoolField(TEXT("closed"),true);
	ViewUpdates.Add(MakeShared<FJsonValueObject>(Update));
	Shown.RemoveAt(Index);
	SendViews();
	RecheckGameplayViews();
}

void UESGIntentComponent::WatchViews()
{
	bViewsDue = true;
	const auto Db = BoundSession.Pin();
	if (!Db || ViewPulse.IsValid()) return;
	ViewWatch = Db->WatchRow(TEXT("rule_scope"),FESQLKey({FESQLValue::Text(StateScope)}),
		[Weak=TWeakObjectPtr<UESGIntentComponent>(this)](int64, TConstArrayView<FESQLDelta>) { if (auto* Self = Weak.Get()) Self->bViewsDue = true; });
	// Without a tracked scope table look once a second.
	bLiveLook = ViewWatch == 0;
	ViewPulse = Db->OnUpdated().AddUObject(this,&UESGIntentComponent::PumpViews);
}

void UESGIntentComponent::UnwatchViews()
{
	if (const auto Db = BoundSession.Pin(); Db && Db->IsOpen())
	{
		if (ViewWatch) Db->Unwatch(ViewWatch);
		if (ViewPulse.IsValid()) Db->OnUpdated().Remove(ViewPulse);
	}
	ViewWatch = 0;
	ViewPulse.Reset();
	ViewRows.Reset();
	ViewUpdates.Reset();
	ViewChars = 0;
	NextLook = NextLiveLook = 0;
	bViewsDue = bViewsReading = bLiveLook = false;
}

void UESGIntentComponent::PumpViews()
{
	const auto Db = BoundSession.Pin();
	if (!Db || !Db->IsOpen() || !Current.IsValid()) return;
	const FGuid Binding = Current;
	FlushViews();
	if (!IsValid(this) || Binding != Current) return;
	if (Shown.IsEmpty())
	{
		if (Outgoing.IsEmpty()) UnwatchViews();
		return;
	}
	const double Clock = FPlatformTime::Seconds();
	if (!ViewRows)
	{
		const bool bLive = Clock >= NextLiveLook && (bLiveLook || Shown.ContainsByPredicate([](const FShown& V) { return V.bLive; }));
		// A slow connection gets fewer, larger steps instead of a growing queue.
		if (bViewsReading || Clock < NextLook || Outgoing.Num() || !(bViewsDue || bLive)) return;
		bViewsReading = true;
		bViewsDue = false;
		if (bLive) NextLiveLook = Clock + 1;
		ESG::Storage::Fetch(Db.ToSharedRef(),StateScope,[Weak=TWeakObjectPtr<UESGIntentComponent>(this),Binding](ESG::Storage::FScopePtr Rows, EESQLStatus)
		{
			auto* Self = Weak.Get();
			if (!Self || Self->Current != Binding || !Self->bViewsReading) return;
			Self->bViewsReading = false;
			Self->ViewRows = Rows;
			++Self->LookPass;
			if (Rows) return;
			Self->bViewsDue = true;
			Self->NextLook = FPlatformTime::Seconds() + .5;
		});
		return;
	}
	// A millisecond per frame is enough. The rest of the pass follows with the next update on the same rows. Views may
	// come and go meanwhile, so each one remembers the pass that looked at it.
	auto Next = [this]() { return Shown.FindByPredicate([this](const FShown& V) { return V.Look != LookPass; }); };
	while (auto* View = Next())
	{
		View->Look = LookPass;
		LookAt(*View);
		if (ViewChars > ESG::Views::MaxBatch) SendViews();
		if (!IsValid(this) || Binding != Current || !ViewRows) return;
		if (FPlatformTime::Seconds() - Clock > .001) break;
	}
	if (Next()) return;
	ViewRows.Reset();
	NextLook = FMath::Max(NextLook,Clock + FMath::Max(ViewInterval,.02f));
	SendViews();
}

void UESGIntentComponent::LookAt(FShown& View)
{
	const auto Db = BoundSession.Pin();
	if (View.bAnswered && !View.bLive && ViewRows->Revision == View.LookedAt) return;
	View.LookedAt = ViewRows->Revision;
	const int64 Now = FMath::Max(ViewRows->Clock,Db->GetWorldTimeUs() / 1000);
	View.bLive = false;
	auto Content = View.Question ? ESG::Look(*ViewRows->Root,StateScope,Issuer,*View.Question,Now,Db,&View.bLive) : nullptr;
	FString Text = Content ? ESG::Json(*Content) : FString();
	if (Text.Len() > ESG::Views::MaxContent)
	{
		UE_LOG(LogExtendedSQLGameplay,Warning,TEXT("The gameplay view %s holds %d characters, more than a client receives. Ask for a smaller part."),*View.Key,Text.Len());
		Content.Reset();
		Text.Reset();
	}
	if (View.bAnswered && Content.IsValid() == View.Content.IsValid() && Text.Equals(View.Text,ESearchCase::CaseSensitive)) return;
	auto Update = MakeShared<FJsonObject>();
	Update->SetNumberField(TEXT("id"),View.Id);
	if (View.Id < 0 && !View.bAnswered) Update->SetStringField(TEXT("ask"),View.Key);
	if (Content)
	{
		Update->SetNumberField(TEXT("version"),++View.Version);
		Update->SetNumberField(TEXT("offer"),ESG::Views::Mark(Text));
		const auto Changes = View.Content ? ESG::ViewChanges(*View.Content,*Content) : MakeShared<FJsonObject>();
		if (View.Content && ESG::Json(*Changes).Len() < Text.Len()) Update->SetObjectField(TEXT("changes"),Changes);
		else Update->SetObjectField(TEXT("content"),Content);
	}
	ViewChars += 64 + Text.Len();
	View.Content = Content;
	View.Text = MoveTemp(Text);
	View.bAnswered = true;
	ViewUpdates.Add(MakeShared<FJsonValueObject>(Update));
}

void UESGIntentComponent::SendViews()
{
	const auto Db = BoundSession.Pin();
	ViewChars = 0;
	if (ViewUpdates.IsEmpty() || !Db) return;
	FJsonObject Pass;
	Pass.SetNumberField(TEXT("time"),Db->GetWorldTimeUs());
	Pass.SetArrayField(TEXT("views"),MoveTemp(ViewUpdates));
	ViewUpdates.Reset();
	Outgoing.Add(ESG::Views::Pack(Pass));
	FlushViews();
}

void UESGIntentComponent::FlushViews()
{
	const FGuid Binding = Current;
	while (Outgoing.Num() && PartsSent - PartsSeen < ESG::Views::MaxFlight)
	{
		const auto& Bytes = Outgoing[0];
		const int32 At = OutgoingAt, Total = Bytes.Num(), Size = FMath::Min(ESG::Views::PartBytes,Total - At);
		const TArray<uint8> Part(Bytes.GetData() + At,Size);
		// On a listening host the client half runs inside this call and may change everything here.
		if (At + Size >= Total) { Outgoing.RemoveAt(0); OutgoingAt = 0; }
		else OutgoingAt = At + Size;
		++PartsSent;
		ClientViewPart(Binding,Total,At,Part);
		if (!IsValid(this) || Binding != Current) return;
	}
}

void UESGIntentComponent::ServerViewSeen_Implementation(FGuid Binding, int32 Parts)
{
	if (Binding == Current && Parts > PartsSeen && Parts <= PartsSent) PartsSeen = Parts;
}

void UESGIntentComponent::ClientViewPart_Implementation(FGuid Binding, int32 Total, int32 At, const TArray<uint8>& Part)
{
	if (!Binding.IsValid() || Binding != Current) return;
	++PartsReceived;
	// Reliable calls of one component arrive in order. A first part always starts anew.
	if (At == 0) ViewParts.Reset();
	const bool bFits = Total > 0 && Total <= ESG::Views::MaxPass && At == ViewParts.Num() && Part.Num() <= Total - At;
	if (bFits) ViewParts.Append(Part);
	const bool bWhole = bFits && ViewParts.Num() == Total;
	TSharedPtr<FJsonObject> Pass;
	if (bWhole)
	{
		Pass = ESG::Views::Unpack(ViewParts);
		ViewParts.Reset();
	}
	if (bWhole && Pass) ApplyViews(*Pass);
	else if (bWhole || !bFits)
	{
		// Later changes would build on content that never arrived. Start the own views again.
		UE_LOG(LogExtendedSQLGameplay,Warning,TEXT("An update of the gameplay views was lost. The open views are asked for again."));
		ViewParts.Reset();
		TArray<int32> Ids;
		for (const auto& Pair : Seen) if (Pair.Key > 0) Ids.Add(Pair.Key);
		for (const int32 Id : Ids)
		{
			const FString Key = Seen.FindAndRemoveChecked(Id).Key;
			ServerView(Current,Id,{});
			AskForView(Key);
		}
	}
	// Confirm what has been applied, and long updates on their way.
	if (IsValid(this) && Binding == Current && (bWhole || !bFits || PartsReceived % 4 == 0)) ServerViewSeen(Current,PartsReceived);
}

void UESGIntentComponent::ApplyViews(const FJsonObject& Pass)
{
	const FGuid Binding = Current;
	TArray<TPair<FString,FESGView>> Changed;
	for (const auto& Entry : ESG::Arr(Pass,TEXT("views")))
	{
		const auto& Update = *Entry->AsObject();
		const int32 Id = int32(ESG::Int(Update,TEXT("id")));
		auto* Slot = Seen.Find(Id);
		if (ESG::Bool(Update,TEXT("closed")))
		{
			if (Slot) Changed.Emplace(Slot->Key,FESGView());
			Seen.Remove(Id);
			continue;
		}
		if (!Slot)
		{
			// A positive one was closed here while the answer was on its way.
			if (Id > 0) continue;
			Slot = &Seen.Add(Id);
			Slot->Key = ESG::Str(Update,TEXT("ask"));
		}
		FESGView View;
		View.WorldTimeUs = ESG::Int(Pass,TEXT("time"));
		View.Known = Update.HasField(TEXT("version"));
		View.Version = ESG::Int(Update,TEXT("version"),Slot->View.Version);
		View.Offer = ESG::Int(Update,TEXT("offer"));
		if (const auto* Changes = ESG::Obj(Update,TEXT("changes")); Changes && Slot->View.Data.Object)
		{
			auto Next = MakeShared<FJsonObject>(*Slot->View.Data.Object);
			ESG::ApplyViewChanges(*Next,*Changes);
			View.Data.Object = Next;
		}
		else if (View.Known) View.Data.Object = Update.GetObjectField(TEXT("content"));
		Slot->View = View;
		Changed.Emplace(Slot->Key,View);
	}
	for (const auto& Pair : Changed)
	{
		if (!IsValid(this) || Binding != Current) return;
		Publish(Pair.Key,Pair.Value);
	}
}

void UESGIntentComponent::ClearLane()
{
	if (Backoff.IsValid() && GetWorld()) GetWorld()->GetTimerManager().ClearTimer(Backoff);
	BoundWorld.Invalidate();
	BoundTimeline.Invalidate();
	BoundEpoch = 0;
	Pending.Reset();
	Lane.Reset();
	BusyCount = 0;
	bBlocked = false;
}

bool UESGIntentComponent::PinGameplayIntent(FESGIntent& Intent) const
{
	// Without the mark of this restore the ticket would be carried out in another one instead of being looked up.
	return (Intent.WorldId.IsValid() || BoundTimeline.IsValid()) && Address(Intent);
}

bool UESGIntentComponent::Address(FESGIntent& Intent) const
{
	if (!Current.IsValid() || !Intent.IsValid()) return false;
	if (!Intent.WorldId.IsValid())
	{
		Intent.WorldId = BoundWorld;
		Intent.Epoch = BoundEpoch;
		Intent.Timeline = BoundTimeline;
		// What the open view shows now, unless the player decided on something else.
		if (FESGView Now; !Intent.View.IsEmpty() && !Intent.OfferedRevision && ReadGameplayView(Intent.View,Now)) Intent.OfferedRevision = Now.Offer;
	}
	return Intent.WorldId == BoundWorld && Intent.Epoch <= BoundEpoch;
}

bool UESGIntentComponent::QueueGameplayIntent(const FESGIntent& Intent)
{
	if (bBlocked || Lane.Num() >= ESG::GuestRequests::FWindow::MaxPending || Pending.Contains(Intent.RequestId) ||
		Lane.ContainsByPredicate([&](const auto& Entry){ return Entry.RequestId == Intent.RequestId; })) return false;
	FESGIntent Pinned = Intent;
	if (!Address(Pinned)) return false;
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
	return Address(Pinned) && Dispatch(Pinned);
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

FString UESGIntentComponent::GameplayPublicValues_Implementation(const FESGIntent& Intent, bool Accepted, const FString& PrivateReason, const FString& PrivateOutput) const
{
	const FPublicValues Policy = NativePublicValues;
	if (!Policy.IsBound()) return {};
	FESGReceipt Private;
	Private.Accepted = Accepted;
	Private.Reason = PrivateReason;
	Private.Output = PrivateOutput;
	return Policy.Execute(Intent, Private);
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
	if (Intent.WorldId != BoundWorld || Intent.Epoch < 1 || Intent.Epoch > Db->GetWorldEpoch())
	{
		--Window->Pending;
		FESGReceipt Unknown;
		Unknown.Reason = TEXT("outcome_unknown");
		ClientAnswer(Binding, Intent.RequestId, Unknown);
		return;
	}
	if (!Intent.Timeline.IsValid()) return DecideIntent(Binding,Intent,Window.ToSharedRef(),{});
	// Right after a restore the host looks up first which timeline it plays. The decision waits for that answer.
	ESG::Timelines::Find(Db.ToSharedRef(),[Weak=TWeakObjectPtr<UESGIntentComponent>(this),Binding,Intent,Window=Window.ToSharedRef()](FGuid Timeline)
	{
		auto* Self = Weak.Get();
		if (Self && Self->Current == Binding && Timeline.IsValid()) return Self->DecideIntent(Binding,Intent,Window,Timeline);
		--Window->Pending;
		if (!Self || Self->Current != Binding) return;
		FESGReceipt Later;
		Later.Reason = TEXT("unavailable");
		Self->ClientAnswer(Binding,Intent.RequestId,Later);
	});
}

void UESGIntentComponent::DecideIntent(FGuid Binding, const FESGIntent& Intent, TSharedRef<ESG::GuestRequests::FWindow> Window, FGuid Timeline)
{
	const auto Db = BoundSession.Pin();
	if (!Db || !Db->IsOpen()) { --Window->Pending; return; }
	FESGRequest R;
#if !UE_BUILD_SHIPPING
	R.TraceContext = this;
#endif
	R.Scope = StateScope;
	R.Issuer = Issuer;
	R.Request = GameplayGuestKey(Intent.Epoch,Intent.RequestId);
	R.bReceiptOnly = Intent.Epoch != Db->GetWorldEpoch() || Intent.Timeline != Timeline;
	// A decision follows from the content of one view, or without a view from the whole scope as it was. The player
	// must still be allowed to see that view, but the window need not be open any more.
	const bool bNeedsOffer = GameplayNeedsOffer(Intent);
	const bool bByView = !Intent.View.IsEmpty();
	const FString OfferKey = bByView ? ESG::QuestionKey(Intent.View) : FString();
	const bool bOffered = !OfferKey.IsEmpty() && (HostShows(OfferKey) || AllowGameplayView(Issuer,StateScope,OfferKey));
	if (!IsValid(this) || Binding != Current) { --Window->Pending; return; }
	R.ExpectedRevision = bNeedsOffer && !bByView ? Intent.OfferedRevision : -1;
	R.Now = Db->GetWorldTimeUs() / 1000;
	FJsonObject Input;
	Input.SetStringField(TEXT("verb"),Intent.Verb);
	Input.SetStringField(TEXT("target"),Intent.Target);
	Input.SetStringField(TEXT("world"),Db->GetWorldId());
	Input.SetNumberField(TEXT("selection"),Intent.Selection);
	Input.SetNumberField(TEXT("version"),Intent.Version);
	if (bByView)
	{
		Input.SetStringField(TEXT("view"),OfferKey);
		Input.SetNumberField(TEXT("offer"),Intent.OfferedRevision);
	}
	R.Input = ESG::Json(Input);
	const TWeakObjectPtr<UESGIntentComponent> Weak(this);
	R.Resolve = [Weak, Binding, Intent, OfferKey, Now=R.Now, bCheck=bByView && bNeedsOffer, bOffered](const FJsonObject&,const FJsonObject& Root)
	{
		auto Refuse = [](const TCHAR* Reason) { return TSharedPtr<FJsonObject>(ESG::Parse(FString::Printf(TEXT(R"({"do":"rule_refuse","reason":"%s"})"),Reason))); };
		auto* Channel = Weak.Get();
		// The player was bound anew or has left meanwhile, so nobody decides. Nothing is stored, and the ticket stays good.
		if (!Channel || Channel->Current != Binding) return Refuse(TEXT("not_decided"));
		if (bCheck)
		{
			// Look again through the eyes of the player, inside the transaction. An unrelated change leaves the offer alone.
			const auto Content = bOffered ? ESG::Look(Root,Channel->StateScope,Channel->Issuer,*ESG::Parse(OfferKey),Now,Channel->BoundSession) : nullptr;
			if (!Content || ESG::Views::Mark(ESG::Json(*Content)) != Intent.OfferedRevision) return Refuse(TEXT("stale_offer"));
		}
		TSharedPtr<FJsonObject> Plan;
		const FString Body = Channel->BuildGameplayPlan(Channel->Issuer,Channel->StateScope,Intent);
		if (!Weak.IsValid() || Channel->Current != Binding) return Refuse(TEXT("not_decided"));
		return Body.Len() <= 131072 && ESG::Decode(Body, Plan) ? Plan : nullptr;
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
		// In these cases nothing was written and nothing is wrong with the request. The lane tries it again.
		static const TSet<FString> Passing = {TEXT("read_timeout"),TEXT("read_failed"),TEXT("write_failed"),TEXT("alarm_first"),TEXT("clock_unavailable"),TEXT("closed"),
			TEXT("world_not_ready"),TEXT("reader_behind"),TEXT("scope_too_large"),TEXT("not_decided")};
		// Here nothing was written either, but no repetition can change that. The answer is final, or one such decision
		// would hold up all later ones of the lane.
		static const TSet<FString> Hopeless = {TEXT("plan_too_large"),TEXT("receipt_too_large"),TEXT("request_conflict"),TEXT("invalid_request")};
		// A full scope may be cleaned soon. A decision that is too large for any scope looks the same, so there is an end.
		const bool bNoRoom = !Answer.bTerminal && Answer.Reason == TEXT("scope_too_large");
		const bool bGivenUp = !Answer.bTerminal && (Hopeless.Contains(Answer.Reason) || (bNoRoom && ++Channel->Cramped.FindOrAdd(Intent.RequestId) >= MaxCramped));
		if (!bNoRoom || bGivenUp) Channel->Cramped.Remove(Intent.RequestId);
		Public.Terminal |= bGivenUp;
		if (!Answer.bTerminal && (Answer.Reason == TEXT("outcome_unknown") || Answer.Reason == TEXT("busy")))
			Public.Reason = Answer.Reason;
		else if (!Answer.bTerminal && !bGivenUp && Passing.Contains(Answer.Reason)) Public.Reason = TEXT("unavailable");
		else if (!Answer.bAccepted && Answer.Reason == TEXT("private")) Public.Reason = TEXT("refused");
		else if (!Answer.bAccepted && Answer.Reason == TEXT("stale_offer")) Public.Reason = Answer.Reason;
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
		if (Weak.IsValid() && Channel->Current == Binding && Answer.bTerminal)
		{
			// Only an object of moderate size leaves the host. Anything else is a mistake of the policy.
			const FString Values = Channel->GameplayPublicValues(Intent, Answer.bAccepted, Answer.Reason, Answer.Output);
			TSharedPtr<FJsonObject> Known;
			if (!Values.IsEmpty() && Values.Len() <= 4096 && ESG::Decode(Values, Known)) Public.Output = ESG::Json(*Known);
			else if (!Values.IsEmpty()) UE_LOG(LogExtendedSQLGameplay,Warning,TEXT("The public values of %s are no JSON object of up to 4096 characters."),*Intent.Verb);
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
		else if ((Result.Reason == TEXT("busy") || Result.Reason == TEXT("unavailable")) && GetWorld())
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
	{
		// A refused start after a quiet second leaves an empty list behind. The next sweep must cope with it.
		auto Crowd = Start(*Host.Db, TEXT("eve"), 10.75);
		Crowd->Pending = FWindow::MaxPending;
		TestFalse(TEXT("Old starts are over, the work is not"), Start(*Host.Db, TEXT("eve"), 10.75 + 1.5).IsValid());
		TestTrue(TEXT("No start is left"), Crowd->Starts.IsEmpty());
		Crowd->Pending = 0;
		Sessions.FindChecked(Host.Db.Get()).NextSweep = 0;
	}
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
