// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimMotion.h"

namespace EAnimFixtures
{
	// Four split vertices per face keep the hard edge. All copies of a morphed corner use the same offset.
	static void Box(UEAnimPart& Part, int32 Joint, FVector3f Center, FVector3f Half, FVector3f Delta = FVector3f::ZeroVector)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			for (int32 Sign : {-1, 1})
			{
				FVector3f N = FVector3f::ZeroVector;
				FVector3f U = FVector3f::ZeroVector;
				N[Axis] = float(Sign);
				U[(Axis + 1) % 3] = 1;
				const FVector3f V = N ^ U;
				const int32 First = Part.Vertices.Num();
				for (int32 Corner = 0; Corner < 4; ++Corner)
				{
					FEAnimVertex& Vertex = Part.Vertices.AddDefaulted_GetRef();
					Vertex.SourceVertex = First + Corner;
					Vertex.UV = FVector2f(float(Corner & 1), float(Corner >> 1));
					Vertex.Position = Center + Half * (N + U * (Vertex.UV.X * 2.f - 1.f) + V * (Vertex.UV.Y * 2.f - 1.f));
					Vertex.Normal = N;
					Vertex.Tangent = U;
					Vertex.Joints.X = Joint;
					Vertex.Delta = Delta;
				}
				for (int32 Index : {0, 2, 1, 1, 2, 3}) Part.Indices.Add(First + Index);
			}
		}
	}
}

bool FEAnimMotion::MakeFixture(UEAnimRigBinding& Rig, UEAnimMotionBank& Bank, bool bCharacter, FString& Error,
	TArray<TArray<FTransform>>* OriginalSamples)
{
	if (OriginalSamples) OriginalSamples->Reset();
	Rig.Joints.Reset();
	Rig.Roles.Reset();
	Rig.Sockets.Reset();
	Bank.Rig = &Rig;
	Bank.Takes.Reset();
	Bank.Parts.Reset();
	auto Add = [&](FName Id, int32 Parent, FVector Local, int32 Mirror = INDEX_NONE)
	{
		FEAnimJoint& Joint = Rig.Joints.AddDefaulted_GetRef();
		Joint.Id = Id;
		Joint.Parent = Parent;
		Joint.Rest.SetTranslation(Local);
		Joint.Mirror = Mirror;
		FEAnimRole& Role = Rig.Roles.AddDefaulted_GetRef();
		Role.Id = Role.Joint = Id;
	};
	Add(TEXT("root"), INDEX_NONE, FVector::ZeroVector);
	FEAnimSocket& Socket = Rig.Sockets.AddDefaulted_GetRef();
	Socket.Id = TEXT("tool");
	if (bCharacter)
	{
		Add(TEXT("spine"), 0, FVector(0, 0, 78));
		Add(TEXT("upper_arm_l"), 1, FVector(0, -23, 37), 4);
		Add(TEXT("hand_l"), 2, FVector(0, -47, 0), 5);
		Add(TEXT("upper_arm_r"), 1, FVector(0, 23, 37), 2);
		Add(TEXT("hand_r"), 4, FVector(0, 47, 0), 3);
		Add(TEXT("jaw"), 1, FVector(0, 0, 53));
		Rig.Joints.Last().bPrivate = true;
		Socket.Joint = TEXT("hand_r");
		Socket.Offset.SetTranslation(FVector(0, 0, 12));
	}
	else
	{
		Add(TEXT("lever"), 0, FVector(0, 0, 12));
		Socket.Joint = TEXT("lever");
		Socket.Offset.SetTranslation(FVector(0, 0, 42));
	}

	constexpr int32 Frames = 60;
	for (int32 Clip = 0; Clip < (bCharacter ? 2 : 1); ++Clip)
	{
		FEAnimTake& Take = Bank.Takes.AddDefaulted_GetRef();
		Take.Id = bCharacter ? (Clip == 0 ? TEXT("move") : TEXT("reach")) : TEXT("open");
		Take.bLoop = bCharacter && Clip == 0;
		Take.RowsPerPage = 16;
		FEAnimMarker& Marker = Take.Markers.AddDefaulted_GetRef();
		Marker.Id = Take.bLoop ? TEXT("step") : (bCharacter ? TEXT("contact") : TEXT("opened"));
		Marker.Kind = Take.bLoop ? EEAnimMarkerKind::Sync : EEAnimMarkerKind::Contact;
		Marker.Time = Take.bLoop ? 0.5 : (bCharacter ? 0.45 : 1.0);
		TArray<FTransform> Samples;
		TArray<uint8> Presence;
		Presence.Init(0, Rig.Joints.Num());
		Presence[1] = FEAnimTake::Rotation;
		if (bCharacter)
		{
			Presence[1] |= FEAnimTake::Translation;
			Presence[2] = Presence[4] = Presence[5] = FEAnimTake::Rotation;
		}
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			const double T = double(Frame) / Frames;
			const int32 Base = Samples.Num();
			for (const FEAnimJoint& J : Rig.Joints) Samples.Add(J.Rest);
			if (!bCharacter)
			{
				Samples[Base + 1].SetRotation(FQuat(FVector::RightVector, FMath::SmoothStep(0.0, 1.0, T) * UE_DOUBLE_HALF_PI));
				continue;
			}
			const double Swing = Take.bLoop ? FMath::Sin(2 * UE_DOUBLE_PI * T) : 0.0;
			const double Reach = Take.bLoop ? 0.0 : FMath::SmoothStep(0.0, 0.45, T) * (1.0 - FMath::SmoothStep(0.65, 1.0, T));
			Samples[Base + 1].SetRotation(FQuat(FVector::UpVector, Swing * 0.15));
			Samples[Base + 1].AddToTranslation(FVector(0, 0, Swing * Swing * 4));
			Samples[Base + 2].SetRotation(FQuat(FVector::ForwardVector, 0.7 + Swing * 0.3));
			Samples[Base + 4].SetRotation(FQuat(FVector::UpVector, -UE_DOUBLE_HALF_PI * Reach) *
				FQuat(FVector::ForwardVector, (Swing * 0.3 - 0.7) * (1.0 - Reach)));
			Samples[Base + 5].SetRotation(FQuat(FVector::ForwardVector, 0.35 * Reach));
		}
		if (OriginalSamples) OriginalSamples->Add(Samples);
		if (!Bake(Rig, Samples, Presence, 1.0, Take, Error)) return false;
	}
	return Bank.Validate(Rig, Error);
}

