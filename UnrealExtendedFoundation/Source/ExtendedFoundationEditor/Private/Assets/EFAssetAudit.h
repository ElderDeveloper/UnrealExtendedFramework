// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Assets/EFAssetAuditSources.h"

namespace EFAssetAudit
{
	struct FOptions
	{
		FString Roots, Candidates, Gaps;
		int32 MaxDepth = 8, MaxPackages = 10000;
		bool bProviders = false, bManager = false;
	};

	struct FRow
	{
		FString Package, Status, Source, Chain;
	};

	struct FReport
	{
		TArray<FRow> Rows;
		TArray<FString> Gaps, Notes;
		int32 Visited = 0;
		bool Save(const FString& File) const;
	};

	struct FLink
	{
		FName Package;
		FString Kind;
	};

	/** A metadata-only expansion. Return false if this package could not be inspected. */
	using FExpand = TFunctionRef<bool(FName, TArray<FLink>&)>;
	FReport Traverse(const FOptions& Options, const FSources& Sources, TArray<FName> Candidates, FExpand Expand);
	FReport Scan(const FOptions& Options);
}
