// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProviders.h"

namespace EAnimContactGraph
{
	static bool Order(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimConstraint> Constraints,
		TArray<const FEAnimConstraint*>& Sorted)
	{
		TArray<const FEAnimConstraint*> Pending;
		TSet<int32> Outputs;
		TSet<FName> Names;
		for (const auto& C : Constraints)
		{
			const int32 Joint = Rig.FindJoint(C.Joint);
			if (C.Id.IsNone() || Names.Contains(C.Id) || Joint < 0 || Outputs.Contains(Joint) ||
				(!C.Driver.IsNone() && Rig.FindJoint(C.Driver) < 0) ||
				C.Target.ContainsNaN() || C.Pole.ContainsNaN() || C.HingeAxis.ContainsNaN() ||
				C.Allowed.ContainsNaN() || C.Allowed.GetMin() < 0 || C.Allowed.GetMax() > 1 ||
				C.Iterations < 1 || C.Iterations > 12 || !(C.Weight >= 0 && C.Weight <= 1) ||
				!(C.LimitDegrees >= 0 && C.LimitDegrees <= 180) ||
				!FMath::IsFinite(C.MaxDistance) || C.MaxDistance < 0 || !FMath::IsFinite(C.ReleaseSeconds) ||
				C.ReleaseSeconds < 0 || !FMath::IsFinite(C.WarpStart) || !FMath::IsFinite(C.WarpEnd) ||
				C.WarpEnd <= C.WarpStart) return false;
			Outputs.Add(Joint);
			Names.Add(C.Id);
			Pending.Add(&C);
		}
		Pending.StableSort([](const auto& A, const auto& B){ return A.Priority > B.Priority; });
		while (Pending.Num())
		{
			const int32 Next = Pending.IndexOfByPredicate([&](const auto* C)
			{
				for (int32 J = Rig.FindJoint(C->Driver); J >= 0; J = Rig.Joints[J].Parent)
					if (Outputs.Contains(J)) return false;
				return true;
			});
			if (Next == INDEX_NONE) return false;
			Sorted.Add(Pending[Next]);
			Outputs.Remove(Rig.FindJoint(Pending[Next]->Joint));
			Pending.RemoveAt(Next);
		}
		return true;
	}
}

FEFResult FEAnimContacts::Validate(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimConstraint> Constraints)
{
	TArray<const FEAnimConstraint*> Sorted;
	return EAnimContactGraph::Order(Rig,Constraints,Sorted) ? FEFResult::Success(TEXT("Animation")) :
		FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Invalid contact settings, repeated output or cyclic driver hierarchy"));
}

