// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGRetention.h"

struct FESGTransfer;

namespace ESGItems
{
	bool PackItems(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, FJsonObject& Records, FString& Problem);
	bool InstallItems(const FESGTransfer& T, const FString& Holder, const FJsonObject& State, const FJsonObject& Records, TArray<TSharedPtr<FJsonValue>>& Steps, FString& Problem);
	/** The earliest deadline of a stack, a reservation, a job, an attempt or an unused attachment, or -1. */
	int64 NextItemWork(const FJsonObject& Root, int64 Now);
	void OpenItems(FESGContext& C, int64& Budget, bool& bMore);
	void OpenGrants(FESGContext& C, int64& Budget, bool& bMore);
	bool GiveLate(FESGContext& C);
	/** Report the gains and losses that a large plan had no room for, as far as this one has room. */
	bool TellRest(FESGContext& C);
	void PruneItems(FESGContext& C, int64 Before, ESG::Retention::FBudget& Budget);
}
