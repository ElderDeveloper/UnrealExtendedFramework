// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESGStorage.h"
#include "ESQLSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace ESG
{
	// Commits of one feature at one moment of the world before the alarm calls it endless.
	static constexpr int32 MaxRounds = 2048;

	static TMap<FString,FESGAlarmSource>& AlarmSources()
	{
		static TMap<FString,FESGAlarmSource> Sources;
		return Sources;
	}

	bool RegisterAlarm(const FString& Feature, const FESGAlarmSource& Source)
	{
		check(IsInGameThread());
		if (!Id(Feature) || !Source.Next || !Source.Plan || Source.Limit < 1 || AlarmSources().Contains(Feature)) return false;
		AlarmSources().Add(Feature,Source);
		return true;
	}

	void UnregisterAlarm(const FString& Feature)
	{
		check(IsInGameThread());
		AlarmSources().Remove(Feature);
	}

	/** For a test that plays without an alarm: the feature that would be next at this time, and its plan. Those that wait for
	 * others come last. */
	FString NextAlarm(const FJsonObject& Root, int64 Now, const TSet<FString>& Waiting, FString& Plan)
	{
		TArray<FString> Features;
		AlarmSources().GenerateKeyArray(Features);
		Features.Sort();
		FString Next;
		int64 First = MAX_int64;
		for (const FString& Feature : Features)
			if (const int64 Due = AlarmSources()[Feature].Next(Root,Now); Due >= 0 && Due <= Now && !Waiting.Contains(Feature) && Due < First) { Next = Feature; First = Due; }
		if (!Next.IsEmpty()) Plan = AlarmSources()[Next].Plan(AlarmSources()[Next].Limit);
		return Next;
	}
}

// A smaller part may fit.
static bool IsTooMuch(const FString& Reason)
{
	return Reason == TEXT("action_budget") || Reason == TEXT("event_budget") || Reason == TEXT("plan_too_large") || Reason == TEXT("scope_too_large");
}
// Nothing is wrong with the work. It passes when the moment has.
static bool IsPassing(const FString& Reason)
{
	return Reason == TEXT("busy") || Reason == TEXT("read_timeout") || Reason == TEXT("reader_behind") || Reason == TEXT("stale_clock") || ESG::IsNotNow(Reason,true);
}

// Watching a scope again while its database stays open is no new session.
static FString SessionOf(FESQLSession& Db)
{
	static TMap<FESQLSession*,FString> Open;
	if (const auto* Known = Open.Find(&Db)) return *Known;
	Db.OnClosed().AddLambda([Key=&Db]() { Open.Remove(Key); });
	return Open.Add(&Db,TEXT("s") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower());
}

TSharedPtr<FESGAlarm> FESGAlarm::Start(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer, const FString& Catalog)
{
	check(IsInGameThread());
	if (!Session->IsOpen() || !ESG::Id(Scope) || !ESG::Id(Issuer) || Catalog.Len() > 128 || !Session->ChangeColumns(TEXT("rule_scope"))) return {};
	auto Alarm = MakeShared<FESGAlarm>();
	Alarm->Database = Session;
	Alarm->Scope = Scope;
	Alarm->Issuer = Issuer;
	Alarm->Catalog = Catalog;
	for (const auto& Pair : ESG::AlarmSources())
	{
		FLine Line;
		Line.Source = Pair.Value;
		Line.Page = Pair.Value.Limit;
		Alarm->Lines.Add(Pair.Key,Line);
	}
	Alarm->Watch = Session->WatchRow(TEXT("rule_scope"),FESQLKey({FESQLValue::Text(Scope)}),
		[Weak=Alarm.ToWeakPtr()](int64, TConstArrayView<FESQLDelta>) { if (auto Self = Weak.Pin()) Self->bDirty = true; });
	if (!Alarm->Watch) return {};
	// What the editor has written comes first. It answers at once when the profile has no catalog.
	ESG::Content::Load(Session,[Weak=Alarm.ToWeakPtr()](const FString& Problem)
	{
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		if (!Problem.IsEmpty())
		{
			// The world opens with the definitions that it has.
			FESGResult Failure;
			Failure.Reason = Problem;
			Self->OnWake.Broadcast(TEXT("content"),Failure);
		}
		Self->bRead = true;
		Self->Name();
	});
	Alarm->Pulse = Session->OnUpdated().AddSP(Alarm,&FESGAlarm::Update);
	Alarm->Update();
	return Alarm;
}

