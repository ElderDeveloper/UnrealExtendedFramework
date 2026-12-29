// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioAuthority.h"

namespace ESG
{
	struct FScenarioViewTransfer::FState : TSharedFromThis<FState>
	{
		TWeakPtr<FESQLSession> Session;
		FString Scope, Run, Issuer;
		TFunction<bool()> Policy;
		int64 Subscription = 0;
		uint64 Generation = 0;
		FGuid Grant;
		TArray<uint8> Bytes;
		int32 Cursor = 0;
		bool bReading = false;

		void Clear()
		{
			++Generation;
			Grant.Invalidate();
			Bytes.Empty();
			Cursor=0;
		}
		bool Permitted()
		{
			const auto Db=Session.Pin();
			const auto Ticket=Generation;
			if (Db && Db->IsOpen() && Policy && Policy() && Ticket==Generation && Db->IsOpen()) return true;
			Clear();
			return false;
		}
		bool Subscribe()
		{
			const auto Db=Session.Pin();
			if (!Db || !Db->IsOpen() || !Id(Scope) || !Id(Run) || !Id(Issuer) || !Policy) return false;
			if (!Subscription)
				Subscription=Db->WatchRow(TEXT("rule_scope"),FESQLKey({FESQLValue::Text(Scope)}),
					[Weak=AsShared().ToWeakPtr()](int64,TConstArrayView<FESQLDelta>)
					{
						if (auto Live=Weak.Pin()) Live->Clear();
					});
			return Subscription!=0;
		}
		FGuid Project(uint64 Ticket, const FESQLResult& Result)
		{
			if (Generation!=Ticket || !Result.IsSuccess() || Result.Rows.IsEmpty() || !Permitted()) return {};
			const auto Db=Session.Pin();
			FESGContext C;
			C.Scope=Scope;
			C.Issuer=Issuer;
			C.Authority=Db;
			C.bResolvedIntent=true;
			// The head of the run, its members and what their view is made of.
			for (const auto& Row : Result.Rows)
			{
				TSharedPtr<FJsonObject> Record;
				if (!Db || Row.Num()!=5 || Row[0].IntegerValue!=1 || !Decode(Row[4].TextValue,Record) || !Obj(*Record,TEXT("v"))) return {};
				C.Now=Row[1].IntegerValue;
				Ensure(C.State(TEXT("scenarios")),Row[2].TextValue).SetField(Row[3].TextValue,Record->TryGetField(TEXT("v")));
			}
			const auto* Runs=Obj(C.State(TEXT("scenarios")),TEXT("runs"));
			const auto* Saved=Runs ? Obj(*Runs,Run) : nullptr;
			if (!Saved || Str(*Saved,TEXT("run"))!=Run || Int(*Saved,TEXT("epoch"))<=0) return {};
			FJsonObject A;
			A.SetStringField(TEXT("run"),Run);
			A.SetStringField(TEXT("authority"),ScenarioAuthority(Db.ToSharedRef()));
			A.SetNumberField(TEXT("epoch"),Int(*Saved,TEXT("epoch")));
			if (!C.Run(TEXT("scenario_read"),A)) return {};
			const FString Text=Json(*C.Output);
			const FTCHARToUTF8 Encoded(*Text);
			if (Encoded.Length()<1 || Encoded.Length()>64*1024) return {};
			Bytes.Append(reinterpret_cast<const uint8*>(Encoded.Get()),Encoded.Length());
			Grant=FGuid::NewGuid();
			return Grant;
		}
	};

