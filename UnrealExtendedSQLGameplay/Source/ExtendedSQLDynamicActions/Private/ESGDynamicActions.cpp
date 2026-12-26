// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGContext.h"

#include "ESGWorld.h"
#include "ESGValidation.h"
#include "ESGDynamicTypes.h"
#include "ESGDynamicBuild.h"

namespace ESG::Dynamic
{
	using namespace ESG::World;
	using FList = TArray<FValue>;
	using FNode = TSharedRef<FRow>;

	struct FGrant
	{
		FString Name;
		int64 Layer = 0, Priority = 0, Stacks = 0;
		const FRow* Definition = nullptr;
	};

	static FString Edge(const FRow& N)
	{
		return Str(N, TEXT("edge"), Str(N, TEXT("id")));
	}

	// Version two assigns an inserted occurrence its own namespace. A wrapped
	// original still descends from the former parent, including under nested wraps.
	static FString Occurrence(const FRow& N, const FString& Parent)
	{
		FString Key=Parent+TEXT("|")+Edge(N);
		if (N.HasField(TEXT("$insertion"))) Key+=TEXT("|$")+Str(N,TEXT("$insertion"));
		return Key;
	}

	static const FString& BaseOf(const FRow& Child,const FString& Parent,const FString& Address)
	{
		return Bool(Child,TEXT("$original")) ? Parent : Address;
	}

	static bool Match(const FRow& N, const FRow& Filter, const FString& Address, const TSet<FString>& Path)
	{
		for (const TCHAR* Key : { TEXT("id"), TEXT("type") })
			if (Filter.HasField(Key) && Str(Filter, Key) != Str(N, Key)) return false;
		if (Filter.HasField(TEXT("occurrence")) && Str(Filter, TEXT("occurrence")) != Address) return false;
		if (Filter.HasField(TEXT("edge")) && Str(Filter, TEXT("edge")) != Edge(N)) return false;
		auto Tagged = [&](const FString& Tag)
		{
			return Arr(N, TEXT("tags")).ContainsByPredicate([&](const FValue& V){ return V->Type == EJson::String && V->AsString() == Tag; });
		};
		if (Filter.HasField(TEXT("tag")) && !Tagged(Str(Filter, TEXT("tag")))) return false;
		if (!Arr(Filter, TEXT("any_tags")).IsEmpty() &&
			!Arr(Filter, TEXT("any_tags")).ContainsByPredicate([&](const auto& V){ return Tagged(V->AsString()); })) return false;
		for (const auto& V : Arr(Filter, TEXT("all_tags"))) if (!Tagged(V->AsString())) return false;
		for (const auto& V : Arr(Filter, TEXT("without_tags"))) if (Tagged(V->AsString())) return false;
		for (const auto& V : Arr(Filter, TEXT("path_tags"))) if (!Path.Contains(V->AsString())) return false;
		return true;
	}

	// Freeze matches before editing so a modifier never selects its own insertion.
	static bool Locate(FRow& N, const FRow& Filter, TArray<FRow*>& Found, int32 Depth, int32& Budget,
		const FString& Parent = TEXT("root"), TSet<FString> Path = {})
	{
		if (Depth > 16 || --Budget < 0 || !IdList(N, TEXT("tags"))) return false;
		const FString Address = Occurrence(N,Parent);
		for (const auto& Tag : Arr(N, TEXT("tags"))) Path.Add(Tag->AsString());
		if (Match(N, Filter, Address, Path)) Found.Add(&N);
		for (const auto& V : Arr(N, TEXT("children")))
			if (!AsRow(V) || !Locate(*V->AsObject(), Filter, Found, Depth + 1, Budget, BaseOf(*AsRow(V),Parent,Address), Path)) return false;
		return true;
	}

	static bool ResolveNumber(const FRow& Op, const FString& Field, int64 Stacks, double Default, double& Value)
	{
		if (!Op.HasField(Field)) Value = Default;
		else if (const auto* Formula = Obj(Op, Field))
		{
			if (!OptionalFields(*Formula, EJson::Number, {TEXT("base"), TEXT("per_stack")}) ||
				(!Formula->HasField(TEXT("base")) && !Formula->HasField(TEXT("per_stack")))) return false;
			Value = Num(*Formula, TEXT("base")) + Num(*Formula, TEXT("per_stack")) * Stacks;
		}
		else if (Op.HasTypedField<EJson::Number>(Field)) Value = Op.GetNumberField(Field);
		else return false;
		return FMath::IsFinite(Value) && FMath::Abs(Value) <= MAX_int32;
	}

	static bool EditNumber(FRow& N, const FRow& Op, int64 Stacks)
	{
		TArray<FString> Parts;
		Str(Op, TEXT("field"), TEXT("amount")).ParseIntoArray(Parts, TEXT("."), false);
		if (Parts.IsEmpty() || Parts.Num() > 8 || !Op.HasField(TEXT("value"))) return false;
		FRow* Params = &Ensure(N, TEXT("params"));
		for (int32 I = 0; I < Parts.Num() - 1; ++I)
		{
			if (!Id(Parts[I]) || !Obj(*Params, Parts[I])) return false;
			Params = &Ensure(*Params, Parts[I]);
		}
		const FString& Field = Parts.Last();
		if (!Id(Field) || !Params->HasTypedField<EJson::Number>(Field) || !OptionalFields(Op, EJson::Number, {TEXT("min"), TEXT("max")})) return false;
		const FString Mode = Str(Op, TEXT("mode"), TEXT("add"));
		double Delta = 0.;
		if (!ResolveNumber(Op, TEXT("value"), Stacks, 0., Delta)) return false;
		const int64 Times = Obj(Op, TEXT("value")) ? 1 : Stacks;
		double Result = Num(*Params, Field);
		if (Mode == TEXT("add")) Result += Delta * Times;
		else if (Mode == TEXT("set")) Result = Delta;
		else if (Mode == TEXT("multiply") || Mode == TEXT("divide"))
		{
			const double Factor = FMath::Pow(Delta, static_cast<double>(Times));
			if (!FMath::IsFinite(Factor) || (Mode == TEXT("divide") && !Factor)) return false;
			Result = Mode == TEXT("divide") ? Result / Factor : Result * Factor;
		}
		else return false;
		const double Low = Num(Op, TEXT("min"), -MAX_int32), High = Num(Op, TEXT("max"), MAX_int32);
		if (!FMath::IsFinite(Result) || FMath::Abs(Result) > MAX_int32 || Low > High || Low < -MAX_int32 || High > MAX_int32) return false;
		Params->SetNumberField(Field, FMath::Clamp(Result, Low, High));
		return true;
	}

