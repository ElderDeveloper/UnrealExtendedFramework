// Copyright Moon Punch Games. All Rights Reserved.

#include "Rendering/EAnimGarmentSurface.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "EAnimProviders.h"
#include "Motion/EAnimMotion.h"

static bool EAnimValidMapping(const FEAnimGarmentVertex& M, int32 TriangleCount)
{
	return M.Triangle >= 0 && M.Triangle < TriangleCount && !M.Weights.ContainsNaN() &&
		M.Weights.GetMin() >= -1.e-6 && FMath::IsNearlyEqual(M.Weights.X + M.Weights.Y + M.Weights.Z, 1.0, 1.e-5) &&
		!M.Offset.ContainsNaN() && M.Blend >= 0 && M.Blend <= 1;
}

bool FEAnimGarment::ValidateRenderMap() const
{
	if (RenderOffset < 0 || RenderLOD < 0) return false;
	for (const auto& M : RenderMap)
	{
		if (!EAnimValidMapping(M, Triangles.Num())) return false;
	}
	return true;
}

namespace
{
	struct FTriangleBasis
	{
		FVector X, Y, Z;
		bool Build(const FVector& A, const FVector& B, const FVector& C)
		{
			X = (B - A).GetSafeNormal();
			Z = (X ^ (C - A)).GetSafeNormal();
			Y = Z ^ X;
			return !Z.IsNearlyZero() && !Z.ContainsNaN();
		}
	};
}

bool FEAnimGarmentSurface::Bake(FEAnimGarment& Garment, const UEAnimPart& Part, int32 FirstVertex, FString& Error)
{
	Error.Reset();
	if (FirstVertex < 0 || !Part.Rig || Garment.Id.IsNone() || Garment.Triangles.IsEmpty())
	{
		Error = TEXT("A named garment, part rig, triangle mesh and nonnegative render offset are required.");
		return false;
	}
	if (!Part.Validate(*Part.Rig, Error)) return false;
	const int32 Driver = Part.Rig->FindJoint(Garment.Driver);
	if (!Garment.Driver.IsNone() && Driver == INDEX_NONE)
	{
		Error = TEXT("The garment driver is not bound to this part.");
		return false;
	}
	TArray<FTransform> Locals, Pose;
	for (const auto& Joint : Part.Rig->Joints) Locals.Add(Joint.Rest);
	if (!FEAnimMotion::BuildComponentPose(*Part.Rig, Locals, Pose))
	{
		Error = TEXT("Cannot reconstruct the part's bind pose.");
		return false;
	}
	TArray<FVector> Rest;
	for (const FVector& Local : Garment.Rest)
		Rest.Add(Driver == INDEX_NONE ? Local : Pose[Driver].TransformPosition(Local));
	for (const auto& T : Garment.Triangles)
	{
		FTriangleBasis Basis;
		if (!Rest.IsValidIndex(T.X) || !Rest.IsValidIndex(T.Y) || !Rest.IsValidIndex(T.Z) ||
			!Basis.Build(Rest[T.X], Rest[T.Y], Rest[T.Z]))
		{
			Error = TEXT("The garment rest surface has a degenerate or missing triangle.");
			return false;
		}
	}
	TArray<FEAnimGarmentVertex> Map;
	for (const auto& Vertex : Part.Vertices)
	{
		const FVector Position(Vertex.Position);
		double Best = TNumericLimits<double>::Max();
		auto& Entry = Map.AddDefaulted_GetRef();
		for (int32 I = 0; I < Garment.Triangles.Num(); ++I)
		{
			const auto& T = Garment.Triangles[I];
			const FVector A = Rest[T.X], B = Rest[T.Y], C = Rest[T.Z];
			const FVector Nearest = FMath::ClosestPointOnTriangleToPoint(Position, A, B, C);
			const FVector Gap = Position - Nearest;
			if (Gap.SizeSquared() >= Best) continue;
			Best = Gap.SizeSquared();
			FTriangleBasis Basis;
			Basis.Build(A, B, C);
			Entry.Triangle = I;
			Entry.Weights = FMath::ComputeBaryCentric2D(Nearest, A, B, C);
			Entry.Offset = FVector(Gap | Basis.X, Gap | Basis.Y, Gap | Basis.Z);
			Entry.bFlipNormal = (FVector(Vertex.Normal) | Basis.Z) < 0;
		}
	}
	for (const auto& Entry : Map)
	{
		if (!EAnimValidMapping(Entry, Garment.Triangles.Num()))
		{
			Error = TEXT("Failed to project a vertex onto the rest surface.");
			return false;
		}
	}
	Garment.RenderOffset = FirstVertex;
	Garment.RenderLOD = Part.LOD;
	Garment.RenderMap = MoveTemp(Map);
	return true;
}

