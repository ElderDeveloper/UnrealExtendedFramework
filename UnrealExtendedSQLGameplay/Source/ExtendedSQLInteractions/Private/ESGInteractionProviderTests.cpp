// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionProvider.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "Components/BoxComponent.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionPartsSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.PartsSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionPartsSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	const TCHAR* Bind = TEXT(R"({"do":"interaction_bind","object":"vault","generation":1,"revision":1,"binding":1,"part":"handle","part_binding":0,"provider":"plate"})");
	SQL.Send(TEXT("late"),Bind,0,TEXT("awaiting_object"));
	SQL.Send(TEXT("kind"),TEXT(R"({"do":"interaction_register","object":"bad","kind":"untracked","state":"closed","verbs":{}})"),0,TEXT("invalid_definition"));
	SQL.Send(TEXT("type"),TEXT(R"({"do":"interaction_register","object":"bad","state":"closed","types":{"key":"integer"},"values":{"key":0.5},"verbs":{}})"),0,TEXT("invalid_definition"));
	SQL.Send(TEXT("unknown"),TEXT(R"({"do":"interaction_register","object":"bad","state":"closed","states":["closed"],"verbs":{"open":{"state":"closed","next":"open"}}})"),0,TEXT("invalid_definition"));
	SQL.Send(TEXT("duplicate_part"),TEXT(R"({"do":"interaction_register","object":"bad","state":"closed","parts":["left","left"],"verbs":{}})"),0,TEXT("invalid_definition"));
	SQL.Send(TEXT("bad_override"),TEXT(R"({"do":"interaction_register","object":"bad","state":"closed","overrides":{"open":{"role":"owner"}},"verbs":{"open":{"state":"closed"}}})"),0,TEXT("invalid_definition"));
	SQL.Send(TEXT("bad_args"),TEXT(R"({"do":"interaction_register","object":"bad","state":"closed","types":{"code":"id"},"values":{"code":"secret"},"verbs":{"open":{"state":"closed","args":["code"]}}})"),0,TEXT("invalid_definition"));
	SQL.Send(TEXT("bad_set"),TEXT(R"({"do":"interaction_register","object":"bad","state":"closed","types":{"lit":"boolean"},"values":{"lit":false},"verbs":{"open":{"state":"closed","set":{"lit":1}}}})"),0,TEXT("invalid_definition"));
	const TCHAR* Registration = TEXT(R"({"do":"interaction_register","object":"vault","kind":"placed","state":"closed","states":["closed","open"],
		"parts":["handle","cover"],"types":{"amount":"integer","lit":"boolean","code":"id"},"values":{"amount":2,"lit":false,"code":"secret"},
		"public":["amount","lit"],"overrides":{"open":{"prompt":"unlock_vault","icon":"key","args":["amount"]}},
		"verbs":{"open":{"state":"closed","part":"handle","hold":3,"next":"open","set":{"amount":0,"lit":true},"cue":"flash"},
			"master":{"part":"handle","state":"closed","hidden":true,"prompt":"hidden_data"}}})");
	SQL.Send(TEXT("register"),Registration);
	SQL.Send(TEXT("duplicate"),Registration,0,TEXT("object_in_use"));
	SQL.Send(TEXT("spawned"),TEXT(R"({"do":"interaction_register","object":"cart","kind":"spawned","parts":["handle"],"state":"new","verbs":{}})"));
	SQL.Send(TEXT("first"),Bind);
	SQL.Send(TEXT("duplicate_bind"),Bind,0,TEXT("stale_binding"));
	const TCHAR* OtherBind = TEXT(R"({"do":"interaction_bind","object":"cart","generation":1,"revision":1,"binding":1,"part":"handle","part_binding":0,"provider":"plate"})");
	SQL.Send(TEXT("provider_taken"),OtherBind,0,TEXT("provider_busy"));
	SQL.Send(TEXT("different_part"),TEXT(R"({"do":"interaction_bind","object":"vault","generation":1,"revision":1,"binding":1,"part":"cover","part_binding":0,"provider":"lid"})"));

	// Trace actual engine collision. The optional provider contract is exercised without loading a gameplay plugin.
	const auto Options = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
	auto* TestWorld = UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Options);
	if (!TestNotNull(TEXT("World"),TestWorld)) return false;
	ON_SCOPE_EXIT { TestWorld->DestroyWorld(false); };
	AActor* Actor = TestWorld->SpawnActor<AActor>();
	auto* Box = NewObject<UBoxComponent>(Actor);
	Actor->SetRootComponent(Box);
	Actor->AddInstanceComponent(Box);
	Box->SetBoxExtent(FVector(25));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Actor->SetActorLocation(FVector(150,0,0));
	const FVector Origin = FVector::ZeroVector;
	FHitResult Hit;
	if (!TestTrue(TEXT("Authority trace"),TestWorld->LineTraceSingleByChannel(Hit,Origin,FVector(300,0,0),ECC_Visibility))) return false;
	Interactions::FEndpoint Endpoint;
	Endpoint.Object=TEXT("vault");
	Endpoint.Part=TEXT("handle");
	Endpoint.Provider=TEXT("plate");
	Endpoint.Generation=Endpoint.Binding=Endpoint.PartBinding=1;
	Endpoint.Shape=Box;
	FJsonObject Args;
	TestTrue(TEXT("Direct host"),Endpoint.Capture(Args,Hit,Origin,130,true));
	TestFalse(TEXT("Too far"),Endpoint.Capture(Args,Hit,Origin,120,true));
	TestFalse(TEXT("No leftover proof"),Bool(Args,TEXT("verified")));
	TestFalse(TEXT("Route denied"),Endpoint.Capture(Args,Hit,Origin,130,false));
	struct FQuery
	{
		bool bServer;
		AActor* Interactor;
		UPrimitiveComponent* HitComponent;
		FHitResult Hit;
	};
	struct FProvider
	{
		AActor* Owner;
		int32 Revision = 0;
		AActor* GetOwner() const { return Owner; }
		int32 GetDefinitionsRevision() const { return Revision; }
		void GatherInteractions(const FQuery&, TArray<FString>& Definitions) const { Definitions.Add(TEXT("open")); }
		void NotifyDefinitionsChanged() { ++Revision; }
	};
	FProvider Provider{Actor};
	FQuery Query{false,TestWorld->SpawnActor<AActor>(),Box,Hit};
	TArray<FString> Definitions;
	const auto Selection = [](const FString& IdValue){ return IdValue == TEXT("open"); };
	TestFalse(TEXT("Client query refused"),Endpoint.Gather(Provider,Query,Definitions,Selection,Args,Origin,130,true));
	Query.bServer=true;
	Query.HitComponent=nullptr;
	TestFalse(TEXT("Stale part refused"),Endpoint.Gather(Provider,Query,Definitions,Selection,Args,Origin,130,true));
	Query.HitComponent=Box;
	if (!TestTrue(TEXT("Host gather"),Endpoint.Gather(Provider,Query,Definitions,Selection,Args,Origin,130,true))) return false;

	Args.SetStringField(TEXT("do"),TEXT("interaction_offers"));
	Args.SetStringField(TEXT("performer"),TEXT("helper"));
	Args.SetStringField(TEXT("assignment"),TEXT("task"));
	SQL.Send(TEXT("unassigned"),*Json(Args),0,TEXT("invalid_evidence"));
	SQL.Send(TEXT("allow"),TEXT(R"({"do":"interaction_delegate","object":"vault","revision":1,"generation":1,"principal":"alice","performer":"helper","assignment":"task","version":0})"));
	const auto First = SQL.Send(TEXT("offers"),*Json(Args));
	const auto View = Parse(First.Output);
	const auto* Hold = Obj(*View,TEXT("hold"));
	if (!TestTrue(TEXT("Public arguments"),Hold && Obj(*Hold,TEXT("args")) && Int(*Obj(*Hold,TEXT("args")),TEXT("amount"))==2 &&
		Str(*Hold,TEXT("prompt"))==TEXT("unlock_vault") && Str(*Hold,TEXT("icon"))==TEXT("key") && !First.Output.Contains(TEXT("secret")) &&
		!First.Output.Contains(TEXT("hidden_data")) && !First.Output.Contains(TEXT("plate")))) return false;

	Interactions::FFocus Focus;
	int32 Detached = 0;
	Focus.Watch([&Detached](){ ++Detached; });
	const uint64 OldTicket = Focus.Request(0);
	Focus.Invalidate();
	const uint64 NewTicket = Focus.Request(0);
	TestFalse(TEXT("Discard stale callback"),Focus.Complete(OldTicket,&*View,0,Provider));
	TestTrue(TEXT("Refresh definitions without moving"),Focus.Complete(NewTicket,&*View,0,Provider));
	TestEqual(TEXT("Changed once"),Provider.Revision,1);
	int32 Queries = 0;
	for (int32 Frame=0;Frame<10000;++Frame) if (Focus.Request(Frame)) ++Queries;
	TestEqual(TEXT("No frame queries"),Queries,0);
	const int64 Deadline = Int(*Hold,TEXT("expires"));
	const uint64 Refresh = Focus.Request(Deadline);
	TestTrue(TEXT("Deadline invalidates control"),Refresh!=0 && Focus.Offers(Deadline)==nullptr);
	Focus.Drop();
	TestFalse(TEXT("Drop discards pending callback"),Focus.Complete(Refresh,&*View,Deadline,Provider));
	TestTrue(TEXT("Detached once"),Detached==1 && !Focus.Request(Deadline+1));

	auto Start = Clone(Args);
	Start->SetStringField(TEXT("do"),TEXT("interaction_begin"));
	Start->SetStringField(TEXT("attempt"),TEXT("first"));
	Start->SetStringField(TEXT("verb"),TEXT("open"));
	Start->SetNumberField(TEXT("revision"),1);
	Start->SetStringField(TEXT("offer"),Str(*Hold,TEXT("offer")));
	SQL.Send(TEXT("begin"),*Json(*Start));
	auto Finish = Clone(*Start);
	Finish->SetStringField(TEXT("do"),TEXT("interaction_commit"));
	Finish->SetNumberField(TEXT("fence"),1);
	Finish->SetBoolField(TEXT("sight"),false);
	SQL.Send(TEXT("sight"),*Json(*Finish),3,TEXT("stale_offer"));
	Finish->SetBoolField(TEXT("sight"),true);
	SQL.Send(TEXT("revoke"),TEXT(R"({"do":"interaction_delegate","object":"vault","revision":1,"generation":1,"principal":"alice","version":1})"),3);
	SQL.Send(TEXT("restore"),TEXT(R"({"do":"interaction_delegate","object":"vault","revision":1,"generation":1,"principal":"alice","performer":"helper","assignment":"task","version":2})"),3);
	// The hold ended with the first change of the assignment.
	SQL.Send(TEXT("stale"),*Json(*Finish),3,TEXT("stale_claim"));
	SQL.Send(TEXT("free"),TEXT(R"({"do":"interaction_cancel","attempt":"first","fence":1})"),3,TEXT("stale_claim"));
	Start->SetStringField(TEXT("attempt"),TEXT("second"));
	SQL.Send(TEXT("stale_token"),*Json(*Start),3,TEXT("stale_offer"));
	const auto Fresh = Parse(SQL.Send(TEXT("refresh"),*Json(Args),3).Output);
	if (!TestNotNull(TEXT("Refreshed hold"),Obj(*Fresh,TEXT("hold")))) return false;
	Start->SetStringField(TEXT("offer"),Str(*Obj(*Fresh,TEXT("hold")),TEXT("offer")));
	SQL.Send(TEXT("retry"),*Json(*Start),3);
	Finish->SetStringField(TEXT("attempt"),TEXT("second"));
	Finish->SetNumberField(TEXT("fence"),2);
	SQL.Send(TEXT("finish"),*Json(*Finish),6);
	const auto Read = TEXT(R"({"do":"interaction_read","object":"vault"})");
	const auto Late = SQL.Send(TEXT("late_observer"),Read,6,TEXT(""),TEXT("bob"));
	const auto State = Parse(Late.Output);
	const auto* Values = Obj(*State,TEXT("values"));
	TestTrue(TEXT("Typed transition and public cue"),Values && Bool(*Values,TEXT("lit")) && Int(*Values,TEXT("amount"),-1)==0 &&
		Str(*State,TEXT("cue"))==TEXT("flash") && !Late.Output.Contains(TEXT("secret")) && !Late.Output.Contains(TEXT("helper")));
	SQL.Send(TEXT("leave"),TEXT(R"({"do":"interaction_bind","object":"vault","generation":1,"binding":1,"revision":2,"part":"handle","part_binding":1})"),6);
	SQL.Send(TEXT("reuse"),OtherBind,6);
	SQL.Send(TEXT("replace"),TEXT(R"({"do":"interaction_bind","object":"vault","generation":1,"binding":1,"revision":2,"part":"handle","part_binding":2,"provider":"replacement"})"),6);
	if (!SQL.Reopen()) return false;
	SQL.Send(TEXT("old_trace"),*Json(Args),7,TEXT("invalid_evidence"));
	const auto Kept = Parse(SQL.Send(TEXT("old_outcome"),TEXT(R"({"do":"interaction_outcome","attempt":"second"})"),7).Output);
	TestTrue(TEXT("A replaced endpoint does not hide the answer from its owner"),Str(*Kept,TEXT("status"))==TEXT("committed") && Str(*Kept,TEXT("result"))==TEXT("open"));
	const auto After = Parse(SQL.Send(TEXT("restored"),Read,7,TEXT(""),TEXT("bob")).Output);
	TestTrue(TEXT("State stays, stale cue goes"),Str(*After,TEXT("state"))==TEXT("open") && !After->HasField(TEXT("cue")));
	return true;
}
#endif