static bool EAnimSolveOrdered(const UEAnimRigBinding& Rig,TConstArrayView<const FEAnimConstraint*> Sorted,
	TArray<FTransform>& Pose, TMap<FName,double>* Errors, const TMap<FName,FVector>* Targets, FEAnimContactReport* Report,
	const TBitArray<>* Fence)
{
	if (Pose.Num() != Rig.Joints.Num()) return false;
	TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedAnimation_Contacts);
	if (Errors) Errors->Reset();
	auto Offset = [Targets](const FEAnimConstraint& C)
	{
		const FVector* Value = Targets ? Targets->Find(C.Id) : nullptr;
		return Value ? *Value : C.Target;
	};
	TSet<int32> Protected;
	if (Fence) for (TConstSetBitIterator<> It(*Fence); It; ++It) Protected.Add(It.GetIndex());
	for (const auto* Item : Sorted)
	{
		const auto& C = *Item;
		if (C.Weight <= 0) continue;
		const int32 End = Rig.FindJoint(C.Joint);
		const int32 Driver = Rig.FindJoint(C.Driver);
		if (!Pose.IsValidIndex(End) || (!C.Driver.IsNone() && Driver < 0)) return false;
		const FVector Goal = Driver < 0 ? Offset(C) : Pose[Driver].TransformPosition(Offset(C));
		const FVector Target = FMath::Lerp(Pose[End].GetLocation(), Goal, double(C.Weight));
		const int32 Mid = Rig.Joints[End].Parent;
		const int32 Start = Mid < 0 ? INDEX_NONE : Rig.Joints[Mid].Parent;
		if (Report)
		{
			// Test the triangle inequalities before solving, including a locked ancestor or a torso pass.
			const int32 Depth = C.Iterations>1 ? 3 : (C.HingeAxis.IsNearlyZero()?2:1);
			int32 Anchor = End;
			double Length=0, Longest=0;
			for (int32 K=0; K<Depth; ++K)
			{
				const int32 Parent = Rig.Joints[Anchor].Parent;
				if (Parent<0 || Protected.Contains(Parent)) break;
				const double Segment = FVector::Distance(Pose[Parent].GetLocation(),Pose[Anchor].GetLocation());
				Longest = FMath::Max(Longest,Segment);
				Length += Segment;
				Anchor=Parent;
			}
			const double Range = FVector::Distance(Goal,Pose[Anchor].GetLocation());
			if (Range>Length+.001 || Range<2*Longest-Length-.001) Report->OutsideReach.Add(C.Id);
			Report->Passes.Add(C.Id,1);
		}
		TMap<int32,double> Spent;
		auto RotateChain = [&](int32 Joint, const FVector& From, const FVector& To)
		{
			if (Joint < 0 || Protected.Contains(Joint) || From.IsNearlyZero() || To.IsNearlyZero()) return;
			const FVector Origin = Pose[Joint].GetLocation();
			FQuat Q;
			if (C.HingeAxis.IsNearlyZero())
				Q = FQuat::FindBetweenVectors(From, To).GetNormalized();
			else
			{
				const FVector Axis = Pose[Joint].GetRotation().RotateVector(C.HingeAxis.GetSafeNormal());
				const FVector U = FVector::VectorPlaneProject(From,Axis).GetSafeNormal();
				const FVector V = FVector::VectorPlaneProject(To,Axis).GetSafeNormal();
				if (U.IsNearlyZero() || V.IsNearlyZero()) return;
				Q = FQuat(Axis,FMath::Atan2(Axis | (U ^ V), U | V));
			}
			const double Angle = Q.GetAngle();
			double& Used = Spent.FindOrAdd(Joint);
			const double Step = FMath::Min(Angle,FMath::DegreesToRadians(double(C.LimitDegrees)) - Used);
			if (Step <= UE_SMALL_NUMBER) return;
			Used += Step;
			if (Report) Report->MaxCorrectionDegrees = FMath::Max(Report->MaxCorrectionDegrees,FMath::RadiansToDegrees(Used));
			const FQuat Rotation = FQuat::Slerp(FQuat::Identity,Q,Step/Angle);
			TBitArray<> Changed(false, Pose.Num());
			Changed[Joint] = true;
			for (int32 I = Joint; I < Pose.Num(); ++I)
			{
				const int32 Parent = Rig.Joints[I].Parent;
				if (I != Joint && (Parent < 0 || !Changed[Parent])) continue;
				Changed[I] = true;
				Pose[I].SetTranslation(Origin + Rotation.RotateVector(Pose[I].GetLocation() - Origin));
				Pose[I].SetRotation((Rotation * Pose[I].GetRotation()).GetNormalized());
			}
		};
		if (Start >= 0 && !Protected.Contains(Start) && C.HingeAxis.IsNearlyZero())
		{
			const FVector A = Pose[Start].GetLocation();
			const FVector B = Pose[Mid].GetLocation();
			const double L1 = (B - A).Size(), L2 = (Pose[End].GetLocation() - B).Size();
			const FVector Aim = (Target - A).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			FVector Pole = FVector::VectorPlaneProject(C.Pole, Aim).GetSafeNormal();
			if (Pole.IsNearlyZero()) { FVector Other; Aim.FindBestAxisVectors(Pole, Other); }
			const double D = FMath::Max(UE_SMALL_NUMBER, FMath::Clamp((Target - A).Size(), FMath::Abs(L1 - L2), L1 + L2));
			const double Along = (L1*L1 + D*D - L2*L2) / (2*D);
			const double Height = FMath::Sqrt(FMath::Max(0., L1*L1 - Along*Along));
			// Tiny quantization differences should not reorient the entire chain toward the pole.
			if (!Pose[End].GetLocation().Equals(Target, .01)) RotateChain(Start, B - A, Aim * Along + Pole * Height);
		}
		if (Mid >= 0)
		{
			const FVector B = Pose[Mid].GetLocation();
			RotateChain(Mid, Pose[End].GetLocation() - B, Target - B);
		}
		// Optional bounded CCD extends the analytic result through one torso joint.
		for (int32 Pass = 1; Pass < C.Iterations && !Pose[End].GetLocation().Equals(Target,.01); ++Pass)
		{
			if (Report) Report->Passes.FindChecked(C.Id)=Pass+1;
			int32 Joint = Mid;
			for (int32 Depth = 0; Joint >= 0 && Depth < 3; ++Depth)
			{
				const FVector Origin = Pose[Joint].GetLocation();
				RotateChain(Joint,Pose[End].GetLocation()-Origin,Target-Origin);
				Joint = Rig.Joints[Joint].Parent;
			}
		}
		if (C.Deadline == EEAnimDeadline::SameStep)
			for (int32 I = End; I >= 0; I = Rig.Joints[I].Parent) Protected.Add(I);
	}
	if (Errors) for (const auto* Item : Sorted)
	{
		const auto& C = *Item;
		if (C.Weight<=0) continue;
		const int32 D = Rig.FindJoint(C.Driver);
		const FVector Goal = D < 0 ? Offset(C) : Pose[D].TransformPosition(Offset(C));
		Errors->Add(C.Id,FVector::Distance(Goal,Pose[Rig.FindJoint(C.Joint)].GetLocation()));
	}
	return true;
}