	// Only the explicit stack_value envelope is interpreted inside a provider's
	// payload. A normal object with e.g. a field called base remains ordinary data.
	static bool FoldValue(FValue& Value, int64 Stacks, int32 Depth)
	{
		if (!Value || Depth > 48) return false;
		if (Value->Type == EJson::Array)
		{
			FList Items = Value->AsArray();
			for (auto& V : Items) if (!FoldValue(V, Stacks, Depth + 1)) return false;
			Value = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		else if (Value->Type == EJson::Object)
		{
			auto& Object = *Value->AsObject();
			if (Object.HasField(TEXT("stack_value")))
			{
				double Answer = 0;
				const auto* Expression = Obj(Object, TEXT("stack_value"));
				if (Object.Values.Num()!=1 || !Expression || Expression->Values.Num() !=
					int32(Expression->HasField(TEXT("base"))) + int32(Expression->HasField(TEXT("per_stack"))) ||
					!ResolveNumber(Object, TEXT("stack_value"), Stacks, 0, Answer)) return false;
				Value = MakeShared<FJsonValueNumber>(Answer);
			}
			else for (auto& Pair : Object.Values) if (!FoldValue(Pair.Value, Stacks, Depth+1)) return false;
		}
		return true;
	}

	static bool FoldInsertion(FRow& Node, int64 Stacks)
	{
		for (auto& Pair : Node.Values) if (!FoldValue(Pair.Value, Stacks, 0)) return false;
		return true;
	}

	static bool Edit(FRow& N, const FRow& Op, int64 Stacks, const FString& Origin)
	{
		const FString Kind = Str(Op, TEXT("op")), Type = Str(N, TEXT("type"));
		if (Kind == TEXT("stat")) return EditNumber(N, Op, Stacks);
		if (Kind == TEXT("weight"))
		{
			if (Type != TEXT("weighted") || Int(Op, TEXT("value"), -1) < 0) return false;
			for (const auto& V : Arr(N, TEXT("children")))
				if (Edge(*AsRow(V)) == Str(Op, TEXT("entry")))
				{
					V->AsObject()->SetNumberField(TEXT("weight"), Int(Op, TEXT("value")));
					return true;
				}
			return false;
		}
		const auto* Template = Obj(Op, TEXT("node"));
		if (!Template) return false;
		auto Insert = Clone(*Template);
		if (!FoldInsertion(*Insert, Stacks)) return false;
		if (!Origin.IsEmpty())
		{
			Insert->SetStringField(TEXT("$insertion"),Origin);
			if (Kind == TEXT("wrap") || Kind == TEXT("replace"))
			{
				if (Insert->HasField(TEXT("edge")) && Edge(*Insert)!=Edge(N)) return false;
				Insert->SetStringField(TEXT("edge"),Edge(N));
				if (Bool(N,TEXT("$original"))) Insert->SetBoolField(TEXT("$original"),true);
				if (!Insert->HasField(TEXT("weight")) && N.HasField(TEXT("weight")))
					Insert->SetField(TEXT("weight"),N.TryGetField(TEXT("weight")));
			}
		}
		if (Kind == TEXT("child") || Kind == TEXT("entry"))
		{
			if (Type == TEXT("branch") || Type == TEXT("periodic")) return false;
			if ((Type == TEXT("weighted") || Type == TEXT("cycle")) != (Kind == TEXT("entry"))) return false;
			FList List = Arr(N, TEXT("children"));
			List.Add(MakeShared<FJsonValueObject>(Insert));
			N.SetArrayField(TEXT("children"), List);
			return true;
		}
		if (Kind == TEXT("wrap"))
		{
			FList List = Arr(*Insert, TEXT("children"));
			int32 Count = 0;
			for (auto& V : List)
			{
				if (V->Type != EJson::String || V->AsString() != TEXT("$wrapped")) continue;
				++Count;
				auto Original=Clone(N);
				if (!Origin.IsEmpty()) Original->SetBoolField(TEXT("$original"),true);
				V = MakeShared<FJsonValueObject>(Original);
			}
			if (Count != 1) return false;
			Insert->SetArrayField(TEXT("children"), List);
			auto& Params = Ensure(*Insert, TEXT("params"));
			if (Str(*Insert, TEXT("type")) == TEXT("periodic") && Obj(Params, TEXT("frequency")))
			{
				double Value = 0.;
				if (!ResolveNumber(Params, TEXT("frequency"), Stacks, 1., Value) || static_cast<int32>(Value) != Value) return false;
				Params.SetNumberField(TEXT("frequency"), FMath::Max(1., Value));
			}
			if (const auto* Formula = Obj(Params, TEXT("times")))
			{
				const double Value = Num(*Formula, TEXT("base")) + Num(*Formula, TEXT("per_stack")) * Stacks;
				if (!FMath::IsFinite(Value) || Value < 1 || Value > 64) return false;
				Params.SetNumberField(TEXT("times"), Value);
			}
		}
		else if (Kind == TEXT("replace"))
		{
			if (!IdList(Op,TEXT("inherit"))) return false;
			const auto* Original=Obj(N,TEXT("params"));
			for (const auto& V : Arr(Op,TEXT("inherit")))
			{
				const FString Field=V->AsString();
				if (Field==TEXT("do")) return false;
				if (!Original || !Original->HasField(Field)) continue;
				auto& Params=Ensure(*Insert,TEXT("params"));
				if (!Params.HasField(Field)) Params.SetField(Field,Original->TryGetField(Field));
			}
		}
		else return false;
		if (N.HasField(TEXT("edge")) && !Insert->HasField(TEXT("edge"))) Insert->SetField(TEXT("edge"), N.Values[TEXT("edge")]);
		N.Values = MoveTemp(Insert->Values);
		return true;
	}

	static bool Validate(const FRow& N, int32 Depth, int32& Budget, int32& Cost)
	{
		if (Depth > 16 || --Budget < 0 || !Id(Str(N, TEXT("id"))) || !OptionalIds(N, {TEXT("edge")})) return false;
		if (!OptionalFields(N, EJson::Array, {TEXT("children")}) || !IdList(N, TEXT("tags")) ||
			!OptionalFields(N, EJson::Boolean, {TEXT("shared")}) ||
			!OptionalIntegers(N, {TEXT("weight")}, 0, MAX_int32)) return false;
		const FString Type = Str(N, TEXT("type"));
		const auto* Params = Obj(N, TEXT("params"));
		const auto& Children = Arr(N, TEXT("children"));
		const bool bChoice = Type == TEXT("cycle") || Type == TEXT("weighted") || Type == TEXT("branch") || Type == TEXT("periodic");
		if (N.HasField(TEXT("point_from")) && (Type != TEXT("action") || !N.HasField(TEXT("event")) ||
			!Id(Str(N,TEXT("point_from"))))) return false;
		if (Type == TEXT("branch") && (!N.HasField(TEXT("when")) || Children.Num() != 2)) return false;
		if (Type == TEXT("periodic") && (!Params || !Positive(*Params, TEXT("frequency"), 0, MAX_int32) || Children.Num() != 2)) return false;
		if (Type == TEXT("action"))
		{
			if (!ValidHandler(N)) return false;
		}
		else if (N.HasField(TEXT("provider")) || (Type != TEXT("sequence") && Type != TEXT("repeat") && !bChoice)) return false;
		int64 Repeats = 1;
		if (Type == TEXT("repeat"))
		{
			if (!Params || !Positive(*Params, TEXT("times"), 0, 64)) return false;
			Repeats = Int(*Params, TEXT("times"));
		}
		TSet<FString> Seen;
		int32 Branch = 0;
		int64 Total = 0;
		for (const auto& V : Children)
		{
			const auto* Child = AsRow(V);
			int32 ChildCost = 0;
			if (!Child || !Validate(*Child, Depth + 1, Budget, ChildCost)) return false;
			const FString Key = Edge(*Child);
			if (Seen.Contains(Key)) return false;
			Seen.Add(Key);
			const int64 Weight = Int(*Child, TEXT("weight"), 1);
			if (Weight < 0 || Weight > MAX_int32) return false;
			Total += Weight;
			Branch = bChoice ? FMath::Max(Branch, ChildCost) : Branch + ChildCost;
		}
		if ((Type != TEXT("action") && Children.IsEmpty()) || (Type == TEXT("weighted") && (!Total || Total > MAX_int32))) return false;
		if (N.HasField(TEXT("event")) && !Id(Str(N, TEXT("event")))) return false;
		if (Repeats * Branch >= 192) return false;
		Cost = static_cast<int32>(1 + Repeats * Branch);
		return true;
	}

	static void PinHandlers(FRow& Handlers,const FRow& N)
	{
		if (Str(N,TEXT("type"))==TEXT("action"))
		{
			const FString Name=Str(*Obj(N,TEXT("params")),TEXT("do"));
			Handlers.SetStringField(Name,OwnerOf(Name));
		}
		for (const auto& Child : Arr(N,TEXT("children"))) PinHandlers(Handlers,*AsRow(Child));
	}

	bool Compile(FESGContext& C, const FRow& Definition, FRow& Owner, FRow& Build)
	{
		auto Expanded = Clone(Definition);
		if (!ExpandTemplates(C, *Expanded)) return false;
		const auto& Def = *Expanded;
		const auto* Entry = Obj(Def, TEXT("root"));
		if (!Entry) return C.Fail(TEXT("missing_entry"));
		auto Root = Clone(*Entry);
		auto* Catalog = Obj(Def, TEXT("modifiers"));
		TArray<FGrant> Grants;
		if (Catalog)
		{
			for (const auto& Pair : Catalog->Values)
			{
				const auto* Modifier = AsRow(Pair.Value);
				if (!Id(Pair.Key) || !Modifier || !Modifier->HasTypedField<EJson::Array>(TEXT("ops")) ||
					!OptionalIntegers(*Modifier, {TEXT("priority")}, MIN_int32, MAX_int32) ||
					!OptionalFields(*Modifier, EJson::Object, {TEXT("applies")})) return C.Fail(TEXT("invalid_modifier"));
				FGrant Grant{Pair.Key, MAX_int64, Int(*Modifier, TEXT("priority")), 0, Modifier};
				for (const auto& Src : Ensure(Owner, TEXT("sources")).Values)
				{
					const auto& S = *AsRow(Src.Value);
					if (const auto* Stacks = Obj(S, TEXT("grants")))
					{
						const int64 Count = Int(*Stacks, Pair.Key);
						if (!Count) continue;
						Grant.Layer = FMath::Min(Grant.Layer, Int(S, TEXT("layer")));
						Grant.Stacks += Count;
						auto& Sources = Ensure(Ensure(Ensure(Build, TEXT("provenance")), Pair.Key), TEXT("sources"));
						auto& Contribution = Ensure(Sources, Src.Key);
						Contribution.SetNumberField(TEXT("count"), Count);
						Contribution.SetNumberField(TEXT("layer"), Int(S, TEXT("layer")));
						Contribution.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")));
					}
				}
				if (Grant.Stacks > 256) return C.Fail(TEXT("stack_limit"));
				if (Grant.Stacks) Grants.Add(Grant);
			}
		}
		Grants.Sort([](const FGrant& L, const FGrant& R)
		{
			if (L.Layer != R.Layer) return L.Layer < R.Layer;
			return L.Priority == R.Priority ? L.Name.Compare(R.Name, ESearchCase::CaseSensitive) < 0 : L.Priority < R.Priority;
		});
		int32 Budget = 16384;
		FList Rules;
		auto LocateAll = [&](const FRow& Filter, TArray<FRow*>& Matches)
		{
			if (!IdList(Filter, TEXT("all_tags")) || !IdList(Filter, TEXT("any_tags")) || !IdList(Filter, TEXT("without_tags")) || !IdList(Filter, TEXT("path_tags")) ||
				!OptionalIds(Filter, {TEXT("tag"), TEXT("id"), TEXT("type"), TEXT("edge")})) return false;
			for (const auto& Pair : Filter.Values)
				if (Pair.Key != TEXT("tag") && Pair.Key != TEXT("id") && Pair.Key != TEXT("type") && Pair.Key != TEXT("edge") &&
					Pair.Key != TEXT("occurrence") && Pair.Key != TEXT("all_tags") && Pair.Key != TEXT("any_tags") &&
					Pair.Key != TEXT("without_tags") && Pair.Key != TEXT("path_tags")) return false;
			if (!Locate(*Root, Filter, Matches, 0, Budget)) return false;
			for (const auto& V : Rules)
				if (!Locate(Ensure(*V->AsObject(), TEXT("node")), Filter, Matches, 0, Budget,
					Str(*V->AsObject(), TEXT("modifier")) + TEXT("|") + Str(*V->AsObject(), TEXT("key")))) return false;
			return true;
		};
		struct FNumeric { const FRow* Edit; int64 Count; FString From; };
		TArray<FNumeric> Numeric;
		auto Apply = [&](const FRow& Op, int64 Stacks, const FString& From)
		{
			const auto* Target = Obj(Op, TEXT("target"));
			TArray<FRow*> Matches;
			if (!Target || !LocateAll(*Target, Matches)) return false;
			const FString Mode = Str(Op, TEXT("match"), TEXT("all"));
			if (Mode != TEXT("all") && Mode != TEXT("first") && Mode != TEXT("exact")) return false;
			if (Mode == TEXT("exact") && Matches.Num() != 1) return false;
			if (Mode == TEXT("first") && Matches.Num() > 1) Matches.SetNum(1);
			const FString Kind = Str(Op, TEXT("op"));
			// A replacement must never release a later, nested match.
			if (Matches.Num() > 1 && (Kind == TEXT("wrap") || Kind == TEXT("replace")))
			{
				for (auto* N : Matches)
				{
					TArray<FRow*> Below;
					if (!Locate(*N, FRow{}, Below, 0, Budget)) return false;
					for (auto* Child : Below) if (Child != N && Matches.Contains(Child)) return false;
				}
			}
			FString Origin;
			if (Int(Def,TEXT("addressing"))==2 && Kind!=TEXT("stat") && Kind!=TEXT("weight"))
			{
				if (!Id(Str(Op,TEXT("key")))) return false;
				Origin=From+TEXT("|")+Str(Op,TEXT("key"));
			}
			for (auto* N : Matches) if (!Edit(*N, Op, Stacks, Origin)) return false;
			auto& Info = Ensure(Ensure(Build, TEXT("provenance")), From);
			Info.SetNumberField(TEXT("matches"), Int(Info, TEXT("matches")) + Matches.Num());
			return true;
		};
		for (const auto& Grant : Grants)
		{
			auto& Info = Ensure(Ensure(Build, TEXT("provenance")), Grant.Name);
			if (const auto* Applies = Obj(*Grant.Definition, TEXT("applies")))
			{
				TArray<FRow*> Matches;
				if (!LocateAll(*Applies, Matches)) return C.Fail(TEXT("compiler_budget"));
				if (Matches.IsEmpty()) { Info.SetBoolField(TEXT("eligible"), false); continue; }
			}
			Info.SetBoolField(TEXT("eligible"), true);
			TSet<FString> Keys;
			Ensure(Build, TEXT("stacks")).SetNumberField(Grant.Name, Grant.Stacks);
			for (const auto& V : Arr(*Grant.Definition, TEXT("ops")))
			{
				const auto* Op = AsRow(V);
				if (!Op) return C.Fail(TEXT("invalid_modifier"));
				const FString Kind = Str(*Op, TEXT("op"));
				if (Op->HasField(TEXT("key")))
				{
					const FString Key = Str(*Op, TEXT("key"));
					if (!Id(Key) || Keys.Contains(Key)) return C.Fail(TEXT("duplicate_operation"));
					Keys.Add(Key);
				}
				if (Kind == TEXT("rule"))
				{
					double Frequency = 0, Chance = 0, Factor = 0;
					if (!Obj(*Op, TEXT("node")) || !Id(Str(*Op, TEXT("key"))) || !Id(Str(*Op, TEXT("event"))) ||
						!ResolveNumber(*Op, TEXT("frequency"), Grant.Stacks, 1., Frequency) || static_cast<int32>(Frequency) != Frequency ||
						(!Obj(*Op, TEXT("frequency")) && Frequency < 1) ||
						!ResolveNumber(*Op, TEXT("chance"), Grant.Stacks, 1., Chance) || Chance < 0 ||
						!ResolveNumber(*Op, TEXT("factor"), Grant.Stacks, 1., Factor) || Factor < 0 || Factor > 64 ||
						!OptionalIntegers(*Op, {TEXT("cooldown")}, 0, MAX_int32) || !OptionalIds(*Op, {TEXT("source"),TEXT("slot")}) || !IdList(*Op,TEXT("path_tags")) || !OptionalFields(*Op,EJson::Boolean,{TEXT("defer")}) ||
						!OptionalIntegers(*Op, {TEXT("generation")}, 0, 4) || Rules.Num() >= 32)
						return C.Fail(TEXT("invalid_reaction"));
					auto Rule = Clone(*Op);
					if (!FoldInsertion(Ensure(*Rule,TEXT("node")),Grant.Stacks)) return C.Fail(TEXT("invalid_reaction"));
					Rule->SetNumberField(TEXT("frequency"), FMath::Max(1., Frequency));
					Rule->SetNumberField(TEXT("chance"), Chance);
					Rule->SetNumberField(TEXT("factor"), Factor);
					Info.SetNumberField(TEXT("matches"), Int(Info, TEXT("matches")) + 1);
					Rule->SetStringField(TEXT("modifier"), Grant.Name);
					Rules.Add(MakeShared<FJsonValueObject>(Rule));
				}
				else if (Kind == TEXT("stat")) Numeric.Add(FNumeric{Op, Grant.Stacks, Grant.Name});
				else if (Kind != TEXT("child") && Kind != TEXT("wrap") && Kind != TEXT("replace") &&
					Kind != TEXT("entry") && Kind != TEXT("weight")) return C.Fail(TEXT("invalid_edit"));
				else if (!Apply(*Op, Grant.Stacks, Grant.Name)) return C.Fail(TEXT("invalid_edit"));
			}
		}
		for (const auto& Pair : Numeric) if (!Apply(*Pair.Edit, Pair.Count, Pair.From)) return C.Fail(TEXT("invalid_stat"));
		int32 Work = 0;
		Budget = 256;
		if (!Validate(*Root, 0, Budget, Work)) return C.Fail(TEXT("invalid_graph"));
		if (!CheckFlow(*Root,Def)) return C.Fail(TEXT("invalid_flow"));
		auto& Handlers=Ensure(Build,TEXT("handlers"));
		PinHandlers(Handlers,*Root);
		for (const auto* Field : {TEXT("costs"),TEXT("target_costs"),TEXT("permission"),TEXT("reserve"),TEXT("on_cancel"),TEXT("on_finish")})
			for (const auto& V : Arr(Def,Field))
			{
				const auto Name=Str(*AsRow(V),TEXT("do"));
				Handlers.SetStringField(Name,OwnerOf(Name));
			}
		for (const auto& V : Rules)
		{
			int32 RuleCost = 0;
			const auto& Reaction = *Obj(*V->AsObject(), TEXT("node"));
			if (!Validate(Reaction, 0, Budget, RuleCost) || !CheckFlow(Reaction,Def)) return C.Fail(TEXT("invalid_reaction"));
			PinHandlers(Handlers,Reaction);
		}
		Build.SetObjectField(TEXT("root"), Root);
		Build.SetArrayField(TEXT("rules"), Rules);
		Build.SetNumberField(TEXT("work"), Work);
		for (const TCHAR* Field : { TEXT("generation_limit"), TEXT("costs"), TEXT("target_costs"), TEXT("permission"), TEXT("lock_ms"), TEXT("targets"), TEXT("interval"), TEXT("warmup"), TEXT("pulses"), TEXT("wait_for"),
			TEXT("coefficient"), TEXT("grace_ms"), TEXT("target_min"), TEXT("target_limit"), TEXT("callbacks"), TEXT("scope"),TEXT("memory_key"),TEXT("reserve"),TEXT("on_cancel"),TEXT("on_finish") })
			if (Def.HasField(Field)) Build.SetField(Field, Def.Values[Field]);
		return true;
	}

	// Take an immutable sample in world centimeters. Opaque objects, extra
	// payloads and nonfinite coordinates must never reach a delayed provider.
	static bool ValidPoint(const FRow* Point)
	{
		if (!Point || Point->Values.Num()!=3) return false;
		for (const auto* Axis : {TEXT("x"),TEXT("y"),TEXT("z")})
			if (FMath::Abs(Num(*Point,Axis,1.e15)) > 1.e12) return false;
		return true;
	}

	// Limit the typed reaction context to the originating evidence. In particular
	// the frozen program and private stream state stay out of provider inputs.
	static FNode CauseOf(const FRow& Job)
	{
		auto Context = MakeShared<FRow>();
		for (const auto* Field : {TEXT("activation"),TEXT("issuer"),TEXT("signal"),TEXT("target"),TEXT("target_generation"),
			TEXT("pulse"),TEXT("generation"),TEXT("rule_key"),TEXT("source"),TEXT("slot"),TEXT("occurrence"),
			TEXT("coefficient"),TEXT("incoming"),TEXT("eligible"),TEXT("draw"),TEXT("draw_version"),TEXT("event_point"),
			TEXT("event_id"),TEXT("origin_seq")})
			if (Job.HasField(Field)) Context->SetField(Field,Job.TryGetField(Field));
		return Context;
	}

	struct FSignal
	{
		FString Name, Source, Address, Target;
		int32 Generation;
		double Coefficient;
		FString Slot;
		TSet<FString> Path;
		TSharedPtr<FRow> Point = nullptr;
	};

	static bool MatchesSignal(const FRow& Build, const FRow& Rule, const FSignal& E)
	{
		return E.Generation < Int(Build,TEXT("generation_limit"),4) && E.Generation <= Int(Rule,TEXT("generation")) &&
			E.Name == Str(Rule,TEXT("event")) &&
			(!Rule.HasField(TEXT("source")) || Str(Rule,TEXT("source")) == E.Source) &&
			(!Rule.HasField(TEXT("occurrence")) || Str(Rule,TEXT("occurrence")) == E.Address) &&
			(!Rule.HasField(TEXT("slot")) || Str(Rule,TEXT("slot")) == E.Slot) &&
			!Arr(Rule,TEXT("path_tags")).ContainsByPredicate([&](const auto& Tag){return !E.Path.Contains(Tag->AsString());});
	}

	// Count the largest path through a reaction, including future callbacks.
	// Saturate at the first impossible value. No multiplier can exceed 64.
	struct FWorkBound
	{
		int32 Visits = 0, Jobs = 0;
		void Add(FWorkBound Cost, int32 Times = 1)
		{
			Visits = FMath::Min(193, Visits + Times * Cost.Visits);
			Jobs = FMath::Min(65, Jobs + Times * Cost.Jobs);
		}
	};

	struct FReactionBounds
	{
		const FRow& Build;
		TMap<FString,FWorkBound> Memo;

		FWorkBound Reaction(const FRow& Rule, int32 Generation)
		{
			const auto* Child = Obj(Rule,TEXT("node"));
			if (!Child || Generation < 1 || Generation > 4) return {193,65};
			// Each reaction resets its path and occurrence namespace. Its children
			// depend on the rule and generation, never the source node's position.
			const FString Key = Str(Rule,TEXT("modifier")) + TEXT("|") + Str(Rule,TEXT("key"));
			const FString CacheKey = Key + TEXT("|") + LexToString(Generation);
			if (const auto* Known = Memo.Find(CacheKey)) return *Known;
			const auto Result = Node(*Child,Key,Generation,Num(Rule,TEXT("factor"),1.) > 0.);
			Memo.Add(CacheKey,Result);
			return Result;
		}

		FWorkBound Node(const FRow& N, const FString& Parent, int32 Generation, bool bCanFire,
			TSet<FString> Path = {}, int32 Depth = 0)
		{
			if (Depth > 16) return {193,65};
			for (const auto& Tag : Arr(N,TEXT("tags"))) Path.Add(Tag->AsString());
			const FString Type = Str(N,TEXT("type")), Address = Occurrence(N,Parent);
			const bool bChoice = Type == TEXT("cycle") || Type == TEXT("weighted") || Type == TEXT("branch") || Type == TEXT("periodic");
			FWorkBound Children;
			for (const auto& V : Arr(N,TEXT("children")))
			{
				const auto* Child = AsRow(V);
				if (!Child) return {193,65};
				const auto Cost = Node(*Child,BaseOf(*Child,Parent,Address),Generation,bCanFire,Path,Depth+1);
				if (bChoice)
				{
					Children.Visits = FMath::Max(Children.Visits,Cost.Visits);
					Children.Jobs = FMath::Max(Children.Jobs,Cost.Jobs);
				}
				else Children.Add(Cost);
			}
			FWorkBound Bound{1,0};
			const auto* Params = Obj(N,TEXT("params"));
			const auto Times = Type == TEXT("repeat") && Params ? Int(*Params,TEXT("times")) : 1;
			if (Times < 1 || Times > 64) return {193,65};
			Bound.Add(Children,int32(Times));
			if (!bCanFire || !N.HasField(TEXT("event"))) return Bound;
			const FSignal E{Str(N,TEXT("event")),Str(N,TEXT("id")),Address,{},Generation,1.,Edge(N),MoveTemp(Path)};
			for (const auto& V : Arr(Build,TEXT("rules")))
			{
				const auto& Rule = *AsRow(V);
				if (!MatchesSignal(Build,Rule,E) || Num(Rule,TEXT("chance"),1.) <= 0.) continue;
				// Delay, frequency and cooldown cannot guarantee a smaller upper bound.
				if (Bool(Rule,TEXT("defer"))) Bound.Add({1,1});
				Bound.Add(Reaction(Rule,Generation+1));
			}
			return Bound;
		}

		bool Fits(FESGContext& C, const FRow& Activation, int64 Pulse, int64 Remaining, int32 Targets)
		{
			FWorkBound Total;
			if (Targets)
				Total.Add(Node(*Obj(Build,TEXT("root")),TEXT("root"),0,Num(Build,TEXT("coefficient"),1.) > 0.),Targets);
			// The activation shares its queue across all pulses. Visit counts belong
			// only to the originating pulse. Include the current head until it commits.
			if (const auto* Queue = Obj(Activation,TEXT("outbox")))
			{
				for (const auto& Pair : Queue->Values)
				{
					const auto* Job = AsRow(Pair.Value);
					const auto* Rule = Job ? Obj(*Job,TEXT("rule")) : nullptr;
					if (!Rule || !Positive(*Job,TEXT("generation"),0,4)) return C.Fail(TEXT("invalid_reaction"));
					auto Cost = Reaction(*Rule,int32(Int(*Job,TEXT("generation"))));
					if (Int(*Job,TEXT("pulse")) != Pulse) Cost.Visits = 0;
					Total.Add({0,1});
					Total.Add(Cost);
				}
			}
			if (Total.Visits > Remaining) return C.Fail(TEXT("action_budget"));
			return Total.Jobs <= 64 || C.Fail(TEXT("reaction_limit"));
		}
	};

	struct FExecution
	{
		FESGContext& C;
		FRow& Memory;
		FString Seed;
		TArray<FSignal> Signals;
		TMap<FString, int32> Ordinals;
		FRow Values;
		FList Trace;
		const FRow* Locks = nullptr;
		bool bTrace = false;
		bool bTruncated = false;
		int32 Remaining = 192;
		FRow* Activation = nullptr;
		int64 Pulse = 0;
		const FRow* Sample = nullptr;
		const FRow* Trigger = nullptr;

		FString Stream(const FString& Key)
		{
			return Seed + TEXT("|") + Key + TEXT("|") + LexToString(++Ordinals.FindOrAdd(Key));
		}

		bool Run(const FRow& N, const FString& Parent, const FString& Target, int32 Index, int32 Count, int32 Generation, double Coefficient, TSet<FString> Path = {})
		{
			for (const auto& Tag : Arr(N,TEXT("tags"))) Path.Add(Tag->AsString());
			if (--Remaining < 0) return C.Fail(TEXT("action_budget"));
			const FString Type = Str(N, TEXT("type")), Key = Str(N, TEXT("id"));
			const FString Address = Occurrence(N,Parent);
			const auto& Children = Arr(N, TEXT("children"));
			auto RunChild=[&](const FValue& Value)
			{
				const auto& Child=*AsRow(Value);
				return Run(Child,BaseOf(Child,Parent,Address),Target,Index,Count,Generation,Coefficient,Path);
			};
			const auto* Params = Obj(N, TEXT("params"));
			const auto* Point = Trigger ? Obj(*Trigger,TEXT("event_point")) : Sample;
			TSharedPtr<FRow> Contact;
			if (Type == TEXT("action"))
			{
				auto Call = Clone(*Params);
				const auto* ValuesByName=Activation ? Obj(*Activation,TEXT("answers")) : nullptr;
				if (!BindInputs(N, *Call, Values, ValuesByName)) return C.Fail(TEXT("invalid_input"));
				for (auto& Pair : Call->Values)
				{
					if (Pair.Value->Type != EJson::String) continue;
					const FString Token = Pair.Value->AsString();
					if (Token == TEXT("$event_point") || Token == TEXT("$trigger"))
					{
						const auto* Evidence = Token == TEXT("$trigger") ? Trigger : Point;
						if (!Evidence) return C.Fail(TEXT("missing_trigger_context"));
						Pair.Value = MakeShared<FJsonValueObject>(Clone(*Evidence));
					}
					else if (Token.StartsWith(TEXT("$answer:"),ESearchCase::CaseSensitive))
					{
						if (!ValuesByName || !ValuesByName->HasField(Token.Mid(8))) return C.Fail(TEXT("missing_answer"));
						Pair.Value=ValuesByName->TryGetField(Token.Mid(8));
					}
					else if (Token == TEXT("$target") || Token == TEXT("$issuer"))
						Pair.Value = MakeShared<FJsonValueString>(Token == TEXT("$target") ? Target : C.Issuer);
				}
				if (Bool(N, TEXT("shared")))
				{
					const int64 Amount = Int(*Call, TEXT("amount"), -1);
					if (Amount < 0) return C.Fail(TEXT("invalid_share"));
					Call->SetNumberField(TEXT("amount"), Amount / Count + (Index < Amount % Count));
				}
				if (!C.Run(Str(*Call, TEXT("do")), *Call)) return false;
				if (!CaptureOutputs(N, *C.Output, Values)) return C.Fail(TEXT("invalid_output"));
				if (N.HasField(TEXT("point_from")))
				{
					const auto* Output = Obj(*C.Output,Str(N,TEXT("point_from")));
					if (!ValidPoint(Output)) return C.Fail(TEXT("invalid_event_point"));
					if (Trigger && Point && Json(*Output)!=Json(*Point)) return C.Fail(TEXT("event_point_changed"));
					Contact = Clone(*Output);
				}
			}
			if (Type == TEXT("periodic"))
			{
				auto& Visits = Ensure(Memory,TEXT("periodic"));
				const int64 Visit = Int(Visits, Address) + 1;
				if (Visit > 9007199254740991LL) return C.Fail(TEXT("counter_limit"));
				Visits.SetNumberField(Address, Visit);
				const int32 Selected = Visit % Int(*Params, TEXT("frequency")) == 0 ? 0 : 1;
				if (!RunChild(Children[Selected])) return false;
			}
			else if (Type == TEXT("branch"))
			{
				bool bPass = false;
				if (!TestCondition(C, N, bPass) ||
					!RunChild(Children[bPass ? 0 : 1])) return false;
			}
			else if (Type == TEXT("cycle") || Type == TEXT("weighted"))
			{
				TArray<int32> Eligible;
				FList Order;
				uint32 Total = 0;
				for (int32 I = 0; I < Children.Num(); ++I)
				{
					const auto& Child = *AsRow(Children[I]);
					Order.Add(MakeShared<FJsonValueString>(Edge(Child)));
					bool bAllowed = true;
					if (Str(Child, TEXT("type")) != TEXT("branch") && !TestCondition(C, Child, bAllowed)) return false;
					if (!bAllowed) continue;
					Eligible.Add(I);
					Total += static_cast<uint32>(Int(Child, TEXT("weight"), 1));
				}
				if (Eligible.IsEmpty()) return C.Fail(TEXT("empty_choice"));
				int32 Selected = Eligible[0];
				if (Type == TEXT("cycle"))
				{
					auto& Cycles = Ensure(Memory, TEXT("cycles"));
					auto& Orders = Ensure(Memory, TEXT("orders"));
					const FString Last = Str(Cycles, Address);
					const auto& Previous = Arr(Orders, Address);
					const auto FindLast = [&](const FValue& V){ return V->AsString() == Last; };
					const int32 Current = Order.IndexOfByPredicate(FindLast);
					const int32 Prior = Previous.IndexOfByPredicate(FindLast);
					if ((Prior == INDEX_NONE || Previous.Num() == 1) && Current != INDEX_NONE)
					{
						for (int32 I : Eligible) if (I > Current) { Selected = I; break; }
					}
					else if (Prior != INDEX_NONE)
					{
						for (int32 Offset = 1; Offset < Previous.Num(); ++Offset)
						{
							const FString Successor = Previous[(Prior + Offset) % Previous.Num()]->AsString();
							const auto* Found = Eligible.FindByPredicate([&](int32 I){ return Order[I]->AsString() == Successor; });
							if (Found) { Selected = *Found; break; }
						}
					}
					Cycles.SetStringField(Address, Order[Selected]->AsString());
					Orders.SetArrayField(Address, Order);
				}
				else
				{
					if (!Total) return C.Fail(TEXT("empty_choice"));
					const auto* Binding=Locks ? Obj(*Locks,Target) : nullptr;
					auto Purpose=Address + TEXT("|") + Target;
					if (Binding && Activation && Int(*Activation,TEXT("draw_version"))>=2)
						Purpose+=TEXT("|")+LexToString(Int(*Binding,TEXT("generation")))+TEXT("|")+LexToString(Generation);
					int64 Roll = Draw(Stream(Purpose), Total);
					for (int32 I : Eligible)
						if ((Roll -= Int(*AsRow(Children[I]), TEXT("weight"), 1)) < 0) { Selected = I; break; }
				}
				if (!RunChild(Children[Selected])) return false;
			}
			else
			{
				const int64 Repeats = Type == TEXT("repeat") ? Int(*Params, TEXT("times")) : 1;
				for (int32 I = 0; I < Repeats; ++I)
					for (const auto& V : Children)
						if (!RunChild(V)) return false;
			}
			if (N.HasField(TEXT("event")))
			{
				if (!Contact && Point) Contact = Clone(*Point);
				Signals.Add(FSignal{Str(N, TEXT("event")), Key, Address, Target, Generation, Coefficient,Edge(N),MoveTemp(Path),MoveTemp(Contact)});
			}
			return true;
		}

		bool Drain(const FRow& Build)
		{
			for (int32 I = 0; I < Signals.Num(); ++I)
			{
				const FSignal E = Signals[I]; // A reaction can grow the queue.
				for (const auto& V : Arr(Build, TEXT("rules")))
				{
					const auto& Rule = *AsRow(V);
					if (!MatchesSignal(Build,Rule,E)) continue;
					const FString Key = Str(Rule, TEXT("modifier")) + TEXT("|") + Str(Rule, TEXT("key"));
					auto& Saved = Ensure(Ensure(Memory, TEXT("reactions")), Key);
					const int64 Count = Int(Saved, TEXT("count")) + 1;
					if (Count > 9007199254740991LL) return C.Fail(TEXT("counter_limit"));
					Saved.SetNumberField(TEXT("count"), Count);
					const double Chance = FMath::Clamp(Num(Rule, TEXT("chance"), 1.) * E.Coefficient, 0., 1.);
					const auto* Lock = Locks ? Obj(*Locks, E.Target) : nullptr;
					const int64 Epoch = Lock ? Int(*Lock, TEXT("generation")) : 0;
					int64 Roll = -1;
					const TCHAR* Outcome = TEXT("fired");
					if (Count % Int(Rule, TEXT("frequency"), 1)) Outcome = TEXT("frequency");
					else if (C.Now < Int(Saved, TEXT("next"))) Outcome = TEXT("cooldown");
					else
					{
						const FString Purpose = Key + TEXT("|") + E.Address + TEXT("|") + E.Target + TEXT("|") +
							LexToString(Epoch) + TEXT("|") + LexToString(E.Generation);
						Roll = Draw(Stream(Activation && Int(*Activation,TEXT("draw_version"),1)>=2 ? Purpose : Key+TEXT("|")+E.Target));
						if (Roll >= Chance * 1000000.) Outcome = TEXT("miss");
					}
					if (bTrace && Trace.Num() < 32)
					{
						auto Row = MakeShared<FRow>();
						Row->SetStringField(TEXT("rule"), Key);
						Row->SetStringField(TEXT("event"), E.Name);
						Row->SetStringField(TEXT("address"), E.Address);
						Row->SetStringField(TEXT("source"), E.Source);
						if (E.Point) Row->SetObjectField(TEXT("event_point"),E.Point.ToSharedRef());
						Row->SetStringField(TEXT("target"), E.Target);
						Row->SetNumberField(TEXT("target_generation"), Epoch);
						Row->SetNumberField(TEXT("generation"), E.Generation);
						Row->SetNumberField(TEXT("eligible"), Count);
						Row->SetNumberField(TEXT("chance"), Chance);
						Row->SetStringField(TEXT("outcome"), Outcome);
						Row->SetStringField(TEXT("slot"),E.Slot);
						Row->SetNumberField(TEXT("incoming"),E.Coefficient);
						Row->SetNumberField(TEXT("outgoing"),E.Coefficient*Num(Rule,TEXT("factor"),1));
						Row->SetNumberField(TEXT("draw_version"),Activation ? Int(*Activation,TEXT("draw_version"),1) : 1);
						if (Roll >= 0) Row->SetNumberField(TEXT("draw"), Roll);
						Trace.Add(MakeShared<FJsonValueObject>(Row));
					}
					else if (bTrace) bTruncated = true;
					if (Roll < 0 || Roll >= Chance * 1000000.) continue;
					Saved.SetNumberField(TEXT("next"), C.Now + Int(Rule, TEXT("cooldown")));
					const double Factor = Num(Rule, TEXT("factor"), 1.);
					FRow Cause;
					Cause.SetStringField(TEXT("activation"),Activation ? Str(*Activation,TEXT("activation")) : FString());
					Cause.SetStringField(TEXT("issuer"),C.Issuer);
					Cause.SetStringField(TEXT("signal"),E.Name);
					Cause.SetStringField(TEXT("source"),E.Source);
					Cause.SetStringField(TEXT("slot"),E.Slot);
					Cause.SetStringField(TEXT("target"),E.Target);
					Cause.SetStringField(TEXT("rule_key"),Key);
					Cause.SetStringField(TEXT("occurrence"),E.Address);
					Cause.SetNumberField(TEXT("pulse"),Pulse);
					Cause.SetNumberField(TEXT("generation"),E.Generation+1);
					Cause.SetNumberField(TEXT("target_generation"),Epoch);
					Cause.SetNumberField(TEXT("incoming"),E.Coefficient);
					Cause.SetNumberField(TEXT("coefficient"),E.Coefficient*Factor);
					Cause.SetNumberField(TEXT("eligible"),Count);
					Cause.SetNumberField(TEXT("draw"),Roll);
					Cause.SetNumberField(TEXT("draw_version"),Activation ? Int(*Activation,TEXT("draw_version"),1) : 1);
					if (E.Point) Cause.SetObjectField(TEXT("event_point"),E.Point.ToSharedRef());
					if (Bool(Rule,TEXT("defer")))
					{
						if (!Activation || --Remaining<0) return C.Fail(TEXT("action_budget"));
						auto& S=*Activation;
						auto& Queue=Ensure(S,TEXT("outbox"));
						if (Queue.Values.Num()>=64) return C.Fail(TEXT("reaction_limit"));
						if (!S.HasField(TEXT("deferred_build"))) S.SetObjectField(TEXT("deferred_build"),Clone(Build));
						const int64 Number=Int(S,TEXT("queued"))+1;
						S.SetNumberField(TEXT("queued"),Number);
						auto& Job=Ensure(Queue,LexToString(Number));
						Job.Values=MoveTemp(Cause.Values);
						Job.SetNumberField(TEXT("seq"),Int(C.State(TEXT("rules")),TEXT("seq"))+C.Events.Num()+1);
						Job.SetNumberField(TEXT("origin_seq"),Int(Job,TEXT("seq")));
						Job.SetNumberField(TEXT("event_id"),Number);
						C.Emit(TEXT("dynamic_trigger_queued"),Job);
						Job.SetObjectField(TEXT("rule"),Clone(Rule));
						Job.SetStringField(TEXT("stream"),Stream(TEXT("deferred|")+Key+TEXT("|")+E.Address+TEXT("|")+E.Target+TEXT("|")+LexToString(Epoch)));
						auto& Budget=Ensure(Ensure(S,TEXT("budgets")),LexToString(Pulse));
						Budget.SetNumberField(TEXT("pending"),Int(Budget,TEXT("pending"))+1);
						continue;
					}

					Values.Values.Reset();
					TGuardValue<const FRow*> Context(Trigger,&Cause);
					if (!Run(*Obj(Rule, TEXT("node")), Key, E.Target, 0, 1, E.Generation + 1, E.Coefficient * Factor)) return false;
				}
			}
			return true;
		}
	};

	static FRow& Holder(FESGContext& C)
	{
		return Ensure(Ensure(C.State(TEXT("dynamic_actions")), TEXT("holders")), C.Issuer);
	}

	// Existing owner memory stays in place. Shared holders have their own
	// generation, independent of per-action reset generation and write revision.
	static bool SharedScope(const FString& Kind)
	{
		return Kind==TEXT("object") || Kind==TEXT("run") || Kind==TEXT("world");
	}

	static bool ScopeBinding(FESGContext& C,const FRow& A)
	{
		const auto Kind=Str(A,TEXT("scope")), ID=Str(A,TEXT("holder"));
		if (!SharedScope(Kind) || !Id(ID) || C.bResolvedIntent || C.CallingFeature!=TEXT("rules"))
			return C.Fail(TEXT("invalid_scope"));
		auto& Scopes=Ensure(C.State(TEXT("dynamic_actions")),TEXT("scopes"));
		const auto Key=Kind+TEXT("|")+ID;
		const auto* Prior=Obj(Scopes,Key);
		const bool Binding=C.Operation==TEXT("dynamic_scope_bind");
		if (Binding==bool(Prior) || Int(A,TEXT("scope_generation"),-1)!=(Prior ? Int(*Prior,TEXT("generation")) : 0))
			return C.Fail(TEXT("scope_changed"));
		const auto Policy=Binding ? Str(A,TEXT("transfer"),TEXT("carry")) : Str(*Prior,TEXT("transfer"));
		if ((Policy!=TEXT("carry") && Policy!=TEXT("clear") && Policy!=TEXT("rebind")) || (Kind!=TEXT("object") && Policy==TEXT("rebind")) ||
			!IdList(A,TEXT("members")) || (Kind==TEXT("run") && (Arr(A,TEXT("members")).IsEmpty() || Arr(A,TEXT("members")).Num()>64)) ||
			(Kind==TEXT("object") && !Id(Str(A,TEXT("owner")))) || (!Binding && A.HasField(TEXT("transfer")))) return C.Fail(TEXT("invalid_scope"));
		auto& Record=Ensure(Scopes,Key);
		if (Kind==TEXT("object"))
		{
			if (!Binding && Str(Record,TEXT("owner"))!=C.Issuer) return C.Fail(TEXT("not_owner"));
			Record.SetStringField(TEXT("owner"),Str(A,TEXT("owner")));
		}
		if (Kind==TEXT("run")) Record.SetArrayField(TEXT("members"),Arr(A,TEXT("members")));
		if (Policy==TEXT("clear")) Record.RemoveField(TEXT("memory"));
		Record.SetStringField(TEXT("transfer"),Policy);
		Record.SetNumberField(TEXT("generation"),Int(A,TEXT("scope_generation"))+1);
		C.Output->SetNumberField(TEXT("scope_generation"),Int(Record,TEXT("generation")));
		return true;
	}

	static FRow* ScopeMemory(FESGContext& C,FRow& S)
	{
		const auto Kind=Str(S,TEXT("scope"),TEXT("owner"));
		const auto Key=Str(S,TEXT("memory_key"),Str(S,TEXT("action")));
		if (!Id(Key)) { C.Fail(TEXT("invalid_scope")); return nullptr; }
		if (Kind==TEXT("activation"))
		{
			if (!Id(Str(S,TEXT("activation")))) { C.Fail(TEXT("invalid_scope")); return nullptr; }
			return &Ensure(S,TEXT("local_memory"));
		}
		if (Kind==TEXT("owner")) return &Ensure(Ensure(Holder(C),TEXT("memory")),Key);
		const auto Binding=Kind+TEXT("|")+Str(S,TEXT("holder"));
		auto& Scopes=Ensure(C.State(TEXT("dynamic_actions")),TEXT("scopes"));
		if (!SharedScope(Kind) || !Obj(Scopes,Binding)) { C.Fail(TEXT("invalid_scope")); return nullptr; }
		auto& Scope=Ensure(Scopes,Binding);
		if (Int(Scope,TEXT("generation"))!=Int(S,TEXT("scope_generation"))) { C.Fail(TEXT("scope_changed")); return nullptr; }
		if ((Kind==TEXT("object") && Str(Scope,TEXT("owner"))!=C.Issuer) ||
			(Kind==TEXT("run") && !Arr(Scope,TEXT("members")).ContainsByPredicate([&](const auto& V){return V->AsString()==C.Issuer;})))
		{ C.Fail(TEXT("not_owner")); return nullptr; }
		if (Str(Scope,TEXT("transfer"))==TEXT("rebind"))
			return &Ensure(Ensure(Ensure(Scope,TEXT("bound")),C.Issuer),Key);
		return &Ensure(Ensure(Scope,TEXT("memory")),Key);
	}

	static FRow* AddressMemory(FESGContext& C,const FRow& A)
	{
		const auto Kind=Str(A,TEXT("scope"),TEXT("owner"));
		if (Kind==TEXT("activation"))
		{
			auto& Acts=Ensure(C.State(TEXT("dynamic_actions")),TEXT("activations"));
			const auto ID=Str(A,TEXT("activation"));
			const auto* Prior=Obj(Acts,ID);
			if (!Prior || Str(*Prior,TEXT("issuer"))!=C.Issuer || Str(*Prior,TEXT("scope"))!=Kind)
			{ C.Fail(TEXT("activation_unavailable")); return nullptr; }
			return ScopeMemory(C,Ensure(Acts,ID));
		}
		FRow Address;
		for (const auto* Field : {TEXT("scope"),TEXT("holder"),TEXT("scope_generation"),TEXT("action"),TEXT("memory_key")})
			if (A.HasField(Field)) Address.SetField(Field,A.TryGetField(Field));
		return ScopeMemory(C,Address);
	}

	static bool ScopeInfo(FESGContext& C,const FRow& A)
	{
		if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
		const auto* Memory=AddressMemory(C,A);
		if (!Memory) return false;
		C.Output=Clone(*Memory);
		C.Output->SetNumberField(TEXT("generation"),Int(*Memory,TEXT("generation")));
		C.Output->SetNumberField(TEXT("memory_revision"),Int(*Memory,TEXT("revision")));
		return true;
	}

	static bool MigrateWait(FESGContext& C,const FRow& A)
	{
		const auto From=Str(A,TEXT("from")), To=Str(A,TEXT("to")), ID=Str(A,TEXT("activation"));
		auto& Acts=Ensure(C.State(TEXT("dynamic_actions")),TEXT("activations"));
		if (C.bResolvedIntent || C.CallingFeature!=TEXT("rules") || !Id(From) || !Id(To) || !Obj(Acts,ID))
			return C.Fail(TEXT("invalid_slot"));
		auto& S=Ensure(Acts,ID);
		if (Str(S,TEXT("phase"))!=TEXT("active") || Str(S,TEXT("issuer"))!=C.Issuer || Int(S,TEXT("revision"))!=Int(A,TEXT("revision")))
			return C.Fail(TEXT("activation_changed"));
		auto& Pending=Ensure(S,TEXT("pending"));
		auto& Build=Ensure(S,TEXT("build"));
		const auto& Prior=Arr(Build,TEXT("wait_for"));
		if (!Pending.HasField(From) || Prior.ContainsByPredicate([&](const auto& V){return V->AsString()==To;}))
			return C.Fail(TEXT("invalid_slot"));
		auto Rename=[&](FRow& Map)
		{
			if (!Map.HasField(From)) return;
			auto Stored=Map.TryGetField(From);
			Map.RemoveField(From);
			Map.SetField(To,Stored);
		};
		Rename(Pending);
		Rename(Ensure(Build,TEXT("callbacks")));
		Rename(Ensure(S,TEXT("bound")));
		// Result names remain stable across slot renames.
		FList Updated=Prior;
		for (auto& V : Updated) if (V->AsString()==From) V=MakeShared<FJsonValueString>(To);
		Build.SetArrayField(TEXT("wait_for"),Updated);
		S.SetNumberField(TEXT("revision"),Int(S,TEXT("revision"))+1);
		C.Output->SetNumberField(TEXT("revision"),Int(S,TEXT("revision")));
		return true;
	}

	// Handles belonging to inventory, interactions and other providers are
	// resolved in their own commands. Releasing and cancellation share a plan.
	static bool Lifecycle(FESGContext& C,const FRow& S,const FRow& Build,const FString& Field)
	{
		for (const auto& V : Arr(Build,Field))
		{
			if (!AsRow(V)) return C.Fail(TEXT("invalid_steps"));
			auto Command=Clone(*AsRow(V));
			// A missing main provider must not prevent cancelling a hold owned
			// by someone else. Only the lifecycle command in use must still match.
			const auto Name=Str(*Command,TEXT("do"));
			if (const auto* Owners=Obj(Build,TEXT("handlers")))
				if (!Id(Str(*Owners,Name)) || OwnerOf(Name)!=Str(*Owners,Name))
					return C.Fail(TEXT("handler_changed"));
			for (auto& Pair : Command->Values)
				if (Pair.Value->Type==EJson::String)
				{
					if (Pair.Value->AsString()==TEXT("$activation")) Pair.Value=MakeShared<FJsonValueString>(Str(S,TEXT("activation")));
					else if (Pair.Value->AsString()==TEXT("$issuer")) Pair.Value=MakeShared<FJsonValueString>(C.Issuer);
				}
			if (!C.Run(Str(*Command,TEXT("do")),*Command)) return false;
		}
		return true;
	}

	static bool Dispatch(FESGContext& C,const FRow& A)
	{
		auto& All=Ensure(C.State(TEXT("dynamic_actions")),TEXT("activations"));
		const FString ID=Str(A,TEXT("activation"));
		if (C.bResolvedIntent || C.IsProviderReentry() || C.CallingFeature!=TEXT("rules") || !Obj(All,ID)) return C.Fail(TEXT("activation_unavailable"));
		auto& S=Ensure(All,ID);
		auto& Queue=Ensure(S,TEXT("outbox"));
		const int64 Number=Int(A,TEXT("event"));
		const auto Address=LexToString(Number);
		const auto* Job=Obj(Queue,Address);
		const auto* Build=Obj(S,TEXT("deferred_build"));
		if (!Job || !Build || Str(S,TEXT("issuer"))!=C.Issuer || Number!=Int(S,TEXT("through"))+1 ||
			Int(*Job,TEXT("seq"))!=Int(A,TEXT("seq"))) return C.Fail(TEXT("stale_reaction"));
		if (A.HasField(TEXT("event_point"))) return C.Fail(TEXT("event_point_changed"));
		auto Cause = CauseOf(*Job);
		Cause->SetStringField(TEXT("issuer"),C.Issuer);
		Cause->SetStringField(TEXT("activation"),ID);
		Cause->SetNumberField(TEXT("event_id"),Number);
		Cause->SetNumberField(TEXT("origin_seq"),Int(*Job,TEXT("seq")));
		if (!OptionalFields(A,EJson::Boolean,{TEXT("discard")}) || (Bool(A,TEXT("discard")) && !Id(Str(A,TEXT("reason")))))
			return C.Fail(TEXT("invalid_reaction"));
		const auto Origin=LexToString(Int(*Job,TEXT("pulse")));
		auto& Budgets=Ensure(S,TEXT("budgets"));
		auto& Budget=Ensure(Budgets,Origin);
		if (!Bool(A,TEXT("discard")))
		{
			if (!HandlersCurrent(*Build)) return C.Fail(TEXT("handler_changed"));
			if (Job->HasField(TEXT("event_point")) && !ValidPoint(Obj(*Job,TEXT("event_point"))))
				return C.Fail(TEXT("invalid_event_point"));
			const auto& Target=Str(*Job,TEXT("target"));
			FRow Locks;
			if (Int(*Job,TEXT("target_generation")))
			{
				const auto* Candidates=Obj(A,TEXT("candidates"));
				if (!Candidates || Int(*Candidates,Target)!=Int(*Job,TEXT("target_generation"))) return C.Fail(TEXT("stale_callback"));
				Ensure(Locks,Target).SetNumberField(TEXT("generation"),Int(*Job,TEXT("target_generation")));
			}
			auto* Memory=ScopeMemory(C,S);
			if (!Memory || Int(*Memory,TEXT("generation"))!=Int(S,TEXT("generation"))) return C.Fail(TEXT("scope_reset"));
			if (A.HasField(TEXT("memory_revision")) && Int(A,TEXT("memory_revision"),-1)!=Int(*Memory,TEXT("revision")))
				return C.Fail(TEXT("memory_changed"));
			if (!Steps(C,*Build,TEXT("permission"))) return false;
			const auto* PendingRule=Obj(*Job,TEXT("rule"));
			const int64 Remaining=Int(Budget,TEXT("remaining"),-1);
			if (!PendingRule || !Obj(*PendingRule,TEXT("node")) || Int(Budget,TEXT("pending"))<1 ||
				Remaining<0 || Remaining>192 || Int(*Job,TEXT("generation"))<1 ||
				Int(*Job,TEXT("generation"))>Int(*Build,TEXT("generation_limit"),4)) return C.Fail(TEXT("invalid_reaction"));
			const auto& Rule=*PendingRule;
			FReactionBounds Bounds{*Build,{}};
			if (!Bounds.Fits(C,S,Int(*Job,TEXT("pulse")),Remaining,0)) return false;
			FExecution Run{C,*Memory,Str(*Job,TEXT("stream")),{},{},{},{}};
			Run.Locks=&Locks;
			Run.Activation=&S;
			Run.Pulse=Int(*Job,TEXT("pulse"));
			Run.Remaining=int32(Remaining);
			Run.bTrace=Bool(S,TEXT("trace"));
			Run.Trigger=&Cause.Get();
			if (!Run.Run(*Obj(Rule,TEXT("node")),Str(*Job,TEXT("rule_key")),Target,0,1,Int(*Job,TEXT("generation")),Num(*Job,TEXT("coefficient"))) ||
				!Run.Drain(*Build)) return false;
			if (Int(*Memory,TEXT("generation"))!=Int(S,TEXT("generation"))) return C.Fail(TEXT("scope_reset"));
			Budget.SetNumberField(TEXT("remaining"),Run.Remaining);
			Memory->SetNumberField(TEXT("revision"),Int(*Memory,TEXT("revision"))+1);
			if (Run.bTrace)
			{
				S.SetArrayField(TEXT("reactions"),Run.Trace);
				S.SetBoolField(TEXT("truncated"),Run.bTruncated);
			}
		}
		if (Bool(A,TEXT("discard"))) Cause->SetStringField(TEXT("reason"),Str(A,TEXT("reason")));
		C.Emit(Bool(A,TEXT("discard")) ? TEXT("dynamic_trigger_discarded") : TEXT("dynamic_trigger_settled"),*Cause);
		S.SetNumberField(TEXT("through"),Number);
		const int64 Left=Int(Budget,TEXT("pending"))-1;
		if (Left>0) Budget.SetNumberField(TEXT("pending"),Left);
		else Budgets.RemoveField(Origin);
		Queue.RemoveField(Address);
		if (Queue.Values.IsEmpty() && Str(S,TEXT("phase"))!=TEXT("active")) S.RemoveField(TEXT("deferred_build"));
		C.Output=MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("through"),Number);
		C.Output->SetNumberField(TEXT("pending"),Queue.Values.Num());
		if (Bool(S,TEXT("trace")) && !Bool(A,TEXT("discard")))
		{
			C.Output->SetObjectField(TEXT("trigger"),Cause);
			C.Output->SetArrayField(TEXT("reactions"),Arr(S,TEXT("reactions")));
			C.Output->SetBoolField(TEXT("truncated"),Bool(S,TEXT("truncated")));
		}
		return true;
	}

