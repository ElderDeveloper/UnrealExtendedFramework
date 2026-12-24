// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLReactive.h"

TSharedPtr<FESQLReactiveQuery> FESQLReactiveQuery::Subscribe(const TSharedRef<FESQLSession>& Session,
	FString Query, TMap<FString, FESQLValue> Inputs, const TArray<FString>& Dependencies,
	FESQLSession::FCallback Callback, bool bAutomaticDependencies)
{
	check(IsInGameThread());
	if (!Callback) return nullptr;
	if (!Session->IsOpen())
	{
		Callback(FESQLResult::Error(EESQLStatus::Closed, TEXT("SQL session is closed.")));
		return nullptr;
	}

	TSharedPtr<FESQLReactiveQuery> Binding(new FESQLReactiveQuery);
	Binding->Owner = Session;
	Binding->Name = MoveTemp(Query);
	Binding->Parameters = MoveTemp(Inputs);
	Binding->Listener = MakeShared<FESQLSession::FCallback>(MoveTemp(Callback));
	Binding->ClosedHandle = Session->OnClosed().AddSP(Binding.ToSharedRef(), &FESQLReactiveQuery::Closed);

	// Install the watches first so even a write queued before the first read is covered.
	const auto Changed = [Weak = Binding.ToWeakPtr()](int64 Revision, TConstArrayView<FESQLDelta>)
	{
		if (const auto Live = Weak.Pin())
		{
			Live->RequiredRevision = Revision;
			if (!Live->Ticket && !Live->RetryHandle.IsValid()) Live->Request();
		}
	};
	TArray<FString> Tables = Dependencies;
	FESQLDependencies Discovered;
	if (bAutomaticDependencies && Session->GetQueryDependencies(Binding->Name, Discovered))
	{
		if (Discovered.bAnyCommit)
		{
			// An untracked table has no row events. Recheck after any committed revision instead.
			Binding->RevisionHandle = Session->OnUpdated().AddLambda([Weak = Binding.ToWeakPtr()]()
			{
				const auto Live = Weak.Pin();
				const auto Active = Live ? Live->Owner.Pin() : nullptr;
				if (!Active || !Live->IsActive() || Live->Ticket || Live->RetryHandle.IsValid()) return;
				if (Live->SubmittedAt != Active->GetRevision()) Live->Request();
			});
		}
		else Tables.Append(Discovered.Tracked);
	}
	if (Tables.IsEmpty() && !Binding->RevisionHandle.IsValid()) Binding->Watches.Add(Session->WatchAll(Changed));
	TSet<FString> Seen;
	for (const FString& Table : Tables)
	{
		if (Seen.Contains(Table)) continue;
		Seen.Add(Table);
		Binding->Watches.Add(Session->WatchTable(Table, Changed));
		if (!Binding->Watches.Last()) break;
	}
	if (Binding->Watches.Contains(0))
	{
		Binding->Receive(FESQLResult::Error(EESQLStatus::InvalidArgument,
			TEXT("Cannot subscribe. Check tracked dependency names and the session watcher limit.")));
		return nullptr;
	}
	Binding->Request();
	return Binding->IsActive() ? Binding : nullptr;
}

FESQLReactiveQuery::~FESQLReactiveQuery()
{
	Cancel();
}

void FESQLReactiveQuery::Cancel()
{
	check(IsInGameThread());
	if (!Listener) return;
	if (const auto Session = Owner.Pin())
	{
		if (Ticket) Session->Cancel(Ticket);
		for (const int64 Handle : Watches) Session->Unwatch(Handle);
		Session->OnClosed().Remove(ClosedHandle);
		if (RetryHandle.IsValid()) Session->OnUpdated().Remove(RetryHandle);
		if (RevisionHandle.IsValid()) Session->OnUpdated().Remove(RevisionHandle);
	}
	Owner.Reset();
	Listener.Reset();
}

void FESQLReactiveQuery::Closed()
{
	Receive(FESQLResult::Error(EESQLStatus::Closed, TEXT("SQL session closed.")));
}

void FESQLReactiveQuery::Request()
{
	const auto Session = Owner.Pin();
	if (!Session || !Session->IsOpen()) return;
	if (RetryHandle.IsValid())
	{
		Session->OnUpdated().Remove(RetryHandle);
		RetryHandle.Reset();
	}
	SubmittedAt = Session->GetRevision();
	Ticket = Session->ReadNamed(Name, Parameters, [Weak = AsWeak()](FESQLResult Answer)
	{
		if (const auto Live = Weak.Pin()) Live->Receive(MoveTemp(Answer));
	});
}

void FESQLReactiveQuery::Receive(FESQLResult Answer)
{
	// A handler can cancel or drop its own subscription while executing.
	const auto Reply = Listener;
	if (!Reply) return;
	const bool bImmediate = Ticket == 0;
	Ticket = 0;
	const auto Session = Owner.Pin();
	if (Session && Session->IsOpen())
	{
		if (bImmediate && Answer.Status == EESQLStatus::Busy)
		{
			// A full queue, suspend or replica barrier must not lose an invalidation.
			RetryHandle = Session->OnUpdated().AddSP(AsShared(), &FESQLReactiveQuery::Request);
			return;
		}
		// Publication merges changes across multiple commits. A read between two
		// commits that cancel each other can be stale even without a watch firing.
		const bool bSuperseded = Answer.IsSuccess() && (Answer.Revision < RequiredRevision ||
			((RevisionHandle.IsValid() || Answer.Revision > SubmittedAt) && Answer.Revision < Session->GetRevision()));
		bSkipped = bSuperseded && !bSkipped;
		if (bSuperseded)
		{
			// A game that writes in every frame supersedes every refresh. Skip one
			// result, never two in a row, or the listener would wait for a pause.
			// A refused refresh has already ended this subscription with its error.
			Request();
			if (bSkipped || !Listener) return;
		}
		else if (Answer.IsSuccess() && RevisionHandle.IsValid()) SubmittedAt = Answer.Revision;
	}
	else if (Answer.IsSuccess()) return; // OnClosed follows the final drain.
	if (!Answer.IsSuccess()) Cancel();
	(*Reply)(MoveTemp(Answer));
}
