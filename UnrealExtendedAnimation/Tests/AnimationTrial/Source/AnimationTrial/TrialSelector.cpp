// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialSelector.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"

bool FTrialSelector::Step(int32 Frame,UEAnimSurfaceComponent& Surface,const TArray<FEAnimSurfaceFrame>& Frames,
	FString& Error,bool bForcedMiss)
{
	if (Frame!=Rows || Frames.Num()<2) { Error=TEXT("TrialSelector requires consecutive frames in a crowd"); return false; }
	if (!Quality.IsValid())
	{
		Quality.Reset(NewObject<UEAnimQualityProfile>());
		// Whole-frame 60 Hz probes. No inference of the animation-only execution budget.
		Quality->GameThreadMs=Quality->RenderThreadMs=Quality->GpuMs=16.67;
		int32 Attacks=-1;
		FParse::Value(FCommandLine::Get(),TEXT("Attacks="),Attacks);
		Case=FString::Printf(TEXT("%d-%s-%d-%s"),Frames.Num(),
			FParse::Param(FCommandLine::Get(),TEXT("Unique"))?TEXT("Unique"):TEXT("Mixed"),Attacks,
			FParse::Param(FCommandLine::Get(),TEXT("ForceMiss"))?TEXT("Miss"):TEXT("Normal"));
	}
	const double Start=FPlatformTime::Seconds();
	// Compare the complete ordered work topology. Clocks can advance, but the partition of actors
	// with exactly equal phase must match. Distinct phases use distinct IDs even on a hash collision.
	TMap<double,int32> Times;
	Times.Reserve(Frames.Num());
	auto Classify=[&](double Time)
	{
		if (const auto* Id=Times.Find(Time)) return *Id;
		const int32 Id=Times.Num();
		Times.Add(Time,Id);
		return Id;
	};
	Next.Reset(Frames.Num());
	for (const auto& F : Frames)
	{
		Next.Add(FLayout{F.Base,F.Overlay,F.MorphId,F.GarmentId,F.InstanceId,Classify(F.BaseSeconds),
			F.Overlay.IsNone()?-1:Classify(F.OverlaySeconds),F.Mask.Num(),F.ContactJoint,F.ComponentPose.Num(),
			F.Garment.Num(),F.GarmentLOD,F.bAdditive,F.bResetHistory});
	}
	if (Current!=Next || bMiss!=bForcedMiss || Frame==30)
	{
		Swap(Current,Next);
		bMiss=bForcedMiss;
		Age=0;
		Direct.Reset();
		Shared.Reset();
		Profile={};
		Revision=FString::Printf(TEXT("%s-%s-%s-%d"),*Case,*FPlatformMisc::GetPrimaryGPUBrand(),
			GDynamicRHI?GDynamicRHI->GetName():TEXT("none"),++Epoch);
	}
	const bool Warm=Frame<30;
	const bool Probe=!Warm && !bMiss && Age<20;
	const bool ForceShared=Probe && Age>=10;
	const bool Observe=!Warm && !bMiss && Age>=20 && Age<23;
	if (Age==20 && !Warm && !bMiss) Profile.Calibrate(Revision,Frames.Num(),Direct,Shared);
	const bool Adaptive=!Warm && !bMiss && Age>=23;
	const FEAnimPlan Plan=Selector.Select(Profile,Revision,Frames.Num(),*Quality,Observe);
	const bool UseShared=ForceShared || (Adaptive && Plan.bFeasible && Plan.bShared);
	const TCHAR* Label=Warm?TEXT("warm"):bMiss?TEXT("unavailable"):Probe?(ForceShared?TEXT("forced_shared"):TEXT("forced_direct")):
		Observe?TEXT("observe"):!Plan.bFeasible?TEXT("deficit_probe"):TEXT("automatic");
	if (Adaptive && Plan.bMeasured) ++Auto;
	if (Observe && Plan.bMeasured) ++Observed;
	if (Adaptive && Plan.bShared) ++SharedFrames;
	if (Adaptive && !Plan.bFeasible) ++Deficits;
	// If the envelope is infeasible this study continues forced direct solely to record the deficit.
	const double Submit=FPlatformTime::Seconds();
	if (!Surface.SubmitBatch(Frames,UseShared,Error)) return false;
	const double End=FPlatformTime::Seconds();
	const auto Stats=Surface.ReadSurfaceStats();
	const auto Pool=Surface.ReadPageStats();
	const FEAnimCost Now{FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),
		FPlatformTime::ToMilliseconds(GRenderThreadTime),Stats.UploadBytes,
		2*(int64(Stats.PaletteBytes)+Stats.UploadBytes)+Pool.ReservedBytes};
	// Engine counters describe earlier frames. Discard three frames after every forced transition.
	if (Probe && Age%10>=3 && !Stats.bFallback && !Stats.bReused && Now.GPU>0 && Now.Game>0 && Now.Render>0)
		(ForceShared?Shared:Direct).Add(Now);
	const auto& P=Plan.Decision.Total;
	const auto& D=Profile.Direct.Cost;
	const auto& S=Profile.Shared.Cost;
	const FString Limit=Plan.Decision.Limits.Num()?Plan.Decision.Limits[0].Resource.ToString():TEXT("None");
	CSV+=FString::Printf(TEXT("%s,%d,%llu,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%.6f,%d,%d,%d,"),
		*Case,Frame,uint64(GFrameCounter),Epoch,Age,Label,*Plan.Reason.ToString(),bMiss,Plan.bMeasured,
		Plan.bPredictedShared,UseShared,Plan.bFeasible,*Limit,Profile.Noise,Profile.Confirmations,Direct.Num(),Shared.Num());
	CSV+=FString::Printf(TEXT("%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,"),
		P.Game,P.Render,P.GPU,D.Game,D.Render,D.GPU,S.Game,S.Render,S.GPU,Now.Game,Now.Render,Now.GPU,
		1000.*(Submit-Start),1000.*(End-Submit),Stats.PackMilliseconds);
	CSV+=FString::Printf(TEXT("%d,%d,%d,%d,%lld,%lld,%d,%d,%llu\n"),Stats.Poses,Stats.PrivatePoses,
		Stats.UploadBytes,Stats.PaletteBytes,Pool.ReservedBytes,Now.Resident,Stats.bReused,Stats.bFallback,Stats.Revision);
	TArray<FEAnimPassTrace> Events;
	Surface.ReadPasses(Events);
	for (const auto& E : Events)
	{
		if (E.Serial<=LastPass) continue;
		LastPass=E.Serial;
		PassCSV+=FString::Printf(TEXT("%s,%d,%llu,%llu,%llu,%u,%s,%d,%d,%d,%u,%d,%u,%u,%d\n"),*Case,
			Frame,E.Serial,E.Epoch,E.Revision,E.ViewKey,*E.Shader.ToString(),E.bCapture,E.Poses,E.Instances,E.Triangles,
			E.UploadBytes,E.SurfaceBytes,E.WorkingBytes,E.bVerified);
	}
	++Rows;
	++Age;
	return true;
}

bool FTrialSelector::Save(const FString& Folder) const
{
	UE_LOG(LogTemp,Display,TEXT("TrialSelector %s rows=%d epochs=%d measured_observation=%d measured_automatic=%d automatic_shared=%d deficits=%d"),
		*Case,Rows,Epoch,Observed,Auto,SharedFrames,Deficits);
	return FFileHelper::SaveStringToFile(CSV,*(Folder/(TEXT("Selector-")+Case+TEXT(".csv")))) &&
		FFileHelper::SaveStringToFile(PassCSV,*(Folder/(TEXT("SelectorPass-")+Case+TEXT(".csv")))) && Rows==240;
}
