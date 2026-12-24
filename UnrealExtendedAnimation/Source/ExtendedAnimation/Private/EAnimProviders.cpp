// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProviders.h"

SIZE_T FEAnimFace::HistoryBytes() const
{
	return Controls.GetAllocatedSize()+Shapes.GetAllocatedSize()+PreviousShapes.GetAllocatedSize()+
		Parameters.GetAllocatedSize()+Rotations.GetAllocatedSize();
}

bool FEAnimFace::Submit(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimChannel> Channels, FName InHead,
	int64 InSerial, double Seconds, const TMap<FName,float>& Values, float Confidence)
{
	if (InSerial <= 0 || InSerial < Serial || !FMath::IsFinite(Seconds) || Seconds < 0 ||
		(InSerial == Serial && Seconds < LastInput) || !(Confidence >= 0 && Confidence <= 1) ||
		!Channels.ContainsByPredicate([&](const auto& C){ return C.Head == InHead; })) return false;
	for (const auto& Pair : Values)
		if (!FMath::IsFinite(Pair.Value) || !Channels.ContainsByPredicate([&](const auto& C){ return C.InputName() == Pair.Key; }))
			return false;
	const bool bNewLine = InSerial != Serial;
	const bool bReset = bNewLine || InHead != Head;
	if (bNewLine) Controls.Reset();
	Head = InHead;
	Serial = InSerial;
	LastInput = Seconds;
	for (const auto& Pair : Values) Controls.Add(Pair.Key, FControl{Pair.Value, Confidence, Seconds});
	Sample(Rig, Channels, Seconds, bReset);
	return true;
}

void FEAnimFace::Sample(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimChannel> Channels, double Seconds, bool bReset)
{
	if (Clock != Seconds) PreviousShapes = Shapes;
	Clock = Seconds;
	Shapes.Reset();
	// A replacement head need not drive every parameter the old head used.
	for (auto& Pair : Parameters) Pair.Value = 0.f;
	Rotations.Reset();
	for (const auto& C : Channels)
	{
		if (C.Head != Head) continue;
		const FRichCurve* Curve = C.Curve.GetRichCurveConst();
		float Weight = Curve && Curve->GetNumKeys() ? Curve->Eval(float(Clock), C.Fallback) : C.Fallback;
		if (!FMath::IsFinite(Weight)) Weight = C.Fallback;
		if (const FControl* Input = Controls.Find(C.InputName()))
		{
			const double Age = Clock - Input->Time;
			if (Age >= 0 && FMath::IsFinite(Input->Value) && FMath::IsFinite(Input->Confidence))
			{
				const float Fade = Age <= C.MaxAge ? 1.f :
					(C.FadeSeconds > 0 ? FMath::Clamp(1.f - float(Age - C.MaxAge) / C.FadeSeconds, 0.f, 1.f) : 0.f);
				Weight = FMath::Lerp(Weight, Input->Value, Fade * FMath::Clamp(Input->Confidence, 0.f, 1.f));
			}
		}
		Weight = FMath::Clamp(Weight, 0.f, 1.f);
		if (!C.Shape.IsNone()) Shapes.Add(C.Shape, Weight);
		if (!C.Parameter.IsNone()) Parameters.Add(C.Parameter, Weight);
		const int32 Joint = Rig.FindJoint(C.Joint);
		if (Joint != INDEX_NONE && !C.Axis.IsNearlyZero())
		{
			const FQuat Q(C.Axis.GetSafeNormal(), FMath::DegreesToRadians(C.Degrees * Weight));
			FQuat& R = Rotations.FindOrAdd(Joint, FQuat::Identity);
			R = (R * Q).GetNormalized();
		}
	}
	if (bReset) PreviousShapes = Shapes;
}

void FEAnimFace::Pose(TArray<FTransform>& Local) const
{
	for (const auto& Pair : Rotations)
		if (Local.IsValidIndex(Pair.Key))
			Local[Pair.Key].SetRotation((Local[Pair.Key].GetRotation() * Pair.Value).GetNormalized());
}

