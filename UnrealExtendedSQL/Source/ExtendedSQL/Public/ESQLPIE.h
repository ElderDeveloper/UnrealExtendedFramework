// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

#if WITH_EDITOR

namespace ESQL { class FConnection; }
class UESQLSubsystem;

struct FESQLQueryCost
{
	FString Name;
	int32 Calls = 0;
	int32 Failures = 0;
	double TotalMs = 0;
	double SlowestMs = 0;
	int64 MaxSteps = 0;
};

struct FESQLPlayInfo
{
	FString Source;
	FString Catalog;
	int64 CatalogGeneration = 0;
	int64 Revision = 0;
	int32 Pending = 0;
	int32 Capacity = 0;
	TArray<FESQLQueryCost> Queries;
};

/** Frozen memory copy. Only bounded read statements are exposed. Independent of the lifetime of the PIE session. */
class EXTENDEDSQL_API FESQLInspection final
{
public:
	FESQLInspection();
	~FESQLInspection();
	FESQLInspection(const FESQLInspection&) = delete;
	FESQLInspection& operator=(const FESQLInspection&) = delete;
	const FESQLPlayInfo& GetInfo() const { return Info; }
	FESQLResult Read(const FESQLStatement& Statement) const;
	static FESQLResult OpenSave(const FString& Path, TSharedPtr<FESQLInspection>& Out);
	/** Compare the checked report copy against the exact archived catalog image, never the active catalog. */
	static FESQLResult OpenReport(const FString& Directory, const FString& ArchivedCatalog, TSharedPtr<FESQLInspection>& Out);

private:
	friend class FESQLPIE;
	FESQLPlayInfo Info;
	FESQLLimits Limits;
	TUniquePtr<ESQL::FConnection> Copy;
};

/** Only sessions opened by a local Play In Editor game instance are eligible. */
class EXTENDEDSQL_API FESQLPIE final
{
public:
	using FCapture = TFunction<void(FESQLResult, TSharedPtr<FESQLInspection>)>;
	static bool Describe(const FESQLSession& Session, FESQLPlayInfo& Out);
	static int64 Capture(FESQLSession& Session, FCapture Callback);
	/** Explicit opt-in for one proposed catalog. Caller receives a refusal when a reopen is needed. */
	static int64 SwapCatalog(FESQLSession& Session, FString Path, FESQLSession::FCallback Callback);

private:
	friend class UESQLSubsystem;
	static void Register(FESQLSession& Session, const FESQLProfile& Profile, int32 Instance);
};

#endif
