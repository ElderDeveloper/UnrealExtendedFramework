// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

namespace ESG::Tests::ActionMatrix
{
	using namespace ESG::World;

	static bool Same(const FValue& Actual,const FValue& Wanted)
	{
		if (!Actual || !Wanted || Actual->Type!=Wanted->Type) return false;
		if (Actual->Type==EJson::Number)
			return FMath::Abs(Actual->AsNumber()-Wanted->AsNumber())<=1.e-9;
		if (Actual->Type==EJson::Array)
		{
			if (Actual->AsArray().Num()!=Wanted->AsArray().Num()) return false;
			for (int32 I=0; I<Actual->AsArray().Num(); ++I)
				if (!Same(Actual->AsArray()[I],Wanted->AsArray()[I])) return false;
			return true;
		}
		if (const auto* Got=AsRow(Actual))
		{
			if (Got->Values.Num()!=AsRow(Wanted)->Values.Num()) return false;
			for (const auto& Pair : AsRow(Wanted)->Values)
				if (!Same(Got->TryGetField(Pair.Key),Pair.Value)) return false;
			return true;
		}
		return FJsonValue::CompareEqual(*Actual,*Wanted);
	}

	static bool Field(const FRow& Data,const FRow& Spec)
	{
		const FRow* Cursor=&Data;
		const auto& Segments=Arr(Spec,TEXT("field"));
		if (Segments.IsEmpty()) return false;
		for (int32 I=0; I<Segments.Num()-1; ++I)
		{
			Cursor=Obj(*Cursor,Segments[I]->AsString());
			if (!Cursor) return false;
		}
		return Same(Cursor->TryGetField(Segments.Last()->AsString()),Spec.TryGetField(TEXT("value")));
	}

	static bool CheckEdit(const FRow& Build,const FRow& Check)
	{
		if (Str(Check,TEXT("kind"))==TEXT("rule"))
		{
			const auto& Rules=Arr(Build,TEXT("rules"));
			if (Rules.Num()!=1 || !AsRow(Rules[0])) return false;
			const auto& Rule=*AsRow(Rules[0]);
			for (const auto& Pair : Check.Values)
			{
				if (Pair.Key==TEXT("kind")) continue;
				if (Pair.Key==TEXT("generation") && !Rule.HasField(Pair.Key) && !Int(Check,Pair.Key)) continue;
				if (!Same(Rule.TryGetField(Pair.Key),Pair.Value)) return false;
			}
			return true;
		}
		auto Value=Build.TryGetField(TEXT("root"));
		for (const auto& Edge : Arr(Check,TEXT("path")))
		{
			if (!AsRow(Value)) return false;
			const auto* Match=Arr(*AsRow(Value),TEXT("children")).FindByPredicate([&](const FValue& V)
				{ return AsRow(V) && Str(*AsRow(V),TEXT("edge"))==Edge->AsString(); });
			if (!Match) return false;
			Value=*Match;
		}
		if (Str(Check,TEXT("kind"))!=TEXT("stat")) return Same(Value,Check.TryGetField(TEXT("node")));
		const auto* Params=AsRow(Value) ? Obj(*AsRow(Value),TEXT("params")) : nullptr;
		return Params && Field(*Params,Check);
	}

	static const FRow* Base(const FRow& Catalog,const FRow& Sample)
	{
		if (const auto* Isolated=Obj(Sample,TEXT("root"))) return Isolated;
		const auto& List=Arr(Catalog,TEXT("programs"));
		const int64 Index=Int(Sample,TEXT("program"),-1);
		return Index>=0 && Index<List.Num() ? AsRow(List[static_cast<int32>(Index)]) : nullptr;
	}

	static TSharedRef<FRow> Source(const FString& ID,int64 Stacks,int64 Layer=1)
	{
		auto Command=MakeShared<FRow>();
		Command->SetStringField(TEXT("do"),TEXT("dynamic_set_source"));
		Command->SetStringField(TEXT("source"),ID);
		Command->SetNumberField(TEXT("revision"),0);
		Command->SetNumberField(TEXT("layer"),Layer);
		Ensure(*Command,TEXT("grants")).SetNumberField(ID,Stacks);
		return Command;
	}

	static TSharedRef<FRow> Request(const FRow& Root,const FRow& Mods)
	{
		auto Plan=Parse(TEXT(R"({"do":"dynamic_start","action":"test","activation":"probe","ordinal":1,"immediate":true,"trace":true,
			"definition":{"generation_limit":3,"addressing":1}})"));
		auto& Body=Ensure(*Plan,TEXT("definition"));
		Body.SetObjectField(TEXT("root"),Clone(Root));
		Body.SetObjectField(TEXT("modifiers"),Clone(Mods));
		return Plan;
	}

