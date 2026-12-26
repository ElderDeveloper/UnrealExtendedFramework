// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDynamicBuild.h"
#include "ESGValidation.h"

namespace ESG::Dynamic
{
	static bool ValidDefinition(FESGContext& C, const FRow& Def)
	{
		const auto Kind=Str(Def,TEXT("scope"),TEXT("owner"));
		if (!OptionalIds(Def,{TEXT("memory_key"),TEXT("scope")}) ||
			(Kind!=TEXT("owner") && Kind!=TEXT("object") && Kind!=TEXT("activation") && Kind!=TEXT("run") && Kind!=TEXT("world")))
			return C.Fail(TEXT("invalid_scope"));
		if (!Positive(Def,TEXT("generation_limit"),4,4) || !Positive(Def,TEXT("addressing"),1,2))
			return C.Fail(TEXT("invalid_action"));
		for (const auto* Field : {TEXT("reserve"),TEXT("on_cancel"),TEXT("on_finish"),TEXT("permission"),TEXT("costs"),TEXT("target_costs")})
		{
			if ((Def.HasField(Field) && !Def.HasTypedField<EJson::Array>(Field)) || Arr(Def,Field).Num()>64)
				return C.Fail(TEXT("invalid_steps"));
			for (const auto& V : Arr(Def,Field))
				if (!AsRow(V) || OwnerOf(Str(*AsRow(V),TEXT("do"))).IsEmpty() || OwnerOf(Str(*AsRow(V),TEXT("do")))==TEXT("dynamic_actions"))
					return C.Fail(TEXT("invalid_steps"));
		}
		if (!Positive(Def, TEXT("pulses"), 1, 1024) ||
			!OptionalFields(Def, EJson::Array, {TEXT("costs"), TEXT("target_costs"), TEXT("permission")}) ||
			!IdList(Def, TEXT("wait_for")) || !OptionalFields(Def, EJson::Boolean, {TEXT("targets")}) ||
			!OptionalIntegers(Def, {TEXT("warmup"), TEXT("interval"), TEXT("lock_ms"), TEXT("grace_ms")}, 0, MAX_int32) ||
			!Positive(Def, TEXT("target_limit"), 64, 64) || !Positive(Def, TEXT("target_min"), 1, Int(Def, TEXT("target_limit"), 64)) ||
			!OptionalFields(Def, EJson::Number, {TEXT("coefficient")}) || Num(Def, TEXT("coefficient"), 1.) < 0 ||
			Num(Def, TEXT("coefficient"), 1.) > 64 || !OptionalFields(Def, EJson::Object, {TEXT("callbacks")}))
			return C.Fail(TEXT("invalid_action"));
		const auto& Slots = Arr(Def, TEXT("wait_for"));
		if (Slots.Num() > 64) return C.Fail(TEXT("invalid_slot"));
		TSet<FString> Results;
		if (const auto* Bindings = Obj(Def, TEXT("callbacks")))
			for (const auto& Pair : Bindings->Values)
			{
				const auto* Binding = AsRow(Pair.Value);
				if (Binding && Binding->HasField(TEXT("result")))
				{
					const auto Name=Str(*Binding,TEXT("result"));
					if (!Id(Name) || Results.Contains(Name)) return C.Fail(TEXT("invalid_slot"));
					Results.Add(Name);
				}
				if (!Binding || !Id(Str(*Binding, TEXT("provider"))) || !Positive(*Binding, TEXT("generation")) ||
					!Slots.ContainsByPredicate([&](const FValue& V){ return V->AsString() == Pair.Key; }) ||
					(Binding->HasField(TEXT("target")) && (!Bool(Def, TEXT("targets")) || !Id(Str(*Binding, TEXT("target"))))))
					return C.Fail(TEXT("invalid_slot"));
			}
		return true;
	}

	bool ReplaceSource(FESGContext& C, FRow& Owner, const FRow& A)
	{
		auto& Sources = Ensure(Owner, TEXT("sources"));
		const FString Key = Str(A, TEXT("source"));
		const auto* Grants = Obj(A, TEXT("grants"));
		if (!Id(Key) || !Grants || Grants->Values.Num() > 128 || !OptionalIntegers(A, {TEXT("layer")}, MIN_int32, MAX_int32))
			return C.Fail(TEXT("invalid_source"));
		for (const auto& G : Grants->Values)
			if (!Id(G.Key) || !Positive(*Grants, G.Key, 0, 256)) return C.Fail(TEXT("invalid_stack"));
		auto& S = Ensure(Sources, Key);
		const int64 Revision = Int(S, TEXT("revision"));
		if (Int(A, TEXT("revision"), -1) != Revision) return C.Fail(TEXT("source_changed"));
		const bool bChanged = Int(A, TEXT("layer")) != Int(S, TEXT("layer")) || !Obj(S, TEXT("grants")) ||
			Json(*Obj(S, TEXT("grants"))) != Json(*Grants);
		S.SetObjectField(TEXT("grants"), Clone(*Grants));
		S.SetNumberField(TEXT("layer"), Int(A, TEXT("layer")));
		S.SetNumberField(TEXT("revision"), Revision + 1);
		if (bChanged) Owner.SetNumberField(TEXT("input_revision"), Int(Owner, TEXT("input_revision")) + 1);
		C.Output->SetNumberField(TEXT("revision"), Revision + 1);
		C.Output->SetNumberField(TEXT("input_revision"), Int(Owner, TEXT("input_revision")));
		return true;
	}