	static bool Source(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		return ReplaceSource(C, Holder(C), A);
	}

	static void Notify(FESGContext& C, const FRow& S, const FString& Event)
	{
		FRow Payload;
		Payload.SetStringField(TEXT("subject"), Str(S, TEXT("action")));
		Payload.SetStringField(TEXT("activation"), Str(S, TEXT("activation")));
		Payload.SetNumberField(TEXT("ordinal"), Int(S, TEXT("ordinal")));
		C.Emit(Event, Payload);
	}

	static bool Targets(FESGContext& C, FRow& S, const FRow& A)
	{
		if (!Obj(A, TEXT("candidates"))) return C.Fail(TEXT("missing_candidates"));
		const auto& Candidates = *Obj(A, TEXT("candidates"));
		if (Candidates.Values.Num() > 64) return C.Fail(TEXT("too_many_targets"));
		auto& Previous = Ensure(S, TEXT("locks"));
		const int64 Grace = Int(Ensure(S, TEXT("build")), TEXT("grace_ms"));
		auto Next = MakeShared<FRow>();
		for (const auto& Pair : Candidates.Values)
		{
			const int64 Generation = Positive(Candidates, Pair.Key);
			if (!Id(Pair.Key) || !Generation) return C.Fail(TEXT("invalid_target"));
			const auto* Last = Obj(Previous, Pair.Key);
			auto& Lock = Ensure(*Next, Pair.Key);
			Lock.SetNumberField(TEXT("generation"), Generation);
			const bool bSame = Last && Int(*Last, TEXT("generation")) == Generation &&
				(!Last->HasField(TEXT("lost")) || C.Now - Int(*Last, TEXT("lost")) <= Grace);
			Lock.SetNumberField(TEXT("since"), bSame ? Int(*Last, TEXT("since")) : C.Now);
		}
		// Retain acquisition time briefly across occlusion. Missing targets never enter settlement.
		if (Grace > 0)
			for (const FString& Key : SortedKeys(Previous))
			{
				if (Next->Values.Num() >= 64) break;
				if (Next->HasField(Key)) continue;
				const auto& Prior = *Obj(Previous, Key);
				const int64 Lost = Int(Prior, TEXT("lost"), C.Now);
				if (C.Now - Lost > Grace) continue;
				auto Preserved = Clone(Prior);
				Preserved->SetNumberField(TEXT("lost"), Lost);
				Next->SetObjectField(Key, Preserved);
			}
		S.SetObjectField(TEXT("locks"), Next);
		return true;
	}

