// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

namespace ESG::Storage
{
	// Branch numbers in SnapshotSql. Evidence is detached before decoding a scope.
	enum class EKind : uint8 { Receipt, Scope, Header, Fact, Event, Record, Evidence, Owner, Value, Source, Count };
	struct FKey
	{
		EKind Kind;
		FString Module, Family, Entity;
		bool operator==(const FKey& Other) const
		{
			return Kind == Other.Kind && Module.Equals(Other.Module) &&
				Family.Equals(Other.Family) && Entity.Equals(Other.Entity);
		}
		friend uint32 GetTypeHash(const FKey& Key)
		{
			return HashCombine(GetTypeHash(uint8(Key.Kind)), HashCombine(GetTypeHash(Key.Module),
				HashCombine(GetTypeHash(Key.Family),GetTypeHash(Key.Entity))));
		}
	};
	// In a field row the extra integer is an optional payment balance. In an
	// owner row it is the generation. No SQL null gets converted to numeric zero.
	struct FNumbers
	{
		int64 Extra = MIN_int64;
		double Amount = 0, Rounded = 0;
		TOptional<double> Share;
		bool operator==(const FNumbers&) const = default;
	};
	struct FValue
	{
		FString Body;
		int64 Number = 0;
		FNumbers Numbers;
	};
	struct FImage
	{
		TMap<FKey,FValue> Records;
		int64 Revision = 0, Clock = 0;
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();

		/** An owner-local settlement can omit unrelated rows. A detached expiry can omit
		 * unrelated field and source bodies after reviewing all owner headers. Both still pay
		 * for every retained row and byte. A failed selection discards the worker image. */
		bool DecodeRows(const FESQLResult& Read, const FJsonObject* Plan = nullptr,
			FAdvanceOwners PickOwners = nullptr, int64 Through = 0);
		int32 RetainedOwners = 0, RetainedRows = 0;
		int64 RetainedBytes = 0, OriginalSequence = 0;
		/** Compare a successful plan with the immutable SQL snapshot, including removed keys. */
		FString AppendChanges(const FString& Scope, const FJsonObject& Updated, const FESQLLimits& Limits, FESQLCommand& Batch);
	};
	FString RecordSchema();
	FString AttributeSchema();
	FString SnapshotSql(bool bReceipt);
	/** Select only the referenced counters when the complete condition permits it. */
	FESQLStatement WatchQuery(const FString& Scope, const FString& Issuer, const FJsonObject& Predicate);
}
