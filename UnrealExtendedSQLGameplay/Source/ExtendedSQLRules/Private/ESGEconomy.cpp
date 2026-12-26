// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "ESGValidation.h"

namespace ESG::Economy
{
	static constexpr int64 MaxBalance = 9007199254740991LL;
	static bool Change(FESGContext& C, const FString& Owner, const FString& Asset, int64 Delta)
	{
		FJsonObject Args;
		Args.SetStringField(TEXT("owner"), Owner);
		Args.SetStringField(TEXT("key"), Asset);
		Args.SetNumberField(TEXT("amount"), Delta);
		return C.Run(TEXT("rule_change"),Args);
	}
	static bool Obligation(FESGContext& C, const FJsonObject& A)
	{
		auto& Debts = Ensure(C.State(TEXT("rules")),TEXT("debts"));
		const FString Key = Str(A,TEXT("debt"));
		if (!Id(Key) || Debts.HasField(Key) || !Id(Str(A,TEXT("owner"))) || !Id(Str(A,TEXT("beneficiary"))) ||
			!Id(Str(A,TEXT("asset"))) || Int(A,TEXT("balance")) <= 0 || Int(A,TEXT("due"),-1)<0 ||
			(A.HasField(TEXT("cap")) && Int(A,TEXT("cap"))<=0)) return C.Fail(TEXT("invalid_debt"));
		Debts.SetObjectField(Key, Clone(A));
		return true;
	}

	static bool Settle(FESGContext& C, const FJsonObject& A)
	{
		auto& Rules = C.State(TEXT("rules"));
		auto& Debts = Ensure(Rules,TEXT("debts"));
		auto& Allocations = Ensure(Rules,TEXT("allocations"));
		const FString Owner = Str(A,TEXT("owner"),C.Issuer), Asset = Str(A,TEXT("asset")), Income = Str(A,TEXT("income"));
		const int64 Gross = Int(A,TEXT("gross"),-1);
		const bool Apply = C.Operation == TEXT("rule_settle");
		if (!Id(Owner) || !Id(Asset) || !Id(Income) || Gross<0) return C.Fail(TEXT("invalid_income"));
		if (const auto* Prior = Obj(Allocations,Income))
		{
			if (Str(*Prior,TEXT("owner"))!=Owner || Str(*Prior,TEXT("asset"))!=Asset || Int(*Prior,TEXT("gross"))!=Gross)
				return C.Fail(TEXT("income_conflict"));
			C.Output = Clone(*Prior);
			return true;
		}
		TArray<FString> Due;
		for (const auto& It : Debts.Values)
		{
			const auto& D = *It.Value->AsObject();
			if (Str(D,TEXT("owner"))==Owner && Str(D,TEXT("asset"))==Asset && Int(D,TEXT("balance"))>0 && Int(D,TEXT("due"))<=C.Now)
				Due.Add(It.Key);
		}
		Due.Sort([&](const FString& L,const FString& R)
		{
			for (const auto Key : {TEXT("priority"),TEXT("due")})
			{
				const int64 A1 = Int(*Obj(Debts,L),Key), A2 = Int(*Obj(Debts,R),Key);
				if (A1!=A2) return A1<A2;
			}
			return L.Compare(R,ESearchCase::CaseSensitive)<0;
		});
		int64 Net = Gross;
		auto Payout = MakeShared<FJsonObject>();
		auto& Paid = Ensure(*Payout,TEXT("payments"));
		for (const auto& Key : Due)
		{
			auto& D = Ensure(Debts,Key);
			const int64 Balance = Int(D,TEXT("balance"));
			const int64 Amount = FMath::Min3(Net,Balance,Int(D,TEXT("cap"),MaxBalance));
			if (Apply && Amount>0)
			{
				if (!Change(C, Str(D,TEXT("beneficiary")),Asset,Amount)) return false;
				D.SetNumberField(TEXT("balance"), Balance-Amount);
			}
			Paid.SetNumberField(Key,Amount);
			Net -= Amount;
		}
		Payout->SetStringField(TEXT("income"),Income);
		Payout->SetStringField(TEXT("owner"),Owner);
		Payout->SetStringField(TEXT("asset"),Asset);
		Payout->SetNumberField(TEXT("gross"),Gross);
		Payout->SetNumberField(TEXT("net"),Net);
		if (Apply)
		{
			if (!Change(C,Owner,Asset,Net)) return false;
			Allocations.SetObjectField(Income,Payout);
			C.Emit(TEXT("income_settled"),*Payout);
		}
		C.Output = Payout;
		return true;
	}