FESGAlarm::~FESGAlarm() { Stop(); }

/** Other definitions have to be adopted, also in the middle of a session. So their names belong to the one of the opening. */
void FESGAlarm::Name()
{
	const auto Session = Database.Pin();
	if (!Session) return;
	const auto Content = ESG::Content::Of(*Session);
	if (Content && !Content->Name.IsEmpty()) Catalog = Catalog.IsEmpty() ? Content->Name : (Catalog + TEXT("+") + Content->Name).Right(128);
	SessionId = SessionOf(*Session) + (Catalog.IsEmpty() ? FString() : FString::Printf(TEXT("_%08x"),GetTypeHash(Catalog)));
}

void FESGAlarm::Stop()
{
	if (const auto Session = Database.Pin(); Session && Session->IsOpen())
	{
		if (Watch) Session->Unwatch(Watch);
		if (Pulse.IsValid()) Session->OnUpdated().Remove(Pulse);
	}
	Watch = 0;
	Pulse.Reset();
	Database.Reset();
}

int64 FESGAlarm::NextDue() const
{
	int64 First = -1;
	for (const auto& Pair : Lines)
		if (Pair.Value.Due >= 0 && (First < 0 || Pair.Value.Due < First)) First = Pair.Value.Due;
	return First;
}

void FESGAlarm::Update()
{
	const auto Session = Database.Pin();
	if (!Session || !Session->IsOpen() || bBusy || !bRead) return;
	const double Clock = FPlatformTime::Seconds();
	if (!bOpened)
	{
		if (Clock < LookAt) return;
		if (bMakeRoom) Clean();
		else Open();
		return;
	}
	// Due work has found the scope full. Nothing else helps it.
	if (bMakeRoom) return Clean();
	// A scope that changes in every frame is always dirty again when a look has ended. Every look is used once anyway:
	// the wake runs on the newest rows.
	if (bDirty && !bFresh)
	{
		if (Clock >= LookAt) Look();
		return;
	}
	bFresh = false;
	// The earliest deadline first, then the name. One page at a time keeps the order between features.
	const int64 Now = Session->GetWorldTimeUs() / 1000;
	const FString* Next = nullptr;
	int64 Due = MAX_int64;
	// Work that waits for others comes after them, however long it has been due.
	for (const bool bWaits : {false,true})
		for (const auto& Pair : Lines)
			if (Pair.Value.bWaits == bWaits && (!bWaits || Due == MAX_int64) && Pair.Value.Due >= 0 && Pair.Value.Due <= Now && Pair.Value.Due < Due && Clock >= Pair.Value.RetryAt)
			{
				Next = &Pair.Key;
				Due = Pair.Value.Due;
				if (bWaits) break;
			}
	const bool bClean = KeepFinishedMs > 0 && Now > KeepFinishedMs && Clock >= CleanAt;
	// Cleaning waits for a quiet moment, but not for ever. Room may be the very thing that due work is waiting for.
	if (bClean && (!Next || Clock >= CleanAt + 10)) Clean();
	else if (Next) Wake(FString(*Next));
}

