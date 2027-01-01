// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && EXTENDED_DEBUG_ENABLED

#include "EDbgLibrary.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "EDbgMessages.h"
#include "Messages/EFGameplayTrace.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageSubsystem.h"
#endif
#include "EDbgMenu.h"
#include "EDbgSettings.h"
#include "EDbgSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Testing/EFTestHelpers.h"
#include "Widgets/Layout/SBox.h"

namespace EDbgTests
{
	bool HasWorld(FAutomationTestBase& Test, const EFTest::FScopedGameInstance& Game)
	{
		return Test.TestNotNull(TEXT("The test created a game instance"), Game.Get())
			&& Test.TestNotNull(TEXT("The test game instance has a world"), Game.GetWorld());
	}

	UEDbgSubsystem* RequireEnabledSubsystem(FAutomationTestBase& Test, const EFTest::FScopedGameInstance& Game)
	{
		if (!Test.TestTrue(TEXT("This test requires Extended Debug bEnabled=true. For disabled builds run only UnrealExtendedDebug.Disabled."), UEDbgSettings::Get()->bEnabled)
			|| !HasWorld(Test, Game))
		{
			return nullptr;
		}
		UEDbgSubsystem* Debug = Game.GetSubsystem<UEDbgSubsystem>();
		Test.TestNotNull(TEXT("Extended Debug is enabled and must create a subsystem"), Debug);
		return Debug;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgDisabledTest, "UnrealExtendedDebug.Disabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgDisabledTest::RunTest(const FString& Parameters)
{
	// Set the policy before subsystem creation and restore the project default after teardown.
	TGuardValue<bool> Disabled(GetMutableDefault<UEDbgSettings>()->bEnabled, false);
	EFTest::FScopedGameInstance Game;
	if (!EDbgTests::HasWorld(*this, Game))
	{
		return false;
	}

	TestNull(TEXT("No subsystem is created when disabled"), Game.GetSubsystem<UEDbgSubsystem>());
	TestFalse(TEXT("Blueprint reports disabled tools"), UEDbgLibrary::AreDebugToolsEnabled(Game.Get()));
	TestTrue(TEXT("No cheats are exposed"), UEDbgLibrary::GetCheats(Game.Get()).IsEmpty());
	TestFalse(TEXT("A built-in cheat cannot execute"), UEDbgLibrary::RunCheat(Game.Get(), TEXT("ShowStatus"), {}));
	int32 Evaluations = 0;
	EDBG_WATCH(Game.Get(), TEXT("Skipped"), TEXT("%d"), ++Evaluations);
	TestEqual(TEXT("Disabled watch formatting arguments are skipped"), Evaluations, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgCheatTest, "UnrealExtendedDebug.Cheats",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgCheatTest::RunTest(const FString& Parameters)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const FGameplayTag Channel = EDbgMessages::CheatExecuted;
	auto* Policy = GetMutableDefault<UEFAnalyticsSettings>();
	TGuardValue<bool> DisableDelivery(Policy->bEnabled, false);
	TGuardValue<TArray<FGameplayTag>> Forward(Policy->ForwardedMessageChannels,
		TArray<FGameplayTag>{Channel, Channel.RequestDirectParent(), Channel});
#endif
	EFTest::FScopedGameInstance Game;
	UEDbgSubsystem* Debug = EDbgTests::RequireEnabledSubsystem(*this, Game);
	if (!Debug)
	{
		return false;
	}

	TestTrue(TEXT("Blueprint reports enabled tools"), UEDbgLibrary::AreDebugToolsEnabled(Game.Get()));
	TestTrue(TEXT("the built-in cheats are there"), Debug->HasCheat(TEXT("TimeDilation")) && Debug->HasCheat(TEXT("ShowStatus")));

	// A game-instance cheat runs here with its arguments.
	int32 Runs = 0;
	TArray<FString> Received;
	FEDbgCheatInfo Info;
	Info.Name = TEXT("ExtendedTestCheat");
	Info.Category = TEXT("Test");
	Info.ArgumentHint = TEXT("<amount>");
	Debug->RegisterCheat(Info, [&Runs, &Received](const FEDbgCheatContext& Context)
	{
		++Runs;
		Received = Context.Arguments;
	});
	TestTrue(TEXT("a registered cheat is listed"), Debug->GetCheats().ContainsByPredicate([](const FEDbgCheatInfo& Candidate)
	{
		return Candidate.Name == TEXT("ExtendedTestCheat") && Candidate.Category == TEXT("Test");
	}));
	TestTrue(TEXT("it runs"), Debug->RunCheat(nullptr, TEXT("ExtendedTestCheat"), { TEXT("500") }));
	TestEqual(TEXT("once"), Runs, 1);
	TestTrue(TEXT("with its arguments"), Received.Num() == 1 && Received[0] == TEXT("500"));

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	Policy->ForwardedMessageChannels.Reset();
	EFTest::FScopedGameInstance Other;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	auto* OtherBus = Other.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus || !OtherBus) return false;
	Game.GetWorld()->SetGameInstance(Game.Get());
	TGuardValue<bool> Strict(Bus->bRequireRegisteredChannels, true);
	auto* Analytics = Game.GetSubsystem<UEFAnalyticsSubsystem>();
	if (!Analytics) return false;
	int32 Forwarded = 0, Duplicates = 0;
	const auto Recorded = Analytics->OnEventRecorded.AddLambda([&](const FEFAnalyticsEvent& Event)
	{
		if (Event.Name == TEXT("debug_cheat")) ++Duplicates;
		if (Event.Name != Channel.ToString()) return;
		++Forwarded;
		TestTrue(TEXT("Only the execution flag is projected"), !Event.Attributes.Contains(TEXT("cheat")) &&
			Event.Attributes.Contains(TEXT("bServerCommand")));
	});
	const auto* Contract = EFMessages::Find(Channel.GetTagName());
	TestTrue(TEXT("Registered minimal cheat schema"), Contract && Contract->Owner == TEXT("ExtendedDebug") &&
		Contract->Accepts(FEDbgCheatExecuted::StaticStruct()) && !Contract->Accepts(FEDbgPlaytestFinished::StaticStruct()) &&
		Contract->AnalyticsFields.Num() == 1 && Contract->AnalyticsFields.Contains(TEXT("bServerCommand")));
	int32 Commands = 0, Notices = 0, Leaked = 0;
	bool bReentered = false;
	auto Local = Bus->RegisterListener<FEDbgCheatExecuted>(Channel, [&](FGameplayTag, const FEDbgCheatExecuted& Notice)
	{
		++Notices;
		TestTrue(TEXT("Only completed handlers are reported"), Notice.bServerCommand && Commands == Notices);
		if (Notices == 1) bReentered = Debug->RunCheat(nullptr, Info.Name, {});
	});
	auto Remote = OtherBus->RegisterListener<FEDbgCheatExecuted>(Channel, [&](FGameplayTag, const FEDbgCheatExecuted&) { ++Leaked; });
	TArray<FEFGameplayTraceEntry> Observations;
	const auto Observer = EFGameplayTrace::OnRecord().AddLambda(
		[&](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
		{
			if (Owner == Game.Get() && Entry.Origin.Channel == Channel.ToString()) Observations.Add(Entry);
		});
	Info.bRunOnServer = true;
	Info.Name = TEXT("ServerTestCheat");
	Debug->RegisterCheat(Info, [&Commands](const FEDbgCheatContext&) { ++Commands; });
	const bool bExecuted = Debug->RunCheat(nullptr, Info.Name, {TEXT("hidden-argument")});
	Debug->UnregisterCheat(Info.Name);
	TestFalse(TEXT("An unknown cheat does not publish"), Debug->RunCheat(nullptr, Info.Name, {}));
	EFGameplayTrace::OnRecord().Remove(Observer);
	Analytics->OnEventRecorded.Remove(Recorded);
	TestTrue(TEXT("One forwarded event replaces the compatibility event"), Forwarded == 1 && Duplicates == 0);
	Local.Unregister();
	Remote.Unregister();
	TestTrue(TEXT("One authority execution, one observation"), bExecuted && Commands == 1 && Notices == 1 &&
		!Leaked && !bReentered && Observations.Num() == 1 && Observations[0].Stage == TEXT("Bus") &&
		Observations[0].Origin.PublicationId > 0 && Observations[0].Origin.OwnerModule == TEXT("ExtendedDebug"));
	const auto Json = EFGameplayTrace::ToJson(Observations, 0);
	TestFalse(TEXT("Command arguments and names stay out of the trace"),
		Json.Contains(TEXT("hidden-argument")) || Json.Contains(Info.Name.ToString()));
#endif
	Debug->UnregisterCheat(TEXT("ExtendedTestCheat"));
	TestFalse(TEXT("an unregistered cheat is gone"), Debug->RunCheat(nullptr, TEXT("ExtendedTestCheat"), {}));

	// A cheat owned by an object disappears with it.
	AActor* Owner = Game.GetWorld()->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("The owner spawned in the test world"), Owner))
	{
		return false;
	}
	FEDbgCheatInfo OwnedInfo;
	OwnedInfo.Name = TEXT("ExtendedOwnedCheat");
	Debug->RegisterCheat(OwnedInfo, [](const FEDbgCheatContext&) {}, Owner);
	TestTrue(TEXT("an owned cheat exists while its owner does"), Debug->HasCheat(TEXT("ExtendedOwnedCheat")));
	Owner->Destroy();
	Owner->MarkAsGarbage();
	TestFalse(TEXT("and goes with its owner"), Debug->HasCheat(TEXT("ExtendedOwnedCheat")));

	// Global cheats reach every game instance.
	FEDbgCheatInfo GlobalInfo;
	GlobalInfo.Name = TEXT("ExtendedGlobalTestCheat");
	int32 GlobalRuns = 0;
	UEDbgSubsystem::RegisterGlobalCheat(GlobalInfo, [&GlobalRuns](const FEDbgCheatContext&) { ++GlobalRuns; });
	TestTrue(TEXT("a global cheat runs"), Debug->RunCheat(nullptr, TEXT("ExtendedGlobalTestCheat"), {}) && GlobalRuns == 1);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	auto* OtherDebug = Other.GetSubsystem<UEDbgSubsystem>();
	auto* OtherAnalytics = Other.GetSubsystem<UEFAnalyticsSubsystem>();
	TestTrue(TEXT("Compatibility event is retained without forwarding"), OtherDebug && OtherAnalytics &&
		OtherDebug->RunCheat(nullptr, GlobalInfo.Name, {}) && !OtherAnalytics->GetRecentEvents().IsEmpty() &&
		OtherAnalytics->GetRecentEvents().Last().Name == TEXT("debug_cheat"));
#endif
	UEDbgSubsystem::UnregisterGlobalCheat(TEXT("ExtendedGlobalTestCheat"));
	TestFalse(TEXT("and is removed everywhere"), Debug->HasCheat(TEXT("ExtendedGlobalTestCheat")));

	// Arguments are read leniently.
	FEDbgCheatContext Context;
	Context.Arguments = { TEXT("2.5"), TEXT("7") };
	TestEqual(TEXT("float argument"), Context.GetFloat(0), 2.5f);
	TestEqual(TEXT("int argument"), Context.GetInt(1), 7);
	TestEqual(TEXT("missing argument uses the default"), Context.GetInt(5, 42), 42);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgWatchTest, "UnrealExtendedDebug.Watches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgWatchTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UEDbgSubsystem* Debug = EDbgTests::RequireEnabledSubsystem(*this, Game);
	if (!Debug)
	{
		return false;
	}

	TGuardValue<float> Timeout(GetMutableDefault<UEDbgSettings>()->WatchTimeoutSeconds, 10.f);
	Debug->SetWatchesVisible(false);
	EDBG_WATCH(Game.Get(), TEXT("Speed"), TEXT("%d cm/s"), 350);
	const FEDbgWatch* Watch = Debug->GetWatches().Find(TEXT("Speed"));
	TestTrue(TEXT("EDBG_WATCH sets a watch"), Watch && Watch->Value == TEXT("350 cm/s"));
	Debug->SetWatch(TEXT("Speed"), TEXT("400 cm/s"));
	Watch = Debug->GetWatches().Find(TEXT("Speed"));
	TestTrue(TEXT("setting it again replaces the value"), Watch && Watch->Value == TEXT("400 cm/s"));
	Debug->ClearWatch(TEXT("Speed"));
	TestEqual(TEXT("a cleared watch is gone"), Debug->GetWatches().Num(), 0);

	// Age the stored timestamp directly. No viewport, sleeps or wall-clock races are needed.
	Debug->SetWatch(TEXT("Old"), TEXT("1"));
	FEDbgWatch* Old = Debug->Watches.Find(TEXT("Old"));
	if (!TestNotNull(TEXT("A hidden watch was stored"), Old))
	{
		return false;
	}
	Old->UpdatedSeconds -= 60.0;
	{
		TGuardValue<float> NoExpiry(GetMutableDefault<UEDbgSettings>()->WatchTimeoutSeconds, 0.f);
		TestTrue(TEXT("A zero timeout keeps watches"), Debug->GetWatches().Contains(TEXT("Old")));
	}
	TestFalse(TEXT("Reading expires a stale watch even when hidden"), Debug->GetWatches().Contains(TEXT("Old")));

	Debug->SetWatch(TEXT("Server"), TEXT("one shot"));
	FEDbgWatch* Server = Debug->Watches.Find(TEXT("Server"));
	if (!TestNotNull(TEXT("A server watch was stored"), Server))
	{
		return false;
	}
	Server->UpdatedSeconds -= 60.0;
	Debug->NextWatchSweepSeconds = 0.0;
	Debug->SetWatch(TEXT("Live"), TEXT("fresh"));
	TestFalse(TEXT("Periodic writes alone remove stale entries"), Debug->Watches.Contains(TEXT("Server")));
	TestTrue(TEXT("A fresh watch survives a sweep"), Debug->GetWatches().Contains(TEXT("Live")));
	Debug->ClearAllWatches();
	TestTrue(TEXT("Clearing all watches empties the store"), Debug->GetWatches().IsEmpty());
	TestFalse(TEXT("the menu is closed without a viewport"), Debug->IsMenuOpen());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDbgInputTest, "UnrealExtendedDebug.Input",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDbgInputTest::RunTest(const FString& Parameters)
{
	EFTest::FScopedGameInstance Game;
	UEDbgSubsystem* Debug = EDbgTests::RequireEnabledSubsystem(*this, Game);
	if (!Debug)
	{
		return false;
	}

	// Synthetic widget trees avoid changing the editor's actual keyboard focus.
	const TSharedPtr<SWidget> First = SNew(SBox);
	const TSharedRef<SBox> GameUI = SNew(SBox);
	const TSharedPtr<SWidget> Second = SNew(SBox)[GameUI];
	const TSharedRef<SBox> MenuUI = SNew(SBox);
	const TSharedPtr<SWidget> Menu = SNew(SBox)[MenuUI];
	TestFalse(TEXT("The first viewport ignores the second"), FEDbgInputProcessor::OwnsFocus(Second, First.Get(), nullptr));
	TestTrue(TEXT("The focused viewport owns the shortcut"), FEDbgInputProcessor::OwnsFocus(Second, Second.Get(), nullptr));
	TestTrue(TEXT("Focus in a game widget belongs to its viewport"), FEDbgInputProcessor::OwnsFocus(GameUI, Second.Get(), nullptr));
	TestTrue(TEXT("Focus in the menu can close it"), FEDbgInputProcessor::OwnsFocus(MenuUI, Second.Get(), Menu.Get()));
	TestFalse(TEXT("No focus leaves the shortcut to the editor"), FEDbgInputProcessor::OwnsFocus(nullptr, Second.Get(), Menu.Get()));

	FEDbgInputProcessor Processor(Debug);
	TestFalse(TEXT("One stick is not a chord"), Processor.PressStick(true, 0));
	TestFalse(TEXT("Two users cannot complete a chord together"), Processor.PressStick(false, 1));
	TestTrue(TEXT("One user can complete a chord"), Processor.PressStick(true, 1));
	Processor.ResetChord();
	TestFalse(TEXT("Reset discards held sticks"), Processor.PressStick(false, 1));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && EXTENDED_DEBUG_ENABLED
