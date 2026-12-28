// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGIntentComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGPlan.h"
#include "ESQLSubsystem.h"
#include "ESQLWorld.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLocalIntentTest,"UnrealExtendedSQLGameplay.Rules.ControllerIntent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGLocalIntentTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	FESQLProfile Profile;
	Profile.Path = FPaths::Combine(FPlatformProcess::UserTempDir(),TEXT("ESG-") + FGuid::NewGuid().ToString()+TEXT(".db"));
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	FESQLWorldPlan Plan;
	Profile.Id = Plan.ProfileId = TEXT("intent");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = ESG::Schema();
	const FString Original = Profile.Path;
	FESQLUpgradeReport Report;
	TSharedPtr<FESQLSession> Db;
	ON_SCOPE_EXIT
	{
		if (Db) Db->Close();
		for (const auto& Path : {Original,FString(Profile.Path)})
			for (const auto End : {TEXT(""),TEXT("-shm"),TEXT("-wal"),TEXT(".proof")}) IFileManager::Get().Delete(*(Path+End));
	};
	const auto Prepared = FESQLWorld::Prepare(Plan,{},Profile.Path,Report);
	if (!TestTrue(TEXT("managed gameplay schema ")+Prepared.Message,Prepared.IsSuccess()) ||
		!TestTrue(TEXT("managed session"),Owner && Owner->OpenSession(Profile,Db).IsSuccess())) return false;
	auto Drain = [&](){
		const double Deadline=FPlatformTime::Seconds()+60;
		while (Db->NumPending() && FPlatformTime::Seconds()<Deadline)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		TestEqual(TEXT("session drained"),Db->NumPending(),0);
	};
	auto* World = Game.GetWorld();
	World->InitializeActorsForPlay(FURL());
	auto* Player = World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("controller"),Player)) return false;
	auto* Channel = NewObject<UESGIntentComponent>(Player);
	Channel->RegisterComponent();
	TArray<FESGReceipt> Replies;
	Channel->OnNativeReceipt.AddLambda([&](FGuid, const FESGReceipt& R){ Replies.Add(R); });
	ON_SCOPE_EXIT { Channel->OnNativeReceipt.Clear(); Channel->NativePolicy.Unbind(); Channel->NativePublicAction.Unbind(); };
	FESGIntent Request;
	Request.Verb = TEXT("claim");
	Request.Target = TEXT("badge");
	Request.RequestId = FGuid::NewGuid();
	TestFalse(TEXT("unauthenticated"),Channel->SendGameplayIntent(Request));
	if (!TestTrue(TEXT("managed binding"),Channel->BindGameplayPlayer(Profile.Id,TEXT("camp"),TEXT("ada")))) return false;
	TestTrue(TEXT("request received"),Channel->SendGameplayIntent(Request));
	Drain();
	if (!TestTrue(TEXT("private by default"),Replies.Num()==1 && !Replies[0].Accepted && Replies[0].Reason==TEXT("refused"))) return false;
	int32 Invoked = 0;
	Channel->NativePolicy.BindLambda([&](const FString& Actor,const FString& Scope,const FESGIntent& Offer)->FString
	{
		++Invoked;
		if (Actor!=TEXT("ada") || Scope!=TEXT("camp") || Offer.Target!=TEXT("badge") || Offer.Verb!=TEXT("claim")) return {};
		return TEXT(R"({"when":{"ask":"rule_read","key":"badges","is":0},"do":[
			{"do":"rule_change","key":"badges","amount":1},{"do":"rule_change","key":"visits","amount":1}]})");
	});
	Request.RequestId = FGuid::NewGuid();
	TestTrue(TEXT("authenticated"),Channel->SendGameplayIntent(Request));
	TestFalse(TEXT("button disabled until answer"),Channel->SendGameplayIntent(Request));
	Drain();
	TestTrue(TEXT("retry"),Channel->SendGameplayIntent(Request));
	Drain();
	TestTrue(TEXT("one grant, private output omitted"),Replies.Num()==3 && Replies[1].Accepted && Replies[1].Revision==1 &&
		Replies[1].Output.IsEmpty() && Replies[2].Replay && Replies[2].Accepted && Invoked==1);
	Channel->NativePolicy.BindLambda([](const FString&, const FString&, const FESGIntent&) -> FString
	{
		return TEXT(R"({"do":[{"do":"rule_change","key":"badges","amount":1},{"do":"rule_change","key":"badges","amount":-3}]})");
	});
	Request.Verb = TEXT("spend");
	Request.RequestId = FGuid::NewGuid();
	Request.OfferedRevision = 1;
	TestTrue(TEXT("multi-action denial"), Channel->SendGameplayIntent(Request));
	Drain();
	TestTrue(TEXT("denied step stays private"), Replies.Num()==4 && Replies.Last().Terminal && !Replies.Last().Accepted &&
		!Replies.Last().HasFailedStep && Replies.Last().Reason==TEXT("refused"));
	Channel->NativePublicAction.BindLambda([](const FESGIntent& Offer, const FString& Why, int32 Step)
	{
		return Offer.Verb==TEXT("spend") && Why==TEXT("insufficient") && Step==2 ? 0 : INDEX_NONE;
	});
	TestTrue(TEXT("approved replay"), Channel->SendGameplayIntent(Request));
	Drain();
	TestTrue(TEXT("composite maps to first public action"), Replies.Num()==5 && Replies.Last().Replay &&
		Replies.Last().HasFailedStep && Replies.Last().FailedStep==0 && Replies.Last().Output.IsEmpty());
	Channel->NativePublicAction.Unbind();
	TestTrue(TEXT("withdraw disclosure"), Channel->SendGameplayIntent(Request));
	Drain();
	TestTrue(TEXT("same receipt redacted again"), Replies.Num()==6 && Replies.Last().Replay && !Replies.Last().HasFailedStep);
	int32 Revocations = 0;
	Channel->OnNativeBinding.AddLambda([&](bool bBound)
	{
		if (!bBound)
		{
			++Revocations;
			TestFalse(TEXT("notification observes applied revocation"), Channel->SendGameplayIntent(Request));
		}
	});
	Channel->BindGameplayPlayer(Profile.Id,TEXT("camp"),{});
	Channel->OnNativeBinding.Clear();
	TestEqual(TEXT("one local revocation"), Revocations, 1);
	TestFalse(TEXT("revocation"),Channel->SendGameplayIntent(Request));

	// Drop the successful payment answer at the receiving application. Invalidate both
	// previous offers and prune any private detail before the new login.
	if (!Channel->BindGameplayPlayer(Profile.Id,TEXT("camp"),TEXT("ada"))) return false;
	const auto Rejected = Request;
	Request.RequestId = FGuid::NewGuid();
	Channel->NativePolicy.BindLambda([](const FString&,const FString&,const FESGIntent&) -> FString
	{
		return TEXT(R"({"do":"rule_change","key":"badges","amount":-1})");
	});
	Channel->OnNativeReceipt.Clear();
	TestTrue(TEXT("persist the original request"),Channel->PinGameplayIntent(Request));
	TestTrue(TEXT("spend with lost acknowledgement"),Channel->SendGameplayIntent(Request));
	Drain();
	Channel->BindGameplayPlayer(Profile.Id,TEXT("camp"),{});
	auto Prune = [&](const FString& Issuer,FGuid Id,bool bExpected)
	{
		int32 Calls=0;
		ESG::PruneGuestReceipt(Db.ToSharedRef(),TEXT("camp"),Issuer,Id,[&](FESQLResult Result)
		{
			++Calls;
			TestTrue(TEXT("prune checked receipt ") + Result.Message,Result.IsSuccess()==bExpected);
		});
		Drain();
		TestEqual(TEXT("one retention result"),Calls,1);
	};
	Prune(TEXT(""),Request.RequestId,false);
	Prune(TEXT("bob"),Request.RequestId,false);
	Prune(TEXT("ada"),Request.RequestId,true);
	Prune(TEXT("ada"),Rejected.RequestId,true);
	Prune(TEXT("ada"),Rejected.RequestId,true);
	Db.Reset();
	FString Error;
	if (!TestTrue(TEXT("close authority"),Owner->CloseProfile(Profile.Id,Error))) return false;
	// Publish an additive v2 module into a fresh candidate. Keep v1 and the same
	// managed identity while recovering the pruned payment after the upgrade.
	auto& Next=Plan.Releases.AddDefaulted_GetRef();
	Next.Version=2;
	Next.Schema=ESG::Schema()+TEXT("CREATE TABLE badge_label(id TEXT PRIMARY KEY, label TEXT NOT NULL) STRICT, WITHOUT ROWID;");
	Profile.Path=Original+TEXT(".v2.db");
	const auto Migrated=FESQLWorld::Prepare(Plan,Original,Profile.Path,Report);
	if (!TestTrue(TEXT("upgrade the sample from v1 to v2 ")+Migrated.Message,Migrated.IsSuccess() &&
		Report.SourceVersion==1 && Report.Version==2 && IFileManager::Get().FileExists(*Original)) ||
		!TestTrue(TEXT("reopen retained outcomes"),Owner->OpenSession(Profile,Db).IsSuccess())) return false;
	TestFalse(TEXT("unbound after restart"),Channel->SendGameplayIntent(Request));
	if (!TestTrue(TEXT("reauthenticate"),Channel->BindGameplayPlayer(Profile.Id,TEXT("camp"),TEXT("ada")))) return false;
	Channel->OnNativeReceipt.AddLambda([&](FGuid,const FESGReceipt& Receipt){ Replies.Add(Receipt); });
	Channel->NativePolicy.BindLambda([this](const FString&,const FString&,const FESGIntent&) -> FString
	{
		AddError(TEXT("rebuilt a pruned intent"));
		return {};
	});
	Channel->NativePublicAction.BindLambda([this](const FESGIntent&,const FString&,int32)
	{
		AddError(TEXT("private action requested after pruning"));
		return 0;
	});
	const int32 Prior=Replies.Num();
	if (!TestTrue(TEXT("recover payment"),Channel->SendGameplayIntent(Request))) return false;
	Drain();
	TestTrue(TEXT("one successful disposition after restart"),Replies.Num()==Prior+1 && Replies.Last().Replay &&
		Replies.Last().Accepted && Replies.Last().Revision==2 && Replies.Last().Output.IsEmpty());
	TestTrue(TEXT("recover refusal"),Channel->SendGameplayIntent(Rejected));
	Drain();
	TestTrue(TEXT("pruned failure never exposes its original reason or index"),Replies.Num()==Prior+2 &&
		Replies.Last().Replay && !Replies.Last().Accepted && !Replies.Last().HasFailedStep && Replies.Last().Reason==TEXT("refused"));
	++Request.Selection;
	TestTrue(TEXT("conflicting recovery request"),Channel->SendGameplayIntent(Request));
	Drain();
	TestTrue(TEXT("input remains fenced"),Replies.Num()==Prior+3 && !Replies.Last().Accepted && !Replies.Last().Replay);
	FESQLStatement Count;
	Count.Sql=TEXT("SELECT amount FROM rule_fact WHERE scope='camp' AND owner='ada' AND fact IN ('badges','visits') ORDER BY fact");
	auto Remaining=MakeShared<FESQLResult>();
	Db->Read(MoveTemp(Count),[Remaining](FESQLResult Answer){ *Remaining=MoveTemp(Answer); });
	Drain();
	TestTrue(TEXT("one debit and one grant"),Remaining->Rows.Num()==2 && Remaining->Rows[0][0].IntegerValue==0 && Remaining->Rows[1][0].IntegerValue==1);
	return true;
}
#endif
