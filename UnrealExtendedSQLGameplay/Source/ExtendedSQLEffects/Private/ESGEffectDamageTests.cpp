// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectTestTools.h"
#include "JsonGlobals.h"
#include "Logging/LogScopedVerbosityOverride.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ESG::Tests::Effects
{
	/** Change rows behind the back of the module, as a damaged file or somebody with an editor would. */
	static bool Damage(FSQLFixture& T, const FString& Sql, int32 Rows)
	{
		FESQLCommand Fault;
		auto& Statement = Fault.Statements.AddDefaulted_GetRef();
		Statement.Sql = Sql;
		Statement.ExpectedChanges = Rows;
		auto Reply = MakeShared<FESQLResult>();
		T.Db->Write(MoveTemp(Fault),[Reply](FESQLResult Result) { *Reply = MoveTemp(Result); });
		T.Drain();
		return T.Test.TestTrue(TEXT("Damage ") + Reply->Message,Reply->IsSuccess()) && T.Reopen();
	}
	static FString Lose(const TCHAR* Family, const TCHAR* Entity)
	{
		return FString::Printf(TEXT("DELETE FROM rule_record WHERE scope='test_world' AND module='effects' AND family='%s' AND entity='%s'"),Family,Entity);
	}
	static FString Edit(const TCHAR* Family, const TCHAR* Entity, const TCHAR* Body)
	{
		return FString::Printf(TEXT("UPDATE rule_record SET body=%s WHERE scope='test_world' AND module='effects' AND family='%s' AND entity='%s'"),Body,Family,Entity);
	}
	static int64 Count(FSQLFixture& T, const TCHAR* Where)
	{
		FESQLStatement Q;
		Q.Sql = FString(TEXT("SELECT count(*) FROM rule_record WHERE scope='test_world' AND module='effects' AND ")) + Where;
		auto Reply = MakeShared<FESQLResult>();
		T.Db->Read(MoveTemp(Q),[Reply](FESQLResult Result) { *Reply = MoveTemp(Result); });
		T.Drain();
		return Reply->Rows.Num() == 1 ? Reply->Rows[0][0].IntegerValue : -1;
	}

	/** A guard in a group that asks for the health of its owner, a bleeding with rules of yesterday, and a curse that
	 * follows the power of somebody else. */
	static bool Seed(FSQLFixture& T)
	{
		return T.Open() && T.Send(TEXT("seed"),TEXT(R"({"do":[
			{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100,"maximum":100},"speed":{"amount":10}}},
			{"do":"attribute_add","owner":"b","attributes":{"power":{"amount":3}}},
			{"do":"effect_define","effect":"ward","lifetime":"endless","stacking":{"max":3,"numbers":"each"},"needs":{"to_work":{"attribute":"hp","at_least":1}},
				"alters":[{"attribute":"hp","times":0.5}],"while_active":[{"attribute":"speed","amount":5}]},
			{"do":"effect_define","effect":"bleed","seconds":60,"period":1,"on_tick":[{"attribute":"hp","amount":-4}]},
			{"do":"effect_define","effect":"curse","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"attribute":"power","of":"origin","when":"always"}}]},
			{"do":"effect_apply","owner":"a","effect":"ward"},
			{"do":"effect_apply","owner":"a","effect":"bleed"},
			{"do":"effect_apply","owner":"a","origin":"b","effect":"curse"},
			{"do":"effect_define","effect":"bleed","seconds":60,"period":1,"on_tick":[{"attribute":"hp","amount":-6}]}]})")).bAccepted;
	}

	/** What somebody may do next. Every answer has to come, whatever it says. */
	static TArray<FString> Go(FSQLFixture& T)
	{
		struct FStep { int64 Now; const TCHAR* Plan; };
		static const FStep Steps[] =
		{
			{1500,TEXT(R"({"do":"effect_apply","owner":"a","effect":"ward"})")},
			{1500,TEXT(R"({"do":"effect_hit","owner":"a","attribute":"hp","amount":-20})")},
			{1500,TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"hp"})")},
			{1500,TEXT(R"({"do":"effect_find","owner":"a"})")},
			{1500,TEXT(R"({"do":"effect_view","owner":"a"})")},
			{1500,TEXT(R"({"do":"attribute_change","owner":"b","attribute":"power","amount":2})")},
			{1500,TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"speed"})")},
			{1600,TEXT(R"({"do":"effect_remove","owner":"a","query":{"effects":["ward"]}})")},
			{1600,TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"speed"})")},
			{4000,TEXT(R"({"do":"effect_advance"})")},
			{4000,TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"hp"})")},
			{4000,TEXT(R"({"do":"effect_retire","owner":"b","generation":2})")},
			{4000,TEXT(R"({"do":"effect_find","owner":"a"})")}
		};
		TArray<FString> Answers;
		for (const FStep& Step : Steps)
		{
			FESGRequest R;
			R.Scope = TEXT("test_world");
			R.Issuer = TEXT("alice");
			R.Request = FString::Printf(TEXT("go_%d"),Answers.Num());
			R.Input = Step.Plan;
			R.Now = Step.Now;
			const auto Reply = T.Run(R);
			T.Test.TestTrue(FString(TEXT("An answer to ")) + Step.Plan + TEXT(" ") + Reply.Reason,Reply.bTerminal);
			Answers.Add(Reply.bAccepted ? Reply.Output : TEXT("refused: ") + Reply.Reason);
		}
		return Answers;
	}

	static bool Tells(const FESGResult& Opened, const TCHAR* Record, const TCHAR* Reason)
	{
		return Arr(*Parse(Opened.Output),TEXT("problems")).ContainsByPredicate([&](const auto& V)
			{ return Str(*V->AsObject(),TEXT("record")) == Record && Str(*V->AsObject(),TEXT("reason")) == Reason; });
	}
	static const TCHAR* Opening = TEXT(R"({"do":"rule_open","session":"second"})");
}

