// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGActionFixture.h"
#include "ESGActionCheckpoint.h"
#include "ESGActionDispatcher.h"
#include "ESGActionPrediction.h"
#include "ESGActionSources.h"
#include "ESGActionView.h"
#include "ESGAlarm.h"
#include "ESGBlueprint.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLSubsystem.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
using namespace ESG;
using namespace ESG::Dynamic::Tests;

static int64 ValueIn(ESG::Tests::FSQLFixture& DB, const TCHAR* Key, int64 Now, const TCHAR* Actor = TEXT("alice"))
{
	static int32 Reads = 0;
	return Int(*Parse(DB.Send(*FString::Printf(TEXT("read_%d"), ++Reads), *FString::Printf(TEXT(R"({"do":"rule_read","key":"%s"})"), Key), Now, TEXT(""), Actor).Output), TEXT("value"));
}

ESG_ACTION_TEST(FESGDispatcherPassesRefusals, "DispatcherPassesRefusals")
{
	ESG::Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("source"), TEXT(R"({"do":"dynamic_set_source","source":"rig","revision":0,"grants":{"echo":1}})"));
	auto Start = [&](const TCHAR* Key, const TCHAR* Price, int64 At = 0) { DB.Send(Key, *FString::Printf(TEXT(R"({"do":"dynamic_start","activation":"%s","action":"hit","immediate":true,"candidates":{"rock":9},"definition":{"targets":true,
		"root":{"type":"action","id":"core","params":{"do":"rule_change","key":"hits","amount":1},"event":"hit"},"modifiers":{"echo":{"ops":[{"op":"rule","key":"echo","event":"hit","defer":true,
			"node":{"id":"award","type":"action","params":{"do":"rule_change","key":"%s","amount":-1}}}]}}}})"), Key, Price), At); };
	DB.Send(TEXT("purse"), TEXT(R"({"do":[{"do":"rule_fact","key":"silver","value":5},{"do":"rule_fact","key":"gold","value":0}]})"));
	Start(TEXT("poor"), TEXT("gold"));
	Start(TEXT("rich"), TEXT("silver"));
	Start(TEXT("last"), TEXT("silver"));
	auto Pump = MakeShared<FESGActionDispatcher>(DB.Db.ToSharedRef(), TEXT("test_world"), TEXT("alice"), MakeShared<FESGActionFrameBudget>(192 * 64, 128));
	TArray<FString> Done;
	auto Reply = [&](FESGActionDelivery D) { Done.Add(D.Head.Activation + TEXT(":") + (D.Result.bAccepted ? FString(TEXT("paid")) : D.Result.Reason)); };
	int32 Tries = 0;
	auto Round = [&]
	{
		for (int32 I = 0; I < 40; ++I)
		{
			const auto State = Pump->Pump(1, FString::Printf(TEXT("pump_%d"), ++Tries), 9, Reply);
			DB.Drain();
			if (State == EESGActionSlice::Idle || State == EESGActionSlice::Blocked) return State;
		}
		return EESGActionSlice::Closed;
	};
	TestTrue(TEXT("The end of the round tells that one is left"), Round() == EESGActionSlice::Blocked);
	TestEqual(TEXT("The first one is refused, the others do not wait for it"), FString::Join(Done, TEXT(" ")), FString(TEXT("poor:insufficient rich:paid last:paid")));
	TestEqual(TEXT("Blocked reads nothing"), int32(Pump->Pump(1, TEXT("quiet"), 9, Reply)), int32(EESGActionSlice::Blocked));
	// The world lost the target. The host drops the reaction and says why.
	Pump->Wake();
	TestTrue(TEXT("Reads it again"), Pump->Pump(2) == EESGActionSlice::Reading);
	DB.Drain();
	TestTrue(TEXT("Another generation is no proof"), Pump->Pump(2, TEXT("stale"), 10, Reply) == EESGActionSlice::NeedsProof);
	Done.Reset();
	TestTrue(TEXT("Dropped"), Pump->Discard(2, TEXT("drop"), TEXT("target_gone"), Reply) == EESGActionSlice::Submitted);
	DB.Drain();
	TestTrue(TEXT("Nothing is left"), Done.Num() == 1 && Done[0] == TEXT("poor:paid") && Round() == EESGActionSlice::Idle);
	// Somebody else settled what this consumer had already read.
	Start(TEXT("shared"), TEXT("silver"), 3);
	Pump->Wake();
	Pump->Pump(3);
	DB.Drain();
	FESGActionHead Head;
	if (!TestTrue(TEXT("Read"), Pump->Peek(Head) && Head.Activation == TEXT("shared"))) return false;
	DB.Send(TEXT("elsewhere"), *Head.Plan(9), 3);
	Pump->Wake();
	TestTrue(TEXT("A stale head does not come back"), !Pump->Peek(Head) && Round() == EESGActionSlice::Idle);
	TestEqual(TEXT("Paid once each"), ValueIn(DB, TEXT("silver"), 3), int64(2));
	return true;
}

