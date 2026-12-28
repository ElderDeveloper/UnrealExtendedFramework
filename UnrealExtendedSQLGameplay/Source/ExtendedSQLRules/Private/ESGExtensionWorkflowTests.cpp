// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGBlueprint.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGPlan.h"
#include "ESGWatch.h"
#include "ESQLSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGExtensionWorkflowTest, "UnrealExtendedSQLGameplay.Rules.ExtensionWorkflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGExtensionWorkflowTest::RunTest(const FString&)
{
	using namespace ESG;
	for (const auto* Name : {TEXT("dialogue"),TEXT("quests"),TEXT("loot")})
	{
		if (!UESGBlueprint::IsGameplayFeatureLoaded(Name))
		{
			AddInfo(TEXT("ExtensionWorkflow needs Dialogue, Quests and Loot. Skipping this reduced profile."));
			return true;
		}
	}

	FString Recipe;
	TSharedPtr<FJsonObject> Document;
	if (!EFTest::LoadPluginFixture(TEXT("UnrealExtendedSQLGameplay"),
		TEXT("Source/ExtendedSQLRules/Private/Tests/Beacon.json"), Recipe) || !Decode(Recipe,Document) ||
		Arr(*Document,TEXT("rows")).Num()!=12)
	{
		AddError(TEXT("Expected the Beacon.json guide recipe"));
		return false;
	}

	EFTest::FScopedGameInstance Game;
	const FString Profile=TEXT("beacon"), Scope=TEXT("harbour"), Issuer=TEXT("ada");
	if (!TestTrue(TEXT("Open Gameplay Sandbox"),UESGBlueprint::OpenGameplaySandbox(Game.Get(),Profile))) return false;
	auto Session=UESQLSubsystem::FindOpenSession(Game.Get(),Profile);
	if (!Session) return false;
	auto Drain=[&]()
	{
		const double Until=FPlatformTime::Seconds() + 60;
		while (Session->NumPending() && FPlatformTime::Seconds()<Until)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		return TestEqual(TEXT("Blueprint calls drained"), Session->NumPending(),0);
	};

	// The Blueprint node is the sole writer. A receipt-only request cannot
	// compensate for a missed Activate, missing authority or failed submission.
	auto SubmitNode=[&](const FString& Key,const FString& Body,const FString& Expected=FString())
	{
		auto* Node=UESGTransaction::RunGameplayPlan(Game.Get(),Profile,Scope,Issuer,Key,Body,0,-1,false);
		Node->Activate();
		auto Receipt=MakeShared<FESGResult>();
		if (!Drain()) return Receipt;
		FESGRequest Check;
		Check.Scope=Scope;
		Check.Issuer=Issuer;
		Check.Request=Key;
		Check.Input=Body;
		Check.bReceiptOnly=true;
		Submit(Session.ToSharedRef(),MoveTemp(Check),[Receipt](FESGResult R){ *Receipt=MoveTemp(R); });
		Drain();
		TestTrue(Key+TEXT(" receipt ")+Receipt->Reason,Receipt->bTerminal && Receipt->bReplay &&
			Receipt->bAccepted==Expected.IsEmpty() && Receipt->Reason==Expected);
		return Receipt;
	};

	auto CheckLight=[&](int32 Value)
	{
		for (int32 Threshold : {Value,Value+1})
		{
			const FString Condition=FString::Printf(TEXT(R"({"ask":"custom_has_light","version":1,"needed":%d})"),Threshold);
			auto* Node=UESGWatch::AskRule(Game.Get(),Profile,Scope,Issuer,Condition);
			auto Answers=MakeShared<int32>(0);
			Node->OnNativeAnswer.AddLambda([Answers,Threshold,Value](bool Known,bool Pass,int64)
			{
				*Answers += Known && Pass==(Threshold==Value) ? 1 : -100;
			});
			Node->Activate();
			Drain();
			TestEqual(FString::Printf(TEXT("Ask Gameplay Rule, threshold %d"),Threshold),*Answers,1);
		}
	};

	for (const auto& Entry : Arr(*Document,TEXT("rows")))
	{
		if (Entry->Type!=EJson::Object) return false;
		const auto& Row=*Entry->AsObject();
		const FString Key=Str(Row,TEXT("id"));
		const auto* Plan=Obj(Row,TEXT("plan"));
		if (!Id(Key) || !Plan || Str(Row,TEXT("scope"))!=Scope || Str(Row,TEXT("runs_on"))!=TEXT("server")) return false;
		const FString Body=Json(*Plan);
		if (Key==TEXT("question") || Key==TEXT("action"))
			TestTrue(TEXT("No native implementation"),OwnerOf(Str(*Plan,TEXT("name"))).IsEmpty());
		if (Key==TEXT("take"))
		{
			CheckLight(7); // Opening and preflight have not paid.
			SubmitNode(TEXT("douse"),TEXT(R"({"do":"rule_change","key":"light","amount":-1})"));
			SubmitNode(TEXT("stale"),Body,TEXT("stale_build"));
			CheckLight(6);
			SubmitNode(TEXT("relight"),TEXT(R"({"do":"rule_change","key":"light","amount":1})"));
		}
		const auto Receipt=SubmitNode(Key,Body);
		if (!Receipt->bAccepted) return false;
		auto Output=Parse(Receipt->Output);
		if (Key==TEXT("spark")) CheckLight(1);
		if (Key==TEXT("answer"))
		{
			TestEqual(TEXT("Dialogue took the custom question's success path"),Str(*Output,TEXT("outcome")),FString(TEXT("promised")));
			CheckLight(3);
		}
		if (Key==TEXT("credit")) TestEqual(TEXT("Conversation event credited"),Str(*Output,TEXT("status")),FString(TEXT("done")));
		if (Key==TEXT("oil")) CheckLight(7);
		if (Key==TEXT("take"))
		{
			const auto Retry=SubmitNode(Key,Body);
			TestTrue(TEXT("Repeated claim returns the same receipt"),
				Retry->Revision==Receipt->Revision && Retry->Output==Receipt->Output);
			CheckLight(15);
		}
		if (Key==TEXT("balance")) TestEqual(TEXT("All three actions ran once"),Int(*Output,TEXT("value")),int64(15));
	}

	// Validate availability before the chance draw even when rehearsal is off.
	SubmitNode(TEXT("missing"),TEXT(R"({"do":"loot_roll","roll":"bad","seed":17,"defer":true,
		"entries":[{"id":"test","chance":1,"actions":[{"do":"custom_add_light","version":2,"units":8}]}]})"),TEXT("missing_provider"));
	SubmitNode(TEXT("wrong_kind"),TEXT(R"({"do":"loot_roll","roll":"bad","seed":17,"defer":true,
		"entries":[{"id":"test","chance":1,"actions":[{"do":"custom_has_light","version":1,"needed":8}]}]})"),TEXT("missing_provider"));
	SubmitNode(TEXT("wrong_type"),TEXT(R"({"do":"loot_roll","roll":"bad","seed":17,"defer":true,"preflight":true,
		"entries":[{"id":"test","chance":1,"actions":[{"do":"custom_add_light","version":1,"units":"eight"}]}]})"),TEXT("build_unknown"));
	CheckLight(15);
	AddInfo(TEXT("Beacon.json through Blueprint nodes. Light 1, 3, 7, 15. Stale offer and invalid extensions refused."));
	return true;
}
#endif
