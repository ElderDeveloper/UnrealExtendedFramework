// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionFocus.h"
#include "ESGInteractionProvider.h"
#include "ESQLSession.h"

namespace ESG::Interactions
{
	struct FFocusQueue::FState : TSharedFromThis<FState>
	{
		struct FEntry
		{
			uint64 Handle = 0;
			FString Issuer, Object, Last;
			FFocus Focus;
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
		int64 Subscription = 0, Pending = 0, Now = 0, Required = 0;
		uint64 Serial = 0, Cursor = 0;
		int32 Limit = 32;
		bool bDelivering = false;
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
			if (auto Db = Session.Pin())
			{
				if (Subscription) Db->Unwatch(Subscription);
				if (Pending > 0) Db->Cancel(Pending);
			}
			Subscription = 0;
			// Keep a cancelled page pending until its callback. Its tickets are invalidated.
		}
		bool Subscribe()
		{
			auto Db = Session.Pin();
			if (!Db || !Db->IsOpen() || !Id(Scope)) return false;
			if (Subscription) return true;
			Subscription = Db->WatchRow(TEXT("rule_scope"), FESQLKey({FESQLValue::Text(Scope)}),
				[Weak = AsShared().ToWeakPtr()](int64 Revision,TConstArrayView<FESQLDelta>)
				{
					if (auto Group = Weak.Pin())
					{
						Group->Required = Revision;
						for (const auto& Entry : Group->Entries) Entry->Focus.Invalidate();
					}
				});
			return Subscription!=0;
		}

		// Read only focused instances, their ancestors and the capacity definitions used in
		// offer tokens. No attempts, private outcomes, event history or unrelated feature rows.
		static FESQLStatement Query(const FString& ScopeId, const TArray<FString>& Objects)
		{
			FESQLStatement Q;
			Q.Sql = TEXT("WITH RECURSIVE chain(entity,body,depth) AS (")
				TEXT("SELECT entity,body,0 FROM rule_record WHERE scope=:scope AND module='interactions' AND family='instances' ")
				TEXT("AND entity IN (SELECT value FROM json_each(:objects)) UNION ALL ")
				TEXT("SELECT r.entity,r.body,c.depth+1 FROM chain c JOIN rule_record r ON r.scope=:scope AND r.module='interactions' ")
				TEXT("AND r.family='instances' AND r.entity=json_extract(c.body,'$.v.support') WHERE c.depth<16) ")
				TEXT("SELECT 'version' AS family,'' AS entity,version AS body FROM rule_state WHERE scope=:scope AND module='interactions' ")
				TEXT("UNION ALL SELECT 'instances',entity,body FROM chain UNION ALL ")
				TEXT("SELECT family,entity,body FROM rule_record WHERE scope=:scope AND module='interactions' AND family='bank' AND entity='buckets'");
			Q.Parameters.Add(TEXT("scope"),FESQLValue::Text(ScopeId));
			Q.Parameters.Add(TEXT("objects"),FESQLValue::Text(TEXT("[\"")+FString::Join(Objects,TEXT("\",\""))+TEXT("\"]")));
			return Q;
		}
		bool DecodePage(const FESQLResult& Result, FJsonObject& State)
		{
			bool bSupported = false;
			Counters.SourceRows += Result.Rows.Num();
			for (const auto& Row : Result.Rows)
			{
				if (Row.Num()!=3) return false;
				const auto& Family = Row[0].TextValue;
				if (Family==TEXT("version"))
				{
					bSupported = Row[2].IntegerValue==2;
					continue;
				}
				const auto& Key = Row[1].TextValue;
				const auto& Text = Row[2].TextValue;
				Counters.SourceBytes += FTCHARToUTF8(*Text).Length();
				auto& Records = Ensure(State,Family);
				if (Records.HasField(Key)) continue; // Shared supports.
				TSharedPtr<FJsonObject> Record;
				if (!Decode(Text,Record) || !Obj(*Record,TEXT("v"))) return false;
				Records.SetField(Key,Record->TryGetField(TEXT("v")));
			}
			return Result.Rows.IsEmpty() || (bSupported && Obj(State,TEXT("bank")));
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
		void Receive(const TArray<FWork>& Work, const FESQLResult& Result)
		{
			Pending = 0;
			TGuardValue<bool> Delivering(bDelivering,true);
			Counters.PeakSteps = FMath::Max<int64>(Counters.PeakSteps,Result.Steps);
			auto Db = Session.Pin();
			const bool bSplit = Work.Num()>1 && (Result.Status==EESQLStatus::TooLarge ||
				Result.Status==EESQLStatus::TimedOut || Result.Status==EESQLStatus::TooManyRows);
			if (bSplit || Result.Status==EESQLStatus::Busy || (Result.IsSuccess() && Result.Revision<Required))
			{
				if (bSplit) Limit = Work.Num()/2;
				for (const auto& Job : Work) Job.Entry->Focus.Invalidate();
				++Counters.Retries;
				return;
			}
			auto Records = MakeShared<FJsonObject>();
			const bool bRead = Db && Db->IsOpen() && Result.IsSuccess() && DecodePage(Result,*Records);
			if (!bRead) ++Counters.Failures;
			for (const auto& Job : Work)
			{
				auto& Entry = Job.Entry.Get();
				if (!Find(Entry.Handle)) { ++Counters.Discarded; continue; }
				FESGContext C;
				C.Scope=Scope;
				C.Issuer=Entry.Issuer;
				C.Now=Now;
				C.bResolvedIntent=true;
				C.Root->SetObjectField(TEXT("interactions"),Records);
				FJsonObject Args;
				bool bAllow = bRead && Entry.Capture(Args);
				Args.SetStringField(TEXT("object"),Entry.Object);
				bAllow = bAllow && C.Run(TEXT("interaction_offers"),Args);
				struct FNotify
				{
					FState& Group;
					FEntry& Subscriber;
					void NotifyDefinitionsChanged() const { Group.Publish(Subscriber); }
				} Notification{*this,Entry};
				if (!Entry.Focus.Complete(Job.Ticket,bAllow ? &C.Output.Get() : nullptr,Now,Notification)) ++Counters.Discarded;
			}
		}
		int32 Pump(int64 Clock, int32 Budget)
		{
			auto Db = Session.Pin();
			if (Clock<Now || Clock>9007199254740991LL || !Db || !Db->IsOpen()) return 0;
			Now=Clock;
			if (Entries.IsEmpty() || Pending || bDelivering || Budget<1) return 0;
			int32 First = Entries.IndexOfByPredicate([this](const auto& Entry){ return Entry->Handle>Cursor; });
			if (First==INDEX_NONE) First=0;
			TArray<FWork> Work;
			TArray<FString> Objects;
			for (int32 I=0; I<Entries.Num() && Work.Num()<FMath::Min(Budget,Limit); ++I)
			{
				const auto& Entry = Entries[(First+I)%Entries.Num()];
				const uint64 Ticket = Entry->Focus.Request(Now);
				if (!Ticket) continue;
				Cursor=Entry->Handle;
				Work.Add({Entry,Ticket});
				Objects.AddUnique(Entry->Object);
			}
			const int32 Count=Work.Num();
			if (!Count) return 0;
			++Counters.Queries;
			Counters.PeakPage = FMath::Max(Counters.PeakPage,Count);
			const auto Keep = AsShared();
			Pending=Db->Read(Query(Scope,Objects),[Weak=Keep.ToWeakPtr(), Work=MoveTemp(Work)](FESQLResult Result)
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
