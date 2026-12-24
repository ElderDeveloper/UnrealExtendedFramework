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
	FString Profile;
	/** The play instance that owns the session. INDEX_NONE for a file. */
	int32 Instance = INDEX_NONE;
	/** A guest's copy of what the host sent. */
	bool bReplica = false;
	FString Catalog;
	int64 CatalogGeneration = 0;
	int64 Revision = 0;
	int32 Pending = 0;
	int32 Capacity = 0;
	TArray<FESQLQueryCost> Queries;
};

/** A table of a snapshot, in the world or in the attached catalog. */
struct FESQLInspectedTable
{
	FString Database, Name;
	int64 Rows = 0;
	TArray<FString> Columns, Keys;
};

enum class EESQLRowChange : uint8 { Added, Removed, Changed };

struct FESQLRowDifference
{
	EESQLRowChange Kind = EESQLRowChange::Changed;
	/** Values in the order of FESQLTableDifference::Columns. Empty where the row does not exist. */
	TArray<FESQLValue> Before, After;
};

/** What happened to one table between snapshot A and snapshot B. */
struct FESQLTableDifference
{
	FString Name;
	/** INDEX_NONE where the table does not exist. */
	int64 RowsA = INDEX_NONE, RowsB = INDEX_NONE;
	int64 Added = 0, Removed = 0, Changed = 0;
	/** The columns that both have, as A orders them, and the primary key. Without a common key whole rows are matched and Keys is empty. */
	TArray<FString> Columns, Keys;
	TArray<FString> OnlyA, OnlyB;
	/** The requested part of the differences, in key order. */
	TArray<FESQLRowDifference> Rows;

	int64 Total() const { return Added + Removed + Changed; }
	bool IsSame() const { return RowsA >= 0 && RowsB >= 0 && !Total() && OnlyA.IsEmpty() && OnlyB.IsEmpty(); }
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
	/** The project's tables by name. The plugin's own bookkeeping is left out. */
	FESQLResult Tables(TArray<FESQLInspectedTable>& Out) const;
	/** Compares one table row by row. A table is found by its name, in the world or in the catalog of either side. */
	static FESQLResult Compare(const FESQLInspection& A, const FESQLInspection& B, const FString& Table,
		int64 Offset, int32 Limit, FESQLTableDifference& Out);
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
	/** A bounded read for the inspector. It leaves the costs of the game's own queries alone. */
	static int64 Read(FESQLSession& Session, FESQLStatement Statement, FESQLSession::FCallback Callback);
	/** Explicit opt-in for one proposed catalog. Caller receives a refusal when a reopen is needed. */
	static int64 SwapCatalog(FESQLSession& Session, FString Path, FESQLSession::FCallback Callback);

private:
	friend class UESQLSubsystem;
	static void Register(FESQLSession& Session, const FESQLProfile& Profile, int32 Instance);
};

#endif