	// Eligibility is checked on the entire program. A local replacement may
	// still have no target. Distinguish a kind absent from this program from
	// a kind found in another input slot, using the actual native graph.
	static FString MissingTarget(const FRow& Root,const FRow& Mod)
	{
		const auto& Ops=Arr(Mod,TEXT("ops"));
		const auto* Op=Ops.Num()==1 ? AsRow(Ops[0]) : nullptr;
		const auto* Target=Op ? Obj(*Op,TEXT("target")) : nullptr;
		if (!Target) return {};
		FString Kind, Slot;
		for (const auto& Tag : Arr(*Target,TEXT("all_tags")))
		{
			if (Tag->AsString().StartsWith(TEXT("kind_"))) Kind=Tag->AsString();
			if (Tag->AsString().StartsWith(TEXT("slot_"))) Slot=Tag->AsString();
		}
		if (Kind.IsEmpty() || Slot.IsEmpty()) return {};
		bool Other=false;
		TArray<const FRow*> Nodes{&Root};
		while (!Nodes.IsEmpty())
		{
			const auto* Current=Nodes.Pop(EAllowShrinking::No);
			const auto& Tags=Arr(*Current,TEXT("tags"));
			if (Tags.ContainsByPredicate([&](const FValue& V){ return V->AsString()==Kind; }))
			{
				if (Tags.ContainsByPredicate([&](const FValue& V){ return V->AsString()==Slot; })) return {};
				Other=true;
			}
			for (const auto& Child : Arr(*Current,TEXT("children"))) if (AsRow(Child)) Nodes.Add(AsRow(Child));
		}
		return Other ? TEXT("other_slot") : TEXT("missing_kind");
	}

	static bool Individual(FAutomationTestBase& Test,const FRow& Catalog,const FRow& Sample)
	{
		const auto Key=Str(Sample,TEXT("modifier"));
		const auto* Mod=Obj(*Obj(Catalog,TEXT("modifiers")),Key);
		const auto* Core=Base(Catalog,Sample);
		if (!Mod || !Core) return false;
		FRow Mods;
		Mods.SetObjectField(Key,Clone(*Mod));
		auto Plan=Request(*Core,Mods);
		FESGContext C;
		C.Issuer=TEXT("alice");
		C.Scope=TEXT("test_world");
		if (!C.Run(TEXT("dynamic_set_source"),*Source(Key,Int(Sample,TEXT("count")))) ||
			!C.Run(TEXT("dynamic_preview"),*Plan)) return Test.TestTrue(TEXT("Compile ")+Key+TEXT(" ")+C.Error,false);
		const auto& Evidence=Ensure(Ensure(*C.Output,TEXT("provenance")),Key);
		const auto& Checks=Arr(Sample,TEXT("checks"));
		if (Bool(Evidence,TEXT("eligible"))!=Bool(Sample,TEXT("eligible")) ||
			Int(Evidence,TEXT("matches"))!=Checks.Num()) return Test.TestTrue(TEXT("Eligibility or targets ")+Key,false);
		for (const auto& V : Checks)
			if (!AsRow(V) || !CheckEdit(*C.Output,*AsRow(V))) return Test.TestTrue(TEXT("Edit mismatch ")+Key,false);
		FESGContext Control;
		Control.Issuer=C.Issuer;
		Control.Scope=C.Scope;
		if (!Control.Run(TEXT("dynamic_preview"),*Plan)) return false;
		const bool Changed=!Same(C.Output->TryGetField(TEXT("root")),Control.Output->TryGetField(TEXT("root"))) ||
			!Same(C.Output->TryGetField(TEXT("rules")),Control.Output->TryGetField(TEXT("rules")));
		if (!Sample.HasTypedField<EJson::Boolean>(TEXT("changed")) || Changed!=Bool(Sample,TEXT("changed")))
			return Test.TestTrue(TEXT("Effective edit ")+Key,false);
		if (!Changed && Bool(Evidence,TEXT("eligible")))
		{
			const FString Why=Checks.IsEmpty() ? MissingTarget(*Core,*Mod) : FString(TEXT("unchanged_value"));
			if (Why.IsEmpty() || Why!=Str(Sample,TEXT("reason"))) return Test.TestTrue(TEXT("Target diagnostic ")+Key,false);
			// A retained source can change provenance without changing a single
			// provider dispatch. Compare both executions at the same ordinal.
			Control.Events.Reset();
			C.Events.Reset();
			if (!Control.Run(TEXT("dynamic_start"),*Plan) || !C.Run(TEXT("dynamic_start"),*Plan) ||
				C.Events.IsEmpty() || C.Events.Num()!=Control.Events.Num()) return false;
			for (int32 I=0; I<C.Events.Num(); ++I)
				if (!Same(C.Events[I],Control.Events[I])) return Test.TestTrue(TEXT("Neutral dispatch ")+Key,false);
		}
		else if (Sample.HasField(TEXT("reason"))) return false;
		return true;
	}

