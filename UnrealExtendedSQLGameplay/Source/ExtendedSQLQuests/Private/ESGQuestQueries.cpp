// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGQuestPolicies.h"
#include "ESGValidation.h"

namespace ESG::Quests
{
	// Keep live reads independent of the reader cursor and isolate missing providers from the plan.
	bool Meter(FESGContext& C, const FRow& S, const FRow& Step, int64& Value)
	{
		const auto* Spec = Obj(Step, TEXT("measure"));
		if (!Spec) return false;
		const FString Name = Str(*Spec, TEXT("ask"), TEXT("rule_read"));
		if (Name != TEXT("rule_read") && Name != TEXT("rule_scalar") && Name != TEXT("item_count") && Name != TEXT("attribute_amount")) return false;
		FESGContext View;
		View.SqlAnswers = C.SqlAnswers;
		View.CallingFeature = TEXT("quests");
		View.Scope = C.Scope;
		View.Now = C.Now;
		View.Issuer = Str(S, TEXT("owner"));
		View.Authority = C.Authority;
		View.Root = Clone(*C.Root);
		auto Query = Clone(*Spec);
		Query->SetStringField(TEXT("do"), Name);
		if (!View.Run(Name, *Query)) return false;
		const FString Default = Name == TEXT("item_count") ? TEXT("count") : Name == TEXT("attribute_amount") ? TEXT("amount") : TEXT("value");
		Value = Int(*View.Output, Str(*Spec, TEXT("field"), Default), MIN_int64);
		return Value != MIN_int64;
	}

	bool Inspect(FESGContext& C, const FRow& A)
	{
		const FString Key = Str(A, TEXT("run"));
		if (!Id(Key) || (A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope)) return C.Fail(TEXT("invalid_run"));
		const auto* S = Obj(RunTable(C.State(TEXT("quests"))), Key);
		if (!S)
		{
			if (C.Operation != TEXT("quest_status")) return C.Fail(TEXT("missing_quest"));
			C.Output->SetStringField(TEXT("value"), TEXT("none"));
			return true;
		}
		if (C.Operation == TEXT("quest_rewards"))
		{
			VisibleClaims(*S, C.Issuer, *C.Output);
			const auto* Claims = Obj(*C.Output, TEXT("claims"));
			if (!Claims && !AllowedViewer(*S, C.Issuer)) return C.Fail(TEXT("quest_private"));
			int32 Pending = 0;
			if (Claims)
				for (const auto& Pair : Claims->Values) Pending += !Pair.Value->AsBool();
			C.Output->SetNumberField(TEXT("count"), Pending);
			return true;
		}
		if (!AllowedViewer(*S, C.Issuer)) return C.Fail(TEXT("quest_private"));
		C.Output->SetNumberField(TEXT("revision"), Int(*S, TEXT("revision")));
		if (C.Operation == TEXT("quest_status"))
		{
			C.Output->SetStringField(TEXT("value"), Str(*S, TEXT("status")));
			C.Output->SetNumberField(TEXT("version"), Int(*S, TEXT("version")));
			return true;
		}
		const FString Name = Str(A, TEXT("quest_step_id"));
		const auto* Progress = Obj(*S, TEXT("progress"));
		const auto* P = Progress ? Obj(*Progress, Name) : nullptr;
		const auto* Item = Arr(*S, TEXT("steps")).FindByPredicate([&](const FValue& V){ return Str(*AsRow(V), TEXT("quest_step_id")) == Name; });
		if (!P || !Item || Bool(*AsRow(*Item), TEXT("hidden")) || Str(*P, TEXT("status")).IsEmpty())
			return C.Fail(TEXT("step_private"));
		const auto& Def = *AsRow(*Item);
		C.Output->SetNumberField(TEXT("attempt"), Int(*P, TEXT("attempt")));
		C.Output->SetStringField(TEXT("status"), Str(*P, TEXT("status")));
		if (C.Operation == TEXT("quest_step_count"))
		{
			C.Output->SetNumberField(TEXT("count"), Int(*P, TEXT("count")));
			return true;
		}
		const int64 Target = Int(Def, TEXT("target"), 1);
		int64 Value = 0;
		const bool Known = Meter(C, *S, Def, Value);
		C.Output->SetBoolField(TEXT("known"), Known);
		C.Output->SetNumberField(TEXT("target"), Target);
		if (Known)
		{
			C.Output->SetNumberField(TEXT("value"), Value);
			C.Output->SetBoolField(TEXT("ready"), Value >= Target && Str(*P, TEXT("status")) == TEXT("open"));
		}
		else C.Output->RemoveField(TEXT("status")); // No scalar fallback for unknown measurements.
		return true;
	}

