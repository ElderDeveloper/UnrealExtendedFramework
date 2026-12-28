// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionFocus.h"
#include "ESGInteractionProvider.h"
#include "ESGPlan.h"

namespace ESG::Interactions
{
	struct FFocusQueue::FState : TSharedFromThis<FState>
	{
		struct FEntry
		{
			uint64 Handle = 0;
			FString Issuer, Object, Last;
			FFocus Focus;
			/** Questions that failed one after the other. The prompt stays for the first two, then it is withdrawn. */
			int32 Failed = 0;
			FCapture Capture;
			FChanged Changed;
		};
		struct FWork
		{
			TSharedRef<FEntry> Entry;
			uint64 Ticket;
		};
		TWeakPtr<FESQLSession> Session;
		FString Scope;
		TArray<TSharedRef<FEntry>> Entries;
		const FString Session_ = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		int64 Subscription = 0, Now = 0, Required = 0, Page = 0;
		uint64 Serial = 0, Cursor = 0;
		int32 Limit = 32;
		bool bDelivering = false, bPending = false;
		FFocusStats Counters;

		FEntry* Find(uint64 Handle) const
		{
			const auto* Entry = Entries.FindByPredicate([Handle](const auto& V){ return V->Handle==Handle; });
			return Entry ? &Entry->Get() : nullptr;
		}
		void Detach()
		{
			for (const auto& Entry : Entries) Entry->Focus.Drop();
			Entries.Reset();
			Counters.Active = 0;
			if (auto Db = Session.Pin(); Db && Subscription) Db->Unwatch(Subscription);
			Subscription = 0;
			// A page on its way stays pending until its reply. Its tickets are invalid by then.
		}
		bool Subscribe()
		{
			auto Db = Session.Pin();
			if (!Db || !Db->IsOpen() || !Id(Scope)) return false;
			if (Subscription) return true;
			const auto* Columns = Db->ChangeColumns(TEXT("rule_scope"));
			const int32 Column = Columns ? Columns->IndexOfByKey(TEXT("revision")) : INDEX_NONE;
			Subscription = Db->WatchRow(TEXT("rule_scope"), FESQLKey({FESQLValue::Text(Scope)}),
				[Weak = AsShared().ToWeakPtr(), Column](int64,TConstArrayView<FESQLDelta> Changes)
				{
					auto Group = Weak.Pin();
					if (!Group) return;
					// An answer from before this commit must not reach anybody.
					for (const auto& Change : Changes)
						if (Change.After.IsValidIndex(Column)) Group->Required = FMath::Max(Group->Required,Change.After[Column].IntegerValue);
					for (const auto& Entry : Group->Entries) Entry->Focus.Invalidate();
				});
			return Subscription!=0;
		}

