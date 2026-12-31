// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Assets/EFAssetAuditSources.h"

namespace EFAssetAudit
{
	struct FOptions
	{
		FString Roots, Candidates, Gaps, BuildId;
		TArray<FString> ExpectedSources;
		int32 MaxEdges = 200000;
		int32 MaxDepth = 8, MaxPackages = 10000;
		bool bProviders = false, bManager = false;
	};

	struct FRow
	{
		FString Package, Status, Source, Chain;
	};

	struct FEdge
	{
		FName From, To;
		FString Kind, Scope;
	};

	struct FReport
	{
		TArray<FRow> Rows;
		TMap<FName, FString> Roots;
		TMap<FName, TArray<FString>> Classes;
		TArray<FEdge> Edges;
		TMultiMap<FName, int32> Incoming;
		TArray<FString> Active;
		FOptions Settings;
		TArray<FString> Gaps, Notes;
		int32 Visited = 0;
		bool Save(const FString& File, bool bGraph = false) const;
	};

	struct FLink
	{
		FName Package;
		FString Kind;
		FString Scope = TEXT("Unknown");
	};

	/** A metadata-only expansion. Return false if this package could not be inspected. */
	using FExpand = TFunctionRef<bool(FName, TArray<FLink>&)>;
	FReport Traverse(const FOptions& Options, const FSources& Sources, TArray<FName> Candidates, FExpand Expand);
	FReport Scan(const FOptions& Options);
}
