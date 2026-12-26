// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"

namespace ESG::Dynamic
{
	using namespace ESG::World;
	bool Compile(FESGContext& C, const FRow& Definition, FRow& Owner, FRow& Build);
	bool HandlersCurrent(const FRow& Build);
	bool Define(FESGContext& C, const FRow& A);
	bool Growth(FESGContext& C, const FRow& A);
	bool BuildInfo(FESGContext& C, const FRow& A);
	bool ResolveBuild(FESGContext& C, const FRow& A, FRow& Owner, FRow& Build, bool bPreview);
	bool ReplaceSource(FESGContext& C, FRow& Owner, const FRow& A);
}