void FESGAlarm::Clean()
{
	const auto Session = Database.Pin();
	FESGRequest Request;
	Request.Scope = Scope;
	Request.Issuer = Issuer;
	Request.Request = FString::Printf(TEXT("alarm_%s_%lld"),*SessionId,++Serial);
	Request.Now = Session->GetWorldTimeUs() / 1000;
	Request.Input = FString::Printf(TEXT(R"({"do":"rule_prune","before":%lld,"limit":256})"),Request.Now - KeepFinishedMs);
	Request.bTransient = true;
	bBusy = true;
	ESG::Submit(Session.ToSharedRef(),MoveTemp(Request),[Weak=AsWeak()](FESGResult Result)
	{
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		Self->bBusy = false;
		// One page after the other while there is something to remove, then rest.
		const auto Answer = ESG::Parse(Result.Output);
		const bool bMore = Result.bAccepted && ESG::Bool(*Answer,TEXT("more"));
		if (!Self->bOpened)
		{
			if (!Result.bAccepted && IsPassing(Result.Reason)) Self->LookAt = FPlatformTime::Seconds() + .1;
			else if (!bMore) { Self->bMakeRoom = false; Self->bRoomMade = true; }
			return;
		}
		if (Self->bMakeRoom && !bMore)
		{
			Self->bMakeRoom = false;
			// Whoever had to wait for room tries again at once.
			if (ESG::Int(*Answer,TEXT("count")) > 0) for (auto& Pair : Self->Lines) Pair.Value.RetryAt = 0;
		}
		Self->CleanAt = FPlatformTime::Seconds() + (bMore ? .1 : 60);
		if (!Result.bAccepted && !IsPassing(Result.Reason)) Self->OnWake.Broadcast(TEXT("rules"),Result);
		Self->bFreed |= ESG::Int(*Answer,TEXT("count")) > 0;
		// A feature found no room when the world was opened. There is some now, so it gets a second chance.
		if (Result.bAccepted && !bMore && Self->bGaveUp && Self->bFreed && !Self->bAgain)
		{
			Self->bAgain = true;
			Self->SessionId += TEXT("_again");
			Self->OpenPage = 32;
			Self->bOpened = Self->bRoomMade = false;
		}
	});
}

void FESGAlarm::Open()
{
	const auto Session = Database.Pin();
	FJsonObject Plan;
	Plan.SetStringField(TEXT("do"),TEXT("rule_open"));
	Plan.SetStringField(TEXT("session"),SessionId);
	Plan.SetStringField(TEXT("host"),SessionOf(*Session));
	Plan.SetNumberField(TEXT("limit"),OpenPage);
	if (!Catalog.IsEmpty()) Plan.SetStringField(TEXT("catalog"),Catalog);
	if (!GiveUp.IsEmpty()) Plan.SetStringField(TEXT("give_up"),GiveUp);
	FESGRequest Request;
	Request.Scope = Scope;
	Request.Issuer = Issuer;
	Request.Request = FString::Printf(TEXT("alarm_%s_%lld"),*SessionId,++Serial);
	Request.Now = Session->GetWorldTimeUs() / 1000;
	Request.Input = ESG::Json(Plan);
	Request.bTransient = true;
	bBusy = true;
	ESG::Submit(Session.ToSharedRef(),MoveTemp(Request),[Weak=AsWeak()](FESGResult Result)
	{
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		Self->bBusy = false;
		if (Result.bAccepted)
		{
			const bool bMore = ESG::Bool(*ESG::Parse(Result.Output),TEXT("more"));
			Self->LookFailures = 0;
			Self->bGaveUp |= !Self->GiveUp.IsEmpty();
			Self->GiveUp.Reset();
			// The world has begun to open, so it knows now which features may be cleaned already.
			if (!Self->OpenPage && bMore) (Self->KeepFinishedMs > 0 ? Self->bMakeRoom : Self->bRoomMade) = true;
			Self->OpenPage = FMath::Clamp(Self->OpenPage * 2,1,32);
			if (bMore) return;
			Self->bOpened = Self->bDirty = true;
			Self->OnOpened.Broadcast(Result);
			return;
		}
		const FString& Reason = Result.Reason;
		if (Reason == TEXT("stale_clock"))
		{
			// The saved clock is ahead of a session that has just been opened.
			ESG::Storage::Fetch(Self->Database.Pin().ToSharedRef(),Self->Scope,[Weak](ESG::Storage::FScopePtr Rows, EESQLStatus)
			{
				const auto Self = Weak.Pin();
				const auto Session = Self ? Self->Database.Pin() : nullptr;
				if (Rows && Session && Session->IsOpen() && Rows->Clock > Session->GetWorldTimeUs() / 1000) Session->SetWorldTimeUs(Rows->Clock * 1000);
			});
		}
		// Too much for one transaction: take smaller pages. A busy moment says nothing about their size.
		else if (IsTooMuch(Reason) && Self->GiveUp.IsEmpty())
		{
			// A single piece does not fit. Begin without any, remove what is finished if the host allows it, and try again. When
			// that has not helped either, the world opens without this feature.
			if (Self->OpenPage > 1 || (Self->OpenPage && !Self->bRoomMade)) Self->OpenPage /= 2;
			else
			{
				Self->OpenPage = 1;
				Self->bRoomMade = true;
				Self->GiveUp = Reason;
			}
			return;
		}
		Self->LookFailures = FMath::Min(Self->LookFailures + 1,8);
		Self->LookAt = FPlatformTime::Seconds() + .05 * (1 << Self->LookFailures);
		if (Self->LookFailures >= 3) Self->OnWake.Broadcast(TEXT("rules"),Result);
	});
}

