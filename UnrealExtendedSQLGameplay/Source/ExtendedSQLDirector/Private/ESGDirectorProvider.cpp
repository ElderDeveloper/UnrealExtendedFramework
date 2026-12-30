// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDirectorProvider.h"
#include "ESGDirectorState.h"

namespace ESG::Director
{
	struct FRegisteredProvider
	{
		FGuid Handle;
		TSharedPtr<const FESGEncounterProvider> Provider;
	};
	static TMap<FString,FRegisteredProvider>& EncounterProviders()
	{
		static TMap<FString,FRegisteredProvider> All;
		return All;
	}

	static TSharedRef<FJsonObject> Order(const TCHAR* Operation, const FESGEncounterEntry& E)
	{
		auto Plan = MakeShared<FJsonObject>();
		Plan->SetStringField(TEXT("do"),Operation);
		Plan->SetStringField(TEXT("entry"),E.Entry);
		Plan->SetStringField(TEXT("source"),E.Source);
		if (!E.Session.IsEmpty()) Plan->SetStringField(TEXT("session"),E.Session);
		Plan->SetNumberField(TEXT("generation"),E.Generation);
		Plan->SetNumberField(TEXT("delivery"),E.Delivery);
		return Plan;
	}
	static void SetFacts(FJsonObject& Plan, const FESGEncounterEntry& E, const FESGPlaceFacts& F)
	{
		Plan.SetStringField(TEXT("destination"),E.Destination);
		const TPair<const TCHAR*,bool> Values[] = {{TEXT("safe"),F.bSafe},{TEXT("loaded"),F.bLoaded},{TEXT("terrain"),F.bTerrain},{TEXT("reachable"),F.bReachable},
			{TEXT("clear"),F.bClear},{TEXT("occupied"),F.bOccupied},{TEXT("forbidden"),F.bForbidden},{TEXT("protected"),F.bProtected}};
		for (const auto& Value : Values) Plan.SetBoolField(Value.Key,Value.Value);
	}
	static void SetBody(FJsonObject& Plan, const FESGEncounterBody& Body)
	{
		Plan.SetStringField(TEXT("binding"),Body.Binding);
		Plan.SetNumberField(TEXT("binding_generation"),double(Body.Generation));
	}
	static bool Usable(const FESGPlaceFacts& F, const FString& Kind)
	{
		if (!F.bSafe || F.bOccupied || F.bForbidden || F.bProtected) return false;
		return Kind == TEXT("logical") || (F.bLoaded && F.bReachable && F.bClear && (F.bTerrain || Kind == TEXT("air")));
	}
	static FESGEncounterEntry ReadEntry(const FString& Key, const FJsonObject& Row)
	{
		FESGEncounterEntry E;
		E.Entry = Key;
		E.Source = Str(Row,TEXT("source"));
		E.Subject = Str(Row,TEXT("subject"));
		E.Participant = Str(Row,TEXT("participant"));
		E.Group = Str(Row,TEXT("group"));
		E.Fire = Str(Row,TEXT("fire"));
		E.Destination = Str(Row,TEXT("destination"));
		E.Space = Str(Row,TEXT("space"));
		E.Kind = Str(Row,TEXT("kind"),TEXT("logical"));
		E.Generation = Int(Row,TEXT("generation"));
		E.Delivery = Int(Row,TEXT("delivery"));
		E.Quantity = Int(Row,TEXT("quantity"),1);
		E.Ready = Int(Row,TEXT("ready"));
		E.Member = Str(Row,TEXT("member"));
		const auto* Warning = Obj(Row,TEXT("warning"));
		const auto* Context = Warning ? Obj(*Warning,TEXT("context")) : nullptr;
		if (const auto* Payload = Context ? Obj(*Context,TEXT("payload")) : nullptr) E.Payload = Clone(*Payload);
		return E;
	}

	static TMap<FString,FESGEncounterHost*>& EncounterHosts()
	{
		static TMap<FString,FESGEncounterHost*> All;
		return All;
	}
}
using ESG::Director::EncounterProviders;

/** Shows the rows of the moment to the host of this process. As text they would cost a horde a frame. */
struct FESGEncounterLook
{
	static bool Run(FESGContext& C, const FJsonObject& A)
	{
		if (!ESG::Director::HostOnly(C)) return false;
		auto* Host = ESG::Director::EncounterHosts().FindRef(ESG::Str(A,TEXT("host")));
		if (!Host || Host->Scope != C.Scope) return C.Fail(TEXT("unknown_host"));
		Host->Observe(*C.Root);
		return true;
	}
};
void ESG::Director::RegisterProvider()
{
	FESGContext::Register(TEXT("director"), TEXT("director_look"), &FESGEncounterLook::Run, TEXT("host host:id"));
}

