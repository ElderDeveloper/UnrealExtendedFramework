// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGRetention.h"
#include "ESGOpening.h"
#include "ESGStorage.h"
#include "ESGPlan.h"
#include "ESGTriggers.h"
#include "ESGValidation.h"

namespace ESG::Travel
{
	void Prune(FESGContext& C, int64 Before, Retention::FBudget& Budget);
	bool Carries(const FJsonObject& Root, const FString& CharacterAndClaim);
}

namespace ESG::Retention
{
	static TMap<FString,FPrune>& Providers()
	{
		static TMap<FString,FPrune> All;
		return All;
	}
	bool Register(const FString& Feature, FPrune Prune)
	{
		check(IsInGameThread());
		if (!Id(Feature) || !Prune || Providers().Contains(Feature)) return false;
		Providers().Add(Feature,Prune);
		return true;
	}
	void Unregister(const FString& Feature) { Providers().Remove(Feature); }

	static void DropRows(FESGContext& C, const FString& Feature, const TCHAR* Family, FBudget& Budget,
		TFunctionRef<bool(const FString&,const FJsonValue&)> Closed)
	{
		const auto* Module = Obj(*C.Root,Feature);
		const auto* Rows = Module ? Obj(*Module,Family) : nullptr;
		if (!Rows) return;
		TArray<FString> Old;
		for (const auto& Pair : Rows->Values)
			if (Closed(FString(*Pair.Key),*Pair.Value)) Old.Add(FString(*Pair.Key));
		if (Old.IsEmpty()) return;
		if (Budget.Left <= 0) { Budget.bMore = true; return; }
		Old.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		if (Old.Num() > Budget.Left) { Old.SetNum(Budget.Left); Budget.bMore = true; }
		auto& Family_ = Ensure(C.State(Feature),Family);
		for (const FString& Key : Old) Family_.RemoveField(Key);
		Budget.Left -= Old.Num();
		Budget.Removed.FindOrAdd(Feature + TEXT("/") + Family) += Old.Num();
	}
	void Drop(FESGContext& C, const FString& Feature, const TCHAR* Family, FBudget& Budget,
		TFunctionRef<bool(const FString&,const FJsonObject&)> Closed)
	{
		DropRows(C,Feature,Family,Budget,[&](const FString& Key, const FJsonValue& Row) { return Row.Type == EJson::Object && Closed(Key,*Row.AsObject()); });
	}

	bool Ended(const FJsonObject& Row, int64 Before, const TCHAR* Field)
	{
		const int64 At = Int(Row,Field,-1);
		return At >= 0 && At < Before;
	}

