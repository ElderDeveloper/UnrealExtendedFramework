// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Compiled in the isolated probe only when prepared with -InteractionProvider.
#if WITH_DEV_AUTOMATION_TESTS
#include "ESGInteractionProvider.h"
#include "ESGSQLFixture.h"
#include "Components/BoxComponent.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionProviderComponent.h"
#include "UnrealExtendedGameplay/InteractionSystem/EGInteractionSystemComponent.h"
#include "UnrealExtendedGameplay/InteractionSystem/Interactions/EGInteraction_ProviderEvent.h"
#include "UnrealExtendedGameplay/InteractionSystem/Interactions/EGInteraction_Hold.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESGProbeCollect, "ESGProbe.Choice.Collect");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESGProbePrice, "ESGProbe.Choice.Price");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESGProbeClear, "ESGProbe.Choice.Clear");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESGProbeMain, "ESGProbe.Input.Main");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ESGProbeOther, "ESGProbe.Input.Other");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGGameplayProviderSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.GameplayProviderSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGGameplayProviderSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture SQL(*this);
	if (!SQL.Open()) return false;
	const auto Options = UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
	UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Options);
	if (!TestNotNull(TEXT("World"),TestWorld)) return false;
	ON_SCOPE_EXIT { TestWorld->DestroyWorld(false); };
	auto MakeBox = [TestWorld](double Distance)
	{
		AActor* Actor = TestWorld->SpawnActor<AActor>();
		auto* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Actor->AddInstanceComponent(Box);
		Box->SetBoxExtent(FVector(25));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->RegisterComponent();
		Actor->SetActorLocation(FVector(Distance,0,0));
		return Box;
	};
	auto* Switch = MakeBox(150);
	auto* Target = Switch->GetOwner();
	auto* Provider = NewObject<UEGInteractionProviderComponent>(Target);
	Target->AddInstanceComponent(Provider);
	Provider->bHighlightOnFocus=false;
	Provider->RegisterComponent();
	AActor* Helper = TestWorld->SpawnActor<AActor>();
	auto* System = NewObject<UEGInteractionSystemComponent>(Helper);
	Helper->AddInstanceComponent(System);
	System->RegisterComponent();
	Provider->NotifyFocus(true,Switch);
	const auto AddChoice = [&](FGameplayTag Id, bool bHold)
	{
		FInstancedStruct Entry;
		if (bHold) Entry.InitializeAs<FEGInteractionDef_Hold>().HoldTime=.25f;
		else Entry.InitializeAs<FEGInteractionDefinition>();
		auto& Def = Entry.GetMutable<FEGInteractionDefinition>();
		Def.Id=Id;
		Def.InputTag=TAG_ESGProbeMain;
		Def.PartComponent=Switch->GetFName();
		Def.InteractionClass=bHold ? UEGInteraction_Hold::StaticClass() : UEGInteraction_ProviderEvent::StaticClass();
		Provider->AddDefinition(Entry);
	};
	AddChoice(TAG_ESGProbeCollect,false);
	AddChoice(TAG_ESGProbeClear,true);

	Interactions::FEndpoint Endpoint;
	Endpoint.Object=TEXT("machine");
	Endpoint.Part=TEXT("coin");
	Endpoint.Provider=TEXT("plate");
	Endpoint.Generation=Endpoint.Binding=Endpoint.PartBinding=1;
	Endpoint.Shape=Switch;
	FEGInteractionQuery Query;
	Query.Interactor=Helper;
	Query.System=System;
	TArray<FInstancedStruct> Definitions;
	FJsonObject Evidence;
	int32 Revision = Provider->GetDefinitionsRevision();
	const auto Trace = [&](FGameplayTag Choice, FGameplayTag Slot=TAG_ESGProbeMain, double Reach=200.)
	{
		return Endpoint.TraceChoice<FEGInteractionDefinition>(*Provider, Query, Definitions, Choice, Slot, Revision, Evidence, Reach, true);
	};
	TestFalse(TEXT("Client cannot supply hit"),Trace(TAG_ESGProbeCollect));
	Query.bServer=true;
	TestFalse(TEXT("Short reach"),Trace(TAG_ESGProbeCollect,TAG_ESGProbeMain,120));
	TestFalse(TEXT("Wrong input"),Trace(TAG_ESGProbeCollect,TAG_ESGProbeOther));
	if (!TestTrue(TEXT("Host offers both gestures"),Trace(TAG_ESGProbeCollect) && Trace(TAG_ESGProbeClear) && Definitions.Num()==2)) return false;
	FJsonObject Direct;
	TestTrue(TEXT("Direct evidence matches provider"),Endpoint.Capture(Direct,Query.Hit,FVector::ZeroVector,200,true) && Json(Direct)==Json(Evidence));
	auto* Barrier=MakeBox(65);
	TestFalse(TEXT("Retained hit cannot beat an intervening blocker"),Trace(TAG_ESGProbeCollect));
	TestFalse(TEXT("Stale proof cleared"),Bool(Evidence,TEXT("verified")));
	Barrier->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Provider->SetDefinitionEnabled(TAG_ESGProbeClear,false);
	TestFalse(TEXT("Old provider revision"),Trace(TAG_ESGProbeCollect));
	Revision=Provider->GetDefinitionsRevision();
	TestFalse(TEXT("Disabled definition"),Trace(TAG_ESGProbeClear));
	Provider->SetDefinitionEnabled(TAG_ESGProbeClear,true);
	Revision=Provider->GetDefinitionsRevision();
	if (!TestTrue(TEXT("Fresh hold"),Trace(TAG_ESGProbeClear))) return false;
	SQL.Send(TEXT("register"),TEXT(R"({"do":"interaction_register","object":"machine","kind":"placed","state":"stocked",
		"parts":["coin"],"audience":{"alice":"owner"},"verbs":{
			"collect":{"role":"owner","slot":"main","part":"coin","state":"stocked","next":"empty"},
			"price":{"role":"owner","slot":"main","part":"coin","state":"empty","next":"stocked"},
			"clear":{"role":"owner","slot":"main","part":"coin","state":"stocked","hold":250,"next":"cleared"}}})"));
	SQL.Send(TEXT("bind"),TEXT(R"({"do":"interaction_bind","object":"machine","generation":1,"revision":1,"binding":1,"part":"coin","part_binding":0,"provider":"plate"})"));
	Evidence.SetStringField(TEXT("do"),TEXT("interaction_offers"));
	Evidence.SetStringField(TEXT("slot"),TEXT("main"));
	Evidence.SetStringField(TEXT("performer"),TEXT("helper"));
	Evidence.SetStringField(TEXT("assignment"),TEXT("task"));
	SQL.Send(TEXT("missing"),*Json(Evidence),0,TEXT("invalid_evidence"));
	SQL.Send(TEXT("grant"),TEXT(R"({"do":"interaction_delegate","object":"machine","revision":1,"generation":1,"principal":"alice","performer":"helper","assignment":"task","version":0})"));
	SQL.Send(TEXT("performer_alone"),*Json(Evidence),0,TEXT("unknown_object"),TEXT("helper"));
	auto View=Parse(SQL.Send(TEXT("offers"),*Json(Evidence)).Output);
	Interactions::FFocus Focus;
	Focus.Watch([](){});
	if (!TestTrue(TEXT("Focus reply"),Focus.Complete(Focus.Request(0),&*View,0,*Provider))) return false;
	TestFalse(TEXT("Definition change supersedes local choice"),Trace(TAG_ESGProbeClear));
	Revision=Provider->GetDefinitionsRevision();
	const auto* Tap=Obj(*View,TEXT("tap"));
	const auto* Hold=Obj(*View,TEXT("hold"));
	if (!TestTrue(TEXT("Two SQL choices"),Tap && Hold && Str(*Tap,TEXT("verb"))==TEXT("collect") && Int(*Hold,TEXT("duration"))==250)) return false;
	auto Input = Clone(Evidence);
	Input->SetStringField(TEXT("do"),TEXT("interaction_input"));
	Input->SetStringField(TEXT("tap"),TEXT("collect"));
	Input->SetStringField(TEXT("hold"),TEXT("clear"));
	Input->SetStringField(TEXT("tap_offer"),Str(*Tap,TEXT("offer")));
	Input->SetStringField(TEXT("hold_offer"),Str(*Hold,TEXT("offer")));
	Input->SetNumberField(TEXT("revision"),1);
	auto Edge = [&](const TCHAR* Key, const TCHAR* Activation, const TCHAR* Name, int64 Now, const TCHAR* Failure=TEXT(""))
	{
		if (!TestTrue(TEXT("Current authority evidence"),Trace(TAG_ESGProbeClear) && Trace(TAG_ESGProbeCollect))) return;
		for (const auto& Pair : Evidence.Values) if (Pair.Key!=TEXT("do")) Input->SetField(Pair.Key,Pair.Value);
		Input->SetStringField(TEXT("activation"),Activation);
		Input->SetStringField(TEXT("edge"),Name);
		SQL.Send(Key,*Json(*Input),Now,Failure);
	};
	Edge(TEXT("down"),TEXT("first"),TEXT("press"),0);
	Edge(TEXT("early"),TEXT("first"),TEXT("timer"),249,TEXT("hold_incomplete"));
	Edge(TEXT("abort"),TEXT("first"),TEXT("cancel"),249);
	Edge(TEXT("cancelled"),TEXT("first"),TEXT("release"),250,TEXT("closed_input"));
	Edge(TEXT("new_press"),TEXT("second"),TEXT("press"),250);
	if (!SQL.Reopen()) return false;
	Edge(TEXT("tap"),TEXT("second"),TEXT("release"),499);
	Edge(TEXT("late_timer"),TEXT("second"),TEXT("timer"),500,TEXT("closed_input"));
	Edge(TEXT("superseded"),TEXT("third"),TEXT("press"),500,TEXT("stale_offer"));
	Focus.Invalidate();
	auto Empty=Parse(SQL.Send(TEXT("changed"),*Json(Evidence),500).Output);
	const auto* Price=Obj(*Empty,TEXT("tap"));
	if (!TestTrue(TEXT("Tap wins at 249 ms"),Price && Str(*Price,TEXT("verb"))==TEXT("price") && !Obj(*Empty,TEXT("hold")))) return false;
	Provider->RemoveDefinition(TAG_ESGProbeCollect);
	Provider->RemoveDefinition(TAG_ESGProbeClear);
	AddChoice(TAG_ESGProbePrice,false);
	TestTrue(TEXT("Same focus receives changed action"),Focus.Complete(Focus.Request(500),&*Empty,500,*Provider));
	Revision=Provider->GetDefinitionsRevision();
	TestTrue(TEXT("Price replaces collect in place"),Trace(TAG_ESGProbePrice) && !Trace(TAG_ESGProbeCollect));
	if (!Trace(TAG_ESGProbePrice)) return false;
	auto PriceInput=Clone(Evidence);
	PriceInput->SetStringField(TEXT("do"),TEXT("interaction_input"));
	PriceInput->SetStringField(TEXT("activation"),TEXT("price_one"));
	PriceInput->SetStringField(TEXT("edge"),TEXT("press"));
	PriceInput->SetStringField(TEXT("tap"),TEXT("price"));
	PriceInput->SetStringField(TEXT("tap_offer"),Str(*Price,TEXT("offer")));
	PriceInput->SetNumberField(TEXT("revision"),2);
	SQL.Send(TEXT("price"),*Json(*PriceInput),500);
	Focus.Invalidate();
	View=Parse(SQL.Send(TEXT("refill"),*Json(Evidence),500).Output);
	Provider->RemoveDefinition(TAG_ESGProbePrice);
	AddChoice(TAG_ESGProbeCollect,false);
	AddChoice(TAG_ESGProbeClear,true);
	Focus.Complete(Focus.Request(500),&*View,500,*Provider);
	Revision=Provider->GetDefinitionsRevision();
	Tap=Obj(*View,TEXT("tap"));
	Hold=Obj(*View,TEXT("hold"));
	if (!TestTrue(TEXT("Tap-only press restocks once"),Tap && Hold && Int(*View,TEXT("revision"))==3)) return false;
	Input->SetStringField(TEXT("tap_offer"),Str(*Tap,TEXT("offer")));
	Input->SetStringField(TEXT("hold_offer"),Str(*Hold,TEXT("offer")));
	Input->SetNumberField(TEXT("revision"),3);
	Edge(TEXT("press_hold"),TEXT("fourth"),TEXT("press"),500);
	Edge(TEXT("timer_equal"),TEXT("fourth"),TEXT("timer"),750);
	Edge(TEXT("release_equal"),TEXT("fourth"),TEXT("release"),750,TEXT("closed_input"));
	const auto Final=Parse(SQL.Send(TEXT("final"),TEXT(R"({"do":"interaction_read","object":"machine"})"),750).Output);
	TestTrue(TEXT("Hold alone wins at equality"),Str(*Final,TEXT("state"))==TEXT("cleared") && Int(*Final,TEXT("revision"))==4);
	Provider->NotifyFocus(false,Switch);
	Focus.Drop();
	return true;
}
#endif