void FESGAlarm::Look()
{
	bBusy = true;
	bDirty = false;
	ESG::Storage::Fetch(Database.Pin().ToSharedRef(),Scope,[Weak=AsWeak()](ESG::Storage::FScopePtr Rows, EESQLStatus Status)
	{
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		Self->bBusy = false;
		const auto Session = Self->Database.Pin();
		if (!Rows || !Session || !Session->IsOpen())
		{
			// Keep looking. A scope that cannot be read now may be readable after the load is over.
			Self->LookFailures = FMath::Min(Self->LookFailures + 1,8);
			Self->LookAt = FPlatformTime::Seconds() + .05 * (1 << Self->LookFailures);
			Self->bDirty = true;
			if (Self->LookFailures == 8)
			{
				FESGResult Failure;
				Failure.Reason = Status == EESQLStatus::Damaged ? TEXT("incompatible_state") : TEXT("read_failed");
				Self->OnWake.Broadcast(TEXT("rules"),Failure);
			}
			return;
		}
		Self->LookFailures = 0;
		Self->bFresh = true;
		// The rows may be ahead of a session that has just been opened.
		if (Rows->Clock > Session->GetWorldTimeUs() / 1000) Session->SetWorldTimeUs(Rows->Clock * 1000);
		const int64 Now = Session->GetWorldTimeUs() / 1000;
		for (auto& Pair : Self->Lines)
		{
			auto& Line = Pair.Value;
			const auto* Slot = Rows->Root->Values.Find(*Pair.Key);
			const TSharedPtr<FJsonObject> Own = Slot && (*Slot)->Type == EJson::Object ? (*Slot)->AsObject() : nullptr;
			if (!Own && !Line.Source.bReadsOthers) { Line.Due = -1; Line.Rows.Reset(); Line.bKnown = false; continue; }
			// A commit that left the rows of this feature alone cannot move its deadline.
			if (Line.bKnown && !Line.Source.bReadsOthers && Line.Rows.Pin() == Own) continue;
			const int64 Before = Line.Due;
			Line.Due = Line.Source.Next(*Rows->Root,Now);
			Line.Rows = Own;
			Line.bKnown = true;
			// Work that was due before and still is has not become another deadline. Only a new one ends the pause.
			const bool bStillDue = Before >= 0 && Before <= Now && Line.Due >= 0 && Line.Due <= Now;
			if (Line.Due != Before && !bStillDue) { Line.Failures = 0; Line.RetryAt = 0; Line.bWaits = false; }
		}
	});
}

void FESGAlarm::Wake(const FString& Feature)
{
	const auto Session = Database.Pin();
	const auto& Line = Lines.FindChecked(Feature);
	const int64 Due = Line.Due;
	FESGRequest Request;
	Request.Scope = Scope;
	Request.Issuer = Issuer;
	Request.Request = FString::Printf(TEXT("alarm_%s_%lld"),*SessionId,++Serial);
	Request.Now = Session->GetWorldTimeUs() / 1000;
	Request.Input = Line.Source.Plan(Line.Page);
	Request.bTransient = true;
	// A single piece of work cannot be divided any more. It may take what it needs, or it would never be done.
	Request.bDivisible = Line.Page > 1;
	bBusy = true;
	ESG::Submit(Session.ToSharedRef(),MoveTemp(Request),[Weak=AsWeak(),Feature,Due](FESGResult Result)
	{
		if (const auto Self = Weak.Pin(); Self && Self->Watch) Self->Settled(Feature,Due,Result);
	});
}

