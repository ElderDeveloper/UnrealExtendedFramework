// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "ESGValidation.h"
#include "ESGExtensions.h"

namespace ESG
{
	using FValue = TSharedPtr<FJsonValue>;
	static constexpr int64 Exact = 9007199254740991LL;

	static bool Fact(FESGContext& C, const FJsonObject& A)
	{
		const FString Op = C.Operation, Owner = Str(A,TEXT("owner"),C.Issuer);
		const FString Key = Str(A,TEXT("key"),Str(A,TEXT("fact")));
		if (!Id(Owner) || !Id(Key) || !OptionalIds(A,{TEXT("owner"),TEXT("key"),TEXT("fact")}) ||
			!OptionalIntegers(A,{TEXT("min"),TEXT("max"),TEXT("at_least"),TEXT("at_most")}))
			return C.Fail(TEXT("invalid_fact"));
		auto& Values = Ensure(Ensure(C.State(TEXT("rules")),TEXT("facts")), Owner);
		const int64 Before = Int(Values, Key);
		const bool bSet = Op == TEXT("rule_fact") && A.HasField(TEXT("value"));
		const bool bWrite = bSet || Op == TEXT("rule_change") || (Op == TEXT("rule_fact") && A.HasField(TEXT("add")));
		const auto Value = bWrite ? Int(A,bSet ? TEXT("value") : Op == TEXT("rule_change") ? TEXT("amount") : TEXT("add"), MIN_int64) : 0;
		if (Value == MIN_int64 || (bSet && A.HasField(TEXT("add")))) return C.Fail(TEXT("invalid_amount"));
		const int64 After = bSet ? Value : Before + Value;
		const int64 Low = Int(A,TEXT("min"), Int(A,TEXT("at_least"), Op == TEXT("rule_change") ? 0 : -Exact));
		const int64 High = Int(A,TEXT("max"),Int(A,TEXT("at_most"),Exact));
		if (After < Low || After > High) return C.Fail(After < Low ? TEXT("insufficient") : TEXT("limit"));
		C.Output->SetNumberField(TEXT("value"),After);
		if (bWrite && After != Before)
		{
			Values.SetNumberField(Key, After);
			C.Output->SetStringField(TEXT("owner"),Owner);
			C.Output->SetStringField(TEXT("key"),Key);
			C.Output->SetNumberField(TEXT("before"), Before);
			C.Emit(TEXT("fact_changed"),*C.Output);
		}
		return true;
	}

	static bool Group(FESGContext& C, const FJsonObject& A)
	{
		auto Key = Str(A,TEXT("group")), Member = Str(A,TEXT("member"), C.Issuer);
		if (!Id(Key) || !Id(Member) || !OptionalIds(A,{TEXT("member")}) || !OptionalFields(A,EJson::Boolean,{TEXT("joined")}))
			return C.Fail(TEXT("invalid_group"));
		auto& G = Ensure(Ensure(C.State(TEXT("rules")),TEXT("groups")),Key);
		const bool Was = G.HasField(Member);
		if (A.HasTypedField<EJson::Boolean>(TEXT("joined")))
		{
			if (Bool(A,TEXT("joined"))) G.SetBoolField(Member,true);
			else G.RemoveField(Member);
			if (Was != G.HasField(Member)) C.Emit(TEXT("membership_changed"),A);
		}
		C.Output->SetBoolField(TEXT("value"),G.HasField(Member));
		C.Output->SetNumberField(TEXT("count"),G.Values.Num());
		return true;
	}

