// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimCadence.h"
#include "EAnimBudget.h"

bool FEAnimVisualError::Fits(const UEAnimQualityProfile& Quality) const
{
	return Samples>0 && Quality.Validate().bSuccess && PeakPx<=Quality.SilhouettePx &&
		FootCm<=Quality.ContactCm && AgeSeconds*1000.<=Quality.MaxAgeMs;
}

bool FEAnimVisualError::Measure(const UEAnimPart& Part,const FEAnimTake& Take,double Exact,double Displayed,
	double Rate,double PixelsPerCm,FName Foot)
{
	const UEAnimRigBinding* Rig=Part.Rig;
	if (!Rig || Rig->Signature()!=Part.RigSignature || !Take.bLoop || Take.RigSignature!=Part.RigSignature ||
		!FMath::IsFinite(Exact) || !FMath::IsFinite(Displayed) || Displayed>Exact || Displayed<0 ||
		!(Rate>0) || !FMath::IsFinite(Rate) || !(PixelsPerCm>0) || !FMath::IsFinite(PixelsPerCm) ||
		Part.Vertices.IsEmpty() || Part.InverseBinds.Num()!=Rig->Joints.Num() || !(Take.Duration>0)) return false;
	const int32 Joint=Rig->FindJoint(Foot);
	TArray<FTransform> Local,A,B;
	if (Joint<0 || !Take.Sample(*Rig,FMath::Fmod(Exact,Take.Duration),Local) ||
		!FEAnimMotion::BuildComponentPose(*Rig,Local,A) || !Take.Sample(*Rig,FMath::Fmod(Displayed,Take.Duration),Local) ||
		!FEAnimMotion::BuildComponentPose(*Rig,Local,B)) return false;
	double Peak=0;
	for (const FEAnimVertex& V : Part.Vertices)
	{
		FVector Movement=FVector::ZeroVector;
		for (int32 I=0; I<V.MaxInfluences; ++I)
		{
			const float Weight=V.GetWeight(I);
			if (Weight==0) continue;
			const int32 J=V.GetJoint(I);
			if (!A.IsValidIndex(J)) return false;
			const FVector Rest(FVector3f(Part.InverseBinds[J].TransformPosition(V.Position)));
			Movement+=(A[J].TransformPosition(Rest)-B[J].TransformPosition(Rest))*Weight;
		}
		if (Movement.ContainsNaN()) return false;
		Peak=FMath::Max(Peak,Movement.Size()*PixelsPerCm);
	}
	PeakPx=FMath::Max(PeakPx,Peak);
	FootCm=FMath::Max(FootCm,FVector::Distance(A[Joint].GetLocation(),B[Joint].GetLocation()));
	AgeSeconds=FMath::Max(AgeSeconds,(Exact-Displayed)/Rate);
	++Samples;
	return true;
}

bool FEAnimCadence::Schedule(TConstArrayView<FEAnimDemand> Requests, uint64 Frame,
	double Now, double UntilNextFrame, int32 MaxPromotions, TArray<FEAnimDue>& Out)
{
	Out.Reset();
	if (MaxPromotions < 0 || !FMath::IsFinite(Now) || Now < 0 ||
		!FMath::IsFinite(UntilNextFrame) || UntilNextFrame < 0) return false;
	TSet<uint64> Seen;
	TArray<int32> Optional;
	TArray<FEAnimDue> Pending;
	Pending.Reserve(Requests.Num());
	for (const FEAnimDemand& R : Requests)
	{
		const FEAnimPlayback* P = R.Playback;
		if (!P || !P->GetProgram() || R.Period < 1 || Seen.Contains(R.Id) ||
			!FMath::IsFinite(R.LastPoseTime) || R.LastPoseTime > Now ||
			!FMath::IsFinite(R.MaxAge) || R.MaxAge < 0 ||
			!FMath::IsFinite(R.PhaseQuantum) || R.PhaseQuantum < 0 ||
			!FMath::IsFinite(R.PhaseOrigin) || !FMath::IsFinite(R.PreviousRate)) return false;
		const auto* State = P->State(P->CurrentState());
		if (!State) return false;
		Seen.Add(R.Id);
		FEAnimDue& D = Pending.AddDefaulted_GetRef();
		D.Id = R.Id;
		D.SampleAt = P->Time();
		D.WakeAfter = P->NextWake();
		const bool Observed = R.bVisible || R.bCaster;
		const bool Exact = R.bPaired || R.bContact || R.bSameStep || !P->Claims.IsEmpty();
		if (Exact) D.Detached=TEXT("Required");
		else if (R.bSteering) D.Detached=TEXT("Steering");
		else if (R.bNewAction || (!R.PreviousState.IsNone() && R.PreviousState!=State->Id)) D.Detached=TEXT("Action");
		else if (R.bSpeedChanged || (R.PreviousRate>=0 && R.PreviousRate!=State->Rate)) D.Detached=TEXT("Speed");
		else if (R.bChanged || P->ActiveResiduals()) D.Detached=TEXT("Changed");
		else if (D.WakeAfter <= UntilNextFrame) D.Detached=TEXT("Boundary");
		else if ((R.Error || R.Quality) && (!R.Error || !R.Quality || !R.Error->Fits(*R.Quality) ||
			R.MaxAge*1000.>R.Quality->MaxAgeMs)) D.Detached=TEXT("Tolerance");
		const bool Detach=!D.Detached.IsNone();
		D.bDecision = Detach || P->GetTracks().Num() > 1;
		D.Age = R.LastPoseTime < 0 ? 0 : Now - R.LastPoseTime;
		const bool Approximate = Observed && !Detach && R.bApprovedLoop && R.MaxAge > 0 &&
			State->bLoop && State->Clock == EEAnimClock::Source && P->GetTracks().Num() == 1;
		D.bRequired = Exact || (Observed && (!Approximate || R.LastPoseTime < 0 || D.Age + UntilNextFrame > R.MaxAge));
		D.bPose = D.bRequired;
		if (!D.bPose && Approximate && FEAnimBudget::NeedsVisual(int32(R.Id % R.Period),Frame % R.Period,
			R.Period,R.bVisible,R.bCaster,false)) Optional.Add(Pending.Num()-1);
		if (Approximate && R.PhaseQuantum > 0 && State->Rate > 0)
		{
			double Offset = FMath::Fmod(D.SampleAt-R.PhaseOrigin,R.PhaseQuantum);
			if (Offset<0) Offset+=R.PhaseQuantum;
			if (Offset<=D.SampleAt && Offset / State->Rate + UntilNextFrame <= R.MaxAge)
			{
				D.bGroupedPhase = true;
				D.PhaseLag=Offset/State->Rate;
				D.SampleAt -= Offset;
			}
		}
	}
	Optional.Sort([&](int32 A, int32 B)
	{
		return Pending[A].Age != Pending[B].Age ? Pending[A].Age > Pending[B].Age :
			Pending[A].Id < Pending[B].Id;
	});
	for (int32 I = 0; I < FMath::Min(MaxPromotions,Optional.Num()); ++I) Pending[Optional[I]].bPose = true;
	for (FEAnimDue& D : Pending)
		if (!D.bPose) { D.bGroupedPhase = false; D.SampleAt = -1; D.PhaseLag=0; }
	Out = MoveTemp(Pending);
	return true;
}