	static bool Setting(FESGContext& C, const FJsonObject& A)
	{
		auto& All = Ensure(C.State(TEXT("rules")),TEXT("settings"));
		const FString Key = Str(A,TEXT("key"));
		if (!Id(Key)) return C.Fail(TEXT("bad_setting"));
		const bool Read = C.Operation == TEXT("rule_setting_read");
		if (!All.HasField(Key) && (Read || !A.HasField(TEXT("default")))) return C.Fail(TEXT("unknown_setting"));
		auto& Row = Ensure(All,Key);
		const int64 Revision = Int(Row,TEXT("revision"));
		if (Read && !Bool(Row,TEXT("public")) && C.Issuer!=Str(Row,TEXT("writer"))) return C.Fail(TEXT("unknown_setting"));
		if (!Read)
		{
			if (!OptionalFields(A,EJson::Boolean,{TEXT("public"),TEXT("reset")}) ||
				!OptionalIntegers(A,{TEXT("min"),TEXT("max")}) ||
				(Bool(A,TEXT("reset")) && A.HasField(TEXT("override"))) ||
				(Revision && (A.HasField(TEXT("min")) || A.HasField(TEXT("max"))))) return C.Fail(TEXT("bad_setting"));
			if (Int(A,TEXT("revision"),-1)!=Revision || Revision==MaxBalance) return C.Fail(TEXT("stale_setting"));
			if (Revision && C.Issuer!=Str(Row,TEXT("writer"))) return C.Fail(TEXT("not_writer"));
			if (!Revision)
			{
				Row.SetStringField(TEXT("writer"),C.Issuer);
				Row.SetNumberField(TEXT("min"),Int(A,TEXT("min"),-MaxBalance));
				Row.SetNumberField(TEXT("max"),Int(A,TEXT("max"),MaxBalance));
			}
			if (A.HasField(TEXT("public"))) Row.SetBoolField(TEXT("public"),Bool(A,TEXT("public")));
			if (Bool(A,TEXT("reset"))) Row.RemoveField(TEXT("override"));
			for (const auto Field : {TEXT("default"),TEXT("override")})
			{
				if (!A.HasField(Field)) continue;
				const int64 V = Int(A,Field,MIN_int64);
				if (V<Int(Row,TEXT("min")) || V>Int(Row,TEXT("max"))) return C.Fail(TEXT("setting_range"));
				Row.SetNumberField(Field,V);
			}
			Row.SetNumberField(TEXT("revision"),Revision+1);
			C.Emit(TEXT("setting_changed"),A);
		}
		C.Output->SetNumberField(TEXT("value"),Int(Row,TEXT("override"),Int(Row,TEXT("default"))));
		C.Output->SetNumberField(TEXT("revision"),Int(Row,TEXT("revision")));
		C.Output->SetBoolField(TEXT("inherited"),!Row.HasField(TEXT("override")));
		return true;
	}

