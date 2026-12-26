// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLExecution.h"

namespace ESQL
{
	struct FBoundGuard
	{
		TSharedPtr<const FContract> Read;
		EESQLRequirement Requirement;
		FESQLValue Expected;
	};

	struct FContractField
	{
		FString PinId;
		FString Name;
		FString Type;
		EESQLType Storage = EESQLType::Null;
		bool bNullable = false;
		int32 MaxBytes = MAX_int32;
		TOptional<FESQLValue> Default;

		bool Accepts(const FESQLValue& Value) const;
	};

	/** Validated once against a session's actual tables. No SQLite objects cross the loading barrier. */
	struct FContract
	{
		FString Id;
		int32 SchemaVersion = 0;
		FString SourceRevision;
		bool bWrite = false;
		bool bFrame = false;
		bool bBackground = false;
		int32 MaxSteps = 0;
		int32 MaxRows = 0;
		int32 MinRows = 0;
		TArray<FContractField> Parameters;
		TArray<FContractField> Columns;
		TArray<Execution::FLayout> Statements;
		TArray<int32> ExpectedRows;
		TArray<bool> AtLeast;
		TArray<FString> Refusals;
		TSharedPtr<const TSet<FString>> Calculations;

		FESQLResult Load(sqlite3* Db, const FESQLLimits& Limits, bool bAuthority,
			const FString& Sql, const FString& ContractJson);
		FESQLResult Bind(TMap<FString, FESQLValue>& Inputs, FESQLCommand& Out) const;
		FESQLResult ValidateRows(const FESQLResult& Result) const;
	};
}