	static bool Count(FESGContext& C, const FJsonObject& A)
	{
		const FString Event = Str(A,TEXT("event"));
		const auto& Rules = C.State(TEXT("rules"));
		const int64 Cursor = Int(A,TEXT("after"));
		if (!OptionalFields(A,EJson::Object,{TEXT("filter")}) || !OptionalIntegers(A,{TEXT("after")},0))
			return C.Fail(TEXT("bad_filter"));
		if (!Id(Event) || Cursor < 0 || Cursor < Int(Rules,TEXT("trimmed"),Int(Rules,TEXT("seq")) - 512)) return C.Fail(TEXT("history_unavailable"));
		int64 Total = 0;
		auto Accept = [&](const FJsonObject& Row)
		{
			if (Str(Row,TEXT("event")) != Event) return;
			if (const auto* Filter = Obj(A,TEXT("filter")))
				for (const auto& Field : Filter->Values)
				{
					auto Test = Row.TryGetField(Field.Key);
					if (!Test || !FJsonValue::CompareEqual(*Field.Value,*Test)) return;
				}
			++Total;
		};
		if (const auto* H = Obj(Rules,TEXT("history")))
			for (const auto& E : H->Values)
				if (Int(*E.Value->AsObject(),TEXT("seq")) > Cursor) Accept(*E.Value->AsObject());
		// The plan assigns final sequence numbers at commit. Observe the same
		// ordinal for an earlier pending event without changing the shared row.
		int64 Sequence=Int(Rules,TEXT("seq"));
		const auto* Filter=Obj(A,TEXT("filter"));
		for (const auto& E : C.Events)
		{
			if (++Sequence<=Cursor) continue;
			if (Filter && Filter->HasField(TEXT("seq")))
			{
				auto Projected=Clone(*E->AsObject());
				Projected->SetNumberField(TEXT("seq"),Sequence);
				Accept(*Projected);
			}
			else Accept(*E->AsObject());
		}
		C.Output->SetNumberField(TEXT("count"), Total);
		return true;
	}

	// A question runs on an isolated view. It cannot grant anything or publish cues.
	static FValue Ask(FESGContext& C, const FJsonObject& A)
	{
		// Every leaf, including a computed bound or expanded custom question,
		// needs its own grant. A hidden observation cannot invoke its provider.
		if (C.VisibleQuestions)
		{
			const FString Canonical = Json(A);
			if (!C.VisibleQuestions->ContainsByPredicate([&](const FString& Grant)
				{ return Grant.Equals(Canonical, ESearchCase::CaseSensitive); })) return {};
		}
		FString Query = Str(A,TEXT("ask"));
		if (Query == TEXT("rule_fact")) Query = TEXT("rule_read");
		if (Query.StartsWith(TEXT("custom_"), ESearchCase::CaseSensitive)) return Extensions::Question(C, A);
		if (!Extensions::NativeQuestion(Query)) { C.Fail(TEXT("unknown_question")); return {}; }
		FESGContext View;
		if (Query == TEXT("rule_world") || Query == TEXT("rule_now") || Query == TEXT("effect_left") ||
			Query == TEXT("effect_ready") || Query == TEXT("rule_line") || Query == TEXT("progression_rank") ||
			Query == TEXT("director_ready") || Query == TEXT("simulation_next_duty") || Query == TEXT("loot_view") ||
			Query == TEXT("interaction_offers") || Query == TEXT("dialogue_view")) C.bLiveQuestion = true;
		View.VisibleQuestions = C.VisibleQuestions;
		// An allowlisted predicate still needs the provider's viewer projection.
		// Custom predicates and computed bounds reach this same leaf evaluator.
		View.bResolvedIntent = C.bResolvedIntent || C.VisibleQuestions != nullptr;
		View.CallingFeature = C.CallingFeature;
		View.SqlAnswers = C.SqlAnswers;
		View.Authority = C.Authority;
		View.Root = Clone(*C.Root);
		View.Now = C.Now;
		View.Issuer = C.Issuer;
		View.Scope = C.Scope;
		View.Events = C.Events;
		auto Args = Clone(A);
		for (auto Key : {TEXT("at_least"), TEXT("at_most"), TEXT("is"), TEXT("do")}) Args->RemoveField(Key);
		Args->SetStringField(TEXT("do"), Query);
		Args->RemoveField(TEXT("joined"));
		const bool bRead = View.Run(Query,*Args);
		C.bLiveQuestion |= View.bLiveQuestion;
		if (!bRead) return {};
		const auto Field = Str(A,TEXT("field"));
		if (!Field.IsEmpty()) return View.Output->TryGetField(Field);
		for (auto Key : {TEXT("value"),TEXT("count"),TEXT("amount"),TEXT("rank"),TEXT("status"),TEXT("phase")})
			if (auto V = View.Output->TryGetField(Key)) return V;
		return {};
	}

