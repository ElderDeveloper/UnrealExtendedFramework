// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGOpening.h"
#include "ESGContentInstall.h"
#include "ESGPlan.h"
#include "ESGValidation.h"

namespace ESG { bool HasProvider(const FString& Owner); }
namespace ESG::Opening
{
	static constexpr int32 MaxProblems = 64;
	// Pieces of work of one feature. More than any scope has rows, several times over.
	static constexpr int64 MaxWork = 65536;

	static TMap<FString,FOpen>& Providers()
	{
		static TMap<FString,FOpen> All;
		return All;
	}
	bool Register(const FString& Feature, FOpen Open)
	{
		check(IsInGameThread());
		if (!Id(Feature) || !Open || Providers().Contains(Feature)) return false;
		Providers().Add(Feature,Open);
		return true;
	}
	void Unregister(const FString& Feature) { Providers().Remove(Feature); }

	TArray<FString> InOrder(TArray<FString> Features)
	{
		static const TArray<FString> Known = {TEXT("content"),TEXT("rules"),TEXT("attributes"),TEXT("items"),TEXT("effects"),TEXT("dynamic_actions"),TEXT("progression"),
			TEXT("quests"),TEXT("loot"),TEXT("dialogue"),TEXT("interactions"),TEXT("director"),TEXT("scenarios"),TEXT("simulation")};
		Features.Sort([](const FString& L, const FString& R)
		{
			const uint32 A = uint32(Known.IndexOfByKey(L)), B = uint32(Known.IndexOfByKey(R));
			return A != B ? A < B : L < R;
		});
		return Features;
	}
	// A feature finds the ones that it reads already repaired, and the definitions of the editor installed.
	static TArray<FString> Order(const FESGContext& C)
	{
		TArray<FString> Names;
		Providers().GenerateKeyArray(Names);
		if (!Content::For(C)) Names.Remove(TEXT("content"));
		return InOrder(MoveTemp(Names));
	}

	static const FJsonObject* Current(const FJsonObject& Root)
	{
		const auto* Rules = Obj(Root,TEXT("rules"));
		const auto* Rows = Rules ? Obj(*Rules,TEXT("sessions")) : nullptr;
		return Rows ? Obj(*Rows,TEXT("current")) : nullptr;
	}
	bool IsReady(const FJsonObject& Root)
	{
		const auto* Row = Current(Root);
		return !Row || Str(*Row,TEXT("status")) != TEXT("opening");
	}
	bool RunsWhileOpening(const FString& Action) { return Action == TEXT("rule_open") || Action == TEXT("rule_prune") || Action == TEXT("rule_usage"); }
	bool MakesRoom(const FJsonObject& Plan)
	{
		const FString Action = Str(Plan,TEXT("do"));
		return Action == TEXT("rule_prune") || (Action == TEXT("rule_open") && (Plan.HasField(TEXT("give_up")) || Int(Plan,TEXT("limit"),32) == 0));
	}
	static bool IsDone(const FJsonObject& Row, const FString& Feature)
	{
		return Arr(Row,TEXT("done")).ContainsByPredicate([&](const auto& V) { return V->AsString() == Feature; });
	}
	bool HasOpened(const FJsonObject& Root, const FString& Feature)
	{
		const auto* Row = Current(Root);
		return IsReady(Root) || !Providers().Contains(Feature) || IsDone(*Row,Feature);
	}
	FString Session(const FESGContext& C)
	{
		const auto* Row = Current(*C.Root);
		return Row ? Str(*Row,TEXT("session")) : FString();
	}
	FString Host(const FESGContext& C)
	{
		const auto* Row = Current(*C.Root);
		return Row ? Str(*Row,TEXT("host"),Str(*Row,TEXT("session"))) : FString();
	}
	bool IsNewHost(const FESGContext& C)
	{
		const auto* Row = Current(*C.Root);
		return !Row || Bool(*Row,TEXT("new_host"));
	}
	static FJsonObject& Mutable(FESGContext& C) { return Ensure(Ensure(C.State(TEXT("rules")),TEXT("sessions")),TEXT("current")); }

