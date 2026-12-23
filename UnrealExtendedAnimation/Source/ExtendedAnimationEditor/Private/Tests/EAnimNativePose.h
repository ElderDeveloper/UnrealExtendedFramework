// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Animation/AnimSequence.h"
#include "Animation/AttributesRuntime.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/MemStack.h"

// Independent of the importer and the baked evaluator. The compact pose and
// extracted attributes use this object's scoped memstack mark.
class FEAnimNativePose
{
	const FReferenceSkeleton& Ref;
	FMemMark Mark;
	FBoneContainer Bones;
	FCompactPose Pose;
	FBlendedCurve Curve;
	UE::Anim::FStackAttributeContainer Attributes;
public:
	explicit FEAnimNativePose(USkeletalMesh& Mesh) : Ref(Mesh.GetRefSkeleton()), Mark(FMemStack::Get())
	{
		TArray<FBoneIndexType> Required;
		for (int32 J = 0; J < Ref.GetNum(); ++J) Required.Add(FBoneIndexType(J));
		Bones.InitializeTo(Required, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), Mesh);
		Pose.SetBoneContainer(&Bones);
		Curve.InitFrom(Bones);
	}
	void Sample(UAnimSequence& Clip, double Time, TArray<FTransform>& Native)
	{
		FAnimationPoseData Data(Pose, Curve, Attributes);
		Clip.GetAnimationPose(Data,FAnimExtractContext(Time,false));
		TArray<FTransform> Local = Ref.GetRefBonePose();
		for (const FCompactPoseBoneIndex I : Pose.ForEachBoneIndex()) Local[Bones.MakeMeshPoseIndex(I).GetInt()] = Pose[I];
		Native.SetNumUninitialized(Ref.GetNum());
		FAnimationRuntime::FillUpComponentSpaceTransforms(Ref, Local, Native);
	}
};
