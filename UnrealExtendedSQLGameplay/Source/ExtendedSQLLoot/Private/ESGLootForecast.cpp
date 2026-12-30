// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGLootShared.h"

namespace ESGLoot
{
constexpr double ConfidenceZ = 1.95996398454;
constexpr int32 MaxTrials = 4096;
constexpr int32 MaxEncounters = 16384;

/** What one entry gave over all trials, or over all runs. */
struct FYield
{
	int64 Hits = 0;
	double Amount = 0, Value = 0, Squares = 0;
};

// Wilson interval of a share. It stays honest near zero and one.
static void Share95(double Hits, double Trials, double& Low, double& High)
{
	const double P = Hits / Trials, Z = ConfidenceZ;
	const double Width = Z * FMath::Sqrt(Trials*P*(1-P) + Z*Z/4), Mid = Trials*P + Z*Z/2;
	Low = (Mid-Width) / (Trials+Z*Z);
	High = (Mid+Width) / (Trials+Z*Z);
}
// Too few hits to trust the number. A result that always comes is not rare.
static bool TooRare(int64 Hits, int64 Trials) { return Hits < 10 && Hits < Trials; }

// Bad luck of one opening, not a mistake in the table.
static bool PassingRefusal(const FString& Reason)
{
	return Reason == TEXT("short_offer") || Reason == TEXT("build_unknown") || Reason == TEXT("incompatible_choices") ||
		Reason == TEXT("impossible_guarantee") || Reason == TEXT("limit");
}

static void Report95(FJsonObject& Out, const FYield& Y, int64 Trials, bool bIndependent)
{
	Out.SetNumberField(TEXT("chance"),double(Y.Hits)/Trials);
	Out.SetNumberField(TEXT("hits"),Y.Hits);
	Out.SetNumberField(TEXT("mean"),Y.Amount/Trials);
	Out.SetNumberField(TEXT("mean_value"),Y.Value/Trials);
	Out.SetBoolField(TEXT("rare"),TooRare(Y.Hits,Trials));
	if (!bIndependent) return;
	double Low, High;
	Share95(Y.Hits,Trials,Low,High);
	Out.SetNumberField(TEXT("low"),Low);
	Out.SetNumberField(TEXT("high"),High);
	const double Mean = Y.Amount/Trials;
	const double Spread = Trials > 1 ? ConfidenceZ * FMath::Sqrt(FMath::Max(0.,(Y.Squares/Trials-Mean*Mean) / (Trials-1))) : 0;
	Out.SetNumberField(TEXT("mean_low"),Mean-Spread);
	Out.SetNumberField(TEXT("mean_high"),Mean+Spread);
}

class FForecast
{
public:
	FForecast(FESGContext& Context, const FJsonObject& Input) : C(Context), A(Input), Entry(Str(Input,TEXT("entry"))),
		bPolicy(Input.HasField(TEXT("prefer")) || Input.HasField(TEXT("pick"))), Grades(MakeShared<FJsonObject>()), Reasons(MakeShared<FJsonObject>())
	{
		for (const auto& V : Arr(A,TEXT("prefer"))) Prefer.Add(V->AsString());
	}

	bool Trials();
	bool Runs();
	bool Replay(int64 Index);

private:
	FESGContext& C;
	const FJsonObject& A;
	const FString Entry;
	const bool bPolicy;
	TArray<FString> Prefer;
	TSharedRef<FJsonObject> Grades, Reasons;
	TMap<FString,FYield> Yields;
	int64 Refused = 0, Empty = 0, Passed = 0;

	/** One kind of encounter with its table and settings. */
	struct FStage
	{
		TSharedRef<FJsonObject> Args;
		const FJsonObject* Table;
		TUniquePtr<FResolver> Resolver;
		int32 Times;
	};

	const FJsonObject* TableOf(const FJsonObject& Args)
	{
		const auto* Catalog = Rows(*C.Root,TEXT("catalog"));
		const bool bNamed = Args.HasField(TEXT("table"));
		const auto* Table = !bNamed ? &Args : Catalog ? Obj(*Catalog,Str(Args,TEXT("table"))) : nullptr;
		FString Reason = TEXT("invalid_forecast");
		if (!Table || (!(bNamed && Table->HasField(TEXT("links"))) && !ValidTable(*Table,!bNamed,Reason))) { C.Fail(Reason); return nullptr; }
		return Table;
	}

