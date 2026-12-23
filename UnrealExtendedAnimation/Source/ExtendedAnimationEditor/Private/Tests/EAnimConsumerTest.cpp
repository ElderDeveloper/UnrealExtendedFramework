// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimImporter.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimSequence.h"
#include "Animation/MorphTarget.h"
#include "Components/SkeletalMeshComponent.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Tests/EAnimNativePose.h"
#include "EAnimPlayback.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/MemStack.h"
#include "Motion/EAnimMotion.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "SkinnedAssetCompiler.h"

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FEAnimConsumerTrial, "UnrealExtendedAnimation.Trial.Consumer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

void FEAnimConsumerTrial::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	FString Paths;
	if (!FParse::Value(FCommandLine::Get(), TEXT("ExtendedAnimationMeshes="), Paths, false)) return;
	Paths.ParseIntoArray(Commands, TEXT(","), true);
	for (const auto& Path : Commands) Names.Add(FPaths::GetBaseFilename(Path));
}

bool FEAnimConsumerTrial::RunTest(const FString& Path)
{
	FString Sequence;
	if (!FParse::Value(FCommandLine::Get(), TEXT("ExtendedAnimationSequence="), Sequence)) return false;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr,*Path));
	TStrongObjectPtr<UAnimSequence> Clip(LoadObject<UAnimSequence>(nullptr,*Sequence));
	if (!TestNotNull(TEXT("Mesh"),Mesh.Get()) || !TestNotNull(TEXT("Sequence"),Clip.Get())) return false;
	USkinnedAsset* Wait[] = {Mesh.Get()};
	FSkinnedAssetCompilingManager::Get().FinishCompilation(Wait);
	TStrongObjectPtr<UEAnimRigBinding> Rig(NewObject<UEAnimRigBinding>());
	TStrongObjectPtr<UEAnimMotionBank> Bank(NewObject<UEAnimMotionBank>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	const auto& Ref = Mesh->GetRefSkeleton();
	AddInfo(FString::Printf(TEXT("Source %s with %d joints and %d shapes"), *Mesh->GetName(), Ref.GetNum(), Mesh->GetMorphTargets().Num()));
	Rig->SourceMesh = Mesh.Get();
	FString Error;
	if (!FEAnimImporter::Reimport(*Rig,Error)) { AddError(Error); return false; }
	Part->SourceMesh = Mesh.Get();
	Part->Rig = Rig.Get();
	for (const auto& Morph : Mesh->GetMorphTargets())
	{
		if (Morph && Morph->GetName().Contains(TEXT("jaw")))
		{
			Part->Shape = Morph->GetFName();
			break;
		}
	}
	const bool bPart = FEAnimImporter::Reimport(*Part,Error);
	if (!bPart) AddError(Error);
	else AddInfo(FString::Printf(TEXT("Bound LOD 0: %d vertices, %d triangles, %d sections, shape %s"),
		Part->Vertices.Num(),Part->Indices.Num()/3,Part->Sections.Num(),*Part->Shape.ToString()));
	Bank->Rig = Rig.Get();
	auto& Source = Bank->Takes.AddDefaulted_GetRef();
	Source.Id = TEXT("action");
	Source.Source = Clip.Get();
	Source.RootPolicy = EEAnimRootPolicy::Visual;
	if (!FEAnimImporter::Reimport(*Bank, Error)) { AddError(Error); return false; }
	if (bPart)
	{
		auto* Surface = NewObject<UEAnimSurfaceComponent>();
		if (!Surface->Configure(Bank.Get(),{Part.Get()},Error)) AddError(Error);
	}
	UEAnimMotionProgram* Program = NewObject<UEAnimMotionProgram>();
	Program->Bank = Bank.Get();
	Program->PopulateFromBank();
	FEAnimPlayback Runtime;
	auto Binding = Runtime.Bind(Program);
	if (!Binding.IsSuccess() || !Runtime.Start(NAME_None)) { AddError(Binding.ToString()); return false; }
	FEAnimNativePose Reference(*Mesh);
	// A transient unregistered component is only used by the engine reference
	// skinning function. No renderer or tick is attached to it.
	TStrongObjectPtr<USkeletalMeshComponent> ReferenceSkin(NewObject<USkeletalMeshComponent>());
	if (bPart) ReferenceSkin->SetSkeletalMesh(Mesh.Get());
	double PeakCm = 0, PeakAngle = 0, PeakSkin = 0;
	int32 MaxInfluences = 0;
	FName Worst;
	for (int32 Frame = 0; Frame <= 60; ++Frame)
	{
		const double Time = Clip->GetPlayLength() * Frame / 60.;
		TArray<FTransform> Native, Direct, Shared;
		Reference.Sample(*Clip,Time,Native);
		FEAnimPoseCache Cache;
		Runtime.Seek(Time);
		if (!Runtime.Evaluate(Direct) || !Runtime.Evaluate(Shared,&Cache) || !Runtime.Evaluate(Shared,&Cache)) return false;
		for (int32 J = 0; J < Native.Num(); ++J)
		{
			if (!Direct[J].Equals(Shared[J],1.e-6)) { AddError(TEXT("Direct and shared poses differ")); return false; }
			const double Distance = FVector::Dist(Native[J].GetTranslation(),Direct[J].GetTranslation());
			if (Distance > PeakCm) { PeakCm = Distance; Worst = Ref.GetBoneName(J); }
			PeakAngle = FMath::Max(PeakAngle, FMath::RadiansToDegrees(Native[J].GetRotation().GetNormalized().AngularDistance(Direct[J].GetRotation().GetNormalized())));
		}
		if (bPart && Frame % 10 == 0)
		{
			const auto& LOD = Mesh->GetResourceForRendering()->LODRenderData[0];
			TArray<FMatrix44f> ReferenceMatrices, ImportedMatrices;
			for (int32 J = 0; J < Native.Num(); ++J)
			{
				ReferenceMatrices.Add(Mesh->GetRefBasesInvMatrix()[J] * FMatrix44f(Native[J].ToMatrixWithScale()));
				ImportedMatrices.Add(Part->InverseBinds[J] * FMatrix44f(Direct[J].ToMatrixWithScale()));
			}
			TArray<FVector3f> ReferencePositions;
			USkinnedMeshComponent::ComputeSkinnedPositions(ReferenceSkin.Get(),ReferencePositions,ReferenceMatrices,
				LOD,*LOD.GetSkinWeightVertexBuffer());
			for (const auto& Vertex : Part->Vertices)
			{
				if (!ReferencePositions.IsValidIndex(Vertex.SourceVertex)) return false;
				FVector3f Imported = FVector3f::ZeroVector;
				int32 Used = 0;
				for (int32 K = 0; K < FEAnimVertex::MaxInfluences; ++K)
				{
					const float Weight = Vertex.GetWeight(K);
					if (Weight <= 0) continue;
					Imported += FVector3f(ImportedMatrices[Vertex.GetJoint(K)].TransformPosition(Vertex.Position)) * Weight;
					++Used;
				}
				MaxInfluences = FMath::Max(MaxInfluences,Used);
				PeakSkin = FMath::Max(PeakSkin,double(FVector3f::Dist(ReferencePositions[Vertex.SourceVertex],Imported)));
			}
		}
	}
	if (bPart)
	{
		AddInfo(FString::Printf(TEXT("Native skin comparison: 7 samples, up to %d influences, peak %.6f cm"),MaxInfluences,PeakSkin));
		TestTrue(TEXT("Within vertex tolerance"),PeakSkin <= .5);
	}
	AddInfo(FString::Printf(TEXT("Native comparison: 61 samples, peak %.6f cm at %s, %.6f degrees"),PeakCm,*Worst.ToString(),PeakAngle));
	TestTrue(TEXT("Within positional tolerance"),PeakCm <= .5);
	TestTrue(TEXT("Within angular tolerance"),PeakAngle <= 1);
	return true;
}
#endif