	static bool Mixed(FAutomationTestBase& Test,const FRow& Root,const FRow& Mods)
	{
		auto Plan=Request(Root,Mods);
		auto Keys=SortedKeys(Mods);
		FString Baseline;
		for (const bool Reverse : {false,true})
		{
			FESGContext C;
			C.Issuer=TEXT("alice");
			C.Scope=TEXT("test_world");
			for (int32 I=0; I<Keys.Num(); ++I)
			{
				const auto& Name=Keys[Reverse ? Keys.Num()-1-I : I];
				if (!C.Run(TEXT("dynamic_set_source"),*Source(Name,1))) return false;
			}
			if (!C.Run(TEXT("dynamic_preview"),*Plan)) return Test.TestTrue(TEXT("Mixed preview ")+C.Error,false);
			auto Compiled=C.Output;
			C.Events.Reset();
			if (!C.Run(TEXT("dynamic_start"),*Plan)) return Test.TestTrue(TEXT("Mixed execution ")+C.Error,false);
			FRow Trace;
			Trace.SetObjectField(TEXT("build"),Compiled);
			Trace.SetObjectField(TEXT("output"),C.Output);
			Trace.SetArrayField(TEXT("events"),C.Events);
			if (!Reverse) Baseline=Json(Trace);
			else if (!Test.TestTrue(TEXT("Reverse input order preserves normalized graph, reactions and provider dispatch"),Baseline==Json(Trace))) return false;
		}
		return true;
	}

	static bool Dependency(FAutomationTestBase& Test,const FRow& Mods,const FRow& Pair)
	{
		const FString First=Str(Pair,TEXT("first")), Last=Str(Pair,TEXT("last"));
		if (!Obj(Mods,First) || !Obj(Mods,Last)) return false;
		FRow Sources;
		Sources.SetField(First,Mods.TryGetField(First));
		Sources.SetField(Last,Mods.TryGetField(Last));
		const auto Trigger=Parse(TEXT(R"({"type":"action","id":"press","tags":["kind_action","slot_primary"],
			"event":"fire","params":{"do":"rule_emit","event":"pressed"}})"));
		auto Plan=Request(*Trigger,Sources);
		for (const bool Reverse : {false,true})
		{
			FESGContext C;
			C.Issuer=TEXT("alice");
			C.Scope=TEXT("test_world");
			if (!C.Run(TEXT("dynamic_set_source"),*Source(First,4,Reverse ? 4 : 1)) ||
				!C.Run(TEXT("dynamic_set_source"),*Source(Last,1,2)) || !C.Run(TEXT("dynamic_start"),*Plan)) return false;
			const auto& Trace=Arr(*C.Output,TEXT("reactions"));
			if (!Test.TestEqual(TEXT("Only an earlier reaction body can enable a missing tag"),Trace.Num(),Reverse ? 1 : 2)) return false;
			if (Reverse) continue;
			const auto& Split=*AsRow(Trace.Last());
			if (!Test.TestTrue(TEXT("One second-generation branch, half coefficient, no recursion"),
				Int(Split,TEXT("generation"))==1 && Num(Split,TEXT("outgoing"))==.5 &&
				Str(Split,TEXT("outcome"))==TEXT("fired"))) return false;
			const bool Found=C.Events.ContainsByPredicate([&](const auto& V)
			{
				const auto& E=*AsRow(V);
				const auto* Payload=Obj(E,TEXT("data"));
				return Str(E,TEXT("marker")).StartsWith(Last+TEXT("_")) && Payload && Int(*Payload,TEXT("count"))==2;
			});
			if (!Test.TestTrue(TEXT("Child callback requests the expected pair"),Found)) return false;
		}
		return true;
	}