bool FEAnimContacts::Solve(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimConstraint> Constraints,
	TArray<FTransform>& Pose, TMap<FName,double>* Errors, const TBitArray<>* Fence)
{
	if (Errors) Errors->Reset();
	if (Pose.Num()!=Rig.Joints.Num()) return false;
	if (!Constraints.Num()) return true;
	TArray<const FEAnimConstraint*> Sorted;
	return EAnimContactGraph::Order(Rig,Constraints,Sorted) && EAnimSolveOrdered(Rig,Sorted,Pose,Errors,nullptr,nullptr,Fence);
}

bool FEAnimContactPlan::Compile(const UEAnimRigBinding& Rig,TConstArrayView<FEAnimConstraint> Rules)
{
	Ordered.Reset();
	Required.Reset();
	TArray<const FEAnimConstraint*> Sorted;
	FString Error;
	if (!Rig.Validate(Error) || !EAnimContactGraph::Order(Rig,Rules,Sorted)) return false;
	Signature = Rig.Signature();
	Required.Init(false,Rig.Joints.Num());
	for (const auto* Item : Sorted)
	{
		Ordered.Add(*Item);
		if (Item->Deadline!=EEAnimDeadline::SameStep || Item->Weight<=0) continue;
		for (FName Name : {Item->Joint,Item->Driver})
			for (int32 J=Rig.FindJoint(Name); J>=0; J=Rig.Joints[J].Parent) Required[J]=true;
	}
	return true;
}

bool FEAnimContactPlan::Solve(const UEAnimRigBinding& Rig,TArray<FTransform>& Pose,
	const TMap<FName,FVector>& Targets,FEAnimContactReport& Report,const TBitArray<>* Fence) const
{
	Report = {};
	if (Required.Num()!=Rig.Joints.Num() || !Required.Num() || Rig.Signature()!=Signature) return false;
	for (const auto& Pair : Targets)
		if (Pair.Value.ContainsNaN() || !Ordered.ContainsByPredicate([&](const auto& C){return Pair.Key==C.Id;})) return false;
	TArray<const FEAnimConstraint*,TInlineAllocator<8>> Sorted;
	for (const auto& C : Ordered) Sorted.Add(&C);
	return EAnimSolveOrdered(Rig,Sorted,Pose,&Report.ResidualCm,&Targets,&Report,Fence);
}

bool FEAnimWarp::Follow(const UEAnimRigBinding& Rig,const FEAnimTake& Take,const FEAnimConstraint& Contact,
	double Time,FName Socket,const FTransform& MeshInMover,const FTransform* Target,
	TFunctionRef<FTransform(const FTransform&)> Move)
{
	if (!(Time>LastTime) || Take.RootPolicy!=EEAnimRootPolicy::Extract || Take.RigSignature!=Rig.Signature() ||
		!MeshInMover.IsValid() || !MeshInMover.GetScale3D().Equals(FVector::OneVector) ||
		Contact.WarpStart<0 || Contact.WarpEnd>Take.Duration) return false;
	FTransform Previous,Current,AtContact,Anchor;
	TArray<FTransform> Local,Pose;
	if (!Take.SampleRoot(Rig,LastTime,Previous) || !Take.SampleRoot(Rig,Time,Current) ||
		!Take.SampleRoot(Rig,Contact.WarpEnd,AtContact) || !Take.Sample(Rig,Contact.WarpEnd,Local) ||
		!FEAnimMotion::BuildComponentPose(Rig,Local,Pose) || !Rig.SocketTransform(Socket,Pose,Anchor)) return false;
	const FTransform Delta = MeshInMover.Inverse() * Current.GetRelativeTransform(Previous) * MeshInMover;
	// Project the contact socket through the remaining baked travel. This also works after a hitch past the marker.
	const FTransform Projected = Anchor * AtContact.GetRelativeTransform(Current) * MeshInMover;
	return Align(Contact,Time,Delta,Projected,Target,Move);
}