bool FEAnimMotion::MakeFixturePart(const UEAnimRigBinding& Rig, UEAnimPart& Part, FString& Error)
{
	using EAnimFixtures::Box;
	if (!Rig.Validate(Error)) return false;
	const bool bCharacter = Rig.FindJoint(TEXT("hand_r")) == 5;
	if ((!bCharacter && Rig.FindJoint(TEXT("lever")) != 1) || (bCharacter && Rig.FindJoint(TEXT("jaw")) != 6))
	{
		Error = TEXT("The sample part requires the character or lever fixture rig.");
		return false;
	}
	TArray<FTransform> Rest, Components;
	for (const FEAnimJoint& J : Rig.Joints) Rest.Add(J.Rest);
	if (!BuildComponentPose(Rig, Rest, Components)) return false;
	Part.Rig = const_cast<UEAnimRigBinding*>(&Rig);
	Part.RigSignature = Rig.Signature();
	Part.Vertices.Reset();
	Part.Indices.Reset();
	Part.Sections.Reset();
	Part.InverseBinds.Reset();
	for (const FTransform& T : Components) Part.InverseBinds.Emplace(T.ToMatrixWithScale().Inverse());

	if (bCharacter)
	{
		Part.Shape = TEXT("jaw_open");
		for (int32 Side : {-1, 1})
		{
			const float S = float(Side);
			Box(Part, 0, {0, S * 11, 38}, {9, 8, 35});
			Box(Part, 0, {4, S * 11, 5}, {14, 9, 5});
			Box(Part, Side < 0 ? 2 : 4, {0, S * 43, 115}, {6, 22, 6});
			Box(Part, Side < 0 ? 3 : 5, {0, S * 70, 115}, {7, 6, 7});
			Box(Part, 1, {11, S * 5, 144}, {2, 2, 3});
		}
		Box(Part, 1, {0, 0, 96}, {12, 19, 26});
		Box(Part, 1, {0, 0, 130}, {5, 6, 10});
		Box(Part, 1, {0, 0, 145}, {11, 13, 10});
		Box(Part, 6, {4, 0, 131}, {9, 10, 3}, {0, 0, -5});
	}
	else
	{
		Part.Shape = NAME_None;
		Box(Part, 0, {0, 0, 6}, {20, 20, 6});
		Box(Part, 1, {0, 0, 33}, {3, 3, 21});
	}
	FEAnimSection& Body = Part.Sections.AddDefaulted_GetRef();
	Body.Id = TEXT("body");
	Body.NumTriangles = Part.Indices.Num() / 3;

	FTransform Tool;
	if (!Rig.SocketTransform(TEXT("tool"), Components, Tool)) return false;
	const int32 Owner = bCharacter ? 5 : 1;
	const FVector3f Position(Tool.GetTranslation());
	FEAnimSection& Prop = Part.Sections.AddDefaulted_GetRef();
	Prop.Id = TEXT("tool");
	Prop.FirstIndex = Part.Indices.Num();
	if (bCharacter) Box(Part, Owner, Position - FVector3f(0, 0, 9), {2, 2, 16});
	Box(Part, Owner, Position + FVector3f(0, 0, 5), {9, 4, 4});
	Prop.NumTriangles = (Part.Indices.Num() - Prop.FirstIndex) / 3;
	return Part.Validate(Rig, Error);
}

