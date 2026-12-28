// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGDialogueScreen.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGWorldFixture.h"
#include "ESQLSubsystem.h"
#include "ESQLWorld.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/StrongObjectPtr.h"

namespace ESG::Dialogue
{
	/** A managed world in a file and several players with a channel of their own, all in this process. */
	struct FTalkWorld
	{
		FAutomationTestBase& Test;
		EFTest::FScopedGameInstance Game;
		UESQLSubsystem* Owner = nullptr;
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Db;
		TArray<UESGIntentComponent*> Channels;
		FString File;
		int32 Serial = 0;

		explicit FTalkWorld(FAutomationTestBase& In) : Test(In) { Owner = Game.GetSubsystem<UESQLSubsystem>(); }
		~FTalkWorld()
		{
			// Closing the world answers what is still open. A test that has ended must not hear of it.
			for (auto* Channel : Channels)
			{
				Channel->OnNativeReceipt.Clear();
				Channel->OnNativeView.Clear();
				Channel->NativePolicy.Unbind();
			}
			FString Error;
			if (Db)
			{
				Db.Reset();
				Owner->CloseProfile(Profile.Id, Error);
			}
			if (!File.IsEmpty()) for (const auto End : {TEXT(""), TEXT("-shm"), TEXT("-wal"), TEXT(".proof")}) IFileManager::Get().Delete(*(File + End));
		}
		bool Create(TConstArrayView<const TCHAR*> Players)
		{
			FESQLWorldPlan Plan;
			Profile.Storage = EESQLStorage::Durable;
			Profile.OpenMode = EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld = true;
			Profile.Limits.MaxRows = 8192;
			Profile.Limits.MaxReadSteps = 600000;
			Profile.Tracked = {TEXT("rule_scope")};
			Profile.Id = Plan.ProfileId = TEXT("talks");
			auto& Release = Plan.Releases.AddDefaulted_GetRef();
			Release.Version = 1;
			Release.Schema = Schema();
			File = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESG-") + FGuid::NewGuid().ToString() + TEXT(".db"));
			FESQLUpgradeReport Report;
			const auto Made = FESQLWorld::Prepare(Plan, {}, File, Report);
			if (!Test.TestTrue(TEXT("prepare ") + Made.Message, Made.IsSuccess())) return false;
			Profile.Path = File;
			const auto Opened = Owner->OpenSession(Profile, Db);
			if (!Test.TestTrue(TEXT("open ") + Opened.Message, Opened.IsSuccess())) return false;
			auto* World = Game.GetWorld();
			World->InitializeActorsForPlay(FURL());
			for (const TCHAR* Player : Players)
			{
				auto* Channel = Channels.Add_GetRef(NewObject<UESGIntentComponent>(World->SpawnActor<APlayerController>()));
				Channel->ViewInterval = .02f;
				Channel->RegisterComponent();
				Channel->NativePolicy.BindLambda([](const FString&, const FString&, const FESGIntent& Intent) { return UESGDialogueScreen::MakeDialoguePlan(Intent); });
				if (!Test.TestTrue(TEXT("bind"), Channel->BindGameplayPlayer(Profile.Id, TEXT("camp"), Player))) return false;
			}
			return true;
		}
		/** Pump until the condition holds. The time limit only ends a failed test. Leave the test when it returns false. */
		bool Until(const TCHAR* What, TFunctionRef<bool()> Done)
		{
			const double End = FPlatformTime::Seconds() + 60;
			while (!Done() && FPlatformTime::Seconds() < End)
			{
				Db->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			return Test.TestTrue(What, Done());
		}
		bool Host(const TCHAR* Body, const TCHAR* Issuer = TEXT("host"))
		{
			FESGRequest R;
			R.Scope = TEXT("camp");
			R.Issuer = Issuer;
			R.Request = TEXT("host_") + LexToString(++Serial);
			R.Input = Body;
			// The reply may arrive after a wait that was given up.
			auto Out = MakeShared<TOptional<FESGResult>>();
			Submit(Db.ToSharedRef(), MoveTemp(R), [Out](FESGResult Result) { *Out = MoveTemp(Result); });
			return Until(TEXT("host plan"), [&] { return Out->IsSet(); }) && Test.TestTrue(FString(Body) + TEXT(" ") + (*Out)->Reason, (*Out)->bAccepted);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueScreenTest, "UnrealExtendedSQLGameplay.Dialogue.Screen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueScreenTest::RunTest(const FString&)
{
	using namespace ESG;
	Dialogue::FTalkWorld W(*this);
	if (!W.Create({TEXT("ada"), TEXT("bo")})) return false;
	// Both open the talk before it exists.
	TArray<TStrongObjectPtr<UESGDialogueScreen>> Screens;
	TArray<TPair<FGuid, FESGReceipt>> Replies;
	TArray<FString> Log;
	for (auto* Channel : W.Channels)
	{
		auto* Screen = UESGDialogueScreen::OpenDialogueScreen(Channel, TEXT("ferry"));
		if (!TestNotNull(TEXT("screen"), Screen)) return false;
		Screens.Emplace(Screen);
		Channel->OnNativeReceipt.AddLambda([&](FGuid Id, const FESGReceipt& Receipt) { Replies.Add({Id, Receipt}); });
	}
	auto& Ada = *Screens[0];
	auto& Bo = *Screens[1];
	Ada.OnNativeStarted.AddLambda([&](const FESGDialogueLine& Line) { Log.Add(TEXT("start ") + Line.Caption); });
	Ada.OnNativeStopped.AddLambda([&](const FString& Key) { Log.Add(TEXT("stop ") + Key); });
	TestFalse(TEXT("Nothing to answer yet"), Ada.AnswerDialogue(EESGDialogueAnswer::Continue).IsValid());
	if (!W.Host(TEXT(R"({"do":"dialogue_start","session":"ferry","membership":"a","members":[{"player":"bo","membership":"b"}],
		"texts":{"fare":{"en":"Fare 5","fr":"Prix 5"},"bye":{"en":"Farewell"}},
		"nodes":{"start":{"type":"start","next":"ask"},"ask":{"type":"line","text":"fare","speaker":"pilot","decides":"vote","options":["boat","road","rich"]},
		"boat":{"type":"option","button":"sail","next":"bye"},"road":{"type":"option","button":"walk","next":"bye"},"rich":{"type":"option","button":"fly","locked":"fare","guard":{"key":"wings"},"next":"bye"},
		"bye":{"type":"line","text":"bye","decides":"anyone","next":"done"},"done":{"type":"end","outcome":"left"}},
		"speakers":{"pilot":{"id":"npc_7","generation":1,"on_loss":"wait"}}})"), TEXT("ada"))) return false;
	auto Shows = [](const UESGDialogueScreen& Screen, const TCHAR* Text) { return Screen.GetDialogueView().Known && Str(*Screen.GetDialogueView().Data.Object, TEXT("text")) == Text; };
	if (!W.Until(TEXT("Both see the question"), [&] { return Shows(Ada, TEXT("fare")) && Shows(Bo, TEXT("fare")); })) return false;
	const FString First = TEXT("ferry|a|2|npc_7|1");
	TestTrue(TEXT("The line has begun"), Log == TArray<FString>{TEXT("start Fare 5")} && Ada.IsDialogueLineCurrent(First));
	const FESGDialogueView Seen = Ada.GetDialogue();
	TestTrue(TEXT("The view by name"), Seen.Known && Seen.Phase == TEXT("waiting") && Seen.Step == 2 && Seen.Leads && Seen.Decides == TEXT("vote") && Seen.Lines.Num() == 1 && Seen.Lines[0].Caption == TEXT("Fare 5"));
	TestTrue(TEXT("The buttons by name"), Seen.Options.Num() == 3 && Seen.Options[0].Edge == TEXT("boat") && !Seen.Options[0].Locked && Seen.Options[2].Locked && Seen.Options[2].ReasonCaption == TEXT("Fare 5"));
	TestEqual(TEXT("No countdown without a deadline"), Ada.GetDialogueSecondsLeft(), -1.f);

	// The next widget opens its screen before the last one is closed. Both look through the same channel.
	TStrongObjectPtr<UESGDialogueScreen> Last(UESGDialogueScreen::OpenDialogueScreen(W.Channels[0], TEXT("ferry")));
	if (!TestNotNull(TEXT("second screen"), Last.Get())) return false;
	TestTrue(TEXT("It knows the talk at once"), Shows(*Last, TEXT("fare")));
	Last->CloseDialogueScreen();
	AddExpectedMessagePlain(TEXT("No dialogue screen for the talk ferry"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	TestNull(TEXT("No screen for a name that cannot be asked for"), UESGDialogueScreen::OpenDialogueScreen(W.Channels[0], TEXT("ferry"), TEXT("fr CA!")));
	TStrongObjectPtr<UESGDialogueScreen> French(UESGDialogueScreen::OpenDialogueScreen(W.Channels[0], TEXT("ferry"), TEXT("fr-CA")));
	if (!TestNotNull(TEXT("A culture as the engine writes it"), French.Get()) || !W.Until(TEXT("In French"), [&] { return Shows(*French, TEXT("fare")); })) return false;
	TestEqual(TEXT("The language of the region"), French->GetDialogue().Lines[0].Caption, FString(TEXT("Prix 5")));
	French->CloseDialogueScreen();
	TestFalse(TEXT("A locked button cannot be pressed"), Ada.AnswerDialogue(EESGDialogueAnswer::Choose, 2).IsValid());
	TestFalse(TEXT("No such button"), Ada.AnswerDialogue(EESGDialogueAnswer::Choose, 3).IsValid());
	TestFalse(TEXT("Nobody asks for money"), Ada.AnswerDialogue(EESGDialogueAnswer::Accept).IsValid());

	// Two guests answer one offer, and the world moves on between their clicks.
	const FGuid Hers = Ada.AnswerDialogue(EESGDialogueAnswer::Choose, 0);
	if (!W.Host(TEXT(R"({"do":"rule_change","owner":"market","key":"apples","amount":1})"))) return false;
	const FGuid His = Bo.AnswerDialogue(EESGDialogueAnswer::Choose, 1);
	if (!W.Until(TEXT("Both are answered"), [&] { return Replies.Num() == 2; })) return false;
	for (const auto& Reply : Replies) TestTrue(TEXT("Both count ") + Reply.Value.Reason, (Reply.Key == Hers || Reply.Key == His) && Reply.Value.Accepted);
	if (!W.Until(TEXT("The talk goes on"), [&] { return Shows(Ada, TEXT("bye")) && Shows(Bo, TEXT("bye")); })) return false;
	TestTrue(TEXT("One line follows the other"), Log.Num() == 3 && Log[1] == TEXT("stop ") + First && Log[2] == TEXT("start Farewell"));
	TestFalse(TEXT("A voice that loads late stays silent"), Ada.IsDialogueLineCurrent(First));

	// Whoever is second presses a button that is gone.
	Replies.Reset();
	Ada.AnswerDialogue(EESGDialogueAnswer::Continue);
	Bo.AnswerDialogue(EESGDialogueAnswer::Continue);
	if (!W.Until(TEXT("Answered"), [&] { return Replies.Num() == 2; })) return false;
	TestTrue(TEXT("The first one wins"), Replies[0].Value.Accepted && !Replies[1].Value.Accepted);
	if (!W.Until(TEXT("Over"), [&] { return Ada.GetDialogueView().Known && Str(*Ada.GetDialogueView().Data.Object, TEXT("phase")) == TEXT("closed"); })) return false;
	TestTrue(TEXT("The screen is silent"), Log.Num() && Log.Last().StartsWith(TEXT("stop ")));
	TestFalse(TEXT("Nobody can leave a finished talk"), Ada.AnswerDialogue(EESGDialogueAnswer::Leave).IsValid());
	Ada.CloseDialogueScreen();
	TestFalse(TEXT("Closed"), Ada.GetDialogueView().Known);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueLinesTest, "UnrealExtendedSQLGameplay.Dialogue.ScreenLines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueLinesTest::RunTest(const FString&)
{
	using namespace ESG;
	World::FFixture F{*this};
	TStrongObjectPtr<UESGDialogueScreen> Screen(NewObject<UESGDialogueScreen>());
	TArray<FString> Log;
	Screen->OnNativeStarted.AddLambda([&](const FESGDialogueLine& Line) { Log.Add(FString::Printf(TEXT("start %s %s%s"), *Line.Occurrence, *Line.Caption, Line.SpeakerLost ? TEXT(" lost") : TEXT(""))); });
	Screen->OnNativeChanged.AddLambda([&](const FESGDialogueLine& Line) { Log.Add(TEXT("change ") + Line.Caption); });
	Screen->OnNativeStopped.AddLambda([&](const FString& Key) { Log.Add(TEXT("stop ") + Key); });
	int64 Version = 0;
	// The object of a talk without a channel: the test hands it the views.
	auto Look = [&](const TCHAR* Session)
	{
		F.Execute(FString::Printf(TEXT(R"({"do":"dialogue_view","session":"%s"})"), Session), 1);
		FESGView View;
		View.Known = true;
		View.Version = ++Version;
		View.Data.Object = F.Result;
		Screen->Accept(View);
	};
	auto Expect = [&](const TCHAR* What, const TArray<FString>& Wanted)
	{
		TestEqual(What, FString::Join(Log, TEXT(", ")), FString::Join(Wanted, TEXT(", ")));
		Log.Reset();
	};
	F.Execute(TEXT(R"({"do":[{"do":"rule_fact","owner":"dock","key":"fare","value":5},{"do":"rule_fact","key":"gold","value":9},{"do":"dialogue_start","session":"ferry","membership":"a",
		"texts":{"fare":{"en":"Fare {n}"},"sir":{"en":"Take my coins"},"thanks":{"en":"Thank you"}},
		"nodes":{"start":{"type":"start","next":"ask"},"ask":{"type":"line","text":"fare","speaker":"pilot","words":{"n":{"key":"fare","owner":"dock"}},"options":["pay"]},
		"pay":{"type":"option","button":"sir","says":"sir","words":{"mine":{"key":"gold"}},"price":{"payer":"alice","key":"gold","amount":{"key":"fare","owner":"dock"}},"next":"done"},
		"done":{"type":"line","text":"thanks","speaker":"pilot","shows":{"face":"smile"},"next":"end"},"end":{"type":"end"}},
		"speakers":{"pilot":{"id":"npc_7","generation":1,"on_loss":"wait"}}}]})"), 1);
	Look(TEXT("ferry"));
	Expect(TEXT("The question begins"), {TEXT("start ferry|a|2|npc_7|1 Fare 5")});
	Look(TEXT("ferry"));
	Expect(TEXT("The same view again says nothing"), {});
	F.Execute(TEXT(R"({"do":"rule_fact","owner":"dock","key":"fare","value":7})"), 1);
	F.Execute(TEXT(R"({"do":"dialogue_advance"})"), 1, TEXT("alarm"));
	Look(TEXT("ferry"));
	Expect(TEXT("Other words of the same line"), {TEXT("change Fare 7")});
	// The body dies and a new one takes the name. The old voice stops, the new one says the line itself.
	F.Execute(TEXT(R"({"do":"dialogue_speaker","session":"ferry","speaker":"pilot","lost":true,"generation":1})"), 1, TEXT("host"));
	Look(TEXT("ferry"));
	Expect(TEXT("Only the words are left"), {TEXT("stop ferry|a|2|npc_7|1"), TEXT("start ferry|a|2|npc_7|1|lost Fare 7 lost")});
	F.Execute(TEXT(R"({"do":"dialogue_speaker","session":"ferry","speaker":"pilot","generation":2})"), 1, TEXT("host"));
	Look(TEXT("ferry"));
	Expect(TEXT("The new body begins"), {TEXT("stop ferry|a|2|npc_7|1|lost"), TEXT("start ferry|a|2|npc_7|2 Fare 7")});
	F.Execute(TEXT(R"({"do":"dialogue_answer","session":"ferry","answer":"choose","selection":0})"), 1);
	Look(TEXT("ferry"));
	Expect(TEXT("The question stays while the payer is asked"), {});
	TestTrue(TEXT("The payer reads the own words of the button"), F.Result->HasField(TEXT("words")) && Int(*Obj(*F.Result, TEXT("words")), TEXT("mine")) == 9);
	F.Execute(TEXT(R"({"do":"dialogue_answer","session":"ferry","answer":"accept"})"), 1);
	Look(TEXT("ferry"));
	TestTrue(TEXT("The reply tells nobody of them"), F.Result->HasField(TEXT("said")) && !Obj(*F.Result, TEXT("said"))->HasField(TEXT("words")));
	Expect(TEXT("The reply and the next line"), {TEXT("stop ferry|a|2|npc_7|2"), TEXT("start ferry|a|3 Take my coins"), TEXT("start ferry|a|4|npc_7|2 Thank you")});
	F.Execute(TEXT(R"({"do":"dialogue_answer","session":"ferry","answer":"continue"})"), 1);
	Look(TEXT("ferry"));
	Expect(TEXT("Silence after the end"), {TEXT("stop ferry|a|3"), TEXT("stop ferry|a|4|npc_7|2")});
	// A listener closes the screen in the middle of a view. Nobody hears of the old view afterwards.
	F.Execute(TEXT(R"({"do":"dialogue_start","session":"short","membership":"c","nodes":{"start":{"type":"start","next":"m"},"m":{"type":"line","text":"hello","timeout":9000,"options":["o"]},
		"o":{"type":"option","button":"go","next":"l","says":"hello"},"l":{"type":"line","text":"hello","next":"e"},"e":{"type":"end"}}})"), 1);
	Look(TEXT("short"));
	Log.Reset();
	TStrongObjectPtr<UESGDialogueScreen> Closed(NewObject<UESGDialogueScreen>());
	int32 Told = 0;
	Closed->OnNativeStarted.AddLambda([&](const FESGDialogueLine&) { ++Told; Closed->CloseDialogueScreen(); });
	Closed->OnNativeStopped.AddLambda([&](const FString&) { --Told; });
	F.Execute(TEXT(R"({"do":"dialogue_answer","session":"short","answer":"choose","selection":0})"), 1);
	FESGView Two;
	Two.Known = true;
	Two.Version = ++Version;
	Two.Data.Object = F.Result;
	Closed->Accept(Two);
	TestEqual(TEXT("What has begun is stopped, the rest never begins"), Told, 0);
	TestFalse(TEXT("The screen stays empty"), Closed->GetDialogueView().Known);
	// The countdown runs from the world time of the view.
	FESGView Timed;
	Timed.Known = true;
	Timed.WorldTimeUs = 4000000;
	Timed.Data.Object = Parse(TEXT(R"({"phase":"confirming","button":"pay","localized":"Pay","key":"gold","amount":5,"affordable":true,"ends_at":10000})"));
	Closed->Accept(Timed);
	TestTrue(TEXT("About six seconds"), Closed->GetDialogueSecondsLeft() <= 6 && Closed->GetDialogueSecondsLeft() >= 0);
	const FESGDialogueView Asked = Closed->GetDialogue();
	TestTrue(TEXT("The payment by name"), Asked.AsksConsent && Asked.Consent.Caption == TEXT("Pay") && Asked.PriceKey == TEXT("gold") && Asked.Amount == 5 && Asked.Affordable && Asked.EndsAt == 10000);
	F.Execute(TEXT(R"({"do":"dialogue_leave","session":"short","membership":"c"})"), 1);
	Screen->Accept({});
	Log.Reset();
	// A view that the player may not see any more empties the screen.
	F.Execute(TEXT(R"({"do":"dialogue_start","session":"next","membership":"b","nodes":{"start":{"type":"start","next":"l"},"l":{"type":"line","text":"hello","next":"e"},"e":{"type":"end"}}})"), 1);
	Look(TEXT("next"));
	Screen->Accept({});
	Expect(TEXT("Unknown"), {TEXT("start next|b|2 "), TEXT("stop next|b|2")});

	FESGIntent Pick;
	Pick.Verb = TEXT("dialogue_choose");
	Pick.Target = TEXT("ferry");
	Pick.Selection = 1;
	Pick.OfferedRevision = 3;
	Pick.RequestId = FGuid::NewGuid();
	TestEqual(TEXT("Plan"), UESGDialogueScreen::MakeDialoguePlan(Pick), Json(*Parse(TEXT(R"({"do":"dialogue_answer","session":"ferry","answer":"choose","selection":1})"))));
	Pick.View = TEXT(R"({"ask":"rule_facts_view"})");
	TestTrue(TEXT("Not on the word of another view"), UESGDialogueScreen::MakeDialoguePlan(Pick).IsEmpty());
	Pick.View.Reset();
	Pick.Verb = TEXT("dialogue_end");
	TestTrue(TEXT("Not for a host move"), UESGDialogueScreen::MakeDialoguePlan(Pick).IsEmpty());
	return true;
}
#endif
