// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectTimer.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectTimerTest,"UnrealExtendedSQLGameplay.Effects.TimerSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectTimerTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"ada","attributes":{"health":{"kind":"pool","amount":20}}},
		{"do":"effect_apply","effect":"glow","owner":"ada","duration_ms":2000,"period_ms":1500,
		 "on_tick":[{"attribute":"health","amount":-1}]}]})")).bAccepted) return false;
	const auto Grant=FGuid::NewGuid(), Replacement=FGuid::NewGuid();
	FESGEffectTimer Display;
	int64 Left=0;
	TestTrue(TEXT("Authorized binding"),Display.Bind(Grant,1));
	auto Project=[&](const TCHAR* Key,int64 Now,FESGEffectTimerAnchor& Anchor)
	{
		const auto View=Parse(T.Send(Key,TEXT(R"({"do":"effect_left","owner":"ada","handle":"effect_1"})"),Now).Output);
		TestFalse(TEXT("Revoked audience"),FESGEffectTimerAnchor::Project(false,Grant,TEXT("ada"),1,TEXT("effect_1"),Now,*View,Anchor));
		TestFalse(TEXT("Mismatched lifetime"),FESGEffectTimerAnchor::Project(true,Grant,TEXT("ada"),2,TEXT("effect_1"),Now,*View,Anchor));
		return FESGEffectTimerAnchor::Project(true,Grant,TEXT("ada"),1,TEXT("effect_1"),Now,*View,Anchor) && Display.Accept(Anchor);
	};
	FESGEffectTimerAnchor First, Held, Resumed;
	if (!TestTrue(TEXT("One authorized timer"),Project(TEXT("first"),100,First))) return false;
	TestFalse(TEXT("No clock synchronization yet"),Display.Remaining(10000,Left));
	TestTrue(TEXT("Shorter clock exchange corrects asymmetry"),Display.Observe(Grant,10000,10300,200) &&
		Display.Observe(Grant,10400,10520,460));
	TestFalse(TEXT("Old clock sample"),Display.Observe(Grant,10521,10522,400));
	TestFalse(TEXT("Backwards local interval"),Display.Observe(Grant,10532,10530,500));
	TestTrue(TEXT("Midpoint interpolation"),Display.Remaining(10600,Left) && Left==1400 && First.NextMs==1500);
	TestFalse(TEXT("Backwards presentation time"),Display.Remaining(10599,Left));
	T.Send(TEXT("freeze"),TEXT(R"({"do":"effect_stop","owner":"ada","handle":"effect_1","revision":1})"),650);
	if (!T.Reopen() || !TestTrue(TEXT("Frozen revision"),Project(TEXT("held"),950,Held))) return false;
	TestTrue(TEXT("No interpolation during pause"),Held.bPaused && Display.Remaining(11000,Left) && Left==1350 &&
		Display.Remaining(11800,Left) && Left==1350);
	T.Send(TEXT("resume"),TEXT(R"({"do":"effect_keep","owner":"ada","handle":"effect_1","revision":2})"),1800);
	if (!TestTrue(TEXT("Resume revision"),Project(TEXT("awake"),1850,Resumed))) return false;
	TestTrue(TEXT("Shifted next tick and deadline"),Resumed.NextMs==2650 && Display.Remaining(11900,Left) && Left==1250);
	TestFalse(TEXT("Late freeze rejected"),Display.Accept(Held));
	auto Bad=Resumed;
	++Bad.Revision;
	--Bad.HostMs;
	TestFalse(TEXT("Newer revision cannot rewind clock"),Display.Accept(Bad));
	TestTrue(TEXT("Zero remains pending authoritative removal"),Display.Remaining(14000,Left) && !Left);
	Display.Revoke(Grant);
	TestFalse(TEXT("Old view no longer readable"),Display.Remaining(14001,Left));
	TestFalse(TEXT("A revoked update cannot bind itself"),Display.Accept(Resumed));
	TestFalse(TEXT("Retired key cannot regrant"),Display.Bind(Grant,1));
	TestTrue(TEXT("Replacement binding"),Display.Bind(Replacement,2));
	TestFalse(TEXT("Prior recipient clock rejected"),Display.Observe(Grant,15000,15100,5000));
	Display.Revoke(Grant);
	TestTrue(TEXT("Old revocation cannot cancel a replacement"),Display.Observe(Replacement,15000,15100,5000));
	return true;
}
#endif
