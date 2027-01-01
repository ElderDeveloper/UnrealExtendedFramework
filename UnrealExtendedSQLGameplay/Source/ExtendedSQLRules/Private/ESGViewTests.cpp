// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGIntentComponent.h"
#include "ESGLiveValues.h"
#include "ESGRulesSteps.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGPlan.h"
#include "ESGWorldFixture.h"
#include "ESQLSubsystem.h"
#include "ESQLWorld.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Testing/EFTestHelpers.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "ESGMessages.h"
#include "ESGCommitEvents.h"
#include "Messages/EFMessageCatalog.h"
#include "ESGSQLFixture.h"
#endif
#include "TimerManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGViewChangesTest, "UnrealExtendedSQLGameplay.Rules.ViewChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGViewChangesTest::RunTest(const FString&)
{
	using namespace ESG;
	const auto Before = Parse(TEXT(R"({"gold":3,"bag":{"ore":{"count":2,"slot":1},"gem":{"count":1}},"tags":["a","b"],"old":true})"));
	const auto After = Parse(TEXT(R"({"gold":3,"bag":{"ore":{"count":5,"slot":1},"rope":{"count":1}},"tags":["b"]})"));
	const auto Changes = ViewChanges(*Before,*After);
	TestEqual(TEXT("Only what changed travels"),SortedJson(*Parse(TEXT(R"({"bag":{"ore":{"count":5},"rope":{"count":1}},"tags":["b"]})"))),SortedJson(*Changes));
	TestTrue(TEXT("A field that went is a null"),Changes->HasField(TEXT("old")) && Changes->TryGetField(TEXT("old"))->IsNull());
	auto Client = MakeShared<FJsonObject>(*Before);
	ApplyViewChanges(*Client,*Changes);
	TestEqual(TEXT("The client ends with the same view"),SortedJson(*Client),SortedJson(*After));
	TestEqual(TEXT("The earlier view stays as it was"),Int(*Obj(*Obj(*Before,TEXT("bag")),TEXT("ore")),TEXT("count")),int64(2));
	TestEqual(TEXT("Equal questions"),QuestionKey(TEXT(R"({"owner":"ada","ask":"rule_facts_view"})")),QuestionKey(TEXT(R"({ "ask":"rule_facts_view", "owner":"ada" })")));
	TestTrue(TEXT("A client may open a view"),IsView(TEXT(R"({"ask":"rule_facts_view","owner":"ada"})")));
	for (const TCHAR* Bad : {TEXT(R"({"ask":"rule_read","key":"gold"})"),TEXT(R"({"ask":"rule_facts_view","owner":7})"),TEXT(R"({"ask":"rule_facts_view","sql":"x"})"),
		TEXT(R"({"ask":"rule_change","amount":1})"),TEXT(R"({"ask":"rule_group_view"})"),TEXT("[]"),TEXT("")})
		TestFalse(FString(TEXT("Not for a client: ")) + Bad,IsView(Bad));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGRuleViewsTest, "UnrealExtendedSQLGameplay.Rules.Views",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGRuleViewsTest::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":[
		{"do":"rule_fact_define","key":"gold","revision":0,"visible":"holder"},{"do":"rule_fact_define","key":"fame","revision":0,"visible":"all","default":1},
		{"do":"rule_fact_define","key":"motto","revision":0,"type":"text","visible":"all"},{"do":"rule_fact_define","key":"suspicion","revision":0,"visible":"host"},
		{"do":"rule_change","key":"gold","amount":7},{"do":"rule_change","key":"fame","amount":4,"max":9},{"do":"rule_word","key":"motto","value":"onward"},
		{"do":"rule_change","key":"suspicion","amount":3},{"do":"rule_change","key":"undeclared","amount":3},
		{"do":"rule_setting","key":"tax","revision":0,"default":5,"public":true},{"do":"rule_setting","key":"secret_tax","revision":0,"default":9},
		{"do":"rule_group_define","group":"crew","revision":0,"roles":["captain"]},{"do":"rule_group","group":"crew","member":"alice","joined":true,"role":"captain"},
		{"do":"rule_group","group":"crew","member":"bo","joined":true},
		{"do":"rule_schedule","job":"dig","duration":50,"actions":[{"do":"rule_change","key":"ore","amount":1}]},
		{"do":"rule_register_event","type":"sale","version":1,"producer":"rules","unit":"coin","subject_kind":"item","credit":"actor","fields":{},"visible":"holder"},
		{"do":"rule_note","type":"sale","version":1,"occurrence":"s1","ordinal":0,"quantity":3,"delta":30,"subject":"sword","payload":{}},
		{"do":"rule_quote","quote":"swap","revision":0,"expires":100,"parties":["alice","bo"],"terms":{"alice":{"ore":2}},"settle":[{"do":"rule_change","key":"done","amount":1}]}]})"),1);
	auto See = [&](const TCHAR* Who, const TCHAR* Question, const TCHAR* Expected)
	{
		const auto Seen = Look(*T.State,TEXT("test_world"),Who,*Parse(Question),2);
		TestEqual(FString(Who) + TEXT(" ") + Question,Seen ? SortedJson(*Seen) : FString(TEXT("nothing")),FString(Expected));
	};
	See(TEXT("alice"),TEXT(R"({"ask":"rule_facts_view"})"),TEXT(R"({"facts":{"fame":5,"gold":7,"motto":"onward"},"owner":"alice"})"));
	See(TEXT("bo"),TEXT(R"({"ask":"rule_facts_view","owner":"alice"})"),TEXT(R"({"facts":{"fame":5,"motto":"onward"},"owner":"alice"})"));
	See(TEXT("bo"),TEXT(R"({"ask":"rule_facts_view"})"),TEXT(R"({"facts":{"fame":1,"gold":0,"motto":""},"owner":"bo"})"));
	See(TEXT("bo"),TEXT(R"({"ask":"rule_settings_view"})"),TEXT(R"({"settings":{"tax":5}})"));
	See(TEXT("bo"),TEXT(R"({"ask":"rule_group_view","group":"crew"})"),TEXT(R"({"capacity":1024,"member":true,"members":{"alice":"captain","bo":""}})"));
	See(TEXT("eve"),TEXT(R"({"ask":"rule_group_view","group":"crew"})"),TEXT("nothing"));
	See(TEXT("eve"),TEXT(R"({"ask":"rule_group_view","group":"unknown"})"),TEXT("nothing"));
	See(TEXT("alice"),TEXT(R"({"ask":"rule_jobs_view"})"),TEXT(R"({"jobs":{"dig":{"clock":"world","due":51,"generation":1,"line":"world","status":"running","units":1}}})"));
	See(TEXT("bo"),TEXT(R"({"ask":"rule_jobs_view"})"),TEXT(R"({"jobs":{}})"));
	See(TEXT("alice"),TEXT(R"({"ask":"rule_totals_view","type":"sale"})"),TEXT(R"({"events":1,"quantity":3,"signed":30,"subjects":{"sword":{"events":1,"quantity":3,"signed":30}}})"));
	See(TEXT("bo"),TEXT(R"({"ask":"rule_offers_view"})"),TEXT(R"({"offers":{"swap":{"consent":{"alice":false,"bo":false},"expires":100,"revision":1,"terms":{"alice":{"ore":2}}}}})"));
	See(TEXT("eve"),TEXT(R"({"ask":"rule_offers_view"})"),TEXT(R"({"offers":{}})"));
	// The same privacy holds for single questions inside a condition that a viewer was allowed to ask.
	See(TEXT("eve"),TEXT(R"({"ask":"rule_line","job":"dig"})"),TEXT("nothing"));
	See(TEXT("eve"),TEXT(R"({"ask":"rule_members","group":"crew","member":"bo"})"),TEXT("nothing"));
	See(TEXT("eve"),TEXT(R"({"ask":"rule_count","event":"fact_changed"})"),TEXT("nothing"));
	See(TEXT("bo"),TEXT(R"({"ask":"rule_read","owner":"alice","key":"suspicion"})"),TEXT("nothing"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTypedStepsTest, "UnrealExtendedSQLGameplay.Rules.TypedSteps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTypedStepsTest::RunTest(const FString&)
{
	using S = UESGSteps;
	using R = UESGRulesSteps;
	FESGRuleChangeArgs Pay;
	Pay.Amount = -4;
	Pay.Key = TEXT("gold");
	Pay.Owner = TEXT("@buyer");
	FESGRuleChangeArgs Earn = Pay;
	Earn.Amount = 4;
	Earn.Owner.Reset();
	FESGRuleReadArgs Gold;
	Gold.Key = TEXT("gold");
	Gold.Owner = TEXT("@buyer");
	const auto Rich = S::CheckGameplayNumber(R::RuleRead(Gold),EESGCompare::AtLeast,4);
	TestEqual(TEXT("A condition as text"),S::GameplayConditionText(Rich),FString(TEXT(R"({"ask":"rule_read","at_least":4,"key":"gold","owner":"@buyer"})")));
	const FString Plan = S::MakeGameplayPlan({R::RuleChange(Pay),R::RuleChange(Earn)},Rich,{{TEXT("buyer"),TEXT("bo")}});
	ESG::World::FFixture T{*this};
	T.Execute(TEXT(R"({"do":"rule_change","owner":"bo","key":"gold","amount":5})"));
	T.Execute(Plan);
	FESGRuleChangeReply Reply;
	TestTrue(TEXT("Typed answer"),R::ReadRuleChange(ESG::Json(*T.Result),Reply) && Reply.Value == 4 && Reply.HasBefore && Reply.Before == 0 && Reply.Owner == TEXT("alice"));
	TestFalse(TEXT("Not an answer of this operation"),R::ReadRuleChange(TEXT(R"({"count":1})"),Reply));
	T.Execute(Plan,0,TEXT("alice"),TEXT("condition"));
	FESGRuleTriggerArgs Bells;
	Bells.Trigger = TEXT("bells");
	Bells.Event = TEXT("rung");
	Bells.SetHolder = true;
	Bells.Holder = EESGRuleTriggerHolder::Scope;
	Bells.SetCount = true;
	Bells.Count = 2;
	Bells.Actions = {S::GameplayBranch(S::NotGameplayCondition(S::GameplayChance(0)),{R::RuleChange(Earn)},{})};
	T.Execute(S::MakeGameplayPlan({R::RuleTrigger(Bells)},{},{}));
	FESGRuleEmitArgs Ring;
	Ring.Event = TEXT("rung");
	Ring.Fields = UESGDataLibrary::ParseGameplayData(TEXT(R"({"tower":"north"})"));
	T.Execute(S::MakeGameplayPlan({R::RuleEmit(Ring),R::RuleEmit(Ring)},{},{}));
	T.Execute(TEXT(R"({"do":"rule_wake","limit":8})"));
	T.Execute(TEXT(R"({"do":"rule_read","key":"gold"})"));
	TestEqual(TEXT("The typed trigger paid"),ESG::Int(*T.Result,TEXT("value")),int64(8));
	const auto Data = UESGDataLibrary::ParseGameplayData(TEXT(R"({"quests":{"mill":{"progress":3,"done":false,"steps":["grind","carry"]}}})"));
	TestTrue(TEXT("Read by path"),UESGDataLibrary::GetGameplayInteger(Data,TEXT("quests.mill.progress")) == 3 && !UESGDataLibrary::GetGameplayFlag(Data,TEXT("quests.mill.done"),true) &&
		UESGDataLibrary::GetGameplayList(Data,TEXT("quests.mill.steps")).Num() == 2 && UESGDataLibrary::GetGameplayKeys(Data,TEXT("quests")) == TArray<FString>{TEXT("mill")} &&
		UESGDataLibrary::GetGameplayInteger(Data,TEXT("quests.none.progress"),-1) == -1);
	return true;
}

namespace ESG::Tests
{
	/** A managed world in a file and one local player, as a listening host or a single player has it. */
	struct FGuestWorld
	{
		FAutomationTestBase& Test;
		EFTest::FScopedGameInstance Game;
		UESQLSubsystem* Owner = nullptr;
		FESQLProfile Profile;
		FESQLWorldPlan Plan;
		TSharedPtr<FESQLSession> Db;
		UESGIntentComponent* Channel = nullptr;
		TArray<FString> Files;
		TArray<FESGReceipt> Replies;

		explicit FGuestWorld(FAutomationTestBase& In) : Test(In)
		{
			Owner = Game.GetSubsystem<UESQLSubsystem>();
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			SetSessionLimits(Profile.Limits);
			Profile.Tracked = {TEXT("rule_scope")};
			Profile.Id = Plan.ProfileId = TEXT("guest");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = Schema();
		}
		~FGuestWorld()
		{
			if (Channel) { Channel->OnNativeReceipt.Clear(); Channel->OnNativeView.Clear(); Channel->NativePolicy.Unbind(); }
			FString Error;
			if (Db) { Db.Reset(); Owner->CloseProfile(Profile.Id,Error); }
			for (const FString& File : Files)
				for (const auto End : {TEXT(""),TEXT("-shm"),TEXT("-wal"),TEXT(".proof")}) IFileManager::Get().Delete(*(File+End));
		}
		FString NewFile() { return Files.Add_GetRef(FPaths::Combine(FPlatformProcess::UserTempDir(),TEXT("ESG-") + FGuid::NewGuid().ToString() + TEXT(".db"))); }
		bool Open(const FString& File)
		{
			Profile.Path = File;
			const auto Result = Owner->OpenSession(Profile,Db);
			return Test.TestTrue(TEXT("open ") + Result.Message,Result.IsSuccess());
		}
		bool Create()
		{
			FESQLUpgradeReport Report;
			const FString File = NewFile();
			const auto Result = FESQLWorld::Prepare(Plan,{},File,Report);
			if (!Test.TestTrue(TEXT("prepare ") + Result.Message,Result.IsSuccess()) || !Open(File)) return false;
			auto* World = Game.GetWorld();
			World->InitializeActorsForPlay(FURL());
			auto* Player = World->SpawnActor<APlayerController>();
			Channel = NewObject<UESGIntentComponent>(Player);
			Channel->ViewInterval = .02f;
			Channel->RegisterComponent();
			Channel->OnNativeReceipt.AddLambda([this](FGuid, const FESGReceipt& Receipt) { Replies.Add(Receipt); });
			return true;
		}
		/** Pump until the condition holds. The time limit only ends a failed test. */
		bool Until(const TCHAR* What, TFunctionRef<bool()> Done)
		{
			const double End = FPlatformTime::Seconds() + 60;
			while (!Done() && FPlatformTime::Seconds() < End)
			{
				Db->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			return Test.TestTrue(What,Done());
		}
		void Settle() { Until(TEXT("queue is empty"),[&] { return Db->NumPending() == 0; }); }
		/** Look long enough to notice an update that should not come. */
		void Quiet()
		{
			const double End = FPlatformTime::Seconds() + .15;
			while (FPlatformTime::Seconds() < End) { Db->Update(); FPlatformProcess::SleepNoStats(.002f); }
			Settle();
		}
		FESGResult Host(const TCHAR* Body, int64 Now = 0)
		{
			static int32 Serial = 0;
			FESGRequest R;
			R.Scope = TEXT("camp");
			R.Issuer = TEXT("host");
			R.Request = TEXT("host_") + LexToString(++Serial);
			R.Now = Now;
			R.Input = Body;
			FESGResult Out;
			bool bDone = false;
			Submit(Db.ToSharedRef(),MoveTemp(R),[&](FESGResult Result) { Out = MoveTemp(Result); bDone = true; });
			Until(TEXT("host plan"),[&] { return bDone; });
			Test.TestTrue(FString(Body) + TEXT(" ") + Out.Reason,Out.bAccepted);
			return Out;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGGuestViewsTest, "UnrealExtendedSQLGameplay.Rules.GuestViews",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGGuestViewsTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FGuestWorld W(*this);
	if (!W.Create()) return false;
	auto& Channel = *W.Channel;
	W.Host(TEXT(R"({"do":[{"do":"rule_fact_define","key":"gold","revision":0,"visible":"holder"},{"do":"rule_fact_define","key":"doubt","revision":0,"visible":"host"},
		{"do":"rule_change","owner":"ada","key":"gold","amount":5},{"do":"rule_change","owner":"bo","key":"gold","amount":90},{"do":"rule_change","owner":"ada","key":"doubt","amount":2},
		{"do":"rule_fact","owner":"shop","key":"price","value":3}]})"));
	const FString Purse = TEXT(R"({"ask":"rule_facts_view"})"), Price = TEXT(R"({"ask":"rule_read","owner":"shop","key":"price"})");
	int32 Changes = 0;
	Channel.OnNativeView.AddLambda([&](const FString& Question, const FESGView&) { Changes += Question == QuestionKey(Purse); });
	FESGView View;
	auto Gold = [&]() { FESGView Now; return Channel.ReadGameplayView(Purse,Now) && Now.Known ? UESGDataLibrary::GetGameplayInteger(Now.Data,TEXT("facts.gold"),-1) : int64(-1); };
	TestTrue(TEXT("Open before the binding"),Channel.OpenGameplayView(Purse) && Channel.OpenGameplayView(Purse) && !Channel.OpenGameplayView(TEXT("[]")));
	TestFalse(TEXT("Nothing yet"),Channel.ReadGameplayView(Purse,View));
	if (!TestTrue(TEXT("bind"),Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("ada")))) return false;
	if (!W.Until(TEXT("First content"),[&] { return Gold() == 5; })) return false;
	Channel.ReadGameplayView(Purse,View);
	TestTrue(TEXT("Only visible facts of the own person"),View.Version == 1 && UESGDataLibrary::DescribeGameplayData(View.Data) == TEXT(R"({"facts":{"gold":5},"owner":"ada"})"));

	// A question that is not made for clients stays unknown and does not say why. The host may show it.
	TestTrue(TEXT("Any question can be tried"),Channel.OpenGameplayView(Price));
	W.Quiet();
	TestTrue(TEXT("Refused without a reason"),Channel.ReadGameplayView(Price,View) && !View.Known && !View.Data.IsValid());
	Channel.CloseGameplayView(Price);
	TestTrue(TEXT("Shown by the host"),Channel.ShowGameplayView(Price) && Channel.ShowGameplayView(Price));
	W.Until(TEXT("Shown content"),[&] { return Channel.ReadGameplayView(Price,View) && View.Known && UESGDataLibrary::GetGameplayInteger(View.Data,TEXT("value")) == 3; });

	// Somebody else's change moves the scope, not this view.
	const int32 Before = Changes;
	W.Host(TEXT(R"({"do":"rule_change","owner":"bo","key":"gold","amount":-10})"));
	W.Quiet();
	Channel.ReadGameplayView(Purse,View);
	TestTrue(TEXT("No update without a visible change"),Changes == Before && View.Version == 1);

	// A decision follows from the view. An unrelated change between offer and click leaves it alone.
	Channel.NativePolicy.BindLambda([](const FString& Player, const FString&, const FESGIntent& Intent) -> FString
	{
		return Intent.Verb == TEXT("buy") ? TEXT(R"({"do":[{"do":"rule_change","key":"gold","amount":-3},{"do":"rule_change","key":"lamp","amount":1}]})") : FString();
	});
	FESGIntent Buy;
	Buy.Verb = TEXT("buy");
	Buy.Target = TEXT("lamp");
	Buy.View = Purse;
	Buy.OfferedRevision = View.Offer;
	Buy.RequestId = FGuid::NewGuid();
	W.Host(TEXT(R"({"do":"rule_change","owner":"bo","key":"gold","amount":1})"));
	TestTrue(TEXT("send"),Channel.SendGameplayIntent(Buy));
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 1; });
	if (!TestTrue(TEXT("Bought despite an unrelated change ") + W.Replies.Last().Reason,W.Replies.Last().Accepted)) return false;
	W.Until(TEXT("The purse follows"),[&] { return Gold() == 2; });
	Channel.ReadGameplayView(Purse,View);
	TestEqual(TEXT("One new version"),View.Version,int64(2));
	auto Second = Buy;
	Second.RequestId = FGuid::NewGuid();
	Channel.SendGameplayIntent(Second);
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 2; });
	TestTrue(TEXT("The offer it follows from is gone"),!W.Replies.Last().Accepted && W.Replies.Last().Terminal && W.Replies.Last().Reason == TEXT("stale_offer"));
	TestTrue(TEXT("Nothing private came along"),W.Replies[0].Output.IsEmpty() && W.Replies[1].Output.IsEmpty() && W.Replies[1].Where.IsEmpty());
	// The host decides which values belong into the message. They come with every repeated answer.
	Channel.NativePublicValues.BindLambda([](const FESGIntent& Intent, const FESGReceipt& Private)
	{
		return Private.Accepted ? FString::Printf(TEXT(R"({"lamps":%lld})"),Int(*Parse(Private.Output),TEXT("value"))) : FString(TEXT("no object"));
	});
	Channel.SendGameplayIntent(Buy);
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 3; });
	TestTrue(TEXT("The first decision keeps its answer"),W.Replies.Last().Accepted && W.Replies.Last().Replay);
	TestEqual(TEXT("With the approved values"),W.Replies.Last().Output,FString(TEXT(R"({"lamps":1})")));
	AddExpectedMessagePlain(TEXT("The public values of buy are no JSON object"),ELogVerbosity::Warning,EAutomationExpectedMessageFlags::Contains,1);
	Channel.SendGameplayIntent(Second);
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 4; });
	TestTrue(TEXT("Anything else stays on the host"),!W.Replies.Last().Accepted && W.Replies.Last().Output.IsEmpty());
	Channel.NativePublicValues.Unbind();

	// The window is opened anew and counts from one again. A decision from the old content is still recognised, and one
	// that the client makes on what it sees now passes, also when the window is closed before the host reads it.
	auto Late = Buy;
	Late.RequestId = FGuid::NewGuid();
	Channel.CloseGameplayView(Purse);
	W.Host(TEXT(R"({"do":"rule_change","owner":"ada","key":"gold","amount":50})"));
	Channel.OpenGameplayView(Purse);
	W.Until(TEXT("Opened again"),[&] { return Gold() == 52; });
	Channel.ReadGameplayView(Purse,View);
	TestEqual(TEXT("Counts anew"),View.Version,int64(1));
	Channel.SendGameplayIntent(Late);
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 5; });
	TestEqual(TEXT("Decided on content that is gone"),W.Replies.Last().Reason,FString(TEXT("stale_offer")));
	auto Quick = Buy;
	Quick.RequestId = FGuid::NewGuid();
	Quick.OfferedRevision = 0;
	Channel.SendGameplayIntent(Quick);
	Channel.CloseGameplayView(Purse);
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 6; });
	TestTrue(TEXT("Decided on what the window showed ") + W.Replies.Last().Reason,W.Replies.Last().Accepted);
	Channel.OpenGameplayView(Purse);
	W.Until(TEXT("Opened once more"),[&] { return Gold() == 49; });

	// Another player at the same connection sees nothing of the first one, not even for a moment.
	TArray<FString> Seen;
	Channel.OnNativeView.AddLambda([&](const FString&, const FESGView& Now) { Seen.Add(Now.Known ? UESGDataLibrary::DescribeGameplayData(Now.Data) : FString(TEXT("unknown"))); });
	Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("bo"));
	W.Until(TEXT("The new player's purse"),[&] { return Gold() == 81; });
	for (const FString& Line : Seen) TestFalse(TEXT("Nothing of ada ") + Line,Line.Contains(TEXT("ada")));
	TestFalse(TEXT("The host's view ended with the binding"),Channel.ReadGameplayView(Price,View));
	Channel.CloseGameplayView(Purse);
	const int32 Closed = Changes;
	W.Host(TEXT(R"({"do":"rule_change","owner":"bo","key":"gold","amount":1})"));
	W.Quiet();
	TestTrue(TEXT("Closed"),Changes == Closed && !Channel.ReadGameplayView(Purse,View));
	return true;
}

