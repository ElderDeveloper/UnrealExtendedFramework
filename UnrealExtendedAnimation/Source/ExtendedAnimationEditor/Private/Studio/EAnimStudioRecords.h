// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class SWidget;
struct FEAnimPreview;
class UMaterialInterface;
class UEAnimPart;
class UEAnimMotionBank;
struct FEAnimMarker;
struct FEAnimTake;
struct FEAnimSection;
class UEAnimPhysics;

namespace EAnimStudio
{
	struct FStudioContext;
	int32 SelectedMarkerIndex(const FStudioContext& Context,const FEAnimTake& Take);
	bool EditTakeMarker(FStudioContext& Context,UEAnimMotionBank* Bank,FName TakeId,FEAnimMarker Before,FEAnimMarker After);
	// Refuse while a scene role still hands over on this marker.
	bool RemoveTakeMarker(FStudioContext& Context,UEAnimMotionBank* Bank,FName TakeId,FEAnimMarker Marker);
	float FaceChannelValue(const FEAnimPreview& Preview,FName Channel);
	int32 InitialMaskJoint(const FStudioContext& Context);
	FString SectionAttachment(const UEAnimPart& Part,const FEAnimSection& Section);
	FName SelectedSection(const FStudioContext& Context, FName Slot, const UEAnimPart& Part);
	bool SetSectionMaterial(FStudioContext& Context, FName Slot, UEAnimPart* Part, FName Section, UMaterialInterface* Material);
	UEAnimPhysics* PinnedPhysics(const FStudioContext& Context);
	TSharedRef<SWidget> Records(TSharedRef<FStudioContext> Context);
}