	enum class ETruth { No, Yes, Unknown };
	static ETruth Decide(FESGContext& C, const FValue& V, int32 Depth, int32& Budget)
	{
		if (!V || Depth > 16 || --Budget < 0)
		{
			C.Fail(TEXT("condition_budget"));
			return ETruth::Unknown;
		}
		auto Combine = [&](const TArray<FValue>& Parts, bool All)
		{
			const auto Decides = All ? ETruth::No : ETruth::Yes;
			auto Result = All ? ETruth::Yes : ETruth::No;
			for (const auto& Part : Parts)
			{
				auto Child = Decide(C, Part, Depth + 1, Budget);
				if (Child == Decides || (Child == ETruth::Unknown && Result != Decides)) Result = Child;
			}
			return Result;
		};
		if (V->Type == EJson::Array) return Combine(V->AsArray(),true);
		if (V->Type != EJson::Object) { C.Fail(TEXT("invalid_condition")); return ETruth::Unknown; }
		const auto& O = *V->AsObject();
		if (O.HasField(TEXT("all")) + O.HasField(TEXT("any")) + O.HasField(TEXT("not")) + O.HasField(TEXT("ask")) != 1)
			C.Fail(TEXT("mixed_operator"));
		for (const auto Key : {TEXT("all"),TEXT("any")})
			if (O.HasField(Key))
			{
				if (!O.HasTypedField<EJson::Array>(Key)) C.Fail(TEXT("invalid_list"));
				return Combine(Arr(O,Key),O.HasField(TEXT("all")));
			}
		if (auto N = O.TryGetField(TEXT("not")))
		{
			const auto Child = Decide(C,N,Depth+1,Budget);
			return Child == ETruth::Yes ? ETruth::No : Child == ETruth::No ? ETruth::Yes : Child;
		}
		auto Left = Ask(C,O);
		if (!Left || Left->Type == EJson::Null) return ETruth::Unknown;
		bool Pass = true, Compared = false;
		if (auto Right = O.TryGetField(TEXT("is")))
		{
			Compared = true;
			Pass = false;
			auto Match = [&](const FValue& Item)
			{
				if (Item->Type != Left->Type) C.Fail(TEXT("comparison_type"));
				else Pass |= FJsonValue::CompareEqual(*Left,*Item);
			};
			if (Right->Type == EJson::Array) { for (const auto& Item : Right->AsArray()) Match(Item); }
			else Match(Right);
		}
		double Low = -MAX_dbl, High = MAX_dbl;
		for (const auto Key : {TEXT("at_least"),TEXT("at_most")})
		{
			auto Bound = O.TryGetField(Key);
			if (!Bound) continue;
			Compared = true;
			const auto* Formula = Obj(O, Key);
			if (Formula && (Formula->HasField(TEXT("at_least")) || Formula->HasField(TEXT("at_most")) ||
				Formula->HasField(TEXT("is")) || !OptionalFields(*Formula,EJson::Number,{TEXT("times"),TEXT("plus")})))
			{ C.Fail(TEXT("invalid_formula")); return ETruth::Unknown; }
			if (Formula) Bound = Ask(C,*Formula);
			if (!Bound) return ETruth::Unknown;
			if (Bound->Type != EJson::Number || Left->Type != EJson::Number)
			{ C.Fail(TEXT("comparison_type")); return ETruth::Unknown; }
			double N = Bound->AsNumber();
			if (Formula) N = N * Num(*Formula,TEXT("times"),1) + Num(*Formula,TEXT("plus"));
			if (!FMath::IsFinite(N)) C.Fail(TEXT("overflow"));
			if (FCString::Strcmp(Key,TEXT("at_least")) == 0) Low = N;
			else High = N;
			Pass &= Left->AsNumber() >= Low && Left->AsNumber() <= High;
		}
		if (Low > High) C.Fail(TEXT("invalid_bounds"));
		if (!Compared)
		{
			if (Left->Type != EJson::Boolean) C.Fail(TEXT("missing_comparison"));
			else Pass = Left->AsBool();
		}
		return Pass ? ETruth::Yes : ETruth::No;
	}
	static ETruth Test(FESGContext& C, const FJsonObject& A)
	{
		int32 Budget = 128;
		return Decide(C,A.TryGetField(TEXT("when")),0,Budget);
	}
	static bool EvaluateQuestion(FESGContext& C, const FJsonObject& A)
	{
		auto Answer = Test(C,A);
		C.Output->SetStringField(TEXT("answer"),Answer == ETruth::Yes ? TEXT("true") : Answer == ETruth::No ? TEXT("false") : TEXT("unknown"));
		return C.Error.IsEmpty();
	}
	bool Actions(FESGContext& C, const TArray<FValue>& Steps)
	{
		for (int32 I = 0; I < Steps.Num(); ++I)
		{
			if (!Steps[I] || Steps[I]->Type != EJson::Object) return C.Fail(TEXT("invalid_step"));
			const auto& Step = *Steps[I]->AsObject();
			TGuardValue<int32> At(C.ActiveStep,I+1);
			const bool Branch = Step.HasField(TEXT("when")) && Str(Step,TEXT("do")) != TEXT("rule_evaluate");
			if (!C.Run(Branch ? TEXT("rule_branch") : Str(Step,TEXT("do")),Step))
			{
				if (!C.FailedStep) C.FailedStep = I + 1;
				return false;
			}
		}
		return true;
	}
	static bool Branch(FESGContext& C, const FJsonObject& Step)
	{
		if (!Step.HasTypedField<EJson::Array>(TEXT("then")) || Step.HasField(TEXT("do")) ||
			(Step.HasField(TEXT("else")) && !Step.HasTypedField<EJson::Array>(TEXT("else")))) return C.Fail(TEXT("invalid_branch"));
		auto Decision = Test(C, Step);
		if (Decision == ETruth::Unknown) return C.Fail(TEXT("unknown"));
		return Actions(C, Arr(Step, Decision == ETruth::Yes ? TEXT("then") : TEXT("else")));
	}
	static bool Plan(FESGContext& C, const FJsonObject& P)
	{
		if (P.HasField(TEXT("when")) && Str(P,TEXT("do")) != TEXT("rule_evaluate"))
		{
			auto Decision = Test(C,P);
			if (Decision != ETruth::Yes) return C.Fail(Decision == ETruth::No ? TEXT("condition") : TEXT("unknown"));
		}
		if (P.HasTypedField<EJson::Array>(TEXT("do"))) return Actions(C, Arr(P,TEXT("do")));
		const FString Name = Str(P,TEXT("do"));
		if (Name.IsEmpty() || Name == TEXT("rule_plan")) return C.Fail(TEXT("invalid_plan"));
		return C.Run(Name,P);
	}