ESG_ACTION_TEST(FESGMirrorRemembersGrants, "MirrorRemembersGrants")
{
	FESGActionMirror Mirror;
	const FGuid First = FGuid::NewGuid(), Second = FGuid::NewGuid(), Third = FGuid::NewGuid();
	TestTrue(TEXT("Three bindings"), Mirror.Bind(First) && Mirror.Bind(Second) && Mirror.Bind(Third));
	TestFalse(TEXT("A late packet of the first binding"), Mirror.Bind(First));
	TestFalse(TEXT("Of the second"), Mirror.Bind(Second));
	TestTrue(TEXT("The third still holds"), Mirror.Bind(Third));
	return true;
}

ESG_ACTION_TEST(FESGPredictionReplays, "PredictionReplaysOpenPresses")
{
	FESGActionPrediction Rounds;
	Rounds.SetBuild(TEXT("1/0"));
	TestFalse(TEXT("Nothing is shown before the host spoke"), Rounds.Press(1, 1));
	TestTrue(TEXT("First answer"), Rounds.Reconcile({5, 1, 3, TEXT("1/0")}));
	TestTrue(TEXT("Three rounds, three shots"), Rounds.Press(2, 1) && Rounds.Press(3, 1) && Rounds.Press(4, 1));
	TestFalse(TEXT("The fourth waits for the host"), Rounds.Press(5, 1));
	TestEqual(TEXT("Shown empty"), Rounds.GetUnits(), int64(0));
	// The host accepted the second press but somebody took a round meanwhile.
	Rounds.Reconcile({6, 2, 1, TEXT("1/0")});
	TestEqual(TEXT("One of the open presses still fits"), Rounds.GetUnits(), int64(0));
	const auto Undone = Rounds.TakeUndone();
	TestTrue(TEXT("The other one is taken back once"), Undone.Num() == 1 && Undone[0] == 4 && Rounds.TakeUndone().IsEmpty());
	TestFalse(TEXT("An older answer changes nothing"), Rounds.Reconcile({5, 1, 3, TEXT("1/0")}));
	// The host reloaded with another build. Presses go on, but nothing is spent in advance.
	Rounds.Reconcile({9, 5, 6, TEXT("2/0")});
	TestTrue(TEXT("No prediction on another build"), !Rounds.IsPredicting() && !Rounds.Press(6, 1) && Rounds.GetUnits() == 6 && Rounds.NumOpen() == 1);
	Rounds.SetBuild(TEXT("2/0"));
	TestTrue(TEXT("The open press counts again"), Rounds.IsPredicting() && Rounds.GetUnits() == 5 && Rounds.Press(7, 5) && Rounds.GetUnits() == 0);
	TestFalse(TEXT("A repeated sequence is no press"), Rounds.Press(7, 1));
	return true;
}

