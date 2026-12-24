// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPIE.h"

#if WITH_EDITOR
namespace ESQL
{
	// Only the game thread updates diagnostics. A worker records duration in the job itself.
	struct FPlay
	{
		struct FSample
		{
			FString Name;
			double At;
			double DurationMs;
			int64 Steps;
			bool bFailed;
		};

		FString Source, Profile, Catalog;
		int32 Instance = INDEX_NONE;
		bool bReplica = false;
		int64 Generation = 0;
		bool bSwapping = false;
		bool bCapturing = false;
		bool bManaged = false;
		int32 MaxImageMB = 0;
		TArray<FESQLResidentSpec> CatalogTables;
		TArray<FSample> Samples;

		void Record(const FString& Name, double DurationMs, const FESQLResult& Result);
		void Describe(FESQLPlayInfo& Out) const;
	};
}
#endif