// The indexes follow from the effects. Whatever happens to them, the answers are those of an intact world as soon as
// the loss can be noticed: at once if a row is missing, and with the opening of the world in any case.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectLostIndexes,"UnrealExtendedSQLGameplay.Effects.LostIndexesSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectLostIndexes::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	TArray<FString> Right;
	{
		Tests::FSQLFixture T(*this);
		if (!Seed(T) || !T.Reopen()) return false;
		Right = Go(T);
		TestTrue(TEXT("Two guards, one tick of yesterday"),Right[2].Contains(TEXT("\"amount\":93")));
	}
	struct FCase { const TCHAR* Name; FString Sql; int32 Rows; const TCHAR* Place; bool bAtOnce; };
	const FCase Cases[] =
	{
		{TEXT("the row of the owner"),Lose(TEXT("owners"),TEXT("a")),1,TEXT("owners/a"),true},
		{TEXT("the row of the sender"),Lose(TEXT("owners"),TEXT("b")),1,TEXT("owners/b"),true},
		{TEXT("the row of the group"),Lose(TEXT("groups"),TEXT("a/1/ward")),1,TEXT("groups/a/1/ward"),true},
		{TEXT("who reads the owner"),Lose(TEXT("watches"),TEXT("a")),1,TEXT("watches/a"),true},
		{TEXT("who reads the sender"),Lose(TEXT("watches"),TEXT("b")),1,TEXT("watches/b"),true},
		{TEXT("all indexes"),TEXT("DELETE FROM rule_record WHERE scope='test_world' AND module='effects' AND family IN ('owners','groups','watches')"),5,TEXT("owners/a"),true},
		{TEXT("a handle too many on the owner"),Edit(TEXT("owners"),TEXT("a"),TEXT("json_set(body,'$.v.members.effect_99',99,'$.v.sent.effect_98',98)")),1,TEXT("owners/a"),true},
		{TEXT("a handle too many in the group"),Edit(TEXT("groups"),TEXT("a/1/ward"),TEXT("json_set(body,'$.v.members[0]','effect_99')")),1,TEXT("groups/a/1/ward"),true},
		{TEXT("a handle too many among the readers"),Edit(TEXT("watches"),TEXT("b"),TEXT("json_set(body,'$.v.members.effect_99',json('true'))")),1,TEXT("watches/b"),true},
		{TEXT("an empty row of the owner"),Edit(TEXT("owners"),TEXT("a"),TEXT("json_set(body,'$.v',json('{}'))")),1,TEXT("owners/a"),false},
		{TEXT("an empty row of the group"),Edit(TEXT("groups"),TEXT("a/1/ward"),TEXT("json_set(body,'$.v',json('{}'))")),1,TEXT("groups/a/1/ward"),true},
		{TEXT("an empty row of the readers"),Edit(TEXT("watches"),TEXT("b"),TEXT("json_set(body,'$.v',json('{}'))")),1,TEXT("watches/b"),false},
		{TEXT("a row of the owner without sense"),Edit(TEXT("owners"),TEXT("a"),TEXT("json_set(body,'$.v',json('{\"members\":[1,\"x\"],\"sent\":5,\"due\":\"soon\",\"clocks\":7}'))")),1,TEXT("owners/a"),false},
		{TEXT("a group without sense"),Edit(TEXT("groups"),TEXT("a/1/ward"),TEXT("json_set(body,'$.v',json('{\"members\":[1,null,{}],\"cue_group\":3}'))")),1,TEXT("groups/a/1/ward"),true},
		{TEXT("readers without sense"),Edit(TEXT("watches"),TEXT("b"),TEXT("json_set(body,'$.v',json('{\"members\":4,\"reads\":[],\"seen\":\"x\"}'))")),1,TEXT("watches/b"),false}
	};
	for (const FCase& Case : Cases)
		for (const bool bOpens : {false,true})
		{
			const FString Name = FString::Printf(TEXT("Without %s%s"),Case.Name,bOpens ? TEXT(", opened") : TEXT(""));
			Tests::FSQLFixture T(*this);
			if (!Seed(T) || !Damage(T,Case.Sql,Case.Rows)) return false;
			if (bOpens) TestTrue(Name + TEXT(": the host learns of it"),Tells(T.Send(TEXT("open"),Opening),Case.Place,TEXT("index_repaired")));
			const auto Answers = Go(T);
			if (bOpens || Case.bAtOnce)
			{
				for (int32 I=0; I<Right.Num(); ++I) TestEqual(FString::Printf(TEXT("%s: answer %d"),*Name,I),Answers[I],Right[I]);
				TestEqual(Name + TEXT(": no dead handle stays"),Count(T,TEXT("body LIKE '%effect_9%'")),int64(0));
			}
			const auto Again = T.Send(TEXT("again"),TEXT(R"({"do":"rule_open","session":"third"})"),4000);
			if (bOpens || Case.bAtOnce) TestEqual(Name + TEXT(": nothing is left to repair"),Int(*Parse(Again.Output),TEXT("problem_count")),int64(0));
			// The world is the same again for good.
			TestEqual(Name + TEXT(": both effects are listed"),Int(*Parse(T.Send(TEXT("listed"),TEXT(R"({"do":"effect_find","owner":"a","effect":"bleed"})"),4000).Output),TEXT("count")),int64(1));
		}
	return true;
}

