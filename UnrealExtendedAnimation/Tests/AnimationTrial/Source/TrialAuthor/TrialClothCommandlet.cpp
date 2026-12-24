// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialClothCommandlet.h"

#include "EAnimProviders.h"
#include "SkeletalMeshTypes.h"
#include "ClothCollisionData.h"
#include "ChaosCloth/ChaosClothConfig.h"
#include "ChaosCloth/ChaosClothingSimulationMesh.h"
#include "ChaosCloth/ChaosClothingSimulationConfig.h"
#include "ChaosCloth/ChaosClothingSimulationCloth.h"
#include "ChaosCloth/ChaosClothingSimulationCollider.h"
#include "ChaosCloth/ChaosClothingSimulationSolver.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Rendering/EAnimGarmentSurface.h"
#include "Rendering/EAnimSurfaceComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogTrialCloth,Log,All);

namespace TrialCloth
{
	// One LOD, one CPU driver, arbitrary topology in that driver's bind space.
	// The solver borrows these inputs. They remain stable throughout Update.
	class FMesh final : public Chaos::FClothingSimulationMesh
	{
		TArray<FVector3f> Positions, Normals;
		TArray<uint32> Indices;
		TArray<float> Distances;
		TArray<FClothVertBoneData> Influence;
		TArray<int32> BoneMap{0};
		TArray<FTransform> Transforms{FTransform::Identity};
		TArray<FMatrix44f> Matrices{FMatrix44f::Identity};
		FTransform Component = FTransform::Identity;
	public:
		explicit FMesh(const FEAnimGarment& G)
			: FClothingSimulationMesh(TEXT("TrialPanel"))
		{
			for (const auto& V : G.Rest)
			{
				Positions.Emplace(V);
				auto& Vertex = Influence.AddDefaulted_GetRef();
				Vertex.NumInfluences=1;
				Vertex.BoneIndices[0]=0;
				Vertex.BoneWeights[0]=1.f;
			}
			Distances.Init(100.f,G.Rest.Num());
			for (const auto& Pin : G.Pins) Distances[Pin.Vertex]=0.f;
			Normals.Init(FVector3f::ZeroVector,G.Rest.Num());
			for (const auto& T : G.Triangles)
			{
				Indices.Add(T.X);
				Indices.Add(T.Y);
				Indices.Add(T.Z);
				const FVector3f Normal = (Positions[T.Y]-Positions[T.X]) ^ (Positions[T.Z]-Positions[T.X]);
				Normals[T.X]+=Normal;
				Normals[T.Y]+=Normal;
				Normals[T.Z]+=Normal;
			}
			for (auto& Normal : Normals) Normal.Normalize();
		}

		void SetDriver(const FTransform& Driver)
		{
			Transforms[0]=Driver;
			Matrices[0]=FMatrix44f(Driver.ToMatrixWithScale());
		}

		int32 GetNumLODs() const override { return 1; }
		int32 GetLODIndex() const override { return 0; }
		int32 GetOwnerLODIndex(int32) const override { return 0; }
		bool IsValidLODIndex(int32 Index) const override { return Index==0; }
		int32 GetNumPoints(int32 Index) const override { return Index==0 ? Positions.Num() : 0; }
		int32 GetNumPatternPoints(int32) const override { return 0; }
		TConstArrayView<FVector3f> GetPositions(int32) const override { return Positions; }
		TConstArrayView<FVector2f> GetPatternPositions(int32) const override { return {}; }
		TConstArrayView<FVector3f> GetNormals(int32) const override { return Normals; }
		TConstArrayView<uint32> GetIndices(int32) const override { return Indices; }
		TConstArrayView<uint32> GetPatternIndices(int32) const override { return {}; }
		TConstArrayView<uint32> GetPatternToWeldedIndices(int32) const override { return {}; }
		TArray<FName> GetWeightMapNames(int32) const override { return {FName(TEXT("MaxDistance"))}; }
		TMap<FString,int32> GetWeightMapIndices(int32) const override { return {{TEXT("MaxDistance"),0}}; }
		TArray<TConstArrayView<float>> GetWeightMaps(int32) const override { return {TConstArrayView<float>(Distances)}; }
		TMap<FString,const TSet<int32>*> GetVertexSets(int32) const override { return {}; }
		TMap<FString,const TSet<int32>*> GetFaceSets(int32) const override { return {}; }
		TMap<FString,TConstArrayView<int32>> GetFaceIntMaps(int32) const override { return {}; }
		TArray<TConstArrayView<TTuple<int32,int32,float>>> GetTethers(int32,bool) const override { return {}; }
		int32 GetReferenceBoneIndex() const override { return 0; }
		FTransform GetReferenceBoneTransform() const override { return Transforms[0]; }
		const TArray<FTransform>& GetBoneTransforms() const override { return Transforms; }
		const FTransform& GetComponentToWorldTransform() const override { return Component; }
		const TArray<FMatrix44f>& GetRefToLocalMatrices() const override { return Matrices; }
		TConstArrayView<int32> GetBoneMap() const override { return BoneMap; }
		TConstArrayView<FClothVertBoneData> GetBoneData(int32) const override { return Influence; }
		TConstArrayView<FMeshToMeshVertData> GetTransitionUpSkinData(int32) const override { return {}; }
		TConstArrayView<FMeshToMeshVertData> GetTransitionDownSkinData(int32) const override { return {}; }
	};

