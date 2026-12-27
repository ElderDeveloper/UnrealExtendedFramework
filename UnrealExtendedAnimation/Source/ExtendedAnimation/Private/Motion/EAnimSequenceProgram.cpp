// Copyright Moon Punch Games. All Rights Reserved.
#include "Motion/EAnimSequenceProgram.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AnimSequenceBase.h"
#include "BoneContainer.h"
#include "BonePose.h"

double FEAnimSequencePlay::Position(const double Clock, const TOptional<double> Phase) const
{
	if (Length <= 0.f) return From;
	if (Phase.IsSet()) return From + FMath::Clamp(Phase.GetValue(), 0., 1.) * Length;
	const double Elapsed = FMath::Max(0., (Clock - Start) * Rate);
	return From + (bLoop ? FMath::Fmod(Elapsed, double(Length)) : FMath::Min(Elapsed, double(Length)));
}

FEAnimSequenceProgram::FEAnimSequenceProgram(FPoseContext& Output, TConstArrayView<uint8> Groups, double Clock, float RootScale)
	: Out(Output), BoneGroups(Groups), Now(Clock), Scale(RootScale)
{
}

bool FEAnimSequenceProgram::Sample(const FEAnimSequencePlay& Play, const TOptional<double> Phase, FPoseContext& Into) const
{
	const FBoneContainer& Required = Into.Pose.GetBoneContainer();
	// Do not enter a skeleton remapping while a different streaming mesh is being registered.
	if (!Play || Play.Clip->GetSkeleton() != Required.GetSkeletonAsset() || !Into.Pose.GetNumBones() ||
		!FMath::IsFinite(Scale) || Play.From < 0.f || Play.Length < 0.f) return false;
	const double Position = Play.Position(Now, Phase);
	if (!FMath::IsFinite(Position)) return false;
	const FAnimExtractContext Context(Position, false, {}, Play.bLoop);
	FAnimationPoseData Data(Into);
	Play.Clip->GetAnimationPose(Data, Context);
	if (Play.bRoot)
	{
		FTransform Root = Play.Clip->ExtractRootTrackTransform(Context, &Required);
		Root.ScaleTranslation(Scale);
		Into.Pose[FCompactPoseBoneIndex(0)] = Root;
	}
	return true;
}

bool FEAnimSequenceProgram::Base(const FEAnimSequencePlay& Play, const TOptional<double> Phase, TFunctionRef<void(FPoseContext&)> Modify)
{
	Protected = 0;
	if (!Sample(Play, Phase, Out))
	{
		Out.ResetToRefPose();
		return false;
	}
	Modify(Out);
	return true;
}

bool FEAnimSequenceProgram::Layer(const FEAnimSequencePlay& Play, uint8 Mask, const TOptional<double> Phase,
	TFunctionRef<void(FPoseContext&)> Modify, uint8 SecondaryMask, float SecondaryWeight)
{
	if (Out.Pose.GetNumBones() != BoneGroups.Num() || !FMath::IsFinite(SecondaryWeight)) return false;
	Mask &= ~Protected;
	SecondaryMask &= ~(Protected | Mask);
	if (SecondaryWeight <= ZERO_ANIMWEIGHT_THRESH) SecondaryMask = 0;
	if (!(Mask | SecondaryMask)) return false;
	FPoseContext Scratch(Out);
	if (!Sample(Play, Phase, Scratch)) return false;
	Modify(Scratch);
	const auto& From = Scratch.Pose.GetBones();
	TArrayView<FTransform> To = Out.Pose.GetMutableBones();
	for (int32 I = 0; I < To.Num(); ++I)
	{
		const uint8 Group = BoneGroups[I];
		if (Group & Protected) continue;
		if (Group & Mask) To[I] = From[I];
		else if (Group & SecondaryMask) To[I].BlendWith(From[I], FMath::Min(SecondaryWeight, 1.f));
	}
	return true;
}