	// Rules keeps what still protects a decision: open work, unpaid debts, live leases and every definition.
	static void PruneRules(FESGContext& C, int64 Before, FBudget& Budget)
	{
		static const FString Rules(TEXT("rules"));
		const auto* First = Obj(*C.Root,Rules);
		if (!First) return;
		// The first release kept no time with the things that it had finished. They count as ended when the first cleaning finds them.
		const int64 Found = Int(*First,TEXT("undated"),-1);
		TSet<FString> Open;
		if (const auto* Jobs = Obj(*First,TEXT("jobs"))) for (const auto& Pair : Jobs->Values) Open.Add(FString(*Pair.Key));
		bool bUndated = false;
		auto Over = [&](const FJsonObject& Row, const TCHAR* Field, bool bFinished)
		{
			if (Row.HasField(Field)) return Ended(Row,Before,Field);
			bUndated |= bFinished;
			return bFinished && Found >= 0 && Found < Before;
		};
		Drop(C,Rules,TEXT("quotes"),Budget,[&](const FString&, const FJsonObject& Row) { return Over(Row,TEXT("closed_at"),Row.HasField(TEXT("closed"))); });
		Drop(C,Rules,TEXT("debts"),Budget,[&](const FString&, const FJsonObject& Row) { return Over(Row,TEXT("closed_at"),Int(Row,TEXT("balance"),1) <= 0); });
		Drop(C,Rules,TEXT("outbox"),Budget,[&](const FString&, const FJsonObject& Row) { return Over(Row,TEXT("closed_at"),Str(Row,TEXT("status")) == TEXT("sent")); });
		Drop(C,Rules,TEXT("pages"),Budget,[&](const FString&, const FJsonObject& Row) { return Over(Row,TEXT("closed_at"),!Bool(Row,TEXT("more"),true)); });
		Drop(C,Rules,TEXT("allocations"),Budget,[&](const FString&, const FJsonObject& Row) { return Over(Row,TEXT("at"),true); });
		// There it was a number, also for a job that is still open.
		DropRows(C,Rules,TEXT("job_generations"),Budget,[&](const FString& Key, const FJsonValue& Row)
		{
			const FJsonObject Bare;
			return Over(Row.Type == EJson::Object ? *Row.AsObject() : Bare,TEXT("closed_at"),Row.Type == EJson::Number && !Open.Contains(Key));
		});
		// A paid claim stays as long as its character carries it from journey to journey, or it would be paid again.
		Drop(C,Rules,TEXT("transfer_claims"),Budget,[&](const FString& Key, const FJsonObject& Row) { return Ended(Row,Before,TEXT("settled_at")) && !Travel::Carries(*C.Root,Key); });
		Drop(C,Rules,TEXT("rosters"),Budget,[&](const FString&, const FJsonObject& Row) { return Ended(Row,Before); });
		Triggers::Prune(C,Before,Budget);
		Travel::Prune(C,Before,Budget);
		// An expired lease can never pass again. Forgetting it lets the host reuse the name from revision zero.
		Drop(C,Rules,TEXT("permissions"),Budget,[&](const FString&, const FJsonObject& Row) { return Ended(Row,Before,TEXT("until")) || Ended(Row,Before); });
		const auto* State = Obj(*C.Root,Rules);
		const auto* Jobs = State ? Obj(*State,TEXT("jobs")) : nullptr;
		Drop(C,Rules,TEXT("lines"),Budget,[&](const FString& Key, const FJsonObject& Row)
		{
			// A line that nobody has defined comes back with its next job.
			if (Bool(Row,TEXT("paused")) || Bool(Row,TEXT("declared"))) return false;
			if (Jobs)
				for (const auto& Pair : Jobs->Values)
					if (Str(*Pair.Value->AsObject(),TEXT("line")) == Key) return false;
			return Over(Row,TEXT("used_at"),true);
		});
		if (bUndated && Found < 0) C.State(Rules).SetNumberField(TEXT("undated"),C.Now);
		else if (!bUndated && Found >= 0 && !Budget.bMore) C.State(Rules).RemoveField(TEXT("undated"));
	}

	static bool Prune(FESGContext& C, const FJsonObject& A)
	{
		const int64 Before = Int(A,TEXT("before"),-1), Limit = Int(A,TEXT("limit"),256);
		const FString Only = Str(A,TEXT("feature"));
		if (C.bResolvedIntent || C.CallingFeature != TEXT("rules")) return C.Fail(TEXT("host_only"));
		if (Before < 0 || Before > C.Now || Limit < 1 || Limit > 1024 || !OptionalIds(A,{TEXT("feature")}) || !OptionalIntegers(A,{TEXT("limit")},1,1024) ||
			(!Only.IsEmpty() && !Providers().Contains(Only))) return C.Fail(TEXT("invalid_prune"));
		FBudget Budget;
		Budget.Left = int32(Limit);
		TArray<FString> Names;
		Providers().GenerateKeyArray(Names);
		Names.Sort();
		for (const FString& Name : Names)
		{
			// The rows of a feature that has not opened yet may still be those of an earlier release.
			if ((!Only.IsEmpty() && Name != Only) || !Opening::HasOpened(*C.Root,Name)) continue;
			if (Budget.Left <= 0) { Budget.bMore = true; break; }
			Providers()[Name](C,Before,Budget);
			if (!C.Error.IsEmpty()) return false;
		}
		auto Removed = MakeShared<FJsonObject>();
		int64 Total = 0;
		for (const auto& Pair : Budget.Removed) { Removed->SetNumberField(Pair.Key,Pair.Value); Total += Pair.Value; }
		C.Output = MakeShared<FJsonObject>();
		C.Output->SetNumberField(TEXT("count"),Total);
		C.Output->SetBoolField(TEXT("more"),Budget.bMore);
		C.Output->SetObjectField(TEXT("removed"),Removed);
		if (Total) C.Emit(TEXT("records_pruned"),*C.Output);
		return true;
	}