FGuid FESGEncounterProvider::Register(const FString& Name, FESGEncounterProvider Provider)
{
	check(IsInGameThread());
	if (!ESG::Id(Name) || EncounterProviders().Contains(Name) || Provider.Version < 1 || Provider.Kinds.IsEmpty() ||
		!Provider.Capture || !Provider.Realize || !Provider.Lookup || !Provider.Release) return {};
	for (const FString& Kind : Provider.Kinds) if (Kind != TEXT("logical") && Kind != TEXT("ground") && Kind != TEXT("air")) return {};
	ESG::Director::FRegisteredProvider Row;
	Row.Handle = FGuid::NewGuid();
	Row.Provider = MakeShared<FESGEncounterProvider>(MoveTemp(Provider));
	EncounterProviders().Add(Name,Row);
	return Row.Handle;
}
bool FESGEncounterProvider::Unregister(const FString& Name, const FGuid& Handle)
{
	check(IsInGameThread());
	const auto* Known = EncounterProviders().Find(Name);
	if (!Known || !Handle.IsValid() || Known->Handle != Handle) return false;
	EncounterProviders().Remove(Name);
	return true;
}
int32 FESGEncounterProvider::VersionOf(const FString& Name)
{
	const auto* Known = IsInGameThread() ? EncounterProviders().Find(Name) : nullptr;
	return Known ? Known->Provider->Version : 0;
}
TSharedPtr<const FESGEncounterProvider> FESGEncounterProvider::Find(const FString& Name)
{
	const auto* Known = EncounterProviders().Find(Name);
	return Known ? Known->Provider : nullptr;
}

TSharedPtr<FESGEncounterHost> FESGEncounterHost::Start(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& HostSession, int64 Catalog, const FString& Issuer)
{
	check(IsInGameThread());
	if (!Session->IsOpen() || !ESG::Id(Scope) || !ESG::Id(HostSession) || !ESG::Id(Issuer) || Catalog < 0 || !Session->ChangeColumns(TEXT("rule_scope"))) return {};
	auto Host = MakeShared<FESGEncounterHost>();
	Host->Database = Session;
	Host->Scope = Scope;
	Host->HostSession = HostSession;
	Host->Catalog = Catalog;
	Host->Issuer = Issuer;
	Host->Name = TEXT("host_") + FGuid::NewGuid().ToString(EGuidFormats::DigitsLower);
	Host->Watch = Session->WatchRow(TEXT("rule_scope"),FESQLKey({FESQLValue::Text(Scope)}),
		[Weak=Host.ToWeakPtr()](int64, TConstArrayView<FESQLDelta>) { if (auto Self = Weak.Pin()) Self->bDirty = true; });
	if (!Host->Watch) return {};
	Host->Pulse = Session->OnUpdated().AddSP(Host,&FESGEncounterHost::Update);
	ESG::Director::EncounterHosts().Add(Host->Name,&*Host);
	return Host;
}
FESGEncounterHost::~FESGEncounterHost() { Stop(); }
void FESGEncounterHost::Stop()
{
	if (const auto Session = Database.Pin(); Session && Session->IsOpen())
	{
		if (Watch) Session->Unwatch(Watch);
		if (Pulse.IsValid()) Session->OnUpdated().Remove(Pulse);
	}
	ESG::Director::EncounterHosts().Remove(Name);
	Watch = 0;
	Pulse.Reset();
	Database.Reset();
}

const FESGEncounterBody* FESGEncounterHost::BodyOf(const FString& Entry) const
{
	const auto* Life = Bodies.Find(Entry);
	return Life ? &Life->Body : nullptr;
}
TSharedPtr<const FESGEncounterProvider> FESGEncounterHost::ProviderOf(const FESGEncounterEntry& Entry) const
{
	const auto Provider = FESGEncounterProvider::Find(Entry.Provider);
	return Provider && (Provider->Subjects.IsEmpty() || Provider->Subjects.Contains(Entry.Subject)) && Provider->Kinds.Contains(Entry.Kind) ? Provider : nullptr;
}