// Most worlds have no effects, or none that anything is due for. That is no damage, and nothing is written about it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectQuietOpening,"UnrealExtendedSQLGameplay.Effects.OpeningWithoutEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectQuietOpening::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	const TCHAR* Worlds[] =
	{
		TEXT(R"({"do":"rule_change","key":"gold","amount":1})"),
		TEXT(R"({"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100}}})"),
		TEXT(R"({"do":"effect_define","effect":"calm","lifetime":"endless","labels":["calm"]})"),
		TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100}}},{"do":"effect_apply","owner":"a","effect":"calm","lifetime":"endless","labels":["calm"]}]})"),
		TEXT(R"({"do":[{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100}}},{"do":"effect_apply","owner":"a","effect":"calm","lifetime":"endless","labels":["calm"]},
			{"do":"effect_remove","owner":"a","handle":"effect_1","revision":1}]})")
	};
	for (const TCHAR* Plan : Worlds)
	{
		FMemoryWorld W{*this};
		W.Send(Plan,1);
		const auto* Before = Obj(*W.State,TEXT("effects"));
		const FString Rows = Before ? Json(*Before) : FString();
		const auto Opened = W.Send(TEXT(R"({"do":"rule_open","session":"monday"})"),2);
		TestTrue(TEXT("Nothing to report"),!Bool(*Opened,TEXT("more")) && Arr(*Opened,TEXT("problems")).IsEmpty() && !Int(*Opened,TEXT("problem_count")));
		const auto* After = Obj(*W.State,TEXT("effects"));
		TestEqual(TEXT("The rows stay as they were"),After ? Json(*After) : FString(),Rows);
	}
	return true;
}