void FEAnimFace::Apply(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimChannel> Channels, FName InHead,
	double Now, TArray<FTransform>& Local)
{
	const bool bReset = InHead != Head;
	Head = InHead;
	Sample(Rig, Channels, Now, bReset);
	Pose(Local);
}

bool FEAnimDynamics::Velocity(const FTransform& First, const FTransform& Second, double Delta,
	FVector& Linear, FVector& AngularRadians)
{
	Linear = AngularRadians = FVector::ZeroVector;
	if (!(Delta > UE_SMALL_NUMBER) || !FMath::IsFinite(Delta) || First.ContainsNaN() || Second.ContainsNaN()) return false;
	FQuat Q = (Second.GetRotation() * First.GetRotation().Inverse()).GetNormalized();
	if (Q.W < 0) Q = Q * -1.;
	AngularRadians = Q.ToRotationVector() / Delta;
	Linear = (Second.GetLocation() - First.GetLocation()) / Delta;
	return true;
}

FVector FEAnimDynamics::DriveRevolutions(const FQuat& ConstraintWorld, FVector ParentRad, FVector ChildRad)
{
	return ConstraintWorld.UnrotateVector(ChildRad - ParentRad) / (2 * UE_DOUBLE_PI);
}

bool FEAnimDynamics::Recover(const UEAnimRigBinding& Rig, TConstArrayView<FEAnimBody> Bindings,
	const TMap<FName,FTransform>& WorldBodies, const FTransform& MeshWorld, TArray<FTransform>& Locals)
{
	if (Locals.Num() != Rig.Joints.Num() || MeshWorld.ContainsNaN()) return false;
	TMap<int32, FTransform> Overrides;
	for (const auto& B : Bindings)
	{
		const auto* Body = WorldBodies.Find(B.Id);
		const int32 J = Rig.FindJoint(B.Joint);
		if (!Body || Body->ContainsNaN() || J < 0 || Overrides.Contains(J)) return false;
		Overrides.Add(J, (B.Offset.Inverse() * *Body).GetRelativeTransform(MeshWorld));
	}
	TArray<FTransform> Components;
	for (int32 I = 0; I < Rig.Joints.Num(); ++I)
	{
		const int32 P = Rig.Joints[I].Parent;
		const FTransform Parent = P < 0 ? FTransform::Identity : Components[P];
		if (const auto* Joint = Overrides.Find(I)) Locals[I] = Joint->GetRelativeTransform(Parent);
		Components.Add(Locals[I] * Parent);
	}
	return true;
}

FVector FEAnimFabric::Rebase(FVector Position, FVector Origin, double Scale, FVector ReferenceOrigin)
{
	return Position * Scale + (Origin - ReferenceOrigin);
}

void FEAnimFabric::Reset()
{
	Topology = NAME_None;
	Failure = NAME_None;
	bTransported = false;
	LastDriver = FTransform::Identity;
	Signature = 0;
	bReseeded = false;
	StretchCm = PenetrationCm = PeakSpeed = 0;
	Previous.Empty();
	Current.Empty();
	Normals.Empty();
	Velocity.Empty();
	Bounds.Init();
}

SIZE_T FEAnimFabric::StateBytes() const
{
	return Current.GetAllocatedSize()+Previous.GetAllocatedSize()+Velocity.GetAllocatedSize()+Normals.GetAllocatedSize();
}