	static bool Callback(FSQLFixture& DB,const FRow& Catalog,const FRow& Probe)
	{
		const FString Key=Str(Probe,TEXT("modifier"));
		const auto* Mod=Obj(*Obj(Catalog,TEXT("modifiers")),Key);
		const auto* Core=Base(Catalog,Probe);
		const auto& Expected=Arr(Probe,TEXT("expect"));
		if (!Mod || !Core || Expected.IsEmpty()) return false;
		FRow Mods;
		Mods.SetObjectField(Key,Clone(*Mod));
		auto Plan=Request(*Core,Mods);
		Plan->SetNumberField(TEXT("seed"),Int(Probe,TEXT("seed")));
		Plan->SetBoolField(TEXT("immediate"),false);
		auto& Definition=Ensure(*Plan,TEXT("definition"));
		Definition.SetNumberField(TEXT("pulses"),Expected.Num());
		Definition.SetArrayField(TEXT("wait_for"),{MakeShared<FJsonValueString>(TEXT("contact"))});
		Definition.SetObjectField(TEXT("callbacks"),Parse(TEXT(R"({"contact":{"provider":"instrument","generation":9}})")));
		auto SourceRow=Source(Key,1);
		FESGRequest R;
		R.Issuer=TEXT("alice");
		R.Scope=TEXT("probe_")+Key;
		auto Send=[&](const FString& RequestKey,const FRow& Command)
		{
			R.Request=RequestKey;
			R.Input=Json(Command);
			const auto Reply=DB.Run(R);
			DB.Test.TestTrue(Key+TEXT(" ")+RequestKey+TEXT(" ")+Reply.Reason,Reply.bAccepted && Reply.bTerminal);
			return Reply;
		};
		Send(TEXT("equip"),*SourceRow);
		Send(TEXT("begin"),*Plan);
		SourceRow->SetNumberField(TEXT("revision"),1);
		Ensure(*SourceRow,TEXT("grants")).Values.Reset();
		Send(TEXT("remove"),*SourceRow);
		if (!DB.Reopen()) return false;
		for (int32 I=0; I<Expected.Num(); ++I)
		{
			const auto& Health=Arr(Probe,TEXT("health"));
			if (Health.IsValidIndex(I) && Health[I]->AsNumber()>=0)
			{
				const auto Update=Parse(TEXT(R"({"do":[{"do":"rule_fact","key":"known","value":1},
					{"do":"rule_fact","key":"health","value":1}]})"));
				Arr(*Update,TEXT("do"))[1]->AsObject()->SetNumberField(TEXT("value"),Health[I]->AsNumber());
				Send(TEXT("health_")+LexToString(I),*Update);
			}
			auto Pulse=Parse(I==0 ? TEXT(R"({"do":"dynamic_resume","activation":"probe","slot":"contact","provider":"instrument","generation":9,"settle":true})")
				: TEXT(R"({"do":"dynamic_settle_pulse","activation":"probe"})"));
			Pulse->SetNumberField(TEXT("ordinal"),I+1);
			Pulse->SetNumberField(TEXT("revision"),I+1);
			const auto Result=Send(TEXT("pulse_")+LexToString(I),*Pulse);
			if (!Result.bAccepted) return false;
			const auto& Rolls=Arr(Probe,TEXT("rolls"));
			const auto View=Parse(Result.Output);
			if (Rolls.IsValidIndex(I))
			{
				const auto& Trace=Arr(*View,TEXT("reactions"));
				if (!DB.Test.TestTrue(Key+TEXT(" independent draw"),
					!Trace.IsEmpty() && Int(*AsRow(Trace[0]),TEXT("draw"),-1)==static_cast<int64>(Rolls[I]->AsNumber()))) return false;
			}
			bool Match=false;
			for (const auto& V : Result.Events)
			{
				const auto& E=*AsRow(V);
				if (Str(E,TEXT("event"))!=TEXT("sample")) continue;
				Match |= Probe.HasField(TEXT("field")) ? Field(E,Probe) : Str(E,TEXT("marker"))==Str(Probe,TEXT("marker"));
			}
			if (!DB.Test.TestEqual(Key+TEXT(" provider output at beat ")+LexToString(I+1),Match,Expected[I]->AsBool())) return false;
			if (I==0)
			{
				if (!DB.Reopen()) return false;
				const auto Replay=DB.Run(R);
				if (!DB.Test.TestTrue(Key+TEXT(" stable callback receipt"),Replay.bReplay && Replay.bAccepted &&
					Replay.Events.IsEmpty() && Replay.Output==Result.Output)) return false;
			}
			if (I==Expected.Num()-1 && Str(*View,TEXT("phase"))!=TEXT("completed")) return false;
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicPrivateMatrixTest, "UnrealExtendedSQLGameplay.DynamicActions.PrivateMatrix",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDynamicPrivateMatrixTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::ActionMatrix;
	FString Path, Body;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGActionFixture="),Path))
	{
		AddInfo(TEXT("Skipped external modifier matrix. Supply -ESGActionFixture=<file>."));
		return true;
	}
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("External modifier replay"),FFileHelper::LoadFileToString(Body,*Path) && Decode(Body,Root) &&
		Int(*Root,TEXT("version"))==2 && Obj(*Root,TEXT("stats")) && Obj(*Root,TEXT("modifiers")))) return false;
	const auto& Mods=*Obj(*Root,TEXT("modifiers"));
	const auto& Programs=Arr(*Root,TEXT("programs"));
	const auto& Cases=Arr(*Root,TEXT("cases"));
	const auto& Probes=Arr(*Root,TEXT("probes"));
	const auto& Stats=*Obj(*Root,TEXT("stats"));
	if (!TestTrue(TEXT("Complete fixture"),!Programs.IsEmpty() && !Mods.Values.IsEmpty() &&
		Cases.Num()==2*Programs.Num()*Mods.Values.Num() && Probes.Num()==Mods.Values.Num())) return false;
	TSet<FString> Seen, Direct, Exercised;
	int32 Eligible=0, Matched=0, Changed=0, OtherSlot=0, MissingKind=0, UnchangedValue=0;
	for (const auto& V : Cases)
	{
		const auto* Sample=World::AsRow(V);
		if (!Sample) return false;
		const auto Name=Str(*Sample,TEXT("modifier"));
		const int64 Index=Int(*Sample,TEXT("program")), Rank=Int(*Sample,TEXT("count"));
		const auto ID=FString::Printf(TEXT("%s_%lld_%lld"),*Name,Index,Rank);
		if (Seen.Contains(ID) || (Rank!=1 && Rank!=20) || !Individual(*this,*Root,*Sample))
		{
			AddError(TEXT("Failed individual build ")+ID);
			return false;
		}
		Seen.Add(ID);
		Eligible+=Bool(*Sample,TEXT("eligible"));
		Changed+=Bool(*Sample,TEXT("changed"));
		const auto Why=Str(*Sample,TEXT("reason"));
		OtherSlot+=Why==TEXT("other_slot");
		MissingKind+=Why==TEXT("missing_kind");
		UnchangedValue+=Why==TEXT("unchanged_value");
		if (!Arr(*Sample,TEXT("checks")).IsEmpty()) { Direct.Add(Name); ++Matched; }
	}
	TestEqual(TEXT("Filter passes"),int64(Eligible),Int(Stats,TEXT("eligible")));
	TestEqual(TEXT("Targets"),int64(Matched),Int(Stats,TEXT("matched")));
	TestEqual(TEXT("Changed graphs"),int64(Changed),Int(Stats,TEXT("changed")));
	TestEqual(TEXT("Outside requested slot"),int64(OtherSlot),Int(Stats,TEXT("other_slot")));
	TestEqual(TEXT("Missing node kind"),int64(MissingKind),Int(Stats,TEXT("missing_kind")));
	TestEqual(TEXT("Neutral value"),int64(UnchangedValue),Int(Stats,TEXT("unchanged_value")));
	TestEqual(TEXT("All eligible builds classified"),Eligible,Changed+OtherSlot+MissingKind+UnchangedValue);
	TestEqual(TEXT("Matched or natural absence"),Matched,Changed+UnchangedValue);
	AddInfo(FString::Printf(TEXT("ESGActionEdits changed=%d other_slot=%d missing_kind=%d unchanged_value=%d neutral_dispatches=%d"),
		Changed,OtherSlot,MissingKind,UnchangedValue,OtherSlot+MissingKind+UnchangedValue));
	TestEqual(TEXT("Distinct modifiers with targets"),int64(Direct.Num()),Int(Stats,TEXT("direct")));
	for (const auto& V : Programs)
		if (!World::AsRow(V) || !Mixed(*this,*World::AsRow(V),Mods)) return false;
	for (const auto& V : Arr(*Root,TEXT("pairs")))
		if (!World::AsRow(V) || !Dependency(*this,Mods,*World::AsRow(V))) return false;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	for (const auto& V : Probes)
	{
		const auto* Probe=World::AsRow(V);
		if (!Probe || !Callback(DB,*Root,*Probe)) return false;
		Exercised.Add(Str(*Probe,TEXT("modifier")));
	}
	TestEqual(TEXT("Unique callback probes"),Exercised.Num(),Mods.Values.Num());
	AddInfo(FString::Printf(TEXT("Projection %s. %d builds, %d eligible, %d matched, %d direct modifiers, %d mixed pairs, %d delayed SQL callback probes."),
		*Str(*Root,TEXT("digest")),Seen.Num(),Eligible,Matched,Direct.Num(),Programs.Num(),Exercised.Num()));
	return true;
}
#endif
