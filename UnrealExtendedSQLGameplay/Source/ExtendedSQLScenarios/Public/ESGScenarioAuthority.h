// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

namespace ESG
{
	/** Game thread. A fresh, private ID for every open SQL session, including
	 * two restores of one generation. Use only in host-built commands. */
	EXTENDEDSQLSCENARIOS_API FString ScenarioAuthority(TSharedRef<FESQLSession> Session);

	/** Process each new committed dispatch once, before discarding its reply.
	 * Preview, old-authority and replayed results have no send permission. */
	EXTENDEDSQLSCENARIOS_API void ScenarioDispatches(TSharedRef<FESQLSession> Session, const FESGResult& Result,
		TFunctionRef<void(const FJsonObject&)> Send);

	/** Append a prepared abandonment to an SQL-only slot. SaveSlot executes
	 * the revision and record checks on the private copy. Never use with Write. */
	EXTENDEDSQLSCENARIOS_API bool ScenarioSaveCopy(FESQLSlot& Slot, const FESGResult& Prepared);

	/** Compare personal views obtained with scenario_read before and immediately
	 * prior to delivery. Pass an empty current view if authorization failed. */
	EXTENDEDSQLSCENARIOS_API bool ScenarioViewCurrent(const FJsonObject& Captured, const FJsonObject& Current);

	/** Host game thread. A scoped grant for a single recipient's scenario_read
	 * projection. Each chunk and the final acknowledgement require a live grant.
	 * The policy rechecks the project's authenticated connection, including swaps. */
	class EXTENDEDSQLSCENARIOS_API FScenarioViewTransfer
	{
	public:
		FScenarioViewTransfer(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Run,
			const FString& Issuer, TFunction<bool()> Policy);
		~FScenarioViewTransfer();
		FScenarioViewTransfer(const FScenarioViewTransfer&) = delete;
		FScenarioViewTransfer& operator=(const FScenarioViewTransfer&) = delete;

		/** Starts one fresh read. Returns false for invalid input or an untracked scope.
		 * A started read returns an invalid ID on failure. Destroying the transfer drops callbacks. */
		bool Refresh(TFunction<void(FGuid)> Ready);
		/** Sequential UTF-8 payload. Send a replacement when revoked and discard the old partial buffer. */
		bool Next(FGuid Id, const FString& Issuer, int32 Offset, int32 MaxBytes, TArray<uint8>& Out, bool& bLast);
		/** Consume one application acknowledgement before sending a dependent reply. */
		bool Confirm(FGuid Id, const FString& Issuer);
		void Revoke();
	private:
		struct FState;
		TSharedRef<FState> State;
	};

	/** One receiving controller. Begin on a trusted ordered offer, never on a
	 * chunk. Apply only after the host accepts the final acknowledgement. */
	class EXTENDEDSQLSCENARIOS_API FScenarioViewReceiver
	{
	public:
		bool Begin(FGuid Grant, int64 Serial, const FString& Run, const FString& Player);
		bool Append(FGuid Grant, int32 Offset, TConstArrayView<uint8> Part, bool bLast);
		bool Apply(FGuid Grant);
		void Revoke(FGuid Grant);
		const FJsonObject* Current() const { return Published.Get(); }
	private:
		FGuid Active;
		int64 LatestSerial = 0;
		FString ExpectedRun, ExpectedPlayer;
		TArray<uint8> Bytes;
		TSharedPtr<FJsonObject> Pending, Published;
	};
}
