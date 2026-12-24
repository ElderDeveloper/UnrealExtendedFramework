// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS && !UE_SERVER
#include "EAnimRender.h"
#include "Rendering/EAnimSurfaceComponent.h"

namespace EAnimSurfaceTest
{
	bool Pack(const UEAnimMotionBank& Bank, UEAnimPart* Part, const TArray<FEAnimSurfaceFrame>& Frames,
		bool bShare, EAnimRender::FMesh& OutMesh, EAnimRender::FFrame& OutFrame, FString& Error);
}
#endif