void FESGEncounterHost::Done(const FString& Entry)
{
	Working.Remove(Entry);
	bDirty = true;
}
void FESGEncounterHost::Keep(const FESGEncounterEntry& Entry, const FESGEncounterBody& Body)
{
	Bodies.Add(Entry.Entry,FLife{Entry,Body});
	Waits.Remove(Entry.Entry);
}
void FESGEncounterHost::Drop(const FESGEncounterEntry& Entry, const FESGEncounterBody& Body)
{
	if (!Body.IsSet()) return;
	if (const auto Provider = FESGEncounterProvider::Find(Entry.Provider)) Provider->Release(Entry,Body);
}
void FESGEncounterHost::Later(const FString& Key)
{
	auto& Wait = Waits.FindOrAdd(Key);
	const double Clock = FPlatformTime::Seconds();
	// The members of a group fail together. That is one attempt.
	if (Clock < Wait.Until) return;
	Wait.Tries = FMath::Min(Wait.Tries+1,8);
	Wait.Until = Clock + .05*(1 << Wait.Tries);
}
void FESGEncounterHost::Problem(const FESGEncounterEntry& Entry, const FString& Reason, const FString& Key)
{
	Later(Key);
	// The project hears about each reason once, not with every attempt.
	auto& Wait = Waits.FindOrAdd(Entry.Entry.IsEmpty() ? Key : Entry.Entry);
	if (Wait.Told == Reason) return;
	Wait.Told = Reason;
	OnProblem.Broadcast(Entry,Reason);
}

void FESGEncounterHost::Send(const TSharedRef<FJsonObject>& Plan, TFunction<void(const FESGResult&)> Reply)
{
	const auto Session = Database.Pin();
	if (!Session || !Session->IsOpen()) return;
	FESGRequest Request;
	Request.Scope = Scope;
	Request.Issuer = Issuer;
	Request.Request = TEXT("encounters_") + LexToString(++Serial);
	Request.Now = Session->GetWorldTimeUs()/1000;
	Request.Input = ESG::Json(*Plan);
	// The rows tell how far every entry has come, so a lost answer is found again by looking.
	Request.bTransient = true;
	++Busy;
	ESG::Submit(Session.ToSharedRef(),MoveTemp(Request),[Weak=AsWeak(),Reply=MoveTemp(Reply)](FESGResult Result)
	{
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		--Self->Busy;
		Reply(Result);
		Self->Flush();
	});
}

// Orders of one moment share a transaction, so a horde does not need two for every body. If one of them is refused,
// each is sent again by itself.
void FESGEncounterHost::Flush()
{
	constexpr int32 Most = 32;
	while (Watch && Orders.Num())
	{
		auto Page = MakeShared<TArray<FOrder>>();
		const int32 Count = FMath::Min(Orders.Num(),Most);
		for (int32 I=0; I<Count; ++I) Page->Add(MoveTemp(Orders[I]));
		Orders.RemoveAt(0,Count);
		if (Count == 1)
		{
			Send((*Page)[0].Plan,MoveTemp((*Page)[0].Reply));
			continue;
		}
		TArray<TSharedPtr<FJsonValue>> Steps;
		for (const auto& Order : *Page) Steps.Add(MakeShared<FJsonValueObject>(Order.Plan));
		auto Plan = MakeShared<FJsonObject>();
		Plan->SetArrayField(TEXT("do"),Steps);
		Send(Plan,[this,Page](const FESGResult& Result)
		{
			for (auto& Order : *Page)
			{
				if (Result.bAccepted) Order.Reply(Result);
				else Send(Order.Plan,MoveTemp(Order.Reply));
			}
		});
	}
}

// A question was refused, for example because the world is still being opened.
void FESGEncounterHost::AskAgain()
{
	Refusals = FMath::Min(Refusals+1,6);
	RestUntil = FPlatformTime::Seconds() + .02*(1 << Refusals);
	bDirty = true;
}

void FESGEncounterHost::Update()
{
	// A provider may have answered since the last frame.
	Flush();
	const double Clock = FPlatformTime::Seconds();
	if (Busy || Clock < RestUntil) return;
	if (!bDirty)
	{
		// Nothing has changed in the scope. Only entries that had to wait may be tried again.
		bool bDue = false;
		for (const auto& Wait : Waits) bDue |= Wait.Value.Until > 0 && Clock >= Wait.Value.Until;
		bDue |= NextReady > 0 && Now() >= NextReady;
		if (!bDue) return;
		bChanged = true;
	}
	bDirty = false;
	Look();
}

