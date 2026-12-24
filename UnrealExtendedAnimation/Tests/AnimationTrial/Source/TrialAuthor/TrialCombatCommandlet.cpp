// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialCombatCommandlet.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "Testing/EFTestHelpers.h"

namespace TrialCombat
{
	static bool Build(UEAnimMotionProgram& P,FString& Error)
	{
		P.Bank = NewObject<UEAnimMotionBank>(&P);
		auto* Rig = NewObject<UEAnimRigBinding>(P.Bank.Get());
		TArray<TArray<FTransform>> Samples;
		if (!FEAnimMotion::MakeFixture(*Rig,*P.Bank,true,Error,&Samples)) return false;
		auto& Move = P.Bank->Takes[0];
		Move.RootPolicy = EEAnimRootPolicy::Extract;
		auto Channels = Move.Presence;
		Channels[0] |= FEAnimTake::Translation;
		const int32 Stride = Rig->Joints.Num();
		const int32 Intervals = Samples[0].Num()/Stride-1;
		for (int32 i=0;i<=Intervals;++i)
			Samples[0][i*Stride].SetTranslation(FVector(100.*i/Intervals,0,0));
		if (!FEAnimMotion::Bake(*Rig,Samples[0],Channels,1.,Move,Error)) return false;

		P.Entry = TEXT("move");
		auto& Base = P.States.AddDefaulted_GetRef();
		Base.Id = Base.Clip = P.Entry;
		Base.bLoop = true;
		Base.Clock = EEAnimClock::Distance;
		Base.DistancePerCycle = 100;
		auto& Group = P.Groups.AddDefaulted_GetRef();
		Group.Id = TEXT("action");
		Group.Entry = TEXT("ready");
		auto& Mask = P.Masks.AddDefaulted_GetRef();
		Mask.Id = TEXT("right");
		Mask.Weights.Add("hand_r",1);
		Mask.Weights.Add("upper_arm_r",1);
		auto& Layer = P.Layers.AddDefaulted_GetRef();
		Layer.Id = TEXT("arm");
		Layer.Mask = Mask.Id;
		auto State = [&](FName Id,EEAnimClock Clock,FName Clip)
		{
			auto& S = P.States.AddDefaulted_GetRef();
			S.Id = Id;
			S.Group = Group.Id;
			S.Layer = Layer.Id;
			S.Clock = Clock;
			S.Clip = Clip;
			if (Id == "ready") S.Rate = 0;
		};
		State("ready",EEAnimClock::Source,"reach");
		State("charge",EEAnimClock::External,"reach");
		State("strike",EEAnimClock::Presentation,"reach");
		State("follow",EEAnimClock::Presentation,"reach");
		State("tie",EEAnimClock::Source,"reach");
		State("dodge",EEAnimClock::Source,"move");
		auto Rule = [&](FName Id,FName From,FName To)
		{
			auto& R = P.Rules.AddDefaulted_GetRef();
			R.Id = R.Trigger = Id;
			R.From = From;
			R.To = To;
			R.BlendSeconds = .1;
			if (To == "dodge") R.Policy = EEAnimInterrupt::ForceStop;
		};
		Rule("windup","ready","charge");
		Rule("release","charge","strike");
		Rule("combo","strike","follow");
		Rule("evade","follow","dodge");
		Rule("counter","dodge","follow");
		Rule("cancelAtContact","dodge","tie");
		Rule("abort","tie","dodge");
		Rule("restart","dodge","strike");
		auto& Cancel = P.Cues.AddDefaulted_GetRef();
		Cancel.Id = TEXT("cancel_boundary");
		Cancel.State = TEXT("tie");
		Cancel.Time = .45;
		Cancel.Trigger = TEXT("abort");
		for (const FName Id : TArray<FName>{"strike","follow","tie"})
		{
			auto& Window = P.Cues.AddDefaulted_GetRef();
			Window.Id = *(Id.ToString()+TEXT("_window"));
			Window.State = Id;
			Window.Time = .30;
			Window.End = .55;
			Window.Claim = TEXT("weapon");
			Window.bWindow = true;
		}
		const auto Valid = P.Validate();
		Error = Valid.ToString();
		return Valid.bSuccess;
	}