	// The reserved key is outside the flat ID grammar. All data here is scoped to one host world.
	bool Publish(FESGContext& C, const FRow& A)
	{
		if (C.bResolvedIntent || !OptionalFields(A, EJson::Object, {TEXT("locations"), TEXT("overrides")}) ||
			!IdList(A, TEXT("unavailable")) || !OptionalIntegers(A, {TEXT("travel"), TEXT("revision")}, 0))
			return C.Fail(TEXT("invalid_guidance"));
		const int64 Travel = Int(A, TEXT("travel"), -1);
		auto& Locations = Ensure(Ensure(C.State(TEXT("quests")), TEXT("$views")), C.Issuer);
		const int64 Revision = Int(Locations, TEXT("revision"));
		if (Travel < Int(Locations, TEXT("travel")) || Revision != Int(A, TEXT("revision"), -1))
			return C.Fail(TEXT("stale_guidance"));
		for (const TCHAR* Field : {TEXT("locations"), TEXT("overrides")})
		{
			const auto* Values = Obj(A, Field);
			if (!Values) continue;
			if (Values->Values.Num() > 256) return C.Fail(TEXT("invalid_guidance"));
			for (const auto& Pair : Values->Values)
			{
				if (!Id(Pair.Key)) return C.Fail(TEXT("invalid_guidance"));
				if (FCString::Strcmp(Field, TEXT("locations")) == 0)
				{
					if (!Id(Str(*Values, Pair.Key))) return C.Fail(TEXT("invalid_guidance"));
				}
				else
				{
					const auto* Assignments = AsRow(Pair.Value);
					if (!Assignments || Assignments->Values.Num() > 64) return C.Fail(TEXT("invalid_guidance"));
					for (const auto& Item : Assignments->Values)
						if (!Id(Item.Key) || !Id(Str(*Assignments, Item.Key))) return C.Fail(TEXT("invalid_guidance"));
				}
			}
		}
		Locations.Values.Reset();
		for (const TCHAR* Field : {TEXT("travel"), TEXT("locations"), TEXT("overrides"), TEXT("unavailable")})
			if (A.HasField(Field)) Locations.SetField(Field, A.Values[Field]);
		Locations.SetNumberField(TEXT("revision"), Revision + 1);
		const int64 High = Int(C.State(TEXT("rules")), TEXT("seq"));
		Locations.SetNumberField(TEXT("baseline"), High);
		return Tracker(C, A);
	}

	bool Tracker(FESGContext& C, const FRow& A)
	{
		const auto* Views = Obj(C.State(TEXT("quests")), TEXT("$views"));
		const auto* Current = Views ? Obj(*Views, C.Issuer) : nullptr;
		if (!Current || (A.HasField(TEXT("travel")) && Int(A, TEXT("travel"), -1) != Int(*Current, TEXT("travel"))) ||
			(A.HasField(TEXT("scope")) && Str(A, TEXT("scope")) != C.Scope)) return C.Fail(TEXT("stale_guidance"));
		if (!Journal(C, *Current)) return false;
		C.Output->SetStringField(TEXT("scope"), C.Scope);
		C.Output->SetNumberField(TEXT("revision"), Int(*Current, TEXT("revision")));
		const auto& Rules = C.State(TEXT("rules"));
		const int64 High = Int(Rules, TEXT("seq"));
		const int64 From = FMath::Max(Int(*Current, TEXT("baseline")), Int(A, TEXT("after"), High));
		const auto* Events = Obj(Rules, TEXT("history"));
		if (From > High) return C.Fail(TEXT("stale_guidance"));
		// A missing history primes the current view silently. Never replay stale celebration cues.
		if (Events && From >= Int(Rules, TEXT("trimmed")))
			for (int64 I = From + 1; I <= High; ++I)
			{
				const auto* E = Obj(*Events, LexToString(I));
				if (!E || (Str(*E, TEXT("event")) != TEXT("quest_done") && Str(*E, TEXT("event")) != TEXT("quest_ready"))) continue;
				const FString Key = Str(*E, TEXT("run"));
				const auto* Run = Obj(RunTable(C.State(TEXT("quests"))), Key);
				if (Run && AllowedViewer(*Run, C.Issuer)) Ensure(*C.Output, TEXT("feedback")).SetNumberField(Key, I);
			}
		C.Output->SetNumberField(TEXT("through"), High);
		return true;
	}
}
