// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemStore.h"
#include "ESGItemPolicies.h"

namespace ESG::Items
{
	static TMap<FString,FMixField>& Mixings()
	{
		static TMap<FString,FMixField> All;
		return All;
	}
	bool RegisterMixing(const FString& Name, FMixField Mix)
	{
		check(IsInGameThread());
		if (!Mix || !Id(Name) || !Name.StartsWith(TEXT("custom_")) || Mixings().Contains(Name)) return false;
		Mixings().Add(Name,Mix);
		return true;
	}
	void UnregisterMixing(const FString& Name) { Mixings().Remove(Name); }
}

namespace ESGItems
{
// ---- Lots

int64 LotCost(const FJsonObject& Lot, TMap<FString,int64>* Parts)
{
	const int64 Start = Int(Lot,TEXT("start")), End = Int(Lot,TEXT("end")), Units = FMath::Max<int64>(Int(Lot,TEXT("units")),1);
	if (const auto* Inputs = Obj(Lot,TEXT("parts")))
	{
		int64 Total = 0;
		for (const auto& Part : Inputs->Values)
		{
			const int64 Amount = Int(*Inputs,FString(*Part.Key)), Here = Share(Amount,End,Units) - Share(Amount,Start,Units);
			if (Parts) Parts->FindOrAdd(FString(*Part.Key)) += Here;
			Total += Here;
		}
		return Total;
	}
	const int64 Amount = Int(Lot,TEXT("cost"),-1);
	return Amount < 0 ? -1 : Share(Amount,End,Units) - Share(Amount,Start,Units);
}

int64 LotDue(const FJsonObject& Stack, const FJsonObject& Lot) { return Int(Lot,TEXT("expires"),Int(Stack,TEXT("expires"),Never)); }

FList Cut(FJsonObject& Stack, int64 Count, int64 Skip)
{
	FList Taken, Kept;
	auto Slice = [](const TSharedPtr<FJsonValue>& V, int64 First, int64 Last, FList& Out)
	{
		if (First >= Last) return;
		const auto& Lot = *V->AsObject();
		const FRow Piece = First == Int(Lot,TEXT("start")) && Last == Int(Lot,TEXT("end")) ? V->AsObject().ToSharedRef() : Clone(Lot);
		if (First) Piece->SetNumberField(TEXT("start"),First);
		else Piece->RemoveField(TEXT("start"));
		Piece->SetNumberField(TEXT("end"),Last);
		Out.Add(Value(Piece));
	};
	for (const auto& V : Arr(Stack,TEXT("lots")))
	{
		const auto& Lot = *V->AsObject();
		const int64 Start = Int(Lot,TEXT("start")), End = Int(Lot,TEXT("end"));
		const int64 From = FMath::Min(End,Start + Skip), Until = FMath::Min(End,From + Count);
		if (From == Start && Until == Start) { Kept.Add(V); continue; }
		Slice(V,Start,From,Kept);
		Slice(V,From,Until,Taken);
		Slice(V,Until,End,Kept);
		Skip -= From - Start;
		Count -= Until - From;
	}
	Stack.SetArrayField(TEXT("lots"),Kept);
	return Taken;
}

int64 Overdue(const FJsonObject& Stack, int64 Now)
{
	if (Int(Stack,TEXT("expires"),Never) > Now) return 0;
	int64 Units = 0;
	for (const auto& V : Arr(Stack,TEXT("lots")))
		if (LotDue(Stack,*V->AsObject()) <= Now) Units += LotUnits(*V->AsObject());
	return Units;
}

int64 Deadline(const FJsonObject& D, int64 Start)
{
	// A step lets things that were picked at nearly the same time share one deadline. Never earlier than promised.
	const int64 Step = Int(D,TEXT("lasts_step"),1), Due = Start + Int(D,TEXT("lasts"));
	return (Due + Step - 1) / Step * Step;
}

/** Write the deadline of every lot down before it meets others. */
static void SpellOut(FJsonObject& Stack)
{
	if (!Stack.HasField(TEXT("expires"))) return;
	for (const auto& V : Arr(Stack,TEXT("lots")))
		if (auto& Lot = *V->AsObject(); !Lot.HasField(TEXT("expires"))) Lot.SetNumberField(TEXT("expires"),Int(Stack,TEXT("expires")));
}

void Refresh(const FJsonObject& D, FJsonObject& S)
{
	FList Lots = Arr(S,TEXT("lots"));
	if (S.HasField(TEXT("expires")) && Lots.Num())
	{
		int64 First = Never, Last = 0;
		for (const auto& V : Lots)
		{
			const int64 Due = LotDue(S,*V->AsObject());
			First = FMath::Min(First,Due);
			Last = FMath::Max(Last,Due);
		}
		if (First == Last) for (const auto& V : Lots) V->AsObject()->RemoveField(TEXT("expires"));
		else
		{
			SpellOut(S);
			// The first to spoil is the first to be used.
			Lots.StableSort([](const auto& L, const auto& R) { return Int(*L->AsObject(),TEXT("expires")) < Int(*R->AsObject(),TEXT("expires")); });
			S.SetArrayField(TEXT("lots"),Lots);
		}
		S.SetNumberField(TEXT("expires"),First);
	}
	if (const auto* Fields = FieldsOf(D))
		for (const auto& Field : Fields->Values)
		{
			if (Mixing(D,FString(*Field.Key)) != TEXT("origin")) continue;
			// The stack shows such a field while all its copies agree.
			TSharedPtr<FJsonValue> Common;
			bool bAgree = Lots.Num() > 0;
			for (const auto& V : Lots)
			{
				const auto* Own = Obj(*V->AsObject(),TEXT("state"));
				const auto Here = Own ? Own->TryGetField(Field.Key) : TSharedPtr<FJsonValue>();
				if (!Here || (Common && !Same(*Common,*Here))) { bAgree = false; break; }
				Common = Here;
			}
			if (bAgree) Ensure(S,TEXT("state")).SetField(Field.Key,Common);
			else if (Obj(S,TEXT("state"))) Ensure(S,TEXT("state")).RemoveField(Field.Key);
		}
	int64 Total = 0;
	for (const auto& V : Lots)
	{
		const int64 Cost = LotCost(*V->AsObject());
		if (Cost < 0) { S.RemoveField(TEXT("cost")); return; }
		Total += Cost;
	}
	S.SetNumberField(TEXT("cost"),Total);
}

void Touch(FJsonObject& S) { S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision")) + 1); }
void Changed(FJsonObject& S) { S.SetNumberField(TEXT("content_revision"),Int(S,TEXT("content_revision")) + 1); }
bool Linked(const FJsonObject& S)
{
	const auto* Links = Obj(S,TEXT("links"));
	return Links && !Links->Values.IsEmpty();
}

// Slices of one lot that touch are one slice again. Above a fixed number the slices are folded: every unit of
// a lot costs the same or one more, so a whole stack is a few numbers of units at whole prices. The total and
// the price of every unit stay exact. Only the order in which equal copies are paid is forgotten.
void FStore::Tighten(FJsonObject& S, int32 Most_)
{
	FList Lots = Arr(S,TEXT("lots"));
	if (Lots.Num() > 1)
	{
		// In order of the lots, neighbours stand side by side. A joined slice stays at the place of its earliest part.
		struct FSlice { int64 Birth, Units, Due, Start, End; int32 At; };
		TArray<FSlice> Slices;
		Slices.Reserve(Lots.Num());
		for (int32 I=0; I<Lots.Num(); ++I)
		{
			const auto& Lot = *Lots[I]->AsObject();
			Slices.Add(FSlice{Int(Lot,TEXT("birth")),Int(Lot,TEXT("units")),Int(Lot,TEXT("expires"),-1),Int(Lot,TEXT("start")),Int(Lot,TEXT("end")),I});
		}
		Slices.Sort([](const FSlice& L, const FSlice& R)
		{
			return L.Birth != R.Birth ? L.Birth < R.Birth : L.Units != R.Units ? L.Units < R.Units : L.Due != R.Due ? L.Due < R.Due : L.Start < R.Start;
		});
		// Units that remember something of their own stay a slice of their own.
		auto Alike = [&](int32 L, int32 R)
		{
			const auto X = Lots[L]->AsObject()->TryGetField(TEXT("state")), Y = Lots[R]->AsObject()->TryGetField(TEXT("state"));
			return X && Y ? Same(*X,*Y) : !X && !Y;
		};
		TBitArray<> Gone(false,Lots.Num());
		int32 Run = 0;
		for (int32 I=1; I<Slices.Num(); ++I)
		{
			auto& A = Slices[Run];
			const auto& B = Slices[I];
			if (!A.Birth || A.Birth != B.Birth || A.Units != B.Units || A.Due != B.Due || A.End != B.Start || !Alike(A.At,B.At)) { Run = I; continue; }
			Gone[FMath::Max(A.At,B.At)] = true;
			A.At = FMath::Min(A.At,B.At);
			A.End = B.End;
			auto& Lot = *Lots[A.At]->AsObject();
			Lot.SetNumberField(TEXT("end"),A.End);
			if (A.Start) Lot.SetNumberField(TEXT("start"),A.Start);
			else Lot.RemoveField(TEXT("start"));
		}
		for (int32 I=Lots.Num()-1; I>=0; --I) if (Gone[I]) Lots.RemoveAt(I,EAllowShrinking::No);
	}
	if (Lots.Num() > (Most_ ? Most_ : MaxLots))
	{
		struct FPrice { int64 Each = 0, Units = 0, Cost = 0; };
		struct FGroup
		{
			TSharedPtr<FJsonObject> First;
			TArray<FPrice> Prices;
			TMap<FString,int64> Parts;
			int64 Units = 0;
			bool bKnown = false;
		};
		TArray<FGroup> Groups;
		TMap<FString,int32> ByKey;
		for (const auto& V : Lots)
		{
			const auto& Lot = *V->AsObject();
			const auto* Inputs = Obj(Lot,TEXT("parts"));
			const auto* Own = Obj(Lot,TEXT("state"));
			TMap<FString,int64> Parts;
			const int64 Units = LotUnits(Lot), Cost = LotCost(Lot,&Parts);
			FString Key = LexToString(LotDue(S,Lot)) + (Cost < 0 ? TEXT("|?") : TEXT("|=")) + (Own ? Json(*Own) : FString()) + TEXT("|") + Str(Lot,TEXT("mark"));
			if (Inputs) for (const auto& Name : Ordered(*Inputs)) Key += TEXT("|") + Name;
			int32 At = ByKey.FindRef(Key) - 1;
			if (At < 0)
			{
				At = Groups.AddDefaulted();
				ByKey.Add(Key,At + 1);
				Groups[At].First = V->AsObject();
				Groups[At].bKnown = Cost >= 0;
			}
			auto& G = Groups[At];
			G.Units += Units;
			if (Cost < 0) continue;
			if (Inputs) { for (const auto& Part : Parts) G.Parts.FindOrAdd(Part.Key) += Part.Value; continue; }
			const int64 Low = Cost / Units, Dearer = Cost % Units;
			auto Count = [&](int64 Each, int64 N)
			{
				if (!N) return;
				auto* Known = G.Prices.FindByPredicate([&](const FPrice& P) { return P.Each == Each; });
				if (!Known) { Known = &G.Prices.AddDefaulted_GetRef(); Known->Each = Each; }
				Known->Units += N;
				Known->Cost += N * Each;
			};
			Count(Low,Units - Dearer);
			Count(Low + 1,Dearer);
		}
		Lots.Reset();
		const int32 Most = FMath::Max(1,(Most_ ? Most_ : MaxFolded) / Groups.Num());
		for (auto& G : Groups)
		{
			auto Make = [&](int64 Units, int64 Cost)
			{
				auto Lot = MakeShared<FJsonObject>();
				Lot->SetNumberField(TEXT("birth"),Advance(TEXT("created")));
				Lot->SetStringField(TEXT("origin"),TEXT("folded"));
				Lot->SetNumberField(TEXT("units"),Units);
				Lot->SetNumberField(TEXT("end"),Units);
				if (Cost >= 0) Lot->SetNumberField(TEXT("cost"),Cost);
				for (const auto* K : {TEXT("expires"),TEXT("state"),TEXT("mark")}) if (G.First->HasField(K)) Lot->SetField(K,G.First->TryGetField(K));
				Lots.Add(Value(Lot));
				return Lot;
			};
			if (!G.bKnown) { Make(G.Units,-1); continue; }
			if (G.Parts.Num())
			{
				int64 Total = 0;
				for (const auto& Part : G.Parts) Total += Part.Value;
				auto Lot = Make(G.Units,Total);
				for (const auto& Part : G.Parts) Ensure(*Lot,TEXT("parts")).SetNumberField(Part.Key,Part.Value);
				continue;
			}
			// More different prices than a row should carry: neighbours in price share their sum.
			if (G.Prices.Num() > Most)
			{
				G.Prices.Sort([](const FPrice& L, const FPrice& R) { return L.Each < R.Each; });
				const int32 Per = FMath::DivideAndRoundUp(G.Prices.Num(),Most);
				TArray<FPrice> Joined;
				for (int32 I=0; I<G.Prices.Num(); ++I)
				{
					if (I % Per == 0) Joined.AddDefaulted();
					Joined.Last().Units += G.Prices[I].Units;
					Joined.Last().Cost += G.Prices[I].Cost;
				}
				G.Prices = MoveTemp(Joined);
			}
			for (const auto& P : G.Prices) Make(P.Units,P.Cost);
		}
	}
	S.SetArrayField(TEXT("lots"),Lots);
	Refresh(DefinitionOf(S),S);
}

// ---- Typed state

const FJsonObject* FieldsOf(const FJsonObject& D) { return Obj(D,TEXT("fields")); }

FString Mixing(const FJsonObject& D, const FString& Field)
{
	const auto* Fields = FieldsOf(D);
	const auto* Own = Fields ? Obj(*Fields,Field) : nullptr;
	return Own ? Str(*Own,TEXT("merge"),TEXT("equal")) : FString(TEXT("equal"));
}

bool Typed(FESGContext& C, const FJsonObject& Field, TSharedPtr<FJsonValue>& V)
{
	const FString Kind = Str(Field,TEXT("type"));
	if (!V) return C.Fail(TEXT("invalid_state"));
	if (Kind == TEXT("bool")) return V->Type == EJson::Boolean || C.Fail(TEXT("invalid_state"));
	if (Kind == TEXT("text") || Kind == TEXT("id"))
	{
		if (V->Type != EJson::String || V->AsString().Len() > 1024) return C.Fail(TEXT("invalid_state"));
		FString Text = V->AsString();
		if (Bool(Field,TEXT("ignore_case"))) Text = Text.ToLower().TrimStartAndEnd();
		if (Kind == TEXT("id") && !Id(Text)) return C.Fail(TEXT("invalid_state"));
		V = MakeShared<FJsonValueString>(Text);
		// By letter case too. "Red" and "RED" would never share a stack.
		return !Field.HasField(TEXT("choices")) || Arr(Field,TEXT("choices")).ContainsByPredicate([&](const auto& Choice) { return Choice->Type == EJson::String && Choice->AsString().Equals(Text,ESearchCase::CaseSensitive); }) ||
			C.Fail(TEXT("out_of_range"));
	}
	if (V->Type != EJson::Number || !FMath::IsFinite(V->AsNumber())) return C.Fail(TEXT("invalid_state"));
	double N = V->AsNumber();
	if (Kind == TEXT("int") && (FMath::Abs(N) > double(Whole) || FMath::Frac(N) != 0)) return C.Fail(TEXT("invalid_state"));
	// A step brings 0.30000000000000004 and 0.3 together, so equal copies stay equal.
	if (const double Step = Num(Field,TEXT("step")); Step > 0) N = FMath::RoundToDouble(N / Step) * Step;
	const double Min = Num(Field,TEXT("min"),-1.e100), Max = Num(Field,TEXT("max"),1.e100), Near = FMath::Clamp(N,Min,Max);
	// Sums of decimals miss their bound by a hair. Five times 0.01 empties an edge of 0.05.
	if (FMath::Abs(N - Near) > 1.e-9 * FMath::Max(1.,FMath::Abs(Near))) return C.Fail(TEXT("out_of_range"));
	V = MakeShared<FJsonValueNumber>(Near);
	return true;
}

double FieldValue(const FJsonObject& Stack, const FJsonObject* Field, const FString& Name)
{
	const auto* State = Obj(Stack,TEXT("state"));
	return State && State->HasField(Name) ? Num(*State,Name) : Field ? Num(*Field,TEXT("default")) : 0.;
}

TSharedPtr<FJsonValue> Nearest(FESGContext& C, const FJsonObject& Field, TSharedPtr<FJsonValue> V)
{
	if (V && V->Type == EJson::Number && FMath::IsFinite(V->AsNumber()))
		V = MakeShared<FJsonValueNumber>(FMath::Clamp(V->AsNumber(),Num(Field,TEXT("min"),-1.e100),Num(Field,TEXT("max"),1.e100)));
	TGuardValue<FString> Quiet(C.Error,FString());
	return Typed(C,Field,V) ? V : nullptr;
}

bool ValidFields(FESGContext& C, const FJsonObject& Fields)
{
	static const TSet<FString> Names = Words(TEXT("type min max default choices step ignore_case merge visible title"));
	static const TSet<FString> Kinds = Words(TEXT("int real text id bool"));
	static const TSet<FString> Merges = Words(TEXT("equal keep sum mean min max origin reject"));
	if (Fields.Values.Num() > 64) return C.Fail(TEXT("invalid_field"));
	for (const auto& Pair : Fields.Values)
	{
		const auto* F = World::AsRow(Pair.Value);
		if (!Id(FString(*Pair.Key)) || !F) return C.Fail(TEXT("invalid_field"));
		if (!Known(C,*F,Names)) return false;
		const FString Kind = Str(*F,TEXT("type")), Merge = Str(*F,TEXT("merge"),TEXT("equal")), Audience = Str(*F,TEXT("visible"),TEXT("holder"));
		const bool bNumber = Kind == TEXT("int") || Kind == TEXT("real"), bOwn = Merge.StartsWith(TEXT("custom_"));
		if (!Kinds.Contains(Kind) || (!Merges.Contains(Merge) && !ESG::Items::Mixings().Contains(Merge)) || (Audience != TEXT("all") && Audience != TEXT("holder") && Audience != TEXT("host")) ||
			!OptionalFields(*F,EJson::Number,{TEXT("min"),TEXT("max"),TEXT("step")}) || !OptionalFields(*F,EJson::Boolean,{TEXT("ignore_case")}) || !OptionalFields(*F,EJson::String,{TEXT("merge"),TEXT("visible"),TEXT("title")}) ||
			(!bNumber && (F->HasField(TEXT("min")) || F->HasField(TEXT("max")) || F->HasField(TEXT("step")))) || Num(*F,TEXT("step")) < 0 ||
			(!bNumber && (Merge == TEXT("sum") || Merge == TEXT("mean") || Merge == TEXT("min") || Merge == TEXT("max"))) ||
			Num(*F,TEXT("min"),-1.e100) > Num(*F,TEXT("max"),1.e100)) return C.Fail(TEXT("invalid_field"));
		if (F->HasField(TEXT("choices")))
		{
			if (Kind != TEXT("text") && Kind != TEXT("id")) return C.Fail(TEXT("invalid_field"));
			const auto& Choices = Arr(*F,TEXT("choices"));
			if (Choices.IsEmpty() || Choices.ContainsByPredicate([](const auto& V) { return V->Type != EJson::String; })) return C.Fail(TEXT("invalid_field"));
		}
		// The built-in quality can have bounds and a rule for joining. It is always a number of the whole stack.
		if (Pair.Key == TEXT("quality") && (!bNumber || Merge == TEXT("sum") || Merge == TEXT("origin") || bOwn)) return C.Fail(TEXT("invalid_field"));
		if (auto Default = F->TryGetField(TEXT("default")); Default && !Typed(C,*F,Default)) return false;
	}
	return true;
}

void FillState(const FJsonObject& D, FJsonObject& S)
{
	const auto* Fields = FieldsOf(D);
	if (!S.HasField(TEXT("quality")))
	{
		// Without a default a quality begins at zero, or at the bound next to it.
		const auto* F = Fields ? Obj(*Fields,TEXT("quality")) : nullptr;
		if (F && F->HasField(TEXT("default"))) S.SetField(TEXT("quality"),F->TryGetField(TEXT("default")));
		else S.SetNumberField(TEXT("quality"),F ? FMath::Clamp(0.,Num(*F,TEXT("min"),-1.e100),Num(*F,TEXT("max"),1.e100)) : 0.);
	}
	if (!Fields) return;
	const FList Lots = Arr(S,TEXT("lots"));
	for (const auto& Pair : Fields->Values)
	{
		if (Pair.Key == TEXT("quality")) continue;
		const auto* State = Obj(S,TEXT("state"));
		const auto Shown = State ? State->TryGetField(Pair.Key) : TSharedPtr<FJsonValue>();
		const auto Value = Shown ? Shown : Pair.Value->AsObject()->TryGetField(TEXT("default"));
		if (!Value) continue;
		if (Mixing(D,FString(*Pair.Key)) != TEXT("origin") || Lots.IsEmpty())
		{
			if (!Shown) Ensure(S,TEXT("state")).SetField(Pair.Key,Value);
			continue;
		}
		// Every unit remembers its own value. Only those without one get it, Refresh shows what they have in common.
		for (const auto& V : Lots)
		{
			const auto* Own = Obj(*V->AsObject(),TEXT("state"));
			if (!Own || !Own->HasField(Pair.Key)) Ensure(*V->AsObject(),TEXT("state")).SetField(Pair.Key,Value);
		}
	}
}

/** Go through the own values of the units. A value that Keep turns into nothing leaves, and so does one whose field
 * belongs to the whole stack by now. */
static void EachOwn(const FJsonObject& D, FJsonObject& S, TFunctionRef<TSharedPtr<FJsonValue>(const FJsonObject&, const TSharedPtr<FJsonValue>&)> Keep)
{
	const auto* Fields = FieldsOf(D);
	for (const auto& V : Arr(S,TEXT("lots")))
	{
		auto& Lot = *V->AsObject();
		if (!Fields || !Obj(Lot,TEXT("state"))) continue;
		auto& Own = Ensure(Lot,TEXT("state"));
		for (const auto& Name : Ordered(Own))
		{
			const auto Value = Mixing(D,Name) == TEXT("origin") ? Keep(*Obj(*Fields,Name),Own.TryGetField(Name)) : TSharedPtr<FJsonValue>();
			if (Value) Own.SetField(Name,Value);
			else Own.RemoveField(Name);
		}
		if (Own.Values.IsEmpty()) Lot.RemoveField(TEXT("state"));
	}
}

bool ValidState(FESGContext& C, const FJsonObject& D, FJsonObject& S)
{
	const auto* Fields = FieldsOf(D);
	if (const auto* Quality = Fields ? Obj(*Fields,TEXT("quality")) : nullptr; Quality && S.HasField(TEXT("quality")))
	{
		auto V = S.TryGetField(TEXT("quality"));
		if (!Typed(C,*Quality,V)) return false;
		S.SetField(TEXT("quality"),V);
	}
	if (!Fields)
	{
		// Free state is for small notes. A long text belongs into an attachment.
		if (const auto* Data = Obj(S,TEXT("state")); Data && Json(*Data).Len() > 16384) return C.Fail(TEXT("state_too_large"));
		FillState(D,S);
		return true;
	}
	auto& State = Ensure(S,TEXT("state"));
	TArray<FString> Given;
	ESG::JsonKeys(State.Values, Given);
	for (const auto& Key : Given)
	{
		const auto* F = Key == TEXT("quality") ? nullptr : Obj(*Fields,Key);
		if (!F) return C.Fail(TEXT("undeclared_field"));
		auto V = State.TryGetField(Key);
		if (!Typed(C,*F,V)) return false;
		State.SetField(Key,V);
	}
	bool bValid = true;
	EachOwn(D,S,[&](const FJsonObject& F, TSharedPtr<FJsonValue> V) { bValid = bValid && Typed(C,F,V); return V; });
	if (!bValid) return false;
	FillState(D,S);
	if (const auto* Left = Obj(S,TEXT("state")); Left && Left->Values.IsEmpty()) S.RemoveField(TEXT("state"));
	return true;
}

void FitState(FESGContext& C, const FJsonObject& D, FJsonObject& S)
{
	const auto* Fields = FieldsOf(D);
	if (!Fields) return;
	// A number goes to the nearest bound. What has no field or no meaning any more is left out.
	auto Fit = [&](const FJsonObject* F, const TSharedPtr<FJsonValue>& V) { return F ? Nearest(C,*F,V) : nullptr; };
	if (const auto* Quality = Obj(*Fields,TEXT("quality")))
	{
		if (const auto V = Fit(Quality,S.TryGetField(TEXT("quality")))) S.SetField(TEXT("quality"),V);
		else S.RemoveField(TEXT("quality"));
	}
	EachOwn(D,S,[&](const FJsonObject& F, const TSharedPtr<FJsonValue>& V) { return Fit(&F,V); });
	if (!Obj(S,TEXT("state"))) return;
	auto& State = Ensure(S,TEXT("state"));
	for (const auto& Name : Ordered(State))
	{
		if (const auto V = Fit(Name == TEXT("quality") ? nullptr : Obj(*Fields,Name),State.TryGetField(Name))) State.SetField(Name,V);
		else State.RemoveField(Name);
	}
}

void SplitState(const FJsonObject& D, FJsonObject& Rest, FJsonObject& Part, int64 Units, int64 Total)
{
	const auto* Fields = FieldsOf(D);
	if (!Fields || !Obj(Rest,TEXT("state"))) return;
	for (const auto& Pair : Fields->Values)
	{
		if (Mixing(D,FString(*Pair.Key)) != TEXT("sum") || !Obj(Rest,TEXT("state"))->HasField(FString(*Pair.Key))) continue;
		const double Amount = Num(*Obj(Rest,TEXT("state")),FString(*Pair.Key));
		const double Here = Str(*Pair.Value->AsObject(),TEXT("type")) == TEXT("int") ? double(Share(int64(Amount),Units,Total)) : Amount * Units / Total;
		Ensure(Part,TEXT("state")).SetNumberField(Pair.Key,Here);
		Ensure(Rest,TEXT("state")).SetNumberField(Pair.Key,Amount - Here);
	}
}

bool Mixes(const FJsonObject& D, const FJsonObject& Receiver, const FJsonObject& Incoming, int64 Units, int64 Of)
{
	const auto* Fields = FieldsOf(D);
	const auto* L = Obj(Receiver,TEXT("state"));
	const auto* R = Obj(Incoming,TEXT("state"));
	if (!Fields || !L || !R) return true;
	for (const auto& Pair : Fields->Values)
	{
		const auto& F = *Pair.Value->AsObject();
		const FString Merge = Mixing(D,FString(*Pair.Key));
		if (Merge == TEXT("sum") && Num(*L,FString(*Pair.Key)) + Num(*R,FString(*Pair.Key)) * Units / Of > Num(F,TEXT("max"),double(Whole))) return false;
		if (const auto* Mix = ESG::Items::Mixings().Find(Merge))
		{
			const auto X = L->TryGetField(Pair.Key), Y = R->TryGetField(Pair.Key);
			TSharedPtr<FJsonValue> Joined;
			if (X && Y && (!(*Mix)(*X,Int(Receiver,TEXT("count")),*Y,Units,Joined) || !Joined)) return false;
		}
	}
	return true;
}

bool MixState(FESGContext& C, const FJsonObject& D, FJsonObject& S, int64 Held, FJsonObject& Part, int64 Units)
{
	const double All = double(Held + Units);
	auto Blend = [&](const FString& Merge, bool bWhole, double L, double R)
	{
		if (Merge == TEXT("min")) return FMath::Min(L,R);
		if (Merge == TEXT("max")) return FMath::Max(L,R);
		const double Mean = L + (R - L) * (Units / All);
		return bWhole ? FMath::RoundToDouble(Mean) : Mean;
	};
	if (S.HasField(TEXT("expires")))
	{
		const FString Rule = Str(D,TEXT("freshness"),TEXT("lots"));
		const int64 L = Int(S,TEXT("expires")), R = Int(Part,TEXT("expires"));
		if (Rule == TEXT("earliest") || Rule == TEXT("average"))
		{
			for (auto* Row : {&S,&Part}) for (const auto& V : Arr(*Row,TEXT("lots"))) V->AsObject()->RemoveField(TEXT("expires"));
			S.SetNumberField(TEXT("expires"),Rule == TEXT("earliest") ? FMath::Min(L,R) : L + (R - L) * Units / (Held + Units));
		}
		else if (Rule == TEXT("lots")) { SpellOut(S); SpellOut(Part); }
	}
	const auto* Fields = FieldsOf(D);
	if (!Fields) return true;
	for (const auto& Pair : Fields->Values)
	{
		const auto& F = *Pair.Value->AsObject();
		const FString& Key = FString(*Pair.Key);
		const FString Merge = Mixing(D,Key);
		const bool bWhole = Str(F,TEXT("type")) == TEXT("int");
		if (Key == TEXT("quality"))
		{
			if (Merge == TEXT("mean") || Merge == TEXT("min") || Merge == TEXT("max")) S.SetNumberField(Key,Blend(Merge,bWhole,Num(S,Key),Num(Part,Key)));
			continue;
		}
		const auto* L = Obj(S,TEXT("state"));
		const auto* R = Obj(Part,TEXT("state"));
		const auto X = L ? L->TryGetField(Key) : TSharedPtr<FJsonValue>(), Y = R ? R->TryGetField(Key) : TSharedPtr<FJsonValue>();
		if (Merge == TEXT("origin"))
		{
			// An item that got this rule later still has the value on the stack alone.
			for (auto* Row : {&S,&Part})
				if (const auto V = Row == &S ? X : Y)
					for (const auto& Lot : Arr(*Row,TEXT("lots"))) if (auto& Own = Ensure(*Lot->AsObject(),TEXT("state")); !Own.HasField(Key)) Own.SetField(Key,V);
			continue;
		}
		if (!Y || Merge == TEXT("equal") || Merge == TEXT("keep")) continue;
		if (Merge == TEXT("sum")) Ensure(S,TEXT("state")).SetNumberField(Key,(X ? X->AsNumber() : 0.) + Y->AsNumber());
		else if (!X) continue;
		else if (const auto* Mix = ESG::Items::Mixings().Find(Merge))
		{
			TSharedPtr<FJsonValue> Joined;
			if (!(*Mix)(*X,Held,*Y,Units,Joined) || !Typed(C,F,Joined)) return C.Fail(TEXT("invalid_state"));
			Ensure(S,TEXT("state")).SetField(Key,Joined);
		}
		else Ensure(S,TEXT("state")).SetNumberField(Key,Blend(Merge,bWhole,X->AsNumber(),Y->AsNumber()));
	}
	return C.Error.IsEmpty();
}

// ---- Which copies are the same

bool SameField(const FJsonObject& L, const FJsonObject& R, const FString& Field)
{
	const auto Left = L.TryGetField(Field), Right = R.TryGetField(Field);
	if (Left && Right) return Same(*Left,*Right);
	// Earlier stacks may carry an explicit empty state after a merge scan.
	const auto Present = Left ? Left : Right;
	return !Present || (Field == TEXT("state") && Present->Type == EJson::Object && Present->AsObject()->Values.IsEmpty());
}

bool ValidShape(const FJsonObject& A)
{
	if (!A.HasField(TEXT("cost_shape"))) return true;
	const auto* Lines = Obj(A,TEXT("cost_shape"));
	if (!Lines || Lines->Values.IsEmpty() || Lines->Values.Num() > 64) return false;
	for (const auto& Line : Lines->Values)
		if (!Id(FString(*Line.Key)) || Int(*Lines,FString(*Line.Key)) < 1 || Int(*Lines,FString(*Line.Key)) > MaxUnits) return false;
	return true;
}

bool ValidIdentity(const FJsonObject& A)
{
	static const TSet<FString> Policies = Words(TEXT("price restock recipe pin"));
	if (!A.HasField(TEXT("identity"))) return true;
	const auto* Policy = Obj(A,TEXT("identity"));
	if (!Policy || Int(*Policy,TEXT("version")) != 1) return false;
	for (const auto& Row : Policy->Values)
		if (FString(*Row.Key) != TEXT("version") && (!Policies.Contains(FString(*Row.Key)) || !IdList(*Policy,FString(*Row.Key)) || Arr(*Policy,FString(*Row.Key)).Num() > 32 ||
			(Arr(*Policy,FString(*Row.Key)).IsEmpty() && FString(*Row.Key) != TEXT("recipe") && FString(*Row.Key) != TEXT("pin")))) return false;
	return true;
}

// Stack equality includes state and provenance. Commercial groupings must be declared explicitly and are
// never used to authorize a physical merge.
FString Difference(const FJsonObject& D, const FJsonObject& Left, const FJsonObject& Right, const FString& Policy, bool& Eligible)
{
	static const TSet<FString> OnStack = Words(TEXT("quality variant bound provenance"));
	Eligible = true;
	if (!SameField(Left,Right,TEXT("item"))) return TEXT("item");
	if (Policy != TEXT("stack"))
	{
		const auto* Fields = Obj(D,TEXT("identity"));
		if (!Fields || !Fields->HasField(Policy)) { Eligible = false; return TEXT("unavailable"); }
		static const FJsonObject None;
		const auto* L = Obj(Left,TEXT("state"));
		const auto* R = Obj(Right,TEXT("state"));
		FString Result;
		for (const auto& V : Arr(*Fields,Policy))
		{
			const auto Name = V->AsString();
			auto X = L ? L->TryGetField(Name) : TSharedPtr<FJsonValue>(), Y = R ? R->TryGetField(Name) : TSharedPtr<FJsonValue>();
			if (!X && !Y && OnStack.Contains(Name))
			{
				if (Result.IsEmpty() && !SameField(Left,Right,Name)) Result = Name;
				continue;
			}
			if (!X || !Y || X->IsNull() || Y->IsNull()) { Eligible = false; return L && R ? Name : FString(TEXT("unavailable")); }
			if (Result.IsEmpty() && !Same(*X,*Y)) Result = Name;
		}
		return Result;
	}
	if (Linked(Left) || Linked(Right)) return TEXT("links");
	for (const auto* K : {TEXT("variant"),TEXT("bound"),TEXT("confined"),TEXT("provenance"),TEXT("cost_shape")})
		if (!SameField(Left,Right,K)) return K;
	auto Apart = [&](const FString& Merge, const TSharedPtr<FJsonValue>& X, const TSharedPtr<FJsonValue>& Y)
	{
		if (!X && !Y) return false;
		if (Merge == TEXT("reject")) return true;
		if (Merge == TEXT("keep") || Merge == TEXT("sum") || Merge == TEXT("origin")) return false;
		return !X || !Y || (Merge == TEXT("equal") && !Same(*X,*Y));
	};
	if (Apart(Mixing(D,TEXT("quality")),Left.TryGetField(TEXT("quality")),Right.TryGetField(TEXT("quality")))) return TEXT("quality");
	const bool bSpoils = Left.HasField(TEXT("expires"));
	if (bSpoils != Right.HasField(TEXT("expires")) || (bSpoils && Str(D,TEXT("freshness")) == TEXT("separate") && !SameField(Left,Right,TEXT("expires")))) return TEXT("expires");
	const auto* Fields = FieldsOf(D);
	if (!Fields) return SameField(Left,Right,TEXT("state")) ? FString() : FString(TEXT("state"));
	const auto* L = Obj(Left,TEXT("state"));
	const auto* R = Obj(Right,TEXT("state"));
	TSet<FString> Names;
	for (const auto* Side : {L,R}) if (Side) for (const auto& Pair : Side->Values) Names.Add(FString(*Pair.Key));
	Names.Sort([](const FString& A, const FString& B) { return A < B; });
	for (const auto& Name : Names)
		if (Apart(Mixing(D,Name),L ? L->TryGetField(Name) : TSharedPtr<FJsonValue>(),R ? R->TryGetField(Name) : TSharedPtr<FJsonValue>())) return Name;
	return {};
}

FString MatchKey(const FJsonObject& D, const FJsonObject& S)
{
	FJsonObject Key;
	for (const auto* K : {TEXT("item"),TEXT("variant"),TEXT("bound"),TEXT("confined"),TEXT("provenance"),TEXT("cost_shape")})
		if (S.HasField(K)) Key.SetField(K,S.TryGetField(K));
	auto Counts = [&](const FString& Field) { const FString M = Mixing(D,Field); return M == TEXT("equal") || M == TEXT("reject") || M == TEXT("mean") || M == TEXT("min") || M == TEXT("max") || M.StartsWith(TEXT("custom_")); };
	if (Mixing(D,TEXT("quality")) == TEXT("equal")) Key.SetField(TEXT("quality"),S.TryGetField(TEXT("quality")));
	if (S.HasField(TEXT("expires"))) Key.SetNumberField(TEXT("expires"),Str(D,TEXT("freshness")) == TEXT("separate") ? Int(S,TEXT("expires")) : 1);
	if (const auto* State = Obj(S,TEXT("state")); State && State->Values.Num())
	{
		auto& Own = Ensure(Key,TEXT("state"));
		for (const auto& Pair : State->Values)
			if (Counts(FString(*Pair.Key)))
			{
				if (Mixing(D,FString(*Pair.Key)) == TEXT("equal")) Own.SetField(FString(*Pair.Key),Pair.Value);
				else Own.SetBoolField(Pair.Key,true);
			}
	}
	return Json(Key);
}

// ---- Numbers of the item itself

bool TraitValue(FESGContext& C, const FString& Item, const FString& Trait, const FString& Field, TSharedPtr<FJsonValue>& Out)
{
	TGuardValue<FRow> Save(C.Output,C.Output);
	// The value settles this operation. It is not an answer to the player.
	FAuthorRights Author(C);
	FJsonObject Query;
	Query.SetStringField(TEXT("trait"),Trait);
	Query.SetStringField(TEXT("owner"),Item);
	Query.SetStringField(TEXT("owner_type"),TEXT("item"));
	if (!C.Run(TEXT("rule_trait_read"),Query)) return false;
	const auto* Values = Obj(*C.Output,TEXT("values"));
	Out = Values ? Values->TryGetField(Field) : TSharedPtr<FJsonValue>();
	return Out.IsValid() || C.Fail(TEXT("unknown_trait_field"));
}

bool Resolve(FESGContext& C, const FJsonObject& D, const FJsonObject& S, const TSharedPtr<FJsonValue>& Source, double& Out)
{
	if (Source->Type == EJson::Number) { Out = Source->AsNumber(); return true; }
	if (Source->Type != EJson::Object) return C.Fail(TEXT("invalid_grant"));
	const auto& From = *Source->AsObject();
	TSharedPtr<FJsonValue> V;
	if (From.HasField(TEXT("state")))
	{
		const auto* State = Obj(S,TEXT("state"));
		V = State ? State->TryGetField(Str(From,TEXT("state"))) : TSharedPtr<FJsonValue>();
	}
	else if (From.HasField(TEXT("trait"))) { if (!TraitValue(C,Str(D,TEXT("item")),Str(From,TEXT("trait")),Str(From,TEXT("field")),V)) return false; }
	else if (const FString Own = Str(From,TEXT("of")); Own == TEXT("quality") || Own == TEXT("count")) V = MakeShared<FJsonValueNumber>(Num(S,Own));
	if (!V || V->Type != EJson::Number) return C.Fail(TEXT("missing_grant_input"));
	Out = V->AsNumber() * Num(From,TEXT("times"),1.) + Num(From,TEXT("plus"));
	return FMath::IsFinite(Out) || C.Fail(TEXT("overflow"));
}
}
