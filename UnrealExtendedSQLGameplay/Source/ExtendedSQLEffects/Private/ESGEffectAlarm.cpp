// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAlarm.h"

namespace
{
	FString AdvanceInput(int32 Count, bool Restore=false)
	{
		if (Restore) return FString::Printf(TEXT(R"({"do":"effect_advance","limit":%d,"restore":true})"),Count);
		return FString::Printf(TEXT(R"({"do":"effect_advance","limit":%d})"), Count);
	}

	bool AtCapacity(const FString& Reason)
	{
		return Reason == TEXT("action_budget") || Reason == TEXT("invalid_event") ||
			Reason == TEXT("plan_too_large") || Reason == TEXT("scope_too_large");
	}

	struct FPendingEffectRequest : TSharedFromThis<FPendingEffectRequest>
	{
		TWeakPtr<FESQLSession> Database;
		FESGRequest Input;
		TFunction<void(FESGResult)> Reply;
		int32 Pages = 0, PageSize = 8;
		bool bParked = false;

		void Wait(const FString& Reason)
		{
			// Internal wake receipts belong to the scheduler. Never give one
			// to the caller as the outcome of the original business action.
			FESGResult Result;
			Result.Reason = Reason;
			Reply(MoveTemp(Result));
		}

		void Try()
		{
			const auto Session = Database.Pin();
			if (!Session || !Session->IsOpen()) return Wait(TEXT("closed"));
			ESG::Submit(Session.ToSharedRef(),Input,[Self=AsShared()](FESGResult Result)
			{
				if (!Self->Input.bPreview && !Result.bTerminal && Result.Reason == TEXT("alarm_first"))
				{
					if (Self->bParked) return Self->Wait(TEXT("alarm_first"));
					return Self->Advance();
				}
				Self->Reply(MoveTemp(Result));
			});
		}