		void Publish(FEntry& Entry)
		{
			const FJsonObject* Grant = Entry.Focus.Offers(Now);
			const FString Output = Grant ? Json(*Grant) : TEXT("denied");
			if (Output==Entry.Last) return;
			Entry.Last = Output;
			if (Grant)
			{
				++Counters.Rows;
				Counters.Bytes += FTCHARToUTF8(*Output).Length();
			}
			else ++Counters.Denials;
			// The listener can drop focus, revoke another viewer or tear down the queue.
			TSharedPtr<FJsonObject> Copy;
			if (Grant) Copy = Clone(*Grant);
			Entry.Changed(Copy.Get());
		}
		void Receive(const TArray<FWork>& Work, const FESGResult& Result)
		{
			bPending = false;
			TGuardValue<bool> Delivering(bDelivering,true);
			Counters.PeakSteps = FMath::Max<int64>(Counters.PeakSteps,Result.Cost.ReadSteps);
			const auto Db = Session.Pin();
			const bool bSplit = Work.Num()>1 && !Result.bAccepted && (Result.Reason==TEXT("action_budget") || Result.Reason==TEXT("read_timeout"));
			const bool bWait = Result.Reason==TEXT("busy") || Result.Reason==TEXT("world_not_ready") || Result.Reason==TEXT("alarm_first");
			if (bSplit || bWait || (Result.bAccepted && Result.Revision<Required))
			{
				if (bSplit) Limit = Work.Num()/2;
				for (const auto& Job : Work) Job.Entry->Focus.Invalidate();
				++Counters.Retries;
				return;
			}
			const auto Output = Parse(Result.Output);
			const auto& Offers = Arr(*Output,TEXT("offers"));
			const bool bRead = Db && Db->IsOpen() && Result.bAccepted && Offers.Num()==Work.Num();
			if (!bRead) ++Counters.Failures;
			for (int32 I=0; I<Work.Num(); ++I)
			{
				auto& Entry = Work[I].Entry.Get();
				if (!Find(Entry.Handle)) { ++Counters.Discarded; continue; }
				if (!bRead)
				{
					if (!Entry.Focus.Postpone(Work[I].Ticket,Now+(int64(250)<<FMath::Min(Entry.Failed,6)))) { ++Counters.Discarded; continue; }
					if (++Entry.Failed==3) Publish(Entry);
					continue;
				}
				Entry.Failed = 0;
				const auto* Offer = Offers[I]->Type==EJson::Object ? Offers[I]->AsObject().Get() : nullptr;
				struct FNotify
				{
					FState& Group;
					FEntry& Subscriber;
					void NotifyDefinitionsChanged() const { Group.Publish(Subscriber); }
				} Notification{*this,Entry};
				if (!Entry.Focus.Complete(Work[I].Ticket,Offer,Now,Notification)) ++Counters.Discarded;
			}
		}
		int32 Pump(int64 Clock, int32 Budget)
		{
			auto Db = Session.Pin();
			if (Clock<Now || Clock>9007199254740991LL || !Db || !Db->IsOpen()) return 0;
			Now=Clock;
			if (Entries.IsEmpty() || bPending || bDelivering || Budget<1) return 0;
			// A capture belongs to the project. It may drop this or another watch or add one, so it never sees the list in use.
			const TArray<TSharedRef<FEntry>> All = Entries;
			TGuardValue<bool> Asking(bDelivering,true);
			int32 First = All.IndexOfByPredicate([this](const auto& Entry){ return Entry->Handle>Cursor; });
			if (First==INDEX_NONE) First=0;
			TArray<FWork> Work;
			TArray<TSharedPtr<FJsonValue>> Viewers;
			for (int32 I=0; I<All.Num() && Work.Num()<FMath::Min(Budget,Limit); ++I)
			{
				const auto& Entry = All[(First+I)%All.Num()];
				const uint64 Ticket = Entry->Focus.Request(Now);
				if (!Ticket) continue;
				Cursor=Entry->Handle;
				Work.Add({Entry,Ticket});
				// The evidence of this moment belongs to the question. A change of it invalidates the ticket.
				auto Args = MakeShared<FJsonObject>();
				const FCapture Capture = Entry->Capture;
				if (!Capture(*Args)) Args = MakeShared<FJsonObject>();
				else Args->SetStringField(TEXT("object"),Entry->Object);
				Args->SetStringField(TEXT("viewer"),Entry->Issuer);
				Viewers.Add(MakeShared<FJsonValueObject>(Args));
			}
			const int32 Count=Work.Num();
			if (!Count) return 0;
			++Counters.Queries;
			Counters.PeakPage = FMath::Max(Counters.PeakPage,Count);
			FJsonObject Plan;
			Plan.SetStringField(TEXT("do"),TEXT("interaction_focus"));
			Plan.SetArrayField(TEXT("viewers"),Viewers);
			// The rows of the scope are in memory already. A transient question leaves nothing behind.
			FESGRequest Request;
			Request.Scope=Scope;
			Request.Issuer=TEXT("focus");
			Request.Request=FString::Printf(TEXT("focus_%s_%lld"),*Session_,++Page);
			Request.Now=Now;
			Request.Input=Json(Plan);
			Request.bTransient=true;
			Request.bTrace=true;
			bPending=true;
			Submit(Db.ToSharedRef(),MoveTemp(Request),[Weak=AsShared().ToWeakPtr(), Work=MoveTemp(Work)](FESGResult Result)
			{
				if (auto Group=Weak.Pin()) Group->Receive(Work,Result);
			});
			return Count;
		}
	};

	FFocusQueue::FFocusQueue(TSharedRef<FESQLSession> Session, const FString& Scope) : State(MakeShared<FState>())
	{
		check(IsInGameThread());
		State->Session=Session;
		State->Scope=Scope;
	}
	FFocusQueue::~FFocusQueue() { State->Detach(); }
	uint64 FFocusQueue::Watch(const FString& Issuer, const FString& Object, FCapture Capture, FChanged Changed)
	{
		check(IsInGameThread());
		if (!Id(Issuer) || !Id(Object) || !Capture || !Changed || State->Entries.Num()>=256 || !State->Subscribe()) return 0;
		auto Entry = MakeShared<FState::FEntry>();
		Entry->Issuer=Issuer;
		Entry->Object=Object;
		Entry->Capture=MoveTemp(Capture);
		Entry->Changed=MoveTemp(Changed);
		Entry->Handle=++State->Serial;
		Entry->Focus.Watch(nullptr);
		State->Entries.Add(Entry);
		State->Counters.Active=State->Entries.Num();
		State->Counters.PeakActive=FMath::Max(State->Counters.Active,State->Counters.PeakActive);
		return Entry->Handle;
	}
	void FFocusQueue::Invalidate(uint64 Handle)
	{
		if (auto* Entry=State->Find(Handle)) Entry->Focus.Invalidate();
	}
	void FFocusQueue::Drop(uint64 Handle)
	{
		if (auto* Entry=State->Find(Handle))
		{
			Entry->Focus.Drop();
			State->Entries.RemoveAll([Handle](const auto& E){ return E->Handle==Handle; });
			State->Counters.Active=State->Entries.Num();
			if (State->Entries.IsEmpty()) State->Detach();
		}
	}
	int32 FFocusQueue::Pump(int64 Now, int32 Budget) { check(IsInGameThread()); return State->Pump(Now,Budget); }
	const FJsonObject* FFocusQueue::Offers(uint64 Handle,int64 Now) const
	{
		const auto* Entry=State->Find(Handle);
		const auto Db=State->Session.Pin();
		return Entry && Db && Db->IsOpen() ? Entry->Focus.Offers(FMath::Max(Now,State->Now)) : nullptr;
	}
	int64 FFocusQueue::RefreshAt() const
	{
		int64 Min=MAX_int64;
		for (const auto& Entry : State->Entries) Min=FMath::Min(Min,Entry->Focus.RefreshAt());
		return Min;
	}
	FFocusStats FFocusQueue::Stats() const { return State->Counters; }
}