bool FEAnimFabric::RebaseHistory(TArray<FVector>& CurrentPositions, TArray<FVector>& PriorPositions,
	FVector Origin, double Scale, FVector PriorOrigin, double PriorScale, FVector ReferenceOrigin)
{
	if (&CurrentPositions == &PriorPositions || CurrentPositions.Num() != PriorPositions.Num() ||
		Origin.ContainsNaN() || PriorOrigin.ContainsNaN() || ReferenceOrigin.ContainsNaN() ||
		!FMath::IsFinite(Scale) || !FMath::IsFinite(PriorScale) || Scale <= 0 || PriorScale <= 0) return false;
	for (int32 I = 0; I < CurrentPositions.Num(); ++I)
	{
		CurrentPositions[I] = Rebase(CurrentPositions[I],Origin,Scale,ReferenceOrigin);
		PriorPositions[I] = Rebase(PriorPositions[I],PriorOrigin,PriorScale,ReferenceOrigin);
	}
	return true;
}

bool FEAnimFabric::Transfer(const FEAnimGarment& G, const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Pose,
	TConstArrayView<int32> NewToOld, SIZE_T ByteLimit)
{
	if (G.Rest.Num() != NewToOld.Num() || Current.Num() != Velocity.Num() || Current.Num() != Previous.Num() ||
		StateBytes() + SIZE_T(G.Rest.Num())*4*sizeof(FVector) > ByteLimit) return false;
	TBitArray<> Used(false,Current.Num());
	for (int32 Source : NewToOld)
	{
		if (!Current.IsValidIndex(Source) || Used[Source]) return false;
		Used[Source] = true;
	}
	FEAnimFabric Next;
	if (!Next.Simulate(G,Rig,Pose,0,{}) || StateBytes()+Next.StateBytes() > ByteLimit) return false;
	for (int32 I = 0; I < NewToOld.Num(); ++I)
	{
		Next.Current[I] = Current[NewToOld[I]];
		Next.Velocity[I] = Velocity[NewToOld[I]];
	}
	if (!Next.Simulate(G,Rig,Pose,0,{})) return false;
	for (const auto& T : G.Triangles)
		if (((Next.Current[T.Y]-Next.Current[T.X]) ^ (Next.Current[T.Z]-Next.Current[T.X])).IsNearlyZero()) return false;
	for (int32 I = 0; I < NewToOld.Num(); ++I) Next.Previous[I] = Previous[NewToOld[I]];
	*this = MoveTemp(Next);
	return true;
}

bool FEAnimFabric::Simulate(const FEAnimGarment& G, const UEAnimRigBinding& Rig, TConstArrayView<FTransform> Pose,
	double Seconds, TConstArrayView<FSphere> Colliders, bool bTeleport)
{
	return SimulateWithAcceleration(G,Rig,Pose,Seconds,Colliders,FVector::ZeroVector,bTeleport);
}