bool UEAnimPart::Validate(const UEAnimRigBinding& Binding, FString& Error) const
{
	auto Fail = [&](const TCHAR* Reason)
	{
		Error = FString::Printf(TEXT("Part '%s', LOD %d: %s"), *GetName(), LOD, Reason);
		return false;
	};
	if (!Binding.Validate(Error)) return false;
	if (LOD < 0 || RigSignature != Binding.Signature() || InverseBinds.Num() != Binding.Joints.Num())
		return Fail(TEXT("reimport for this binding and LOD."));
	for (const FMatrix44f& M : InverseBinds)
		if (M.ContainsNaN() || !(M.RotDeterminant() > 0.f)) return Fail(TEXT("singular, reflected or non-finite inverse bind."));
	if (Vertices.IsEmpty() || Indices.IsEmpty() || Sections.IsEmpty()) return Fail(TEXT("empty geometry."));
	for (const FEAnimVertex& V : Vertices)
	{
		if (V.Position.ContainsNaN() || V.Normal.ContainsNaN() || V.Tangent.ContainsNaN() || V.UV.ContainsNaN() ||
			V.Delta.ContainsNaN() || V.NormalDelta.ContainsNaN() || V.TangentDelta.ContainsNaN() ||
			!FMath::IsNearlyEqual(FMath::Abs(V.TangentSign), 1.f) || (V.Normal ^ V.Tangent).IsNearlyZero())
			return Fail(*FString::Printf(TEXT("invalid vertex or tangent frame at source vertex %d (N %s T %s UV %s)."),
				V.SourceVertex,*V.Normal.ToString(),*V.Tangent.ToString(),*V.UV.ToString()));
		float Sum = 0;
		for (int32 K = 0; K < FEAnimVertex::MaxInfluences; ++K)
		{
			const float Weight = V.GetWeight(K);
			if (!FMath::IsFinite(Weight) || Weight < 0 || (Weight > 0 && !Binding.Joints.IsValidIndex(V.GetJoint(K))))
				return Fail(TEXT("joint index or skin weight out of range."));
			Sum += Weight;
		}
		if (!FMath::IsNearlyEqual(Sum, 1.f, 1.e-4f)) return Fail(TEXT("weights must sum to one."));
	}
	for (const int32 Index : Indices) if (!Vertices.IsValidIndex(Index)) return Fail(TEXT("triangle index out of range."));
	int64 First = 0;
	for (const FEAnimSection& Section : Sections)
	{
		if (Section.FirstIndex != First || Section.NumTriangles <= 0) return Fail(TEXT("sections must cover the index buffer in order."));
		for (int32 Joint : Section.JointMap) if (!Binding.Joints.IsValidIndex(Joint)) return Fail(TEXT("section joint map out of range."));
		First += 3LL * Section.NumTriangles;
	}
	return First == Indices.Num() || Fail(TEXT("section coverage differs from the index buffer length."));
}
