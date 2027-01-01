// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimBudget.h"
#include "EAnimCadence.h"
#include "Misc/FileHelper.h"
#include "EAnimScheduler.h"
#include "EAnimProviders.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "EAnimMessages.h"
#endif

namespace EAnimTests
{
	static UEAnimMotionProgram* MakeProgram()
	{
		auto* Program = NewObject<UEAnimMotionProgram>();
		Program->Bank = NewObject<UEAnimMotionBank>();
		FString Error;
		if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(), *Program->Bank, true, Error)) return nullptr;
		if (!Program->PopulateFromBank()) return nullptr;
		auto& Rule = Program->Rules.AddDefaulted_GetRef();
		Rule.Id = TEXT("reach_on_hit");
		Rule.Trigger = TEXT("hit");
		Rule.From = Program->Entry;
		Rule.To = TEXT("reach");
		auto& Cue = Program->Cues.AddDefaulted_GetRef();
		Cue.Id = TEXT("hold");
		Cue.State = Rule.To;
		Cue.Time = 0.4;
		Cue.End = 0.55;
		Cue.bWindow = true;
		Cue.Claim = TEXT("tool");
		return Program;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimCueSwitchTest, "UnrealExtendedAnimation.Runtime.CueSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimCueSwitchTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(EAnimTests::MakeProgram());
	if (!Program) return false;
	auto& Cue = Program->Cues.AddDefaulted_GetRef();
	Cue.Id = "command";
	Cue.Trigger = "hit";
	Cue.Time = .2;
	Cue.State = Program->Entry;
	Cue.bEnabled = false;
	FEAnimPlayback Player;
	if (!TestTrue(TEXT("Bind with trigger disabled"),Player.Bind(Program.Get()).bSuccess && Player.Start(NAME_None))) return false;
	TestTrue(TEXT("Disabled cue does not schedule a wake"),FMath::IsNearlyEqual(Player.NextWake(),.5,1.e-8));
	Player.Advance(.1);
	Cue.bEnabled = true;
	TestTrue(TEXT("Enabled cue schedules its pending crossing"),FMath::IsNearlyEqual(Player.NextWake(),.1,1.e-8));
	Player.Advance(.12);
	TestEqual(TEXT("Re-enabling after bind restores the trigger"),Player.CurrentState(),FName("reach"));
	if (!TestTrue(TEXT("Restart"),Player.Start(NAME_None))) return false;
	Cue.bEnabled = false;
	Player.Advance(.3);
	TestEqual(TEXT("Disabling while bound suppresses the trigger"),Player.CurrentState(),Program->Entry);
	return true;
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimMessageTest, "UnrealExtendedAnimation.Runtime.Messages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimMessageTest::RunTest(const FString&)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(EAnimTests::MakeProgram());
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !Program || !Game.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	auto* Runtime = Game.GetWorld()->GetSubsystem<UEAnimSubsystem>();
	if (!Runtime) return false;
	FEFResult Result;
	const auto Handle = Runtime->Acquire(Program.Get(), EEAnimDriver::Program, Result);
	if (!TestTrue(*Result.ToString(), Handle.IsSet())) return false;
	TArray<FEAnimStartedMessage> Starts;
	auto Start = Bus->RegisterListener<FEAnimStartedMessage>(EAnimMessages::Started,
		[&](FGameplayTag, const FEAnimStartedMessage& Message) { Starts.Add(Message); });
	const auto First = Runtime->Play(Handle, TEXT("reach"));
	FEAnimToken Second;
	TArray<FEAnimMarkerMessage> Markers;
	TArray<FEAnimTerminalMessage> Terminals;
	auto Terminal = Bus->RegisterListener<FEAnimTerminalMessage>(EAnimMessages::Terminal,
		[&](FGameplayTag, const FEAnimTerminalMessage& Message) { Terminals.Add(Message); });
	auto Marker = Bus->RegisterListener<FEAnimMarkerMessage>(EAnimMessages::Marker,
		[&](FGameplayTag, const FEAnimMarkerMessage& Message)
		{
			Markers.Add(Message);
			if (Markers.Num() == 1) Second = Runtime->Play(Handle, TEXT("move"));
		});
	// Reach crosses hold-open, contact and hold-close in this one step.
	TestTrue(TEXT("Advance past all markers"), Runtime->Advance(Handle, 1.1));
	TestTrue(TEXT("Only the first marker from the replaced playback"), Markers.Num() == 1 &&
		Markers[0].Token == First && Markers[0].Marker.Id == FName(TEXT("hold")) &&
		Markers[0].Marker.Kind == EEAnimBoundary::Open);
	TestTrue(TEXT("Replacement cancelled the first token exactly once"), Terminals.Num() == 1 &&
		Terminals[0].Token == First && Terminals[0].Result.IsCancelled());
	TestTrue(TEXT("New serial still running in the same slot"), Second.Handle == Handle && Second.Serial != First.Serial &&
		!Runtime->Stop(First) && Runtime->Stop(Second));
	TestTrue(TEXT("One terminal for the new serial"), Terminals.Num() == 2 && Terminals[1].Token == Second);
	TestTrue(TEXT("One start per accepted serial"), Starts.Num() == 2 &&
		Starts[0].Token == First && Starts[0].State == FName(TEXT("reach")) &&
		Starts[1].Token == Second && Starts[1].State == FName(TEXT("move")));
	Start.Unregister();
	auto StopAtStart = Bus->RegisterListener<FEAnimStartedMessage>(EAnimMessages::Started,
		[&](FGameplayTag, const FEAnimStartedMessage& Message) { Runtime->Stop(Message.Token); });
	const FEAnimToken Third = Runtime->Play(Handle, TEXT("reach"));
	TestTrue(TEXT("A start listener can retire its token before initial markers"), Terminals.Num() == 3 &&
		Terminals[2].Token == Third && Markers.Num() == 1 && !Runtime->Stop(Third));
	StopAtStart.Unregister();
	Marker.Unregister();
	Terminal.Unregister();
	Runtime->Release(Handle);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimLifetimeTest, "UnrealExtendedAnimation.Runtime.Lifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimLifetimeTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(EAnimTests::MakeProgram());
	if (!Program) return false;
	EFTest::FScopedGameInstance World;
	auto* Runtime = World.GetWorld()->GetSubsystem<UEAnimSubsystem>();
	if (!TestNotNull(TEXT("World runtime"), Runtime)) return false;
	FEFResult Result;
	auto H = Runtime->Acquire(Program.Get(), EEAnimDriver::Program, Result);
	if (!TestTrue(*Result.ToString(), H.IsSet())) return false;
	int32 Replies = 0;
	int32 Fired = 0;
	const auto First = Runtime->PlayWithReply(H, TEXT("reach"), [&](const auto& R){ ++Replies; TestTrue(TEXT("Cancelled"), R.IsCancelled()); });
	TestEqual(TEXT("Start is not a completion"), Replies, 0);
	TestTrue(TEXT("Pause"), Runtime->Pause(First,true));
	TestTrue(TEXT("Step while paused"), Runtime->Advance(H,1));
	TestEqual(TEXT("Clock held"), Runtime->Inspect(H)->Time(), 0.);
	TestTrue(TEXT("Resume"), Runtime->Pause(First,false));
	TestTrue(TEXT("Seek"), Runtime->Seek(First,0.41));
	TestTrue(TEXT("Claim rebuilt"), Runtime->Inspect(H)->Claims.Contains(TEXT("tool")));
	FTransform Socket;
	TestTrue(TEXT("Synchronous socket"), Runtime->QuerySocket(H,TEXT("tool"),Socket));
	Runtime->OnEvent.AddLambda([&](FEAnimToken Token, const FEAnimEvent& Event)
	{
		++Fired;
		TestEqual(TEXT("Contact first after seek"), Event.Id, FName("contact"));
		Runtime->Release(Token.Handle);
	});
	Runtime->Advance(H,1);
	TestEqual(TEXT("No events after callback teardown"), Fired, 1);
	TestEqual(TEXT("One terminal"), Replies, 1);
	Runtime->OnEvent.Clear();
	const auto New = Runtime->Acquire(Program.Get(), EEAnimDriver::Program, Result);
	TestEqual(TEXT("Slot reused"), New.Slot, H.Slot);
	TestFalse(TEXT("Generation changed"), H == New);
	TestFalse(TEXT("No stale cancel"), Runtime->Stop(First));
	TestFalse(TEXT("No stale release"), Runtime->Release(H));
	TestFalse(TEXT("One driver"), Runtime->AdvanceComponent(New,1));
	auto T = Runtime->PlayWithReply(New, TEXT("reach"), [&](const auto& R){ ++Replies; TestTrue(TEXT("Completed"),R.bSuccess); });
	Runtime->Advance(New,1.1);
	TestFalse(TEXT("Already complete"), Runtime->Stop(T));
	TestEqual(TEXT("One success terminal"), Replies, 2);
	const int64 Inline = Runtime->Preload(Program.Get(), [&](const auto& R){ ++Replies; TestTrue(TEXT("Inline"),R.bSuccess); });
	TestEqual(TEXT("Strong hold"), Runtime->Loaded(Inline),Program.Get());
	TestTrue(TEXT("Release preload"),Runtime->CancelPreload(Inline));
	TestEqual(TEXT("Inline once"),Replies,3);
	{
		EFTest::FScopedGameInstance Other;
		auto* Peer = Other.GetWorld()->GetSubsystem<UEAnimSubsystem>();
		if (!TestNotNull(TEXT("Second world"),Peer)) return false;
		auto PeerHandle = Peer->Acquire(Program.Get(),EEAnimDriver::Program,Result);
		TestFalse(TEXT("Reject foreign"),Runtime->Release(PeerHandle));
		Peer->PlayWithReply(PeerHandle,TEXT("move"),[&](const auto& R){ ++Replies; TestTrue(TEXT("Teardown"),R.IsCancelled()); });
	}
	TestEqual(TEXT("Other world cancelled"),Replies,4);
	TestTrue(TEXT("Original still live"),Runtime->Release(New));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimCombatTest, "UnrealExtendedAnimation.Runtime.HitchAndBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimCombatTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(EAnimTests::MakeProgram());
	if (!Program) return false;
	for (int32 Hz : {30,60,120})
	{
		FEAnimPlayback Player;
		if (!TestTrue(TEXT("Bind"), Player.Bind(Program.Get()).bSuccess) || !Player.Start(NAME_None)) return false;
		Player.Advance(2.7);
		TestEqual(TEXT("Three steps through hitch"),Player.Events.Num(),3);
		TestTrue(TEXT("Trigger winner"), Player.Trigger(TEXT("hit")));
		int32 Count = 0;
		for (int32 I = 0; I < Hz; ++I)
		{
			Player.Advance(1. / Hz);
			Count += Player.Events.Num();
		}
		TestEqual(TEXT("One impulse and two window ends"), Count, 3);
		TestTrue(TEXT("Window closed"), Player.Windows.IsEmpty());
		TestTrue(TEXT("One-shot ended"), Player.Finished());
	}
	EFTest::FScopedGameInstance Game;
	auto* Runtime = Game.GetWorld()->GetSubsystem<UEAnimSubsystem>();
	if (!Runtime) return false;
	TArray<FEAnimHandle> Handles;
	TArray<FEAnimStep> Steps;
	for (int32 Index = 0; Index < 16; ++Index)
	{
		FEFResult Result;
		auto H = Runtime->Acquire(Program.Get(),EEAnimDriver::Batch,Result);
		Handles.Add(H);
		Runtime->Play(H,NAME_None);
		FEAnimStep& Step = Steps.AddDefaulted_GetRef();
		Step.Handle = H;
		Step.Seconds = Index % 2 ? .1 : .5;
	}
	const FEAnimStep Duplicate = Steps[0];
	Steps.Add(Duplicate);
	TestEqual(TEXT("Duplicate step rejected"),Runtime->AdvanceBatch(Steps),Handles.Num());
	for (int32 Frame = 0; Frame < 2; ++Frame)
	{
		TArray<TArray<FTransform>> Direct,Shared;
		TestEqual(TEXT("Direct all"),Runtime->EvaluateBatch(Handles,Direct,false),Handles.Num());
		TestEqual(TEXT("Shared all"),Runtime->EvaluateBatch(Handles,Shared,true),Handles.Num());
		for (int32 I = 0; I < Handles.Num(); ++I)
			for (int32 J = 0; J < Direct[I].Num(); ++J)
				TestTrue(TEXT("No transform divergence"), Direct[I][J].Equals(Shared[I][J],1.e-8));
		Runtime->AdvanceBatch(Steps);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimSceneTest, "UnrealExtendedAnimation.Runtime.HandoffAndFaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimSceneTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> Program(EAnimTests::MakeProgram());
	if (!Program) return false;
	TMap<FName, FGuid> Members;
	for (FName Id : {FName("give"), FName("take")})
	{
		auto& Role = Program->Roles.AddDefaulted_GetRef();
		Role.Id = Id;
		Role.State = TEXT("reach");
		Role.Socket = TEXT("tool");
		Members.Add(Id,FGuid::NewGuid());
	}
	const auto Entity = FGuid::NewGuid();
	FEAnimScene Viewer;
	for (int32 Millis : {449,450,451,1000})
	{
		FEAnimScene Scene;
		const auto Result = Scene.Begin(*Program,Members,Entity,Millis,1,TEXT("give"),TEXT("take"));
		if (!TestTrue(*Result.ToString(),Result.bSuccess)) return false;
		TestTrue(TEXT("Accept new lifetime"), Viewer.Apply(Scene.Snapshot,true) == EEAnimDelivery::Accepted);
		Scene.AdvanceTo(.1);
		const auto Delayed = Scene.Snapshot;
		const bool bCommit = Scene.AdvanceTo(Millis == 1000 ? .45 : Millis / 1000., Millis != 1000);
		TestEqual(TEXT("Cancellation beats simultaneous transfer"),bCommit,Millis > 450);
		TestFalse(TEXT("No duplicate"),Scene.AdvanceTo(1.));
		TestTrue(TEXT("Gap requests baseline"), Viewer.Apply(Scene.Snapshot,false) == EEAnimDelivery::NeedBaseline);
		TestTrue(TEXT("Converged"), Viewer.Apply(Scene.Snapshot,true) == EEAnimDelivery::Accepted);
		TestTrue(TEXT("Old and duplicate packets ignored"), Viewer.Apply(Delayed,true) == EEAnimDelivery::Stale &&
			Viewer.Apply(Scene.Snapshot,true) == EEAnimDelivery::Stale);
		TestEqual(TEXT("Durable owner"),Viewer.Snapshot.Owner,Millis > 450 ? FName("take") : FName("give"));
		AddInfo(FString::Printf(TEXT("Cut %d ms, transfers %d, owner %s"),Millis == 1000 ? -1 : Millis,
			int32(bCommit), *Viewer.Snapshot.Owner.ToString()));
	}
	FEAnimReplica Client;
	FEAnimScene Host;
	if (!Host.Begin(*Program,Members,Entity,2,1,TEXT("give"),TEXT("take"),.55).bSuccess) return false;
	int32 Corrections = 0;
	FTransform Actual = FTransform::Identity;
	auto Receive = [&](bool Baseline)
	{
		return Client.Receive(Host.Snapshot,Baseline,Actual,[&](const FTransform& Accepted)
		{
			++Corrections;
			Actual = Accepted;
		});
	};
	Host.Snapshot.Travel = Actual;
	TestTrue(TEXT("Late viewer"),Receive(true) == EEAnimDelivery::Accepted);
	Actual.SetTranslation(FVector(10,0,0));
	TestTrue(TEXT("Predict movement"),Client.Predict(1,Actual));
	Host.AdvanceTo(.15);
	Receive(false);
	TestEqual(TEXT("Unacknowledged motion retained"),Client.Pending(),int64(1));
	Host.Snapshot.AcknowledgedInput = 1;
	Host.Snapshot.Travel = Actual;
	Host.AdvanceTo(.2);
	Receive(false);
	TestEqual(TEXT("No duplicate movement"),Corrections,0);
	Actual.SetTranslation(FVector(20,0,0));
	TestTrue(TEXT("Predict again"),Client.Predict(2,Actual));
	Host.AdvanceTo(.25);
	Host.Snapshot.AcknowledgedInput = 2;
	Host.Snapshot.Travel = FTransform(FVector(15,0,0));
	Receive(false);
	TestTrue(TEXT("Blocked warp corrected once"),Corrections == 1 && Actual.GetTranslation().X == 15);
	TestTrue(TEXT("Stale warp ignored"),Receive(true) == EEAnimDelivery::Stale && Corrections == 1);
	Actual.SetTranslation(FVector(30,0,0));
	Client.Predict(3,Actual);
	Host.AdvanceTo(.55,true);
	Receive(false);
	TestTrue(TEXT("Terminal rejects prediction"),Corrections == 2 && Client.Pending() == 0);
	TestFalse(TEXT("No prediction after cancellation"), Client.Predict(4,Actual));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimBudgetTest, "UnrealExtendedAnimation.Runtime.GlobalBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimBudgetTest::RunTest(const FString& Parameters)
{
	TArray<TArray<FEAnimCandidate>> Groups;
	Groups.Add({{TEXT("private"),{70,10}}, {TEXT("shared"),{10,80}}});
	Groups.Add({{TEXT("fixed"),{50,20}}});
	const auto Pick = FEAnimBudget::Select(Groups,{100,100},20);
	TestTrue(TEXT("Reserve for both groups"),Pick.Indices.Num()==2 && Pick.Indices[0]==1 && Pick.Total.GPU==100);
	TestTrue(TEXT("Search exhausted"),FEAnimBudget::Select(Groups,{100,100},1).bExhausted);
	const auto Deficit = FEAnimBudget::Select(Groups,{10,100},20);
	TestTrue(TEXT("Deficit distinct"),!Deficit.bExhausted && Deficit.Indices.IsEmpty() && Deficit.Rejected.Contains(TEXT("GameThread")));
	TestTrue(TEXT("Hidden required cue"), FEAnimBudget::NeedsVisual(1,4,10,false,false,true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPolicyTest, "UnrealExtendedAnimation.Runtime.Interruptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimPolicyTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimTests::MakeProgram());
	if (!P) return false;
	auto& Return = P->Rules.AddDefaulted_GetRef();
	Return.Id = Return.Trigger = TEXT("return");
	Return.From = TEXT("reach");
	Return.To = P->Entry;
	Return.Policy = EEAnimInterrupt::Queue;
	for (auto& R : P->Rules) R.BlendSeconds = .2;
	FEAnimPlayback Player;
	if (!Player.Bind(P.Get()).bSuccess || !Player.Start(TEXT("reach"))) return false;
	Player.Advance(.42);
	TestTrue(TEXT("Queue accepted"),Player.Trigger(TEXT("return")));
	TestEqual(TEXT("Claim holds"),Player.CurrentState(),FName("reach"));
	Player.Advance(.2);
	TestEqual(TEXT("Queue consumed"),Player.CurrentState(),P->Entry);
	TestTrue(TEXT("Remainder retained"),FMath::IsNearlyEqual(Player.Time(),.07,1.e-6));
	TArray<FTransform> Before, After;
	if (!Player.Evaluate(Before) || !Player.Trigger(TEXT("hit")) || !Player.Evaluate(After)) return false;
	for (int32 J = 0; J < Before.Num(); ++J)
		TestTrue(TEXT("Interrupted residual continuous"),Before[J].Equals(After[J],1.e-6));
	Return.QueueSeconds = .03;
	if (!Player.Start(TEXT("reach"))) return false;
	Player.Advance(.41);
	Player.Trigger(TEXT("return"));
	Player.Advance(.2);
	TestEqual(TEXT("Expired request dropped"),Player.CurrentState(),FName("reach"));
	P->Rules[0].Policy = EEAnimInterrupt::Suspend;
	if (!Player.Start(P->Entry)) return false;
	Player.Advance(.2);
	Player.Trigger(TEXT("hit"));
	Player.Advance(1.1);
	TestEqual(TEXT("Resumed"),Player.CurrentState(),P->Entry);
	TestTrue(TEXT("Time restored"),FMath::IsNearlyEqual(Player.Time(),.3,1.e-6));

	auto& G = P->Groups.AddDefaulted_GetRef();
	G.Id = TEXT("secondary");
	G.Entry = TEXT("reach");
	P->States[1].Group = G.Id;
	P->Rules.Reset();
	P->Cues.Reset();
	for (int32 I = 0; I < 2; ++I)
	{
		const FName Id = P->States[I].Id;
		auto& Edge = P->Rules.AddDefaulted_GetRef();
		Edge.From = Edge.To = Edge.Id = Edge.Trigger = Id;
		auto& Cue = P->Cues.AddDefaulted_GetRef();
		Cue.Id = Cue.State = Id;
		Cue.Trigger = P->States[1-I].Id;
	}
	TestFalse(TEXT("Reject cross-group recursion"),P->Validate().bSuccess);
	P->Cues.Pop();
	TestTrue(TEXT("Acyclic broadcast"),P->Validate().bSuccess);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimSelectorTest, "UnrealExtendedAnimation.Runtime.MeasuredSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimSelectorTest::RunTest(const FString& Parameters)
{
	const auto* Q = NewObject<UEAnimQualityProfile>();
	FEAnimScheduler Scheduler;
	FEAnimMeasurements M;
	M.Population = 500;
	M.Revision = TEXT("A");
	M.Direct = {TEXT("Direct"),{1.,1.,1.,100,400}};
	M.Shared = {TEXT("Shared"),{.5,.5,.5,50,300}};
	auto Pick = [&](bool Observe = false){return Scheduler.Select(M,M.Revision,500,*Q,Observe);};
	TestFalse(TEXT("Do not switch immediately"),Pick().bShared);
	TestFalse(TEXT("Require stable evidence"),Pick().bShared);
	TestTrue(TEXT("Switch on third"),Pick().bShared);
	TestFalse(TEXT("Observation uses direct"),Pick(true).bShared);
	M.Direct.Cost = M.Shared.Cost;
	M.Direct.Cost.Game -= .001;
	TestTrue(TEXT("Ignore noise"),Pick().bShared);
	M.Shared.bOnTime = false;
	TestFalse(TEXT("Deadline before hysteresis"),Pick().bShared);
	M.Direct.Cost.Resident = MAX_int64;
	TestFalse(TEXT("Unmet limits reported"),Pick().bFeasible);
	M.Shared.bOnTime = true;
	TestTrue(TEXT("Use only feasible path"),Pick().bShared);
	TestFalse(TEXT("Population changed"),Scheduler.Select(M,M.Revision,501,*Q).bMeasured);
	TestFalse(TEXT("Stale revision"),Scheduler.Select(M,TEXT("B"),500,*Q).bMeasured);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimClockTrace, "UnrealExtendedAnimation.Runtime.SelectorsAndClocks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimClockTrace::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimTests::MakeProgram());
	if (!P) return false;
	FEAnimPlayback Player;
	for (int32* Schema : {&P->Capabilities,&P->Deadlines,&P->LocalDelta})
	{
		++*Schema;
		TestFalse(TEXT("Reject unknown schema"),Player.Bind(P.Get()).bSuccess);
		--*Schema;
	}
	for (auto Clock : {EEAnimClock::Source, EEAnimClock::Presentation, EEAnimClock::Distance, EEAnimClock::External})
	{
		P->States[0].Clock = Clock;
		if (!Player.Bind(P.Get()).bSuccess || !Player.Start(NAME_None)) return false;
		const bool Source = Clock == EEAnimClock::Source;
		TestEqual(TEXT("Source sleeps only until first marker"),Player.NextWake(),Source ? .5 : 0.);
		Player.AdvanceClocks(.25,.35,45,.55);
		const double Expected = Source ? .25 : Clock == EEAnimClock::Presentation ? .35 : Clock == EEAnimClock::Distance ? .45 : .55;
		TestTrue(TEXT("Independent timebase"),FMath::IsNearlyEqual(Player.Time(),Expected,1.e-9));
	}
	const FEAnimTake& Take = P->Bank->Takes[1];
	FEAnimSelection Pick{Take.Id,.41,Take.RigSignature,Take.DerivedKey};
	if (!TestTrue(TEXT("Select absolute take"),Player.Select(Pick).bSuccess)) return false;
	TestTrue(TEXT("Late join rebuilds ownership"),Player.Claims.Contains(TEXT("tool")) && Player.Events.IsEmpty());
	++Pick.RigSignature;
	TestFalse(TEXT("Reject stale selector"),Player.Select(Pick).bSuccess);
	TestTrue(TEXT("Exact upcoming wake"),FMath::IsNearlyEqual(Player.NextWake(),.04,1.e-8));
	FEAnimQuery Request{TEXT("tool")};
	FTransform Tool;
	TestTrue(TEXT("Protected query"),Player.Query(Request,Tool).bSuccess && Tool.IsValid());
	++Request.Schema;
	TestFalse(TEXT("Reject unrecognized deadline"),Player.Query(Request,Tool).bSuccess);
	Player.Advance(.3);
	TestTrue(TEXT("Hitch crosses impulse followed by expiry"),Player.Events.Num()==2 &&
		Player.Events[0].Id==TEXT("contact") && Player.Events[1].Kind==EEAnimBoundary::Close && Player.Claims.IsEmpty());
	const auto* Socket = Player.Dependencies().FindByPredicate([](const auto& D){return D.Op==EEAnimOperator::Socket;});
	TestTrue(TEXT("Socket reads full ancestor chain"),Socket && Socket->Reads[0] && Socket->Reads[1] &&
		Socket->Reads[4] && Socket->Reads[5] && !Socket->Reads[2]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPeerTrace, "UnrealExtendedAnimation.Runtime.PeerConfidence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimPeerTrace::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimTests::MakeProgram());
	if (!P) return false;
	P->Rules.Reset();
	auto& Group = P->Groups.AddDefaulted_GetRef();
	Group.Id = TEXT("overlay");
	Group.Entry = P->States[1].Id;
	P->States[1].Group = Group.Id;
	P->Inputs.AddDefaulted_GetRef().Id = TEXT("trust");
	for (auto& S : P->States)
	{
		S.Layer = S.Id;
		auto& L = P->Layers.AddDefaulted_GetRef();
		L.Id = S.Id;
		L.PeerSet = TEXT("aim");
	}
	P->Layers[1].ConfidenceInput = TEXT("trust");
	FEAnimPlayback B;
	if (!B.Bind(P.Get()).bSuccess || !B.Start(NAME_None)) return false;
	B.Advance(.25);
	TArray<FTransform> A, C, Pose;
	auto& Rig = *P->Bank->Rig;
	if (!P->Bank->Takes[0].Sample(Rig,.25,A) || !P->Bank->Takes[1].Sample(Rig,.25,C)) return false;
	for (float Trust : {0.f,.5f,1.f})
	{
		if (!B.Submit({{TEXT("trust"),Trust}}) || !B.Evaluate(Pose)) return false;
		const FQuat Expected = FQuat::Slerp(A[4].GetRotation(),C[4].GetRotation(),Trust/(1.+Trust));
		TestTrue(TEXT("Only permitted peers contribute"),Expected.Equals(Pose[4].GetRelativeTransform(Pose[1]).GetRotation(),1.e-6));
	}
	P->Layers[1].Mode = EEAnimLayerMode::Additive;
	TestFalse(TEXT("Additives are not peers"),P->Validate().bSuccess);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimDemandTrace, "UnrealExtendedAnimation.Runtime.Cadence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimDemandTrace::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimTests::MakeProgram());
	FEAnimPlayback B;
	if (!P || !B.Bind(P.Get()).bSuccess || !B.Start(NAME_None)) return false;
	B.Advance(.11);
	TArray<FEAnimDemand> Jobs;
	for (int32 I=0; I<10; ++I)
	{
		auto& J = Jobs.AddDefaulted_GetRef();
		J.Id=I;
		J.Playback=&B;
		J.bVisible=I>=3;
		J.bSameStep=I==1;
		J.bPaired=I==2;
		J.bContact=I==3;
		J.bSteering=I==4;
		J.bChanged=I==5;
		J.bApprovedLoop=true;
		J.LastPoseTime=.1;
		J.Period=2;
		J.PhaseQuantum=.05;
		J.MaxAge=.05;
	}
	TArray<FEAnimDue> Due;
	if (!FEAnimCadence::Schedule(Jobs,0,.11,1./60,1,Due)) return false;
	TestFalse(TEXT("No work outside views"),Due[0].bDecision || Due[0].bPose);
	for (int32 I=1; I<=5; ++I) TestTrue(TEXT("Required work unaffected by cap"),Due[I].bRequired && !Due[I].bGroupedPhase);
	TestTrue(TEXT("Only one optional promotion"),Due[6].bPose && Due[6].bGroupedPhase && !Due[7].bPose && !Due[8].bPose);
	B.Advance(.38);
	if (!FEAnimCadence::Schedule(Jobs,1,.49,1./60,0,Due)) return false;
	TestTrue(TEXT("Invisible clock wakes before marker"),Due[0].bDecision && !Due[0].bPose);
	TestTrue(TEXT("Detach before sync crossing"),Due[9].bPose && !Due[9].bGroupedPhase);
	Jobs[2].Id=1;
	TestFalse(TEXT("No repeated identities"),FEAnimCadence::Schedule(Jobs,1,.5,.01,1,Due));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimSwitchTest, "UnrealExtendedAnimation.Runtime.InterruptAndSwitch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)
bool FEAnimSwitchTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimMotionProgram> P(EAnimTests::MakeProgram());
	if (!P) return false;
	auto& Abort = P->Rules.AddDefaulted_GetRef();
	Abort.Id = Abort.Trigger = TEXT("dodge");
	Abort.From = TEXT("reach");
	Abort.To = P->Entry;
	Abort.Policy = EEAnimInterrupt::ForceStop;
	for (auto& R : P->Rules) R.BlendSeconds = .15;
	FEAnimPlayback Reference, Adaptive;
	for (auto* B : {&Reference,&Adaptive})
		if (!B->Bind(P.Get()).bSuccess || !B->Start(NAME_None)) return false;
	FEAnimScheduler Scheduler;
	const auto* Quality = NewObject<UEAnimQualityProfile>();
	// Fixed synthetic costs make switch frames reproducible. Wall timings in the
	// report are independent observations and do not authorize a device profile.
	FEAnimMeasurements M;
	M.Population = 2;
	M.Revision = TEXT("switch");
	M.Direct = {TEXT("Direct"),{1.,1.,1.,100,400}};
	M.Shared = {TEXT("Shared"),{.5,.5,.5,50,300}};
	FString CSV = TEXT("frame,state,time,events,window,claim,residuals,reason,shared,predictedGameMs,referenceUs,candidateUs,maxCm,maxDegrees,rebuilt,reused\n");
	for (int32 Frame = 0; Frame < 130; ++Frame)
	{
		const double Dt = Frame == 6 ? .42 : Frame == 9 ? 0. : 1./60;
		for (auto* B : {&Reference,&Adaptive})
		{
			if (Frame==5 || Frame==9 || Frame==11 || Frame==24)
				if (!B->Trigger(TEXT("hit"))) return false;
			if (Frame==8 || Frame==10 || Frame==12)
				if (!B->Trigger(TEXT("dodge"))) return false;
			B->Advance(Dt);
		}
		M.Shared.bAvailable = Frame < 8 || Frame >= 12;
		auto Plan = Scheduler.Select(M,M.Revision,2,*Quality);
		if (Frame==2 || Frame==3 || Frame==14 || Frame==15) TestTrue(TEXT("Deterministic rejoin"),Plan.bShared);
		if (Frame>=8 && Frame<12) TestFalse(TEXT("Eligibility changed"),Plan.bShared);
		FEAnimPoseCache Cache;
		TArray<FTransform> A,B,Seed;
		const double T0=FPlatformTime::Seconds();
		if (!Reference.Evaluate(A)) return false;
		const double T1=FPlatformTime::Seconds();
		if (Plan.bShared && !Reference.Evaluate(Seed,&Cache)) return false;
		const double T2=FPlatformTime::Seconds();
		if (!Adaptive.Evaluate(B,Plan.bShared ? &Cache : nullptr)) return false;
		const double T3=FPlatformTime::Seconds();
		if (A.Num()!=B.Num() || Reference.Time()!=Adaptive.Time() || Reference.CurrentState()!=Adaptive.CurrentState() ||
			Reference.Events.Num()!=Adaptive.Events.Num() || !Adaptive.Claims.Includes(Reference.Claims) ||
			!Reference.Claims.Includes(Adaptive.Claims) || !Adaptive.Windows.Includes(Reference.Windows) ||
			!Reference.Windows.Includes(Adaptive.Windows) || !Reference.RootDelta.Equals(Adaptive.RootDelta)) return false;
		FString Events;
		for (int32 I=0; I<Reference.Events.Num(); ++I)
		{
			const auto& X = Reference.Events[I];
			const auto& Y = Adaptive.Events[I];
			if (X.Id!=Y.Id || X.State!=Y.State || X.Cycle!=Y.Cycle || X.Seconds!=Y.Seconds || X.Kind!=Y.Kind) return false;
			Events += X.Id.ToString()+TEXT("|");
		}
		double Cm=0,Angle=0;
		for (int32 J=0; J<A.Num(); ++J)
		{
			Cm=FMath::Max(Cm,FVector::Dist(A[J].GetTranslation(),B[J].GetTranslation()));
			Angle=FMath::Max(Angle,FMath::RadiansToDegrees(A[J].GetRotation().AngularDistance(B[J].GetRotation())));
			if (!A[J].Equals(B[J],1.e-6)) return false;
		}
		TestTrue(TEXT("One residual per joint"),Adaptive.ActiveResiduals()<=A.Num());
		if (Plan.bShared) TestEqual(TEXT("Private jaw rebuilt"),Cache.Reused,A.Num()-1);
		CSV+=FString::Printf(TEXT("%d,%s,%.9f,%s,%d,%d,%d,%s,%d,%.3f,%.6f,%.6f,%.9f,%.9f,%d,%d\n"),
			Frame,*Adaptive.CurrentState().ToString(),Adaptive.Time(),*Events,Adaptive.Windows.Num(),Adaptive.Claims.Num(),
			Adaptive.ActiveResiduals(),*Plan.Reason.ToString(),Plan.bShared,Plan.Decision.Total.Game,
			(T1-T0)*1.e6,(T3-T2)*1.e6,Cm,Angle,Cache.Rebuilt,Cache.Reused);
	}
	const auto& Rig = *P->Bank->Rig;
	FEAnimPoseCache Cache;
	TArray<FTransform> Local,Pose,Direct;
	if (!P->Bank->Takes[0].Sample(Rig,.25,Local) || !Cache.Resolve(Rig,Local,Pose)) return false;
	Local[2].AddToTranslation(FVector(0,20,0));
	if (!Cache.Resolve(Rig,Local,Pose) || !FEAnimMotion::BuildComponentPose(Rig,Local,Direct)) return false;
	TestEqual(TEXT("Rebuild arm, descendant and private jaw"),Cache.Reused,4);
	TestTrue(TEXT("Descendant matches"),Pose[3].Equals(Direct[3]));
	Local[0].AddToTranslation(FVector(0,0,8));
	if (!Cache.Resolve(Rig,Local,Pose)) return false;
	TestEqual(TEXT("Root invalidates every descendant"),Cache.Reused,4);
	FString Path;
	if (FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationMotionReport="),Path))
		return FFileHelper::SaveStringToFile(CSV,*(Path+TEXT(".switch.csv")));
	return true;
}
#endif