namespace ESG::Tests
{
	/** The shop opens at five seconds. Nothing in the declaration says that the answer depends on the clock. */
	static bool ShowHours(FESGContext& C, const FJsonObject&)
	{
		FESGContext Host;
		Host.Root = C.Root;
		Host.Scope = C.Scope;
		Host.Issuer = C.Issuer;
		Host.Now = C.Now;
		FJsonObject Test;
		Test.SetObjectField(TEXT("when"),Parse(TEXT(R"({"ask":"rule_now","at_least":5000})")));
		if (!Host.Run(TEXT("rule_evaluate"),Test)) return C.Fail(Host.Error);
		C.bLiveQuestion |= Host.bLiveQuestion;
		C.Output->SetBoolField(TEXT("open"),Str(*Host.Output,TEXT("answer")) == TEXT("true"));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTimedViewTest, "UnrealExtendedSQLGameplay.Rules.TimedView",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTimedViewTest::RunTest(const FString&)
{
	using namespace ESG;
	FESGContext::Register(TEXT("probe_shop"),TEXT("probe_hours"),&Tests::ShowHours,TEXT("view > open:bool"));
	ON_SCOPE_EXIT { FESGContext::Unregister(TEXT("probe_shop")); };
	Tests::FGuestWorld W(*this);
	if (!W.Create()) return false;
	auto& Channel = *W.Channel;
	W.Host(TEXT(R"({"do":"rule_change","key":"gold","amount":1})"),1000);
	const FString Hours = TEXT(R"({"ask":"probe_hours"})");
	FESGView View;
	auto Open = [&] { return Channel.ReadGameplayView(Hours,View) && View.Known && Bool(*View.Data.Object,TEXT("open")); };
	Channel.OpenGameplayView(Hours);
	if (!TestTrue(TEXT("bind"),Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("ada")))) return false;
	W.Until(TEXT("Closed at first"),[&] { return Channel.ReadGameplayView(Hours,View) && View.Known && !Open(); });
	const int64 Revision = W.Db->GetRevision();
	W.Db->SetWorldTimeUs(6000000);
	W.Until(TEXT("Opens by the clock alone"),[&] { return Open(); });
	TestTrue(TEXT("Without a commit"),W.Db->GetRevision() == Revision && View.Version == 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTimelineTest, "UnrealExtendedSQLGameplay.Rules.RestoredTwice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTimelineTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FGuestWorld W(*this);
	if (!W.Create()) return false;
	W.Host(TEXT(R"({"do":"rule_change","owner":"ada","key":"gold","amount":5})"));
	const FString Source = W.Profile.Path;
	FString Error;
	W.Db.Reset();
	if (!TestTrue(TEXT("close"),W.Owner->CloseProfile(W.Profile.Id,Error))) return false;
	FESQLUpgradeReport First, Second;
	const FString A = W.NewFile(), B = W.NewFile();
	if (!TestTrue(TEXT("restore twice"),FESQLWorld::Prepare(W.Plan,Source,A,First,true).IsSuccess() && FESQLWorld::Prepare(W.Plan,Source,B,Second,true).IsSuccess())) return false;
	TestTrue(TEXT("World and epoch are the same"),First.WorldId == Second.WorldId && First.Epoch == Second.Epoch);
	auto& Channel = *W.Channel;
	Channel.NativePolicy.BindLambda([](const FString&, const FString&, const FESGIntent&) -> FString { return TEXT(R"({"do":"rule_change","key":"gold","amount":-5})"); });
	FESGIntent Pay;
	Pay.Verb = TEXT("pay");
	Pay.Target = TEXT("inn");
	Pay.OfferedRevision = 1;
	Pay.RequestId = FGuid::NewGuid();
	if (!W.Open(A) || !TestTrue(TEXT("bind"),Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("ada")))) return false;
	W.Settle();
	if (!TestTrue(TEXT("Pinned in the first restore"),Channel.PinGameplayIntent(Pay) && Pay.Timeline.IsValid())) return false;
	Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),{});
	W.Db.Reset();
	W.Owner->CloseProfile(W.Profile.Id,Error);
	if (!W.Open(B) || !TestTrue(TEXT("bind"),Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("ada")))) return false;
	W.Settle();
	const auto Ticket = Pay;
	TestTrue(TEXT("The ticket fits by world and epoch"),Channel.SendGameplayIntent(Ticket));
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 1; });
	TestTrue(TEXT("It is only looked up, never carried out"),!W.Replies.Last().Accepted && !W.Replies.Last().Terminal && W.Replies.Last().Reason == TEXT("outcome_unknown"));
	const auto Purse = W.Host(TEXT(R"({"do":"rule_read","owner":"ada","key":"gold"})"));
	TestEqual(TEXT("Nothing was paid"),Int(*Parse(Purse.Output),TEXT("value")),int64(5));
	Pay.OfferedRevision = Purse.Revision;
	Pay.Timeline.Invalidate();
	Pay.WorldId.Invalidate();
	Pay.Epoch = 0;
	Pay.RequestId = FGuid::NewGuid();
	Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("ada"));
	W.Settle();
	TestTrue(TEXT("A new decision works"),Channel.SendGameplayIntent(Pay));
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 2; });
	TestTrue(TEXT("Paid once ") + W.Replies.Last().Reason,W.Replies.Last().Accepted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGTicketTest, "UnrealExtendedSQLGameplay.Rules.Tickets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGTicketTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FGuestWorld W(*this);
	if (!W.Create()) return false;
	auto& Channel = *W.Channel;
	const int64 Start = W.Host(TEXT(R"({"do":"rule_change","owner":"ada","key":"gold","amount":5})")).Revision;
	auto Gold = [&] { return Int(*Parse(W.Host(TEXT(R"({"do":"rule_read","owner":"ada","key":"gold"})")).Output),TEXT("value")); };
	auto Decide = [](const TCHAR* Verb, int64 Revision)
	{
		FESGIntent Intent;
		Intent.Verb = Verb;
		Intent.Target = TEXT("inn");
		Intent.OfferedRevision = Revision;
		Intent.RequestId = FGuid::NewGuid();
		return Intent;
	};
	// A row may be nested 64 levels deep, and so may a plan. The job around this step adds the one that is too much.
	FString Deep = TEXT("1");
	for (int32 I = 0; I < 61; ++I) Deep = TEXT("[") + Deep + TEXT("]");
	const FString Large = FString::Printf(TEXT(R"({"do":"rule_schedule","job":"x","duration":5,"actions":[{"do":"rule_emit","event":"e","d":%s}]})"),*Deep);
	Channel.NativePolicy.BindLambda([Large](const FString&, const FString&, const FESGIntent& Intent) -> FString
	{
		return Intent.Verb == TEXT("fill") ? Large : FString(TEXT(R"({"do":"rule_change","key":"gold","amount":-1})"));
	});

	// Exercise the host's immediate binding. A bare controller in a test
	// world has no local player, so newer engines otherwise wait for the
	// timeline as they would for a remote client.
	CastChecked<APlayerController>(Channel.GetOwner())->SetAsLocalPlayerController();
	FESGIntent Pay = Decide(TEXT("pay"),Start);
	bool bSawBinding = false, bPinned = false;
	const auto Listener = Channel.OnNativeBinding.AddLambda([&](bool bBound)
	{
		if (!bBound) return;
		bSawBinding = true;
		FESGIntent Early = Pay;
		bPinned = Channel.PinGameplayIntent(Early);
	});
	const bool bBound = Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("ada"));
	Channel.OnNativeBinding.Remove(Listener);
	if (!TestTrue(TEXT("bind"),bBound) || !TestTrue(TEXT("Local binding arrives before the timeline"),bSawBinding)) return false;
	TestFalse(TEXT("No ticket without the mark"),bPinned);
	W.Settle();
	TestTrue(TEXT("A moment later it is complete"),Channel.PinGameplayIntent(Pay) && Pay.Timeline.IsValid());

	// The player is bound anew while the decision is on its way. Nobody has decided, so the ticket stays good.
	TestTrue(TEXT("sent"),Channel.SendGameplayIntent(Pay));
	Channel.BindGameplayPlayer(W.Profile.Id,TEXT("camp"),TEXT("ada"));
	W.Settle();
	TestTrue(TEXT("Nobody has answered"),W.Replies.IsEmpty());
	TestTrue(TEXT("The same ticket again"),Channel.SendGameplayIntent(Pay));
	W.Until(TEXT("answered"),[&] { return W.Replies.Num() == 1; });
	TestTrue(TEXT("Carried out once ") + W.Replies.Last().Reason,W.Replies.Last().Accepted && !W.Replies.Last().Replay && Gold() == 4);

	// A decision that no scope can hold is given up after some tries. The next one has nothing to do with it.
	W.Replies.Reset();
	const int64 Now = W.Host(TEXT(R"({"do":"rule_read","key":"gold"})")).Revision;
	TestTrue(TEXT("both wait in line"),Channel.QueueGameplayIntent(Decide(TEXT("fill"),Now)) && Channel.QueueGameplayIntent(Decide(TEXT("pay"),Now)));
	auto& Timers = Channel.GetWorld()->GetTimerManager();
	W.Until(TEXT("Both are answered for good"),[&]
	{
		++GFrameCounter;
		Timers.Tick(1.f);
		return W.Replies.Num() > 1 && W.Replies.Last().Accepted;
	});
	TestTrue(TEXT("The first one was tried again before it was refused"),W.Replies.Num() == 9 && W.Replies[0].Reason == TEXT("unavailable") && !W.Replies[0].Terminal &&
		W.Replies[7].Terminal && !W.Replies[7].Accepted);
	TestEqual(TEXT("The second one was paid"),Gold(),int64(3));
	return true;
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGCommitMessageTest, "UnrealExtendedSQLGameplay.Rules.CommitMessages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGCommitMessageTest::RunTest(const FString&)
{
	if (ESG::OwnerOf(TEXT("item_give")).IsEmpty() || ESG::OwnerOf(TEXT("loot_roll")).IsEmpty())
	{
		AddInfo(TEXT("Requires Items and Loot."));
		return true;
	}
	EFTest::FScopedGameInstance Game, Other;
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Owner || !Bus || !Game.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	ESG::Tests::FSQLFixture Fixture(*this);
	FESQLProfile Memory = Fixture.Profile;
	Memory.Storage = EESQLStorage::Memory;
	Memory.Path.Reset();
	if (!Owner->OpenSession(Memory, Fixture.Db).IsSuccess()) return false;
	TArray<FGameplayTag> Seen;
	int64 ExpectedRevision = 1;
	auto Listener = Bus->RegisterListener<FESGCommitMessage>(FGameplayTag::RequestGameplayTag(TEXT("Extended.SQLGameplay")),
		[&](FGameplayTag Channel, const FESGCommitMessage& Message)
		{
			Seen.Add(Channel);
			TestTrue(TEXT("Committed scope, profile and revision only"), Message.ProfileId == Fixture.Profile.Id &&
				Message.Scope == TEXT("test_world") && Message.Revision == ExpectedRevision);
		}, EEFMessageMatch::PartialMatch);
	ON_SCOPE_EXIT
	{
		Listener.Unregister();
		Owner->CloseSession(Fixture.Profile.Id);
		Fixture.Db.Reset();
	};
	FESGRequest Request;
	Request.Scope = TEXT("test_world");
	Request.Issuer = TEXT("host");
	Request.Request = TEXT("grant");
	Request.MessageContext = Other.Get(); // A managed session cannot be redirected by a caller.
	Request.Input = TEXT(R"({"do":[
		{"do":"item_define","item":"gem","max_stack":5},
		{"do":"item_container_add","container":"bag","owner":"host","slots":4},
		{"do":"loot_roll","roll":"gift","seed":42,"entries":[{"id":"gem","chance":1,
		"actions":[{"do":"item_give","item":"gem","to":"bag","stack":"prize","count":1}]}]}]})");
	Request.bPreview = true;
	Request.bExplain = true;
	TestTrue(TEXT("An explained preview does not publish"), Fixture.Run(Request).bAccepted && Seen.IsEmpty());
	Request.bPreview = Request.bExplain = false;
	const auto First = Fixture.Run(Request);
	TestTrue(TEXT("One grant per category without an inspector"), First.bAccepted && !First.bReplay &&
		Seen == TArray<FGameplayTag>{ESGMessages::RewardCommitted, ESGMessages::InventoryChanged});
	TestTrue(TEXT("Replay does not publish"), Fixture.Run(Request).bReplay && Seen.Num() == 2);
	Request.bReceiptOnly = true;
	TestTrue(TEXT("A lookup does not publish"), Fixture.Run(Request).bReplay && Seen.Num() == 2);
	Request.bReceiptOnly = false;
	Request.Request = TEXT("refused");
	Request.ExpectedRevision = 0;
	TestTrue(TEXT("A stale revision does not publish"), !Fixture.Run(Request).bAccepted && Seen.Num() == 2);
	if (!ESG::OwnerOf(TEXT("quest_start")).IsEmpty() && !ESG::OwnerOf(TEXT("dialogue_start")).IsEmpty())
	{
		Seen.Reset();
		Request.Request = TEXT("story");
		Request.ExpectedRevision = 1;
		ExpectedRevision = 2;
		Request.Input = TEXT(R"({"do":[
			{"do":"quest_start","quest_id":"freight","run":"one","steps":[{"quest_step_id":"a","event":"cargo","target":2}]},
			{"do":"quest_start","quest_id":"second","run":"two","steps":[{"quest_step_id":"b","event":"cargo","target":3}]},
			{"do":"dialogue_start","session":"road","membership":"ticket","nodes":{"start":{"type":"start","next":"l"},
			"l":{"type":"line","text":"hello","next":"e"},"e":{"type":"end"}}}]})");
		TestTrue(TEXT("One invalidation per domain across multiple changes"), Fixture.Run(Request).bAccepted &&
			Seen == TArray<FGameplayTag>{ESGMessages::QuestChanged, ESGMessages::DialogueChanged});
		TestTrue(TEXT("Replaying story progress cannot invalidate again"), Fixture.Run(Request).bReplay && Seen.Num() == 2);
	}
	return true;
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDomainMessagesTest, "UnrealExtendedSQLGameplay.Rules.DomainMessages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDomainMessagesTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	ESG::Tests::FSQLFixture Fixture(*this);
	auto Memory = Fixture.Profile;
	Memory.Storage = EESQLStorage::Memory;
	Memory.Path.Reset();
	if (!Bus || !Game.GetWorld() || !FESQLSession::Open(Memory, Fixture.Db).IsSuccess()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());

	for (FGameplayTag Channel : TArray<FGameplayTag>{ESGMessages::RulesChanged, ESGMessages::AttributesChanged,
		ESGMessages::EffectsChanged, ESGMessages::ProgressionChanged, ESGMessages::LootChanged, ESGMessages::DynamicActionsChanged,
		ESGMessages::InteractionsChanged, ESGMessages::DirectorChanged, ESGMessages::ScenariosChanged, ESGMessages::SimulationChanged})
	{
		const auto* Contract = EFMessages::Find(Channel.GetTagName());
		TestTrue(Channel.ToString(), Contract && Contract->Owner == TEXT("ExtendedSQLRules") && Contract->bAuthorityOnly &&
			Contract->Accepts(FESGCommitMessage::StaticStruct()) && Contract->AnalyticsFields.IsEmpty());
	}

	TArray<FGameplayTag> Seen;
	int64 Revision = 1;
	auto Listener = Bus->RegisterListener<FESGCommitMessage>(FGameplayTag::RequestGameplayTag(TEXT("Extended.SQLGameplay")),
		[&](FGameplayTag Tag, const FESGCommitMessage& Message)
		{
			Seen.Add(Tag);
			TestTrue(TEXT("Only the committed revision"), Message.ProfileId == Fixture.Profile.Id &&
				Message.Scope == TEXT("test_world") && Message.Revision == Revision);
		}, EEFMessageMatch::PartialMatch);
	ON_SCOPE_EXIT { Listener.Unregister(); };
	FESGRequest R;
	R.Scope = TEXT("test_world");
	R.Request = TEXT("facts");
	R.Issuer = TEXT("private_actor");
	R.MessageContext = Game.Get();
	R.Input = TEXT(R"({"do":[{"do":"rule_change","key":"private_gold","amount":1},
		{"do":"rule_change","key":"private_gold","amount":2},{"do":"rule_emit","event":"private_custom"}]})");
	R.bPreview = R.bExplain = true;
	TestTrue(TEXT("Explained preview remains local"), Fixture.Run(R).bAccepted && Seen.IsEmpty());
	R.bPreview = R.bExplain = false;
	const auto First = Fixture.Run(R);
	TestTrue(TEXT("One invalidation, all durable events retained"), First.bAccepted && First.Events.Num() == 3 &&
		Seen == TArray<FGameplayTag>{ESGMessages::RulesChanged});
	TestTrue(TEXT("Replay returns the receipt without another notification"), Fixture.Run(R).bReplay && Seen.Num() == 1);
	Seen.Reset();
	R.Request = TEXT("private");
	R.Disclose = [] { return false; };
	const auto Hidden = Fixture.Run(R);
	TestTrue(TEXT("An undisclosed commit cannot invalidate"), Hidden.bAccepted && Hidden.Reason == TEXT("private") &&
		Hidden.Events.IsEmpty() && Seen.IsEmpty());
	R.Disclose = nullptr;
	TestTrue(TEXT("Later disclosure of the same receipt is still a replay"), Fixture.Run(R).bReplay && Seen.IsEmpty());

	if (!ESG::OwnerOf(TEXT("effect_apply")).IsEmpty())
	{
		R.Request = TEXT("effects");
		Revision = Hidden.Revision + 1;
		R.Input = TEXT(R"({"do":[
			{"do":"attribute_add","owner":"wolf","attributes":{"health":{"kind":"pool","amount":500},"energy":{"kind":"pool","amount":5,"tells":true}}},
			{"do":"attribute_change","owner":"wolf","attribute":"energy","amount":-1},
			{"do":"attribute_change","owner":"wolf","attribute":"energy","amount":-2},
			{"do":"effect_apply","effect":"burn","owner":"wolf","origin":"wolf","duration_ms":73,"period_ms":1,
			 "on_tick":[{"attribute":"health","amount":-1}]}]})");
		const auto Applied = Fixture.Run(R);
		TestTrue(TEXT("Effect and attribute transitions publish independently ") + Applied.Reason, Applied.bAccepted &&
			Seen == TArray<FGameplayTag>{ESGMessages::AttributesChanged, ESGMessages::EffectsChanged});
		TestTrue(TEXT("Effects are not replayed"), Fixture.Run(R).bReplay && Seen.Num() == 2);
	}
	FESGResult Untrusted;
	for (const TCHAR* Name : {TEXT("effect_tick"), TEXT("effect_refused"), TEXT("effect_cue"), TEXT("FACT_CHANGED"), TEXT("private_custom")})
	{
		auto Event = MakeShared<FJsonObject>();
		Event->SetStringField(TEXT("event"), Name);
		Untrusted.Events.Add(MakeShared<FJsonValueObject>(Event));
	}
	TestTrue(TEXT("No ticks, refusals, cues, alternate spelling or project event"), !ESG::FCommitEvents(Untrusted).Changes);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGAlarmMessageTest, "UnrealExtendedSQLGameplay.Rules.AlarmMessages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGAlarmMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game;
	auto* Alarms = Game.GetSubsystem<UESGAlarmSubsystem>();
	auto* Owner = Game.GetSubsystem<UESQLSubsystem>();
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Alarms || !Owner || !Bus || !Game.GetWorld()) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	const auto Open = [&](const FString& ProfileId, bool bWatch = true)
	{
		FESQLProfile Profile;
		Profile.Id = ProfileId;
		Profile.InitialSchema = ESG::Schema();
		Profile.Tracked = {TEXT("rule_scope")};
		TSharedPtr<FESQLSession> Session;
		return (!bWatch || Alarms->WatchGameplayScope(ProfileId, TEXT("camp"))) && Owner->OpenSession(Profile, Session).IsSuccess();
	};
	if (!Open(TEXT("alarm_a")) || !Open(TEXT("alarm_b"))) return false;
	const auto A = Alarms->Alarms.FindRef(TEXT("alarm_a/camp"));
	const auto B = Alarms->Alarms.FindRef(TEXT("alarm_b/camp"));
	if (!TestTrue(TEXT("One alarm per profile in the same scope"), A && B && A != B)) return false;
	FESQLSessionEvent Ready;
	Ready.ProfileId = TEXT("alarm_a");
	Bus->PublishFrom(Owner, FGameplayTag::RequestGameplayTag(TEXT("Extended.SQL.Ready")), Ready);
	TestTrue(TEXT("Repeated ready reuses the existing alarm"), Alarms->Alarms.FindRef(TEXT("alarm_a/camp")) == A);
	TestTrue(TEXT("Close A"), Owner->CloseSession(Ready.ProfileId).IsSuccess());
	TestTrue(TEXT("A removed and stopped while B remains active"), !Alarms->Alarms.Contains(TEXT("alarm_a/camp")) &&
		A->IsStopped() && Alarms->Alarms.FindRef(TEXT("alarm_b/camp")) == B && !B->IsStopped());
	// Another observer can open a replacement under the same profile before the alarm sees Closed.
	if (!Open(Ready.ProfileId, false)) return false;
	const auto Previous = Alarms->Alarms.FindRef(TEXT("alarm_a/camp"));
	const FGameplayTag Closed = FGameplayTag::RequestGameplayTag(TEXT("Extended.SQL.Closed"));
	Alarms->ClosedListener.Unregister();
	auto Earlier = Bus->RegisterListener<FESQLSessionEvent>(Closed, [&](FGameplayTag, const FESQLSessionEvent& Event)
	{
		if (Event.ProfileId == Ready.ProfileId) TestTrue(TEXT("Reopen inside Closed"), Open(Event.ProfileId, false));
	});
	Alarms->ClosedListener = Bus->RegisterListener<FESQLSessionEvent>(Closed, Alarms, &UESGAlarmSubsystem::Closed);
	TestTrue(TEXT("Close before nested Ready"), Owner->CloseSession(Ready.ProfileId).IsSuccess());
	Earlier.Unregister();
	const auto Current = Alarms->Alarms.FindRef(TEXT("alarm_a/camp"));
	TestTrue(TEXT("Only the previous alarm retired"), Previous && Current && Previous != Current &&
		Previous->IsStopped() && !Current->IsStopped() && !B->IsStopped());
	Owner->CloseSession(Ready.ProfileId);
	Owner->CloseSession(TEXT("alarm_b"));
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGHostNodesTest, "UnrealExtendedSQLGameplay.Rules.HostNodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGHostNodesTest::RunTest(const FString&)
{
	using namespace ESG;
	Tests::FGuestWorld W(*this);
	if (!W.Create()) return false;
	auto* Context = W.Game.GetWorld();
	// The alarm as a project uses it: one call, by name, also before the profile is open.
	auto* Alarms = W.Game.GetSubsystem<UESGAlarmSubsystem>();
	if (!TestNotNull(TEXT("alarm subsystem"),Alarms)) return false;
	W.Host(TEXT(R"({"do":"rule_schedule","job":"bread","duration":20,"actions":[{"do":"rule_change","owner":"oven","key":"bread","amount":1}]})"));
	TestTrue(TEXT("Watch"),Alarms->WatchGameplayScope(W.Profile.Id,TEXT("camp")) && Alarms->WatchGameplayScope(TEXT("later"),TEXT("camp")));
	TestFalse(TEXT("One issuer per scope"),Alarms->WatchGameplayScope(W.Profile.Id,TEXT("camp"),TEXT("somebody")));
	int64 Next = -1;
	W.Until(TEXT("The first deadline"),[&] { return Alarms->NextGameplayWake(W.Profile.Id,TEXT("camp"),Next) && Next == 20; });
	W.Db->SetWorldTimeUs(25000);
	W.Until(TEXT("Settled without a wake of the host"),[&] { return Alarms->NextGameplayWake(W.Profile.Id,TEXT("camp"),Next) && Next == -1; });
	auto Bread = [&] { return Int(*Parse(W.Host(TEXT(R"({"do":"rule_read","owner":"oven","key":"bread"})"),25).Output),TEXT("value")); };
	TestEqual(TEXT("Baked once"),Bread(),int64(1));
	Alarms->UnwatchGameplayScope(W.Profile.Id,TEXT("camp"));
	TestFalse(TEXT("Stopped"),Alarms->NextGameplayWake(W.Profile.Id,TEXT("camp"),Next));

	// Live values as Blueprint uses them.
	auto* Ammo = UESGLiveValues::OpenLiveValues(Context,W.Profile.Id,TEXT("camp"),TEXT("ammo"),EESGLiveSaving::Checkpoint,100000,50);
	if (!TestNotNull(TEXT("live values"),Ammo)) return false;
	TestNull(TEXT("One writer per family"),UESGLiveValues::OpenLiveValues(Context,W.Profile.Id,TEXT("camp"),TEXT("ammo")));
	W.Until(TEXT("Ready"),[&] { return Ammo->AreLiveValuesReady(); });
	bool bKnown = false;
	int32 Now = 0;
	TestTrue(TEXT("Starts at zero"),Ammo->GetLiveValue(TEXT("ada"),bKnown) == 0 && bKnown);
	TestTrue(TEXT("Change at once"),Ammo->SetLiveValue(TEXT("ada"),12) && Ammo->AddLiveValue(TEXT("ada"),-5,Now) && Now == 7);
	TestFalse(TEXT("Never below zero"),Ammo->AddLiveValue(TEXT("ada"),-8,Now));
	auto Saved = [&] { return Int(*Parse(W.Host(TEXT(R"({"do":"rule_read","owner":"ada","key":"ammo"})"),25).Output),TEXT("value")); };
	TestEqual(TEXT("Not written yet"),Saved(),int64(0));
	TestTrue(TEXT("Save"),Ammo->SaveLiveValues());
	W.Until(TEXT("Written"),[&] { return Saved() == 7; });
	Ammo->ConditionalBeginDestroy();
	W.Settle();
	TestNotNull(TEXT("Free again"),UESGLiveValues::OpenLiveValues(Context,W.Profile.Id,TEXT("camp"),TEXT("ammo")));
	W.Settle();
	return true;
}
#endif