	static bool Pulse(FESGContext& C, FRow& S, const FRow& A, bool bDenied = false)
	{
		const auto& Build = Ensure(S, TEXT("build"));
		if (!HandlersCurrent(Build)) return C.Fail(TEXT("handler_changed"));
		const int64 Ordinal = Int(S, TEXT("ordinal")) + 1;
		if (Int(A, TEXT("ordinal"), -1) != Ordinal || C.Now < Int(S, TEXT("due")) ||
			(Int(S, TEXT("held_until")) && C.Now >= Int(S, TEXT("held_until")))) return C.Fail(TEXT("pulse_unavailable"));
		if (!Ensure(S, TEXT("pending")).Values.IsEmpty()) return C.Fail(TEXT("waiting_callback"));
		auto* SelectedMemory=ScopeMemory(C,S);
		if (!SelectedMemory) return false;
		auto& Memory=*SelectedMemory;
		if (A.HasField(TEXT("memory_revision")) && Int(A,TEXT("memory_revision"),-1)!=Int(Memory,TEXT("revision"))) return C.Fail(TEXT("memory_changed"));
		if (Int(Memory, TEXT("generation")) != Int(S, TEXT("generation"))) return C.Fail(TEXT("scope_reset"));
		auto Advance = [&](bool bPaid)
		{
			S.SetNumberField(TEXT("ordinal"), Ordinal);
			S.SetBoolField(TEXT("accepted"), bPaid);
			if (bPaid) S.SetNumberField(TEXT("settled"), Int(S, TEXT("settled")) + 1);
			Notify(C, S, bPaid ? TEXT("dynamic_pulse_settled") : TEXT("dynamic_pulse_denied"));
			if (Ordinal >= Int(Build, TEXT("pulses"), 1))
			{
				if (!Lifecycle(C,S,Build,bPaid ? TEXT("on_finish") : TEXT("on_cancel"))) return false;
				S.SetStringField(TEXT("phase"), bPaid ? TEXT("completed") : TEXT("cancelled"));
				S.RemoveField(TEXT("build"));
				Notify(C, S, bPaid ? TEXT("dynamic_completed") : TEXT("dynamic_cancelled"));
			}
			else
			{
				S.SetStringField(TEXT("phase"), TEXT("active"));
				S.SetNumberField(TEXT("due"), Int(S, TEXT("due")) + Int(Build, TEXT("interval")));
			}
			return true;
		};
		if (bDenied)
		{
			S.RemoveField(TEXT("reactions"));
			S.RemoveField(TEXT("truncated"));
			return Advance(false);
		}
		S.SetStringField(TEXT("phase"), TEXT("settling"));
		if (!Steps(C, Build, TEXT("permission"))) return false;
		TArray<FString> Valid;
		if (Bool(Build, TEXT("targets")))
		{
			if (!Targets(C, S, A)) return false;
			const auto& Locks = Ensure(S, TEXT("locks"));
			for (const auto& Key : SortedKeys(Locks))
			{
				const auto& Lock = *Obj(Locks, Key);
				if (!Lock.HasField(TEXT("lost")) && C.Now - Int(Lock, TEXT("since")) >= Int(Build, TEXT("lock_ms"))) Valid.Add(Key);
				if (Valid.Num() >= Int(Build, TEXT("target_limit"), 64)) break;
			}
			if (Valid.Num() < Int(Build, TEXT("target_min"), 1)) return C.Fail(TEXT("no_targets"));
			if (const auto* Bound = Obj(S, TEXT("bound")))
				for (const auto& Pair : Bound->Values)
				{
					const auto& Binding = *Obj(*Obj(Build, TEXT("callbacks")), Pair.Key);
					const FString Target = Str(Binding, TEXT("target"));
					if (!Valid.Contains(Target) || Int(*Obj(Locks, Target), TEXT("generation")) != Int(*Bound, Pair.Key))
						return C.Fail(TEXT("stale_callback"));
				}
		}
		else Valid.Add(C.Issuer);
		if (Int(Build,TEXT("work"))*Valid.Num()>192) return C.Fail(TEXT("action_budget"));
		const auto& Sample = A.HasField(TEXT("event_point")) ? A : S;
		const auto* Point = Obj(Sample,TEXT("event_point"));
		if (Sample.HasField(TEXT("event_point")) && !ValidPoint(Point)) return C.Fail(TEXT("invalid_event_point"));
		if (!Arr(Build,TEXT("rules")).IsEmpty())
		{
			FReactionBounds Bounds{Build,{}};
			if (!Bounds.Fits(C,S,Ordinal,192,Valid.Num())) return false;
		}
		if (!Steps(C, Build, TEXT("costs"))) return false;
		if (Build.HasField(TEXT("target_costs")))
		{
			if (!Build.HasTypedField<EJson::Array>(TEXT("target_costs"))) return C.Fail(TEXT("invalid_cost"));
			for (const auto& Target : Valid)
				for (const auto& V : Arr(Build, TEXT("target_costs")))
				{
					if (!AsRow(V)) return C.Fail(TEXT("invalid_cost"));
					auto Charge = Clone(*AsRow(V));
					for (auto& Field : Charge->Values)
						if (Field.Value->Type == EJson::String && Field.Value->AsString() == TEXT("$target"))
							Field.Value = MakeShared<FJsonValueString>(Target);
					if (!C.Run(Str(*Charge, TEXT("do")), *Charge)) return false;
				}
		}
		const FString Seed = Str(S, TEXT("activation")) + TEXT("|") + LexToString(Int(S, TEXT("seed"))) + TEXT("|") + LexToString(Ordinal);
		FExecution Execution{C, Memory, Seed, {}, {}, {}, {}};
		Execution.Locks = Obj(S, TEXT("locks"));
		Execution.bTrace = Bool(S, TEXT("trace"));
		Execution.Activation=&S;
		Execution.Pulse=Ordinal;
		Execution.Sample=Point;
		for (int32 I = 0; I < Valid.Num(); ++I)
		{
			Execution.Values.Values.Reset();
			if (!Execution.Run(*Obj(Build, TEXT("root")), TEXT("root"), Valid[I], I, Valid.Num(), 0,
				Num(Build, TEXT("coefficient"), 1.))) return false;
		}
		if (!Execution.Drain(Build)) return false;
		if (auto* Budgets=Obj(S,TEXT("budgets")); Budgets && Budgets->HasField(LexToString(Ordinal)))
			Ensure(Ensure(S,TEXT("budgets")),LexToString(Ordinal)).SetNumberField(TEXT("remaining"),Execution.Remaining);
		Memory.SetNumberField(TEXT("revision"),Int(Memory,TEXT("revision"))+1);
		S.SetNumberField(TEXT("memory_revision"),Int(Memory,TEXT("revision")));
		if (Execution.bTrace)
		{
			S.SetArrayField(TEXT("reactions"), Execution.Trace);
			S.SetBoolField(TEXT("truncated"), Execution.bTruncated);
		}
		if (Int(Memory, TEXT("generation")) != Int(S, TEXT("generation"))) return C.Fail(TEXT("scope_reset"));
		return Advance(true);
	}

