// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemPlans.h"
#include "ESGItemRequests.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemBlueprintPlans,"UnrealExtendedSQLGameplay.Items.BlueprintPlansSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemBlueprintPlans::RunTest(const FString&)
{
	using namespace ESG;
	using P=UESGItemPlans;
	for (const auto* Function : {TEXT("GiveItems"),
		TEXT("MoveStacks"),
		TEXT("CheckItemMoves"),
		TEXT("PreviewTransfer"),
		TEXT("PlannedTransfer"),
		TEXT("TakeItems"),
		TEXT("QuoteItems"),
		TEXT("ChangeStack"),
		TEXT("LockStack"),
		TEXT("TidyContainer"),
		TEXT("ReserveStacks"),
		TEXT("ReleaseStacks"),
		TEXT("PinStack"),
		TEXT("AddContainer"),
		TEXT("ResizeContainer"),
		TEXT("RemoveContainer"),
		TEXT("ExpireStack"),
		TEXT("UseStack"),
		TEXT("InspectStack"),
		TEXT("CountItems"),
		TEXT("ItemRoom"),
		TEXT("ItemTagged"),
		TEXT("ItemWeight"),
		TEXT("ItemGives"),
		TEXT("ItemOperation"),
		TEXT("ItemBatch"),
		TEXT("PreviewTidy"),
		TEXT("ApplyItemQuote"),
		TEXT("WithItemAccess"),
		TEXT("ReadItemReply")})
	{
		const auto* Factory=P::StaticClass()->FindFunctionByName(FName(Function));
		TestTrue(Function,Factory && Factory->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	const FString Bag=TEXT("bag"), Chest=TEXT("chest"), Alice=TEXT("alice"), Ore=TEXT("ore"), Stack=TEXT("lot");
	const auto Receipt=[](const FESGResult& Result)
	{
		FESGReceipt Answer;
		Answer.Accepted=Result.bAccepted;
		Answer.Output=Result.Output;
		return Answer;
	};
	auto Read=[&](const TCHAR* ID, const FString& Body, int64 Now=0)
	{
		FESGItemAnswer Answer;
		TestTrue(ID,P::ReadItemReply(Receipt(T.Send(ID,*Body,Now)),Answer));
		return Answer;
	};
	const auto Define=TEXT("item_define");
	const auto Setup=P::ItemBatch({
		P::ItemOperation(Define,TEXT(R"({"item":"ore","max_stack":10,"weight":2,"tags":["material"]})")),
		P::AddContainer(Bag,Alice,{},8,4,{}),
		P::AddContainer(Chest,Alice,{},4,0,{}),
		P::GiveItems(Ore,Bag,4,Stack,{})});
	if (!T.Send(TEXT("seed"),*Setup).bAccepted) return false;
	TestEqual(TEXT("Full grant"),Read(TEXT("all"),P::CountItems(Bag,Ore)).Available,int64(4));
	TestEqual(TEXT("Weight"),Read(TEXT("weight"),P::ItemWeight(Bag)).Weight,8.);
	TestTrue(TEXT("Free cells"),Read(TEXT("space"),P::ItemRoom(Bag,Ore)).Count>=6);
	TestTrue(TEXT("Tag"),Read(TEXT("tags"),P::ItemTagged(Bag,TEXT("material"))).Value);
	TestEqual(TEXT("No grants"),Read(TEXT("grants"),P::ItemGives(Alice,Stack,{})).Count,int64(0));
	const auto Inspect=P::InspectStack(Stack);
	T.Send(TEXT("quality"),*P::ChangeStack(Stack,Read(TEXT("initial"),Inspect).Revision,5));
	auto Changed=Read(TEXT("edited"),Inspect);
	TestEqual(TEXT("Changed quality"),Changed.Quality,5.);
	T.Send(TEXT("lock"),*P::LockStack(Stack,Changed.Revision,true));
	auto Locked=Read(TEXT("locked"),Inspect);
	TestTrue(TEXT("Locked"),Locked.Locked);
	T.Send(TEXT("unlock"),*P::LockStack(Stack,Locked.Revision,false));
	T.Send(TEXT("pin"),*P::PinStack(Alice,TEXT("main"),Stack,Read(TEXT("free"),Inspect).Revision));
	T.Send(TEXT("unpin"),*P::PinStack(Alice,TEXT("main"),{},0));
	auto Observed=Read(TEXT("before"),Inspect);
	FESGItemMove Move;
	Move.Stack=Stack;
	Move.Revision=Observed.Revision;
	Move.Birth=Observed.Birth;
	Move.Custody=Observed.Custody;
	Move.From=Bag;
	Move.To=Chest;
	TestTrue(TEXT("No duplicate debits"),P::MoveStacks({Move,Move}).IsEmpty());
	int32 FailingLine=INDEX_NONE;
	FString Reason;
	TestTrue(TEXT("Failing duplicate line"),!P::CheckItemMoves({Move,Move},FailingLine,Reason) &&
		FailingLine==1 && Reason==TEXT("duplicate_stack"));
	auto Part=Move;
	Part.Count=1;
	TestTrue(TEXT("A part and then the rest"),!P::MoveStacks({Part,Move}).IsEmpty());
	TestTrue(TEXT("Missing destination slot"),P::PreviewTransfer(EESGItemGesture::Drag,Move,{}).IsEmpty());
	TestTrue(TEXT("No reach"),P::WithItemAccess(P::MoveStacks({Move}),false,{}).IsEmpty());
	TMap<FString,int64> Lease;
	Lease.Add(Chest,2);
	const FString WithLease=P::WithItemAccess(P::MoveStacks({Move}),true,Lease);
	Lease.Add(Chest,3);
	TestTrue(TEXT("No lease replacement"),!WithLease.IsEmpty() && P::WithItemAccess(WithLease,true,Lease).IsEmpty());
	FESGRequest Request;
	Request.Scope=TEXT("test_world");
	Request.Issuer=Alice;
	Request.Request=TEXT("preview");
	Request.Input=P::PreviewTransfer(EESGItemGesture::Quick,Move,{});
	Request.bPreview=true;
	auto Preview=Receipt(T.Run(Request));
	auto Transfer=P::PlannedTransfer(Preview);
	if (!TestFalse(TEXT("Fenced plan"),Transfer.IsEmpty())) return false;
	FESGItemAnswer Trace;
	TestTrue(TEXT("Placement and weight changes"),P::ReadItemReply(Preview,Trace) && Trace.Transfers.Num()==1 &&
		Trace.Transfers[0].Count==4 && Trace.Transfers[0].Cells.Num()==1 &&
		Trace.WeightChanges.FindRef(Bag)==-8 && Trace.WeightChanges.FindRef(Chest)==8);
	TestEqual(TEXT("Preview did not move"),Read(TEXT("still"),Inspect).Container,Bag);
	T.Send(TEXT("commit"),*Transfer);
	if (!T.Reopen()) return false;
	TestTrue(TEXT("Reopen preserves receipt"),T.Send(TEXT("commit"),*Transfer).bReplay);
	T.Send(TEXT("stale"),*Transfer,0,TEXT("moved_on"));
	auto Arrived=Read(TEXT("after"),Inspect);
	TestEqual(TEXT("Destination"),Arrived.Container,Chest);
	Move.From=Chest;
	Move.To=Bag;
	Move.Revision=Arrived.Revision;
	Move.Custody=Arrived.Custody;
	T.Send(TEXT("back"),*P::MoveStacks({Move}));
	T.Send(TEXT("resize"),*P::ResizeContainer(Chest,6));
	T.Send(TEXT("remove"),*P::RemoveContainer(Chest));
	FESGItemNeed Need;
	Need.Item=Ore;
	Need.Count=2;
	Need.MatchQuality=true;
	Need.Quality=5;
	auto Quote=Receipt(T.Send(TEXT("quote"),*P::QuoteItems({Bag},{Need})));
	const FString Bill=P::TakeItems({Bag},{Need});
	const auto Hold=Read(TEXT("reserve"),P::ApplyItemQuote(P::ReserveStacks(TEXT("order"),{Bag},{Need},100),Quote));
	TestEqual(TEXT("Reserved quantity"),Read(TEXT("held"),P::CountItems(Bag,Ore)).Reserved,int64(2));
	T.Send(TEXT("release"),*P::ReleaseStacks(TEXT("order"),Hold.Generation));
	T.Send(TEXT("changed"),*P::ApplyItemQuote(Bill,Quote),0,TEXT("stale_selection"));
	T.Send(TEXT("pay"),*Bill);
	Request.Request=TEXT("tidy_preview");
	Request.Input=P::PreviewTidy(Bag,EESGItemSort::Quality);
	TestFalse(TEXT("Tidy preview"),P::PlannedTransfer(Receipt(T.Run(Request))).IsEmpty());
	T.Send(TEXT("tidy"),*P::TidyContainer(Bag,EESGItemSort::Quality));
	TestEqual(TEXT("Balance"),Read(TEXT("balance"),P::CountItems(Bag,Ore)).Available,int64(2));
	const FString Pear=TEXT("pear"), Fruit=TEXT("fruit"), Snack=TEXT("snack");
	T.Send(TEXT("food"),*P::ItemBatch({
		P::ItemOperation(Define,TEXT(R"({"item":"pear","lasts":10,"use":[{"do":"rule_change","key":"credit","amount":1}]})")),
		P::GiveItems(Pear,Bag,1,Fruit,{}),P::GiveItems(Pear,Bag,1,Snack,{})}));
	T.Send(TEXT("eat"),*P::UseStack(Bag,Snack,Read(TEXT("snack"),P::InspectStack(Snack)).Revision));
	auto Due=Read(TEXT("due"),P::InspectStack(Fruit));
	T.Send(TEXT("expire"),*P::ExpireStack(Fruit,Due.Birth,Due.Custody,Due.Expires),10);
	TestEqual(TEXT("One consumed and one expired"),Read(TEXT("none"),P::CountItems(Bag,Pear),10).Count,int64(0));
	TestTrue(TEXT("Another module"),P::ItemOperation(TEXT("rule_change"),TEXT("{}")).IsEmpty());
	TestTrue(TEXT("Invalid step poisons batch"),P::ItemBatch({Inspect,P::GiveItems(Ore,Bag,0,Stack,{})}).IsEmpty());
	TestFalse(TEXT("Guest has no trusted answer"),P::ReadItemReply({},Due));
	TestTrue(TEXT("Never retain prior output"),Due.Stack.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemControllerButtons,"UnrealExtendedSQLGameplay.Items.ControllerButtonsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemControllerButtons::RunTest(const FString&)
{
	using namespace ESG;
	using P=UESGItemPlans;
	using S=EESGItemRequestState;
	EFTest::FScopedGameInstance Game;
	auto* Owner=Game.GetSubsystem<UESQLSubsystem>();
	Tests::FSQLFixture T(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId=T.Profile.Id;
	auto& Release=Plan.Releases.AddDefaulted_GetRef();
	Release.Version=1;
	Release.Schema=Schema();
	T.Profile.bManagedWorld=true;
	T.Profile.OpenMode=EESQLOpenMode::OpenExisting;
	T.Profile.InitialSchema.Reset();
	FESQLUpgradeReport Report;
	if (!TestTrue(TEXT("Prepare"),FESQLWorld::Prepare(Plan,{},T.Profile.Path,Report).IsSuccess()) ||
		!TestTrue(TEXT("Open"),Owner && Owner->OpenSession(T.Profile,T.Db).IsSuccess())) return false;
	FString Error;
	ON_SCOPE_EXIT { if (T.Db) { T.Db.Reset(); Owner->CloseProfile(T.Profile.Id,Error); } };
	auto* World=Game.GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* Player=World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Controller"),Player)) return false;
	Player->SetAsLocalPlayerController();
	auto* Channel=NewObject<UESGIntentComponent>(Player);
	Channel->RegisterComponent();
	auto* Buttons=NewObject<UESGItemRequests>(Player);
	Buttons->RegisterComponent();
	for (const auto* Function : {TEXT("SendItemRequest"),TEXT("RetryItemRequest"),TEXT("CanSendItemRequest"),TEXT("ItemRequestState")})
	{
		const auto* Node=UESGItemRequests::StaticClass()->FindFunctionByName(FName(Function));
		TestTrue(Function,Node && Node->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	const FString Bag=TEXT("bag"), Alice=TEXT("alice"), Ore=TEXT("ore"), Button=TEXT("claim"), Scope=TEXT("test_world");
	auto Setup=T.Send(TEXT("setup"),*P::ItemBatch({P::ItemOperation(TEXT("item_define"),TEXT(R"({"item":"ore"})")),P::AddContainer(Bag,Alice,{},8,0,{})}));
	if (!Setup.bAccepted) return false;
	TArray<FESGReceipt> Answers;
	TArray<FGuid> IDs;
	int32 Pending=0, Invocations=0;
	Buttons->OnNativeChanged.AddLambda([&](const FString& Key, FGuid ID, S State, const FESGReceipt& Receipt)
	{
		TestEqual(TEXT("Button identity"),Key,Button);
		if (State==S::Pending) ++Pending;
		else { IDs.Add(ID); Answers.Add(Receipt); }
	});
	ON_SCOPE_EXIT { Channel->NativePolicy.Unbind(); Buttons->OnNativeChanged.Clear(); };
	FESGIntent Offer;
	Offer.Verb=Button;
	Offer.Target=TEXT("reward");
	Offer.OfferedRevision=Setup.Revision;
	Offer.RequestId=FGuid::NewGuid();
	TestFalse(TEXT("Unbound"),Buttons->SendItemRequest(Button,Offer));
	if (!TestTrue(TEXT("Bound"),Channel->BindGameplayPlayer(T.Profile.Id,Scope,Alice))) return false;
	Channel->NativePolicy.BindLambda([&](const FString& Actor,const FString& Area,const FESGIntent& Request)->FString
	{
		++Invocations;
		if (Actor!=Alice || Area!=Scope || Request.Verb!=Button || Request.Target!=TEXT("reward") ||
			Request.Version!=1 || Request.Selection!=0) return {};
		return P::GiveItems(Ore,Bag,1,TEXT("prize"),{});
	});
	FGuid ID;
	if (!TestTrue(TEXT("Sent"),Buttons->SendItemRequest(Button,Offer))) return false;
	TestTrue(TEXT("Pending"),Buttons->ItemRequestState(Button,ID)==S::Pending && ID==Offer.RequestId && Pending==1);
	TestFalse(TEXT("Button blocked"),Buttons->CanSendItemRequest(Button));
	TestFalse(TEXT("No second button with this GUID"),Buttons->SendItemRequest(TEXT("other"),Offer));
	auto Other=Offer;
	Other.RequestId=FGuid::NewGuid();
	TestFalse(TEXT("No new GUID for this button"),Buttons->SendItemRequest(Button,Other));
	TestFalse(TEXT("No retry in flight"),Buttons->RetryItemRequest(Button));
	T.Drain();
	if (!TestTrue(TEXT("Public terminal answer"),Answers.Num()==1 && Answers[0].Accepted && Answers[0].Terminal &&
		Answers[0].Output.IsEmpty() && IDs[0]==Offer.RequestId && Buttons->CanSendItemRequest(Button))) return false;
	TestTrue(TEXT("Replay send"),Buttons->SendItemRequest(Button,Offer));
	T.Drain();
	TestTrue(TEXT("Replay only"),Answers.Num()==2 && Answers.Last().Replay && Invocations==1);
	auto Count=T.Send(TEXT("check"),*P::CountItems(Bag,Ore),T.Db->GetWorldTimeUs()/1000);
	TestEqual(TEXT("One grant"),Int(*Parse(Count.Output),TEXT("count")),int64(1));
	Other.OfferedRevision=Count.Revision;
	Other.Target=TEXT("unknown");
	TestTrue(TEXT("Unknown offered target"),Buttons->SendItemRequest(Button,Other));
	T.Drain();
	TestTrue(TEXT("Private refusal"),Answers.Num()==3 && !Answers.Last().Accepted && Answers.Last().Terminal &&
		Answers.Last().Reason==TEXT("refused") && Answers.Last().Output.IsEmpty());
	Other.RequestId=FGuid::NewGuid();
	TestTrue(TEXT("Revocable"),Buttons->SendItemRequest(Button,Other));
	Channel->BindGameplayPlayer(T.Profile.Id,Scope,{});
	T.Drain();
	TestTrue(TEXT("Detached once"),Answers.Num()==4 && Answers.Last().Reason==TEXT("outcome_unknown") &&
		!Answers.Last().Terminal && Buttons->ItemRequestState(Button,ID)==S::Ready && !ID.IsValid());
	if (!TestTrue(TEXT("Rebound"),Channel->BindGameplayPlayer(T.Profile.Id,Scope,Alice))) return false;
	T.Db.Reset();
	if (!TestTrue(TEXT("Close prior to dispatch"),Owner->CloseProfile(T.Profile.Id,Error))) return false;
	Other.RequestId=FGuid::NewGuid();
	TestTrue(TEXT("Synchronous unavailable"),Buttons->SendItemRequest(Button,Other));
	TestTrue(TEXT("Retry only"),Answers.Num()==5 && Answers.Last().Reason==TEXT("unavailable") &&
		Buttons->ItemRequestState(Button,ID)==S::Retry && ID==Other.RequestId && !Buttons->CanSendItemRequest(Button));
	TestTrue(TEXT("Retry identical intent"),Buttons->RetryItemRequest(Button));
	TestTrue(TEXT("Same operation"),Answers.Num()==6 && IDs.Last()==Other.RequestId && !Answers.Last().Terminal);
	Channel->BindGameplayPlayer(T.Profile.Id,Scope,{});
	TestTrue(TEXT("Retry discarded"),Buttons->ItemRequestState(Button,ID)==S::Ready && !Buttons->RetryItemRequest(Button));
	return true;
}
#endif