	void Report(FESGContext& C, const FString& Record, const FString& Reason)
	{
		auto& Row = Mutable(C);
		auto Problems = Arr(Row,TEXT("problems"));
		Row.SetNumberField(TEXT("problem_count"),Int(Row,TEXT("problem_count"))+1);
		if (Problems.Num() >= MaxProblems) return;
		auto Problem = MakeShared<FJsonObject>();
		Problem->SetStringField(TEXT("feature"),Str(Row,TEXT("feature")));
		Problem->SetStringField(TEXT("record"),Record.Left(256));
		Problem->SetStringField(TEXT("reason"),Reason.Left(128));
		Problems.Add(MakeShared<FJsonValueObject>(Problem));
		Row.SetArrayField(TEXT("problems"),Problems);
	}

	// Rows of a feature that this build does not have stay as they are. Its event readers must not hold back the
	// others, and somebody should know that the save holds more than the game can show.
	static void ReportMissing(FESGContext& C)
	{
		TSet<FString> Missing;
		for (const auto& Module : C.Root->Values)
			if (Obj(*C.Root,FString(*Module.Key)) && !Obj(*C.Root,FString(*Module.Key))->Values.IsEmpty() && !HasProvider(FString(*Module.Key))) Missing.Add(FString(*Module.Key));
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		TArray<FString> Idle;
		if (const auto* Readers = Rules ? Obj(*Rules,TEXT("readers")) : nullptr)
			for (const auto& Pair : Readers->Values)
			{
				// "feature/name". Earlier saves name the reader of a quest by its run, without the feature. A name that
				// tells nothing stays, and rule_readers shows it.
				FString Owner;
				if (!FString(*Pair.Key).Split(TEXT("/"),&Owner,nullptr) && FString(*Pair.Key).StartsWith(TEXT("quest_"),ESearchCase::CaseSensitive)) Owner = TEXT("quests");
				if (Owner.IsEmpty() || Owner == TEXT("trigger") || HasProvider(Owner)) continue;
				Idle.Add(FString(*Pair.Key));
				Missing.Add(Owner);
			}
		for (const FString& Reader : Idle) Ensure(C.State(TEXT("rules")),TEXT("readers")).RemoveField(Reader);
		TArray<FString> Names = Missing.Array();
		Names.Sort();
		for (const FString& Name : Names)
		{
			Mutable(C).SetStringField(TEXT("feature"),Name);
			Report(C,Name,TEXT("feature_missing"));
		}
	}

	/** Whether a feature has changed any rows since then. What it reports does not count. */
	static bool Wrote(const FJsonObject& Before, const FJsonObject& Now)
	{
		for (const auto& Pair : Now.Values) if (Pair.Key != TEXT("rules") && Before.TryGetField(Pair.Key) != Pair.Value) return true;
		return false;
	}

