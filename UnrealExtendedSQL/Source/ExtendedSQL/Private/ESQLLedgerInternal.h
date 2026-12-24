// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLLedger.h"

struct sqlite3;

namespace ESQL
{
	struct FLedgerOp
	{
		enum class EKind { Submit, Prune, Register, Consume, Debit, Credit, Settle, Decision };
		explicit FLedgerOp(EKind InKind) : Kind(InKind) {}
		EKind Kind;
		FESQLRequestId Request;
		FString Name, Digest;
		FString Occurrence;
		int32 Seed = 0;
		int32 Version = 0;
		int32 Keep = 0;
		FString Table, Reader;
		int64 Event = 0;
		int32 PageCount = 1;
		bool bCursorOnly = false;
		bool bStartNow = false;
		TSharedPtr<const FContract> Returning;
		FESQLTransfer Move;
	};

	namespace Ledger
	{
		FESQLResult Run(sqlite3* Db, const FLedgerOp& Op, bool bDurable, TFunctionRef<FESQLResult()> Apply);
	}
}