bool FEAnimFabric::SimulateWithAcceleration(const FEAnimGarment& G, const UEAnimRigBinding& Rig,
	TConstArrayView<FTransform> Pose, double Seconds, TConstArrayView<FSphere> Colliders,
	const FVector& Acceleration, bool bTeleport)
{
	Failure = TEXT("InvalidStep");
	bTransported = false;
	if (Acceleration.ContainsNaN() || !FMath::IsFinite(Seconds) || Seconds < 0 || G.Rest.IsEmpty() || Pose.Num() != Rig.Joints.Num() ||
		!(G.Stiffness >= 0 && G.Stiffness <= 1)) return false;
	Failure = TEXT("InvalidDriver");
	const int32 Driver = Rig.FindJoint(G.Driver);
	if (!G.Driver.IsNone() && Driver < 0) return false;
	const FTransform Frame = Driver < 0 ? FTransform::Identity : Pose[Driver];
	if (!Frame.IsValid() || Frame.GetScale3D().GetMin() <= 0) return false;
	Failure = TEXT("InvalidSphere");
	TArray<FSphere,TInlineAllocator<8>> Spheres;
	for (const auto& Ball : Colliders)
	{
		if (Ball.Center.ContainsNaN() || !FMath::IsFinite(Ball.W) || Ball.W < 0) return false;
		Spheres.Add(Ball);
	}
	for (const auto& Sphere : G.Colliders)
	{
		if (Sphere.ContainsNaN() || Sphere.W <= 0) return false;
		Spheres.Emplace(Frame.TransformPosition(FVector(Sphere.X,Sphere.Y,Sphere.Z)),Sphere.W * Frame.GetScale3D().GetMax());
	}
	uint32 Key = GetTypeHash(G.Driver);
	Failure = TEXT("InvalidRestMesh");
	for (const auto& V : G.Rest)
	{
		if (V.ContainsNaN()) return false;
		Key = HashCombineFast(Key,GetTypeHash(V));
	}
	TArray<double,TInlineAllocator<32>> Mobility;
	Mobility.Init(1., G.Rest.Num());
	TArray<FVector,TInlineAllocator<32>> Goal;
	Goal.SetNum(G.Rest.Num());
	TBitArray<> Anchored(false,G.Rest.Num());
	for (const auto& Pin : G.Pins)
	{
		Failure = TEXT("InvalidPin");
		if (!G.Rest.IsValidIndex(Pin.Vertex) || Rig.FindJoint(Pin.Driver) < 0 ||
			Pin.Offset.ContainsNaN() || !(Pin.Weight >= 0 && Pin.Weight <= 1) || !Pose[Rig.FindJoint(Pin.Driver)].IsValid()) return false;
		if (Anchored[Pin.Vertex]) { Failure=TEXT("DuplicatePin"); return false; }
		Anchored[Pin.Vertex]=true;
		Mobility[Pin.Vertex]=1.-Pin.Weight;
		Goal[Pin.Vertex]=Pose[Rig.FindJoint(Pin.Driver)].TransformPosition(Pin.Offset);
		Key = HashCombineFast(Key,HashCombineFast(GetTypeHash(Pin.Driver),GetTypeHash(Pin.Vertex)));
	}
	Failure=TEXT("InvalidSeam");
	TArray<double,TInlineAllocator<48>> RestLengths;
	for (const auto& E : G.Seams)
	{
		if (!G.Rest.IsValidIndex(E.X) || !G.Rest.IsValidIndex(E.Y) || E.X == E.Y) return false;
		const double Length=Frame.TransformVector(G.Rest[E.Y]-G.Rest[E.X]).Size();
		if (!(Length>UE_SMALL_NUMBER)) return false;
		if (Mobility[E.X]+Mobility[E.Y]==0 && !FMath::IsNearlyEqual(Length,FVector::Distance(Goal[E.X],Goal[E.Y]),.001))
		{
			Failure=TEXT("ConflictingPinnedSeam");
			return false;
		}
		RestLengths.Add(Length);
		Key = HashCombineFast(Key,GetTypeHash(E));
	}
	Failure=TEXT("InvalidTriangle");
	for (const auto& T : G.Triangles)
	{
		if (!G.Rest.IsValidIndex(T.X) || !G.Rest.IsValidIndex(T.Y) || !G.Rest.IsValidIndex(T.Z) ||
			T.X==T.Y || T.Y==T.Z || T.Z==T.X ||
			((G.Rest[T.Y]-G.Rest[T.X])^(G.Rest[T.Z]-G.Rest[T.X])).IsNearlyZero()) return false;
		Key = HashCombineFast(Key,GetTypeHash(T));
	}
	const bool bReset = G.Id != Topology || Key != Signature || G.Rest.Num() != Current.Num() ||
		Velocity.Num() != Current.Num() || (bTeleport && G.bResetOnTeleport);
	bReseeded = bReset;
	StretchCm = PenetrationCm = PeakSpeed = 0;
	if (bReset)
	{
		Signature = Key;
		Topology = G.Id;
		Current = G.Rest;
		if (Driver >= 0) for (auto& V : Current) V = Pose[Driver].TransformPosition(V);
		Velocity.Init(FVector::ZeroVector, Current.Num());
	}
	Previous = Current;
	// Abrupt driver changes can be much larger than the simulated motion over one step.
	// Transport the deformed shape and relative velocity rigidly, retaining the old render sample.
	if (!bReset && Seconds>0 && Driver>=0 && (Frame.GetRotation().AngularDistance(LastDriver.GetRotation())>.35 ||
		FVector::Distance(Frame.GetLocation(),LastDriver.GetLocation())>20.))
	{
		bTransported=true;
		for (int32 I=0; I<Current.Num(); ++I)
		{
			Current[I]=Frame.TransformPosition(LastDriver.InverseTransformPosition(Current[I]));
			Velocity[I]=Frame.TransformVector(LastDriver.InverseTransformVector(Velocity[I]));
		}
	}
	if (Seconds>0 || bReset) LastDriver=Frame;
	const double Interval = FMath::Min(Seconds, 1. / 15);
	const int32 Steps = FMath::Max(1,FMath::CeilToInt(Interval*120.));
	const double Dt = Interval/Steps;
	TArray<FVector> Before;
	for (int32 Step = 0; Step < Steps && (Dt > UE_SMALL_NUMBER || bReset); ++Step)
	{
		Before = Current;
		for (int32 I = 0; I < Current.Num(); ++I) Current[I] += (Velocity[I] + (Acceleration + FVector(0,0,-980)) * Dt) * Dt;
		for (const auto& Pin : G.Pins)
			if (Pin.Weight==1) Current[Pin.Vertex]=Goal[Pin.Vertex];
		for (int32 Iteration = 0; Iteration < 12; ++Iteration)
		{
			double Worst=0;
			for (int32 E=0; E<G.Seams.Num(); ++E)
			{
				const auto& Edge=G.Seams[E];
				const double Sum=Mobility[Edge.X]+Mobility[Edge.Y];
				if (Sum==0) continue;
				const FVector Gap = Current[Edge.Y] - Current[Edge.X];
				const double Error=Gap.Size()-RestLengths[E];
				Worst=FMath::Max(Worst,FMath::Abs(Error));
				const FVector Adjust = Gap.GetSafeNormal() * (Error * G.Stiffness / Sum);
				Current[Edge.X] += Adjust*Mobility[Edge.X];
				Current[Edge.Y] -= Adjust*Mobility[Edge.Y];
			}
			for (auto& V : Current)
				for (const auto& Ball : Spheres)
					if (Ball.IsInside(V)) V = Ball.Center + (V - Ball.Center).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector) * Ball.W;
			for (const auto& Pin : G.Pins)
				Current[Pin.Vertex] = FMath::Lerp(Current[Pin.Vertex], Goal[Pin.Vertex], double(Pin.Weight));
			if (Iteration>=5 && Worst<.005) break;
		}
		if (bReset) Previous = Current;
		else for (int32 I = 0; I < Current.Num(); ++I)
			Velocity[I] = (Current[I] - Before[I]) * (0.99 / Dt);
	}
	for (const auto& Edge : G.Seams)
	{
		const double Rest = Frame.TransformVector(G.Rest[Edge.Y] - G.Rest[Edge.X]).Size();
		StretchCm = FMath::Max(StretchCm,FMath::Abs(Rest-FVector::Distance(Current[Edge.X],Current[Edge.Y])));
	}
	for (const auto& V : Current)
		for (const auto& Ball : Spheres)
			PenetrationCm = FMath::Max(PenetrationCm,Ball.W-FVector::Distance(V,Ball.Center));
	for (const auto& V : Velocity) PeakSpeed = FMath::Max(PeakSpeed,V.Size());
	Bounds.Init();
	for (const auto& V : Current) Bounds += V;
	for (const auto& V : Previous) Bounds += V;
	Normals.Init(FVector::ZeroVector, Current.Num());
	for (const auto& T : G.Triangles)
	{
		const FVector N = (Current[T.Y] - Current[T.X]) ^ (Current[T.Z] - Current[T.X]);
		Normals[T.X] += N;
		Normals[T.Y] += N;
		Normals[T.Z] += N;
	}
	for (auto& N : Normals) N.Normalize();
	Failure=NAME_None;
	return true;
}
