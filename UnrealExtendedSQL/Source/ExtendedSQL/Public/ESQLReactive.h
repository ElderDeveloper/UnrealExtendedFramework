// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

/**
 * Game-thread subscription to a named read. Keep the returned handle while interested.
 * Empty Dependencies watches all tracked tables. Explicit dependencies use unqualified
 * table names and must include every table whose changes can affect the query.
 */
class EXTENDEDSQL_API FESQLReactiveQuery final : public TSharedFromThis<FESQLReactiveQuery>
{
public:
	/** Replies with the initial result, subsequent results and any terminal error.
	 * Setup failures can reply inline and return null. Cancel and destruction are silent. */
	static TSharedPtr<FESQLReactiveQuery> Subscribe(const TSharedRef<FESQLSession>& Session,
		FString Query, TMap<FString, FESQLValue> Inputs, const TArray<FString>& Dependencies,
		FESQLSession::FCallback Callback, bool bAutomaticDependencies = false);

	~FESQLReactiveQuery();
	FESQLReactiveQuery(const FESQLReactiveQuery&) = delete;
	FESQLReactiveQuery& operator=(const FESQLReactiveQuery&) = delete;
	void Cancel();
	bool IsActive() const { return Listener.IsValid(); }

private:
	FESQLReactiveQuery() = default;
	void Request();
	void Receive(FESQLResult Answer);
	void Closed();

	TWeakPtr<FESQLSession> Owner;
	FString Name;
	TMap<FString, FESQLValue> Parameters;
	TSharedPtr<FESQLSession::FCallback> Listener;
	TArray<int64> Watches;
	FDelegateHandle ClosedHandle;
	FDelegateHandle RetryHandle;
	FDelegateHandle RevisionHandle;
	int64 Ticket = 0;
	int64 SubmittedAt = 0;
	int64 RequiredRevision = 0;
	bool bSkipped = false;
};