	static bool Open(FESGContext& C, const FJsonObject& A)
	{
		const FString Name = Str(A,TEXT("session")), Catalog = Str(A,TEXT("catalog")), Holder = Str(A,TEXT("host"),Name), GiveUp = Str(A,TEXT("give_up"));
		const int64 Limit = Int(A,TEXT("limit"),32);
		if (C.bResolvedIntent || C.VisibleQuestions || C.CallingFeature != TEXT("rules")) return C.Fail(TEXT("host_only"));
		if (!Id(Name) || !Id(Holder) || !OptionalIds(A,{TEXT("give_up")}) || !OptionalIntegers(A,{TEXT("limit")},0,128) || Catalog.Len() > 128) return C.Fail(TEXT("invalid_session"));
		if (const auto Db = C.Authority.Pin(); Db && !Content::IsRead(*Db))
		{
			// Without the definitions of its catalog the scope would open as if the game had none.
			Content::Load(Db.ToSharedRef(),[](const FString&) {});
			return C.Fail(TEXT("content_first"));
		}
		const auto* Known = Current(*C.Root);
		if (!Known || Str(*Known,TEXT("session")) != Name)
		{
			// Another session never finishes the pages of an earlier one. Each feature looks at its rows again.
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("session"),Name);
			Row->SetStringField(TEXT("host"),Holder);
			// An opening that was cut off has not told every feature yet that the players of before are gone.
			Row->SetBoolField(TEXT("new_host"),!Known || Str(*Known,TEXT("host"),Str(*Known,TEXT("session"))) != Holder ||
				(Str(*Known,TEXT("status")) == TEXT("opening") && Bool(*Known,TEXT("new_host"))));
			Row->SetStringField(TEXT("status"),TEXT("opening"));
			Row->SetNumberField(TEXT("opened_at"),C.Now);
			Row->SetArrayField(TEXT("done"),{});
			// The host names the definitions that it installed before. A feature can compare them with its last ones.
			Row->SetStringField(TEXT("catalog"),A.HasField(TEXT("catalog")) || !Known ? Catalog : Str(*Known,TEXT("catalog")));
			// An opening that was cut off has not adopted its catalog. The save was last played with the one before it.
			Row->SetStringField(TEXT("previous"),!Known ? FString() : Str(*Known,Str(*Known,TEXT("status")) == TEXT("opening") ? TEXT("previous") : TEXT("catalog")));
			Ensure(C.State(TEXT("rules")),TEXT("sessions")).SetObjectField(TEXT("current"),Row);
			ReportMissing(C);
		}
		int64 Budget = Limit;
		bool bMore = false;
		if (!IsReady(*C.Root))
		{
			for (const FString& Feature : Order(C))
			{
				if (IsDone(*Current(*C.Root),Feature)) continue;
				// A page without any work begins the session and ends for everybody who has nothing to do.
				if (Budget <= 0 && Limit > 0) { bMore = true; break; }
				if (Str(*Current(*C.Root),TEXT("feature")) != Feature)
				{
					Mutable(C).SetStringField(TEXT("feature"),Feature);
					Mutable(C).SetNumberField(TEXT("work"),0);
				}
				TGuardValue<FString> Module(C.Module,Feature);
				bool bLeft = false, bGivenUp = false;
				FString Refusal;
				const int64 Before = Budget;
				// A feature that cannot open must not lock the world. Its reason is part of the report.
				if (!C.Attempt([&]
				{
					const FJsonObject Start(*C.Root);
					Providers()[Feature](C,Budget,bLeft);
					// The last page did not fit, however small it was. This is the feature that wanted it.
					bGivenUp = !GiveUp.IsEmpty() && C.Error.IsEmpty() && (bLeft || Budget < Before || Wrote(Start,*C.Root));
					return bGivenUp ? C.Fail(GiveUp) : C.Error.IsEmpty();
				},Refusal))
				{
					// Nothing of it was kept, so it has used nothing. Behind other work it gets a page of its own.
					Budget = Before;
					if (Before < Limit && IsNotNow(Refusal,false)) { bMore = true; break; }
					Report(C,Feature,Refusal);
					bLeft = false;
				}
				if (bLeft)
				{
					// A page that did nothing counts as well. Work without an end would keep everybody out.
					const int64 Work = Int(*Current(*C.Root),TEXT("work")) + FMath::Max<int64>(1,Before - Budget);
					Mutable(C).SetNumberField(TEXT("work"),Work);
					if (Work < MaxWork) { bMore = true; break; }
					Report(C,Feature,TEXT("no_end"));
				}
				auto Finished = Arr(*Current(*C.Root),TEXT("done"));
				Finished.Add(MakeShared<FJsonValueString>(Feature));
				Mutable(C).SetArrayField(TEXT("done"),Finished);
				// The page after it starts with the full budget and, so far, without a reason to give anything up.
				if (bGivenUp) { bMore = Order(C).ContainsByPredicate([&](const FString& Other) { return !IsDone(*Current(*C.Root),Other); }); break; }
			}
			auto& Row = Mutable(C);
			Row.SetNumberField(TEXT("pages"),Int(Row,TEXT("pages"))+1);
			if (!bMore)
			{
				Row.SetStringField(TEXT("status"),TEXT("open"));
				Row.RemoveField(TEXT("feature"));
				Row.RemoveField(TEXT("work"));
				C.Emit(TEXT("world_opened"),Row);
			}
		}
		C.Output = Clone(*Current(*C.Root));
		C.Output->RemoveField(TEXT("work"));
		C.Output->SetBoolField(TEXT("more"),bMore);
		if (!bMore) Content::Describe(C,*C.Output);
		return C.Error.IsEmpty();
	}
}

void RegisterESGOpening()
{
	FESGContext::Register(TEXT("rules"),TEXT("rule_open"),&ESG::Opening::Open, TEXT("session:id host:id? catalog:text? limit:int? give_up:id? > session:id host:id new_host:bool status:id more:bool done:ids opened_at:int catalog:text previous:text feature:id? pages:int? problems:array? problem_count:int? content:object?"));
	ESG::Opening::Register(TEXT("content"),&ESG::Content::Open);
}
