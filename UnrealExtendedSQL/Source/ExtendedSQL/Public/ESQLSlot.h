// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorld.h"

namespace ESQL { class FConnection; }

/** Optional opaque bytes captured by a slot provider at a specific SQL revision. */
struct EXTENDEDSQL_API FESQLActorSnapshot
{
	FString WorldId;
	int64 Revision = -1;
	TArray<uint8> Bytes;
};

struct EXTENDEDSQL_API FESQLGeneration
{
	/** Immutable. Use as a snapshot source, never as the writable world path. */
	FString Path;
	int64 Number = 0;
	FESQLUpgradeReport Meta;
	TOptional<FESQLActorSnapshot> Actors;
};

/** Each slot owns a private absolute directory under writable user storage. */
struct EXTENDEDSQL_API FESQLSlot
{
	FString Directory;
	/** Optional project writes applied only to the private standalone copy before verification. SQL-only slots. */
	FESQLCommand Transform = {};
	/** Retain this many verified generations after publishing. Zero disables automatic pruning. */
	int32 Retain = 0;
	/** Refuse a slot whose latest save requires a paired actor snapshot. */
	bool bSQLOnly = false;

	/** Read the highest verified generation, retaining damaged files for diagnosis. */
	FESQLResult Latest(FESQLGeneration& Out) const;
	/** Create, upgrade or explicitly restore from immutable generations. A restore starts a new epoch. */
	FESQLResult Prepare(const FESQLWorldPlan& Plan, FESQLGeneration& Out, bool bRestore = false) const;
	/** Keep at least two verified generations. Corrupt generations do not count toward retention. */
	FESQLResult Prune(int32 Keep = 3) const;
	/** Record deletion intent before removal. An interrupted deletion resumes at the next slot access. */
	FESQLResult Delete() const;

private:
	friend class FESQLSession;
	FESQLResult Publish(const ESQL::FConnection& Connection, const FString& WorldId, int64 Revision,
		const TOptional<FESQLActorSnapshot>& Actors, FESQLGeneration& Out, const TAtomic<bool>& Cancelled,
		const FESQLLimits& Limits) const;
};

#if ESQL_PROBE
/** Isolated test host only. Select a one-based mutation boundary. Zero traces without failing. */
struct EXTENDEDSQL_API FESQLStorageProbe
{
	static void Arm(int32 Index, bool bHardExit);
	static TArray<FString> Disarm();
	static bool Point(const TCHAR* Operation);
};
#endif