ESG_ACTION_TEST(FESGNativeSourcesAndSteps, "NativeSourcesAndSteps")
{
	// The game answers from rows that another feature owns. Nothing is copied into this one.
	auto Rank = [](const FJsonObject& Root, const FString& Player, int64, TFunctionRef<void(const FESGActionGrant&)> Add)
	{
		const auto* Rules = Obj(Root, TEXT("rules"));
		const auto* Facts = Rules ? Obj(*Rules, TEXT("facts")) : nullptr;
		const auto* Own = Facts ? Obj(*Facts, Player) : nullptr;
		if (const int64 Level = Own ? Int(*Own, TEXT("mining_rank")) : 0) Add({TEXT("mining"), TEXT("skill"), Level, 2});
	};
	if (!TestTrue(TEXT("Registered"), RegisterActionSource(TEXT("test_rank"), Rank)) || !TestFalse(TEXT("Once"), RegisterActionSource(TEXT("test_rank"), Rank))) return false;
	ON_SCOPE_EXIT { UnregisterActionSource(TEXT("test_rank")); UnregisterActionStep(TEXT("test_swing")); };
	TestTrue(TEXT("Step"), RegisterActionStep(TEXT("test_swing"), TEXT(R"({"version":3,"type":"action","tags":["tool"],"provider":"rules","inputs":{"amount":{"type":"integer","unit":"ore","min":1}},"params":{"do":"rule_change","key":"ore","amount":1},"event":"struck"})")));
	TestFalse(TEXT("A step needs a version"), RegisterActionStep(TEXT("test_bad"), TEXT(R"({"type":"action"})")));
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"dig","revision":0,"definition":{"root":{"id":"core","use":"test_swing","with":{"amount":{"value":2,"unit":"ore"}}},
		"modifiers":{"skill":{"ops":[{"op":"stat","target":{"tag":"tool"},"value":1}]}}}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"a","immediate":true})"));
	Play.Is(TEXT("ore"), 2);
	Play.Do(TEXT(R"({"do":"rule_fact","key":"mining_rank","value":3})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"dig","activation":"b","immediate":true})"));
	Play.Is(TEXT("ore"), 7);
	Play.Do(TEXT(R"({"do":"dynamic_modifiers","action":"dig"})"));
	const auto* Skill = Obj(*Obj(*Play.Out, TEXT("modifiers")), TEXT("skill"));
	TestTrue(TEXT("The source is named"), Skill && Int(*Skill, TEXT("stacks")) == 3 && Obj(*Skill, TEXT("sources")) && Obj(*Obj(*Skill, TEXT("sources")), TEXT("test_rank|mining")));
	TestEqual(TEXT("Nothing of it is saved here"), Play.Count(TEXT("sources")), 0);
	return true;
}

ESG_ACTION_TEST(FESGActionsRunByThemselves, "AlarmDrivesActions")
{
	ESG::Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	DB.Send(TEXT("define"), TEXT(R"({"do":[{"do":"dynamic_define","action":"drill","revision":0,"definition":{"auto":true,"pulses":3,"interval":100,"costs":[{"do":"rule_change","key":"fuel","amount":-1}],
		"root":{"id":"dig","type":"action","event":"dug","params":{"do":"rule_change","key":"ore","amount":1}},"modifiers":{"spark":{"ops":[{"op":"rule","key":"later","event":"dug","defer":true,
			"node":{"id":"gem","type":"action","params":{"do":"rule_change","key":"gems","amount":1}}}]}}}},
		{"do":"rule_fact","key":"fuel","value":2},{"do":"dynamic_set_source","source":"drill","revision":0,"grants":{"spark":1}}]})"));
	auto Alarm = FESGAlarm::Start(DB.Db.ToSharedRef(), TEXT("test_world"));
	if (!TestTrue(TEXT("Alarm"), Alarm.IsValid())) return false;
	auto Until = [&](const TCHAR* What, TFunctionRef<bool()> Ready)
	{
		const double Last = FPlatformTime::Seconds() + 10;
		while (!Ready() && FPlatformTime::Seconds() < Last) { DB.Db->Update(); FPlatformProcess::SleepNoStats(.001f); }
		return TestTrue(What, Ready());
	};
	if (!Until(TEXT("Open"), [&] { return Alarm->IsOpen(); })) return false;
	DB.Send(TEXT("start"), TEXT(R"({"do":"dynamic_start","action":"drill","activation":"night_shift"})"));
	Until(TEXT("The first beat and its reaction"), [&] { return Alarm->NextDue() == 100; });
	DB.Db->SetWorldTimeUs(500000);
	Until(TEXT("The rest after a pause"), [&] { return Alarm->NextDue() == -1 && !DB.Db->NumPending(); });
	Alarm.Reset();
	TestEqual(TEXT("Two paid beats"), ValueIn(DB, TEXT("ore"), 500), int64(2));
	TestEqual(TEXT("Each with its reaction"), ValueIn(DB, TEXT("gems"), 500), int64(2));
	const auto End = Parse(DB.Send(TEXT("status"), TEXT(R"({"do":"dynamic_status","activation":"night_shift"})"), 500).Output);
	TestTrue(TEXT("The third one had no fuel"), Str(*End, TEXT("phase")) == TEXT("cancelled") && Str(*End, TEXT("cause")) == TEXT("denied") && Int(*End, TEXT("ordinal")) == 3);
	return true;
}