	FScenarioViewTransfer::FScenarioViewTransfer(TSharedRef<FESQLSession> Session, const FString& Scope,
		const FString& Run, const FString& Issuer, TFunction<bool()> Policy) : State(MakeShared<FState>())
	{
		check(IsInGameThread());
		State->Session=Session;
		State->Scope=Scope;
		State->Run=Run;
		State->Issuer=Issuer;
		State->Policy=MoveTemp(Policy);
	}
	FScenarioViewTransfer::~FScenarioViewTransfer()
	{
		check(IsInGameThread());
		State->Clear();
		if (auto Db=State->Session.Pin(); Db && State->Subscription) Db->Unwatch(State->Subscription);
	}
	void FScenarioViewTransfer::Revoke()
	{
		check(IsInGameThread());
		State->Clear();
	}
	bool FScenarioViewTransfer::Refresh(TFunction<void(FGuid)> Ready)
	{
		check(IsInGameThread());
		if (!Ready || State->bReading || !State->Subscribe()) return false;
		const auto Db=State->Session.Pin();
		State->Clear();
		State->bReading=true;
		FESQLStatement Q;
		Q.Sql=TEXT("SELECT ") + ReadsLayout(TEXT("m.version")) + TEXT(",s.clock_ms,r.family,r.entity,r.body FROM rule_scope s JOIN rule_state m ON m.scope=s.scope ")
			TEXT("JOIN rule_record r ON r.scope=s.scope AND r.module=m.module WHERE s.scope=:scope AND m.module='scenarios' ")
			TEXT("AND ((r.family IN ('runs','plans') AND r.entity=:run) OR (r.family='members' AND r.entity>:run||'/' AND r.entity<:run||'0'))");
		Q.Parameters.Add(TEXT("scope"),FESQLValue::Text(State->Scope));
		Q.Parameters.Add(TEXT("run"),FESQLValue::Text(State->Run));
		Db->Read(MoveTemp(Q),[Weak=State.ToWeakPtr(),Ticket=State->Generation,Ready=MoveTemp(Ready)](FESQLResult Result)
		{
			if (auto Live=Weak.Pin())
			{
				const auto Grant=Live->Project(Ticket,Result);
				Live->bReading=false;
				Ready(Grant);
			}
		});
		return true;
	}
	bool FScenarioViewTransfer::Next(FGuid Id, const FString& Issuer, int32 Offset, int32 MaxBytes, TArray<uint8>& Out, bool& bLast)
	{
		check(IsInGameThread());
		Out.Reset();
		bLast=false;
		const auto Live=State;
		if (!Id.IsValid() || Id!=Live->Grant || Issuer!=Live->Issuer || Offset!=Live->Cursor || MaxBytes<1 ||
			MaxBytes>16384 || Offset>=Live->Bytes.Num() || !Live->Permitted()) return false;
		const auto Count=FMath::Min(MaxBytes,Live->Bytes.Num()-Offset);
		Out.Append(Live->Bytes.GetData()+Offset,Count);
		Live->Cursor+=Count;
		bLast=Live->Cursor==Live->Bytes.Num();
		return true;
	}
	bool FScenarioViewTransfer::Confirm(FGuid Id, const FString& Issuer)
	{
		check(IsInGameThread());
		const auto Live=State;
		if (!Id.IsValid() || Id!=Live->Grant || Issuer!=Live->Issuer || Live->Cursor!=Live->Bytes.Num() || !Live->Permitted()) return false;
		Live->Clear();
		return true;
	}

	bool FScenarioViewReceiver::Begin(FGuid Grant, int64 Serial, const FString& Run, const FString& Player)
	{
		if (!Grant.IsValid() || Grant==Active || Serial<=LatestSerial || !Id(Run) || !Id(Player)) return false;
		Revoke(Active);
		Active=Grant;
		LatestSerial=Serial;
		ExpectedRun=Run;
		ExpectedPlayer=Player;
		return true;
	}

	bool FScenarioViewReceiver::Append(FGuid Grant, int32 Offset, TConstArrayView<uint8> Part, bool bLast)
	{
		if (!Active.IsValid() || Active!=Grant || Pending || Published || Offset!=Bytes.Num() ||
			Part.IsEmpty() || Part.Num()>16384 || Part.Num()>65536-Offset) return false;
		Bytes.Append(Part.GetData(),Part.Num());
		if (!bLast) return true;
		// A code point can straddle chunks. Decode only the finished payload
		// and require an exact round trip before accepting the host projection.
		const FUTF8ToTCHAR Decoded(reinterpret_cast<const ANSICHAR*>(Bytes.GetData()),Bytes.Num());
		const FString Text(Decoded.Length(),Decoded.Get());
		const FTCHARToUTF8 Encoded(*Text);
		TSharedPtr<FJsonObject> View;
		if (Encoded.Length()==Bytes.Num() && !FMemory::Memcmp(Encoded.Get(),Bytes.GetData(),Bytes.Num()) &&
			Decode(Text,View) && ScenarioViewCurrent(*View,*View))
		{
			const auto& Member=*Obj(*View,TEXT("participant"));
			if (Str(Member,TEXT("run"))==ExpectedRun && Str(Member,TEXT("player"))==ExpectedPlayer)
			{
				Bytes.Empty();
				Pending=MoveTemp(View);
				return true;
			}
		}
		Revoke(Grant);
		return false;
	}

	bool FScenarioViewReceiver::Apply(FGuid Grant)
	{
		if (Grant!=Active || !Pending) return false;
		Published=MoveTemp(Pending);
		return true;
	}

	void FScenarioViewReceiver::Revoke(FGuid Grant)
	{
		if (!Active.IsValid() || Grant!=Active) return;
		Active.Invalidate();
		Pending.Reset();
		Published.Reset();
		ExpectedRun.Reset();
		ExpectedPlayer.Reset();
		Bytes.Empty();
	}
}
