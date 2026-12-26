// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionView.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGActionViewSQL,"UnrealExtendedSQLGameplay.DynamicActions.ActionViewSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGActionViewSQL::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	const auto Grant=FGuid::NewGuid();
	const auto Next=FGuid::NewGuid();
	FESGActionView Seen;
	int32 Replies=0;
	bool bAllowed=true;
	auto Read=[&](const FString& Player,FGuid Key)
	{
		FESGActionView::Read(T.Db.ToSharedRef(),TEXT("test_world"),Player,TEXT("work"),Key,
			[&](){ return bAllowed; },[&](FESGActionView Data){ ++Replies; Seen=Data; });
	};
	if (!T.Send(TEXT("open"),TEXT(R"({"do":"dynamic_start","action":"mine","activation":"work","seed":9,
		"input_slot":"tool","input_generation":2,"sequence":31,"definition":{
			"root":{"type":"action","id":"swing","params":{"do":"rule_change","key":"private_ore","amount":3}}}})")).bAccepted)
		return false;
	Read(TEXT("alice"),Grant);
	bAllowed=false;
	T.Drain();
	TestTrue(TEXT("revoked between query and delivery"),Replies==1 && !Seen.Grant.IsValid());
	bAllowed=true;
	Read(TEXT("mallory"),Grant);
	T.Drain();
	TestTrue(TEXT("no other owner"),Replies==2 && !Seen.Grant.IsValid());
	Read(TEXT("alice"),Grant);
	T.Drain();
	FESGActionMirror Mirror;
	FESGActionView Display;
	const auto Initial=Seen;
	if (!TestTrue(TEXT("slotted start"),Replies==3 && Seen.Grant==Grant && Seen.Revision==1 && Seen.ActionRevision==1 &&
		Seen.Pulse==0 && Seen.Sequence==31 && Seen.Phase==EESGActionPhase::Active)) return false;
	TestTrue(TEXT("packets never grant access"),!Mirror.Accept(Seen) && !Mirror.Correct(Grant,1,31));
	TestTrue(TEXT("a late duplicate binding preserves the current view"),Mirror.Bind(Grant) && Mirror.Accept(Seen) &&
		Mirror.Bind(Grant) && Mirror.Current(Display) && Display.Sequence==31 && Mirror.Correct(Grant,1,31));
	TestTrue(TEXT("a correction hides stale values"),Mirror.Correct(Grant,2,31) && !Mirror.Current(Display) &&
		!Display.Grant.IsValid() && !Mirror.Accept(Seen) && !Mirror.Correct(Grant,1,31));
	const auto Pulse=TEXT(R"({"do":"dynamic_settle_pulse","activation":"work","revision":1,"ordinal":1,"input_generation":2})");
	if (!T.Send(TEXT("hit"),Pulse).bAccepted || !T.Reopen()) return false;
	Read(TEXT("alice"),Grant);
	T.Drain();
	TestTrue(TEXT("committed view after reopen"),Replies==4 && Mirror.Accept(Seen) && Mirror.Current(Display) &&
		Display.Phase==EESGActionPhase::Completed && Display.Revision==2 && Display.ActionRevision==2 &&
		Display.Pulse==1 && Display.Sequence==31 && Mirror.Accept(Seen) && !Mirror.Accept(Initial));
	auto Forged=Seen;
	++Forged.Pulse;
	TestFalse(TEXT("conflicting replay"),Mirror.Accept(Forged));
	Forged=Seen;
	Forged.Phase=EESGActionPhase::Active;
	++Forged.ActionRevision;
	++Forged.Revision;
	TestFalse(TEXT("terminal phase cannot reopen"),Mirror.Accept(Forged));
	Mirror.Revoke(Grant);
	TestTrue(TEXT("no stale state after demotion"),!Mirror.Current(Display) && !Display.Grant.IsValid() &&
		!Mirror.Bind(Grant) && !Mirror.Accept(Seen) && Mirror.Bind(Next) && !Mirror.Accept(Seen));
	Read(TEXT("alice"),Next);
	T.Drain();
	Mirror.Revoke(Grant);
	TestTrue(TEXT("rebind takes a fresh grant"),Replies==5 && Mirror.Accept(Seen) && Mirror.Current(Display) && Display.Grant==Next);
	return true;
}
#endif
