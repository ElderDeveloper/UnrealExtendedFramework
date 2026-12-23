// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimCapture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPreview.h"
#include "EAnimRecords.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

namespace EAnimTraceTrial
{
	static FString EventText(const FEAnimEvent& E)
	{
		return FString::Printf(TEXT("%s/%s/%d/%lld/%.9f|"),*E.State.ToString(),*E.Id.ToString(),int32(E.Kind),E.Cycle,E.Seconds);
	}

	static bool ReadTransform(const TArray<FString>& Row,FTransform& Out)
	{
		double Values[10];
		for (int32 i=0; i<10; ++i)
			if (!LexTryParseString(Values[i],*Row[13+i]) || !FMath::IsFinite(Values[i])) return false;
		const FQuat Q(Values[3],Values[4],Values[5],Values[6]);
		if (!Q.IsNormalized()) return false;
		Out = FTransform(Q,FVector(Values[0],Values[1],Values[2]),FVector(Values[7],Values[8],Values[9]));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimRuntimeTraceTest,"UnrealExtendedAnimation.Editor.RuntimeTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimRuntimeTraceTest::RunTest(const FString& Parameters)
{
	using namespace EAnimTraceTrial;
	FString File;
	const bool bCooked = FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationTrace="),File);
	TArray<FString> Rows;
	TStrongObjectPtr<UEAnimMotionProgram> Source;
	if (bCooked)
	{
		const int64 Bytes = IFileManager::Get().FileSize(*File);
		if (Bytes <= 0 || Bytes > (32LL<<20) || !FFileHelper::LoadFileToStringArray(Rows,*File) || Rows.Num() < 2 ||
			Rows[0] != TEXT("cooked,asset,version,rig,takeKey,frame,command,delta,state,source,events,claims,joint,x,y,z,qx,qy,qz,qw,sx,sy,sz"))
		{
			AddError(TEXT("Missing or invalid standalone trace: ") + File);
			return false;
		}
		TArray<FString> First;
		Rows[1].ParseIntoArray(First,TEXT(","),false);
		if (!TestTrue(TEXT("Require a cooked program trace"),First.Num() == 23 && First[0] == TEXT("1") &&
			FPackageName::IsValidObjectPath(First[1]))) return false;
		Source.Reset(LoadObject<UEAnimMotionProgram>(nullptr,*First[1]));
	}
	else
	{
		AddInfo(TEXT("Synthetic integration. Supply -ExtendedAnimationTrace=<StandaloneTrace.csv> for cooked comparison."));
		Source.Reset(NewObject<UEAnimMotionProgram>());
		Source->Bank = NewObject<UEAnimMotionBank>();
		FString Error;
		if (!FEAnimMotion::MakeFixture(*NewObject<UEAnimRigBinding>(),*Source->Bank,true,Error) ||
			!Source->PopulateFromBank()) return false;
	}
	if (!TestTrue(TEXT("Load and validate reference program"),Source && Source->Validate().bSuccess)) return false;
	auto& Rig = *Source->Bank->Rig;
	if (bCooked && !TestEqual(TEXT("240 complete joint samples"),Rows.Num(),1+240*Rig.Joints.Num())) return false;
	FEAnimPreview Preview;
	if (!TestTrue(TEXT("Compile the exact source for the editor"),Preview.Compile(Source.Get(),NAME_None))) return false;
	EFTest::FScopedGameInstance Scene;
	auto* Host = Scene.GetWorld()->GetSubsystem<UEAnimSubsystem>();
	if (!Host) return false;
	FEFResult Result;
	const auto Handle = Host->Acquire(Source.Get(),EEAnimDriver::Program,Result);
	if (!Handle.IsSet()) { AddError(Result.ToString()); return false; }
	ON_SCOPE_EXIT { Host->Release(Handle); };
	TSharedPtr<FEAnimCapture> Capture;
	FString Delivered;
	const auto Listener = Host->OnEvent.AddLambda([&](FEAnimToken Token,const FEAnimEvent& E)
	{
		if (Token.Handle == Handle) Delivered += EventText(E);
	});
	ON_SCOPE_EXIT { Host->OnEvent.Remove(Listener); };
	int32 Plays = 0, SampleCount = 0, Emissions = 0;
	auto Replay = [&]()
	{
		if (!Capture) return true;
		Capture->Replay(false);
		SampleCount += Capture->Samples.Num();
		if (Capture->Snapshot->Report.Contains(TEXT("match")) && Capture->Snapshot->Report.Contains(TEXT("scheduler"))) return true;
		AddError(Capture->Snapshot->Report);
		return false;
	};
	const FString Path = Source->GetPathName();
	const FString Signature = FString::Printf(TEXT("%u"),Rig.Signature());
	FEAnimToken Token;
	double MaxCm = 0;
	for (int32 Frame=0; Frame<240; ++Frame)
	{
		auto Fail = [&](const FString& Why)
		{
			AddError(FString::Printf(TEXT("First divergence at frame %d, %s"),Frame,*Why));
			return false;
		};
		const int32 Index = 1 + Frame * Rig.Joints.Num();
		TArray<FString> Header;
		if (bCooked)
		{
			Rows[Index].ParseIntoArray(Header,TEXT(","),false);
			if (Header.Num() != 23 || Header[0] != TEXT("1") || Header[1] != Path || Header[2] != FString::FromInt(Source->Version) ||
				Header[3] != Signature || Header[5] != FString::FromInt(Frame)) return Fail(TEXT("asset, version, rig or frame index"));
		}

		// Independently reconstruct the authored inputs, including a held tick, a seek and two interruptions.
		const bool bPlay = Frame == 0 || Frame == 96 || Frame == 148;
		const bool bSeek = Frame == 158;
		const bool bHold = Frame == 120;
		const double Seconds = bPlay ? 0. : bSeek ? 25./60. : 1./60.;
		const TCHAR* Command = bPlay ? TEXT("play") : bSeek ? TEXT("seek") : bHold ? TEXT("hold") : TEXT("step");
		double Written = 0;
		if (bCooked && (Header[6] != Command || !LexTryParseString(Written,*Header[7]) || !FMath::IsNearlyEqual(Written,Seconds,1.e-12)))
			return Fail(TEXT("command or clock"));
		Delivered.Reset();
		if (bPlay)
		{
			if (!Replay()) return false;
			Capture = MakeShared<FEAnimCapture>();
			if (!Capture->Begin(Host,Handle)) return Fail(TEXT("arm capture"));
			const FName State = Frame == 96 ? FName("reach") : FName("move");
			Token = Host->Play(Handle,State);
			if (!Token.Serial || !Preview.Player.Start(State)) return Fail(TEXT("start"));
			Preview.Seconds = 0;
			Preview.Evaluate();
			++Plays;
		}
		else if (bSeek)
		{
			if (!Host->Seek(Token,Seconds)) return Fail(TEXT("seek"));
			Preview.Player.Seek(Seconds);
			Preview.Seconds = Seconds;
			Preview.Evaluate();
		}
		else
		{
			if (bHold && !Host->Pause(Token,true)) return Fail(TEXT("pause"));
			if (!Host->Advance(Handle,Seconds)) return Fail(TEXT("advance"));
			if (bHold && !Host->Pause(Token,false)) return Fail(TEXT("resume"));
			Preview.bPlaying = !bHold;
			Preview.Step(Seconds);
		}

		const auto* Runtime = Host->Inspect(Handle);
		if (!Runtime || Runtime->CurrentState() != Preview.Player.CurrentState() || !FMath::IsNearlyEqual(Runtime->Time(),Preview.Player.Time(),1.e-9) ||
			Runtime->Trace != Preview.Player.Trace || Runtime->Claims.Num() != Preview.Player.Claims.Num() ||
			!Runtime->Claims.Includes(Preview.Player.Claims)) return Fail(TEXT("editor and subsystem state, time, trace or claims"));
		FString EditorEvents;
		if (!bHold) for (const auto& E : Preview.Player.Events) EditorEvents += EventText(E);
		if (Delivered != EditorEvents) return Fail(TEXT("editor and subsystem event order"));
		if (!Delivered.IsEmpty()) ++Emissions;
		TArray<FTransform> Pose;
		if (!Runtime->Evaluate(Pose) || Pose.Num() != Rig.Joints.Num() || Preview.Pose.Num() != Pose.Num())
			return Fail(TEXT("missing joint output"));
		if (bCooked)
		{
			const auto* State = Runtime->State(Runtime->CurrentState());
			const auto* Take = State ? Source->Bank->FindTake(State->Clip) : nullptr;
			auto Claims = Runtime->Claims.Array();
			Claims.Sort(FNameLexicalLess());
			FString Occupied;
			for (const auto& Claim : Claims) Occupied += Claim.ToString() + TEXT("|");
			if (!Take || Header[4] != Take->DerivedKey || Header[8] != Runtime->CurrentState().ToString() ||
				!LexTryParseString(Written,*Header[9]) || !FMath::IsNearlyEqual(Written,Runtime->Time(),1.e-8) ||
				Header[10] != Delivered || Header[11] != Occupied) return Fail(TEXT("cooked take, state, time, event order or claims"));
		}
		for (int32 i=0; i<Pose.Num(); ++i)
		{
			const auto Joint = Rig.Joints[i].Id.ToString();
			if (!Pose[i].Equals(Preview.Pose[i],1.e-5)) return Fail(TEXT("preview joint ") + Joint);
			if (!bCooked) continue;
			TArray<FString> Row;
			Rows[Index+i].ParseIntoArray(Row,TEXT(","),false);
			if (Row.Num() != 23 || Row[12] != Joint) return Fail(TEXT("cooked joint order ") + Joint);
			for (int32 Field=0; Field<12; ++Field)
				if (Row[Field] != Header[Field]) return Fail(TEXT("inconsistent frame metadata ") + Joint);
			FTransform Reference;
			if (!ReadTransform(Row,Reference) || !Pose[i].Equals(Reference,1.e-5)) return Fail(TEXT("cooked pose ") + Joint);
			MaxCm = FMath::Max(MaxCm,FVector::Distance(Reference.GetLocation(),Preview.Pose[i].GetLocation()));
		}
	}
	if (!Replay()) return false;
	TestEqual(TEXT("Independent play tokens"),Plays,3);
	TestEqual(TEXT("Paused frame contributes no captured step"),SampleCount,239);
	TestTrue(TEXT("Loop and reach emit markers"),Emissions >= 4);
	AddInfo(FString::Printf(TEXT("%s trace    240 frames    %d joint samples    %d dispatch frames    max position error %.9f cm"),
		bCooked ? TEXT("Cooked") : TEXT("Synthetic"),240*Rig.Joints.Num(),Emissions,MaxCm));
	return true;
}
#endif