	FString Stream() const
	{
		const FString Prefix = Int(A,TEXT("stream_version"),1) == 1 ? FString(TEXT("loot_forecast|")) :
			TEXT("loot_forecast_v2|") + Str(A,TEXT("roll")) + TEXT("|") + Str(A,TEXT("holder"),C.Issuer) + TEXT("|");
		return Prefix + LexToString(Int(A,TEXT("seed"))) + TEXT("|");
	}

	/** A refused opening gives nothing. Anything else means that the forecast itself is impossible. */
	bool Refuse()
	{
		if (!PassingRefusal(C.Error)) return false;
		Reasons->SetNumberField(C.Error,Int(*Reasons,C.Error)+1);
		C.Error.Reset();
		C.FailedStep = 0;
		++Refused;
		return true;
	}

	/** The options that this player takes. Without a policy the forecast speaks of what is offered. */
	TArray<int32> Choice(const FResolver& Roll, int32 Choose, FRandomStream& Taste) const
	{
		TArray<int32> Taken;
		if (!Roll.bChoice || !bPolicy)
		{
			for (int32 I=0; I<Roll.Options.Num(); ++I) Taken.Add(I);
			return Taken;
		}
		auto EntryAt = [&](int32 I) { return Str(*Roll.Options[I]->AsObject(),TEXT("entry")); };
		for (const FString& Name : Prefer)
			for (int32 I=0; I<Roll.Options.Num() && Taken.Num()<Choose; ++I) if (EntryAt(I) == Name && !Taken.Contains(I)) Taken.Add(I);
		const FString Pick = Str(A,TEXT("pick"),TEXT("first"));
		while (Taken.Num() < FMath::Min(Choose,Roll.Options.Num()))
		{
			TArray<int32> Left;
			for (int32 I=0; I<Roll.Options.Num(); ++I) if (!Taken.Contains(I)) Left.Add(I);
			int32 Next = Left[0];
			if (Pick == TEXT("random")) Next = Left[FMath::Min(Left.Num()-1,int32(Taste.GetFraction()*Left.Num()))];
			if (Pick == TEXT("value"))
				for (const int32 I : Left) if (Int(*Roll.Options[I]->AsObject(),TEXT("value")) > Int(*Roll.Options[Next]->AsObject(),TEXT("value"))) Next = I;
			Taken.Add(Next);
		}
		Taken.Sort();
		return Taken;
	}

	/** Add the awards of one opening to the totals of its trial or run. */
	void Collect(const FResolver& Roll, const TArray<int32>& Taken, TMap<FString,FYield>& Sum)
	{
		for (const int32 I : Taken)
		{
			const auto& Option = *Roll.Options[I]->AsObject();
			const FString Name = Str(Option,TEXT("entry"));
			auto& Y = Sum.FindOrAdd(Name);
			++Y.Hits;
			Y.Amount += Int(Option,TEXT("count"));
			Y.Value += Int(Option,TEXT("value"));
			if (Name != Entry || !Option.HasField(TEXT("quality"))) continue;
			const FString Grade = LexToString(Int(Option,TEXT("quality")));
			Grades->SetNumberField(Grade,Int(*Grades,Grade)+1);
		}
	}
	void Close(const TMap<FString,FYield>& Sum)
	{
		for (const auto& Pair : Sum)
		{
			auto& Y = Yields.FindOrAdd(Pair.Key);
			Y.Hits += Pair.Value.Hits > 0;
			Y.Amount += Pair.Value.Amount;
			Y.Value += Pair.Value.Value;
			Y.Squares += Pair.Value.Amount * Pair.Value.Amount;
		}
	}