void FESGAlarm::Settled(const FString& Feature, int64 Due, const FESGResult& Result)
{
	bBusy = false;
	auto& Line = Lines.FindChecked(Feature);
	const FString& Reason = Result.Reason;
	const bool bTooMuch = IsTooMuch(Reason);
	bDirty = true;
	Line.bKnown = false;
	const auto Session = Database.Pin();
	const int64 Now = Session ? Session->GetWorldTimeUs() / 1000 : 0;
	const bool bProgress = Result.bAccepted && !Result.bIdle;
	// A feature that finds work at the same moment again and again would never let the scope rest.
	Line.Rounds = bProgress && Now == Line.At ? Line.Rounds + 1 : 0;
	Line.At = Now;
	const bool bEndless = Line.Rounds >= ESG::MaxRounds;
	if (bProgress && !bEndless)
	{
		// Grow the page again step by step.
		Line.Page = FMath::Min(Line.Source.Limit,Line.Page * 2);
		Line.Failures = 0;
		Line.RetryAt = 0;
		// Somebody may have waited for this.
		for (auto& Pair : Lines)
			if (Pair.Value.bWaits)
			{
				Pair.Value.bWaits = false;
				Pair.Value.Failures = 0;
				Pair.Value.RetryAt = 0;
			}
		OnWake.Broadcast(Feature,Result);
		return;
	}
	if (!Result.bAccepted && bTooMuch && Line.Page > 1)
	{
		Line.Page = FMath::Max(1,Line.Page / 2);
		return;
	}
	// Something else that is due has to be settled before, such as the next beat of an effect. The others go first, and that is
	// no failure. If nobody can go first, it is tried again like any other work. A wake that finds nothing but such work is
	// accepted and tells the reason in its answer.
	if (!Line.bWaits && !bProgress && ESG::IsNotNow(Result.bAccepted ? ESG::Str(*ESG::Parse(Result.Output),TEXT("reason")) : Reason,true))
	{
		Line.bWaits = true;
		return;
	}
	// Even a single piece finds no room. What is finished leaves now and not in the next quiet moment.
	if (!Result.bAccepted && Reason == TEXT("scope_too_large")) bMakeRoom = KeepFinishedMs > 0 && Now > KeepFinishedMs;
	// Refused, or accepted without anything to do. The next look clears the pause when the deadline has moved.
	// Otherwise wait longer each time and tell the host once per level.
	Line.Failures = FMath::Min(Line.Failures + 1,10);
	Line.RetryAt = FPlatformTime::Seconds() + FMath::Min(60.,.05 * (1 << Line.Failures));
	const bool bPassing = IsPassing(Reason);
	if (bEndless)
	{
		OnWake.Broadcast(Feature,Result);
		FESGResult Endless;
		Endless.Reason = TEXT("no_end");
		OnWake.Broadcast(Feature,Endless);
	}
	else if (!Result.bAccepted && (!bPassing || Line.Failures >= 5)) OnWake.Broadcast(Feature,Result);
}

void UESGAlarmSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UESQLSubsystem>();
	Collection.InitializeDependency<UEFMessageSubsystem>();
	if (auto* Bus = GetGameInstance()->GetSubsystem<UEFMessageSubsystem>())
	{
		ReadyListener = Bus->RegisterListener<FESQLSessionEvent>(
			FGameplayTag::RequestGameplayTag(FName(TEXT("Extended.SQL.Ready"))),this,&UESGAlarmSubsystem::Ready);
		ClosedListener = Bus->RegisterListener<FESQLSessionEvent>(
			FGameplayTag::RequestGameplayTag(FName(TEXT("Extended.SQL.Closed"))),this,&UESGAlarmSubsystem::Closed);
	}
	for (const auto& Binding : Bindings) WatchGameplayScope(Binding.Profile,Binding.Scope,Binding.Issuer,Binding.Catalog,Binding.KeepFinishedMs);
}

void UESGAlarmSubsystem::Deinitialize()
{
	ReadyListener.Unregister();
	ClosedListener.Unregister();
	for (const auto& Pair : Alarms) Pair.Value->Stop();
	Alarms.Reset();
	Registered.Reset();
	Super::Deinitialize();
}