	struct FMeasure
	{
		double Pin=0, Stretch=0, Penetration=0, Velocity=0, WorstUs=0, TotalUs=0;
		bool Record(const FEAnimGarment& G,const FTransform& Driver,TConstArrayView<FVector> Current,
			TConstArrayView<FVector> Previous,const FClothCollisionData& Collisions,double Cost,FString& CSV,int32 Frame,const TCHAR* Provider)
		{
			if (Current.Num()!=G.Rest.Num() || Current.Num()!=Previous.Num()) return false;
			double Anchor=0, Extension=0, Depth=0, Speed=0;
			for (int32 I=0; I<Current.Num(); ++I)
			{
				const FVector& Point = Current[I];
				if (Point.ContainsNaN()) return false;
				Speed = FMath::Max(Speed,60.*FVector::Distance(Point,Previous[I]));
				for (const auto& Ball : Collisions.Spheres)
					Depth = FMath::Max(Depth,double(Ball.Radius)-FVector::Distance(Point,Ball.LocalPosition));
			}
			for (const auto& Edge : G.Seams)
			{
				const double Length = FVector::Distance(G.Rest[Edge.X],G.Rest[Edge.Y]);
				Extension = FMath::Max(Extension,FMath::Abs(FVector::Distance(Current[Edge.X],Current[Edge.Y])-Length));
			}
			for (const auto& P : G.Pins)
				Anchor = FMath::Max(Anchor,FVector::Distance(Current[P.Vertex],Driver.TransformPosition(P.Offset)));
			Pin = FMath::Max(Pin,Anchor);
			Stretch = FMath::Max(Stretch,Extension);
			Penetration = FMath::Max(Penetration,Depth);
			Velocity = FMath::Max(Velocity,Speed);
			TotalUs += Cost;
			WorstUs = FMath::Max(WorstUs,Cost);
			CSV += FString::Printf(TEXT("%d,%s,%.6f,%.6f,%.6f,%.6f,%.4f\n"),Frame,Provider,Anchor,Extension,Depth,Speed,Cost);
			return true;
		}

		void Report(const TCHAR* Label,int32 Frames) const
		{
			UE_LOG(LogTrialCloth,Display,TEXT("%s frames=%d pin_cm=%.6f stretch_cm=%.6f penetration_cm=%.6f velocity_cm_s=%.4f mean_us=%.3f worst_us=%.3f"),
				Label,Frames,Pin,Stretch,Penetration,Velocity,TotalUs/Frames,WorstUs);
		}
	};
}

