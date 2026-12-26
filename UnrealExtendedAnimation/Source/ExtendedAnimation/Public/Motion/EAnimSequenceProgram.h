// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class UAnimSequenceBase;
struct FPoseContext;

/** Externally clocked, cropped sequence. The owner keeps the source resident until evaluation finishes. */
struct EXTENDEDANIMATION_API FEAnimSequencePlay
{
	const UAnimSequenceBase* Clip = nullptr;
	float From = 0.f;
	float Length = 0.f;
	float Rate = 1.f;
	double Start = 0.0;
	bool bLoop = true;
	/** Apply locked root travel to the pose once. Distance-driven loops normally leave this false. */
	bool bRoot = false;
	explicit operator bool() const { return Clip != nullptr; }
	double Position(double Clock, TOptional<double> Phase = {}) const;
};

/**
 * CPU sequence program for an Unreal skeletal mesh. Evaluates directly from the engine's resident compressed
 * tracks into its compact pose. Extra joints keep the current mesh's reference transforms. No motion bank copy,
 * driver tick or UObject creation on the worker. All views are borrowed for this evaluation only.
 */
class EXTENDEDANIMATION_API FEAnimSequenceProgram
{
public:
	/** Each compact bone belongs to one or more of the caller's eight groups. */
	FEAnimSequenceProgram(FPoseContext& Output, TConstArrayView<uint8> Groups, double Clock, float RootScale);
	/** A failed base leaves a reference pose. An invalid layer leaves the previous pose intact. */
	bool Base(const FEAnimSequencePlay& Play, TOptional<double> Phase = {}, TFunctionRef<void(FPoseContext&)> Modify = NoChange);
	bool Layer(const FEAnimSequencePlay& Play, uint8 Mask, TOptional<double> Phase = {},
		TFunctionRef<void(FPoseContext&)> Modify = NoChange, uint8 SecondaryMask = 0, float SecondaryWeight = 0.f);
	/** Excludes these joints from all subsequent sequence layers. */
	void Protect(uint8 Mask) { Protected |= Mask; }
	static void NoChange(FPoseContext&) {}

private:
	bool Sample(const FEAnimSequencePlay& Play, TOptional<double> Phase, FPoseContext& Into) const;
	FPoseContext& Out;
	TConstArrayView<uint8> BoneGroups;
	double Now;
	float Scale;
	uint8 Protected = 0;
};
