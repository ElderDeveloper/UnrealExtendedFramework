// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"

class FESQLSession;

namespace ESG::Interactions
{
	/** Counters for one authority's focus queue. Bytes are UTF-8 offer payloads before transport.
	 * PeakSteps are the SQL steps of one page. The rows of the scope stay in memory between pages. */
	struct FFocusStats
	{
		int32 Active = 0, PeakActive = 0, PeakPage = 0;
		int64 Queries = 0, Rows = 0, Bytes = 0, Denials = 0, Discarded = 0;
		int64 PeakSteps = 0, Failures = 0, Retries = 0;
	};

	/** Host game thread. Share one queue per session and scope. No claim or execution rights
	 * flow through this API. Only declared public offers reach the change callback. */
	class EXTENDEDSQLINTERACTIONS_API FFocusQueue
	{
	public:
		using FCapture = TFunction<bool(FJsonObject&)>; // Host evidence and dependencies for the current viewer.
		using FChanged = TFunction<void(const FJsonObject*)>; // Borrowed for this call. Null withdraws a prior grant.
		FFocusQueue(TSharedRef<FESQLSession> Session, const FString& Scope);
		~FFocusQueue();
		FFocusQueue(const FFocusQueue&) = delete;
		FFocusQueue& operator=(const FFocusQueue&) = delete;

		/** Returns zero if the connection, scope or IDs are invalid or the 256 focus limit was reached. */
		uint64 Watch(const FString& Issuer, const FString& Object, FCapture Capture, FChanged Changed);
		void Invalidate(uint64 Handle);
		void Drop(uint64 Handle);
		/** Call after the session update. Dispatches at most one page (1..32 viewers). */
		int32 Pump(int64 Now, int32 Budget = 8);
		/** A borrowed grant is unavailable during refresh, after expiry and on denial. */
		const FJsonObject* Offers(uint64 Handle, int64 Now) const;
		int64 RefreshAt() const;
		FFocusStats Stats() const;

	private:
		struct FState;
		TSharedRef<FState> State;
	};
}