	static bool View(FESGContext& C, const FRow& S)
	{
		C.Output = MakeShared<FRow>();
		for (const TCHAR* Key : { TEXT("activation"), TEXT("action"), TEXT("phase"), TEXT("revision"), TEXT("ordinal"), TEXT("due"),
			TEXT("held_until"), TEXT("sequence"), TEXT("accepted"), TEXT("settled"), TEXT("input_slot"), TEXT("input_generation"),
			TEXT("input_revision"), TEXT("definition_revision"), TEXT("compiles"), TEXT("reactions"), TEXT("truncated"), TEXT("scope"), TEXT("scope_generation"), TEXT("memory_revision"), TEXT("queued"), TEXT("through") })
			if (S.HasField(Key) && (!(C.bResolvedIntent || C.VisibleQuestions) || (FString(Key)!=TEXT("reactions") && FString(Key)!=TEXT("truncated")))) C.Output->SetField(Key, S.Values[Key]);
		return true;
	}

	static bool ValidLease(int64 Now, int64 Until)
	{
		return Until > Now && Until - Now <= 10000;
	}

	template<bool bPreview>
	static bool Start(FESGContext& C, const FRow& A)
	{
		const FString Action = Str(A, TEXT("action")), Key = Str(A, TEXT("activation"));
		if ((C.IsProviderReentry() || C.CallingFeature==TEXT("dynamic_actions"))) return C.Fail(TEXT("recursive_action"));
		if (C.bResolvedIntent && (bPreview || A.HasField(TEXT("definition")) || A.HasField(TEXT("seed")) ||
			A.HasField(TEXT("candidates")) || A.HasField(TEXT("event_point")) || A.HasField(TEXT("trace")) || Bool(A,TEXT("immediate"))))
			return C.Fail(TEXT("access_denied"));
		if (!Id(Action) || !OptionalFields(A, EJson::Boolean, {TEXT("trace"),TEXT("immediate")}) ||
			!OptionalIntegers(A,{TEXT("seed")},MIN_int32,MAX_int32)) return C.Fail(TEXT("invalid_action"));
		if (A.HasField(TEXT("held_until")) && !ValidLease(C.Now, Int(A, TEXT("held_until"))))
			return C.Fail(TEXT("invalid_input"));
		auto& Owner = Holder(C);
		auto Build = MakeShared<FRow>();
		if (!ResolveBuild(C, A, Owner, *Build, bPreview)) return false;
		if (bPreview)
		{
			C.Output = Build;
			return true;
		}
		if (!Steps(C, *Build, TEXT("permission"))) return false;
		if (Int(*Build, TEXT("input_revision")) != Int(Owner, TEXT("input_revision"))) return C.Fail(TEXT("build_changed"));
		if (Int(*Build, TEXT("definition_revision")))
		{
			const auto& Definitions = Ensure(C.State(TEXT("dynamic_actions")), TEXT("definitions"));
			if (Int(*Obj(Definitions, Action), TEXT("revision")) != Int(*Build, TEXT("definition_revision"))) return C.Fail(TEXT("build_changed"));
		}
		auto& Activations = Ensure(C.State(TEXT("dynamic_actions")), TEXT("activations"));
		if (!Id(Key) || Activations.HasField(Key)) return C.Fail(TEXT("invalid_activation"));
		const FString Slot = Str(A, TEXT("input_slot"));
		if (A.HasField(TEXT("input_slot")))
		{
			if (!Id(Slot) || !Positive(A, TEXT("input_generation")) || !Positive(A, TEXT("sequence")))
				return C.Fail(TEXT("invalid_input"));
			auto& Stream = Ensure(Ensure(Owner, TEXT("inputs")), Slot);
			const int64 Epoch = Int(A, TEXT("input_generation"));
			if (Epoch < Int(Stream, TEXT("epoch"))) return C.Fail(TEXT("stale_input"));
			if (Epoch == Int(Stream, TEXT("epoch")))
			{
				if (Int(A, TEXT("sequence")) <= Int(Stream, TEXT("sequence"))) return C.Fail(TEXT("stale_input"));
				const auto* Previous = Obj(Activations, Str(Stream, TEXT("activation")));
				if (Previous && Str(*Previous, TEXT("phase")) == TEXT("active")) return C.Fail(TEXT("input_busy"));
			}
			Stream.SetNumberField(TEXT("epoch"), Epoch);
			Stream.SetStringField(TEXT("activation"), Key);
			Stream.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		}
		auto& S = Ensure(Activations, Key);
		S.SetStringField(TEXT("issuer"), C.Issuer);
		if (!Slot.IsEmpty())
		{
			S.SetStringField(TEXT("input_slot"), Slot);
			S.SetNumberField(TEXT("input_generation"), Int(A, TEXT("input_generation")));
			S.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
		}
		S.SetStringField(TEXT("activation"), Key);
		S.SetStringField(TEXT("action"), Action);
		if (A.HasField(TEXT("event_point")))
		{
			const auto* Sample=Obj(A,TEXT("event_point"));
			if (!ValidPoint(Sample)) return C.Fail(TEXT("invalid_event_point"));
			S.SetObjectField(TEXT("event_point"),Clone(*Sample));
		}
		S.SetObjectField(TEXT("build"), Build);
		for (const TCHAR* Field : { TEXT("input_revision"), TEXT("definition_revision"), TEXT("compiles") })
			if (Build->HasField(Field)) S.SetField(Field, Build->Values[Field]);
		S.SetNumberField(TEXT("due"), C.Now + Int(*Build, TEXT("warmup")));
		S.SetNumberField(TEXT("seed"), Int(A, TEXT("seed")));
		if (Bool(A, TEXT("trace"))) S.SetBoolField(TEXT("trace"), true);
		S.SetNumberField(TEXT("held_until"), Int(A, TEXT("held_until")));
		S.SetNumberField(TEXT("ordinal"), 0);
		S.SetNumberField(TEXT("revision"), 1);
		S.SetNumberField(TEXT("draw_version"),2);
		const auto Kind=Str(*Build,TEXT("scope"),TEXT("owner"));
		S.SetStringField(TEXT("scope"),Kind);
		if (Build->HasField(TEXT("memory_key"))) S.SetStringField(TEXT("memory_key"),Str(*Build,TEXT("memory_key")));
		if (SharedScope(Kind))
		{
			if (!Id(Str(A,TEXT("holder"))) || !Positive(A,TEXT("scope_generation"))) return C.Fail(TEXT("invalid_scope"));
			S.SetStringField(TEXT("holder"),Str(A,TEXT("holder")));
			S.SetNumberField(TEXT("scope_generation"),Int(A,TEXT("scope_generation")));
		}
		const auto* Memory=ScopeMemory(C,S);
		if (!Memory) return false;
		if (A.HasField(TEXT("memory_revision")) && Int(A,TEXT("memory_revision"),-1)!=Int(*Memory,TEXT("revision")))
			return C.Fail(TEXT("memory_changed"));
		S.SetNumberField(TEXT("memory_revision"),Int(*Memory,TEXT("revision")));
		S.SetNumberField(TEXT("generation"),Int(*Memory,TEXT("generation")));
		S.SetStringField(TEXT("phase"), TEXT("active"));
		auto& Pending = Ensure(S, TEXT("pending"));
		for (const auto& V : Arr(*Build, TEXT("wait_for")))
		{
			if (V->Type != EJson::String || !Id(V->AsString()) || Pending.HasField(V->AsString())) return C.Fail(TEXT("invalid_slot"));
			Pending.SetBoolField(V->AsString(), true);
		}
		if (Bool(*Build, TEXT("targets")) && !Targets(C, S, A)) return false;
		if (const auto* Callbacks = Obj(*Build, TEXT("callbacks")))
			for (const auto& Pair : Callbacks->Values)
			{
				const FString Target = Str(*AsRow(Pair.Value), TEXT("target"));
				if (Target.IsEmpty()) continue;
				const auto* Lock = Obj(Ensure(S, TEXT("locks")), Target);
				if (!Lock) return C.Fail(TEXT("missing_target"));
				Ensure(S, TEXT("bound")).SetNumberField(Pair.Key, Int(*Lock, TEXT("generation")));
			}
		if (!Lifecycle(C,S,*Build,TEXT("reserve"))) return false;
		Notify(C, S, TEXT("dynamic_started"));
		if (Bool(A, TEXT("immediate")) && !Pulse(C, S, A)) return false;
		return View(C, S);
	}