ESG_ACTION_TEST(FESGCuesOncePerMoment, "CuesOncePerMoment")
{
	FPlay Play(*this);
	Play.Do(TEXT(R"({"do":"dynamic_define","action":"blast","revision":0,"definition":{"targets":true,"pulses":2,"stats":{"power":6},
		"cues":{"flash":{"on":"pulse","audience":"all","magnitude":{"stat":"power"},"surface":"stone"},"burn":{"on":"signal","event":"hit","once":"target","location":"point"},"whistle":{"on":"signal","event":"hit","once":"pulse","audience":"owner"},"smoke":{"on":"finish"}},
		"root":{"id":"twice","type":"repeat","params":{"times":2},"children":[{"id":"hit","type":"action","event":"hit","params":{"do":"rule_change","key":"wounds","owner":"$target","amount":1}}]}}})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"blast","activation":"a","immediate":true,"candidates":{"ann":{"generation":1,"point":{"x":1,"y":2,"z":3}},"bob":2}})"));
	auto Shown = [&](const TCHAR* Cue) { int32 Found = 0; for (const auto& V : Play.Events) Found += Str(*V->AsObject(), TEXT("event")) == TEXT("dynamic_cue") && Str(*V->AsObject(), TEXT("cue")) == Cue; return Found; };
	TestEqual(TEXT("Each target burns once, although it was hit twice"), Shown(TEXT("burn")), 2);
	TestEqual(TEXT("One whistle for the pulse"), Shown(TEXT("whistle")), 1);
	TestEqual(TEXT("One flash"), Shown(TEXT("flash")), 1);
	TestEqual(TEXT("Not over yet"), Shown(TEXT("smoke")), 0);
	const auto* Burn = Play.Event(TEXT("dynamic_cue"));
	TestTrue(TEXT("Place of the contact"), Burn && Obj(*Burn, TEXT("point")) && Num(*Obj(*Burn, TEXT("point")), TEXT("y")) == 2 && Str(*Burn, TEXT("target")) == TEXT("ann"));
	const FString First = Burn ? Str(*Burn, TEXT("key")) : FString();
	Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"a","ordinal":2,"candidates":{"ann":1}})"));
	TestTrue(TEXT("The next pulse has cues of its own"), Shown(TEXT("burn")) == 1 && Shown(TEXT("smoke")) == 1 && Str(*Play.Event(TEXT("dynamic_cue")), TEXT("key")) != First);
	return true;
}

ESG_ACTION_TEST(FESGTurretFindsTargets, "TurretFindsItsTargets")
{
	auto Radar = [](FESGContext& C, const FJsonObject&)
	{
		auto Seen = MakeShared<FJsonObject>();
		if (C.Now < 300) Seen->SetNumberField(TEXT("wolf"), C.Now < 200 ? 1 : 2);
		C.Output->SetObjectField(TEXT("value"), Seen);
		return true;
	};
	if (!TestTrue(TEXT("Question"), FESGContext::Register(TEXT("fixture_radar"), TEXT("radar_targets"), Radar, TEXT("ask range:int? > value:object")))) return false;
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("fixture_radar")); };
	FPlay Play(*this);
	const TCHAR* Turret = TEXT(R"({"do":"dynamic_define","action":"turret","revision":0,"definition":{"auto":true,"targets":true,"pulses":4,"interval":100,%s
		"costs":[{"do":"rule_change","key":"bolts","amount":-1}],"root":{"id":"shoot","type":"action","params":{"do":"rule_change","key":"wounds","owner":"$target","amount":1}}}})");
	Play.Refused(FString(Turret).Replace(TEXT("%s"), TEXT("")), TEXT("invalid_action"));
	Play.Do(FString(Turret).Replace(TEXT("%s"), TEXT(R"("target_question":{"ask":"radar_targets","range":20},)")));
	Play.Do(TEXT(R"({"do":"rule_fact","key":"bolts","value":9})"));
	Play.Do(TEXT(R"({"do":"dynamic_start","action":"turret","activation":"night","seed":1})"), 0);
	Play.Do(TEXT(R"({"do":"dynamic_advance"})"), 100);
	Play.Is(TEXT("wounds"), 2, TEXT("wolf"));
	Play.Do(TEXT(R"({"do":"dynamic_advance"})"), 500);
	TestTrue(TEXT("Nobody is there any more, so nobody pays"), Play.Heard(TEXT("dynamic_pulse_denied")) == 2 && Str(*Play.Event(TEXT("dynamic_pulse_denied")), TEXT("reason")) == TEXT("no_targets"));
	Play.Is(TEXT("bolts"), 7);
	return true;
}