// Sources of an earlier host come back one after another. One that is refused is reported and tried again, and one whose
// provider is missing when that is registered.
void FESGEncounterHost::BringBack()
{
	if (!bStarted)
	{
		// Whatever starts later belongs to the host of now, under whichever session its code has chosen.
		bStarted = true;
		for (const auto& Pair : Origins)
			if (const auto& S = Pair.Value; !S.bClosed && !S.Provider.IsEmpty() && !S.Session.IsEmpty() && (S.Session != HostSession || S.bSuspended)) Returning.Add(Pair.Key,S.Session == HostSession ? 0 : INDEX_NONE);
	}
	TArray<FString> Names;
	Returning.GetKeys(Names);
	Names.Sort();
	for (const FString& Source : Names)
	{
		const auto* Known = Origins.Find(Source);
		const FString Key = SourceKey(Source);
		if (!Known || Known->bClosed || (Known->Session == HostSession && !Known->bSuspended)) { Returning.Remove(Source); Waits.Remove(Key); continue; }
		const auto* Wait = Waits.Find(Key);
		if (Working.Contains(Key) || (Wait && Wait->Until > 0)) continue;
		const int32 Version = FESGEncounterProvider::VersionOf(Known->Provider);
		if (Returning.FindChecked(Source) == Version) { Later(Key); continue; }
		auto Back = MakeShared<FJsonObject>();
		Back->SetStringField(TEXT("do"),TEXT("director_restore"));
		Back->SetStringField(TEXT("source"),Source);
		Back->SetStringField(TEXT("previous"),Known->Session);
		Back->SetStringField(TEXT("session"),HostSession);
		Back->SetNumberField(TEXT("revision"),double(Known->Revision));
		if (Version)
		{
			Back->SetStringField(TEXT("provider"),Known->Provider);
			Back->SetNumberField(TEXT("version"),Version);
		}
		if (Catalog) Back->SetNumberField(TEXT("catalog"),double(Catalog));
		FESGEncounterEntry Whole;
		Whole.Source = Source;
		Whole.Provider = Known->Provider;
		Working.Add(Key);
		Send(Back,[this,Whole,Key,Version](const FESGResult& Result)
		{
			Done(Key);
			if (Result.bAccepted && !ESG::Bool(*ESG::Parse(Result.Output),TEXT("suspended"))) return;
			if (int32* Tried = Result.bAccepted ? Returning.Find(Whole.Source) : nullptr) *Tried = Version;
			Problem(Whole,Result.bAccepted ? FString(TEXT("provider_missing")) : Result.Reason,Key);
		});
	}
}

/** The clock of the world. An arrival that was announced waits for it. */
int64 FESGEncounterHost::Now() const
{
	const auto Session = Database.Pin();
	return Session && Session->IsOpen() ? Session->GetWorldTimeUs()/1000 : 0;
}

void FESGEncounterHost::Look()
{
	auto Plan = MakeShared<FJsonObject>();
	Plan->SetStringField(TEXT("do"),TEXT("director_look"));
	Plan->SetStringField(TEXT("host"),Name);
	Send(Plan,[this](const FESGResult& Result)
	{
		if (!Result.bAccepted) return AskAgain();
		Refusals = 0;
		// Most commits of a scope leave the encounters alone.
		if (!bChanged) return;
		bChanged = false;
		Apply();
	});
}

