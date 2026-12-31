// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EFAssetReport.h"
#include "Dom/JsonObject.h"

namespace EFAssetAudit
{
	using FObject = TSharedPtr<FJsonObject>;
	using FValues = TArray<TSharedPtr<FJsonValue>>;

	const FValues& Rows(const FObject& Obj, const TCHAR* Key);
	FString Field(const FObject& Obj, const TCHAR* Key);
	FString Format(const FObject& Obj, const TCHAR* Key);

	/** Indexes only reference immutable report rows. Navigation never resolves or loads a UObject. */
	struct FPackageModel
	{
		FObject Data;
		TMap<FString, FObject> Packages;
		TArray<FString> Roots;
		TMultiMap<FString, int32> Outgoing, Incoming;
		TMultiMap<FString, FObject> Findings;
		TSet<FString> Selection;

		explicit FPackageModel(FObject InData);
		bool Focus(const FEFAssetInspectorSelection& Capture, FString& Message);
		TSet<FString> Reach(TArray<FString> Seeds, int32 Skip = INDEX_NONE, bool bReverse = false) const;
		FString Preview(const FString& Root, int32 Edge) const;
		FString Details(const FString& Package) const;
	};
}
