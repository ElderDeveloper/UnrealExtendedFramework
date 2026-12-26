// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"

namespace ESG::Progression
{
	using namespace ESG::World;
	bool DefineCollections(FESGContext& C, FRow& S, const FRow& A);
	bool Discover(FESGContext& C, FRow& S, const FRow& A);
	bool Knowledge(FESGContext& C, FRow& S, const FRow& A);
	bool ClaimDiscovery(FESGContext& C, FRow& S, const FRow& A);
}
