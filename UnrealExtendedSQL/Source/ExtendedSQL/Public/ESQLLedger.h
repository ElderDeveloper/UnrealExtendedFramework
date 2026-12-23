// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

/** Authenticate the player before assigning a request number. Numbers start at one in each epoch. */
struct FESQLRequestId
{
	FString World;
	int64 Epoch = 0;
	FString Player;
	int64 Number = 0;
};

/** An ID stays unique within Origin, including after a restore. */
struct FESQLTransfer
{
	FString Origin;
	FString Destination;
	FString Id;
	FString Account;
	int64 Amount = 0;
};

enum class EESQLTransferPhase : uint8 { Debited, Credited, Settled };

/** Game-thread API for the managed world's writer. Keep one instance per session. */
class EXTENDEDSQL_API FESQLLedger final
{
public:
	using FCallback = FESQLSession::FCallback;
	using FSession = TSharedRef<FESQLSession>;
	/** Return a checked balance adjustment for Account and the signed amount. */
	using FAdjust = TFunction<FESQLCommand(const FString&, int64)>;
	using FObserver = TFunction<void(EESQLTransferPhase)>;

	explicit FESQLLedger(FSession InSession);
	static FString Schema();

	/** Exact retries share the ticket and terminal reply. Use a stable SQL template per command version. */
	int64 Submit(FESQLRequestId Request, FString Name, int32 Version, FESQLCommand Body, FCallback Reply);
	/** Retain the most recent Keep replies, or none if zero. Never decreases the floor. */
	void Prune(const FESQLRequestId& Scope, int32 Keep, FCallback Reply);

	/** Register every reader before trimming. Table requires id INTEGER PRIMARY KEY AUTOINCREMENT. */
	void RegisterReader(FString Table, FString Reader, bool bStartNow, FCallback Reply);
	void ReadNext(FString Table, FString Reader, FCallback Reply);
	void ReadPage(FString Table, FString Reader, int32 Limit, FCallback Reply);
	/** Advance exactly Count rows through LastId. A non-empty effect shares the cursor savepoint. */
	void ConfirmPage(FString Table, FString Reader, int64 LastId, int32 Count, FESQLCommand Effect, FCallback Reply);
	void Consume(FString Table, FString Reader, int64 EventId, FESQLCommand Effect, FCallback Reply);
	/** Remove the prefix every reader has handled, in as many commits as the command budget needs. Changes counts all of them. */
	void Trim(FString Table, FCallback Reply);

	/** Both endpoints must be durable. A failed continuation leaves a recoverable debit. */
	void Transfer(FSession Destination, FESQLTransfer Move, FAdjust Adjust, FCallback Reply, FObserver Observer = {});
	/** Call when the pair opens. Drains only open debits naming this destination. A refused credit stays open, the rest is still paid
	 * and the reply carries the first refusal. */
	void RecoverTransfers(FSession Destination, FString DestinationId, FAdjust Adjust, FCallback Reply);

private:
	struct FPending;
	FSession Session;
	TSharedRef<FPending> Pending;
};
