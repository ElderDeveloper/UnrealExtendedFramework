// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class AActor;
class UEAnimMotionBank;
class UEAnimPart;
struct FEAnimSurfaceFrame;
struct FTrialCrowdState;

class FTrialCrowd
{
public:
	bool Start(AActor& Owner,UEAnimMotionBank& Bank,UEAnimPart& Part,int32 Population,FString& Error);
	bool Step(int32 Frame,TArray<FEAnimSurfaceFrame>& Frames,int32& Shapes,int32& Contacts,uint32& Hash,FString& Error);
	bool CheckBounds(const FBox& Bounds) const;
	bool Save(const FString& Folder) const;
private:
	TSharedPtr<FTrialCrowdState> State;
};