void FESGEncounterHost::Observe(const FJsonObject& Root)
{
	const auto* Module = ESG::Obj(Root,TEXT("director"));
	auto Family = [&](const TCHAR* Field)
	{
		const TSharedPtr<FJsonObject>* Rows = nullptr;
		return Module && Module->TryGetObjectField(Field,Rows) ? *Rows : TSharedPtr<FJsonObject>();
	};
	if (const auto Sources = Family(TEXT("sources")); Sources != SeenSources)
	{
		SeenSources = Sources;
		bChanged = true;
		Origins.Reset();
		if (Sources)
			for (const auto& Pair : Sources->Values)
			{
				const auto& S = *Pair.Value->AsObject();
				auto& Origin = Origins.Add(FString(*Pair.Key));
				Origin.Session = ESG::Str(S,TEXT("session"));
				Origin.Provider = ESG::Str(ESG::Director::DefinitionOf(S),TEXT("provider"));
				Origin.Revision = ESG::Int(S,TEXT("revision"));
				Origin.bResting = ESG::Director::Resting(S);
				Origin.bSuspended = ESG::Bool(S,TEXT("suspended"));
				Origin.bClosed = ESG::Director::Is(S,TEXTVIEW("closed"));
			}
	}
	const auto Entries = Family(TEXT("entries"));
	if (Entries == SeenEntries) return;
	SeenEntries = Entries;
	bChanged = true;
	for (auto It = Seen.CreateIterator(); It; ++It) if (!Entries || !Entries->HasField(It.Key())) It.RemoveCurrent();
	if (!Entries) return;
	for (const auto& Pair : Entries->Values)
	{
		const TSharedPtr<FJsonObject> Row = Pair.Value->AsObject();
		auto& Item = Seen.FindOrAdd(FString(*Pair.Key));
		if (Item.Row == Row) continue;
		Item = {};
		Item.Row = Row;
		if (!Row || Row->HasField(TEXTVIEW("outcome"))) continue;
		using ESG::Director::Is;
		Item.Stage = Is(*Row,TEXTVIEW("live")) ? EStage::Live : Is(*Row,TEXTVIEW("pending")) ? EStage::Pending : Is(*Row,TEXTVIEW("dispatching")) || Is(*Row,TEXTVIEW("unresolved")) ? EStage::Flight : EStage::Over;
		if (Item.Stage == EStage::Over) continue;
		Item.Entry = ESG::Director::ReadEntry(FString(*Pair.Key),*Row);
		Item.Body.Binding = ESG::Str(*Row,TEXT("binding"));
		Item.Body.Generation = ESG::Int(*Row,TEXT("binding_generation"),1);
	}
}

/** With what its source says now. A source changes its session without touching its entries. */
FESGEncounterEntry FESGEncounterHost::Complete(const FItem& Item) const
{
	auto E = Item.Entry;
	if (const auto* Origin = Origins.Find(E.Source))
	{
		E.Session = Origin->Session;
		E.Provider = Origin->Provider;
	}
	return E;
}

void FESGEncounterHost::Apply()
{
	// Bodies whose entry is over, was parked or now belongs to another life of an actor.
	TArray<FLife> Over;
	for (auto It = Bodies.CreateIterator(); It; ++It)
	{
		const auto* Item = Seen.Find(It.Key());
		if (Item && Item->Stage == EStage::Live && Item->Body == It.Value().Body) { It.Value().Entry = Complete(*Item); continue; }
		Over.Add(It.Value());
		It.RemoveCurrent();
	}
	for (const auto& Life : Over) Drop(Life.Entry,Life.Body);
	const double Clock = FPlatformTime::Seconds();
	// It may be tried now. A new failure waits longer.
	for (auto& Pair : Waits) if (Clock >= Pair.Value.Until) Pair.Value.Until = 0;
	BringBack();
	TMap<FString,TArray<FItem>> Groups;
	/** Groups with a member whose delivery is still open. Nobody can start before that is known. */
	TSet<FString> Uncertain;
	TArray<FString> Keys;
	for (const auto& Pair : Seen)
		if (const auto Stage = Pair.Value.Stage; Stage != EStage::Over && (Stage != EStage::Live || !Bodies.Contains(Pair.Key))) Keys.Add(Pair.Key);
	Keys.Sort();
	const int64 Clock_ = Now();
	NextReady = 0;
	int32 Started = 0;
	for (const FString& Key : Keys)
	{
		FItem Item = Seen.FindChecked(Key);
		const auto* Origin = Origins.Find(Item.Entry.Source);
		if (!Origin || Origin->Provider.IsEmpty() || Origin->bResting || Returning.Contains(Item.Entry.Source)) continue;
		const bool bGrouped = !Item.Entry.Group.IsEmpty();
		if (bGrouped && Item.Stage == EStage::Flight) Uncertain.Add(Item.Entry.Group);
		if (Item.Stage == EStage::Pending && Item.Entry.Ready > Clock_)
		{
			// It has been announced. Its whole group comes when the last one may.
			NextReady = NextReady ? FMath::Min(NextReady,Item.Entry.Ready) : Item.Entry.Ready;
			if (bGrouped) Uncertain.Add(Item.Entry.Group);
			continue;
		}
		Item.Entry = Complete(Item);
		// The members go together or not at all, so they also wait together.
		if (bGrouped && Item.Stage == EStage::Pending) { Groups.FindOrAdd(Item.Entry.Group).Add(Item); continue; }
		const auto* Wait = Waits.Find(Key);
		if (Working.Contains(Key) || (Wait && Wait->Until > 0)) continue;
		// The rest of a large wave follows as soon as this part has its answers. A group is never cut.
		if (Started++ >= 64) { bDirty = bChanged = true; continue; }
		if (Item.Stage == EStage::Flight) Check(Item);
		else if (Item.Stage == EStage::Live) Renew(Item);
		else Deliver(Item);
	}
	for (const auto& Group : Groups)
	{
		const auto* Wait = Waits.Find(GroupKey(Group.Key));
		if ((Wait && Wait->Until > 0) || Uncertain.Contains(Group.Key) || Group.Value.ContainsByPredicate([&](const FItem& Item){ return Working.Contains(Item.Entry.Entry); })) continue;
		Join(Group.Value);
	}
	// Nobody waits any more for what is over.
	for (auto It = Waits.CreateIterator(); It; ++It)
	{
		FString Kind, Whole;
		const auto* Item = Seen.Find(It.Key());
		if (!It.Key().Split(TEXT("/"),&Kind,&Whole)) { if (!Item || Item->Stage == EStage::Over) It.RemoveCurrent(); }
		else if (Kind == TEXT("group") ? !Groups.Contains(Whole) && !Uncertain.Contains(Whole) : !Returning.Contains(Whole)) It.RemoveCurrent();
	}
}

