// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEconomy.h"
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGWakePage.h"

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
	/** What still fits into somebody's purse. */
	static int64 RoomOf(const FESGContext& C, const FString& Owner, const FString& Asset)
	{
		auto Entry = [&C](const TCHAR* Family, const FString& Key)
		{
			const auto* Rules = Obj(*C.Root,TEXT("rules"));
			const auto* Rows = Rules ? Obj(*Rules,Family) : nullptr;
			return Rows ? Obj(*Rows,Key) : nullptr;
		};
		const auto* Type = Entry(TEXT("fact_types"),Asset);
		const auto* Purse = Entry(TEXT("facts"),Owner);
		const int64 Default = Type ? Int(*Type,TEXT("default")) : 0;
		return FMath::Max<int64>(0,(Type ? Int(*Type,TEXT("max"),MaxBalance) : MaxBalance) - (Purse ? Int(*Purse,Asset,Default) : Default));
	}
	static const FJsonObject* DebtOf(const FESGContext& C, const FString& Key)
	{
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Debts = Rules ? Obj(*Rules,TEXT("debts")) : nullptr;
		return Debts ? Obj(*Debts,Key) : nullptr;
	}
	static bool Obligation(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("debt"));
		if (!Id(Key) || !Id(Str(A,TEXT("owner"))) || !Id(Str(A,TEXT("beneficiary"))) || !OptionalIntegers(A,{TEXT("revision")},0) ||
			!Id(Str(A,TEXT("asset"))) || Int(A,TEXT("balance")) <= 0 || Int(A,TEXT("due"),-1)<0 || A.HasField(TEXT("closed_at")) ||
			!OptionalIntegers(A,{TEXT("priority")}) || !OptionalIntegers(A,{TEXT("cap")},1)) return C.Fail(TEXT("invalid_debt"));
		const auto* Old = DebtOf(C,Key);
		const int64 Revision = Old ? Int(*Old,TEXT("revision"),1) : 0;
		// Naming the present revision changes an open debt, for example its interest. It keeps its two sides and its asset.
		if (Old && !A.HasField(TEXT("revision"))) return C.Fail(TEXT("invalid_debt"));
		if (Int(A,TEXT("revision")) != Revision) return C.Fail(TEXT("stale_debt"));
		if (Old)
		{
			if (Old->HasField(TEXT("closed_at"))) return C.Fail(TEXT("debt_closed"));
			for (const auto Field : {TEXT("owner"),TEXT("beneficiary"),TEXT("asset")})
				if (Str(*Old,Field) != Str(A,Field)) return C.Fail(TEXT("debt_conflict"));
		}
		auto Row = Clone(A);
		Row->SetNumberField(TEXT("revision"),Revision+1);
		Ensure(C.State(TEXT("rules")),TEXT("debts")).SetObjectField(Key,Row);
		C.Output->SetNumberField(TEXT("revision"),Revision+1);
		return true;
	}
	/** Every payment counts as a change, so a new version of the debt cannot overwrite what was paid meanwhile. */
	static void Lower(const FESGContext& C, FJsonObject& D, int64 Balance)
	{
		D.SetNumberField(TEXT("balance"),Balance);
		D.SetNumberField(TEXT("revision"),Int(D,TEXT("revision"),1)+1);
		if (!Balance) D.SetNumberField(TEXT("closed_at"),C.Now);
	}
	/** Pay a debt from the purse of its owner before an income does, or let it go without a payment. */
	static bool Repay(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("debt"));
		const bool bForgive = Bool(A,TEXT("forgive"));
		if (!Id(Key) || !OptionalFields(A,EJson::Boolean,{TEXT("forgive")}) || !OptionalIntegers(A,{TEXT("amount")},1)) return C.Fail(TEXT("invalid_debt"));
		const auto* Known = DebtOf(C,Key);
		// A guest pays an own debt or forgives one that is owed to the guest.
		if (!Known || (C.bResolvedIntent && Str(*Known,bForgive ? TEXT("beneficiary") : TEXT("owner")) != C.Issuer)) return C.Fail(TEXT("missing_debt"));
		if (Known->HasField(TEXT("closed_at"))) return C.Fail(TEXT("debt_closed"));
		const int64 Balance = Int(*Known,TEXT("balance")), Amount = Int(A,TEXT("amount"),Balance);
		const FString Owner = Str(*Known,TEXT("owner")), To = Str(*Known,TEXT("beneficiary")), Asset = Str(*Known,TEXT("asset"));
		if (Amount > Balance) return C.Fail(TEXT("more_than_owed"));
		if (!bForgive && (!Change(C,Owner,Asset,-Amount) || !Change(C,To,Asset,Amount))) return false;
		auto& D = Ensure(Ensure(C.State(TEXT("rules")),TEXT("debts")),Key);
		Lower(C,D,Balance-Amount);
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("debt"),Key);
		C.Output->SetNumberField(TEXT("amount"),Amount);
		C.Output->SetNumberField(TEXT("left"),Balance-Amount);
		C.Output->SetBoolField(TEXT("forgiven"),bForgive);
		auto Event = Clone(*C.Output);
		Event->SetStringField(TEXT("owner"),Owner);
		C.EmitOwned(TEXT("debt_repaid"),Event);
		return true;
	}
	static bool Debt(FESGContext& C, const FJsonObject& A)
	{
		const auto* D = DebtOf(C,Str(A,TEXT("debt")));
		if (!D || ((C.bResolvedIntent || C.VisibleQuestions) && Str(*D,TEXT("owner")) != C.Issuer && Str(*D,TEXT("beneficiary")) != C.Issuer)) return C.Fail(TEXT("missing_debt"));
		C.Output = Clone(*D);
		C.Output->RemoveField(TEXT("do"));
		C.Output->SetNumberField(TEXT("value"),Int(*D,TEXT("balance")));
		C.Output->SetNumberField(TEXT("revision"),Int(*D,TEXT("revision"),1));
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
			C.Output->RemoveField(TEXT("at"));
			return true;
		}
		TArray<FString> Due;
		for (const auto& It : Debts.Values)
		{
			const auto& D = *It.Value->AsObject();
			if (Str(D,TEXT("owner"))==Owner && Str(D,TEXT("asset"))==Asset && Int(D,TEXT("balance"))>0 && Int(D,TEXT("due"))<=C.Now)
				Due.Add(FString(*It.Key));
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
		int64 Net = Gross, Owed = 0;
		TMap<FString,int64> Room;
		auto Payout = MakeShared<FJsonObject>();
		auto& Paid = Ensure(*Payout,TEXT("payments"));
		for (const auto& Key : Due)
		{
			const auto& Known = *Obj(Debts,Key);
			const int64 Balance = Int(Known,TEXT("balance"));
			const FString To = Str(Known,TEXT("beneficiary"));
			if (!Room.Contains(To)) Room.Add(To,RoomOf(C,To,Asset));
			// A lender whose purse is full does not hold back the income of the debtor. The rest stays owed.
			const int64 Amount = FMath::Min(Room[To],FMath::Min3(Net,Balance,Int(Known,TEXT("cap"),MaxBalance)));
			Room[To] -= Amount;
			if (Apply && Amount>0)
			{
				if (!Change(C,To,Asset,Amount)) return false;
				Lower(C,Ensure(Debts,Key),Balance-Amount);
			}
			Paid.SetNumberField(Key,Amount);
			Net -= Amount;
			Owed += FMath::Min(Balance-Amount,MaxBalance-Owed);
		}
		Payout->SetStringField(TEXT("income"),Income);
		Payout->SetStringField(TEXT("owner"),Owner);
		Payout->SetStringField(TEXT("asset"),Asset);
		Payout->SetNumberField(TEXT("gross"),Gross);
		Payout->SetNumberField(TEXT("net"),Net);
		Payout->SetNumberField(TEXT("owed"),Owed);
		if (Apply)
		{
			if (!Change(C,Owner,Asset,Net)) return false;
			auto Kept = Clone(*Payout);
			Kept->SetNumberField(TEXT("at"),C.Now);
			Allocations.SetObjectField(Income,Kept);
			C.Emit(TEXT("income_settled"),*Payout);
		}
		C.Output = Payout;
		return true;
	}

	// A change with activate_at waits beside the current values. It counts from its tick on, for every
	// reader at once and without a wake. The next change stores it for good.
	static void Mature(FJsonObject& Row, int64 Now)
	{
		const auto* Next = Obj(Row,TEXT("next"));
		if (!Next || Now < Int(*Next,TEXT("at"))) return;
		const auto Pending = Clone(*Next);
		if (Bool(*Pending,TEXT("reset"))) Row.RemoveField(TEXT("override"));
		for (const auto Field : {TEXT("default"),TEXT("override")}) if (auto V = Pending->TryGetField(Field)) Row.SetField(Field,V);
		Row.RemoveField(TEXT("next"));
	}

	/** A setting without a type is a whole number. */
	static bool Fits(const FString& Type, const FJsonObject& A, const TCHAR* Field)
	{
		if (!A.HasField(Field)) return true;
		if (Type == TEXT("number")) return OptionalFields(A,EJson::Number,{Field});
		if (Type == TEXT("bool")) return OptionalFields(A,EJson::Boolean,{Field});
		if (Type == TEXT("text")) return A.HasTypedField<EJson::String>(Field) && Str(A,Field).Len() <= 1024;
		return OptionalIntegers(A,{Field});
	}
	static bool Setting(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("key"));
		if (!Id(Key)) return C.Fail(TEXT("bad_setting"));
		const bool Read = C.Operation == TEXT("rule_setting_read");
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Known = Rules && Obj(*Rules,TEXT("settings")) ? Obj(*Obj(*Rules,TEXT("settings")),Key) : nullptr;
		if (!Known && (Read || !A.HasField(TEXT("default")))) return C.Fail(TEXT("unknown_setting"));
		auto Row = Known ? Clone(*Known) : MakeShared<FJsonObject>();
		if (!Read && Bool(A,TEXT("remove")))
		{
			if (C.bResolvedIntent) return C.Fail(TEXT("host_only"));
			Ensure(C.State(TEXT("rules")),TEXT("settings")).RemoveField(Key);
			C.Output = Row;
			for (const auto Field : {TEXT("writer"),TEXT("default"),TEXT("override"),TEXT("min"),TEXT("max"),TEXT("type"),TEXT("public"),TEXT("shared"),TEXT("places"),TEXT("next")}) if (FCString::Strcmp(Field,TEXT("default"))) C.Output->RemoveField(Field);
			C.Output->SetField(TEXT("value"),Row->TryGetField(TEXT("default")));
			C.Output->RemoveField(TEXT("default"));
			C.Output->SetBoolField(TEXT("inherited"),true);
			return true;
		}
		const int64 Revision = Int(*Row,TEXT("revision"));
		// A setting that belongs to nobody in particular is open to every plan of the host.
		const bool bWriter = !Known || C.Issuer == Str(*Row,TEXT("writer")) || (Bool(*Row,TEXT("shared")) && !C.bResolvedIntent);
		if (Read && !Bool(*Row,TEXT("public")) && !bWriter) return C.Fail(TEXT("unknown_setting"));
		Mature(*Row,C.Now);
		if (!Read)
		{
			static const TSet<FString> Types = {TEXT("int"),TEXT("number"),TEXT("bool"),TEXT("text")};
			const FString Type = Revision ? Str(*Row,TEXT("type"),TEXT("int")) : Str(A,TEXT("type"),TEXT("int"));
			const bool bRange = Type == TEXT("int") || Type == TEXT("number");
			if (!Types.Contains(Type) || (A.HasField(TEXT("type")) && Str(A,TEXT("type")) != Type) ||
				!OptionalFields(A,EJson::Boolean,{TEXT("public"),TEXT("reset"),TEXT("shared")}) || !OptionalFields(A,EJson::Object,{TEXT("places")}) ||
				!Fits(Type,A,TEXT("default")) || !Fits(Type,A,TEXT("override")) || !Fits(Type,A,TEXT("min")) || !Fits(Type,A,TEXT("max")) ||
				!OptionalIntegers(A,{TEXT("activate_at")},C.Now+1) || (A.HasField(TEXT("activate_at")) && !Revision) ||
				(Bool(A,TEXT("reset")) && A.HasField(TEXT("override"))) ||
				((!bRange || A.HasField(TEXT("activate_at"))) && (A.HasField(TEXT("min")) || A.HasField(TEXT("max")))) ||
				Num(A,TEXT("min"),-MaxBalance) > Num(A,TEXT("max"),MaxBalance)) return C.Fail(TEXT("bad_setting"));
			if (Int(A,TEXT("revision"),-1)!=Revision || Revision==MaxBalance) return C.Fail(TEXT("stale_setting"));
			if (!bWriter) return C.Fail(TEXT("not_writer"));
			if (!Revision)
			{
				Row->SetStringField(TEXT("writer"),C.Issuer);
				if (Type != TEXT("int")) Row->SetStringField(TEXT("type"),Type);
				if (bRange) Row->SetNumberField(TEXT("min"),Num(A,TEXT("min"),-MaxBalance));
				if (bRange) Row->SetNumberField(TEXT("max"),Num(A,TEXT("max"),MaxBalance));
				if (Bool(A,TEXT("shared"))) Row->SetBoolField(TEXT("shared"),true);
			}
			else for (const auto Field : {TEXT("min"),TEXT("max")}) if (A.HasField(Field)) Row->SetNumberField(Field,Num(A,Field));
			if (bRange && Num(*Row,TEXT("min")) > Num(*Row,TEXT("max"))) return C.Fail(TEXT("bad_setting"));
			auto Fit = [&](double V) { return FMath::Clamp(V,Num(*Row,TEXT("min")),Num(*Row,TEXT("max"))); };
			// Another range moves what was set by hand before, not what this change brings.
			if (bRange && (A.HasField(TEXT("min")) || A.HasField(TEXT("max"))) && Row->HasField(TEXT("override"))) Row->SetNumberField(TEXT("override"),Fit(Num(*Row,TEXT("override"))));
			if (const auto* Places = Obj(A,TEXT("places")))
			{
				// Values of their own for single places. The whole list is given at once.
				auto Own = MakeShared<FJsonObject>();
				for (const auto& Pair : Places->Values)
				{
					FJsonObject One;
					One.SetField(TEXT("default"),Pair.Value);
					if (!Id(FString(*Pair.Key)) || !Fits(Type,One,TEXT("default"))) return C.Fail(TEXT("bad_setting"));
					if (bRange && Fit(Pair.Value->AsNumber()) != Pair.Value->AsNumber()) return C.Fail(TEXT("setting_range"));
					Own->SetField(Pair.Key,Pair.Value);
				}
				if (Own->Values.IsEmpty()) Row->RemoveField(TEXT("places"));
				else Row->SetObjectField(TEXT("places"),Own);
			}
			if (A.HasField(TEXT("public"))) Row->SetBoolField(TEXT("public"),Bool(A,TEXT("public")));
			// The latest decision replaces one that has not started yet.
			Row->RemoveField(TEXT("next"));
			auto Next = MakeShared<FJsonObject>();
			auto& Target = A.HasField(TEXT("activate_at")) ? *Next : *Row;
			for (const auto Field : {TEXT("default"),TEXT("override")})
			{
				if (!A.HasField(Field)) continue;
				const double V = Num(A,Field);
				if (bRange && (V<Num(*Row,TEXT("min")) || V>Num(*Row,TEXT("max")))) return C.Fail(TEXT("setting_range"));
				Target.SetField(Field,A.TryGetField(Field));
			}
			if (A.HasField(TEXT("activate_at")))
			{
				if (Bool(A,TEXT("reset"))) Next->SetBoolField(TEXT("reset"),true);
				if (Next->Values.IsEmpty()) return C.Fail(TEXT("bad_setting"));
				Next->SetNumberField(TEXT("at"),Int(A,TEXT("activate_at")));
				Row->SetObjectField(TEXT("next"),Next);
			}
			else if (Bool(A,TEXT("reset"))) Row->RemoveField(TEXT("override"));
			Row->SetNumberField(TEXT("revision"),Revision+1);
			Ensure(C.State(TEXT("rules")),TEXT("settings")).SetObjectField(Key,Row);
			C.Emit(TEXT("setting_changed"),A);
		}
		C.Output->SetField(TEXT("value"),Row->TryGetField(Row->HasField(TEXT("override")) ? TEXT("override") : TEXT("default")));
		// What was set for everybody by hand comes before the value of one place.
		if (const auto* Own = Obj(*Row,TEXT("places")); Own && !Row->HasField(TEXT("override")) && A.HasField(TEXT("place")))
			if (const auto V = Own->TryGetField(Str(A,TEXT("place")))) C.Output->SetField(TEXT("value"),V);
		C.Output->SetNumberField(TEXT("revision"),Int(*Row,TEXT("revision")));
		C.Output->SetBoolField(TEXT("inherited"),!Row->HasField(TEXT("override")));
		if (const auto* Next = Obj(*Row,TEXT("next")); Next && bWriter) C.Output->SetObjectField(TEXT("next"),Clone(*Next));
		return true;
	}

	// Plans are produced by the host. Changing a quote releases its old reservation
	// before acquiring the replacement, under the same revision fence.
	static bool Exchange(FESGContext& C, const FJsonObject& A)
	{
		const FString Key = Str(A,TEXT("quote")), Operation = C.Operation;
		if (!Id(Key)) return C.Fail(TEXT("invalid_quote"));
		// The steps of an offer may replace the rows around it. Look it up again after them.
		auto Row = [&C,&Key]() -> FJsonObject& { return Ensure(Ensure(C.State(TEXT("rules")),TEXT("quotes")),Key); };
		auto& Known = Row();
		const int64 Revision = Int(Known,TEXT("revision"));
		if (Int(A,TEXT("revision"),-1)!=Revision || Known.HasField(TEXT("closed")) || Bool(Known,TEXT("locked")))
			return C.Fail(TEXT("stale_quote"));
		Known.SetBoolField(TEXT("locked"),true);
		const bool Expired = Revision && C.Now>=Int(Known,TEXT("expires"));
		const FString Owner = Str(Known,TEXT("writer"));
		const auto Release = Arr(Known,TEXT("release"));
		const bool bGuest = Bool(Known,TEXT("resolved_intent"));
		const FString Occasion = FString::Printf(TEXT("quote|%s|%lld|%lld|"),*Key,Int(Known,TEXT("number")),Revision);
		// The steps carry the name and the rights of whoever wrote the offer, whoever agrees last, revises it or drives the
		// clock. Their draws belong to the offer too, so nobody can try again for better ones.
		auto Carry = [&](const TArray<TSharedPtr<FJsonValue>>& Steps, const TCHAR* Part)
		{
			TGuardValue<FString> Writer(C.Issuer,Owner);
			TGuardValue<bool> Rights(C.bResolvedIntent,bGuest);
			TGuardValue<FString> Occurrence(C.Request,Occasion + Part);
			TGuardValue<uint32> Draws(C.Slot,2166136261u);
			return Actions(C,Steps);
		};
		auto Close = [&](const TCHAR* Status)
		{
			auto& Q = Row();
			Q.RemoveField(TEXT("stuck"));
			Q.SetStringField(TEXT("closed"),Status);
			Q.SetNumberField(TEXT("closed_at"),C.Now);
		};
		if (Operation==TEXT("rule_quote"))
		{
			if (Revision && Owner!=C.Issuer) return C.Fail(TEXT("not_writer"));
			// They could never run later, and a release that cannot run keeps the reservation.
			if (Arr(A,TEXT("settle")).Num() > 64 || Arr(A,TEXT("release")).Num() > 64) return C.Fail(TEXT("step_limit"));
			const auto& Parties = Arr(A,TEXT("parties"));
			if (Revision>=MaxBalance || !OptionalFields(A,EJson::Array,{TEXT("hold"),TEXT("release")}) || !OptionalFields(A,EJson::Object,{TEXT("terms")}) ||
				Int(A,TEXT("expires"))<=C.Now || Parties.IsEmpty() || Parties.Num()>16 || Arr(A,TEXT("settle")).IsEmpty())
				return C.Fail(TEXT("invalid_terms"));
			auto Consent = MakeShared<FJsonObject>();
			for (const auto& Party : Parties)
			{
				if (!Party || Party->Type!=EJson::String || !Id(Party->AsString()) || Consent->HasField(Party->AsString()))
					return C.Fail(TEXT("invalid_party"));
				Consent->SetBoolField(Party->AsString(),false);
			}
			if (Revision && !Carry(Release,TEXT("release"))) return false;
			if (!Actions(C,Arr(A,TEXT("hold")))) return false;
			auto& Q = Row();
			Q.RemoveField(TEXT("stuck"));
			Q.SetStringField(TEXT("writer"),C.Issuer);
			if (C.bResolvedIntent) Q.SetBoolField(TEXT("resolved_intent"),true);
			else Q.RemoveField(TEXT("resolved_intent"));
			Q.SetObjectField(TEXT("consent"),Consent);
			Q.SetArrayField(TEXT("settle"),Arr(A,TEXT("settle")));
			Q.SetArrayField(TEXT("release"),Arr(A,TEXT("release")));
			Q.SetNumberField(TEXT("expires"),Int(A,TEXT("expires")));
			if (const auto* Terms = Obj(A,TEXT("terms"))) Q.SetObjectField(TEXT("terms"),Clone(*Terms));
			else Q.RemoveField(TEXT("terms"));
			Q.SetNumberField(TEXT("revision"),Revision+1);
			// Its place in the queue of all work. A name that comes back after cleaning gets another one.
			if (!Q.HasField(TEXT("number")))
			{
				auto& Rules = C.State(TEXT("rules"));
				const int64 Number = Int(Rules,TEXT("enqueue")) + 1;
				Rules.SetNumberField(TEXT("enqueue"),Number);
				Row().SetNumberField(TEXT("number"),Number);
			}
		}
		else if (!Revision) return C.Fail(TEXT("missing_quote"));
		else if (Operation==TEXT("rule_expire_quote") || Operation==TEXT("rule_cancel_quote"))
		{
			const bool bExpire = Operation==TEXT("rule_expire_quote");
			if (bExpire && !Expired) return C.Fail(TEXT("not_due"));
			// Nothing settles without every party, so one of them can end it too.
			if (!bExpire && C.Issuer!=Owner && !(Obj(Known,TEXT("consent")) && Obj(Known,TEXT("consent"))->HasField(C.Issuer))) return C.Fail(TEXT("not_party"));
			const FString By = C.Issuer;
			if (!Carry(Release,TEXT("release"))) return false;
			Close(bExpire ? TEXT("expired") : TEXT("cancelled"));
			if (!bExpire)
			{
				Row().SetStringField(TEXT("closed_by"),By);
				C.Emit(TEXT("quote_cancelled"),A);
			}
		}
		else
		{
			if (Expired) return C.Fail(TEXT("expired"));
			if (!OptionalFields(A,EJson::Boolean,{TEXT("accept")})) return C.Fail(TEXT("invalid_terms"));
			auto& Consent = Ensure(Known,TEXT("consent"));
			if (!Consent.HasField(C.Issuer)) return C.Fail(TEXT("not_party"));
			Consent.SetBoolField(C.Issuer,Bool(A,TEXT("accept"),true));
			bool All = true;
			for (auto& Vote : Consent.Values) All &= Vote.Value->AsBool();
			if (All)
			{
				const auto Settlement = Arr(Known,TEXT("settle"));
				if (!Carry(Settlement,TEXT("settle"))) return false;
				Close(TEXT("settled"));
				TGuardValue<FString> Writer(C.Issuer,Owner);
				C.Emit(TEXT("quote_settled"), A);
			}
		}
		auto& Q = Row();
		Q.RemoveField(TEXT("locked"));
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("revision"),Int(Q,TEXT("revision")));
		C.Output->SetStringField(TEXT("status"),Str(Q,TEXT("closed"),TEXT("open")));
		return true;
	}

	static bool Lapses(const FJsonObject& Q)
	{
		return Int(Q,TEXT("revision")) > 0 && !Q.HasField(TEXT("closed")) && !Q.HasField(TEXT("stuck")) && !Bool(Q,TEXT("locked"));
	}

	int64 NextExpiry(const FJsonObject& Root)
	{
		const auto* Rules = Obj(Root,TEXT("rules"));
		const auto* Quotes = Rules ? Obj(*Rules,TEXT("quotes")) : nullptr;
		int64 First = -1;
		if (Quotes)
			for (const auto& Pair : Quotes->Values)
				if (const auto& Q = *Pair.Value->AsObject(); Lapses(Q) && (First < 0 || Int(Q,TEXT("expires")) < First)) First = Int(Q,TEXT("expires"));
		return First;
	}

	bool ExpireDue(FWakePage& Page, int64 Through)
	{
		FESGContext& C = Page.C;
		auto Find = [&C](const FString& Key) -> const FJsonObject*
		{
			const auto* Rules = Obj(*C.Root,TEXT("rules"));
			const auto* Quotes = Rules ? Obj(*Rules,TEXT("quotes")) : nullptr;
			return Quotes ? Obj(*Quotes,Key) : nullptr;
		};
		auto IsDue = [Through](const FJsonObject* Q) { return Q && Lapses(*Q) && Int(*Q,TEXT("expires")) <= Through; };
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* Quotes = Rules ? Obj(*Rules,TEXT("quotes")) : nullptr;
		if (!Quotes) return true;
		TArray<TPair<int64,FString>> Due;
		for (const auto& Pair : Quotes->Values)
			if (const auto* Q = Pair.Value->AsObject().Get(); IsDue(Q)) Due.Emplace(Int(*Q,TEXT("expires")),Pair.Key);
		Due.Sort([](const auto& L, const auto& R) { return L.Key != R.Key ? L.Key < R.Key : L.Value.Compare(R.Value,ESearchCase::CaseSensitive) < 0; });
		for (const auto& Entry : Due)
		{
			const auto* Quote = Find(Entry.Value);
			// The release of an earlier one may have prolonged, cancelled or cleaned it.
			if (!IsDue(Quote)) continue;
			if (!Page.Left()) break;
			FJsonObject Args;
			Args.SetStringField(TEXT("quote"),Entry.Value);
			Args.SetNumberField(TEXT("revision"),Int(*Quote,TEXT("revision")));
			// The report names the writer, like every other report about the offer. The alarm has only driven the clock.
			TGuardValue<FString> Writer(C.Issuer,Str(*Quote,TEXT("writer")));
			Page.Do([&]
			{
				FString Refusal;
				if (C.Attempt([&]
				{
					if (!C.Run(TEXT("rule_expire_quote"),Args)) return false;
					C.Settled(0);
					// The report is part of the work. A release that leaves no room for it is too large itself.
					C.Emit(TEXT("quote_expired"),Args);
					return C.Error.IsEmpty();
				},Refusal)) return true;
				if (Page.MustWait(Refusal)) return C.Fail(Refusal);
				// Put it aside, so that it no longer stops the others.
				Ensure(Ensure(C.State(TEXT("rules")),TEXT("quotes")),Entry.Value).SetStringField(TEXT("stuck"),Refusal);
				Args.SetStringField(TEXT("reason"),Refusal);
				C.Emit(TEXT("quote_stuck"),Args);
				return C.Error.IsEmpty();
			});
		}
		return C.Error.IsEmpty();
	}
}

