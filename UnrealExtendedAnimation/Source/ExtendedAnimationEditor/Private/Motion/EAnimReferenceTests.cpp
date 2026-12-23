// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimImporter.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Tests/EAnimNativePose.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/MemStack.h"
#include "Motion/EAnimMotion.h"
#include "SkinnedAssetCompiler.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPartImport, "UnrealExtendedAnimation.Motion.MeshImport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimPartImport::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube")));
	if (!TestNotNull(TEXT("Engine skeletal cube"), Mesh.Get())) return false;
	USkinnedAsset* Meshes[] = { Mesh.Get() };
	FSkinnedAssetCompilingManager::Get().FinishCompilation(Meshes);
	if (!TestNotNull(TEXT("Engine cube skeleton"), Mesh->GetSkeleton())) return false;
	const int32 OriginalBones = Mesh->GetSkeleton()->GetReferenceSkeleton().GetNum();
	TStrongObjectPtr<UEAnimRigBinding> Rig(NewObject<UEAnimRigBinding>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	Rig->SourceMesh = Mesh.Get();
	Part->SourceMesh = Mesh.Get();
	Part->Rig = Rig.Get();
	FString Error;
	if (!FEAnimImporter::Reimport(*Rig, Error) || !FEAnimImporter::Reimport(*Part, Error))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("Skeleton untouched"), Mesh->GetSkeleton()->GetReferenceSkeleton().GetNum(), OriginalBones);
	TestTrue(TEXT("Skin has triangles, binds and section maps"), Part->Indices.Num() > 0 && Part->InverseBinds.Num() > 0 &&
		!Part->Sections.IsEmpty() && !Part->Sections[0].JointMap.IsEmpty());
	const int32 Count = Part->Vertices.Num();
	Part->Shape = TEXT("missing_shape");
	TestFalse(TEXT("Missing required shape"), FEAnimImporter::Reimport(*Part, Error));
	TestEqual(TEXT("Failed import preserved mesh"), Part->Vertices.Num(), Count);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimSkeletalReference, "UnrealExtendedAnimation.Motion.SkeletalReference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimSkeletalReference::RunTest(const FString& Parameters)
{
	// Editor-only engine examples are read as inputs. No game content or new disk assets are required.
	const FString Folder = TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/");
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, *(Folder + TEXT("TutorialTPP.TutorialTPP"))));
	if (!TestNotNull(TEXT("Engine tutorial mesh"), Mesh.Get())) return false;
	USkinnedAsset* Meshes[] = { Mesh.Get() };
	FSkinnedAssetCompilingManager::Get().FinishCompilation(Meshes);
	TStrongObjectPtr<UEAnimRigBinding> Rig(NewObject<UEAnimRigBinding>());
	TStrongObjectPtr<UEAnimMotionBank> Bank(NewObject<UEAnimMotionBank>());
	Rig->SourceMesh = Mesh.Get();
	FString Error;
	if (!FEAnimImporter::Reimport(*Rig, Error))
	{
		AddError(Error);
		return false;
	}
	Bank->Rig = Rig.Get();
	TArray<TStrongObjectPtr<UAnimSequence>> Clips;
	for (const FString& Name : {FString(TEXT("Tutorial_Idle")), FString(TEXT("Tutorial_Walk_Fwd"))})
	{
		UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *(Folder + Name + TEXT(".") + Name));
		if (!TestNotNull(TEXT("Engine sequence"), Clip)) return false;
		Clips.Emplace(Clip);
		FEAnimTake& Take = Bank->Takes.AddDefaulted_GetRef();
		Take.Id = *Name;
		Take.Source = Clip;
		Take.RowsPerPage = 8;
		Take.RootPolicy = EEAnimRootPolicy::Visual;
	}
	if (!FEAnimImporter::Reimport(*Bank, Error))
	{
		AddError(Error);
		return false;
	}
	TArray<FString> Keys;
	for (const FEAnimTake& Take : Bank->Takes) Keys.Add(Take.DerivedKey);
	if (!FEAnimImporter::Reimport(*Bank, Error))
	{
		AddError(Error);
		return false;
	}
	if (!TestEqual(TEXT("All clips retained after reimport"), Bank->Takes.Num(), Keys.Num())) return false;
	for (int32 I = 0; I < Keys.Num(); ++I)
	{
		const FEAnimTake& Take = Bank->Takes[I];
		TestEqual(*FString::Printf(TEXT("Stable key after reimport of %s"), *Take.Id.ToString()), Take.DerivedKey, Keys[I]);
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	FEAnimNativePose Reference(*Mesh);

	FString Report;
	const bool bExport = FParse::Value(FCommandLine::Get(), TEXT("ExtendedAnimationMotionReport="), Report);
	FString Rows(TEXT("take,seconds,joint,x,y,z,qx,qy,qz,qw,sx,sy,sz,position_error_cm,rotation_error_deg\n"));
	for (int32 I = 0; I < Clips.Num(); ++I)
	{
		const FEAnimTake& Take = Bank->Takes[I];
		double PeakCm = 0;
		double PeakDeg = 0;
		for (int32 K = 0; K <= 2 * Take.Intervals; ++K)
		{
			// Evaluate the original sequence at keys and halfway across every pair, including page joins.
			const double Time = Take.Duration * K / FMath::Max(1, 2 * Take.Intervals);
			TArray<FTransform> Native, Local, Sampled;
			Reference.Sample(*Clips[I], Time, Native);
			if (!TestTrue(TEXT("Evaluate baked sample"), Take.Sample(*Rig, Time, Local) &&
				FEAnimMotion::BuildComponentPose(*Rig, Local, Sampled))) return false;
			for (int32 J = 0; J < Native.Num(); ++J)
			{
				const FVector P = Native[J].GetTranslation();
				const FQuat Q = Native[J].GetRotation();
				const FVector S = Native[J].GetScale3D();
				const double Cm = FVector::Distance(P, Sampled[J].GetTranslation());
				const double Deg = FMath::RadiansToDegrees(Q.GetNormalized().AngularDistance(Sampled[J].GetRotation().GetNormalized()));
				PeakCm = FMath::Max(PeakCm, Cm);
				PeakDeg = FMath::Max(PeakDeg, Deg);
				if (bExport)
				{
					Rows += FString::Printf(TEXT("%s,%.9f,%s,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g\n"),
						*Take.Id.ToString(), Time, *Rig->Joints[J].Id.ToString(), P.X, P.Y, P.Z, Q.X, Q.Y, Q.Z, Q.W, S.X, S.Y, S.Z, Cm, Deg);
				}
			}
		}
		AddInfo(FString::Printf(TEXT("%s, %d joints x %d samples: peak %.6f cm, %.6f degrees"),
			*Take.Id.ToString(), Ref.GetNum(), 2 * Take.Intervals + 1, PeakCm, PeakDeg));
		TestTrue(TEXT("Whole-rig peak position error below 0.5 cm"), PeakCm < 0.5);
		TestTrue(TEXT("Whole-rig peak angle error below 0.25 degrees"), PeakDeg < 0.25);
	}
	if (bExport) TestTrue(TEXT("Write reference CSV"), FFileHelper::SaveStringToFile(Rows, *Report, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	return true;
}

#endif