	void Answer(int64 Count, bool bIndependent, const FJsonObject& Table)
	{
		if (!Entry.IsEmpty()) Report95(*C.Output,Yields.FindRef(Entry),Count,bIndependent);
		else
		{
			// Every entry of the table, also the ones that never came.
			auto Odds = MakeShared<FJsonObject>();
			for (const auto& V : Arr(Table,TEXT("entries"))) Yields.FindOrAdd(Str(*V->AsObject(),TEXT("id")));
			for (const auto& Pair : Yields)
			{
				auto Row = MakeShared<FJsonObject>();
				Report95(*Row,Pair.Value,Count,bIndependent);
				Odds->SetObjectField(Pair.Key,Row);
			}
			C.Output->SetObjectField(TEXT("odds"),Odds);
		}
		C.Output->SetNumberField(TEXT("stream_version"),Int(A,TEXT("stream_version"),1));
		C.Output->SetNumberField(TEXT("seed"),Int(A,TEXT("seed")));
		C.Output->SetNumberField(TEXT("refused"),Refused);
		if (Refused) C.Output->SetObjectField(TEXT("reasons"),Reasons);
		if (!Entry.IsEmpty()) C.Output->SetObjectField(TEXT("grades"),Grades);
	}
};

bool FForecast::Trials()
{
	const auto* Table = TableOf(A);
	if (!Table) return false;
	const int64 Count = Int(A,TEXT("trials"),100), Offset = Int(A,TEXT("offset"));
	const bool bCarry = Bool(A,TEXT("carry"));
	const int32 Choose = int32(Int(A,TEXT("choose")));
	const FString Key = Stream();
	auto Tally = MakeUnique<FLedger>(*C.Root);
	FResolver Roll(C,A,*Tally,Rows(*C.Root,TEXT("catalog")));
	Roll.bTrace = false;
	Roll.bForPlayer = C.bResolvedIntent || C.VisibleQuestions;
	Roll.bChecked = A.HasField(TEXT("table")) && Table->HasField(TEXT("links"));
	for (int64 I=0; I<Count; ++I)
	{
		// Adjacent FRandomStream states would replay the preceding trial's draws one place earlier.
		auto Next = bCarry ? MakeUnique<FLedger>(*Tally) : MakeUnique<FLedger>(*C.Root);
		Roll.Ledger = Next.Get();
		Roll.Begin(int32(World::Draw(Key + LexToString(Offset+I),MAX_uint32)));
		if (!Roll.Run(*Table))
		{
			if (!Refuse()) return false;
			Roll.Ledger = Tally.Get();
			++Empty;
			continue;
		}
		Passed += Roll.bPassed;
		Empty += Roll.Options.IsEmpty();
		FRandomStream Taste(int32(World::Draw(Key + LexToString(Offset+I) + TEXT("|pick"),MAX_uint32)));
		const auto Taken = Choice(Roll,Choose,Taste);
		TMap<FString,FYield> Sum;
		Collect(Roll,Taken,Sum);
		Close(Sum);
		if (!bCarry) continue;
		// Without a policy an offer stays open and keeps what it holds.
		if (!Roll.bChoice || bPolicy)
			for (int32 J=0; J<Roll.Options.Num(); ++J)
				if (!SettleHold(C,*Next,*Roll.Options[J]->AsObject(),Taken.Contains(J),Roll.bChoice)) return false;
		Tally = MoveTemp(Next);
	}
	Answer(Count,!bCarry,*Table);
	C.Output->SetNumberField(TEXT("trials"),Count);
	C.Output->SetNumberField(TEXT("offset"),Offset);
	C.Output->SetNumberField(TEXT("empty_rate"),double(Empty)/Count);
	C.Output->SetNumberField(TEXT("gate_rate"),double(Passed)/Count);
	if (Passed && !Entry.IsEmpty()) C.Output->SetNumberField(TEXT("chance_open"),double(Yields.FindRef(Entry).Hits)/Passed);
	return true;
}

// Independent runs through a declared list of encounters. Counters, and with "pay" also the bag and
// every fact, go from one encounter to the next and start again with the next run.
bool FForecast::Runs()
{
	const auto* Catalog = Rows(*C.Root,TEXT("catalog"));
	const int64 Count = Int(A,TEXT("runs"));
	const bool bPay = Bool(A,TEXT("pay"));
	const int32 Rerolls = int32(Int(A,TEXT("rerolls")));
	const FJsonObject Blank;
	const FLedger Start(Bool(A,TEXT("fresh")) ? Blank : *C.Root);
	FLedger Unused(Blank);
	TArray<TUniquePtr<FStage>> Stages;
	int64 Length = 0;
	auto Add = [&](const FJsonObject* Change)
	{
		auto Args = MakeShared<FJsonObject>(A);
		for (const TCHAR* K : {TEXT("runs"),TEXT("sequence"),TEXT("trials")}) Args->RemoveField(K);
		int64 Times = Int(A,TEXT("trials"),1);
		if (Change)
		{
			static const TSet<FString> Known = {TEXT("times"),TEXT("table"),TEXT("entries"),TEXT("gate"),TEXT("multiplier"),TEXT("picks"),TEXT("max_picks"),TEXT("most_value"),
				TEXT("quality_bias"),TEXT("qualities"),TEXT("by_level"),TEXT("fallback"),TEXT("exact_tier"),TEXT("level"),TEXT("party"),TEXT("fortune"),TEXT("amount_multiplier"),
				TEXT("choose"),TEXT("offer_size"),TEXT("allow_fewer"),TEXT("takes_fewer"),TEXT("preflight"),TEXT("exclude_on"),TEXT("holder"),TEXT("owner"),TEXT("scopes"),TEXT("provider"),TEXT("grant_variant")};
			for (const auto& Pair : Change->Values) if (!Known.Contains(FString(*Pair.Key)) && !FString(*Pair.Key).StartsWith(TEXT("_"))) return C.Fail(TEXT("unknown_field"));
			Times = Int(*Change,TEXT("times"),Change->HasField(TEXT("times")) ? 0 : 1);
			// A step of the sequence that names its own rewards does not inherit the other kind.
			if (Change->HasField(TEXT("table")) || Change->HasField(TEXT("entries")))
				for (const TCHAR* K : {TEXT("table"),TEXT("entries"),TEXT("gate"),TEXT("multiplier"),TEXT("picks"),TEXT("max_picks"),TEXT("most_value"),TEXT("quality_bias"),TEXT("qualities"),TEXT("by_level"),TEXT("fallback")}) Args->RemoveField(K);
			for (const auto& Pair : Change->Values) if (Pair.Key != TEXT("times")) Args->SetField(Pair.Key,Pair.Value);
		}
		if (Args->HasField(TEXT("grant_variant")) && !HostOnly(C)) return false;
		if (Times < 1 || Times > MaxEncounters || !RollSettings(*Args)) return C.Fail(TEXT("invalid_forecast"));
		const auto* Table = TableOf(*Args);
		if (!Table) return false;
		Stages.Add(MakeUnique<FStage>(FStage{Args,Table,MakeUnique<FResolver>(C,*Args,Unused,Catalog),int32(Times)}));
		Stages.Last()->Resolver->bTrace = false;
		Stages.Last()->Resolver->bForPlayer = C.bResolvedIntent || C.VisibleQuestions;
		Stages.Last()->Resolver->bChecked = Args->HasField(TEXT("table")) && Table->HasField(TEXT("links"));
		Length += Times;
		return true;
	};
	if (A.HasField(TEXT("sequence")))
	{
		for (const auto& V : Arr(A,TEXT("sequence"))) if (!World::AsRow(V) || !Add(World::AsRow(V))) return C.Fail(TEXT("invalid_forecast"));
	}
	else if (!Add(nullptr)) return false;
	if (!Length || Length*Count > MaxEncounters) return C.Fail(TEXT("loot_budget"));
	int64 Blocked = 0, Used = 0, Openings = 0;
	TArray<int32> First;
	for (int64 Run=0; Run<Count; ++Run)
	{
		auto Tally = MakeUnique<FLedger>(Start);
		TSharedPtr<FJsonObject> Scene;
		TMap<FString,FYield> Sum;
		int32 Encounter = 0;
		bool bHit = false;
		for (const auto& Stage : Stages)
		{
			auto& Roll = *Stage->Resolver;
			const int32 Choose = int32(Int(*Stage->Args,TEXT("choose")));
			for (int32 Time=0; Time<Stage->Times; ++Time)
			{
				++Encounter;
				++Openings;
				const FString Key = FString::Printf(TEXT("%srun|%lld|%d|"),*Stream(),Int(A,TEXT("offset"))+Run,Encounter);
				FRandomStream Taste(int32(World::Draw(Key + TEXT("pick"),MAX_uint32)));
				Roll.World = Scene.Get();
				if (bPay) Roll.Forget();
				auto Open = [&](int32 Turn)
				{
					auto Next = MakeUnique<FLedger>(*Tally);
					Roll.Ledger = Next.Get();
					Roll.Begin(int32(World::Draw(Key + LexToString(Turn),MAX_uint32)));
					if (!Roll.Run(*Stage->Table)) { Roll.Ledger = Tally.Get(); return false; }
					Tally = MoveTemp(Next);
					return true;
				};
				if (!Open(0)) { if (!Refuse()) return false; ++Empty; continue; }
				auto Wanted = [&] { return Prefer.IsEmpty() || Roll.Options.ContainsByPredicate([&](const auto& V){ return Prefer.Contains(Str(*V->AsObject(),TEXT("entry"))); }); };
				for (int32 Turn=1; Roll.bChoice && Turn<=Rerolls && !Wanted(); ++Turn)
				{
					const FList Before = Roll.Options;
					auto Kept = MakeUnique<FLedger>(*Tally);
					for (const auto& V : Before) SettleHold(C,*Tally,*V->AsObject(),false,true);
					if (!Open(Turn))
					{
						// A replacement that cannot be made leaves the last offer on the table.
						if (!Refuse()) return false;
						Tally = MoveTemp(Kept);
						Roll.Options = Before;
						break;
					}
					++Used;
				}
				Passed += Roll.bPassed;
				Empty += Roll.Options.IsEmpty();
				const auto Taken = Choice(Roll,Choose,Taste);
				if (bPay && Taken.Num())
				{
					FList Steps;
					for (const int32 I : Taken) Steps.Append(Arr(*Roll.Options[I]->AsObject(),TEXT("actions")));
					FString Reason;
					TSharedPtr<FJsonObject> After;
					if (!Trial(C,Scene ? *Scene : *C.Root,Steps,Reason,&After))
					{
						// It waits in the chest with its hold, as in play.
						++Blocked;
						Reasons->SetNumberField(Reason,Int(*Reasons,Reason)+1);
						continue;
					}
					Scene = After;
				}
				for (int32 I=0; I<Roll.Options.Num(); ++I)
					if (!SettleHold(C,*Tally,*Roll.Options[I]->AsObject(),Taken.Contains(I),Roll.bChoice)) return false;
				Collect(Roll,Taken,Sum);
				if (!bHit && Sum.Contains(Entry)) { bHit = true; First.Add(Encounter); }
			}
		}
		Close(Sum);
	}
	Answer(Count,true,*Stages[0]->Table);
	C.Output->SetNumberField(TEXT("runs"),Count);
	C.Output->SetNumberField(TEXT("trials"),Openings);
	C.Output->SetNumberField(TEXT("offset"),Int(A,TEXT("offset")));
	C.Output->SetNumberField(TEXT("empty_rate"),double(Empty)/Openings);
	C.Output->SetNumberField(TEXT("gate_rate"),double(Passed)/Openings);
	C.Output->SetNumberField(TEXT("blocked"),Blocked);
	C.Output->SetNumberField(TEXT("rerolls"),Used);
	if (Blocked) C.Output->SetObjectField(TEXT("reasons"),Reasons);
	if (Entry.IsEmpty()) return true;
	C.Output->SetNumberField(TEXT("without"),Count - First.Num());
	First.Sort();
	double Total = 0;
	for (const int32 I : First) Total += I;
	if (First.Num()) C.Output->SetNumberField(TEXT("first"),Total/First.Num());
	// The encounter by which half, or nine of ten, of all runs had it. Absent when too few ever got it.
	if (First.IsValidIndex(int32((Count-1)/2))) C.Output->SetNumberField(TEXT("first_half"),First[int32((Count-1)/2)]);
	if (First.IsValidIndex(int32((Count*9-1)/10))) C.Output->SetNumberField(TEXT("first_most"),First[int32((Count*9-1)/10)]);
	return true;
}

// Show one trial again with every draw and every exclusion.
bool FForecast::Replay(int64 Index)
{
	const auto* Table = TableOf(A);
	if (!Table) return false;
	FLedger Tally(*C.Root);
	FResolver Roll(C,A,Tally,Rows(*C.Root,TEXT("catalog")));
	Roll.bForPlayer = C.bResolvedIntent || C.VisibleQuestions;
	Roll.bChecked = A.HasField(TEXT("table")) && Table->HasField(TEXT("links"));
	const int32 Start = int32(World::Draw(Stream() + LexToString(Int(A,TEXT("offset"))+Index),MAX_uint32));
	Roll.Begin(Start);
	const bool bDone = Roll.Run(*Table);
	if (!bDone)
	{
		const FString Reason = C.Error;
		if (!Refuse()) return false;
		C.Output->SetStringField(TEXT("reason"),Reason);
	}
	FJsonObject R;
	R.SetArrayField(TEXT("options"),Roll.Options);
	C.Output->SetArrayField(TEXT("options"),PublicOptions(R));
	C.Output->SetArrayField(TEXT("trace"),Roll.Trace);
	C.Output->SetNumberField(TEXT("draws"),Roll.Draws);
	C.Output->SetNumberField(TEXT("start_stream"),Start);
	C.Output->SetNumberField(TEXT("stream"),Roll.Stream.GetCurrentSeed());
	return true;
}

bool Forecast(FESGContext& C, const FJsonObject& Given)
{
	if (Rehearsing(*C.Root)) return C.Fail(TEXT("recursive_reward"));
	if (Given.HasField(TEXT("grant_variant")) && !HostOnly(C)) return false;
	const auto Lucky = WithLuck(C,Given);
	const FJsonObject& A = Lucky ? *Lucky : Given;
	const FString Pick = Str(A,TEXT("pick"),TEXT("first"));
	if (!RollSettings(A) || !OptionalIds(A,{TEXT("table"),TEXT("holder"),TEXT("roll"),TEXT("entry"),TEXT("pick")}) || !OptionalFields(A,EJson::Boolean,{TEXT("carry"),TEXT("pay"),TEXT("fresh")}) ||
		!OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32) || !OptionalIntegers(A,{TEXT("offset"),TEXT("replay")},0,MAX_int32) || !OptionalIntegers(A,{TEXT("trials"),TEXT("runs")},1,MaxTrials) ||
		!OptionalIntegers(A,{TEXT("rerolls")},0,16) || !OptionalFields(A,EJson::Array,{TEXT("sequence")}) || Arr(A,TEXT("sequence")).Num() > 64 || !IdList(A,TEXT("prefer")) ||
		(Pick != TEXT("first") && Pick != TEXT("random") && Pick != TEXT("value"))) return C.Fail(TEXT("invalid_forecast"));
	const bool bRuns = A.HasField(TEXT("runs"));
	if (!bRuns) for (const TCHAR* K : {TEXT("sequence"),TEXT("pay"),TEXT("fresh"),TEXT("rerolls")}) if (A.HasField(K)) return C.Fail(TEXT("invalid_forecast"));
	if (bRuns && A.HasField(TEXT("carry"))) return C.Fail(TEXT("invalid_forecast"));
	FForecast Work(C,A);
	if (A.HasField(TEXT("replay")) && bRuns) return C.Fail(TEXT("invalid_forecast"));
	if (!(A.HasField(TEXT("replay")) ? Work.Replay(Int(A,TEXT("replay"))) : bRuns ? Work.Runs() : Work.Trials())) return false;
	// A player learns how likely something is, and not why something is left out.
	if (C.bResolvedIntent || C.VisibleQuestions)
		for (const TCHAR* K : {TEXT("trace"),TEXT("draws"),TEXT("start_stream"),TEXT("stream"),TEXT("reason"),TEXT("reasons")}) C.Output->RemoveField(K);
	return true;
}
}