void RegisterESGEconomy()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_obligation"), &ESG::Economy::Obligation, TEXT("debt:id owner:id beneficiary:id asset:id balance:count due:int priority:int? cap:count? revision:int? > revision:int"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_repay"), &ESG::Economy::Repay, TEXT("debt:id amount:count? forgive:bool? > debt:id amount:int left:int forgiven:bool"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_debt"), &ESG::Economy::Debt, TEXT("ask debt:id > value:int balance:int debt:id owner:id beneficiary:id asset:id due:int priority:int? cap:int? revision:int closed_at:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_settle"), &ESG::Economy::Settle, TEXT("income:id asset:id gross:int owner:id? > income:id owner:id asset:id gross:int net:int payments:object owed:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_quote_settlement"), &ESG::Economy::Settle, TEXT("income:id asset:id gross:int owner:id? > income:id owner:id asset:id gross:int net:int payments:object owed:int?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_setting"), &ESG::Economy::Setting, TEXT("key:id revision:int? remove:bool? type:int|number|bool|text? default:any? override:any? reset:bool? public:bool? shared:bool? min:number? max:number? places:object? activate_at:int? > value:any revision:int inherited:bool next:object?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_setting_read"), &ESG::Economy::Setting, TEXT("ask key:id place:id? > value:any revision:int inherited:bool next:object?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_quote"), &ESG::Economy::Exchange, TEXT("quote:id revision:int expires:int parties:ids settle:steps hold:steps? release:steps? terms:object? > revision:int status:id"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_consent"), &ESG::Economy::Exchange, TEXT("quote:id revision:int accept:bool? > revision:int status:id"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_cancel_quote"), &ESG::Economy::Exchange, TEXT("quote:id revision:int > revision:int status:id"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_expire_quote"), &ESG::Economy::Exchange, TEXT("quote:id revision:int > revision:int status:id"));
}