		void Advance()
		{
			const auto Session = Database.Pin();
			if (!Session || !Session->IsOpen()) return Wait(TEXT("closed"));
			if (++Pages > 64) return Wait(TEXT("alarm_first"));
			FESGRequest Wake;
			Wake.Scope = Input.Scope;
			Wake.Now = Input.Now;
			Wake.Issuer = TEXT("effect_alarm");
			Wake.Request = TEXT("alarm_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			Wake.Input = AdvanceInput(PageSize);
			ESG::Submit(Session.ToSharedRef(),MoveTemp(Wake),[Self=AsShared()](FESGResult Result)
			{
				if (!Result.bAccepted)
				{
					if (Self->PageSize > 1 && AtCapacity(Result.Reason))
					{
						Self->PageSize /= 2;
						return Self->Advance();
					}
					if (Result.Reason == TEXT("stale_clock")) return Self->Try();
					return Self->Wait(Result.bTerminal ? FString(TEXT("alarm_first")) : Result.Reason);
				}
				const auto Status = ESG::Parse(Result.Output);
				if (ESG::Bool(*Status,TEXT("more"))) return Self->Advance();
				Self->bParked = ESG::Int(*Status,TEXT("parked")) > 0;
				Self->Try();
			});
		}
	};
}

void FESGEffectAlarm::SubmitAfterDue(TSharedRef<FESQLSession> Session, FESGRequest Request, TFunction<void(FESGResult)> Reply)
{
	check(IsInGameThread());
	auto Pending = MakeShared<FPendingEffectRequest>();
	Pending->Database = Session;
	Pending->Input = MoveTemp(Request);
	Pending->Reply = MoveTemp(Reply);
	Pending->Try();
}

TSharedPtr<FESGEffectAlarm> FESGEffectAlarm::Start(TSharedRef<FESQLSession> Session, const FString& Scope,
	const FString& Issuer, TFunction<void(const FESGResult&)> Notify)
{
	check(IsInGameThread());
	if (!Session->IsOpen() || !ESG::Id(Scope) || !ESG::Id(Issuer) ||
		!Session->ChangeColumns(TEXT("rule_scope")) || !Session->SetWorldTimeUs(Session->GetWorldTimeUs())) return {};
	auto Alarm = MakeShared<FESGEffectAlarm>();
	Alarm->bClockReady = Session->IsManagedAuthority();
	Alarm->Database = Session;
	Alarm->Request.Scope = Scope;
	Alarm->Request.Issuer = Issuer;
	Alarm->Callback = MoveTemp(Notify);
	Alarm->Watch = Session->WatchRow(TEXT("rule_scope"), FESQLKey({FESQLValue::Text(Scope)}),
		[Weak = Alarm->AsWeak()](int64, TConstArrayView<FESQLDelta>)
		{
			if (auto Self = Weak.Pin()) Self->bDirty = true;
		});
	if (!Alarm->Watch) return {};
	Alarm->Pulse = Session->OnUpdated().AddSP(Alarm, &FESGEffectAlarm::Update);
	Alarm->Update();
	return Alarm;
}

FESGEffectAlarm::~FESGEffectAlarm() { Stop(); }

void FESGEffectAlarm::Stop()
{
	check(IsInGameThread());
	if (auto Session = Database.Pin(); Session && Session->IsOpen())
	{
		if (Watch) Session->Unwatch(Watch);
		if (Pulse.IsValid()) Session->OnUpdated().Remove(Pulse);
	}
	Watch = 0;
	Pulse.Reset();
	Database.Reset();
}

void FESGEffectAlarm::Update()
{
	const auto Session = Database.Pin();
	if (!Session || !Session->IsOpen() || bBusy || FPlatformTime::Seconds() < RetryAt) return;
	if (!bClockReady)
	{
		// A tracked-only table has notifications but no local copy. Restore
		// the scope's lower bound before sending the first deadline preview.
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT clock_ms FROM rule_scope WHERE scope=:scope");
		Query.Parameters.Add(TEXT("scope"),FESQLValue::Text(Request.Scope));
		bBusy = true;
		Session->Read(MoveTemp(Query),[Weak=AsWeak()](FESQLResult Answer)
		{
			const auto Self = Weak.Pin();
			if (!Self || !Self->Watch) return;
			Self->bBusy = false;
			const auto Db = Self->Database.Pin();
			if (!Db || !Db->IsOpen()) return;
			if (Answer.Status == EESQLStatus::Busy || Answer.Status == EESQLStatus::TimedOut)
			{
				Self->Attempts = FMath::Min(Self->Attempts + 1,6);
				Self->RetryAt = FPlatformTime::Seconds() + .05 * (1 << Self->Attempts);
				return;
			}
			const int64 Clock = Answer.Rows.IsEmpty() ? 0 : Answer.Rows[0][0].IntegerValue;
			if (!Answer.IsSuccess() || Clock < 0 || Clock > MAX_int64/1000 ||
				(Clock > Db->GetWorldTimeUs()/1000 && !Db->SetWorldTimeUs(Clock*1000)))
			{
				Self->Stop();
				return;
			}
			Self->Attempts = 0;
			Self->bClockReady = true;
			Self->Update();
		});
		return;
	}
	if (!Attempts)
	{
		const int64 Now = Session->GetWorldTimeUs()/1000;
		const bool Due = Deadline >= 0 && Deadline <= Now;
		if (!bDirty && !Due) return;
		bDirty = false;
		Request.bPreview = !Due;
		Request.Request = TEXT("alarm_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Request.Now = Now;
		if (Due) Request.Input = AdvanceInput(PageSize,bRestoring);
		else Request.Input = bRestoring ? TEXT(R"({"do":"effect_alarm","probe":true,"restore":true})") :
			TEXT(R"({"do":"effect_alarm","probe":true})");
	}
	bBusy = true;
	if (Request.bPreview && !Attempts && !bRestoring)
	{
		// A static world has a transactional earliest deadline. Read a single
		// indexed header after unrelated scope changes. Dynamic/legacy rows
		// need the normal preview to check the owner revisions and parking.
		FESQLStatement Head;
		Head.Sql = TEXT("SELECT json_extract(body,'$.wake_at'),json_extract(body,'$.retry_head') ")
			TEXT("FROM rule_state WHERE scope=:scope AND module='effects' AND version=2");
		Head.Parameters.Add(TEXT("scope"),FESQLValue::Text(Request.Scope));
		Session->Read(MoveTemp(Head),[Weak=AsWeak()](FESQLResult Answer)
		{
			const auto Self = Weak.Pin();
			if (!Self || !Self->Watch) return;
			if (Answer.IsSuccess() && Answer.Rows.Num()==1 && Answer.Rows[0][0].Type==EESQLType::Integer)
			{
				Self->bBusy = false;
				Self->Deadline = Answer.Rows[0][0].IntegerValue;
				const auto& Retry = Answer.Rows[0][1];
				if (Retry.Type==EESQLType::Integer && (Self->Deadline<0 || Retry.IntegerValue<Self->Deadline))
					Self->Deadline=Retry.IntegerValue;
				return;
			}
			const auto Db = Self->Database.Pin();
			if (!Db || !Db->IsOpen()) return;
			ESG::Submit(Db.ToSharedRef(), Self->Request, [Weak](FESGResult Result)
			{
				if (auto Alarm = Weak.Pin()) Alarm->Receive(MoveTemp(Result));
			});
		});
		return;
	}
	ESG::Submit(Session.ToSharedRef(), Request, [Weak=AsWeak()](FESGResult Result)
	{
		if (auto Self = Weak.Pin()) Self->Receive(MoveTemp(Result));
	});
}

void FESGEffectAlarm::Receive(FESGResult Result)
{
	bBusy = false;
	if (!Watch) return;
	if (!Result.bAccepted)
	{
		if (!Request.bPreview && PageSize > 1 && AtCapacity(Result.Reason))
		{
			PageSize /= 2;
			Attempts = 0;
			bDirty = true;
			return;
		}
		if (!Result.bTerminal && (Result.Reason == TEXT("busy") || Result.Reason == TEXT("outcome_unknown") ||
			Result.Reason == TEXT("read_timeout") || Result.Reason == TEXT("reader_behind")))
		{
			Attempts = FMath::Min(Attempts + 1, 6);
			RetryAt = FPlatformTime::Seconds() + .05 * (1 << Attempts);
			return;
		}
		if (Result.Reason == TEXT("stale_clock") && Database.IsValid() &&
			Database.Pin()->GetWorldTimeUs()/1000 > Request.Now)
		{
			Attempts = 0;
			bDirty = true;
			return;
		}
		Stop();
	}
	else
	{
		Attempts = 0;
		const auto Status=ESG::Parse(Result.Output);
		bRestoring = Request.bPreview && ESG::Bool(*Status,TEXT("repair"));
		Deadline = ESG::Int(*Status,TEXT("next"),-1);
	}
	if ((!Result.bAccepted || !Request.bPreview) && Callback) Callback(Result);
}