ESG_ACTION_TEST(FESGBlueprintCheckpoint, "BlueprintCheckpoint")
{
	EFTest::FScopedGameInstance Game;
	const FString Profile = TEXT("armory");
	if (!TestTrue(TEXT("Sandbox"), UESGBlueprint::OpenGameplaySandbox(Game.Get(), Profile))) return false;
	const auto Session = UESQLSubsystem::FindOpenSession(Game.Get(), Profile);
	if (!TestTrue(TEXT("Session"), Session.IsValid())) return false;
	auto Drain = [&]
	{
		const double Last = FPlatformTime::Seconds() + 8;
		while (Session->NumPending() && FPlatformTime::Seconds() < Last) { Session->Update(); FPlatformProcess::SleepNoStats(.001f); }
	};
	auto Open = [&](const TCHAR* Source)
	{
		auto* Object = UESGActionCheckpoint::OpenActionCheckpoint(Game.Get(), Profile, TEXT("range"), TEXT("ada"), TEXT("ammo"), Source, 12, 1000);
		TestFalse(TEXT("Not ready before the answer"), Object->IsCheckpointReady() || Object->SpendCheckpointUnits(1));
		Drain();
		Drain();
		return Object;
	};
	auto* Gun = Open(TEXT("gun"));
	if (!TestTrue(TEXT("Begins with twelve"), Gun->IsCheckpointReady() && Gun->GetCheckpointUnits() == 12)) return false;
	TestTrue(TEXT("Five shots"), Gun->SpendCheckpointUnits(5) && Gun->IsCheckpointDirty() && !Gun->SpendCheckpointUnits(8));
	TestFalse(TEXT("Nothing is due yet"), Gun->SaveCheckpointIfDue());
	TestTrue(TEXT("Saved with the swap"), Gun->SaveCheckpoint(TEXT("holster")));
	TestFalse(TEXT("No shot while it changes hands"), Gun->SpendCheckpointUnits(1));
	Drain();
	TestTrue(TEXT("Clean"), !Gun->IsCheckpointDirty());
	auto* Holster = Open(TEXT("holster"));
	TestEqual(TEXT("The next session goes on with seven"), Holster->GetCheckpointUnits(), int64(7));
	return true;
}

ESG_ACTION_TEST(FESGGuestSeedsAreSecret, "GuestSeedsAreSecret")
{
	// The same activation ID in many worlds. Whoever picks the ID cannot pick the result.
	int32 Won = 0;
	for (int32 I = 0; I < 200; ++I)
	{
		FPlay Play(*this);
		Play.Do(TEXT(R"({"do":"dynamic_define","action":"spin","revision":0,"definition":{"root":{"id":"wheel","type":"weighted","children":[
			{"id":"win","type":"action","weight":1,"params":{"do":"rule_change","key":"won","amount":1}},{"id":"lose","type":"action","weight":1,"params":{"do":"rule_change","key":"lost","amount":1}}]}}})"));
		Play.State = Clone(*Play.State);
		ESG::Ensure(*Play.State, TEXT("rules")).SetNumberField(TEXT("secret"), 1000 + I * 7919);
		Play.bGuest = true;
		Play.Do(TEXT(R"({"do":"dynamic_start","action":"spin","activation":"lucky"})"));
		TestTrue(TEXT("The answer keeps the seed to itself"), !Play.Out->HasField(TEXT("seed")));
		Play.bGuest = false;
		Play.Do(TEXT(R"({"do":"dynamic_settle_pulse","activation":"lucky","ordinal":1})"));
		Won += Play.Fact(TEXT("won")) == 1;
	}
	TestTrue(FString::Printf(TEXT("About half of them win, not all or none: %d of 200"), Won), Won > 60 && Won < 140);
	return true;
}
#endif
