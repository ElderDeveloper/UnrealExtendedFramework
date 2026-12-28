// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAlarm.h"
#include "ESGAlarm.h"

namespace
{
	bool AtCapacity(const FString& Reason)
	{
		return Reason == TEXT("action_budget") || Reason == TEXT("event_budget") ||
			Reason == TEXT("plan_too_large") || Reason == TEXT("scope_too_large");
	}

	struct FPendingEffectRequest : TSharedFromThis<FPendingEffectRequest>
	{
		TWeakPtr<FESQLSession> Database;
		FESGRequest Input;
		TFunction<void(FESGResult)> Reply;
		int32 Pages = 0, PageSize = 32;
		bool bParked = false;

		void Wait(const FString& Reason)
		{
			// Internal wake answers belong to the scheduler. Never give one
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

		// The same transient pages as the alarm of the scope. Whoever comes first settles, the other finds nothing due.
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
			Wake.Input = FString::Printf(TEXT(R"({"do":"effect_advance","limit":%d})"),PageSize);
			Wake.bTransient = true;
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
	const auto Shared = FESGAlarm::Start(Session,Scope,Issuer);
	if (!Shared) return {};
	auto Alarm = MakeShared<FESGEffectAlarm>();
	Alarm->Shared = Shared;
	if (Notify)
		Shared->OnWake.AddLambda([Notify=MoveTemp(Notify)](const FString& Feature, const FESGResult& Result)
		{
			if (Feature == TEXT("effects")) Notify(Result);
		});
	return Alarm;
}

FESGEffectAlarm::~FESGEffectAlarm() { Stop(); }
void FESGEffectAlarm::Stop() { if (Shared) Shared->Stop(); }
int64 FESGEffectAlarm::NextDue() const { return Shared ? Shared->NextDue() : -1; }
bool FESGEffectAlarm::IsStopped() const { return !Shared || Shared->IsStopped(); }
