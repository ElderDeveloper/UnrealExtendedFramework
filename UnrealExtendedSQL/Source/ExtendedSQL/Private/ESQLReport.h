// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLStatement.h"

namespace ESQL
{
	class FConnection;

	/** Per-session game-thread totals. Never retain untrusted text or input values. */
	struct FDiagnostics
	{
		struct FFailure
		{
			FString Statement;
			FString Code;
			int32 SQLiteCode;
			int64 Revision;
		};
		int64 Reads = 0, Writes = 0, Copies = 0, Flushes = 0;
		int64 Steps = 0, Failures = 0, LimitHits = 0;
		TArray<FFailure> Recent;
		void Record(const FESQLResult& Result, const FString* RegisteredName, int64 Revision);
	};

	/** Frozen at submission, then owned by one writer job. */
	struct FReport
	{
		FDiagnostics Counters;
		int64 PublishedRevision = 0;
		int32 Pending = 0;
		bool bIncludeWorld = false;
		FString Directory;
		FESQLResult Save(const FConnection& Source, int64 Revision);
	};
}