	static bool Page(FESGContext& C, const FJsonObject& A)
	{
		const auto& Units = Arr(A,TEXT("units"));
		const FString Stream = Str(A,TEXT("stream")), Source = Str(A,TEXT("source"));
		const int64 After = Int(A,TEXT("after"),-1), Total = Int(A,TEXT("total"),-1);
		if (&A != C.Page || !Id(Stream) || !Id(Source) || After < 0 || Units.IsEmpty() ||
			Units.Num() > 256 || Total < After + Units.Num()) return C.Fail(TEXT("invalid_page"));
		auto& Pages = Ensure(C.State(TEXT("rules")),TEXT("pages"));
		const auto* Prev = Obj(Pages,Stream);
		if (Prev && (Str(*Prev,TEXT("owner")) != C.Issuer || Str(*Prev,TEXT("source")) != Source ||
			Int(*Prev,TEXT("total")) != Total)) return C.Fail(TEXT("stream_conflict"));
		if (After != (Prev ? Int(*Prev,TEXT("through"),-1) : 0)) return C.Fail(TEXT("stale_cursor"));
		for (const auto& Unit : Units)
		{
			if (!Unit || Unit->Type != EJson::Object) return C.Fail(TEXT("invalid_page"));
			if (!C.Run(TEXT("rule_plan"),*Unit->AsObject())) return false;
		}
		const int64 Through = After + Units.Num();
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetStringField(TEXT("owner"),C.Issuer);
		C.Output->SetStringField(TEXT("source"),Source);
		C.Output->SetNumberField(TEXT("total"),Total);
		C.Output->SetNumberField(TEXT("through"),Through);
		C.Output->SetNumberField(TEXT("committed"),Units.Num());
		C.Output->SetBoolField(TEXT("more"),Through < Total);
		Pages.SetObjectField(Stream,Clone(*C.Output));
		return true;
	}