bool FEAnimGarmentSurface::ImportSolverSteps(const FEAnimGarment& Garment, const FEAnimGarmentStep& Current,
	const FEAnimGarmentStep* Previous, FEAnimFabric& Result, FString& Error)
{
	Error.Reset();
	const auto Convert = [&Garment](const FEAnimGarmentStep& Step, TArray<FVector>& Points)
	{
		if (Step.Positions.Num() != Garment.Rest.Num() || !FMath::IsFinite(Step.Scale) || Step.Scale <= 0 ||
			Step.Origin.ContainsNaN() || !Step.RigToWorld.IsValid() || Step.RigToWorld.GetScale3D().GetMin() <= UE_SMALL_NUMBER)
			return false;
		Points.Reserve(Step.Positions.Num());
		for (const FVector& Position : Step.Positions)
		{
			if (Position.ContainsNaN()) return false;
			// Subtract each step's own absolute origins in double precision. A world
			// rebase between steps must not appear as motion in the actor's chart.
			const FVector Relative = FEAnimFabric::Rebase(Position, Step.Origin, Step.Scale, Step.RigToWorld.GetTranslation());
			const FVector Local = Step.RigToWorld.InverseTransformVector(Relative);
			if (Local.ContainsNaN() || Local.GetAbsMax() > MAX_flt) return false;
			Points.Add(Local);
		}
		return true;
	};
	FEAnimFabric Next;
	if (Garment.Rest.IsEmpty() || Garment.Triangles.IsEmpty() || !Convert(Current, Next.Current) ||
		(Previous && !Convert(*Previous, Next.Previous)))
	{
		Error = TEXT("The solver must supply matching finite particles and positive scales for each rig and solver step.");
		return false;
	}
	Next.bReseeded = !Previous;
	if (!Previous) Next.Previous = Next.Current;
	Next.Normals.Init(FVector::ZeroVector, Next.Current.Num());
	for (const auto& T : Garment.Triangles)
	{
		FTriangleBasis Basis;
		const auto Valid = [&Basis, &T](const TArray<FVector>& Points)
		{
			return Points.IsValidIndex(T.X) && Points.IsValidIndex(T.Y) && Points.IsValidIndex(T.Z) &&
				Basis.Build(Points[T.X], Points[T.Y], Points[T.Z]);
		};
		if (!Valid(Next.Current) || !Valid(Next.Previous))
		{
			Error = TEXT("Solver history contains a missing or degenerate triangle. Reseed from a valid current step.");
			return false;
		}
		const FVector Area = (Next.Current[T.Y] - Next.Current[T.X]) ^ (Next.Current[T.Z] - Next.Current[T.X]);
		Next.Normals[T.X] += Area;
		Next.Normals[T.Y] += Area;
		Next.Normals[T.Z] += Area;
	}
	for (int32 I = 0; I < Next.Current.Num(); ++I)
	{
		Next.Normals[I].Normalize();
		Next.Bounds += Next.Current[I];
		Next.Bounds += Next.Previous[I];
	}
	Result = MoveTemp(Next);
	return true;
}

bool FEAnimGarmentSurface::Apply(const FEAnimGarment& Garment, const FEAnimFabric& Fabric,
	FEAnimSurfaceFrame& Frame, FString& Error)
{
	Error.Reset();
	if (Garment.Id.IsNone() || Garment.RenderMap.IsEmpty() || !Garment.ValidateRenderMap() ||
		Fabric.Current.Num() != Garment.Rest.Num() || Fabric.Normals.Num() != Fabric.Current.Num())
	{
		Error = TEXT("Missing garment map or incompatible simulated surface.");
		return false;
	}
	TArray<FVector4f> Output;
	TArray<FVector3f> Normals;
	const auto& P = Fabric.Current;
	const auto& N = Fabric.Normals;
	uint32 Signature = GetTypeHash(Garment.Driver);
	for (const FVector& Rest : Garment.Rest) Signature = HashCombineFast(Signature, GetTypeHash(Rest));
	for (const auto& Triangle : Garment.Triangles) Signature = HashCombineFast(Signature, GetTypeHash(Triangle));
	Output.Reserve(Garment.RenderMap.Num());
	Normals.Reserve(Garment.RenderMap.Num());
	for (const auto& M : Garment.RenderMap)
	{
		Signature = HashCombineFast(Signature, GetTypeHash(M.Triangle));
		Signature = HashCombineFast(Signature, GetTypeHash(M.Weights));
		Signature = HashCombineFast(Signature, GetTypeHash(M.Offset));
		Signature = HashCombineFast(Signature, uint32(M.bFlipNormal));
		const auto& T = Garment.Triangles[M.Triangle];
		FTriangleBasis Basis;
		if (!P.IsValidIndex(T.X) || !P.IsValidIndex(T.Y) || !P.IsValidIndex(T.Z) ||
			!Basis.Build(P[T.X], P[T.Y], P[T.Z]))
		{
			Error = TEXT("Missing or collapsed simulation triangle. Reseed the garment.");
			return false;
		}
		const FVector W = M.Weights;
		const FVector Target = P[T.X] * W.X + P[T.Y] * W.Y + P[T.Z] * W.Z +
			Basis.X * M.Offset.X + Basis.Y * M.Offset.Y + Basis.Z * M.Offset.Z;
		const FVector Normal = (N[T.X] * W.X + N[T.Y] * W.Y + N[T.Z] * W.Z).GetSafeNormal(UE_SMALL_NUMBER, Basis.Z);
		if (Target.ContainsNaN() || Target.GetAbsMax() > MAX_flt || Normal.ContainsNaN())
		{
			Error = TEXT("Invalid projected garment position or normal.");
			return false;
		}
		Output.Emplace(FVector3f(Target), M.Blend);
		Normals.Emplace(M.bFlipNormal ? -Normal : Normal);
	}
	Frame.GarmentId = Garment.Id;
	Frame.GarmentSignature = Signature;
	Frame.bResetHistory |= Fabric.bReseeded;
	Frame.GarmentFirst = Garment.RenderOffset;
	Frame.GarmentLOD = Garment.RenderLOD;
	Frame.Garment = MoveTemp(Output);
	Frame.GarmentNormals = MoveTemp(Normals);
	return true;
}