// The place has become unsafe. The entry goes to another one, if the project knows any.
void FESGEncounterHost::Move(const FESGEncounterEntry& E, const FESGEncounterProvider& Provider, const FString& Key)
{
	const TSharedPtr<FJsonObject> Sites = Provider.Sites ? Provider.Sites(E) : nullptr;
	if (!Sites) return Problem(E,TEXT("unsafe_place"),Key);
	Working.Add(E.Entry);
	auto Plan = ESG::Director::Order(TEXT("director_redirect"),E);
	Plan->SetObjectField(TEXT("sites"),Sites);
	Queue(Plan,[this,E,Key](const FESGResult& Result)
	{
		Done(E.Entry);
		if (!Result.bAccepted) Problem(E,Result.Reason,Key);
	});
}

void FESGEncounterHost::Deliver(const FItem& Item)
{
	using namespace ESG::Director;
	const auto E = Item.Entry;
	const auto Provider = ProviderOf(E);
	if (!Provider) return Problem(E,TEXT("missing_provider"));
	FESGPlaceFacts Facts;
	if (!Provider->Capture(E,Facts)) return Later(E.Entry);
	if (!Usable(Facts,E.Kind)) return Move(E,*Provider,E.Entry);
	Working.Add(E.Entry);
	auto Plan = Order(TEXT("director_dispatch"),E);
	SetFacts(*Plan,E,Facts);
	Queue(Plan,[this,E,Provider](const FESGResult& Result)
	{
		if (!Result.bAccepted) { Done(E.Entry); return Problem(E,Result.Reason); }
		// From here a body may exist, whatever happens to this process.
		Provider->Realize(E,[Weak=AsWeak(),E,Provider](FESGEncounterBody Body)
		{
			const auto Self = Weak.Pin();
			if (!Self || !Self->Watch) { if (Body.IsSet()) Provider->Release(E,Body); return; }
			if (Body.IsSet()) Self->Confirm(E,Body);
			else Self->GiveBack(E,E.Entry);
		});
	});
}

// The body could not be made. The entry keeps its place and is tried again under a new delivery.
void FESGEncounterHost::GiveBack(const FESGEncounterEntry& E, const FString& Key)
{
	auto Plan = ESG::Director::Order(TEXT("director_reconcile"),E);
	Plan->SetStringField(TEXT("evidence"),TEXT("not_created"));
	Plan->SetStringField(TEXT("result"),TEXT("missing"));
	Queue(Plan,[this,E,Key](const FESGResult&)
	{
		Done(E.Entry);
		Problem(E,TEXT("not_created"),Key);
	});
}

void FESGEncounterHost::Confirm(const FESGEncounterEntry& E, const FESGEncounterBody& Body)
{
	using namespace ESG::Director;
	const auto Provider = ProviderOf(E);
	FESGPlaceFacts Facts;
	if (!Provider || !Provider->Capture(E,Facts)) Facts = {};
	// By now this body itself stands there.
	Facts.bOccupied = false;
	Facts.bClear = true;
	auto Plan = Order(TEXT("director_confirm"),E);
	SetFacts(*Plan,E,Facts);
	SetBody(*Plan,Body);
	Queue(Plan,[this,E,Body](const FESGResult& Result)
	{
		Done(E.Entry);
		if (Result.bAccepted) return Keep(E,Body);
		// The place has changed or somebody else has decided about this entry. The body must not stay.
		Drop(E,Body);
		Problem(E,Result.Reason);
	});
}

