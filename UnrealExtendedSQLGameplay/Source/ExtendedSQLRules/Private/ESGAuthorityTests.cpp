// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGBlueprint.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAuthorityTest,"UnrealExtendedSQLGameplay.Rules.Authority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGAuthorityTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	const TCHAR* Grant=TEXT(R"({"do":"rule_permission","permit":"smith","verb":"buy","member":"alice","target":"ore","allow":true,"until":100,"version":2,"revision":0})");
	const TCHAR* Buy=TEXT(R"({"do":[{"do":"rule_require","permit":"smith","verb":"buy","target":"ore","version":2,"revision":1},{"do":"rule_change","key":"ore","amount":1}]})");
	F.Send(TEXT("grant"),Grant);
	F.Send(TEXT("stale"),Grant,0,TEXT("stale_permission"));
	const auto Other=F.Send(TEXT("other"),Buy,1,TEXT("permission_denied"),TEXT("bob"));
	TestEqual(TEXT("denied at guard"),Other.Step,1);
	F.Send(TEXT("wrong"),TEXT(R"({"do":"rule_require","permit":"smith","verb":"buy","target":"gem","version":2,"revision":1})"),1,TEXT("permission_denied"));
	F.Send(TEXT("version"),TEXT(R"({"do":"rule_require","permit":"smith","verb":"buy","target":"ore","version":1,"revision":1})"),1,TEXT("stale_permission"));
	FESGRequest R;
	R.Scope=TEXT("test_world"); R.Issuer=TEXT("alice"); R.Request=TEXT("forged"); R.Now=2;
	R.Input=Grant;
	R.Resolve=[](const FJsonObject& I,const FJsonObject&) -> TSharedPtr<FJsonObject> { return Clone(I); };
	TestEqual(TEXT("an intent cannot issue a lease"),F.Run(R).Reason,FString(TEXT("permission_denied")));
	F.Send(TEXT("sale"),Buy,99);
	if (!F.Reopen()) return false;
	const auto Expired=F.Send(TEXT("late"),Buy,100,TEXT("permission_expired"));
	F.Send(TEXT("revoke"),TEXT(R"({"do":"rule_permission","permit":"smith","verb":"buy","member":"alice","target":"ore","allow":false,"version":2,"revision":1})"),100);
	F.Send(TEXT("revoked"),Buy,101,TEXT("permission_denied"));
	F.Send(TEXT("new"),TEXT(R"({"do":"rule_permission","permit":"smith","verb":"buy","member":"alice","target":"ore","allow":true,"until":200,"version":3,"revision":2})"),101);
	F.Send(TEXT("again"),Buy,101,TEXT("stale_permission"));
	R.Request=TEXT("sale"); R.Input=Buy; R.Now=101; R.Disclose=[](){ return false; };
	const auto Receipt=F.Run(R);
	TestTrue(TEXT("replay redacts the old result"),Receipt.bReplay && Receipt.bAccepted && Receipt.Output.IsEmpty() && Receipt.Reason==TEXT("private"));
	const auto Read=F.Send(TEXT("count"),TEXT(R"({"do":"rule_read","key":"ore"})"),102);
	TestEqual(TEXT("one purchase"),Int(*Parse(Read.Output),TEXT("value")),int64(1));
	FESGReceipt Public;
	Public.Reason=Expired.Reason;
	TestTrue(TEXT("typed expiration"),UESGBlueprint::ClassifyGameplayReceipt(Public)==EESGDenial::Expired);
	Public.Reason=TEXT("refused");
	TestTrue(TEXT("no category leak"),UESGBlueprint::ClassifyGameplayReceipt(Public)==EESGDenial::Rejected);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDeliveryTest,"UnrealExtendedSQLGameplay.Rules.AmbiguousDelivery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGDeliveryTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture F(*this);
	if (!F.Open()) return false;
	const TCHAR* Dispatch=TEXT(R"({"do":"rule_dispatch","delivery":"parcel","provider":"courier","version":3})");
	F.Send(TEXT("order"),TEXT(R"({"do":[{"do":"rule_change","key":"paid","amount":1},{"do":"rule_enqueue","delivery":"parcel","payload":{"count":1},"provider":"courier","version":3,"idempotent":false}]})"));
	F.Send(TEXT("wrong"),TEXT(R"({"do":"rule_dispatch","delivery":"parcel","provider":"courier","version":2})"),0,TEXT("provider_mismatch"));
	const auto Sent=F.Send(TEXT("dispatch"),Dispatch);
	if (!F.Reopen()) return false;
	const auto Repeated=F.Send(TEXT("dispatch"),Dispatch);
	TestTrue(TEXT("no second external send"),Repeated.bReplay && Repeated.Output==Sent.Output);
	F.Send(TEXT("retry"),Dispatch,0,TEXT("reconcile_first"));
	F.Send(TEXT("lost"),TEXT(R"({"do":"rule_ambiguous","delivery":"parcel","attempt":1,"provider":"courier","version":3})"));
	if (!F.Reopen()) return false;
	const auto Lookup=F.Send(TEXT("check"),TEXT(R"({"do":"rule_delivery","delivery":"parcel"})"));
	TestEqual(TEXT("reconciliation needed"),Str(*Parse(Lookup.Output),TEXT("status")),FString(TEXT("unresolved")));
	F.Send(TEXT("no"),Dispatch,0,TEXT("reconcile_first"));
	F.Send(TEXT("empty"),TEXT(R"({"do":"rule_reconcile","delivery":"parcel","attempt":1,"provider":"courier","version":3,"delivered":false})"),0,TEXT("missing_evidence"));
	const TCHAR* Evidence=TEXT(R"({"do":"rule_reconcile","delivery":"parcel","attempt":1,"provider":"courier","version":3,"delivered":true,"evidence":"parcel_log_12"})");
	const auto Verified=F.Send(TEXT("evidence"),Evidence);
	TestEqual(TEXT("confirmed"),Str(*Parse(Verified.Output),TEXT("status")),FString(TEXT("sent")));
	if (!F.Reopen()) return false;
	TestTrue(TEXT("receipt after another restart"),F.Send(TEXT("evidence"),Evidence).bReplay);
	F.Send(TEXT("duplicate"),Evidence,0,TEXT("stale_delivery"));
	F.Send(TEXT("refused"),Dispatch,0,TEXT("reconcile_first"));
	const auto Paid=F.Send(TEXT("read"),TEXT(R"({"do":"rule_read","key":"paid"})"));
	TestEqual(TEXT("one payment only"),Int(*Parse(Paid.Output),TEXT("value")),int64(1));
	return true;
}
#endif