	// Who still needs old events. A scope keeps an event until every reader has passed it, and refuses new ones
	// with reader_behind when that would keep too many. Then this names the reader that stands still.
	static bool Readers(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* All = Rules ? Obj(*Rules,TEXT("readers")) : nullptr;
		const int64 Latest = Rules ? Int(*Rules,TEXT("seq")) : 0;
		auto Rows = MakeShared<FJsonObject>();
		int64 Behind = 0;
		if (All)
			for (const auto& Pair : All->Values)
			{
				const int64 Through = Int(*All,FString(*Pair.Key));
				auto Row = MakeShared<FJsonObject>();
				Row->SetNumberField(TEXT("through"),Through);
				Row->SetNumberField(TEXT("behind"),Latest-Through);
				Rows->SetObjectField(Pair.Key,Row);
				Behind = FMath::Max(Behind,Latest-Through);
			}
		C.Output->SetNumberField(TEXT("value"),Behind);
		C.Output->SetNumberField(TEXT("latest"),Latest);
		C.Output->SetNumberField(TEXT("oldest"),Rules ? Int(*Rules,TEXT("trimmed"),FMath::Max<int64>(0,Latest-512))+1 : 1);
		C.Output->SetObjectField(TEXT("readers"),Rows);
		return true;
	}
	/** The decision of an operator. The feature of a dropped reader starts at the present and has missed what lies between. */
	static bool DropReader(FESGContext& C, const FJsonObject& A)
	{
		const FString Name = Str(A,TEXT("reader"));
		if (C.bResolvedIntent || C.CallingFeature != TEXT("rules")) return C.Fail(TEXT("host_only"));
		const auto* Rules = Obj(*C.Root,TEXT("rules"));
		const auto* All = Rules ? Obj(*Rules,TEXT("readers")) : nullptr;
		if (!All || !All->HasField(Name)) return C.Fail(TEXT("missing_reader"));
		if (A.HasField(TEXT("through")) && Int(A,TEXT("through"),-1) != Int(*All,Name)) return C.Fail(TEXT("stale_reader"));
		C.Output->SetNumberField(TEXT("missed"),Int(*Rules,TEXT("seq"))-Int(*All,Name));
		Ensure(C.State(TEXT("rules")),TEXT("readers")).RemoveField(Name);
		auto Event = MakeShared<FJsonObject>();
		Event->SetStringField(TEXT("reader"),Name);
		Event->SetNumberField(TEXT("missed"),Int(*C.Output,TEXT("missed")));
		C.EmitOwned(TEXT("reader_dropped"),Event);
		return true;
	}

	// Rows of a scope by feature and family. A host can warn long before the limit of its profile.
	static bool Usage(FESGContext& C, const FJsonObject& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("host_only"));
		auto Families = MakeShared<FJsonObject>();
		int64 Total = 1;
		for (const auto& Module : C.Root->Values)
		{
			++Total;
			for (const auto& Family : Module.Value->AsObject()->Values)
			{
				if (Family.Value->Type != EJson::Object) continue;
				int64 Rows = 0;
				const bool bFacts = Module.Key == TEXT("rules") && Family.Key == TEXT("facts"), bOwners = Module.Key == TEXT("attributes") && Family.Key == TEXT("owners");
				if (!bFacts && !bOwners) Rows = Family.Value->AsObject()->Values.Num();
				else
					for (const auto& Row : Family.Value->AsObject()->Values)
					{
						const auto& Holder = *Row.Value->AsObject();
						if (bFacts) { Rows += Holder.Values.Num(); continue; }
						++Rows;
						for (const TCHAR* Part : {TEXT("attributes"),TEXT("sources")}) if (const auto* Parts = Obj(Holder,Part)) Rows += Parts->Values.Num();
					}
				if (Rows) Families->SetNumberField(FString(*Module.Key) + TEXT("/") + FString(*Family.Key),Rows);
				Total += Rows;
			}
		}
		C.Output->SetNumberField(TEXT("value"),Total);
		C.Output->SetNumberField(TEXT("limit"),C.RowLimit);
		C.Output->SetNumberField(TEXT("bytes"),double(Storage::Measure(*C.Root)));
		C.Output->SetNumberField(TEXT("byte_limit"),double(C.ByteLimit));
		C.Output->SetObjectField(TEXT("families"),Families);
		return true;
	}
}

void RegisterESGRetention()
{
	ESG::Retention::Register(TEXT("rules"),&ESG::Retention::PruneRules);
	FESGContext::Register(TEXT("rules"),TEXT("rule_prune"),&ESG::Retention::Prune, TEXT("before:int limit:count? feature:id? > count:int more:bool removed:object"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_readers"),&ESG::Retention::Readers, TEXT("ask > value:int latest:int oldest:int readers:object"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_reader_drop"),&ESG::Retention::DropReader, TEXT("reader:text through:int? > missed:int"));
	FESGContext::Register(TEXT("rules"),TEXT("rule_usage"),&ESG::Retention::Usage, TEXT("ask > value:int limit:int bytes:int byte_limit:int families:object"));
}
