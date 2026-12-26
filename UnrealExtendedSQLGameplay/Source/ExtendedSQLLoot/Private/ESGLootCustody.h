// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"

namespace ESGLoot
{
	bool Authorized(FESGContext& C, const FJsonObject& Roll, const FJsonObject& Args);
	bool CheckGuards(FESGContext& C, const FJsonObject& Option);
	bool SettleHold(FESGContext& C, FJsonObject& Counters, const FJsonObject& Option, bool Issue, bool Choice);
	bool Pay(FESGContext& C, FJsonObject& Roll, const FJsonObject& Args, bool Expiring, bool Delivered = false);
	bool DeliveryShape(FESGContext& C, const FJsonObject& Roll);
	bool Receipt(FESGContext& C, const FJsonObject& Args);
	bool Pending(FESGContext& C, const FJsonObject& Args);
	bool Compact(FESGContext& C, const FJsonObject& Args);
	bool Upgrade(FESGContext& C, const FJsonObject& Args);
	bool Dispatch(FESGContext& C, const FJsonObject& Args);
	bool Outbox(FESGContext& C, const FJsonObject& Args);
	bool Reconcile(FESGContext& C, const FJsonObject& Args);
}