bool UESGAlarmSubsystem::Attach(const FString& Key, const FESGAlarmBinding& Binding)
{
	if (const auto* World = GetWorld(); World && World->GetNetMode() == NM_Client) return false;
	const auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	if (!Owner) return false;
	const auto Session = Owner->FindSession(Binding.Profile);
	if (const auto Existing = Alarms.FindRef(Key))
	{
		// An earlier Closed listener may already have opened another session under this profile.
		if (Session && Existing->Database.Pin() == Session && !Existing->IsStopped()) return true;
		Alarms.Remove(Key);
		Existing->Stop();
	}
	if (!Session || !Session->IsOpen()) return true; // Extended.SQL.Ready will attach it.
	const auto Alarm = FESGAlarm::Start(Session.ToSharedRef(),Binding.Scope,Binding.Issuer,Binding.Catalog);
	if (!Alarm) return false;
	Alarm->KeepFinishedMs = Binding.KeepFinishedMs;
	Alarm->OnWake.AddWeakLambda(this,[this,Binding](const FString& Feature, const FESGResult& Result)
	{
		if (!Result.bAccepted) OnGameplayWakeStalled.Broadcast(Binding.Profile,Binding.Scope,Feature,Result.Reason);
	});
	Alarm->OnOpened.AddWeakLambda(this,[this,Binding](const FESGResult& Result)
	{
		OnGameplayScopeOpened.Broadcast(Binding.Profile,Binding.Scope,Result.Output);
	});
	Alarms.Add(Key,Alarm);
	return true;
}

bool UESGAlarmSubsystem::WatchGameplayScope(const FString& Profile, const FString& Scope, const FString& Issuer, const FString& Catalog, int64 KeepFinishedMs)
{
	if (!ESG::Id(Profile) || !ESG::Id(Scope) || !ESG::Id(Issuer)) return false;
	const FString Key = Profile + TEXT("/") + Scope;
	if (auto* Prior = Registered.Find(Key))
	{
		if (Prior->Issuer != Issuer) return false;
		Prior->KeepFinishedMs = FMath::Max<int64>(0,KeepFinishedMs);
		if (Prior->Catalog != Catalog)
		{
			// New definitions were installed. The scope opens again for them.
			Prior->Catalog = Catalog;
			if (const auto Alarm = Alarms.FindRef(Key)) Alarm->Stop();
			Alarms.Remove(Key);
		}
		else if (const auto Alarm = Alarms.FindRef(Key)) Alarm->KeepFinishedMs = Prior->KeepFinishedMs;
		return Attach(Key,FESGAlarmBinding(*Prior));
	}
	FESGAlarmBinding Binding;
	Binding.Profile = Profile;
	Binding.Scope = Scope;
	Binding.Issuer = Issuer;
	Binding.Catalog = Catalog;
	Binding.KeepFinishedMs = FMath::Max<int64>(0,KeepFinishedMs);
	if (!Attach(Key,Binding)) return false;
	Registered.Add(Key,MoveTemp(Binding));
	return true;
}

void UESGAlarmSubsystem::UnwatchGameplayScope(const FString& Profile, const FString& Scope)
{
	const FString Key = Profile + TEXT("/") + Scope;
	if (const auto Alarm = Alarms.FindRef(Key)) Alarm->Stop();
	Alarms.Remove(Key);
	Registered.Remove(Key);
}

bool UESGAlarmSubsystem::NextGameplayWake(const FString& Profile, const FString& Scope, int64& NextMs) const
{
	const auto Alarm = Alarms.FindRef(Profile + TEXT("/") + Scope);
	NextMs = Alarm ? Alarm->NextDue() : -1;
	return Alarm && !Alarm->IsStopped();
}

void UESGAlarmSubsystem::Ready(FGameplayTag, const FESQLSessionEvent& Event)
{
	for (const auto& Pair : Registered)
		if (Pair.Value.Profile == Event.ProfileId) Attach(Pair.Key,Pair.Value);
}

void UESGAlarmSubsystem::Closed(FGameplayTag, const FESQLSessionEvent& Event)
{
	// A nested Ready can arrive before the rest of the original Closed dispatch.
	// Never tear down the new scope in response to the old session's notice.
	const auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	const auto Current = Owner ? Owner->FindSession(Event.ProfileId) : nullptr;
	for (const auto& Pair : Registered)
	{
		if (Pair.Value.Profile != Event.ProfileId) continue;
		if (const auto Existing = Alarms.FindRef(Pair.Key); Current && Existing && Existing->Database.Pin() == Current)
			continue;
		// A callback can still hold the alarm. Do not wait for the last reference to stop it.
		TSharedPtr<FESGAlarm> Retired;
		if (Alarms.RemoveAndCopyValue(Pair.Key, Retired)) Retired->Stop();
	}
}