// An effect whose own row is gone cannot come back. Nobody trips over what it has left, and its values leave.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectLostMember,"UnrealExtendedSQLGameplay.Effects.LostEffectSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectLostMember::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	for (const bool bOpens : {false,true})
	{
		Tests::FSQLFixture T(*this);
		if (!Seed(T) || !Damage(T,Lose(TEXT("live"),TEXT("effect_1")),1)) return false;
		if (bOpens) TestTrue(TEXT("The host learns which effect is lost"),Tells(T.Send(TEXT("open"),Opening),TEXT("live/effect_1"),TEXT("effect_lost")));
		auto Number = [&](const TCHAR* Key, const TCHAR* Attribute, int64 Now)
		{
			return Num(*Parse(T.Send(Key,*FString::Printf(TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"%s"})"),Attribute),Now).Output),TEXT("amount"));
		};
		const auto Applied = Parse(T.Send(TEXT("apply"),TEXT(R"({"do":"effect_apply","owner":"a","effect":"ward"})"),500).Output);
		TestTrue(TEXT("A new one begins its own group"),Str(*Applied,TEXT("handle")) == TEXT("effect_4") && Int(*Applied,TEXT("stacks")) == 1);
		TestEqual(TEXT("The lost one no longer adds anything"),Number(TEXT("speed"),TEXT("speed"),500),18.);
		T.Send(TEXT("hit"),TEXT(R"({"do":"effect_hit","owner":"a","attribute":"hp","amount":-20})"),500);
		TestEqual(TEXT("And guards nobody"),Number(TEXT("health"),TEXT("hp"),500),90.);
		const auto Found = Parse(T.Send(TEXT("find"),TEXT(R"({"do":"effect_find","owner":"a"})"),500).Output);
		const auto* Listed = Obj(*Found,TEXT("effects"));
		TestTrue(TEXT("The list knows the others"),Int(*Found,TEXT("count")) == 3 && Listed && !Listed->HasField(TEXT("effect_1")) && Listed->HasField(TEXT("effect_2")) && Listed->HasField(TEXT("effect_3")));
		const auto Seen = Parse(T.Send(TEXT("view"),TEXT(R"({"do":"effect_view","owner":"a"})"),500).Output);
		TestTrue(TEXT("And so does the view"),Obj(*Seen,TEXT("effects")) && Obj(*Seen,TEXT("effects"))->Values.Num() == 3);
		T.Send(TEXT("gone"),TEXT(R"({"do":"effect_remove","owner":"a","handle":"effect_1","revision":1})"),500,TEXT("ended"));
		T.Send(TEXT("remove"),TEXT(R"({"do":"effect_remove","owner":"a","handle":"effect_4","revision":1})"),500);
		TestEqual(TEXT("Only the curse is left"),Number(TEXT("after"),TEXT("speed"),500),13.);
		TestEqual(TEXT("No index names it any more"),Count(T,TEXT("family<>'live' AND (body LIKE '%effect_1\"%' OR body LIKE '%effect_4\"%')")),int64(0));
	}
	return true;
}

// The rules of yesterday are gone. The effect that runs by them keeps what it gives until it ends, and the opening
// puts it aside for the host.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectLostProgram,"UnrealExtendedSQLGameplay.Effects.LostProgramSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectLostProgram::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	for (const TCHAR* Sql : {TEXT("DELETE FROM rule_record WHERE scope='test_world' AND module='effects' AND family='programs' AND entity='haste@1'"),
		TEXT("UPDATE rule_record SET body=json_set(body,'$.v',json('{}')) WHERE scope='test_world' AND module='effects' AND family='programs' AND entity='haste@1'")})
		for (const bool bOpens : {false,true})
		{
			Tests::FSQLFixture T(*this);
			if (!Seed(T)) return false;
			T.Send(TEXT("old"),TEXT(R"({"do":[
				{"do":"effect_define","effect":"haste","seconds":9,"period":1,"stacking":{"max":2},"while_active":[{"attribute":"speed","amount":7}],"starts":[{"on":"over","effect":"ward"}]},
				{"do":"effect_apply","owner":"a","effect":"haste"},
				{"do":"effect_define","effect":"haste","seconds":9,"period":1,"stacking":{"max":2},"while_active":[{"attribute":"speed","amount":1}]}]})"));
			if (!Damage(T,Sql,1)) return false;
			auto Speed = [&](const TCHAR* Key, int64 Now) { return Num(*Parse(T.Send(Key,TEXT(R"({"do":"attribute_amount","owner":"a","attribute":"speed"})"),Now).Output),TEXT("amount")); };
			if (bOpens)
			{
				TestTrue(TEXT("The host learns of it"),Tells(T.Send(TEXT("open"),Opening),TEXT("live/effect_4"),TEXT("invalid_member")));
				TestEqual(TEXT("Its values have left"),Speed(TEXT("without"),0),18.);
				TestEqual(TEXT("It waits for a decision"),Int(*Parse(T.Send(TEXT("aside"),TEXT(R"({"do":"effect_unresolved","owner":"a"})")).Output),TEXT("count")),int64(1));
				T.Send(TEXT("fresh"),TEXT(R"({"do":"effect_apply","owner":"a","effect":"haste"})"));
				TestEqual(TEXT("And a new one runs by the new rules"),Speed(TEXT("with"),0),19.);
			}
			else
			{
				T.Send(TEXT("join"),TEXT(R"({"do":"effect_apply","owner":"a","effect":"haste"})"),0,TEXT("program_conflict"));
				TestEqual(TEXT("It keeps what it gives"),Speed(TEXT("kept"),500),25.);
				T.Send(TEXT("hit"),TEXT(R"({"do":"effect_hit","owner":"a","attribute":"hp","amount":-1})"),500);
				T.Send(TEXT("find"),TEXT(R"({"do":"effect_find","owner":"a"})"),500);
				T.Send(TEXT("view"),TEXT(R"({"do":"effect_view","owner":"a"})"),500);
				T.Send(TEXT("time"),TEXT(R"({"do":"effect_advance"})"),9000);
			}
			for (int32 I=0; I<8 && Bool(*Parse(T.Send(*FString::Printf(TEXT("on_%d"),I),TEXT(R"({"do":"effect_advance"})"),9000).Output),TEXT("more")); ++I) {}
			TestEqual(TEXT("Its time is over like that of any other"),Speed(TEXT("over"),9000),18.);
		}
	return true;
}