	bool Define(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
		const FString Key = Str(A, TEXT("action"));
		const auto* Body = Obj(A, TEXT("definition"));
		if (!Id(Key) || !Body || !ValidDefinition(C, *Body)) return C.Fail(TEXT("invalid_action"));
		auto& Entry = Ensure(Ensure(C.State(TEXT("dynamic_actions")), TEXT("definitions")), Key);
		const int64 Revision = Int(Entry, TEXT("revision"));
		if (Int(A, TEXT("revision"), -1) != Revision) return C.Fail(TEXT("catalog_changed"));
		FRow Empty, Build;
		if (!Compile(C, *Body, Empty, Build)) return false;
		Entry.SetObjectField(TEXT("definition"), Clone(*Body));
		Entry.SetNumberField(TEXT("revision"), Revision + 1);
		C.Output->SetNumberField(TEXT("definition_revision"), Revision + 1);
		return true;
	}

	static const FRow* Definition(FESGContext& C, const FRow& A, int64& Version)
	{
		if (A.HasField(TEXT("definition"))) return Obj(A, TEXT("definition"));
		const auto* Definitions = Obj(C.State(TEXT("dynamic_actions")), TEXT("definitions"));
		const auto* Entry = Definitions ? Obj(*Definitions, Str(A, TEXT("action"))) : nullptr;
		if (!Entry) return nullptr;
		Version = Int(*Entry, TEXT("revision"));
		return Obj(*Entry, TEXT("definition"));
	}

	// Only modifiers read by this definition can invalidate a compiled build.
	static FString Dependencies(const FRow& Def, const FRow& Owner)
	{
		FRow Inputs;
		const auto* Mods = Obj(Def, TEXT("modifiers"));
		const auto* Sources = Obj(Owner, TEXT("sources"));
		if (Mods && Sources)
			for (const auto& Source : Sources->Values)
			{
				const auto& S = *AsRow(Source.Value);
				if (const auto* Grants = Obj(S, TEXT("grants")))
					for (const auto& Pair : Grants->Values)
					{
						if (!Mods->HasField(Pair.Key)) continue;
						auto& Used = Ensure(Inputs, Source.Key);
						Ensure(Used, TEXT("grants")).SetField(Pair.Key, Pair.Value);
						Used.SetNumberField(TEXT("layer"), Int(S, TEXT("layer")));
					}
			}
		return Json(Inputs);
	}

	static constexpr int64 CompilerVersion = 5;

	bool HandlersCurrent(const FRow& Build)
	{
		const auto* Owners = Obj(Build,TEXT("handlers"));
		if (!Owners) return !Build.HasField(TEXT("handlers")); // Existing pinned builds predate provider bindings.
		for (const auto& Pair : Owners->Values)
			if (OwnerOf(Pair.Key) != Str(*Owners,Pair.Key) || !Id(Str(*Owners,Pair.Key))) return false;
		return true;
	}

	static bool Current(const FRow& Record, int64 Version, const FString& DependenciesKey)
	{
		return Int(Record, TEXT("compiler")) == CompilerVersion && Int(Record, TEXT("version")) == Version &&
			Str(Record, TEXT("key")) == DependenciesKey && Obj(Record, TEXT("build"));
	}

	bool ResolveBuild(FESGContext& C, const FRow& A, FRow& Owner, FRow& Build, bool bPreview)
	{
		int64 Version = 0;
		const auto* Def = Definition(C, A, Version);
		if (!Def || !ValidDefinition(C, *Def)) return C.Fail(TEXT("invalid_action"));
		const int64 Inputs = Int(Owner, TEXT("input_revision"));
		if ((A.HasField(TEXT("definition_revision")) && Int(A, TEXT("definition_revision"), -1) != Version) ||
			(A.HasField(TEXT("input_revision")) && Int(A, TEXT("input_revision"), -1) != Inputs))
			return C.Fail(TEXT("build_changed"));
		if (!Version || bPreview)
		{
			if (!Compile(C, *Def, Owner, Build)) return false;
		}
		else
		{
			auto& Cache = Ensure(Ensure(Owner, TEXT("builds")), Str(A, TEXT("action")));
			const FString Fingerprint = Dependencies(*Def, Owner);
			if (Current(Cache, Version, Fingerprint)) Build.Values = Clone(*Obj(Cache, TEXT("build")))->Values;
			else
			{
				if (!Compile(C, *Def, Owner, Build)) return false;
				Cache.SetNumberField(TEXT("compiler"), CompilerVersion);
				Cache.SetNumberField(TEXT("version"), Version);
				Cache.SetStringField(TEXT("key"), Fingerprint);
				Cache.SetObjectField(TEXT("build"), Clone(Build));
				Cache.SetNumberField(TEXT("compiles"), Int(Cache, TEXT("compiles")) + 1);
			}
			Build.SetNumberField(TEXT("compiles"), Int(Cache, TEXT("compiles")));
		}
		if (!HandlersCurrent(Build)) return C.Fail(TEXT("handler_changed"));
		Build.SetNumberField(TEXT("definition_revision"), Version);
		Build.SetNumberField(TEXT("input_revision"), Inputs);
		return true;
	}

