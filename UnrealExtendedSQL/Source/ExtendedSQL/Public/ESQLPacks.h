// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorld.h"

struct EXTENDEDSQL_API FESQLPackNeed
{
	FString Id;
	int32 Min = 1;
	int32 Max = MAX_int32;
};

enum class EESQLPackEdit : uint8 { Add, Set, Remove };

/** Data only. Fields omit the primary key and use the same storage values as ordinary commands. */
struct EXTENDEDSQL_API FESQLPackChange
{
	FString Table;
	TArray<FESQLValue> Key;
	EESQLPackEdit Edit = EESQLPackEdit::Set;
	TMap<FString, FESQLValue> Fields;
};

struct EXTENDEDSQL_API FESQLPack
{
	FString Id;
	int32 Version = 1;
	int32 Format = 1;
	int32 Order = 0;
	TArray<FESQLPackNeed> Needs;
	TArray<FESQLPackChange> Changes;
	/** The complete history of this pack's own retired IDs, including earlier versions. */
	TArray<FESQLRename> Renames;
};

struct EXTENDEDSQL_API FESQLAppliedPack
{
	FString Id;
	int32 Version = 0;
	FString Digest;
};

struct EXTENDEDSQL_API FESQLPackConflict
{
	FString Table, Column;
	TArray<FESQLValue> Key;
	FString EarlierPack, LaterPack;
	FESQLValue EarlierValue, LaterValue;
};

struct EXTENDEDSQL_API FESQLPackReport
{
	TArray<FESQLAppliedPack> Applied;
	TMap<FString, FString> Excluded;
	TArray<FESQLPackConflict> Conflicts;
	TArray<FString> Skipped;
	/** Bind this to the co-op pack handshake alongside the base catalog identity. */
	FString Fingerprint;
};

class EXTENDEDSQL_API FESQLPacks
{
public:
	/**
	 * Loading barrier. Build a private standalone catalog for subsequent opens.
	 * Invalid packs and their dependents are excluded. Inspect the report before accepting the result.
	 * Source and destination must be distinct, immutable paths. Never edit an open catalog in place.
	 */
	static FESQLResult Compose(const FESQLWorldPlan& Base, TConstArrayView<FESQLPack> Packs,
		const FString& Destination, FESQLPackReport& Out);
};
