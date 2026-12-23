// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimScheduler.h"
#include "EAnimProgram.h"

namespace EAnimSchedule
{
	static FEAnimCost Limits(const UEAnimQualityProfile& Quality)
	{
		return {Quality.GameThreadMs, Quality.GpuMs, Quality.RenderThreadMs,
			int64(Quality.UploadMiB) << 20, int64(Quality.ResidentMiB) << 20};
	}

	static bool Estimate(TConstArrayView<FEAnimCost> Rows,FEAnimCost& Out,double& Noise)
	{
		if (Rows.Num()<5) return false;
		TArray<double> GT, RT, GPU;
		for (const auto& Row : Rows)
		{
			if (!Row.Valid() || Row.Game<=0 || Row.GPU<=0 || Row.Render<=0) return false;
			GT.Add(Row.Game); RT.Add(Row.Render); GPU.Add(Row.GPU);
			Out.Upload=FMath::Max(Out.Upload,Row.Upload);
			Out.Resident=FMath::Max(Out.Resident,Row.Resident);
		}
		auto EstimateChannel = [&](TArray<double>& Samples)
		{
			Samples.Sort();
			const double Median=Samples[Samples.Num()/2];
			const double P90=Samples[FMath::CeilToInt(.90*Samples.Num())-1];
			for (double& V : Samples) V=FMath::Abs(V-Median);
			Samples.Sort();
			Noise=FMath::Max(Noise,2.*Samples[Samples.Num()/2]/Median);
			return P90;
		};
		Out.Game=EstimateChannel(GT);
		Out.Render=EstimateChannel(RT);
		Out.GPU=EstimateChannel(GPU);
		return true;
	}
}

bool FEAnimMeasurements::Calibrate(const FString& DeviceWorkload,int32 Count,TConstArrayView<FEAnimCost> ForcedDirect,
	TConstArrayView<FEAnimCost> ForcedShared)
{
	*this=FEAnimMeasurements{};
	Noise=.01;
	if (DeviceWorkload.IsEmpty() || Count<2 || !EAnimSchedule::Estimate(ForcedDirect,Direct.Cost,Noise) ||
		!EAnimSchedule::Estimate(ForcedShared,Shared.Cost,Noise) || !(Noise<1.)) return false;
	Revision=DeviceWorkload;
	Population=Count;
	Direct.Name=TEXT("Direct");
	Shared.Name=TEXT("Shared");
	Confirmations=FMath::Clamp(FMath::CeilToInt(Noise*20.),2,8);
	return true;
}

FEAnimDecision FEAnimScheduler::SelectCells(TConstArrayView<FEAnimCell> Cells,const UEAnimQualityProfile& Quality,int32 Probes)
{
	if (!Quality.Validate().bSuccess) return {};
	TArray<TArray<FEAnimCandidate>> Groups;
	for (const auto& Cell : Cells)
	{
		auto& Options=Groups.AddDefaulted_GetRef();
		const auto& M=Cell.Profile;
		if (Cell.Count<=0) continue;
		if (!Cell.Revision.IsEmpty() && Cell.Revision==M.Revision && Cell.Count==M.Population)
		{
			Options={M.Direct,M.Shared};
			Options[0].bQualified &= !M.Direct.Name.IsNone();
			Options[1].bQualified &= !M.Shared.Name.IsNone() && M.Shared.Name!=M.Direct.Name;
			Options[1].bAvailable &= !Cell.bPrivate && Cell.Count>1;
		}
		else if (Cell.Baseline.IsSet() && !Cell.Baseline->Name.IsNone()) Options.Add(Cell.Baseline.GetValue());
	}
	return FEAnimBudget::Select(Groups,EAnimSchedule::Limits(Quality),Probes);
}