// The members of a group start together. Every body stands before the first one becomes active.
void FESGEncounterHost::Join(const TArray<FItem>& Members)
{
	using namespace ESG::Director;
	auto Plan = Order(TEXT("director_dispatch_group"),Members[0].Entry);
	for (const TCHAR* Field : {TEXT("entry"),TEXT("generation"),TEXT("delivery")}) Plan->RemoveField(Field);
	Plan->SetStringField(TEXT("group"),Members[0].Entry.Group);
	const FString Key = GroupKey(Members[0].Entry.Group);
	auto Steps = MakeShared<FJsonObject>();
	TArray<FESGEncounterEntry> Entries;
	bool bMoving = false;
	for (const auto& Item : Members)
	{
		const auto Provider = ProviderOf(Item.Entry);
		FESGPlaceFacts Facts;
		if (!Provider) return Problem(Item.Entry,TEXT("missing_provider"),Key);
		if (!Provider->Capture(Item.Entry,Facts)) return Later(Key);
		if (!Usable(Facts,Item.Entry.Kind)) { Move(Item.Entry,*Provider,Key); bMoving = true; continue; }
		auto Step = Order(TEXT(""),Item.Entry);
		for (const TCHAR* Field : {TEXT("do"),TEXT("entry"),TEXT("source"),TEXT("session")}) Step->RemoveField(Field);
		SetFacts(*Step,Item.Entry,Facts);
		Steps->SetObjectField(Item.Entry.Entry,Step);
		Entries.Add(Item.Entry);
	}
	// Somebody goes to another place first.
	if (bMoving) return;
	Plan->SetObjectField(TEXT("members"),Steps);
	for (const auto& E : Entries) Working.Add(E.Entry);
	Send(Plan,[this,Plan,Entries,Key](const FESGResult& Result)
	{
		if (!Result.bAccepted)
		{
			for (const auto& E : Entries) Done(E.Entry);
			return Problem(Entries[0],Result.Reason,Key);
		}
		struct FParty
		{
			TArray<FESGEncounterEntry> Members;
			TMap<FString,FESGEncounterBody> Made;
			int32 Left = 0;
			void Clear() const
			{
				for (const auto& E : Members)
					if (const auto* Body = Made.Find(E.Entry)) if (const auto Provider = FESGEncounterProvider::Find(E.Provider)) Provider->Release(E,*Body);
			}
		};
		auto Party = MakeShared<FParty>();
		Party->Members = Entries;
		Party->Left = Entries.Num();
		for (const auto& E : Entries)
		{
			const auto Provider = ProviderOf(E);
			const auto Arrive = [Weak=AsWeak(),Plan,Party,E,Key](FESGEncounterBody Body)
			{
				if (Body.IsSet()) Party->Made.Add(E.Entry,Body);
				if (--Party->Left) return;
				const auto Self = Weak.Pin();
				if (!Self || !Self->Watch) return Party->Clear();
				if (Party->Made.Num() != Party->Members.Num())
				{
					// One of them could not be made, so none may stay.
					Party->Clear();
					for (const auto& Member : Party->Members) Self->GiveBack(Member,Key);
					return;
				}
				auto Whole = ESG::Clone(*Plan);
				Whole->SetStringField(TEXT("do"),TEXT("director_confirm_group"));
				auto& All = ESG::Ensure(*Whole,TEXT("members"));
				for (const auto& Made : Party->Made) SetBody(ESG::Ensure(All,Made.Key),Made.Value);
				Self->Send(Whole,[Host=Self.Get(),Party,Key](const FESGResult& Joined)
				{
					for (const auto& Member : Party->Members)
					{
						Host->Done(Member.Entry);
						if (Joined.bAccepted) Host->Keep(Member,Party->Made.FindChecked(Member.Entry));
						else Host->Later(Member.Entry);
					}
					if (Joined.bAccepted) return;
					Party->Clear();
					Host->Problem(Party->Members[0],Joined.Reason,Key);
				});
			};
			if (Provider) Provider->Realize(E,Arrive);
			else Arrive({});
		}
	});
}