	// Plans are produced by the host. Changing a quote releases its old reservation
	// before acquiring the replacement, under the same revision fence.
	static bool Exchange(FESGContext& C, const FJsonObject& A)
	{
		auto& Quotes = Ensure(C.State(TEXT("rules")),TEXT("quotes"));
		const FString Key = Str(A,TEXT("quote"));
		if (!Id(Key)) return C.Fail(TEXT("invalid_quote"));
		auto& Q = Ensure(Quotes,Key);
		const int64 Revision = Int(Q,TEXT("revision"));
		if (Int(A,TEXT("revision"),-1)!=Revision || Q.HasField(TEXT("closed")) || Bool(Q,TEXT("locked")))
			return C.Fail(TEXT("stale_quote"));
		Q.SetBoolField(TEXT("locked"),true);
		const bool Expired = Revision && C.Now>=Int(Q,TEXT("expires"));
		if (C.Operation==TEXT("rule_quote"))
		{
			if (Revision && Str(Q,TEXT("writer"))!=C.Issuer) return C.Fail(TEXT("not_writer"));
			const auto& Parties = Arr(A,TEXT("parties"));
			if (Revision>=MaxBalance || !OptionalFields(A,EJson::Array,{TEXT("hold"),TEXT("release")}) ||
				Int(A,TEXT("expires"))<=C.Now || Parties.IsEmpty() || Parties.Num()>16 || Arr(A,TEXT("settle")).IsEmpty())
				return C.Fail(TEXT("invalid_terms"));
			auto Consent = MakeShared<FJsonObject>();
			for (const auto& Party : Parties)
			{
				if (!Party || Party->Type!=EJson::String || !Id(Party->AsString()) || Consent->HasField(Party->AsString()))
					return C.Fail(TEXT("invalid_party"));
				Consent->SetBoolField(Party->AsString(),false);
			}
			if ((Revision && !Actions(C,Arr(Q,TEXT("release")))) || !Actions(C,Arr(A,TEXT("hold")))) return false;
			Q.SetStringField(TEXT("writer"),C.Issuer);
			Q.SetObjectField(TEXT("consent"),Consent);
			Q.SetArrayField(TEXT("settle"),Arr(A,TEXT("settle")));
			Q.SetArrayField(TEXT("release"),Arr(A,TEXT("release")));
			Q.SetNumberField(TEXT("expires"),Int(A,TEXT("expires")));
			Q.SetNumberField(TEXT("revision"),Revision+1);
		}
		else if (!Revision) return C.Fail(TEXT("missing_quote"));
		else if (C.Operation==TEXT("rule_expire_quote"))
		{
			if (!Expired) return C.Fail(TEXT("not_due"));
			// An alarm may run as a service identity. The reservation belongs to the
			// original writer, independent of who drove the clock or voted last.
			TGuardValue<FString> Writer(C.Issuer,Str(Q,TEXT("writer")));
			if (!Actions(C,Arr(Q,TEXT("release")))) return false;
			Q.SetStringField(TEXT("closed"),TEXT("expired"));
		}
		else
		{
			if (Expired) return C.Fail(TEXT("expired"));
			auto& Consent = Ensure(Q,TEXT("consent"));
			if (!Consent.HasField(C.Issuer)) return C.Fail(TEXT("not_party"));
			Consent.SetBoolField(C.Issuer,true);
			bool All = true;
			for (auto& Vote : Consent.Values) All &= Vote.Value->AsBool();
			if (All)
			{
				TGuardValue<FString> Writer(C.Issuer,Str(Q,TEXT("writer")));
				if (!Actions(C,Arr(Q,TEXT("settle")))) return false;
				Q.SetStringField(TEXT("closed"),TEXT("settled"));
				C.Emit(TEXT("quote_settled"), A);
			}
		}
		Q.RemoveField(TEXT("locked"));
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("revision"),Int(Q,TEXT("revision")));
		C.Output->SetStringField(TEXT("status"),Str(Q,TEXT("closed"),TEXT("open")));
		return true;
	}
}

void RegisterESGEconomy()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_obligation"), &ESG::Economy::Obligation);
	FESGContext::Register(TEXT("rules"), TEXT("rule_settle"), &ESG::Economy::Settle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_quote_settlement"), &ESG::Economy::Settle);
	FESGContext::Register(TEXT("rules"), TEXT("rule_setting"), &ESG::Economy::Setting);
	FESGContext::Register(TEXT("rules"), TEXT("rule_setting_read"), &ESG::Economy::Setting);
	FESGContext::Register(TEXT("rules"), TEXT("rule_quote"), &ESG::Economy::Exchange);
	FESGContext::Register(TEXT("rules"), TEXT("rule_consent"), &ESG::Economy::Exchange);
	FESGContext::Register(TEXT("rules"), TEXT("rule_expire_quote"), &ESG::Economy::Exchange);
}