	static const FRow* ReadOwner(FESGContext& C)
	{
		const auto* Holders = Obj(C.State(TEXT("dynamic_actions")), TEXT("holders"));
		return Holders ? Obj(*Holders, C.Issuer) : nullptr;
	}

	bool BuildInfo(FESGContext& C, const FRow& A)
	{
		int64 Version = 0;
		const auto* Def = Definition(C, A, Version);
		if (!Def || !Version) return C.Fail(TEXT("missing_definition"));
		const FRow* Owner = ReadOwner(C);
		const auto* Builds = Owner ? Obj(*Owner, TEXT("builds")) : nullptr;
		const auto* Cached = Builds ? Obj(*Builds, Str(A, TEXT("action"))) : nullptr;
		const bool bCurrent = Cached && Current(*Cached, Version, Dependencies(*Def, *Owner)) &&
			HandlersCurrent(*Obj(*Cached,TEXT("build")));
		C.Output->SetBoolField(TEXT("value"), bCurrent);
		C.Output->SetNumberField(TEXT("compiles"), Cached ? Int(*Cached, TEXT("compiles")) : 0);
		C.Output->SetNumberField(TEXT("input_revision"), Owner ? Int(*Owner, TEXT("input_revision")) : 0);
		C.Output->SetNumberField(TEXT("definition_revision"), Version);
		return true;
	}

	static TSharedRef<FRow> Behavior(const FRow& Build, bool bNormalize)
	{
		auto Canonical = Clone(Build);
		for (const TCHAR* Field : {TEXT("input_revision"), TEXT("definition_revision"), TEXT("compiles"), TEXT("provenance"), TEXT("stacks")})
			Canonical->RemoveField(Field);
		if (bNormalize)
			for (const auto& V : Arr(*Canonical, TEXT("rules")))
			{
				auto& Rule = *V->AsObject();
				// A generation-zero signal has exactly the configured root coefficient.
				// Descendant signals can have different factors, so keep their raw chance.
				if (!Int(Rule, TEXT("generation")))
					Rule.SetNumberField(TEXT("chance"), FMath::Clamp(Num(Rule, TEXT("chance"), 1.) *
						Num(Build, TEXT("coefficient"), 1.), 0., 1.));
			}
		return Canonical;
	}

	bool Growth(FESGContext& C, const FRow& A)
	{
		const auto* CurrentOwner = ReadOwner(C);
		auto Prior = CurrentOwner ? Clone(*CurrentOwner) : MakeShared<FRow>();
		FRow Before, After;
		if (!ResolveBuild(C, A, *Prior, Before, true)) return false;
		auto Proposed = Clone(*Prior);
		if (!ReplaceSource(C, *Proposed, A)) return false;
		auto Trial = Clone(A);
		Trial->RemoveField(TEXT("input_revision"));
		if (!ResolveBuild(C, *Trial, *Proposed, After, true)) return false;
		const auto Old = Behavior(Before, true), Next = Behavior(After, true);
		const bool bChanged = Json(*Old) != Json(*Next);
		FString Reason = bChanged ? TEXT("changed") : TEXT("masked");
		if (!bChanged)
		{
			if (Json(*Behavior(Before, false)) != Json(*Behavior(After, false))) Reason = TEXT("capped");
			else
			{
				bool bEligible = false, bMatched = false;
				const auto* Provenance = Obj(After, TEXT("provenance"));
				for (const auto& Pair : Obj(A, TEXT("grants"))->Values)
				{
					const auto* Info = Provenance ? Obj(*Provenance, Pair.Key) : nullptr;
					bEligible |= Info && Bool(*Info, TEXT("eligible"));
					bMatched |= Info && Int(*Info, TEXT("matches")) > 0;
				}
				if (!bEligible) Reason = TEXT("ineligible");
				else if (!bMatched) Reason = TEXT("no_match");
			}
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("value"), bChanged);
		C.Output->SetStringField(TEXT("reason"), Reason);
		if (!C.bResolvedIntent && !C.VisibleQuestions)
		{
			C.Output->SetObjectField(TEXT("before"), Old);
			C.Output->SetObjectField(TEXT("after"), Next);
		}
		C.Output->SetNumberField(TEXT("input_revision"), Int(Before, TEXT("input_revision")));
		C.Output->SetNumberField(TEXT("definition_revision"), Int(Before, TEXT("definition_revision")));
		return true;
	}
}