// A delivery without an answer. Only the project can say whether its body stands somewhere.
void FESGEncounterHost::Check(const FItem& Item)
{
	const auto E = Item.Entry;
	const auto Staged = Item.Body;
	const auto Provider = ProviderOf(E);
	if (!Provider) return Problem(E,TEXT("missing_provider"));
	Working.Add(E.Entry);
	Provider->Lookup(E,[Weak=AsWeak(),E,Staged](EESGLookup Result, FESGEncounterBody Body)
	{
		using namespace ESG::Director;
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		if (Result == EESGLookup::Unknown || (Result == EESGLookup::Found && !Body.IsSet())) { Self->Done(E.Entry); return Self->Problem(E,TEXT("unknown_delivery")); }
		const bool bFound = Result == EESGLookup::Found;
		auto Plan = Order(TEXT("director_reconcile"),E);
		Plan->SetStringField(TEXT("evidence"),TEXT("lookup"));
		Plan->SetStringField(TEXT("result"),bFound ? TEXT("found") : TEXT("missing"));
		if (bFound)
		{
			// It stands there already, so the place only has to be the right one.
			FESGPlaceFacts Facts;
			Facts.bSafe = true;
			SetFacts(*Plan,E,Facts);
			SetBody(*Plan,Body);
		}
		else if (Staged.IsSet()) SetBody(*Plan,Staged);
		Self->Send(Plan,[Host=Self.Get(),E,Body,bFound](const FESGResult& Answer)
		{
			Host->Done(E.Entry);
			if (!Answer.bAccepted) return Host->Problem(E,Answer.Reason);
			if (!bFound) return;
			// An expired source does not want the body any more. It leaves, and the next look reports it gone.
			if (ESG::Bool(*ESG::Parse(Answer.Output),TEXT("cleanup_required"))) Host->Drop(E,Body);
			else Host->Keep(E,Body);
		});
	});
}

// A live entry of a saved world. Its actor is gone with the last process, the subject is not.
void FESGEncounterHost::Renew(const FItem& Item)
{
	const auto E = Item.Entry;
	const auto Old = Item.Body;
	const auto Provider = ProviderOf(E);
	if (!Provider) return Problem(E,TEXT("missing_provider"));
	Working.Add(E.Entry);
	const auto Bind = [Weak=AsWeak(),E,Old](FESGEncounterBody Body)
	{
		using namespace ESG::Director;
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		if (!Body.IsSet()) { Self->Done(E.Entry); return Self->Problem(E,TEXT("not_created")); }
		if (Body == Old) { Self->Done(E.Entry); return Self->Keep(E,Body); }
		auto Plan = Order(TEXT("director_rebind"),E);
		Plan->SetStringField(TEXT("previous"),Old.Binding);
		Plan->SetNumberField(TEXT("previous_generation"),double(Old.Generation));
		Plan->SetStringField(TEXT("evidence"),TEXT("renewed"));
		FESGPlaceFacts Facts;
		Facts.bSafe = true;
		SetFacts(*Plan,E,Facts);
		SetBody(*Plan,Body);
		Self->Queue(Plan,[Host=Self.Get(),E,Body](const FESGResult& Answer)
		{
			Host->Done(E.Entry);
			if (Answer.bAccepted) return Host->Keep(E,Body);
			Host->Drop(E,Body);
			Host->Problem(E,Answer.Reason);
		});
	};
	Provider->Lookup(E,[Weak=AsWeak(),E,Provider,Bind](EESGLookup Result, FESGEncounterBody Body)
	{
		const auto Self = Weak.Pin();
		if (!Self || !Self->Watch) return;
		if (Result == EESGLookup::Unknown) { Self->Done(E.Entry); return Self->Problem(E,TEXT("unknown_delivery")); }
		if (Result == EESGLookup::Found && Body.IsSet()) Bind(Body);
		else Provider->Realize(E,Bind);
	});
}

void FESGEncounterHost::Retire(const FString& Entry, const FString& Outcome, const FString& By, TFunction<void(const FESGResult&)> Reply)
{
	const auto* Life = Bodies.Find(Entry);
	if (!Life)
	{
		FESGResult Unknown;
		Unknown.Reason = TEXT("unknown_entry");
		if (Reply) Reply(Unknown);
		return;
	}
	auto Plan = ESG::Director::Order(TEXT("director_retire"),Life->Entry);
	Plan->SetStringField(TEXT("outcome"),Outcome);
	if (!By.IsEmpty()) Plan->SetStringField(TEXT("by"),By);
	ESG::Director::SetBody(*Plan,Life->Body);
	Send(Plan,[this,Reply=MoveTemp(Reply)](const FESGResult& Result)
	{
		bDirty = true;
		if (Reply) Reply(Result);
	});
}
