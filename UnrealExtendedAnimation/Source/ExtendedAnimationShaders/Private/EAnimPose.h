// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EAnimRender.h"
#include "RenderGraphFwd.h"

namespace EAnimRender
{
	void ReportComputePipelines(bool bCache);
	FRDGBufferRef AssembleAtlas(FRDGBuilder& Graph, const FGroupRef& Group);
	FRDGBufferRef Solve(FRDGBuilder& Graph, FRDGBufferRef Rest, FRDGBufferRef Keys,
		const FFrame& Frame, uint32 Joints, uint64 Epoch);
	FRDGBufferRef FinishSurface(FRDGBuilder& Graph, FRDGBufferRef Geometry, FRDGBufferRef Bind,
		FRDGBufferRef Palette, FRDGBufferRef Actors, uint32 Vertices, uint32 Instances);
}