	// Projects issue leases through trusted host plans. A revoked row is a tombstone so
	// an old offer cannot become valid when the same permission is granted again.
	static bool Permission(FESGContext& C, const FJsonObject& A)
	{
		const FString Key=Str(A,TEXT("permit")), Verb=Str(A,TEXT("verb")), Target=Str(A,TEXT("target"));
		const int64 Version=Int(A,TEXT("version")), Revision=Int(A,TEXT("revision"),-1);
		if (!Id(Key) || !Id(Verb) || !Id(Target) || Version<1 || Revision<0) return C.Fail(TEXT("invalid_permission"));
		auto& Grants=Ensure(C.State(TEXT("rules")),TEXT("permissions"));
		const auto* Old=Obj(Grants,Key);
		if (C.Operation == TEXT("rule_permission"))
		{
			if (C.bResolvedIntent) return C.Fail(TEXT("permission_denied"));
			const FString Member=Str(A,TEXT("member"));
			const int64 Until=Int(A,TEXT("until"),-1);
			if (!Id(Member) || !A.HasTypedField<EJson::Boolean>(TEXT("allow")) || Revision>=Exact ||
				!OptionalIntegers(A,{TEXT("until")},0) || (Bool(A,TEXT("allow")) && Until<=C.Now))
				return C.Fail(TEXT("invalid_permission"));
			if (Revision != (Old ? Int(*Old,TEXT("revision"),-1) : 0)) return C.Fail(TEXT("stale_permission"));
			if (Old && (Member != Str(*Old,TEXT("member")) || Target != Str(*Old,TEXT("target")) ||
				Verb != Str(*Old,TEXT("verb")) || Version < Int(*Old,TEXT("version"))))
				return C.Fail(TEXT("permission_conflict"));
			auto Grant=Clone(A);
			Grant->SetNumberField(TEXT("revision"),Revision+1);
			Grants.SetObjectField(Key,Grant);
			C.Output->SetNumberField(TEXT("revision"),Revision+1);
			return true;
		}
		if (!Old || C.Issuer != Str(*Old,TEXT("member")) || Target != Str(*Old,TEXT("target")) ||
			Verb != Str(*Old,TEXT("verb")) || !Bool(*Old,TEXT("allow"))) return C.Fail(TEXT("permission_denied"));
		if (Revision != Int(*Old,TEXT("revision")) || Version != Int(*Old,TEXT("version"))) return C.Fail(TEXT("stale_permission"));
		if (C.Now >= Int(*Old,TEXT("until"))) return C.Fail(TEXT("permission_expired"));
		C.Output->SetBoolField(TEXT("value"),true);
		return true;
	}

