// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"
#include "ESGDynamicCheckpoint.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicCheckpointSQL, TEXT("UnrealExtendedSQLGameplay.DynamicActions.CheckpointSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDynamicCheckpointSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":\"dynamic_checkpoint_bind\",\"resource\":\"ammo\",\"source\":\"pistol\",\"revision\":7,\"window_ms\":100,\"units\":13}"));
	auto Cost = FESGDynamicCheckpoint::Restore(Result);
	if (!Cost || !Cost->Spend(1,1)) return false;
	FESGResult Flush;
	auto Accept=[&](FESGResult Reply){ Flush=MoveTemp(Reply); };
	FESGRequest Check;
	Check.Now=1;
	Check.Request=TEXT("first");
	if (!Cost->Flush(T.Db.ToSharedRef(),Check,TEXT(""),Accept)) return false;
	TestTrue(TEXT("New write during flush"),Cost->Spend(1,2));
	T.Drain();
	TestTrue(TEXT("Only captured revision clean"),Flush.bAccepted && Cost->GetSavedRevision()==8 && Cost->GetRevision()==9 && Cost->IsDirty());
	Check.Now=3;
	Check.Request=TEXT("fail");
	Check.ExpectedRevision=0;
	if (!Cost->Flush(T.Db.ToSharedRef(),Check,TEXT("rifle"),Accept)) return false;
	TestFalse(TEXT("Freeze for handoff"),Cost->Spend(1,3));
	T.Drain();
	TestTrue(TEXT("Dirty after refused handoff"),Flush.Reason==TEXT("stale_revision") && Cost->GetSource()==TEXT("pistol") && Cost->IsDirty());
	Check.Request=TEXT("retry");
	Check.ExpectedRevision=-1;
	if (!Cost->Flush(T.Db.ToSharedRef(),Check,TEXT("rifle"),Accept)) return false;
	T.Drain();
	TestTrue(TEXT("Source switched"),Flush.bAccepted && Cost->GetSource()==TEXT("rifle") && !Cost->IsDirty());
	if (!T.Reopen()) return false;
	Step(TEXT("step_2"), TEXT("{\"do\":\"dynamic_checkpoint_read\",\"resource\":\"ammo\"}"), 4);
	TestTrue(TEXT("Saved across reopen"),Int(*Out,TEXT("units"))==11 && Int(*Out,TEXT("revision"))==9 && Int(*Out,TEXT("generation"))==2 && Str(*Out,TEXT("source"))==TEXT("rifle"));
	TestTrue(TEXT("Dirty window"),Cost->Spend(1,4) && Cost->Due(104) && !Cost->Spend(1,104));
	Step(TEXT("step_3"), TEXT("{\"do\":\"dynamic_checkpoint_write\",\"resource\":\"ammo\",\"source\":\"pistol\",\"generation\":1,\"base\":9,\"revision\":10,\"units\":1}"), 4, TEXT("stale_source"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicScopeSQL, TEXT("UnrealExtendedSQLGameplay.DynamicActions.ScopeSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDynamicScopeSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"fresh\",\"action\":\"craft\",\"immediate\":true,\"ordinal\":1,\"definition\":{\"scope\":\"activation\",\"root\":{\"type\":\"cycle\",\"id\":\"pick\",\"children\":[{\"type\":\"action\",\"id\":\"left\",\"params\":{\"do\":\"rule_change\",\"key\":\"left\",\"amount\":1}},{\"type\":\"action\",\"id\":\"right\",\"params\":{\"do\":\"rule_change\",\"key\":\"right\",\"amount\":1}}]}}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"fresh_two\",\"action\":\"craft\",\"immediate\":true,\"ordinal\":1,\"definition\":{\"scope\":\"activation\",\"root\":{\"type\":\"cycle\",\"id\":\"pick\",\"children\":[{\"type\":\"action\",\"id\":\"left\",\"params\":{\"do\":\"rule_change\",\"key\":\"left\",\"amount\":1}},{\"type\":\"action\",\"id\":\"right\",\"params\":{\"do\":\"rule_change\",\"key\":\"right\",\"amount\":1}}]}}}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"rule_read\",\"key\":\"left\"}"));
	TestEqual(TEXT("Balance"),Int(*Out,TEXT("value")),int64(2));
	Step(TEXT("step_4"), TEXT("{\"do\":\"dynamic_scope_bind\",\"scope\":\"object\",\"holder\":\"lathe\",\"scope_generation\":0,\"transfer\":\"carry\",\"owner\":\"alice\"}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"a\",\"action\":\"craft\",\"immediate\":true,\"ordinal\":1,\"definition\":{\"scope\":\"object\",\"root\":{\"type\":\"cycle\",\"id\":\"pick\",\"children\":[{\"type\":\"action\",\"id\":\"left\",\"params\":{\"do\":\"rule_change\",\"key\":\"left\",\"amount\":1}},{\"type\":\"action\",\"id\":\"right\",\"params\":{\"do\":\"rule_change\",\"key\":\"right\",\"amount\":1}}]}},\"holder\":\"lathe\",\"scope_generation\":1}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"paused\",\"action\":\"craft\",\"immediate\":false,\"ordinal\":1,\"definition\":{\"scope\":\"object\",\"root\":{\"type\":\"cycle\",\"id\":\"pick\",\"children\":[{\"type\":\"action\",\"id\":\"left\",\"params\":{\"do\":\"rule_change\",\"key\":\"left\",\"amount\":1}},{\"type\":\"action\",\"id\":\"right\",\"params\":{\"do\":\"rule_change\",\"key\":\"right\",\"amount\":1}}]}},\"holder\":\"lathe\",\"scope_generation\":1}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"dynamic_transfer_scope\",\"scope\":\"object\",\"holder\":\"lathe\",\"scope_generation\":1,\"owner\":\"bob\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_8"), TEXT("{\"do\":\"dynamic_settle_pulse\",\"activation\":\"paused\",\"revision\":1,\"ordinal\":1}"), 0, TEXT("scope_changed"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"refuse\",\"action\":\"craft\",\"immediate\":true,\"ordinal\":1,\"definition\":{\"scope\":\"object\",\"root\":{\"type\":\"cycle\",\"id\":\"pick\",\"children\":[{\"type\":\"action\",\"id\":\"left\",\"params\":{\"do\":\"rule_change\",\"key\":\"left\",\"amount\":1}},{\"type\":\"action\",\"id\":\"right\",\"params\":{\"do\":\"rule_change\",\"key\":\"right\",\"amount\":1}}]}},\"holder\":\"lathe\",\"scope_generation\":2}"), 0, TEXT("not_owner"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"b\",\"action\":\"craft\",\"immediate\":true,\"ordinal\":1,\"definition\":{\"scope\":\"object\",\"root\":{\"type\":\"cycle\",\"id\":\"pick\",\"children\":[{\"type\":\"action\",\"id\":\"left\",\"params\":{\"do\":\"rule_change\",\"key\":\"left\",\"amount\":1}},{\"type\":\"action\",\"id\":\"right\",\"params\":{\"do\":\"rule_change\",\"key\":\"right\",\"amount\":1}}]}},\"holder\":\"lathe\",\"scope_generation\":2}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_11"), TEXT("{\"do\":\"rule_read\",\"key\":\"right\"}"), 0, TEXT(""), TEXT("bob"));
	TestEqual(TEXT("Balance"),Int(*Out,TEXT("value")),int64(1));
	Step(TEXT("step_12"), TEXT("{\"do\":\"dynamic_scope_info\",\"scope\":\"object\",\"action\":\"craft\",\"holder\":\"lathe\",\"scope_generation\":2}"), 0, TEXT(""), TEXT("bob"));
	TestEqual(TEXT("Writes carried"),Int(*Out,TEXT("memory_revision")),int64(2));
	Step(TEXT("step_13"), TEXT("{\"do\":\"dynamic_reset\",\"scope\":\"object\",\"action\":\"craft\",\"generation\":0,\"memory_revision\":1,\"holder\":\"lathe\",\"scope_generation\":2}"), 0, TEXT("memory_changed"), TEXT("bob"));
	Step(TEXT("step_14"), TEXT("{\"do\":\"dynamic_reset\",\"scope\":\"object\",\"action\":\"craft\",\"generation\":0,\"memory_revision\":2,\"holder\":\"lathe\",\"scope_generation\":2}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"c\",\"action\":\"craft\",\"immediate\":true,\"ordinal\":1,\"definition\":{\"scope\":\"object\",\"root\":{\"type\":\"cycle\",\"id\":\"pick\",\"children\":[{\"type\":\"action\",\"id\":\"left\",\"params\":{\"do\":\"rule_change\",\"key\":\"left\",\"amount\":1}},{\"type\":\"action\",\"id\":\"right\",\"params\":{\"do\":\"rule_change\",\"key\":\"right\",\"amount\":1}}]}},\"holder\":\"lathe\",\"scope_generation\":2}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_16"), TEXT("{\"do\":\"rule_read\",\"key\":\"left\"}"), 0, TEXT(""), TEXT("bob"));
	TestEqual(TEXT("Balance"),Int(*Out,TEXT("value")),int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicDeferredSQL, TEXT("UnrealExtendedSQLGameplay.DynamicActions.DeferredSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDynamicDeferredSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":\"dynamic_set_source\",\"source\":\"tool\",\"revision\":0,\"grants\":{\"proc\":1}}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"swing\",\"action\":\"craft\",\"immediate\":true,\"ordinal\":1,\"definition\":{\"root\":{\"type\":\"action\",\"id\":\"core\",\"params\":{\"do\":\"rule_change\",\"key\":\"ore\",\"amount\":1},\"event\":\"swing\",\"tags\":[\"blade\"]},\"modifiers\":{\"proc\":{\"ops\":[{\"op\":\"rule\",\"key\":\"spark\",\"event\":\"swing\",\"generation\":1,\"frequency\":1,\"defer\":true,\"slot\":\"core\",\"path_tags\":[\"blade\"],\"node\":{\"type\":\"action\",\"id\":\"core\",\"params\":{\"do\":\"rule_change\",\"key\":\"gems\",\"amount\":1},\"event\":\"swing\",\"tags\":[\"blade\"]}}]}}}}"));
	auto Dispatch=[&](int64 Number)
	{
		auto Body=MakeShared<FJsonObject>();
		Body->SetStringField(TEXT("do"),TEXT("dynamic_dispatch"));
		Body->SetStringField(TEXT("activation"),TEXT("swing"));
		Body->SetNumberField(TEXT("event"),Number);
		for (const auto& V : Result.Events)
			if (Str(*V->AsObject(),TEXT("event"))==TEXT("dynamic_trigger_queued")) Body->SetNumberField(TEXT("seq"),Int(*V->AsObject(),TEXT("seq")));
		return Json(*Body);
	};
	const auto First=Dispatch(1);
	Step(TEXT("step_3"), TEXT("{\"do\":\"dynamic_set_source\",\"source\":\"tool\",\"revision\":1,\"grants\":{}}"));
	if (!T.Reopen()) return false;
	Step(TEXT("dispatch"),*First);
	const auto Second=Dispatch(2);
	Step(TEXT("again"),*First,0,TEXT("stale_reaction"));
	if (!T.Reopen()) return false;
	Step(TEXT("next"),*Second);
	TestEqual(TEXT("Bounded chain"),Int(*Out,TEXT("pending")),int64(0));
	Step(TEXT("step_4"), TEXT("{\"do\":\"rule_read\",\"key\":\"gems\"}"));
	TestEqual(TEXT("Balance"),Int(*Out,TEXT("value")),int64(2));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicContinuationSQL, TEXT("UnrealExtendedSQLGameplay.DynamicActions.ContinuationSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDynamicContinuationSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":\"rule_change\",\"key\":\"energy\",\"amount\":1}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"wait\",\"action\":\"craft\",\"immediate\":false,\"ordinal\":1,\"definition\":{\"root\":{\"type\":\"action\",\"id\":\"answer\",\"params\":{\"do\":\"rule_fact\",\"key\":\"answer\",\"value\":\"$answer:points\"}},\"reserve\":[{\"do\":\"rule_change\",\"key\":\"energy\",\"amount\":-1}],\"on_finish\":[{\"do\":\"rule_change\",\"key\":\"paid\",\"amount\":1}],\"on_cancel\":[{\"do\":\"rule_change\",\"key\":\"energy\",\"amount\":1}],\"wait_for\":[\"a\",\"b\"],\"callbacks\":{\"a\":{\"provider\":\"station\",\"generation\":1,\"result\":\"points\"},\"b\":{\"provider\":\"station\",\"generation\":1}}}}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"dynamic_resume\",\"activation\":\"wait\",\"slot\":\"a\",\"revision\":1,\"provider\":\"station\",\"generation\":1,\"answer\":3}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_4"), TEXT("{\"do\":\"dynamic_migrate_wait\",\"activation\":\"wait\",\"revision\":2,\"from\":\"b\",\"to\":\"ready\"}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_5"), TEXT("{\"do\":\"dynamic_resume\",\"activation\":\"wait\",\"revision\":3,\"slot\":\"ready\",\"provider\":\"station\",\"generation\":1,\"settle\":true,\"ordinal\":1}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"dynamic_cancel\",\"activation\":\"wait\",\"revision\":3}"), 0, TEXT("activation_changed"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"rule_read\",\"key\":\"answer\"}"));
	TestEqual(TEXT("Balance"),Int(*Out,TEXT("value")),int64(3));
	Step(TEXT("step_8"), TEXT("{\"do\":\"rule_read\",\"key\":\"paid\"}"));
	TestEqual(TEXT("Balance"),Int(*Out,TEXT("value")),int64(1));
	Step(TEXT("step_9"), TEXT("{\"do\":\"rule_read\",\"key\":\"energy\"}"));
	TestEqual(TEXT("Balance"),Int(*Out,TEXT("value")),int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDynamicStationRaceSQL, TEXT("UnrealExtendedSQLGameplay.DynamicActions.StationRaceSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGDynamicStationRaceSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	for (int32 First=0; First<2; ++First)
	{
		Tests::FSQLFixture T(*this);
		if (!T.Open()) return false;
		T.Send(TEXT("open"), TEXT("{\"do\":[{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\"},{\"do\":\"item_container_add\",\"container\":\"tray\",\"owner\":\"alice\"},{\"do\":\"item_define\",\"item\":\"coin\"},{\"do\":\"item_give\",\"item\":\"coin\",\"stack\":\"coin\",\"to\":\"bag\"},{\"do\":\"rule_fact\",\"key\":\"credits\",\"value\":1}]}"));
		T.Send(TEXT("inspect"), TEXT("{\"do\":\"dynamic_start\",\"activation\":\"inspect_lot\",\"action\":\"inspect\",\"definition\":{\"wait_for\":[\"scale\",\"lamp\"],\"callbacks\":{\"scale\":{\"provider\":\"station\",\"generation\":5,\"result\":\"weight\"},\"lamp\":{\"provider\":\"station\",\"generation\":5}},\"reserve\":[{\"do\":\"item_hold\",\"hold\":\"$activation\",\"purpose\":\"assay\",\"stacks\":[\"coin\"]}],\"costs\":[{\"do\":\"rule_change\",\"key\":\"credits\",\"amount\":-1}],\"root\":{\"type\":\"action\",\"id\":\"stamp\",\"params\":{\"do\":\"rule_fact\",\"key\":\"certified\",\"value\":\"$answer:weight\"}},\"on_finish\":[{\"do\":\"item_hold_settle\",\"hold\":\"$activation\",\"purpose\":\"assay\",\"generation\":1,\"to\":\"tray\"}],\"on_cancel\":[{\"do\":\"item_release\",\"hold\":\"$activation\",\"generation\":1}]}}"));
		T.Send(TEXT("weigh"), TEXT("{\"do\":\"dynamic_resume\",\"activation\":\"inspect_lot\",\"provider\":\"station\",\"generation\":5,\"slot\":\"scale\",\"answer\":15,\"revision\":1}"));
		if (!T.Reopen()) return false;
		TestTrue(TEXT("Lost scale acknowledgement"),T.Send(TEXT("weigh"), TEXT("{\"do\":\"dynamic_resume\",\"activation\":\"inspect_lot\",\"provider\":\"station\",\"generation\":5,\"slot\":\"scale\",\"answer\":15,\"revision\":1}")).bReplay);
		T.Send(TEXT("rename"), TEXT("{\"do\":\"dynamic_migrate_wait\",\"activation\":\"inspect_lot\",\"from\":\"lamp\",\"to\":\"light\",\"revision\":2}"));
		if (!T.Reopen()) return false;
		const auto Held = Parse(T.Send(TEXT("held"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}")).Output);
		TestEqual(TEXT("One reserved coin"),Int(*Held,TEXT("reserved")),int64(1));

		FESGRequest Try[2];
		Try[0].Request=TEXT("finish");
		Try[0].Input=TEXT("{\"do\":\"dynamic_resume\",\"activation\":\"inspect_lot\",\"provider\":\"station\",\"generation\":5,\"settle\":true,\"ordinal\":1,\"revision\":3,\"slot\":\"light\"}");
		Try[1].Request=TEXT("cancel");
		Try[1].Input=TEXT("{\"do\":\"dynamic_cancel\",\"activation\":\"inspect_lot\",\"revision\":3}");
		FESGResult Reply[2];
		for (int32 I=0; I<2; ++I)
		{
			const int32 J=First^I;
			Try[J].Issuer=TEXT("alice");
			Try[J].Scope=TEXT("test_world");
			Submit(T.Db.ToSharedRef(),Try[J],[&Reply,J](FESGResult R){ Reply[J]=MoveTemp(R); });
		}
		T.Drain();
		if (!TestTrue(TEXT("Single winner"),Reply[0].bTerminal && Reply[1].bTerminal && Reply[0].bAccepted!=Reply[1].bAccepted)) return false;
		if (!T.Reopen()) return false;
		for (int32 I=0; I<2; ++I)
		{
			const auto Again=T.Run(Try[I]);
			TestTrue(TEXT("Stable race result"),Again.bReplay && Again.bAccepted==Reply[I].bAccepted && Again.Reason==Reply[I].Reason && Again.Events.IsEmpty());
		}
		const auto Bag=Parse(T.Send(TEXT("bag"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\"}")).Output);
		const auto Tray=Parse(T.Send(TEXT("tray"), TEXT("{\"do\":\"item_count\",\"from\":\"tray\"}")).Output);
		const auto Credits=Parse(T.Send(TEXT("credits"), TEXT("{\"do\":\"rule_read\",\"key\":\"credits\"}")).Output);
		const int64 Paid=Reply[0].bAccepted ? 1 : 0;
		TestTrue(TEXT("No leaked claims"),Int(*Bag,TEXT("reserved"))==0 && Int(*Tray,TEXT("reserved"))==0);
		TestTrue(TEXT("One coin delivered or released"),Int(*Tray,TEXT("available"))==Paid && Int(*Bag,TEXT("available"))==1-Paid);
		TestEqual(TEXT("Charge exactly on delivery"),Int(*Credits,TEXT("value")),1-Paid);
		if (Paid) TestEqual(TEXT("Migrated local"),Int(*Parse(T.Send(TEXT("stamp"), TEXT("{\"do\":\"rule_read\",\"key\":\"certified\"}")).Output),TEXT("value")),int64(15));
	}
	return true;
}
#endif