FEAnimPlan FEAnimScheduler::Select(const FEAnimMeasurements& M, const FString& CurrentRevision,
	int32 Population, const UEAnimQualityProfile& Quality, bool bObserve)
{
	FEAnimPlan P;
	if (!Quality.Validate().bSuccess || Population<=0)
	{
		*this=FEAnimScheduler{};
		P.bFeasible=false;
		P.Reason=TEXT("InvalidProfile");
		return P;
	}
	const auto Cap=EAnimSchedule::Limits(Quality);
	const TArray<double> Tolerances{Quality.MaxAgeMs,Quality.ContactCm,Quality.ContactDegrees,Quality.SilhouettePx,Quality.VelocityPx};
	if (Revision != CurrentRevision || Population != Count || FrozenCost!=Cap || FrozenTolerance!=Tolerances)
	{
		FrozenCost=Cap;
		FrozenTolerance=Tolerances;
		bSharing = false;
		Streak = 0;
		Count = Population;
		Revision = CurrentRevision;
	}
	if (M.Revision.IsEmpty() || M.Revision != Revision || M.Population != Count)
	{
		bSharing = false;
		Streak = 0;
		P.Reason = TEXT("NoMatchingMeasurement");
		if (!M.Direct.bQualified || !M.Direct.bAvailable || !M.Direct.bAccurate || !M.Direct.bOnTime)
		{
			P.bFeasible=false;
			P.Reason=TEXT("DirectUnavailable");
		}
		return P;
	}
	P.bMeasured = true;
	if (!(M.Noise >= 0 && M.Noise < 1) || M.Confirmations < 1 ||
		M.Direct.Name.IsNone() || M.Shared.Name.IsNone() || M.Direct.Name == M.Shared.Name)
	{
		bSharing = false;
		Streak = 0;
		P.bFeasible = false;
		P.Reason = TEXT("InvalidProfile");
		return P;
	}
	auto Options = TArray<FEAnimCandidate>{M.Direct,M.Shared};
	Options[1].bAvailable &= Count > 1;
	auto Cost = [](const FEAnimCandidate& C){ return C.Shared.IsNone() ? C.Cost : C.Cost + C.Common; };
	auto Available = [&](const FEAnimCandidate& C)
	{
		return C.bQualified && C.bAvailable && C.bAccurate && C.bOnTime && C.Cost.Valid() && C.Common.Valid()
			&& Cost(C).Limit(Cap).IsNone();
	};
	P.Decision = FEAnimBudget::Select(MakeArrayView(&Options,1), Cap, 2);
	if (P.Decision.Indices.IsEmpty())
	{
		bSharing = false;
		Streak = 0;
		P.bFeasible = false;
		P.Reason = TEXT("Deficit");
		return P;
	}
	P.bPredictedShared = P.Decision.Indices[0] == 1;
	const auto& Incumbent = Options[bSharing ? 1 : 0];
	if (bObserve)
	{
		P.bFeasible = Available(Options[0]);
		P.Reason = TEXT("Observed");
		return P;
	}
	if (!Available(Incumbent))
	{
		Streak = 0;
		bSharing = P.bPredictedShared;
		P.Reason = TEXT("Ineligible");
	}
	else if (bSharing == P.bPredictedShared)
	{
		Streak = 0;
		P.Reason = TEXT("Retained");
	}
	else
	{
		const auto Pressure = [&](const FEAnimCost& CostValue)
		{
			return CostValue.Game / Cap.Game + CostValue.Render / Cap.Render + CostValue.GPU / Cap.GPU +
				double(CostValue.Upload) / Cap.Upload + double(CostValue.Resident) / Cap.Resident;
		};
		if (Pressure(P.Decision.Total) >= (1 - M.Noise) * Pressure(Cost(Incumbent)))
		{
			Streak = 0;
			P.Reason = TEXT("Noise");
		}
		else if (++Streak >= M.Confirmations)
		{
			bSharing = P.bPredictedShared;
			Streak = 0;
			P.Reason = TEXT("Switched");
		}
		else P.Reason = TEXT("Measuring");
	}
	P.bShared = bSharing;
	return P;
}

bool FEAnimScheduler::Submit(UEAnimSurfaceComponent& Surface, const TArray<FEAnimSurfaceFrame>& Frames,
	const FEAnimMeasurements& Measurements, const FString& CurrentRevision,
	const UEAnimQualityProfile& Quality, FEAnimPlan& Plan, FString& Error, bool bObserve)
{
	Plan = Select(Measurements, CurrentRevision, Frames.Num(), Quality, bObserve);
	if (!Plan.bFeasible)
	{
		Error = TEXT("No qualified pose plan: ") + Plan.Reason.ToString();
		return false;
	}
	return Surface.SubmitBatch(Frames, Plan.bShared, Error);
}