	static bool Reset(FESGContext& C, const FRow& A)
	{
		const FString Name = Str(A, TEXT("action"));
		if (!Id(Name)) return C.Fail(TEXT("invalid_scope"));
		if (C.bResolvedIntent || (C.IsProviderReentry() || C.CallingFeature==TEXT("dynamic_actions"))) return C.Fail(TEXT("access_denied"));
		auto* Selected=AddressMemory(C,A);
		if (!Selected) return false;
		auto& Memory=*Selected;
		const int64 Next=Int(Memory,TEXT("revision"))+1;
		if (A.HasField(TEXT("memory_revision")) && Int(A,TEXT("memory_revision"),-1)!=Int(Memory,TEXT("revision"))) return C.Fail(TEXT("memory_changed"));
		const int64 Generation = Int(Memory, TEXT("generation"));
		if (Generation != Int(A, TEXT("generation"), -1)) return C.Fail(TEXT("scope_reset"));
		Memory.Values.Reset();
		Memory.SetNumberField(TEXT("generation"), Generation + 1);
		Memory.SetNumberField(TEXT("revision"),Next);
		C.Output->SetNumberField(TEXT("memory_revision"),Next);
		return true;
	}

	enum class EOp { Status, Pulse, Resume, Cancel, Targets, Held, Deny, Release };
	template<EOp Op>
	static bool Act(FESGContext& C, const FRow& A)
	{
		auto& Activations = Ensure(C.State(TEXT("dynamic_actions")), TEXT("activations"));
		const FString Key = Str(A, TEXT("activation"));
		const auto* Record = Obj(Activations, Key);
		if (!Record || Str(*Record, TEXT("issuer")) != C.Issuer) return C.Fail(TEXT("activation_unavailable"));
		auto& S = Ensure(Activations, Key);
		if (Op == EOp::Status) return View(C, S);
		if ((C.IsProviderReentry() || C.CallingFeature==TEXT("dynamic_actions"))) return C.Fail(TEXT("recursive_action"));
		if (C.bResolvedIntent && (Op==EOp::Pulse || Op==EOp::Deny || Op==EOp::Resume || Op==EOp::Targets))
			return C.Fail(TEXT("access_denied"));
		if (Str(S, TEXT("phase")) != TEXT("active") || Int(A, TEXT("revision"), -1) != Int(S, TEXT("revision")))
			return C.Fail(TEXT("activation_changed"));
		if (Op == EOp::Held && (C.Now >= Int(S, TEXT("held_until")) || Int(A, TEXT("until")) < Int(S, TEXT("held_until")) ||
			Int(A, TEXT("sequence")) <= Int(S, TEXT("sequence")) || !ValidLease(C.Now, Int(A, TEXT("until")))))
			return C.Fail(TEXT("invalid_input"));
		if (Op == EOp::Release && (!Int(S, TEXT("held_until")) || Int(A, TEXT("sequence")) <= Int(S, TEXT("sequence"))))
			return C.Fail(TEXT("invalid_input"));
		if (S.HasField(TEXT("input_slot")) && Op != EOp::Cancel)
		{
			auto& Stream = Ensure(Ensure(Holder(C), TEXT("inputs")), Str(S, TEXT("input_slot")));
			if (Str(Stream, TEXT("activation")) != Key || Int(A, TEXT("input_generation")) != Int(Stream, TEXT("epoch")))
				return C.Fail(TEXT("stale_input"));
			if (Op == EOp::Held || Op == EOp::Release)
			{
				if (!Positive(A, TEXT("sequence"))) return C.Fail(TEXT("invalid_input"));
				Stream.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
			}
		}
		S.SetNumberField(TEXT("revision"), Int(S, TEXT("revision")) + 1);
		if (Op == EOp::Pulse || Op == EOp::Deny)
		{
			if (!Pulse(C, S, A, Op == EOp::Deny)) return false;
		}
		else if (Op == EOp::Targets)
		{
			if (!Bool(Ensure(S, TEXT("build")), TEXT("targets"))) return C.Fail(TEXT("invalid_target"));
			if (!Targets(C, S, A)) return false;
		}
		else if (Op == EOp::Resume)
		{
			const FString Slot = Str(A, TEXT("slot"));
			auto& Build = Ensure(S, TEXT("build"));
			if (Int(S, TEXT("held_until")) && C.Now >= Int(S, TEXT("held_until"))) return C.Fail(TEXT("stale_callback"));
			if (const auto* Callbacks = Obj(Build, TEXT("callbacks")))
				if (const auto* Binding = Obj(*Callbacks, Slot))
				{
					if (Str(A, TEXT("provider")) != Str(*Binding, TEXT("provider")) ||
						Int(A, TEXT("generation")) != Int(*Binding, TEXT("generation"))) return C.Fail(TEXT("stale_callback"));
					const FString Target = Str(*Binding, TEXT("target"));
					if (!Target.IsEmpty())
					{
						if (!Targets(C, S, A)) return false;
						const auto* Lock = Obj(Ensure(S, TEXT("locks")), Target);
						if (!Lock || Lock->HasField(TEXT("lost")) ||
							Int(*Lock, TEXT("generation")) != Int(Ensure(S, TEXT("bound")), Slot) ||
							C.Now - Int(*Lock, TEXT("since")) < Int(Build, TEXT("lock_ms"))) return C.Fail(TEXT("stale_callback"));
					}
				}
			auto& Pending=Ensure(S,TEXT("pending"));
			if (!Pending.Values.Remove(Slot)) return C.Fail(TEXT("stale_callback"));
			if (!OptionalFields(A,EJson::Boolean,{TEXT("settle")})) return C.Fail(TEXT("invalid_callback"));
			const auto* Contracts=Obj(Build,TEXT("callbacks"));
			const auto* Binding=Contracts ? Obj(*Contracts,Slot) : nullptr;
			if (Binding && Binding->HasField(TEXT("result")))
			{
				const auto Answer=A.TryGetField(TEXT("answer"));
				if (!CallbackValue(*Binding,Answer)) return C.Fail(TEXT("invalid_callback"));
				Ensure(S,TEXT("answers")).SetField(Str(*Binding,TEXT("result")),Answer);
			}
			else if (A.HasField(TEXT("answer"))) return C.Fail(TEXT("invalid_callback"));
			if (Bool(A,TEXT("settle")))
			{
				if (!Pending.Values.IsEmpty()) return C.Fail(TEXT("waiting_callback"));
				if (!Pulse(C,S,A)) return false;
			}
		}
		else if (Op == EOp::Held)
		{
			S.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
			S.SetNumberField(TEXT("held_until"), Int(A, TEXT("until")));
		}
		else if (Op == EOp::Release)
		{
			if (!Lifecycle(C,S,Ensure(S,TEXT("build")),TEXT("on_cancel"))) return false;
			S.SetStringField(TEXT("phase"), TEXT("released"));
			S.SetNumberField(TEXT("sequence"), Int(A, TEXT("sequence")));
			S.SetNumberField(TEXT("held_until"), 0);
			S.RemoveField(TEXT("build"));
			Notify(C, S, TEXT("dynamic_released"));
		}
		else
		{
			if (!Lifecycle(C,S,Ensure(S,TEXT("build")),TEXT("on_cancel"))) return false;
			S.SetStringField(TEXT("phase"), TEXT("cancelled"));
			S.RemoveField(TEXT("build"));
			Notify(C, S, TEXT("dynamic_cancelled"));
		}
		return View(C, S);
	}
}

