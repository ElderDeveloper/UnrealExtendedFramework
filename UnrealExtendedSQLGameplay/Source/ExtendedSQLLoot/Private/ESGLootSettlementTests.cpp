// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootTenContendersSQL, TEXT("UnrealExtendedSQLGameplay.Loot.TenContendersSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootTenContendersSQL::RunTest(const FString& Parameters)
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
	constexpr int32 N = 10;
	TArray<FESGRequest> Requests;
	TArray<FESGResult> Replies;
	Replies.SetNum(N);
	for (int32 I=0; I<N; ++I)
	{
		FESGRequest& Candidate = Requests.AddDefaulted_GetRef();
		Candidate.Scope = R.Scope;
		Candidate.Issuer = FString::Printf(TEXT("player_%d"),I);
		Candidate.Request = TEXT("drop");
		auto Roll = MakeShared<FJsonObject>();
		Roll->SetStringField(TEXT("do"),TEXT("loot_roll"));
		Roll->SetStringField(TEXT("roll"),Candidate.Issuer);
		Roll->SetNumberField(TEXT("seed"),I);
		auto Prize = MakeShared<FJsonObject>();
		Prize->SetStringField(TEXT("id"),TEXT("unique"));
		Prize->SetStringField(TEXT("scope"),TEXT("world"));
		Prize->SetNumberField(TEXT("most_times"),1);
		Prize->SetNumberField(TEXT("chance"),1);
		auto Grant = MakeShared<FJsonObject>();
		Grant->SetStringField(TEXT("do"),TEXT("rule_change"));
		Grant->SetStringField(TEXT("owner"),TEXT("world"));
		Grant->SetStringField(TEXT("key"),TEXT("prizes"));
		Grant->SetNumberField(TEXT("amount"),1);
		Prize->SetArrayField(TEXT("actions"),{MakeShared<FJsonValueObject>(Grant)});
		Roll->SetArrayField(TEXT("entries"),{MakeShared<FJsonValueObject>(Prize)});
		Candidate.Input = Json(*Roll);
		Submit(T.Db.ToSharedRef(), Candidate, [&Replies,I](FESGResult Reply){ Replies[I] = MoveTemp(Reply); });
	}
	T.Drain();
	int32 Winners = 0;
	for (int32 I=0; I<N; ++I)
	{
		auto& Reply = Replies[I];
		if (!Reply.bTerminal && Reply.Reason==TEXT("busy")) Reply = T.Run(Requests[I]);
		TestTrue(Requests[I].Issuer + TEXT(" ") + Reply.Reason, Reply.bAccepted && Reply.bTerminal);
		Winners += !Arr(*Parse(Reply.Output),TEXT("options")).IsEmpty();
	}
	TestEqual(TEXT("Only one completed award"),Winners,1);
	if (!T.Reopen()) return false;
	Step(TEXT("step_1"), TEXT("{\"do\":\"loot_times\",\"group\":\"unique\",\"scope\":\"world\"}"));
	TestTrue(TEXT("One durable issue, no holds"),Int(*Out,TEXT("issued"))==1 && Int(*Out,TEXT("reserved"))==0);
	Step(TEXT("step_2"), TEXT("{\"do\":\"rule_read\",\"owner\":\"world\",\"key\":\"prizes\"}"));
	TestTrue(TEXT("One durable payment"),Int(*Out,TEXT("value"))==1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootAtomicBoundarySQL, TEXT("UnrealExtendedSQLGameplay.Loot.AtomicBoundarySQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootAtomicBoundarySQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"rule_fact\",\"key\":\"coins\",\"value\":2}"));
	auto Roll = MakeShared<FJsonObject>();
	Roll->SetStringField(TEXT("do"),TEXT("loot_roll"));
	Roll->SetNumberField(TEXT("seed"),42);
	auto Entry = MakeShared<FJsonObject>();
	Entry->SetStringField(TEXT("id"),TEXT("reward"));
	Entry->SetNumberField(TEXT("chance"),1);
	auto Debit = MakeShared<FJsonObject>();
	Debit->SetStringField(TEXT("do"),TEXT("rule_change"));
	Debit->SetStringField(TEXT("key"),TEXT("coins"));
	Debit->SetNumberField(TEXT("amount"),-1);
	auto Inspect = MakeShared<FJsonObject>();
	Inspect->SetStringField(TEXT("do"),TEXT("rule_read"));
	Inspect->SetStringField(TEXT("key"),TEXT("coins"));
	TArray<TSharedPtr<FJsonValue>> Bundle;
	Bundle.Add(MakeShared<FJsonValueObject>(Debit));
	for (int32 I=1; I<128; ++I) Bundle.Add(MakeShared<FJsonValueObject>(Inspect));
	Entry->SetArrayField(TEXT("actions"),Bundle);
	auto Extra = MakeShared<FJsonObject>();
	Extra->SetStringField(TEXT("id"),TEXT("extra"));
	Extra->SetNumberField(TEXT("chance"),1);
	Extra->SetArrayField(TEXT("actions"),{MakeShared<FJsonValueObject>(Inspect)});
	Roll->SetStringField(TEXT("roll"),TEXT("overflow"));
	Roll->SetArrayField(TEXT("entries"),{MakeShared<FJsonValueObject>(Entry), MakeShared<FJsonValueObject>(Extra)});
	Step(TEXT("too_many"), *Json(*Roll),0,TEXT("loot_budget"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"rule_read\",\"key\":\"coins\"}"));
	TestTrue(TEXT("No debit for 129 actions"),Int(*Out,TEXT("value"))==2);
	Roll->SetStringField(TEXT("roll"),TEXT("legal"));
	Roll->SetArrayField(TEXT("entries"),{MakeShared<FJsonValueObject>(Entry)});
	Step(TEXT("maximum"), *Json(*Roll));
	if (!T.Reopen()) return false;
	Step(TEXT("step_3"), TEXT("{\"do\":\"rule_read\",\"key\":\"coins\"}"));
	TestTrue(TEXT("128 actions settle once"),Int(*Out,TEXT("value"))==1);
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_define\",\"table\":\"expensive\",\"entries\":[{\"id\":\"common\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}],\"value\":10}]}"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"parent\",\"entries\":[{\"id\":\"nested\",\"table\":\"expensive\",\"chance\":1}],\"seed\":42,\"most_value\":1}"));
	TestTrue(TEXT("Parent cap applies to descendant"),Arr(*Out,TEXT("options")).IsEmpty());
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"none\",\"entries\":[{\"id\":\"common\",\"chance\":1,\"actions\":[]}],\"seed\":42}"));
	TestTrue(TEXT("Explicit empty result"),Arr(*Out,TEXT("options")).IsEmpty());
	Step(TEXT("step_7"), TEXT("{\"do\":\"loot_times\",\"group\":\"common\"}"));
	TestTrue(TEXT("Empty or unaffordable results do not issue"),Int(*Out,TEXT("issued"))==0 && Int(*Out,TEXT("misses"))==0);
	Step(TEXT("step_8"), TEXT("{\"do\":\"loot_define\",\"table\":\"cycle\",\"entries\":[{\"id\":\"common\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}]}],\"fallback\":\"cycle\"}"), 0, TEXT("invalid_child"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootPrivateAndGuaranteeSQL, TEXT("UnrealExtendedSQLGameplay.Loot.PrivateAndGuaranteeSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGLootPrivateAndGuaranteeSQL::RunTest(const FString& Parameters)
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
	Step(TEXT("step_1"), TEXT("{\"do\":\"loot_source\",\"source\":\"vault\",\"players\":[\"alice\",\"bob\"]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"alice_prize\",\"entries\":[{\"id\":\"common\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}]}],\"seed\":42,\"generation\":1,\"source\":\"vault\",\"defer\":true}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"loot_view\",\"roll\":\"alice_prize\",\"generation\":1}"), 0, TEXT("denied"), TEXT("bob"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"bob_prize\",\"entries\":[{\"id\":\"common\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}]}],\"seed\":42,\"generation\":1,\"source\":\"vault\",\"defer\":true}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Independent private occurrence"),Str(*Out,TEXT("roll"))==TEXT("bob_prize"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"loot_define\",\"table\":\"north\",\"entries\":[{\"id\":\"common\",\"chance\":1e-8,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}],\"group\":\"rare\",\"pity_scope\":\"party\",\"help_after\":3}]}"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"loot_define\",\"table\":\"south\",\"entries\":[{\"id\":\"common\",\"chance\":1e-8,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}],\"group\":\"rare\",\"pity_scope\":\"party\",\"help_after\":3}]}"));
	Step(TEXT("step_7"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"loss_0\",\"seed\":42,\"table\":\"north\"}"), 0, TEXT(""), TEXT("alice"));
	Step(TEXT("step_8"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"loss_1\",\"seed\":42,\"table\":\"south\"}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"loss_2\",\"seed\":42,\"table\":\"north\"}"), 0, TEXT(""), TEXT("alice"));
	Step(TEXT("step_10"), TEXT("{\"do\":\"loot_times\",\"group\":\"rare\",\"scope\":\"party\"}"));
	TestTrue(TEXT("Cross-table pity"),Int(*Out,TEXT("misses"))==3);
	Step(TEXT("step_11"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"offer\",\"entries\":[{\"id\":\"common\",\"chance\":1e-8,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}],\"group\":\"rare\",\"pity_scope\":\"party\",\"help_after\":3},{\"id\":\"other\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}]}],\"seed\":42,\"choose\":1}"));
	Step(TEXT("step_12"), TEXT("{\"do\":\"loot_times\",\"group\":\"rare\",\"scope\":\"party\"}"));
	TestTrue(TEXT("Due reward held"),Int(*Out,TEXT("pending"))==1 && Int(*Out,TEXT("misses"))==3);
	Step(TEXT("step_13"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"queued\",\"entries\":[{\"id\":\"common\",\"chance\":1e-8,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}],\"group\":\"rare\",\"pity_scope\":\"party\",\"help_after\":3},{\"id\":\"other\",\"chance\":1,\"actions\":[{\"do\":\"rule_change\",\"key\":\"points\",\"amount\":1}]}],\"seed\":42,\"choose\":1}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Held guarantee cannot appear twice"),Arr(*Out,TEXT("options")).Num()==1);
	if (!T.Reopen()) return false;
	Step(TEXT("step_14"), TEXT("{\"do\":\"loot_choose\",\"roll\":\"offer\",\"revision\":1,\"picked\":[\"option_2\"]}"));
	Step(TEXT("step_15"), TEXT("{\"do\":\"loot_times\",\"group\":\"rare\",\"scope\":\"party\"}"));
	TestTrue(TEXT("Declined option releases entitlement"),Int(*Out,TEXT("pending"))==0 && Int(*Out,TEXT("misses"))==3);
	Step(TEXT("step_16"), TEXT("{\"do\":\"loot_roll\",\"roll\":\"winner\",\"table\":\"south\",\"seed\":42}"), 0, TEXT(""), TEXT("bob"));
	Step(TEXT("step_17"), TEXT("{\"do\":\"loot_times\",\"group\":\"rare\",\"scope\":\"party\"}"));
	TestTrue(TEXT("Cross-table automatic win clears misses"),Int(*Out,TEXT("misses"))==0);
	Step(TEXT("step_18"), TEXT("{\"do\":\"loot_times\",\"group\":\"rare\",\"scope\":\"bob\"}"));
	TestTrue(TEXT("Private winner receives issued award"),Int(*Out,TEXT("issued"))==1);
	return true;
}
#endif
