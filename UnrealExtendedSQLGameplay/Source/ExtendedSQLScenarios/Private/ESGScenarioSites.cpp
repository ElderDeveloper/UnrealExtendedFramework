// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioInternal.h"

namespace ESG::Scenarios
{
namespace Sites
{
struct FOption
{
	FString Site;
	const FRow* Facts;
	int64 Score;
	uint32 Tie;
	bool Alternate;
};

static bool Match(const FRow& Facts,const FRow& Requirement,const TCHAR* Field)
{
	for (const auto& Need : Arr(Requirement,Field))
		if (!Arr(Facts,TEXT("tags")).ContainsByPredicate([&](const auto& Tag){ return Need->AsString()==Tag->AsString(); })) return false;
	return true;
}

struct FSearch
{
	TMap<FString,int32> Load;
	TSet<FString> Cells;
	TArray<FString> Keys;
	TArray<TArray<FOption>> Options;
	int32 Remaining = 0;
	int32 Checked = 0;

	bool Choose(FRow& Branches,int32 Index)
	{
		if (Index==Keys.Num()) return true;
		for (const auto& Option : Options[Index])
		{
			if (!Remaining) return false;
			--Remaining;
			++Checked;
			const auto& Facts = *Option.Facts;
			const auto& Footprint = Arr(Facts,TEXT("cells"));
			if (Load.FindRef(Option.Site)>=Int(Facts,TEXT("capacity"),1) ||
				Footprint.ContainsByPredicate([&](const auto& Cell){ return Cells.Contains(Cell->AsString()); })) continue;
			++Load.FindOrAdd(Option.Site);
			for (const auto& Cell : Footprint) Cells.Add(Cell->AsString());
			if (Choose(Branches,Index+1))
			{
				auto& B = Ensure(Branches,Keys[Index]);
				B.SetStringField(TEXT("site"),Option.Site);
				B.SetBoolField(TEXT("alternate"),Option.Alternate);
				B.SetArrayField(TEXT("cells"),Footprint);
				B.SetNumberField(TEXT("draw"),Option.Tie);
				return true;
			}
			--Load.FindChecked(Option.Site);
			for (const auto& Cell : Footprint) Cells.Remove(Cell->AsString());
		}
		return false;
	}
};
}

bool PlanSites(FContext& C,const FString& Run,const FString& ForkId,FRow& Fork,const FRow& A)
{
	const auto* Catalog = Obj(A,TEXT("sites"));
	const auto* Required = Obj(A,TEXT("needs"));
	if (!A.HasField(TEXT("sites")) && !A.HasField(TEXT("needs"))) return true;
	if (!Catalog || !Required || Required->Values.IsEmpty() || Catalog->Values.Num()>128 || Required->Values.Num()>32 ||
		!Positive(A,TEXT("checks"),512,2048)) return C.Fail(TEXT("invalid_sites"));
	for (const auto& Pair : Catalog->Values)
	{
		const auto* F = AsRow(Pair.Value);
		if (!F || !Id(FString(*Pair.Key)) || !OptionalFields(*F,EJson::Boolean,{TEXT("blocked")}) ||
			!Positive(*F,TEXT("capacity"),1,32) || !OptionalIntegers(*F,{TEXT("score")}) ||
			!IdList(*F,TEXT("tags")) || !IdList(*F,TEXT("cells")) ||
			Arr(*F,TEXT("tags")).Num()>32 || Arr(*F,TEXT("cells")).Num()>32) return C.Fail(TEXT("invalid_sites"));
	}
	Sites::FSearch Search;
	Search.Remaining = static_cast<int32>(Int(A,TEXT("checks"),512));
	Search.Keys = SortedKeys(*Required);
	// Open forks own their claims until the entire join resolves. Rebuilding
	// occupancy from their rows makes checkpoint rollback restore the same claims.
	for (const auto& Key : Run.IsEmpty() ? TArray<FString>() : PartsOf(*C.Root,Part::Forks,Run))
	{
		const auto Known = PartOf(*C.Root,Part::Forks,Run,Key);
		const auto& Other = *Known;
		if (Key==ForkId || Str(Other,TEXT("state"))!=TEXT("open")) continue;
		for (const auto& Branch : Obj(Other,TEXT("branches"))->Values)
		{
			const auto& B = *AsRow(Branch.Value);
			if (B.HasField(TEXT("site"))) ++Search.Load.FindOrAdd(Str(B,TEXT("site")));
			for (const auto& Cell : Arr(B,TEXT("cells"))) Search.Cells.Add(Cell->AsString());
		}
	}
	auto& Branches = Ensure(Fork,TEXT("branches"));
	const auto Seed = Run.IsEmpty() ? ForkId : LexToString(Int(*FindRun(*C.Root,Run).Plan,TEXT("seed")))+TEXT("|")+ForkId;
	for (const auto& Branch : Search.Keys)
	{
		const auto* Need = Obj(*Required,Branch);
		if (!Need || !Obj(Branches,Branch) || !IdList(*Need,TEXT("tags")) || !IdList(*Need,TEXT("alternate")) ||
			Arr(*Need,TEXT("tags")).Num()>32 || Arr(*Need,TEXT("alternate")).Num()>32 ||
			!OptionalFields(*Need,EJson::Boolean,{TEXT("shuffle")})) return C.Fail(TEXT("invalid_sites"));
		auto& Choices = Search.Options.AddDefaulted_GetRef();
		for (const auto& Pair : Catalog->Values)
		{
			const auto& Facts = *AsRow(Pair.Value);
			if (Bool(Facts,TEXT("blocked"))) continue;
			const bool Alternate = !Sites::Match(Facts,*Need,TEXT("tags"));
			if (Alternate && (!Need->HasField(TEXT("alternate")) || !Sites::Match(Facts,*Need,TEXT("alternate")))) continue;
			Choices.Add(Sites::FOption{FString(*Pair.Key),&Facts,Int(Facts,TEXT("score")),
				Bool(*Need,TEXT("shuffle")) ? Draw(Seed+TEXT("|")+Branch+TEXT("|")+Pair.Key) : 0u,Alternate});
		}
		Choices.Sort([](const Sites::FOption& L,const Sites::FOption& R)
		{
			if (L.Alternate!=R.Alternate) return !L.Alternate;
			if (L.Score!=R.Score) return L.Score>R.Score;
			if (L.Tie!=R.Tie) return L.Tie<R.Tie;
			return L.Site<R.Site;
		});
	}
	if (!Search.Choose(Branches,0)) return C.Fail(Search.Remaining ? TEXT("no_assignment") : TEXT("search_limit"));
	Fork.SetNumberField(TEXT("checks"),Search.Checked);
	return true;
}
}
