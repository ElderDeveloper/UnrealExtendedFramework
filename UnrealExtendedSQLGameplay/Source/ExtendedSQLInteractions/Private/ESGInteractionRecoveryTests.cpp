// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGInteractionsPrunedAttemptSQL, TEXT("UnrealExtendedSQLGameplay.Interactions.PrunedAttemptSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGInteractionsPrunedAttemptSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId = T.Profile.Id;
	Plan.Releases = Releases();
	FESQLUpgradeReport Report;
	const auto Prepared = FESQLWorld::Prepare(Plan,{},T.Profile.Path,Report);
	if (!TestTrue(TEXT("Create managed world ") + Prepared.Message, Prepared.IsSuccess())) return false;
	T.Profile.InitialSchema.Reset();
	T.Profile.bManagedWorld = true;
	T.Profile.OpenMode = EESQLOpenMode::OpenExisting;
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
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"rule_fact\",\"key\":\"keys\",\"value\":2},{\"do\":\"interaction_register\",\"object\":\"door\",\"state\":\"locked\",\"verbs\":{\"pick\":{\"state\":\"locked\",\"chance\":0,\"seed\":47,\"hold\":4,\"ttl\":100,\"grace\":40,\"reserve\":[{\"do\":\"rule_change\",\"key\":\"keys\",\"amount\":-1}],\"failure\":[{\"do\":\"rule_change\",\"key\":\"wear\",\"amount\":1}],\"refund\":[{\"do\":\"rule_change\",\"key\":\"keys\",\"amount\":1}]}}}]}"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"interaction_input\",\"object\":\"door\",\"activation\":\"first\",\"edge\":\"press\",\"hold\":\"pick\",\"verified\":true,\"generation\":1,\"binding\":1,\"revision\":1}"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"interaction_disconnect\",\"attempt\":\"first\",\"fence\":1}"), 1);
	TestTrue(TEXT("Input cannot resume after disconnect"),Str(*Out,TEXT("status"))==TEXT("cancelled"));
	Step(TEXT("step_4"), TEXT("{\"do\":\"interaction_input\",\"activation\":\"first\",\"edge\":\"release\",\"verified\":true}"), 5, TEXT("closed_input"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"rule_read\",\"key\":\"keys\"}"), 5);
	TestEqual(TEXT("Interrupted hold refunded"),Int(*Out,TEXT("value")),int64(2));
	Step(TEXT("step_6"), TEXT("{\"do\":\"interaction_begin\",\"attempt\":\"try_again\",\"object\":\"door\",\"verb\":\"pick\",\"verified\":true,\"generation\":1,\"binding\":1,\"revision\":1}"), 6);
	const auto Guid = FGuid::NewGuid();
	R.Request = TEXT("guest_") + LexToString(T.Db->GetWorldEpoch()) + TEXT("_") + Guid.ToString(EGuidFormats::Digits);
	R.Now = 10;
	auto Finish = MakeShared<FJsonObject>();
	Finish->SetStringField(TEXT("do"),TEXT("interaction_commit"));
	Finish->SetStringField(TEXT("attempt"),TEXT("try_again"));
	Finish->SetNumberField(TEXT("fence"),2);
	Finish->SetBoolField(TEXT("verified"),true);
	R.Input = Json(*Finish);
	Result = T.Run(R);
	TestTrue(TEXT("Failed skill is settled"),Result.bAccepted && Str(*Parse(Result.Output),TEXT("status"))==TEXT("failed"));
	auto Pruned = MakeShared<FESQLResult>();
	PruneGuestReceipt(T.Db.ToSharedRef(),R.Scope,R.Issuer,Guid,[Pruned](FESQLResult Response){ *Pruned = MoveTemp(Response); });
	T.Drain();
	if (!TestTrue(TEXT("Pruned receipt ") + Pruned->Message,Pruned->IsSuccess()) || !T.Reopen()) return false;
	Result = T.Run(R);
	TestTrue(TEXT("Private replay held no data"),Result.bReplay && Result.bAccepted && Result.Output.IsEmpty() && Result.Events.IsEmpty());
	Finish->SetNumberField(TEXT("fence"),1);
	R.Input = Json(*Finish);
	TestEqual(TEXT("Original input still fenced"),T.Run(R).Reason,FString(TEXT("request_conflict")));
	Step(TEXT("step_7"), TEXT("{\"do\":\"interaction_outcome\",\"attempt\":\"try_again\"}"), 11);
	TestTrue(TEXT("Retained settlement hides the roll"),Str(*Out,TEXT("status"))==TEXT("failed") && !Bool(*Out,TEXT("won")) && !Out->HasField(TEXT("draw")));
	Step(TEXT("step_8"), TEXT("{\"do\":\"rule_read\",\"key\":\"keys\"}"), 11);
	TestEqual(TEXT("One fee"),Int(*Out,TEXT("value")),int64(1));
	Step(TEXT("step_9"), TEXT("{\"do\":\"rule_read\",\"key\":\"wear\"}"), 11);
	TestEqual(TEXT("One penalty"),Int(*Out,TEXT("value")),int64(1));
	Step(TEXT("step_10"), TEXT("{\"do\":\"rule_count\",\"event\":\"object_used\"}"), 11);
	TestEqual(TEXT("One use"),Int(*Out,TEXT("count")),int64(1));
	return true;
}
#endif
