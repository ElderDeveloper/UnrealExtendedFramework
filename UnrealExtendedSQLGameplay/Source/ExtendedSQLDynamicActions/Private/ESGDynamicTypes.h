// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"

namespace ESG::Dynamic
{
	using namespace ESG::World;
	bool ValidHandler(const FRow& Node);
	bool ExpandTemplates(FESGContext& C, FRow& Definition);
	bool CheckFlow(const FRow& Root, const FRow& Definition);
	bool CallbackValue(const FRow& Binding, const FValue& Value);
	bool BindInputs(const FRow& Node, FRow& Call, const FRow& Values, const FRow* Answers);
	bool CaptureOutputs(const FRow& Node, const FRow& Reply, FRow& Values);
	bool TestCondition(FESGContext& C, const FRow& Node, bool& bPass);
}
