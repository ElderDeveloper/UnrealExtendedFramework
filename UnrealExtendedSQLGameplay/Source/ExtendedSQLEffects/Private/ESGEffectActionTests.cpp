// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectAction.h"
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectActionPayments,"UnrealExtendedSQLGameplay.Effects.ActionPaymentsSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectActionPayments::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"stamina":{"kind":"pool","amount":20,"whole":true}}},
		{"do":"attribute_add","owner":"team","attributes":{"mana":{"kind":"pool","amount":4,"whole":true}}},
		{"do":"effect_define","effect":"dash_speed","lifetime":"endless"},
		{"do":"effect_define","effect":"vow","lifetime":"endless","protected":true},
		{"do":"effect_define","effect":"rest","duration_ms":100,"labels":["movement"]},
		{"do":"effect_define","effect":"root","duration_ms":50,"reacts":{"blocks":["dash"],"cancels":["dash"]}},
		{"do":"effect_define","effect":"grant","lifetime":"endless","reacts":{"allows":["dash"]}},
		{"do":"effect_use_def","use":"dash","version":1,"must_be_given":true,"cancellable":true,
		 "rest_label":"movement","cooldown_ms":80,"rest_effect":"rest",
		 "costs":[{"attribute":"stamina","amount":7},{"attribute":"stamina","amount":5},
		          {"attribute":"mana","amount":3,"payer":"team","generation":2}],
		 "effects":[{"effect":"dash_speed"},{"effect":"dash_speed","owner":"team"},{"effect":"vow"}]},
		{"do":"effect_use_def","use":"jump","version":1,"rest_label":"movement"}
	]})")).bAccepted) return false;
	const TCHAR* Dash=TEXT(R"({"do":"effect_use","use":"dash","version":1,"owner":"alice","generation":1})");
	const TCHAR* Stamina=TEXT(R"({"do":"attribute_amount","attribute":"stamina","owner":"alice"})");
	const TCHAR* Mana=TEXT(R"({"do":"attribute_amount","attribute":"mana","owner":"team"})");
	const TCHAR* Jump=TEXT(R"({"do":"effect_hinders","use":"jump","owner":"alice","generation":1,"version":1})");
	const TCHAR* Cancel=TEXT(R"({"do":"effect_cancel_use","use":"dash","version":1,"owner":"alice","generation":1,"occurrence":1})");
	T.Send(TEXT("fractional"),TEXT(R"({"do":"effect_use_def","use":"fractional","version":1,"costs":[{"attribute":"stamina","amount":0.4}]})"),0,TEXT("invalid_action"));
	T.Send(TEXT("no_permission"),Dash,0,TEXT("not_given"));
	T.Send(TEXT("grant"),TEXT(R"({"do":"effect_apply","effect":"grant","owner":"alice"})"));
	const auto Use=T.Send(TEXT("paid"),Dash);
	TestEqual(TEXT("First running occurrence"),Int(*Parse(Use.Output),TEXT("occurrence")),int64(1));
	T.Send(TEXT("same_time"),Dash,0,TEXT("resting"));
	T.Send(TEXT("stale"),TEXT(R"({"do":"effect_cancel_use","use":"dash","version":1,"owner":"alice","generation":1,"occurrence":2})"),0,TEXT("inactive_action"));
	T.Send(TEXT("generation"),TEXT(R"({"do":"effect_cancel_use","use":"dash","version":1,"owner":"alice","generation":2,"occurrence":1})"),0,TEXT("stale_owner"));
	if (!T.Reopen()) return false;
	T.Send(TEXT("republish"),TEXT(R"({"do":"effect_use_def","use":"dash","version":2,
		"costs":[{"attribute":"stamina","amount":2},{"attribute":"mana","amount":2,"payer":"team","generation":2}],
		"effects":[{"effect":"dash_speed"},{"effect":"dash_speed","owner":"team"}]})"),30);
	const auto Retry=T.Send(TEXT("paid"),Dash,30);
	TestTrue(TEXT("Retry precedes catalog edit"),Retry.bReplay && Retry.Output==Use.Output && Retry.Events.IsEmpty());
	const auto Cancelled=T.Send(TEXT("cancel"),Cancel,30);
	TestEqual(TEXT("Only the two unprotected members stop"),Int(*Parse(Cancelled.Output),TEXT("count")),int64(2));
	if (!T.Reopen()) return false;
	TestTrue(TEXT("Cancellation receipt survives reopen"),T.Send(TEXT("cancel"),Cancel,30).bReplay);
	T.Send(TEXT("other_cancel"),Cancel,30,TEXT("inactive_action"));
	const auto Shared=Parse(T.Send(TEXT("shared"),Jump,90).Output);
	TestTrue(TEXT("Other movement waits on label beyond numeric timer"),
		Str(*Shared,TEXT("status"))==TEXT("resting") && Int(*Shared,TEXT("remaining"))==10);
	TestTrue(TEXT("Timed label lifted"),!Bool(*Parse(T.Send(TEXT("ready"),Jump,100).Output),TEXT("value")));
	const TCHAR* Again=TEXT(R"({"do":"effect_use","use":"dash","version":2,"owner":"alice","generation":1})");
	const auto Short=Parse(T.Send(TEXT("explain"),TEXT(R"({"do":"effect_hinders","use":"dash","owner":"alice","version":2})"),100).Output);
	TestTrue(TEXT("Host sees unit shortfall"),Int(*Short,TEXT("shortfall"))==1 && Str(*Short,TEXT("payer"))==TEXT("team"));
	T.Send(TEXT("poor"),Again,100,TEXT("too_expensive"));
	TestEqual(TEXT("Second payer refusal rolls back first debit"),Int(*Parse(T.Send(TEXT("stamina"),Stamina,100).Output),TEXT("amount")),int64(8));
	TestEqual(TEXT("Cancellation never refunds"),Int(*Parse(T.Send(TEXT("mana"),Mana,100).Output),TEXT("amount")),int64(1));
	T.Send(TEXT("restore"),TEXT(R"({"do":"attribute_change","owner":"team","attribute":"mana","amount":2})"),100);
	TestTrue(TEXT("Stored denial after refill"),T.Send(TEXT("poor"),Again,100,TEXT("too_expensive")).bReplay);
	const auto Second=T.Send(TEXT("second"),Again,100);
	TestEqual(TEXT("No occurrence consumed by failure"),Int(*Parse(Second.Output),TEXT("occurrence")),int64(2));
	T.Send(TEXT("unauthorized"),TEXT(R"({"do":"effect_cancel_use","use":"dash","owner":"alice","generation":1,"version":2,"occurrence":2})"),100,TEXT("cancel_denied"));
	T.Send(TEXT("root"),TEXT(R"({"do":"effect_apply","effect":"root","owner":"alice"})"),100);
	T.Send(TEXT("blocked"),Again,100,TEXT("blocked"));
	const auto Target=Parse(T.Send(TEXT("target"),TEXT(R"({"do":"effect_find","effect":"dash_speed","owner":"team"})"),100).Output);
	TestEqual(TEXT("Control follows actor across targets"),Int(*Target,TEXT("count")),int64(0));
	const auto Protected=Parse(T.Send(TEXT("protected"),TEXT(R"({"do":"effect_find","effect":"vow","owner":"alice"})"),100).Output);
	TestEqual(TEXT("Protected contribution persists"),Int(*Protected,TEXT("count")),int64(1));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectActionAuthority,"UnrealExtendedSQLGameplay.Effects.ActionAuthoritySQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectActionAuthority::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	if (!T.Send(TEXT("actors"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"power":{"kind":"pool","amount":6,"whole":true}}},
		{"do":"attribute_add","owner":"bob","attributes":{"power":{"kind":"pool","amount":6,"whole":true}}},
		{"do":"effect_define","effect":"flight","lifetime":"endless"},
		{"do":"effect_define","effect":"wind","lifetime":"endless","needs":{"to_start":{"attribute":"power","at_least":5}}},
		{"do":"effect_use_def","use":"leap","version":1,"costs":[{"attribute":"power","amount":2}],
		  "effects":[{"effect":"flight"},{"effect":"wind"}],"cooldown_ms":100,"cancellable":true},
		{"do":"effect_use_def","use":"team","version":1,"costs":[{"attribute":"power","payer":"bob","generation":2,"amount":1}]},
		{"do":"effect_use_def","use":"heavy","version":1,"costs":[{"attribute":"power","amount":4},{"attribute":"power","amount":3}]}
	]})")).bAccepted) return false;
	auto Guest=[&](const TCHAR* Key,const TCHAR* Body,const TCHAR* Failure=TEXT(""))
	{
		FESGRequest R;
		R.Scope=TEXT("test_world");
		R.Issuer=TEXT("alice");
		R.Request=Key;
		R.Input=TEXT(R"({"verb":"test"})");
		R.Resolve=[Plan=Parse(Body)](const FJsonObject&,const FJsonObject&){ return Plan; };
		const auto Result=T.Run(R);
		TestTrue(R.Request+TEXT(" ")+Result.Reason,Result.bTerminal && Result.bAccepted==!*Failure && Result.Reason==Failure);
		return Parse(Result.Output);
	};
	const TCHAR* Use=TEXT(R"({"do":"effect_use","owner":"alice","generation":1,"use":"leap","version":1})");
	const TCHAR* Amount=TEXT(R"({"do":"attribute_amount","owner":"alice","attribute":"power"})");
	Guest(TEXT("inline"),TEXT(R"({"do":"effect_use","owner":"alice","generation":1,"use":"invented"})"),TEXT("access_denied"));
	Guest(TEXT("forged"),TEXT(R"({"do":"effect_use","owner":"bob","generation":2,"use":"leap","version":1})"),TEXT("access_denied"));
	Guest(TEXT("declare"),TEXT(R"({"do":"effect_use_def","use":"free","version":1})"),TEXT("host_only"));
	Guest(TEXT("payer"),TEXT(R"({"do":"effect_use","owner":"alice","generation":1,"use":"team","version":1})"),TEXT("access_denied"));
	Guest(TEXT("foreign"),TEXT(R"({"do":"effect_cancel_use","owner":"bob","generation":2,"use":"leap","version":1,"occurrence":1})"),TEXT("access_denied"));
	Guest(TEXT("unbound"),TEXT(R"({"do":"effect_use","owner":"alice","use":"leap","version":1})"),TEXT("access_denied"));
	Guest(TEXT("misprice"),TEXT(R"({"do":"effect_use","owner":"alice","generation":1,"use":"leap","version":1,"costs":[]})"),TEXT("invalid_action"));
	Guest(TEXT("sum"),TEXT(R"({"do":"effect_use","owner":"alice","generation":1,"use":"heavy","version":1})"),TEXT("too_expensive"));
	const auto Hint=Guest(TEXT("hidden"),TEXT(R"({"do":"effect_hinders","owner":"alice","generation":1,"use":"heavy","version":1})"));
	TestTrue(TEXT("Filtered status cannot disclose private shortfall"),Str(*Hint,TEXT("status"))==TEXT("refused") &&
		Bool(*Hint,TEXT("value")) && !Hint->HasField(TEXT("payer")) && !Hint->HasField(TEXT("shortfall")));
	Guest(TEXT("wind_denied"),Use,TEXT("not_now"));
	if (!T.Reopen()) return false;
	TestEqual(TEXT("Effect refusal reverted payment"),Int(*Parse(T.Send(TEXT("amount"),Amount).Output),TEXT("amount")),int64(6));
	const auto Find=Parse(T.Send(TEXT("find"),TEXT(R"({"do":"effect_find","owner":"alice","effect":"flight"})")).Output);
	TestEqual(TEXT("The earlier running member was never published"),Int(*Find,TEXT("count")),int64(0));
	T.Send(TEXT("wind_edit"),TEXT(R"({"do":"effect_define","effect":"wind","lifetime":"endless"})"));
	const auto Start=Guest(TEXT("wind_accepted"),Use);
	TestEqual(TEXT("The refused action retained no cooldown or occurrence"),Int(*Start,TEXT("occurrence")),int64(1));
	TestEqual(TEXT("Only the new attempt paid"),Int(*Parse(T.Send(TEXT("after"),Amount).Output),TEXT("amount")),int64(4));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGEffectActionController,"UnrealExtendedSQLGameplay.Effects.ActionControllerSQL",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGEffectActionController::RunTest(const FString&)
{
	using namespace ESG;
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	Tests::FSQLFixture T(*this);
	FESQLWorldPlan Plan;
	Plan.ProfileId=T.Profile.Id;
	auto& Release=Plan.Releases.AddDefaulted_GetRef();
	Release.Version=1;
	Release.Schema=Schema();
	T.Profile.bManagedWorld=true;
	T.Profile.OpenMode=EESQLOpenMode::OpenExisting;
	T.Profile.InitialSchema.Reset();
	FESQLUpgradeReport Report;
	if (!TestTrue(TEXT("Prepare managed action world"),FESQLWorld::Prepare(Plan,{},T.Profile.Path,Report).IsSuccess()) ||
		!TestTrue(TEXT("Open action controller profile"),Owner && Owner->OpenSession(T.Profile,T.Db).IsSuccess())) return false;
	FString Error;
	ON_SCOPE_EXIT { T.Db.Reset(); Owner->CloseProfile(T.Profile.Id,Error); };
	auto* World=Game.GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* Player=World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Controller"),Player)) return false;
	Player->SetAsLocalPlayerController();
	auto* Channel=NewObject<UESGIntentComponent>(Player);
	Channel->RegisterComponent();
	ON_SCOPE_EXIT { Channel->NativePolicy.Unbind(); };
	for (const auto& Name : {FName(TEXT("UseEffectAction")), FName(TEXT("CancelEffectAction"))})
	{
		const auto* Factory=UESGEffectAction::StaticClass()->FindFunctionByName(Name);
		TestTrue(TEXT("Blueprint callable"),Factory && Factory->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	}
	const auto Setup=T.Send(TEXT("setup"),TEXT(R"({"do":[
		{"do":"attribute_add","owner":"alice","attributes":{"stamina":{"kind":"pool","amount":20,"whole":true}}},
		{"do":"effect_define","effect":"running","lifetime":"endless"},
		{"do":"effect_use_def","use":"dash","version":1,"cancellable":true,"cooldown_ms":100,
		  "costs":[{"attribute":"stamina","amount":12}],"effects":[{"effect":"running"}]}
	]})"));
	if (!Setup.bAccepted) return false;
	auto Run=[&](UESGEffectAction* Node,bool Revoke=false)
	{
		auto Answers=MakeShared<TArray<FESGReceipt>>();
		Node->OnNativeResult.AddLambda([Answers](const FESGReceipt& Receipt){ Answers->Add(Receipt); });
		Node->Activate();
		Node->Activate();
		if (Revoke) Channel->BindGameplayPlayer(T.Profile.Id,TEXT("test_world"),{});
		T.Drain();
		TestEqual(TEXT("Each node resolves once"),Answers->Num(),1);
		return Answers->IsEmpty() ? FESGReceipt{} : Answers->Last();
	};
	const FGuid First=FGuid::NewGuid();
	auto Dash=[&](){ return UESGEffectAction::UseEffectAction(Channel,TEXT("dash"),1,Setup.Revision,First); };
	TestEqual(TEXT("No controller binding"),Run(Dash()).Reason,FString(TEXT("not_submitted")));
	auto Login=[&](){return Channel->BindGameplayPlayer(T.Profile.Id,TEXT("test_world"),TEXT("alice"));};
	if (!TestTrue(TEXT("Managed player binding"),Login())) return false;
	int32 Calls=0;
	Channel->NativePolicy.BindLambda([&](const FString& Actor,const FString& Scope,const FESGIntent& Intent)
	{
		++Calls;
		if (Actor!=TEXT("alice") || Scope!=TEXT("test_world")) return FString();
		return UESGEffectActionPolicy::ResolveEffectAction(Actor,Intent,TEXT("dash"),1,
			Intent.Verb==TEXT("effect_cancel_use") ? 1 : 0);
	});
	const auto Forged=Run(UESGEffectAction::UseEffectAction(Channel,TEXT("admin"),1,Setup.Revision,FGuid::NewGuid()));
	TestTrue(TEXT("Unlisted action hidden"),Forged.Terminal && !Forged.Accepted && Forged.Reason==TEXT("refused") && Forged.Output.IsEmpty());
	const auto Accepted=Run(Dash());
	TestTrue(TEXT("Host authenticates one intent with no private output"),Accepted.Terminal && Accepted.Accepted &&
		Accepted.Revision==Setup.Revision+1 && Accepted.Output.IsEmpty() && Calls==2);
	const auto Cooling=Run(UESGEffectAction::UseEffectAction(Channel,TEXT("dash"),1,Accepted.Revision,FGuid::NewGuid()));
	TestTrue(TEXT("Private cooldown refusal"),Cooling.Terminal && !Cooling.Accepted && Cooling.Reason==TEXT("refused") && !Cooling.HasFailedStep);
	const auto Wrong=Run(UESGEffectAction::CancelEffectAction(Channel,2,1,Accepted.Revision,FGuid::NewGuid()));
	TestTrue(TEXT("Cannot cancel a different occurrence"),Wrong.Terminal && !Wrong.Accepted);
	const FGuid Cancellation=FGuid::NewGuid();
	auto Cancel=[&](){return UESGEffectAction::CancelEffectAction(Channel,1,1,Accepted.Revision,Cancellation);};
	const auto Stopped=Run(Cancel());
	TestTrue(TEXT("One authorized cancellation"),Stopped.Accepted && Stopped.Revision==Accepted.Revision+1);
	Channel->BindGameplayPlayer(T.Profile.Id,TEXT("test_world"),{});
	T.Db.Reset();
	if (!TestTrue(TEXT("Close for restart"),Owner->CloseProfile(T.Profile.Id,Error)) ||
		!TestTrue(TEXT("Reopen"),Owner->OpenSession(T.Profile,T.Db).IsSuccess()) || !Login()) return false;
	const int32 Before=Calls;
	const auto Retry=Run(Dash());
	const auto RetryCancel=Run(Cancel());
	TestTrue(TEXT("Both receipts precede policy and revision after restart"),Retry.Accepted && Retry.Replay &&
		RetryCancel.Accepted && RetryCancel.Replay && Calls==Before);
	const auto Duplicate=Run(UESGEffectAction::UseEffectAction(Channel,TEXT("dash"),2,Setup.Revision,First));
	TestTrue(TEXT("Conflicting retry"),!Duplicate.Accepted && !Duplicate.Replay);
	const auto Lost=Run(UESGEffectAction::UseEffectAction(Channel,TEXT("dash"),1,Stopped.Revision,FGuid::NewGuid()),true);
	TestTrue(TEXT("Revocation detaches without claiming rollback"),!Lost.Terminal && Lost.Reason==TEXT("outcome_unknown"));
	const auto Balance=T.Send(TEXT("balance"),TEXT(R"({"do":"attribute_amount","attribute":"stamina","owner":"alice"})"),T.Db->GetWorldTimeUs()/1000);
	TestEqual(TEXT("Only one charge"),Int(*Parse(Balance.Output),TEXT("amount")),int64(8));
	const auto Running=T.Send(TEXT("running"),TEXT(R"({"do":"effect_find","owner":"alice","effect":"running"})"),T.Db->GetWorldTimeUs()/1000);
	TestEqual(TEXT("Cancellation survived restart"),Int(*Parse(Running.Output),TEXT("count")),int64(0));
	return true;
}
#endif