	static FString Names(const TSet<FName>& Set)
	{
		auto All = Set.Array();
		All.Sort(FNameLexicalLess());
		FString Out;
		for (FName Id : All) Out += Id.ToString() + TEXT("|");
		return Out;
	}
}
#endif

int32 UTrialCombatCommandlet::Main(const FString& Params)
{
#if WITH_DEV_AUTOMATION_TESTS
	using namespace TrialCombat;
	EFTest::FScopedGameInstance Instance;
	auto* World = Instance.GetWorld();
	auto* Host = World ? World->GetSubsystem<UEAnimSubsystem>() : nullptr;
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	FString Error;
	if (!Host || !Build(*Program,Error))
	{
		UE_LOG(LogTemp,Error,TEXT("TrialCombat setup failed: %s"),*Error);
		return 1;
	}
	auto& Rig = *Program->Bank->Rig;
	const bool bRender = FParse::Param(FCommandLine::Get(),TEXT("AllowCommandletRendering")) &&
		!FParse::Param(FCommandLine::Get(),TEXT("NullRHI"));
	UEAnimSurfaceComponent* Surface = nullptr;
	if (bRender)
	{
		auto* Actor = World->SpawnActor<AActor>();
		if (!Actor || !FApp::CanEverRender()) return 1;
		Surface = NewObject<UEAnimSurfaceComponent>(Actor);
		Actor->SetRootComponent(Surface);
		Surface->RegisterComponent();
		auto* Part = NewObject<UEAnimPart>(Actor);
		if (!FEAnimMotion::MakeFixturePart(Rig,*Part,Error) || !Surface->Configure(Program->Bank,{Part},Error))
		{
			UE_LOG(LogTemp,Error,TEXT("TrialCombat rendering setup failed: %s"),*Error);
			return 1;
		}
	}
	FEFResult Bound;
	const auto Original = Host->Acquire(Program.Get(),EEAnimDriver::Program,Bound);
	if (!Original.IsSet()) return 1;
	FString Csv = TEXT("step,command,world,slot,generation,token,action,sourceTime,actionTime,travelCm,rootDeltaCm,events,windows,claims,residuals,toolX,toolY,toolZ,toolQx,toolQy,toolQz,toolQw,leftErrorCm,replies\n");
	FString Events;
	FEAnimToken First, Fresh;
	FEAnimHandle Reused;
	int32 StepIndex = 0, ContactCount = 0, TerminalCount = 0, PeakResiduals = 0, Steps = 0;
	bool bTearDown = false, bFailed = false;
	double Travel = 0;
	auto Check = [&](bool Condition,const TCHAR* What)
	{
		if (!Condition)
		{
			UE_LOG(LogTemp,Error,TEXT("TrialCombat step %d: %s"),StepIndex,What);
			bFailed = true;
		}
		return Condition;
	};
	const auto OnEvent = Host->OnEvent.AddLambda([&](FEAnimToken Token,const FEAnimEvent& E)
	{
		Events += FString::Printf(TEXT("%lld/%lld/%s/%s/%d/%lld/%.9f|"),Token.Handle.Generation,Token.Serial,
			*E.State.ToString(),*E.Id.ToString(),int32(E.Kind),E.Cycle,E.Seconds);
		if (E.Id == "step" && E.State == "move") ++Steps;
		if (E.Id != "contact") return;
		++ContactCount;
		Check(E.State != "tie",TEXT("Cancelled marker delivered"));
		if (!bTearDown) return;
		bTearDown = false;
		Check(Token == First && Host->Release(Original),TEXT("Release during dispatch"));
		Reused = Host->Acquire(Program.Get(),EEAnimDriver::Program,Bound);
		Check(Reused.Slot == Original.Slot && Reused.Generation != Original.Generation,TEXT("Generation must change"));
		Fresh = Host->PlayWithReply(Reused,Program->Entry,[&](const FEFResult& Result)
		{
			++TerminalCount;
			Check(Result.IsCancelled(),TEXT("Replacement terminal"));
		});
	});
	ON_SCOPE_EXIT
	{
		Host->OnEvent.Remove(OnEvent);
		if (Host->Inspect(Original)) Host->Release(Original);
		if (Host->Inspect(Reused)) Host->Release(Reused);
	};
	First = Host->PlayWithReply(Original,Program->Entry,[&](const FEFResult& Result)
	{
		++TerminalCount;
		Check(Result.IsCancelled(),TEXT("Original terminal"));
	});
	if (!First.Serial) return 1;

	auto Write = [&](FName Command,FEAnimToken Token,FName Action,double ExpectedDelta)
	{
		const auto* Live = Host->Inspect(Token.Handle);
		if (!Check(Live && Live->GetTracks().Num() == 2,TEXT("Two parallel tracks required"))) return false;
		const auto& Track = Live->GetTracks()[1];
		Check(Track.State == Action,TEXT("Unexpected action state"));
		Check(FMath::IsNearlyEqual(Live->Time(),Travel/100.,1.e-7),TEXT("Distance clock changed"));
		const double Root = Live->RootDelta.GetTranslation().X;
		Check(FMath::IsNearlyEqual(Root,ExpectedDelta,1.e-5),TEXT("Root extraction mismatch"));
		PeakResiduals = FMath::Max(PeakResiduals,Live->ActiveResiduals());
		Check(Live->ActiveResiduals() <= 2,TEXT("Residual grew beyond the arm mask"));
		TArray<FTransform> Pose, Local, Base;
		FTransform Socket, Query, Full;
		FEAnimQuery Request;
		Request.Socket = TEXT("tool");
		Request.Deadline = EEAnimDeadline::SameStep;
		if (!Check(Host->QuerySocket(Token.Handle,Request.Socket,Socket) && Live->Query(Request,Query).bSuccess &&
			Live->Evaluate(Pose) && Rig.SocketTransform(Request.Socket,Pose,Full) &&
			Socket.Equals(Query,1.e-5) && Full.Equals(Query,1.e-5),TEXT("Protected socket mismatch"))) return false;
		if (!Check(Program->Bank->Takes[0].Sample(Rig,Live->Time(),Local) && FEAnimMotion::BuildComponentPose(Rig,Local,Base),
			TEXT("Base chain sample failed"))) return false;
		double LeftError = 0;
		for (int32 i : {0,1,2,3,6})
		{
			LeftError = FMath::Max(LeftError,FVector::Distance(Base[i].GetLocation(),Pose[i].GetLocation()));
			Check(Base[i].Equals(Pose[i],1.e-5),TEXT("Unrelated chain overwritten"));
		}
		if (Surface)
		{
			FEAnimSurfaceFrame Packet;
			Packet.Base = TEXT("move");
			Packet.ComponentPose = Pose;
			Packet.Placement.SetTranslation(FVector(Travel,0,0));
			if (!Check(Surface->SubmitFrame(Packet,Error),*Error)) return false;
		}
		const auto Tool = Query.GetLocation()+FVector(Travel,0,0);
		const auto Q = Query.GetRotation();
		Csv += FString::Printf(TEXT("%d,%s,%lld,%d,%lld,%lld,%s,%.9f,%.9f,%.9f,%.9f,%s,%s,%s,%d,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%.9f,%d\n"),
			StepIndex,*Command.ToString(),Token.Handle.World,Token.Handle.Slot,Token.Handle.Generation,Token.Serial,
			*Track.State.ToString(),Live->Time(),Track.Seconds,Travel,Root,*Events,*Names(Live->Windows),*Names(Live->Claims),
			Live->ActiveResiduals(),Tool.X,Tool.Y,Tool.Z,Q.X,Q.Y,Q.Z,Q.W,LeftError,TerminalCount);
		return !bFailed;
	};

	auto Step = [&](FName Label,FName Action,FName Trigger,double Delta,double Presentation,double Distance,double External = 0.)
	{
		++StepIndex;
		Events.Reset();
		FEAnimStep Input;
		Input.Handle = Original;
		Input.Seconds = Delta;
		Input.PresentationSeconds = Presentation;
		Input.ExternalTime = External;
		Input.Distance = Distance;
		Input.Trigger = Trigger;
		Travel += Distance;
		return Check(Host->Submit(Input),TEXT("Submission rejected")) && Write(Label,First,Action,Distance);
	};
	if (!Write("start",First,"ready",0) ||
		!Step("moving","ready",NAME_None,.1,.1,10) ||
		!Step("windup","charge","windup",.23,.23,20,.30) ||
		!Step("hold","charge",NAME_None,.25,.25,10,.30)) return 1;
	Check(FMath::IsNearlyEqual(Host->Inspect(Original)->GetTracks()[1].Seconds,.30,1.e-8),TEXT("Hold drifted"));
	if (!Step("release","strike","release",.12,.12,10) ||
		!Step("active","strike",NAME_None,.31,.31,21)) return 1;
	Check(Host->Inspect(Original)->Claims.Contains("weapon"),TEXT("Claim did not open"));
	FTransform Before, After;
	if (!Host->QuerySocket(Original,"tool",Before) || !Step("hit_stop","strike",NAME_None,.22,0,0) ||
		!Host->QuerySocket(Original,"tool",After)) return 1;
	Check(Before.Equals(After,1.e-6) && Events.IsEmpty(),TEXT("Stopped pose or events advanced"));
	if (!Step("hit","strike",NAME_None,.02,.02,1)) return 1;
	Check(ContactCount == 1,TEXT("Single strike contact"));
	const int32 BeforeHitch = Steps;
	if (!Step("hitch","strike",NAME_None,.52,.52,180)) return 1;
	Check(Steps-BeforeHitch == 2 && Host->Inspect(Original)->Claims.IsEmpty(),TEXT("Hitch lost steps or claim close"));
	if (!Step("combo","follow","combo",.4,.4,32)) return 1;
	for (int32 i=0;i<8;++i)
	{
		if (!Step("evade","dodge","evade",.016,.016,2) ||
			!Step("counter","follow","counter",.016,.016,2)) return 1;
	}
	if (!Step("evade","dodge","evade",.016,.016,2) ||
		!Step("approach","tie","cancelAtContact",.44,.44,20) ||
		!Step("cancel_tie","dodge",NAME_None,.01,.01,1)) return 1;
	Check(ContactCount == 1 && Host->Inspect(Original)->Claims.IsEmpty(),TEXT("Cancellation lost tie"));
	if (!Step("retry","strike","restart",.33,.33,10)) return 1;
	bTearDown = true;
	Events.Reset();
	++StepIndex;
	if (!Check(Host->Advance(Original,.4) && !bTearDown && Fresh.Serial && ContactCount == 2 &&
		TerminalCount == 1 && !Host->Inspect(Original) && !Host->Stop(First) && !Host->Seek(First,0) &&
		!Host->Advance(Original,.2),TEXT("Retired handle or token still live"))) return 1;
	Check(!Events.Contains(TEXT("strike_window")) && Host->Inspect(Reused)->Claims.IsEmpty() &&
		Host->Inspect(Reused)->Windows.IsEmpty(),TEXT("Queued event leaked into new generation"));
	Travel = 0;
	if (!Write("callback_recycle",Fresh,"ready",0)) return 1;
	++StepIndex;
	Events.Reset();
	Check(Host->Stop(Fresh) && !Host->Stop(Fresh) && TerminalCount == 2,TEXT("Exactly one terminal per token"));
	if (!Write("stop",Fresh,"ready",0)) return 1;
	Check(PeakResiduals == 2,TEXT("Missing interruption residuals"));
	if (bFailed || !FFileHelper::SaveStringToFile(Csv,*(FPaths::ProjectSavedDir()/TEXT("TrialCombat.csv")),
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return 1;
	UE_LOG(LogTemp,Display,TEXT("TrialCombat PASS steps=%d contacts=%d terminals=%d peakResiduals=%d surface=%d"),
		StepIndex,ContactCount,TerminalCount,PeakResiduals,int32(bRender));
	return 0;
#else
	return 1;
#endif
}