	static bool Delivery(FESGContext& C, const FJsonObject& A)
	{
		auto& Box = Ensure(C.State(TEXT("rules")),TEXT("outbox"));
		const FString Key = Str(A,TEXT("delivery")), Op = C.Operation;
		if (!Id(Key)) return C.Fail(TEXT("invalid_delivery"));
		if (Op == TEXT("rule_enqueue"))
		{
			if (Box.HasField(Key) || !Obj(A,TEXT("payload")) || !OptionalFields(A,EJson::Boolean,{TEXT("idempotent")}) ||
				!OptionalIds(A,{TEXT("provider")}) || !OptionalIntegers(A,{TEXT("version")},1) ||
				A.HasField(TEXT("provider")) != A.HasField(TEXT("version")) || A.HasField(TEXT("evidence")))
				return C.Fail(TEXT("invalid_delivery"));
			auto Entry = Clone(A);
			Entry->SetStringField(TEXT("status"),TEXT("pending"));
			Entry->SetNumberField(TEXT("attempt"),0);
			Box.SetObjectField(Key,Entry);
		}
		if (!Box.HasField(Key)) return C.Fail(TEXT("missing_delivery"));
		auto& Entry = Ensure(Box,Key);
		const FString Status = Str(Entry,TEXT("status"));
		const int64 Attempt = Int(Entry,TEXT("attempt"));
		if (Op != TEXT("rule_delivery") && Entry.HasField(TEXT("provider")) &&
			(Str(Entry,TEXT("provider")) != Str(A,TEXT("provider")) || Int(Entry,TEXT("version")) != Int(A,TEXT("version"))))
			return C.Fail(TEXT("provider_mismatch"));
		if (Op == TEXT("rule_dispatch"))
		{
			if (Status != TEXT("pending") && !(Status == TEXT("sending") && Bool(Entry,TEXT("idempotent"))))
				return C.Fail(TEXT("reconcile_first"));
			if (Attempt >= Exact) return C.Fail(TEXT("delivery_limit"));
			Entry.RemoveField(TEXT("evidence"));
			Entry.SetStringField(TEXT("status"),TEXT("sending"));
			Entry.SetNumberField(TEXT("attempt"),Attempt+1);
		}
		if (Op == TEXT("rule_ambiguous"))
		{
			if (Status != TEXT("sending") || Int(A,TEXT("attempt")) != Attempt) return C.Fail(TEXT("stale_delivery"));
			Entry.SetStringField(TEXT("status"),TEXT("unresolved"));
		}
		if (Op == TEXT("rule_reconcile"))
		{
			if ((Status != TEXT("sending") && Status != TEXT("unresolved")) || Int(A,TEXT("attempt")) != Attempt ||
				!A.HasTypedField<EJson::Boolean>(TEXT("delivered"))) return C.Fail(TEXT("stale_delivery"));
			if (Status == TEXT("unresolved") || A.HasField(TEXT("evidence")))
			{
				const FString Evidence=Str(A,TEXT("evidence"));
				if (!Id(Evidence)) return C.Fail(TEXT("missing_evidence"));
				Entry.SetStringField(TEXT("evidence"),Evidence);
			}
			Entry.SetStringField(TEXT("status"),Bool(A,TEXT("delivered")) ? TEXT("sent") : TEXT("pending"));
		}
		C.Output = Clone(Entry);
		return true;
	}
	static bool Emit(FESGContext& C, const FJsonObject& A)
	{
		C.Emit(Str(A,TEXT("event")),A);
		return C.Error.IsEmpty();
	}
}

void RegisterESGEvidence();
void RegisterESGScheduler();
void RegisterESGWorldFacts();
void RegisterESGRules()
{
	RegisterESGEvidence();
	RegisterESGScheduler();
	RegisterESGWorldFacts();
	FESGContext::Register(TEXT("rules"), TEXT("rule_fact"), &ESG::Fact);
	FESGContext::Register(TEXT("rules"), TEXT("rule_read"), &ESG::Fact);
	FESGContext::Register(TEXT("rules"), TEXT("rule_change"), &ESG::Fact);
	FESGContext::Register(TEXT("rules"), TEXT("rule_check"), &ESG::Fact);
	FESGContext::Register(TEXT("rules"), TEXT("rule_group"), &ESG::Group);
	FESGContext::Register(TEXT("rules"), TEXT("rule_count"), &ESG::Count);
	FESGContext::Register(TEXT("rules"), TEXT("rule_plan"), &ESG::Plan);
	FESGContext::Register(TEXT("rules"), TEXT("rule_branch"), &ESG::Branch);
	FESGContext::Register(TEXT("rules"), TEXT("rule_evaluate"), &ESG::EvaluateQuestion);
	FESGContext::Register(TEXT("rules"), TEXT("rule_page"), &ESG::Page);
	FESGContext::Register(TEXT("rules"), TEXT("rule_permission"), &ESG::Permission);
	FESGContext::Register(TEXT("rules"), TEXT("rule_require"), &ESG::Permission);
	FESGContext::Register(TEXT("rules"), TEXT("rule_ambiguous"), &ESG::Delivery);
	FESGContext::Register(TEXT("rules"), TEXT("rule_enqueue"), &ESG::Delivery);
	FESGContext::Register(TEXT("rules"), TEXT("rule_dispatch"), &ESG::Delivery);
	FESGContext::Register(TEXT("rules"), TEXT("rule_reconcile"), &ESG::Delivery);
	FESGContext::Register(TEXT("rules"), TEXT("rule_delivery"), &ESG::Delivery);
	FESGContext::Register(TEXT("rules"), TEXT("rule_emit"), &ESG::Emit);
}
