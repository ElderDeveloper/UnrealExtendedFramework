// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGMixedCapacity, "UnrealExtendedSQLGameplay.Rules.MixedCapacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGMixedCapacity::RunTest(const FString&)
{
	using namespace ESG;
	if (OwnerOf(TEXT("item_give")).IsEmpty() || OwnerOf(TEXT("effect_apply")).IsEmpty())
	{
		AddInfo(TEXT("Requires Items and Effects with Attributes."));
		return true;
	}
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	if (!F.Send(TEXT("install"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"strength":{"amount":1}}},
		{"do":"effect_define","effect":"power","lifetime":"endless","stacking":{"by":"source"},"while_active":[{"attribute":"strength","amount":2}]},
		{"do":"item_define","item":"ring","gives":[{"as":"power","in":["gear"],"effect":"power"}]},
		{"do":"item_container_add","owner":"alice","container":"gear","role":"gear","slots":1},
		{"do":"rule_change","key":"credit","amount":1}
	]})")).bAccepted) return false;

	auto Attempt=[&](int32 Targets,bool Preview)
	{
		FESGRequest R;
		R.Scope=TEXT("test_world"); R.Issuer=TEXT("alice");
		R.Request=TEXT("apply_")+LexToString(Targets);
		R.bPreview=Preview; R.bTrace=true;
		R.Input=TEXT(R"({"when":{"ask":"rule_read","key":"credit","is":1},"do":[
			{"do":"rule_change","key":"credit","amount":-1},
			{"do":"item_give","item":"ring","stack":"silver","to":"gear"},
			{"do":"rule_enqueue","delivery":"invoice","payload":{"order":1}})");
		for (int32 I=0; I<Targets; ++I)
			R.Input+=FString::Printf(TEXT(R"(,{"do":"rule_change","owner":"recipient_%d","key":"tokens","amount":1})"),I);
		R.Input+=TEXT("]}");
		return F.Run(R);
	};
	int32 Lo=0, Hi=256;
	while (Hi-Lo>1)
	{
		const int32 Mid=(Hi+Lo)/2;
		if (Attempt(Mid,true).bAccepted) Lo=Mid;
		else Hi=Mid;
	}
	if (!TestTrue(TEXT("supported mixed plan"), Lo>0)) return false;
	const auto Preview=Attempt(Lo,true);
	const auto Failed=Attempt(Hi,false);
	TestTrue(TEXT("exact boundary refusal ") + Failed.Reason, !Failed.bAccepted && Failed.Events.IsEmpty() &&
		(Failed.Reason==TEXT("action_budget") || Failed.Reason==TEXT("invalid_event") || Failed.Reason==TEXT("plan_too_large")));
	if (!F.Reopen()) return false;
	auto Read=[&](const TCHAR* Key,const TCHAR* Plan,const TCHAR* Field){ return Int(*Parse(F.Send(Key,Plan).Output),Field,-1); };
	TestEqual(TEXT("balance unchanged"),Read(TEXT("check"),TEXT(R"({"do":"rule_read","key":"credit"})"),TEXT("value")),int64(1));
	TestEqual(TEXT("grant rolled back"),Read(TEXT("before"),TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"strength"})"),TEXT("amount")),int64(1));
	F.Send(TEXT("missing"),TEXT(R"({"do":"rule_delivery","delivery":"invoice"})"),0,TEXT("missing_delivery"));

	const auto Paid=Attempt(Lo,false);
	const auto& Cost=Paid.Cost;
	TestTrue(TEXT("preview matches accepted result ")+Paid.Reason,Preview.bAccepted && Paid.bAccepted && Preview.Output==Paid.Output &&
		!Paid.bReplay && Paid.bTerminal && Paid.Events.Num()>=Lo);
	TestTrue(TEXT("production budget"), Cost.Reads==1 && Cost.Statements>0 && Cost.Statements<=F.Profile.Limits.MaxStatements &&
		Cost.WriteSteps>0 && Cost.WriteSteps<=F.Profile.Limits.MaxCommandSteps && Cost.BoundBytes>0 && Cost.ElapsedMs>0);
	AddInfo(FString::Printf(TEXT("Mixed targets=%d refused=%d reason=%s step=%d statements=%d read_steps=%lld write_steps=%lld bound_bytes=%lld elapsed_ms=%.3f events=%d replica_bytes=0"),
		Lo,Hi,*Failed.Reason,Failed.Step,Cost.Statements,Cost.ReadSteps,Cost.WriteSteps,Cost.BoundBytes,Cost.ElapsedMs,Paid.Events.Num()));
	if (!F.Reopen()) return false;
	const auto Replay=Attempt(Lo,false);
	TestTrue(TEXT("one debit, no replay write"),Replay.bReplay && Replay.Cost.Statements==0 && Replay.Events.IsEmpty());
	TestEqual(TEXT("credit spent"),Read(TEXT("zero"),TEXT(R"({"do":"rule_read","key":"credit"})"),TEXT("value")),int64(0));
	TestEqual(TEXT("ring is active"),Read(TEXT("after"),TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"strength"})"),TEXT("amount")),int64(3));
	TestEqual(TEXT("one pending invoice"),Str(*Parse(F.Send(TEXT("invoice"),TEXT(R"({"do":"rule_delivery","delivery":"invoice"})")).Output),TEXT("status")),FString(TEXT("pending")));
	return true;
}
#endif
