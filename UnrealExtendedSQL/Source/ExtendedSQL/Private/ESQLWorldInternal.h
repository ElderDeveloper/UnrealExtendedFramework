// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorld.h"
#include "ESQLConnection.h"

struct sqlite3_stmt;

namespace ESQL::World
{
	using FAnswers = TMap<FString, FString>;
	using FRenames = TMap<FString, FAnswers>;

	struct FPrivateWorld
	{
		FConnection Connection;
		~FPrivateWorld() { Connection.Close(); }
	};

	/** Called once on the final private candidate, or the initial stage when replaying a portable profile. */
	using FBeforeSeed = TFunction<FESQLResult(sqlite3*)>;
	bool ProjectTable(const FString& Name);
	FESQLResult Build(const FESQLWorldPlan& Plan, const FString& SourcePath, FESQLUpgradeReport& Out,
		TUniquePtr<FPrivateWorld>& Previous, bool bRestore = false, const FBeforeSeed& BeforeSeed = {},
		int32 PortableVersion = 0);
#if ESQL_WITH_PLATFORM_SAVES
	/** Empty Source starts a new world. After validation, rebuild from the trusted release schema.
	 * Source metadata describes the stored generation before migration or newcomer seeds.
	 * Pass Live only on its writer queue to preflight a capture against the already attached catalog. */
	FESQLResult BuildMemory(const FESQLWorldPlan& Plan, TArray<uint8>& Source, FESQLUpgradeReport& Out,
		TUniquePtr<FPrivateWorld>& Prepared, FESQLUpgradeReport* SourceMeta = nullptr, FString* SourceCatalogHash = nullptr,
		int32 MaxValueBytes = FESQLLimits().MaxValueBytes, const FConnection* Live = nullptr);
#endif

	FString Fingerprint(const void* Bytes, int32 Count);
	FString Quote(const FString& Name);
	FString Literal(const FString& Value);
	FString Field(sqlite3_stmt* Stmt, int32 Index);
	bool PackKey(const FString& Value, FString& Pack);
	bool AddRenames(TConstArrayView<FESQLRename> Entries, FRenames& Maps, const FString& Pack = {});
}