namespace ESG::Tests::Effects
{
	/** One row or field of the saved effects, and what happens to it. */
	struct FHarm
	{
		FString Family, Key, Field;
		/** -2 takes it away, -1 empties it, and any other number fills it with something that makes no sense. */
		int32 Kind = -2;
		FString Name() const { return FString::Printf(TEXT("%s/%s/%s (%d)"),*Family,*Key,*Field,Kind); }
	};
	static TSharedPtr<FJsonValue> Nonsense(int32 Kind)
	{
		if (Kind == 0) return MakeShared<FJsonValueNumber>(-7.5);
		if (Kind == 1) return MakeShared<FJsonValueString>(TEXT("x/y"));
		if (Kind == 2) return MakeShared<FJsonValueArray>(TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(1),MakeShared<FJsonValueNull>()});
		if (Kind == 3) return MakeShared<FJsonValueBoolean>(true);
		if (Kind == 4) return MakeShared<FJsonValueNull>();
		return MakeShared<FJsonValueObject>(MakeShared<FJsonObject>());
	}
	static void Hurt(FJsonObject& Effects, const FHarm& Harm)
	{
		auto& Rows = Harm.Key.IsEmpty() ? Effects : Ensure(Effects,Harm.Family);
		auto& Holder = Harm.Field.IsEmpty() ? Rows : Ensure(Rows,Harm.Key);
		const FString& Name = !Harm.Field.IsEmpty() ? Harm.Field : !Harm.Key.IsEmpty() ? Harm.Key : Harm.Family;
		if (Harm.Kind == -2) Holder.RemoveField(Name);
		else Holder.SetField(Name,Harm.Kind == -1 ? Nonsense(5) : Nonsense(Harm.Kind));
	}
	/** A world with something in every family. */
	static bool Fill(FMemoryWorld& W)
	{
		W.Send(TEXT(R"({"do":[
			{"do":"rule_calendar","clock":"days","to":0,"period":86400000},
			{"do":"attribute_add","owner":"a","attributes":{"hp":{"kind":"pool","amount":100,"maximum":100},"stamina":{"kind":"pool","amount":50,"whole":true},"speed":{"amount":10},"power":{"amount":3}}},
			{"do":"attribute_add","owner":"b","attributes":{"hp":{"kind":"pool","amount":100},"speed":{"amount":0},"power":{"amount":3}}},
			{"do":"attribute_add","owner":"c","attributes":{"hp":{"kind":"pool","amount":100},"speed":{"amount":0},"power":{"amount":3}}},
			{"do":"effect_define","effect":"ward","lifetime":"endless","stacking":{"max":3,"numbers":"each"},"needs":{"to_work":{"attribute":"hp","at_least":1}},
				"alters":[{"attribute":"hp","times":0.5}],"while_active":[{"attribute":"speed","amount":5}],"shows":[{"cue":"glow","lasts":true}]},
			{"do":"effect_define","effect":"bleed","seconds":60,"period":1,"stacking":{"max":4,"at_end":"one"},"on_tick":[{"attribute":"hp","amount":-4}],"shows":[{"cue":"drop","on":"ticked"}]},
			{"do":"effect_define","effect":"curse","lifetime":"endless","while_active":[{"attribute":"speed","amount":{"attribute":"power","of":"origin","when":"always"}}]},
			{"do":"effect_define","effect":"might","lifetime":"endless","stacking":{"by":"source"},"while_active":[{"attribute":"power","amount":{"level":1}}]},
			{"do":"effect_define","effect":"frost","clock":"days","duration_ms":5,"period_ms":1,"on_tick":[{"attribute":"hp","amount":-1}]},
			{"do":"effect_define","effect":"gift","on_tick":[{"attribute":"hp","amount":{"given":"bonus"}}]},
			{"do":"effect_define","effect":"hope","seconds":30,"starts":[{"on":"applied","effect":"gift"}]},
			{"do":"effect_define","effect":"haste","seconds":9,"while_active":[{"attribute":"speed","amount":1}]},
			{"do":"effect_use_def","use":"dash","version":1,"costs":[{"attribute":"stamina","amount":10}],"cooldown_ms":5000,"cancellable":true,"effects":[{"effect":"haste"}]}]})"));
		W.Send(TEXT(R"({"do":[
			{"do":"effect_apply","owner":"a","effect":"ward"},
			{"do":"effect_apply","owner":"a","origin":"b","effect":"bleed"},
			{"do":"effect_apply","owner":"a","origin":"b","effect":"bleed"},
			{"do":"effect_apply","owner":"a","origin":"b","effect":"curse"},
			{"do":"effect_apply","owner":"b","effect":"frost"},
			{"do":"effect_apply","owner":"a","effect":"hope"},
			{"do":"effect_apply","owner":"c","effect":"bleed"},
			{"do":"effect_define","effect":"bleed","seconds":60,"period":1,"stacking":{"max":4,"at_end":"one"},"on_tick":[{"attribute":"hp","amount":-6}]},
			{"do":"effect_use","owner":"a","use":"dash","version":1},
			{"do":"effect_grants","source":"aura1","revision":1,"recipients":[{"owner":"b","generation":2}],"grants":[{"grant":"might","effect":"might","level":2}]},
			{"do":"effect_label_add","owner":"a","label":"safe","source":"zone1"},
			{"do":"effect_schedule","owner":"a","handle":"effect_4","revision":1,"action":"suppress","due":3000,"reason":"rain"},
			{"do":"effect_prepare","preparation":"shot","ttl":9000,"effect":"haste","source":"b","source_generation":2,"origin":"b","owner":"a","generation":1},
			{"do":"effect_presence","owner":"c","generation":3,"present":false},
			{"do":"effect_presence","owner":"b","generation":2,"present":true,"session":true}]})"));
		const auto Extra = W.Send(TEXT(R"({"do":"effect_apply","owner":"b","effect":"haste"})"));
		W.Send(FString::Printf(TEXT(R"({"do":"effect_suspend","owner":"b","handle":"%s","revision":%lld,"recovery":"r1"})"),*Str(*Extra,TEXT("handle")),Int(*Extra,TEXT("revision"))));
		// Somebody whose body has not come yet, and a command that a full plan has left unfinished.
		W.Send(TEXT(R"({"do":"effect_arrive","owner":"guest","packet":{"version":1,"rests":{"wave":60000},"effects":[
			{"was":"effect_1","effect":"song","remaining":60000,"program":{"effect":"song","seconds":90,"while_active":[{"attribute":"speed","amount":2}]}},
			{"was":"effect_2","effect":"burn","remaining":60000,"period":1000,"next_in_ms":700,"ordinal":3,"program":{"effect":"burn","seconds":90,"period":1,"on_tick":[{"attribute":"hp","amount":-1}]}}]}})"));
		Ensure(Ensure(*W.State,TEXT("effects")),TEXT("chores")).SetObjectField(TEXT("99"),Parse(TEXT(R"({"do":"stop","owner":"a","generation":1,"at":0,"order":99,"issuer":"alice","reason":"alice/rain","handles":["effect_2","effect_3"],"groups":["a/1/bleed"],"count":0})")));
		// Something of every family has to be there, or this proves nothing about it.
		const auto& Effects = *Obj(*W.State,TEXT("effects"));
		bool bAll = true;
		for (const TCHAR* Name : {TEXT("catalog"),TEXT("programs"),TEXT("actions"),TEXT("live"),TEXT("groups"),TEXT("owners"),TEXT("watches"),TEXT("controls"),TEXT("queue"),TEXT("descendants"),
			TEXT("prepared"),TEXT("unresolved"),TEXT("cooldowns"),TEXT("labels"),TEXT("sets"),TEXT("sessions"),TEXT("away"),TEXT("clocks"),TEXT("arrivals"),TEXT("chores")})
			bAll &= W.Test.TestTrue(FString(TEXT("The world has ")) + Name,Obj(Effects,Name) && Obj(Effects,Name)->Values.Num() > 0);
		return bAll && !W.Test.HasAnyErrors();
	}
	/** Everything that somebody may do afterwards. */
	static void Live(FAutomationTestBase& Test, TSharedRef<FJsonObject> State, const FString& Name)
	{
		struct FStep { int64 Now; const TCHAR* Plan; };
		static const FStep Steps[] =
		{
			{1500,TEXT(R"({"do":"effect_apply","owner":"a","effect":"ward"})")},
			{1500,TEXT(R"({"do":"effect_apply","owner":"a","effect":"bleed"})")},
			{1500,TEXT(R"({"do":"effect_hit","owner":"a","attribute":"hp","amount":-20})")},
			{1500,TEXT(R"({"do":"effect_find","owner":"a"})")},
			{1500,TEXT(R"({"do":"effect_view","owner":"a"})")},
			{1500,TEXT(R"({"do":"effect_cues","owner":"a","generation":1,"after":0})")},
			{1500,TEXT(R"({"do":"effect_labels","owner":"a","label":"safe"})")},
			{1500,TEXT(R"({"do":"effect_stacks","owner":"a","effect":"ward"})")},
			{1500,TEXT(R"({"do":"effect_levels","owner":"a","effect":"ward"})")},
			{1500,TEXT(R"({"do":"effect_ready","owner":"a","use":"dash","version":1})")},
			{1500,TEXT(R"({"do":"effect_impact","preparation":"shot"})")},
			{1500,TEXT(R"({"do":"effect_recover","owner":"b","recovery":"r1","revision":1})")},
			{1500,TEXT(R"({"do":"effect_grants","source":"aura1","revision":2,"recipients":[{"owner":"a","generation":1},{"owner":"b","generation":2}],"grants":[{"grant":"might","effect":"might","level":3}]})")},
			{1500,TEXT(R"({"do":"effect_presence","owner":"c","generation":3,"present":true})")},
			{1500,TEXT(R"({"do":"effect_dispatch","child":"child_1","inputs":{"bonus":3}})")},
			{1500,TEXT(R"({"do":"attribute_change","owner":"b","attribute":"power","amount":2})")},
			{1500,TEXT(R"({"do":"effect_amend","owner":"a","handle":"effect_2","revision":1,"level":2})")},
			{1500,TEXT(R"({"do":"effect_stop","owner":"a","query":{},"reason":"cut"})")},
			{1600,TEXT(R"({"do":"effect_keep","owner":"a","query":{},"reason":"cut"})")},
			{1600,TEXT(R"({"do":"effect_export","owner":"guest"})")},
			{1600,TEXT(R"({"do":"attribute_add","owner":"guest","attributes":{"hp":{"kind":"pool","amount":100},"speed":{"amount":0}}})")},
			{1600,TEXT(R"({"do":"rule_calendar","clock":"days","revision":1,"to":3})")},
			{3500,TEXT(R"({"do":"effect_advance"})")},
			{3500,TEXT(R"({"do":"effect_migrate","effect":"bleed"})")},
			{3500,TEXT(R"({"do":"effect_rename","effect":"bleed","to":"bleeding"})")},
			{3500,TEXT(R"({"do":"effect_export","owner":"a","generation":1})")},
			{3500,TEXT(R"({"do":"effect_arrive","owner":"guest","packet":{"version":1,"effects":[]}})")},
			{3500,TEXT(R"({"do":"effect_label_remove","owner":"a","label":"safe","source":"zone1"})")},
			{9000,TEXT(R"({"do":"effect_advance"})")},
			{9000,TEXT(R"({"do":"effect_use","owner":"a","use":"dash","version":1})")},
			{9000,TEXT(R"({"do":"rule_open","session":"second"})")},
			{9000,TEXT(R"({"do":"effect_alarm","restore":true})")},
			{9000,TEXT(R"({"do":"rule_prune","before":9000})")},
			{9000,TEXT(R"({"do":"effect_remove","owner":"a","query":{"effects":["ward"]}})")},
			{9000,TEXT(R"({"do":"effect_death","owner":"a","generation":1})")},
			{9000,TEXT(R"({"do":"effect_retire","owner":"b","generation":2})")},
			{70000,TEXT(R"({"do":"effect_advance"})")},
			{70000,TEXT(R"({"do":"effect_find","owner":"a"})")},
			{70000,TEXT(R"({"do":"effect_apply","owner":"a","effect":"haste"})")}
		};
		int32 Sent = 0;
		for (const FStep& Step : Steps)
			for (int32 Round=0; ; ++Round)
			{
				FESGRequest R;
				R.Scope = TEXT("memory");
				R.Issuer = TEXT("alice");
				R.Request = FString::Printf(TEXT("d%d"),++Sent);
				R.Now = Step.Now;
				R.Input = Step.Plan;
				const auto Reply = Evaluate(R,*Parse(Step.Plan),State);
				if (!Reply.bAccepted && Reply.Reason.IsEmpty()) Test.AddError(Name + TEXT(": no reason for ") + Step.Plan);
				const auto Output = Parse(Reply.Output);
				if (Str(*Parse(Step.Plan),TEXT("do")) == TEXT("effect_alarm") && (!Reply.bAccepted || Output->HasField(TEXT("repair"))))
					Test.AddError(FString::Printf(TEXT("%s: the opening left something behind: %s %s"),*Name,*Reply.Reason,*Reply.Output));
				const bool bPaged = FString(Step.Plan).Contains(TEXT("effect_advance")) || FString(Step.Plan).Contains(TEXT("rule_open"));
				if (!bPaged || !Bool(*Output,TEXT("more"))) break;
				if (Round < 40) continue;
				Test.AddError(FString::Printf(TEXT("%s: no end of %s"),*Name,Step.Plan));
				break;
			}
	}
}

