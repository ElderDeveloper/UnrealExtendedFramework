// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

namespace ESG::Storage
{
	/** The layout of the stored rows. Every module header carries the number. A build reads the older ones and refuses a
	 * later one, so an earlier version of a game cannot misread a save that this one has written. The rows of 3 and 4 look
	 * alike. A build that writes 3 would pass over what definitions say since then, such as ranks that cost items. */
	constexpr int32 OldestLayout = 2, NewestLayout = 4;

	/** One revision of a scope. Nothing changes it after publication, also while several plans and
	 * the SQL worker read it at once. A later revision shares every row that it did not replace. */
	struct FScope
	{
		int64 Revision = 0, Clock = 0;
		TSharedRef<const FJsonObject> Root = MakeShared<FJsonObject>();
		/** What a complete read of this scope returns. Both count against the limits of the session. */
		int32 Rows = 1;
		int64 Bytes = 31;
		/** The lowest layout among the stored headers. The next plan that changes something raises them all. */
		int32 Layout = NewestLayout;
	};
	using FScopePtr = TSharedPtr<const FScope>;
	/** A scope to fill in. Its rows are thousands of small pieces of memory. When the game thread is the last one that lets
	 * go of them, a worker frees them, so a commit does not pay for the rows of the revision before. */
	TSharedRef<FScope> NewScope();
	/** The worker for that. It exists as long as the module, and the end waits for it. */
	void StartCleaner();
	void StopCleaner();

	FString RecordSchema();
	FString AttributeSchema();
	/** The stored answer of a request, or else the revision and the clock. bRows adds every record. */
	FString SnapshotSql(bool bReceipt, bool bRows = true);
	/** Check and attach the rows of a complete read. Null for damaged or incompatible rows. Problem then names the
	 * first of them, such as items/stacks/sword. Safe on any thread. */
	FScopePtr DecodeScope(const FESQLResult& Read, FString* Problem = nullptr);
	/** Bind the rows that a finished plan changed, also the removed ones. Next becomes the scope after
	 * the commit. A preview builds the same statements and leaves Next empty. Returns a refusal, or nothing. */
	FString Difference(const FScope& Before, const FString& Scope, const TSharedRef<FJsonObject>& Root, int64 Clock,
		const FESQLLimits& Limits, FESQLCommand& Batch, FScopePtr& Next);
	/** What a complete read of these rows returns, in the bytes that count against the limit of the session. */
	int64 Measure(const FJsonObject& Root);
	/** The scope after pool frames that a worker settled in SQL. Null when their rows are not as expected. */
	FScopePtr ApplyFrames(const FScope& Tip, const TArray<TSharedPtr<const FESGResult>>& Frames);
	/** What memory holds of a scope at one moment, with every write that is in the queue by then. A read that is queued
	 * right after it finds the same revision in the file, and its worker can take in the waiting frames. */
	struct FRecall
	{
		FScopePtr Tip;
		TArray<TSharedPtr<const FESGResult>> Frames;
		/** The rows at this revision, or null. Safe on any thread. */
		FScopePtr At(int64 Revision) const;
	};
	FRecall Recall(FESQLSession& Session, const FString& Scope);
	/** Hand rows that a worker has made of a recall back to the memory. */
	void Adopt(FESQLSession& Session, const FString& Scope, const FRecall& From, const FScopePtr& Folded);
	/** The newest committed rows, from memory where possible. Replies once, with null and the status of a
	 * failed read, or with null and Damaged for rows that do not fit together. */
	void Fetch(TSharedRef<FESQLSession> Session, const FString& Scope, TFunction<void(FScopePtr, EESQLStatus)> Reply);
	/** The rows with every write that was submitted so far, also those still on their way to the file. Null when
	 * no plan holds them. */
	FScopePtr Latest(FESQLSession& Session, const FString& Scope);
	/** The rows of a scope in memory at one moment, to come back to after plans that were added to a command of the
	 * session have come to nothing. */
	struct FMark
	{
		FScopePtr Tip;
		uint32 Epoch = 0;
	};
	FMark Mark(FESQLSession& Session, const FString& Scope);
	/** Go back to the mark. bSent says that the command went to the database and failed there. Plans that were built on it
	 * then start again. Does nothing if the failure of an earlier write has set the rows right already. */
	void Restore(FESQLSession& Session, const FString& Scope, const FMark& To, bool bSent);
	/** Keep the rows of a scope in memory as long as the result lives. */
	TSharedPtr<void> Hold(TSharedRef<FESQLSession> Session, const FString& Scope);
	/** Settle one host plan at once and add its writes to a command that the session collects before it saves or
	 * closes. Only for state that has no later chance. False with the reason when nothing was added. */
	bool AppendPlan(TSharedRef<FESQLSession> Session, FESGRequest Request, FESQLCommand& Command, FString& Refusal);
#if WITH_DEV_AUTOMATION_TESTS
	/** Not zero while a recorded scenario plays: its scopes then create the same secret. */
	uint32& TestSeed();
#endif
	/** Select only the referenced counters when the complete condition permits it. A condition over any
	 * other provider reads the revision and the clock. Its caller then needs every row. */
	FESQLStatement WatchQuery(const FString& Scope, const FString& Issuer, const FJsonObject& Predicate, bool* bPartial = nullptr);
}

namespace ESG
{
	/** Mark every module, family and record as shared. Their owner gives up in-place changes. */
	void SealRoot(FJsonObject& Root);
}