bool FEAnimPlants::Resolve(const FEAnimConstraint& Input, double Time, FVector EffectorWorld,
	const FTransform& MeshWorld, const FTransform* Support, FEAnimConstraint& Output)
{
	if (!FMath::IsFinite(Time) || EffectorWorld.ContainsNaN() || !MeshWorld.IsValid() || (Support && !Support->IsValid())) return false;
	if (Time < LastTime) Anchors.Reset();
	LastTime = Time;
	Output = Input;
	if (!Input.bPlant) return true;
	if (Time < Input.WarpStart || Time > Input.WarpEnd + Input.ReleaseSeconds)
	{
		Anchors.Remove(Input.Id);
		Output.Weight = 0;
		return true;
	}
	FAnchor* Anchor = Anchors.Find(Input.Id);
	if (Support && Time <= Input.WarpEnd)
	{
		if (!Anchor) Anchor = &Anchors.Add(Input.Id, {Support->InverseTransformPosition(EffectorWorld),EffectorWorld,Time});
		Anchor->LastWorld = Support->TransformPosition(Anchor->Point);
		Anchor->LastSeen = Time;
	}
	else if (!Anchor || Time - Anchor->LastSeen >= Input.ReleaseSeconds)
	{
		Anchors.Remove(Input.Id);
		Output.Weight = 0;
		return true;
	}
	else Output.Weight *= 1.f - float(Time - Anchor->LastSeen)/Input.ReleaseSeconds;
	Output.Driver = NAME_None;
	Output.Target = MeshWorld.InverseTransformPosition(Anchor->LastWorld);
	return true;
}

bool FEAnimWarp::Align(const FEAnimConstraint& Contact, double Time, const FTransform& Travel,
	const FTransform& ContactInMover, const FTransform* Target, TFunctionRef<FTransform(const FTransform&)> Move)
{
	Allowed = Contact.Allowed;
	MaxDistance = Contact.MaxDistance;
	return Step(Time,Contact.WarpStart,Contact.WarpEnd,Travel,ContactInMover,Target,Move);
}

bool FEAnimWarp::Step(double Time, double Start, double End, const FTransform& Travel,
	const FTransform& ContactInMover, const FTransform* Target, TFunctionRef<FTransform(const FTransform&)> Move)
{
	if (!(Time > LastTime) || !(End > Start) || !FMath::IsFinite(Time) || Travel.ContainsNaN() ||
		!ContactInMover.IsValid() || (Target && !Target->IsValid()) || MaxDistance < 0 ||
		!FMath::IsFinite(MaxDistance) || Allowed.ContainsNaN() || Allowed.GetMin()<0 || Allowed.GetMax()>1 ||
		!FMath::IsFinite(Start) || !FMath::IsFinite(End) || !Travel.IsValid() || !Accepted.IsValid()) return false;
	if (RemainingDistance < 0) RemainingDistance = MaxDistance;
	Requested = Travel * Accepted;
	const double A = FMath::Clamp(LastTime, Start, End);
	const double B = FMath::Clamp(Time, Start, End);
	if (Target && B > A)
	{
		const double Weight = (B - A) / (End - A);
		const FVector Error = Target->GetLocation() - (ContactInMover * Requested).GetLocation();
		const FVector Correction = (Error * Allowed).GetClampedToMaxSize(RemainingDistance) * Weight;
		RemainingDistance = FMath::Max(0.,RemainingDistance - Correction.Size());
		Requested.AddToTranslation(Correction);
	}
	LastTime = Time;
	bLostTarget = !Target && B > A;
	const FTransform Moved = Move(Requested);
	if (!Moved.IsValid()) return false;
	Accepted = Moved;
	Blocked = Requested.GetLocation()-Accepted.GetLocation();
	Residual = Target ? Target->GetLocation()-(ContactInMover*Accepted).GetLocation() : FVector::ZeroVector;
	return true;
}