void RegisterESGDynamicCheckpoint();
void RegisterESGDynamicActions()
{
	RegisterESGDynamicCheckpoint();
	using namespace ESG::Dynamic;
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_scope_bind"), &ScopeBinding);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_transfer_scope"), &ScopeBinding);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_migrate_wait"), &MigrateWait);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_scope_info"), &ScopeInfo);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_dispatch"), &Dispatch);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_define"), &Define);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_build_info"), &BuildInfo);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_growth"), &Growth);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_set_source"), &Source);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_preview"), &Start<true>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_start"), &Start<false>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_status"), &Act<EOp::Status>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_settle_pulse"), &Act<EOp::Pulse>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_cancel"), &Act<EOp::Cancel>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_resume"), &Act<EOp::Resume>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_update_targets"), &Act<EOp::Targets>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_held"), &Act<EOp::Held>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_reject_pulse"), &Act<EOp::Deny>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_release"), &Act<EOp::Release>);
	FESGContext::Register(TEXT("dynamic_actions"), TEXT("dynamic_reset"), &Reset);
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicActionsTest, "UnrealExtendedSQLGameplay.DynamicActions.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicActionsTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext C;
	C.Issuer = TEXT("ada");
	C.Scope = TEXT("crew");
	C.Request = TEXT("test");
	auto Run = [&](const TCHAR* Name, const TCHAR* Args) { C.Error.Reset(); return C.Run(Name, *Parse(Args)); };
	TestTrue(TEXT("Energy"), Run(TEXT("rule_fact"), TEXT(R"({"do":"rule_fact","owner":"ada","key":"energy","value":3})")));
	TestTrue(TEXT("Equip"), Run(TEXT("dynamic_set_source"), TEXT(R"({"source":"pick","revision":0,"grants":{"training":1,"echo":1,"charm":1}})")));
	auto A = Parse(TEXT(R"({
		"action":"mine","activation":"first","definition":{
			"costs":[{"do":"rule_change","owner":"ada","key":"energy","amount":-1}],
			"root":{"id":"core","type":"action","event":"swing","params":{"do":"rule_change","key":"ore","owner":"$issuer","amount":2}},
			"modifiers":{
				"training":{"ops":[{"op":"stat","target":{"id":"core"},"value":1}]},
				"echo":{"ops":[{"op":"wrap","match":"exact","target":{"id":"core"},
					"node":{"type":"repeat","id":"echo","params":{"times":{"base":1,"per_stack":1}},"children":["$wrapped"]}}]},
				"charm":{"ops":[{"op":"rule","event":"swing","key":"bonus","frequency":2,
					"node":{"type":"action","id":"gem","params":{"do":"rule_change","key":"gems","owner":"$issuer","amount":1}}}]}
			}
		}
	})"));
	if (!TestTrue(TEXT("Wind up"), C.Run(TEXT("dynamic_start"), *A))) return false;
	TestTrue(TEXT("Remove the charm"), Run(TEXT("dynamic_set_source"), TEXT(R"({"source":"pick","revision":1,"grants":{"training":1,"echo":1}})")));
	const TCHAR* Pulse = TEXT(R"({"activation":"first","revision":1,"ordinal":1})");
	TestTrue(TEXT("Settle pinned build"), Run(TEXT("dynamic_settle_pulse"), Pulse));
	TestFalse(TEXT("Reject second settlement"), Run(TEXT("dynamic_settle_pulse"), Pulse));
	C.Error.Reset();
	C.Root = Parse(Json(*C.Root));
	A->SetStringField(TEXT("activation"), TEXT("second"));
	A->SetBoolField(TEXT("immediate"), true);
	A->SetNumberField(TEXT("ordinal"), 1);
	TestTrue(TEXT("Next press"), C.Run(TEXT("dynamic_start"), *A));
	TestTrue(TEXT("Read ore"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"ore"})")));
	TestEqual(TEXT("Two trained doubles"), Int(*C.Output, TEXT("value")), int64(12));
	TestTrue(TEXT("Read gems"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"gems"})")));
	TestEqual(TEXT("Only the first press has charm"), Int(*C.Output, TEXT("value")), int64(1));
	TestTrue(TEXT("Read energy"), Run(TEXT("rule_read"), TEXT(R"({"owner":"ada","key":"energy"})")));
	TestEqual(TEXT("One cost per press"), Int(*C.Output, TEXT("value")), int64(1));
	A->SetStringField(TEXT("activation"), TEXT("held"));
	A->SetBoolField(TEXT("immediate"), false);
	A->SetNumberField(TEXT("held_until"), 10001);
	TestFalse(TEXT("Reject an oversized initial lease"), C.Run(TEXT("dynamic_start"), *A));
	C.Error.Reset();
	A->SetNumberField(TEXT("held_until"), 10000);
	if (!TestTrue(TEXT("Maximum initial lease"), C.Run(TEXT("dynamic_start"), *A))) return false;
	C.Now = 9999;
	TestTrue(TEXT("Renew just before expiry"), Run(TEXT("dynamic_held"), TEXT(R"({"activation":"held","revision":1,"sequence":1,"until":19999})")));
	C.Now = 19999;
	TestFalse(TEXT("Late heartbeat cannot revive the lease"), Run(TEXT("dynamic_held"), TEXT(R"({"activation":"held","revision":2,"sequence":2,"until":20001})")));
	TestFalse(TEXT("No pulse after expired input"), Run(TEXT("dynamic_settle_pulse"), TEXT(R"({"activation":"held","revision":2,"ordinal":1})")));
	TestEqual(TEXT("Denied by the immutable expiry"), C.Error, FString(TEXT("pulse_unavailable")));
	TestTrue(TEXT("Refuel"), Run(TEXT("rule_fact"), TEXT(R"({"key":"energy","value":5})")));
	TestTrue(TEXT("Independent harvest charges"), Run(TEXT("dynamic_start"), TEXT(R"({
		"action":"gather","activation":"harvest","immediate":true,"ordinal":1,"candidates":{"a":1,"b":1},
		"definition":{"targets":true,"target_costs":[{"do":"rule_change","key":"energy","amount":-2}],
			"root":{"type":"action","id":"gather","params":{"do":"rule_change","key":"$target","amount":1}}}
	})")));
	TestTrue(TEXT("Read remaining energy"), Run(TEXT("rule_read"), TEXT(R"({"key":"energy"})")));
	TestEqual(TEXT("Two targets paid separately"), Int(*C.Output, TEXT("value")), int64(1));
	return true;
}
#endif