int32 UTrialClothCommandlet::Main(const FString& Params)
{
	TStrongObjectPtr<UEAnimMotionProgram> Source(LoadObject<UEAnimMotionProgram>(nullptr,TEXT("/Game/Trial/Wardrobe.Wardrobe")));
	if (!Source.IsValid() || !Source->Validate().bSuccess || Source->Garments.Num()!=1)
	{
		UE_LOG(LogTrialCloth,Error,TEXT("Run TrialAuthor first. A valid single-garment Wardrobe is required."));
		return 2;
	}
	const auto& Rig = *Source->Bank->Rig;
	const auto& G = Source->Garments[0];
	const int32 Driver = Rig.FindJoint(G.Driver);
	const auto* Take = Source->Bank->FindTake(TEXT("move"));
	if (!Take || Driver<0 || G.Rest.Num()!=4 || G.Triangles.Num()!=2 || G.Pins.Num()!=2 || G.Colliders.Num()!=1) return 2;
	for (const auto& P : G.Pins)
	{
		if (P.Driver!=G.Driver || P.Weight!=1.f || !P.Offset.Equals(G.Rest[P.Vertex])) return 2;
	}

	TrialCloth::FMesh Mesh(G);
	TStrongObjectPtr<UChaosClothConfig> Material(NewObject<UChaosClothConfig>());
	TStrongObjectPtr<UChaosClothSharedSimConfig> Shared(NewObject<UChaosClothSharedSimConfig>());
	Material->CollisionThickness = 0.f;
	Material->LinearVelocityScale = FVector::OneVector;
	Material->AngularVelocityScale = 1.f;
	Shared->IterationCount = 6;
	Shared->SubdivisionCount = 2;
	Chaos::FClothingSimulationConfig Config;
	Config.Initialize(Material.Get(),Shared.Get(),true);

	FClothCollisionData External;
	External.Spheres.SetNum(2);
	TArray<FTransform> Pose, Local;
	FSphere Moving;
	auto Sample = [&](int32 Frame)
	{
		const double Seconds = Frame/60.;
		if (!Take->Sample(Rig,Seconds,Local) || !FEAnimMotion::BuildComponentPose(Rig,Local,Pose)) return false;
		Mesh.SetDriver(Pose[Driver]);
		const auto& Ball = G.Colliders[0];
		External.Spheres[0] = FClothCollisionPrim_Sphere(float(Ball.W),Pose[Driver].TransformPosition(FVector(Ball.X,Ball.Y,Ball.Z)));
		// A second sphere enters and leaves the free edge to exercise collision response.
		const FVector Centre = Pose[Driver].TransformPosition(G.Rest[2]+FVector(13+10*FMath::Cos(Seconds*UE_DOUBLE_PI),0,0));
		Moving = FSphere(Centre,8.);
		External.Spheres[1] = FClothCollisionPrim_Sphere(8.f,Centre);
		return true;
	};
	if (!Sample(0)) return 3;
	Chaos::FClothingSimulationCollider Collider(nullptr,nullptr);
	Collider.SetCollisionData(&External);
	TArray<Chaos::FClothingSimulationCollider*> Colliders{&Collider};
	Chaos::FClothingSimulationCloth Cloth(&Config,&Mesh,MoveTemp(Colliders),0);
	Chaos::FClothingSimulationSolver Solver(&Config,true);
	Solver.SetLocalSpaceLocation(Chaos::FVec3(0.),true);
	Solver.SetLocalSpaceScale(1.,true);
	Solver.SetGravity({0.f,0.f,-980.f});
	Solver.AddCloth(&Cloth);
	ON_SCOPE_EXIT { Solver.RemoveCloths(); };
	Cloth.Reset();

	constexpr int32 Steps = 180;
	constexpr float Dt = 1.f/60.f;
	FString CSV(TEXT("frame,provider,pin_cm,stretch_cm,penetration_cm,peak_speed_cm_s,solver_us\n"));
	TrialCloth::FMeasure ChaosStats, LightStats;
	FEAnimFabric ChaosPanel, Lightweight;
	FEAnimGarmentStep LastStep, LastReplay;
	TArray<FVector> SolverPoints[2], ReplayPoints[2];
	double RebaseError = 0;
	FString Error;
	double Difference = 0;
	for (int32 Frame=0; Frame<Steps; ++Frame)
	{
		if (!Sample(Frame)) return 3;
		// Both sets of kinematic targets and collisions are committed before either step.
		const double Begin = FPlatformTime::Seconds();
		Solver.Update(Dt);
		const double ChaosUs = (FPlatformTime::Seconds()-Begin)*1.e6;
		const auto Points = Cloth.GetParticlePositions(&Solver);
		const auto Normals = Cloth.GetParticleNormals(&Solver);
		const auto Spheres = Collider.GetCollisionTranslations(&Solver,&Cloth,Chaos::FClothingSimulationCollider::ECollisionDataType::External);
		if (Points.Num()!=G.Rest.Num() || Normals.Num()!=Points.Num() || Spheres.Num()!=2 ||
			Cloth.GetNumActiveKinematicParticles()!=2 || Cloth.GetNumActiveDynamicParticles()!=2)
		{
			UE_LOG(LogTrialCloth,Error,TEXT("Unsupported solver input at %d. Particles=%d normals=%d spheres=%d pins=%d dynamic=%d"),
				Frame,Points.Num(),Normals.Num(),Spheres.Num(),Cloth.GetNumActiveKinematicParticles(),Cloth.GetNumActiveDynamicParticles());
			return 4;
		}
		// Retain both snapshots independently of the solver's mutable particle arrays.
		const int32 Slot = Frame % 2;
		auto& Raw = SolverPoints[Slot];
		Raw.Reset();
		for (const auto& Point : Points) Raw.Emplace(Point);
		FEAnimGarmentStep Step;
		Step.Positions = MakeArrayView(Raw);
		Step.Origin = FVector(Solver.GetLocalSpaceLocation());
		Step.Scale = Solver.GetLocalSpaceScale();
		if (!FEAnimGarmentSurface::ImportSolverSteps(G, Step, Frame ? &LastStep : nullptr, ChaosPanel, Error))
		{
			UE_LOG(LogTrialCloth,Error,TEXT("Solver conversion failed at %d. %s"),Frame,*Error);
			return 4;
		}
		LastStep = Step;
		// Replay the actual samples in two alternating world frames. Changing the
		// encoding leaves the physics and pin deadlines in the timed run untouched.
		FEAnimGarmentStep Replay;
		Replay.Scale = Slot ? .25 : 2.5;
		Replay.Origin = FVector(Slot ? 1.e12 : -1.e12,5.e11,2.e11);
		const FVector Translation(13,-23,51);
		Replay.RigToWorld.SetTranslation(Replay.Origin + Translation);
		auto& Encoded = ReplayPoints[Slot];
		Encoded.Reset();
		for (const FVector& V : Raw) Encoded.Add((V * Step.Scale + Step.Origin + Translation) / Replay.Scale);
		Replay.Positions = MakeArrayView(Encoded);
		FEAnimFabric Check;
		if (!FEAnimGarmentSurface::ImportSolverSteps(G, Replay, Frame ? &LastReplay : nullptr, Check, Error))
		{
			UE_LOG(LogTrialCloth,Error,TEXT("Rebased solver conversion failed at %d. %s"),Frame,*Error);
			return 4;
		}
		LastReplay = Replay;
		for (int32 I=0; I<Points.Num(); ++I)
		{
			RebaseError = FMath::Max(RebaseError, FVector::Distance(ChaosPanel.Current[I], Check.Current[I]));
			RebaseError = FMath::Max(RebaseError, FVector::Distance(ChaosPanel.Previous[I], Check.Previous[I]));
			if (!ChaosPanel.Bounds.IsInsideOrOn(ChaosPanel.Current[I]) || !ChaosPanel.Bounds.IsInsideOrOn(ChaosPanel.Previous[I]) ||
				!ChaosPanel.Normals[I].IsNormalized() || RebaseError > 1.e-5)
			{
				UE_LOG(LogTrialCloth,Error,TEXT("Solver history, bounds or normal mismatch at %d, particle %d"), Frame, I);
				return 4;
			}
		}
		const double StartLight = FPlatformTime::Seconds();
		if (!Lightweight.Simulate(G,Rig,Pose,Dt,MakeArrayView(&Moving,1))) return 5;
		const double LightUs = (FPlatformTime::Seconds()-StartLight)*1.e6;
		if (!ChaosStats.Record(G,Pose[Driver],ChaosPanel.Current,ChaosPanel.Previous,External,ChaosUs,CSV,Frame,TEXT("chaos")) ||
			!LightStats.Record(G,Pose[Driver],Lightweight.Current,Lightweight.Previous,External,LightUs,CSV,Frame,TEXT("lightweight"))) return 5;
		for (int32 I=0; I<Points.Num(); ++I)
			Difference = FMath::Max(Difference,FVector::Distance(ChaosPanel.Current[I],Lightweight.Current[I]));
		FEAnimSurfaceFrame A,B;
		if (!FEAnimGarmentSurface::Apply(G,ChaosPanel,A,Error) || !FEAnimGarmentSurface::Apply(G,Lightweight,B,Error) ||
			A.Garment.Num()!=B.Garment.Num() || A.Garment.Num()!=G.RenderMap.Num())
		{
			UE_LOG(LogTrialCloth,Error,TEXT("Panel mapping failed on frame %d. %s"),Frame,*Error);
			return 6;
		}
	}
	ChaosStats.Report(TEXT("ChaosCloth"),Steps);
	UE_LOG(LogTrialCloth,Display,TEXT("Replayed %d Chaos steps with alternating origins and scales. Max history error %.9f cm."),Steps,RebaseError);
	LightStats.Report(TEXT("Lightweight"),Steps);
	UE_LOG(LogTrialCloth,Display,TEXT("Single LOD, max simulation separation %.5f cm, mapped vertices %d, no skeletal components"),
		Difference,G.RenderMap.Num());
	const FString Folder = FPaths::ProjectSavedDir()/TEXT("Trial");
	IFileManager::Get().MakeDirectory(*Folder,true);
	if (!FFileHelper::SaveStringToFile(CSV,*(Folder/TEXT("Cloth.csv")))) return 7;
	if (ChaosStats.Pin>.1 || LightStats.Pin>.1)
	{
		UE_LOG(LogTrialCloth,Error,TEXT("Pin drift exceeded the 0.1 cm trial threshold."));
		return 8;
	}
	return 0;
}