// Whatever a file holds, every command answers, no wake goes on for ever, and the opening leaves a sound world. Rows
// are taken away, emptied and filled with nonsense, one at a time. With -ESGDamageAll every field of every row gets
// its turn with every kind of nonsense.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectDamagedRows,"UnrealExtendedSQLGameplay.Effects.DamagedRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGEffectDamagedRows::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::Effects;
	FMemoryWorld W{*this};
	if (!Fill(W)) return false;
	const FString Saved = Json(*W.State);
	Live(*this,Parse(Saved),TEXT("intact"));
	// The engine reports each value that is read as another type. Here that is the point.
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogJson,ELogVerbosity::Fatal);
	const bool bAll = FParse::Param(FCommandLine::Get(),TEXT("ESGDamageAll"));
	TArray<FHarm> Harms;
	const auto& Effects = *Obj(*W.State,TEXT("effects"));
	for (const FString& Family : World::SortedKeys(Effects))
	{
		const bool bDerived = FString(TEXT(" owners groups watches programs descendants clocks away ")).Contains(TEXT(" ") + Family + TEXT(" "));
		for (int32 Kind=-2; Kind<5; ++Kind) if (bAll || bDerived || Kind == -2 || Kind == 1) Harms.Add({Family,FString(),FString(),Kind});
		const auto* Rows = Obj(Effects,Family);
		if (!Rows) continue;
		for (const FString& Key : World::SortedKeys(*Rows))
		{
			for (int32 Kind=-2; Kind<5; ++Kind) if (bAll || bDerived || Kind < 0) Harms.Add({Family,Key,FString(),Kind});
			if (const auto* Row = Obj(*Rows,Key); Row && (bAll || bDerived))
				for (const FString& Field : World::SortedKeys(*Row))
					for (int32 Kind=-2; Kind<5; ++Kind) if (bAll || Kind == -2 || Kind == Harms.Num() % 5) Harms.Add({Family,Key,Field,Kind});
		}
	}
	for (int32 Index=0; Index<Harms.Num(); Index += Tests::IsStrict() ? 7 : 1)
	{
		const FHarm& Harm = Harms[Index];
		auto State = Parse(Saved);
		Hurt(Ensure(*State,TEXT("effects")),Harm);
		if (bAll) UE_LOG(LogExtendedSQLGameplay,Log,TEXT("Damage %s"),*Harm.Name());
		Live(*this,State,Harm.Name());
	}
	AddInfo(FString::Printf(TEXT("%d kinds of damage"),Harms.Num()));
	return true;
}
#endif
