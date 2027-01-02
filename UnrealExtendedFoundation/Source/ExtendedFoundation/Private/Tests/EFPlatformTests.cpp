// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/CoreDelegates.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Platform/EFPlatformAsyncActions.h"
#include "Platform/EFLocalPlatformProvider.h"
#include "Platform/EFPlatformCatalog.h"
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFPlatformSettings.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Status/EFServiceStatus.h"
#include "Testing/EFTestHelpers.h"
#include "EFTestAsyncAction.h"
#include "EFTestPlatformProvider.h"

namespace EFPlatformTestPrivate
{
	/** Settings the platform tests change, restored afterwards; storage goes to a throwaway folder. */
	struct FScopedPlatformTestSettings
	{
		FScopedPlatformTestSettings()
		{
			UEFPlatformSettings* Settings = GetMutableDefault<UEFPlatformSettings>();
			bSavedEnableLocal = Settings->bEnableLocalProvider;
			bSavedLocalCloud = Settings->bLocalProviderCloudStorage;
			bSavedQueue = Settings->bQueueWritesWhileUnavailable;
			bSavedKeepQueue = Settings->bKeepQueuedWrites;
			SavedMaxQueued = Settings->MaxQueuedWrites;
			SavedRetryInterval = Settings->QueueRetryIntervalSeconds;
			SavedFeatureProviders = Settings->FeatureProviders;
			SavedAlsoSendTo = Settings->AlsoSendTo;

			Settings->bEnableLocalProvider = true;
			Settings->bLocalProviderCloudStorage = true;
			Settings->bQueueWritesWhileUnavailable = true;
			Settings->bKeepQueuedWrites = true;
			Settings->QueueRetryIntervalSeconds = 0.5f;
			Settings->FeatureProviders.Reset();
			Settings->AlsoSendTo.Reset();

			Root = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("EFPlatform"), FGuid::NewGuid().ToString());
			UEFLocalPlatformProvider::SetStorageRootForTests(Root);
		}

		~FScopedPlatformTestSettings()
		{
			UEFPlatformSettings* Settings = GetMutableDefault<UEFPlatformSettings>();
			Settings->bEnableLocalProvider = bSavedEnableLocal;
			Settings->bLocalProviderCloudStorage = bSavedLocalCloud;
			Settings->bQueueWritesWhileUnavailable = bSavedQueue;
			Settings->bKeepQueuedWrites = bSavedKeepQueue;
			Settings->MaxQueuedWrites = SavedMaxQueued;
			Settings->QueueRetryIntervalSeconds = SavedRetryInterval;
			Settings->FeatureProviders = SavedFeatureProviders;
			Settings->AlsoSendTo = SavedAlsoSendTo;
			UEFLocalPlatformProvider::SetStorageRootForTests(FString());
			IFileManager::Get().DeleteDirectory(*Root, /*RequireExists*/ false, /*Tree*/ true);
		}

		FString Root;
		bool bSavedEnableLocal = true;
		bool bSavedLocalCloud = false;
		bool bSavedQueue = true;
		bool bSavedKeepQueue = true;
		int32 SavedMaxQueued = 256;
		float SavedRetryInterval = 5.f;
		TMap<EEFPlatformFeature, FName> SavedFeatureProviders;
		TArray<FEFPlatformExtraProvider> SavedAlsoSendTo;
	};

	/** Keeps only the Local provider, so a store plugin enabled in the test project never receives test writes. */
	UEFLocalPlatformProvider* IsolateLocalProvider(UEFPlatformSubsystem* Platform, UGameInstance* GameInstance)
	{
		UEFLocalPlatformProvider* Local = GameInstance->GetSubsystem<UEFLocalPlatformProvider>();
		for (UEFPlatformProviderSubsystem* Provider : Platform->GetProviders())
		{
			if (Provider != Local)
			{
				Platform->UnregisterProvider(Provider);
			}
		}
		return Local;
	}

	struct FTestSettings
	{
		FScopedPlatformTestSettings Settings;
		TGuardValue<TArray<FName>> RegistrationOrder{ GetMutableDefault<UEFPlatformSettings>()->ProviderOrder, TArray<FName>() };
	};

	/** A game whose platform layer knows only the providers a test adds. It needs FTestSettings, which several games in a row can share. */
	struct FTestGame
	{
		FTestGame()
		{
			for (UEFPlatformProviderSubsystem* Provider : Get()->GetProviders())
			{
				Get()->UnregisterProvider(Provider);
			}
		}

		UEFPlatformSubsystem* Get() const { return Game.GetSubsystem<UEFPlatformSubsystem>(); }

		UEFTestPlatformProvider* Add(const TCHAR* Name, const TArray<EEFPlatformFeature>& Features, bool bReady = true, bool bCompanion = false)
		{
			UEFTestPlatformProvider* Provider = NewObject<UEFTestPlatformProvider>(Game.Get());
			Provider->Store = Name;
			Provider->bHandlesAchievements = Features.Contains(EEFPlatformFeature::Achievements);
			Provider->OtherFeatures = Features;
			Provider->bReady = bReady;
			Provider->bCompanion = bCompanion;
			Added.Add(TStrongObjectPtr<UEFTestPlatformProvider>(Provider));
			Get()->RegisterProvider(Provider);
			return Provider;
		}

		/** Records Result for a call, by its order. */
		UEFPlatformSubsystem::FOnResult Record()
		{
			const TSharedRef<TArray<FString>> Into = Results;
			const int32 Index = Into->Add(TEXT("no answer"));
			return [Into, Index](const FEFResult& Result) { (*Into)[Index] = Result.IsSuccess() ? Result.Source.ToString() : Result.Code; };
		}

		EFTest::FScopedGameInstance Game;
		TArray<TStrongObjectPtr<UEFTestPlatformProvider>> Added;
		TSharedRef<TArray<FString>> Results = MakeShared<TArray<FString>>();
	};

	/** One game with its settings, which outlive it. */
	struct FTestPlatform : FTestSettings, FTestGame
	{
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformLocalProviderTest, "ExtendedFoundation.Platform.LocalProvider",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformLocalProviderTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<EFPlatformTestPrivate::FScopedPlatformTestSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		TStrongObjectPtr<UEFPlatformCatalog> Catalog;
		FEFMessageListenerHandle UnlockListener;
		TArray<FName> UnlockMessages;
		TOptional<FEFResult> Unlock;
		TOptional<FEFResult> Kills1;
		TOptional<FEFResult> Kills2;
		TOptional<FEFResult> Score1;
		TOptional<FEFResult> Score2;
		TOptional<FEFResult> Write;
		TOptional<FEFResult> AchievementsResult;
		TArray<FEFAchievementState> Achievements;
		TOptional<FEFResult> StatsResult;
		TArray<FEFStatValue> Stats;
		TOptional<FEFResult> BoardResult;
		TArray<FEFLeaderboardEntry> Board;
		TOptional<FEFResult> ReadResult;
		TArray<uint8> ReadData;
		TOptional<FEFResult> MissingResult;
		TOptional<FEFResult> ListResult;
		TArray<FEFCloudFileInfo> Files;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<EFPlatformTestPrivate::FScopedPlatformTestSettings>();
	State->Game = MakeShared<EFTest::FScopedGameInstance>();

	UEFPlatformSubsystem* Platform = State->Game->GetSubsystem<UEFPlatformSubsystem>();
	UEFMessageSubsystem* Messages = State->Game->GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("the platform subsystem exists"), Platform) || !TestNotNull(TEXT("the message subsystem exists"), Messages))
	{
		return false;
	}
	UEFLocalPlatformProvider* Local = EFPlatformTestPrivate::IsolateLocalProvider(Platform, State->Game->Get());
	if (!TestNotNull(TEXT("the Local provider exists"), Local))
	{
		return false;
	}
	TestEqual(TEXT("Local serves achievements"), Platform->GetProviderName(EEFPlatformFeature::Achievements), UEFLocalPlatformProvider::ProviderName);
	TestEqual(TEXT("Local serves cloud storage when allowed"), Platform->GetProviderName(EEFPlatformFeature::CloudStorage), UEFLocalPlatformProvider::ProviderName);
	TestTrue(TEXT("the Local user is signed in"), Platform->GetLocalUser().bSignedIn);

	// The game says FirstBlood; the Local provider stores it as ACH_FIRST_BLOOD.
	State->Catalog.Reset(NewObject<UEFPlatformCatalog>());
	FEFPlatformCatalogEntry& Entry = State->Catalog->Achievements.AddDefaulted_GetRef();
	Entry.Id = TEXT("FirstBlood");
	Entry.DisplayName = FText::FromString(TEXT("First Blood"));
	Entry.ProviderIds.Add(UEFLocalPlatformProvider::ProviderName, TEXT("ACH_FIRST_BLOOD"));
	TestEqual(TEXT("the catalog is consistent"), State->Catalog->FindProblems().Num(), 0);
	Platform->SetCatalogOverride(State->Catalog.Get());
	TestEqual(TEXT("ids map to the provider"), Platform->ToProviderId(EEFPlatformCatalogKind::Achievement, TEXT("FirstBlood"), UEFLocalPlatformProvider::ProviderName), FString(TEXT("ACH_FIRST_BLOOD")));
	TestEqual(TEXT("unknown ids pass through"), Platform->ToProviderId(EEFPlatformCatalogKind::Stat, TEXT("Kills"), UEFLocalPlatformProvider::ProviderName), FString(TEXT("Kills")));

	State->UnlockListener = Messages->RegisterListener<FEFAchievementUnlockedMessage>(EFPlatformMessages::AchievementUnlocked.GetTag(),
		[State](FGameplayTag, const FEFAchievementUnlockedMessage& Message) { State->UnlockMessages.Add(Message.AchievementId); });

	Platform->UnlockAchievement(TEXT("FirstBlood"), [State](const FEFResult& Result) { State->Unlock = Result; });
	TestFalse(TEXT("a callback never runs before its call returns"), State->Unlock.IsSet());
	Platform->UpdateStat(TEXT("Kills"), 3, EEFStatUpdateMode::Increment, [State](const FEFResult& Result) { State->Kills1 = Result; });
	Platform->UpdateStat(TEXT("Kills"), 2, EEFStatUpdateMode::Increment, [State](const FEFResult& Result) { State->Kills2 = Result; });
	Platform->SubmitScore(TEXT("HighScore"), 100, [State](const FEFResult& Result) { State->Score1 = Result; });
	Platform->SubmitScore(TEXT("HighScore"), 250, [State](const FEFResult& Result) { State->Score2 = Result; });
	Platform->WriteCloudFile(TEXT("save.bin"), { 1, 2, 3 }, [State](const FEFResult& Result) { State->Write = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the writes"), [State]()
	{
		return State->Unlock.IsSet() && State->Kills1.IsSet() && State->Kills2.IsSet() && State->Score1.IsSet() && State->Score2.IsSet() && State->Write.IsSet();
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("unlock succeeds"), State->Unlock.IsSet() && State->Unlock->IsSuccess());
		TestTrue(TEXT("stat updates succeed"), State->Kills1.IsSet() && State->Kills1->IsSuccess() && State->Kills2.IsSet() && State->Kills2->IsSuccess());
		TestTrue(TEXT("scores are submitted"), State->Score1.IsSet() && State->Score1->IsSuccess() && State->Score2.IsSet() && State->Score2->IsSuccess());
		TestTrue(TEXT("the cloud file is written"), State->Write.IsSet() && State->Write->IsSuccess());
		TestTrue(TEXT("the unlock was announced on the message bus under the game's id"), State->UnlockMessages.Num() == 1 && State->UnlockMessages[0] == FName(TEXT("FirstBlood")));

		UEFPlatformSubsystem* LatentPlatform = State->Game->GetSubsystem<UEFPlatformSubsystem>();
		LatentPlatform->QueryAchievements([State](const FEFResult& Result, const TArray<FEFAchievementState>& Achievements) { State->AchievementsResult = Result; State->Achievements = Achievements; });
		LatentPlatform->QueryStats({ FName(TEXT("Kills")), FName(TEXT("Deaths")) }, [State](const FEFResult& Result, const TArray<FEFStatValue>& Stats) { State->StatsResult = Result; State->Stats = Stats; });
		LatentPlatform->QueryLeaderboard(TEXT("HighScore"), EEFLeaderboardRange::Top, 10, [State](const FEFResult& Result, const TArray<FEFLeaderboardEntry>& Board) { State->BoardResult = Result; State->Board = Board; });
		LatentPlatform->ReadCloudFile(TEXT("save.bin"), [State](const FEFResult& Result, const TArray<uint8>& Data) { State->ReadResult = Result; State->ReadData = Data; });
		LatentPlatform->ReadCloudFile(TEXT("missing.bin"), [State](const FEFResult& Result, const TArray<uint8>&) { State->MissingResult = Result; });
		LatentPlatform->ListCloudFiles([State](const FEFResult& Result, const TArray<FEFCloudFileInfo>& Files) { State->ListResult = Result; State->Files = Files; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the queries"), [State]()
	{
		return State->AchievementsResult.IsSet() && State->StatsResult.IsSet() && State->BoardResult.IsSet() && State->ReadResult.IsSet() && State->MissingResult.IsSet() && State->ListResult.IsSet();
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		if (TestEqual(TEXT("one achievement is known"), State->Achievements.Num(), 1))
		{
			const FEFAchievementState& Achievement = State->Achievements[0];
			TestEqual(TEXT("it comes back under the game's id"), Achievement.Id, FName(TEXT("FirstBlood")));
			TestEqual(TEXT("with the provider's id"), Achievement.ProviderId, FString(TEXT("ACH_FIRST_BLOOD")));
			TestTrue(TEXT("unlocked, with full progress and a time"), Achievement.bUnlocked && Achievement.Progress == 1.f && Achievement.UnlockTimeUtc.GetTicks() > 0);
			TestEqual(TEXT("the catalog supplies the display name"), Achievement.DisplayName.ToString(), FString(TEXT("First Blood")));
		}
		if (TestEqual(TEXT("both stats are returned"), State->Stats.Num(), 2))
		{
			TestEqual(TEXT("increments add up"), State->Stats[0].Value, int64(5));
			TestEqual(TEXT("a stat never written reads as 0"), State->Stats[1].Value, int64(0));
			TestEqual(TEXT("stats come back under the game's id"), State->Stats[0].Id, FName(TEXT("Kills")));
		}
		if (TestEqual(TEXT("both scores are on the board"), State->Board.Num(), 2))
		{
			TestTrue(TEXT("best first"), State->Board[0].Score == 250 && State->Board[0].Rank == 1 && State->Board[1].Score == 100 && State->Board[1].Rank == 2);
			TestTrue(TEXT("entries are the local user's"), State->Board[0].bIsLocalUser);
		}
		TestTrue(TEXT("the cloud file reads back"), State->ReadResult->IsSuccess() && State->ReadData == TArray<uint8>({ 1, 2, 3 }));
		TestTrue(TEXT("a missing cloud file fails with NotFound"), !State->MissingResult->IsSuccess() && State->MissingResult->HasCode(EFPlatformResultCodes::NotFound));
		TestTrue(TEXT("the cloud file is listed"), State->Files.Num() == 1 && State->Files[0].Name == TEXT("save.bin") && State->Files[0].SizeBytes == 3);
		TestTrue(TEXT("the profile was written to the test folder"), IFileManager::Get().FileExists(*FPaths::Combine(State->Settings->Root, TEXT("Profile.json"))));

		State->UnlockListener.Unregister();
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformWriteNowTest, "ExtendedFoundation.Platform.CloudFileAtOnce",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformWriteNowTest::RunTest(const FString& Parameters)
{
	const EFPlatformTestPrivate::FScopedPlatformTestSettings Settings;
	TSharedPtr<EFTest::FScopedGameInstance> Game = MakeShared<EFTest::FScopedGameInstance>();
	UEFLocalPlatformProvider* Local = Game->GetSubsystem<UEFLocalPlatformProvider>();
	if (!TestNotNull(TEXT("the Local provider exists"), Local))
	{
		return false;
	}
	UEFTestPlatformProvider* Plain = NewObject<UEFTestPlatformProvider>(Game->Get());
	TestTrue(TEXT("a store that cannot do it says so"), Plain->WriteCloudFileNow(TEXT("save.bin"), { 1 }).HasCode(EFResultCodes::NotAvailable));

	int32 Answers = 0;
	const auto Count = [&Answers](const FEFResult& Result) { Answers += Result.IsSuccess() ? 1 : 0; };
	const auto Read = [&Settings](const TCHAR* FileName)
	{
		TArray<uint8> Data;
		FFileHelper::LoadFileToArray(Data, *FPaths::Combine(Settings.Root, TEXT("Cloud"), FileName));
		return Data;
	};
	Local->WriteCloudFile(TEXT("save.bin"), { 1 }, Count);
	TestTrue(TEXT("this one is done when the call returns"), Local->WriteCloudFileNow(TEXT("save.bin"), { 2, 2 }).IsSuccess() && Read(TEXT("save.bin")) == TArray<uint8>({ 2, 2 }));
	Local->WriteCloudFile(TEXT("other.bin"), { 3 }, Count);
	TestTrue(TEXT("a name that leads out of the folder is refused"), Local->WriteCloudFileNow(TEXT("../save.bin"), { 4 }).HasCode(EFResultCodes::InvalidArgument));
	TestEqual(TEXT("the others still wait for their turn"), Answers, 0);

	Game.Reset();  // which finishes them
	TestEqual(TEXT("and are answered"), Answers, 2);
	TestTrue(TEXT("the older one has not come after the newer one"), Read(TEXT("save.bin")) == TArray<uint8>({ 2, 2 }));
	TestTrue(TEXT("another file is written as always"), Read(TEXT("other.bin")) == TArray<uint8>({ 3 }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformQueueTest, "ExtendedFoundation.Platform.QueuedWrites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformQueueTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		TSharedPtr<EFPlatformTestPrivate::FScopedPlatformTestSettings> Settings;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		TOptional<FEFResult> Dropped;
		TOptional<FEFResult> Kept1;
		TOptional<FEFResult> Kept2;
		TOptional<FEFResult> Query;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	State->Settings = MakeShared<EFPlatformTestPrivate::FScopedPlatformTestSettings>();
	GetMutableDefault<UEFPlatformSettings>()->MaxQueuedWrites = 2;
	State->Game = MakeShared<EFTest::FScopedGameInstance>();

	UEFPlatformSubsystem* Platform = State->Game->GetSubsystem<UEFPlatformSubsystem>();
	if (!TestNotNull(TEXT("the platform subsystem exists"), Platform))
	{
		return false;
	}
	UEFLocalPlatformProvider* Local = EFPlatformTestPrivate::IsolateLocalProvider(Platform, State->Game->Get());
	if (!TestNotNull(TEXT("the Local provider exists"), Local))
	{
		return false;
	}

	// No provider at all: writes wait, reads fail.
	Platform->UnregisterProvider(Local);
	TestFalse(TEXT("nothing serves achievements"), Platform->IsFeatureAvailable(EEFPlatformFeature::Achievements));

	AddExpectedMessage(TEXT("the write queue is full"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Platform->UnlockAchievement(TEXT("A"), [State](const FEFResult& Result) { State->Dropped = Result; });
	Platform->UnlockAchievement(TEXT("B"), [State](const FEFResult& Result) { State->Kept1 = Result; });
	Platform->SubmitScore(TEXT("Board"), 10, [State](const FEFResult& Result) { State->Kept2 = Result; });
	TestEqual(TEXT("the queue holds at most two writes"), Platform->GetQueuedWriteCount(), 2);
	Platform->QueryAchievements([State](const FEFResult& Result, const TArray<FEFAchievementState>&) { State->Query = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the dropped write and the read"), [State]() { return State->Dropped.IsSet() && State->Query.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the oldest write is dropped with QueueFull"), State->Dropped->HasCode(EFPlatformResultCodes::QueueFull));
		TestTrue(TEXT("reads are not queued"), State->Query->HasCode(EFResultCodes::NotAvailable));
		TestFalse(TEXT("queued writes wait"), State->Kept1.IsSet() || State->Kept2.IsSet());

		// A provider arrives: the queue drains on its own.
		UEFPlatformSubsystem* LatentPlatform = State->Game->GetSubsystem<UEFPlatformSubsystem>();
		LatentPlatform->RegisterProvider(State->Game->Get()->GetSubsystem<UEFLocalPlatformProvider>());
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the queued writes"), [State]() { return State->Kept1.IsSet() && State->Kept2.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("queued writes are sent once a provider can take them"), State->Kept1->IsSuccess() && State->Kept2->IsSuccess());
		TestEqual(TEXT("the queue is empty"), State->Game->GetSubsystem<UEFPlatformSubsystem>()->GetQueuedWriteCount(), 0);
		State->Game.Reset();
		State->Settings.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformKeptQueueTest, "ExtendedFoundation.Platform.QueuedWritesBetweenSessions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformKeptQueueTest::RunTest(const FString& Parameters)
{
	using EFPlatformTestPrivate::FTestGame;
	struct FState
	{
		EFPlatformTestPrivate::FTestSettings Test;
		TGuardValue<bool> Broadcast{ GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true };
		TStrongObjectPtr<UEFPlatformCatalog> Catalog{ NewObject<UEFPlatformCatalog>() };
		TStrongObjectPtr<UEFTestAsyncAction> Listener{ NewObject<UEFTestAsyncAction>() };
		TSharedPtr<FTestGame> LastGame;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UEFPlatformSettings* Settings = GetMutableDefault<UEFPlatformSettings>();
	const TArray<EEFPlatformFeature> Features = { EEFPlatformFeature::Achievements, EEFPlatformFeature::Stats, EEFPlatformFeature::Leaderboards };
	const FString File = FPaths::Combine(State->Test.Settings.Root, TEXT("QueuedWrites.json"));
	const auto IsFileThere = [File]() { return IFileManager::Get().FileExists(*File); };
	const FString Kept(EFPlatformResultCodes::KeptForNextSession);

	// No store is ready before the game ends.
	TSharedPtr<TArray<FString>> Answers;
	{
		FTestGame Game;
		UEFPlatformSubsystem* Platform = Game.Get();
		Answers = Game.Results;
		FEFStatUpdate Kills, Best;
		Kills.Id = TEXT("Kills");
		Kills.Value = 3;
		Kills.Mode = EEFStatUpdateMode::Increment;
		Best.Id = TEXT("Best");
		Best.Value = -7;
		Best.Mode = EEFStatUpdateMode::Set;
		Platform->UnlockAchievement(TEXT("First"), Game.Record());
		Platform->SetAchievementProgress(TEXT("Half"), .5f, Game.Record());
		Platform->UpdateStats({ Kills, Best }, Game.Record());
		Platform->SubmitScore(TEXT("Arena"), 9007199254740993, Game.Record());  // more than a JSON number can hold
		auto* Node = UEFAsyncUnlockAchievement::UnlockAchievement(Game.Game.Get(), TEXT("Node"));
		Node->OnFailure.AddDynamic(State->Listener.Get(), &UEFTestAsyncAction::ReceivePlatformFailure);
		Node->Activate();
		UEFAsyncUnlockAchievement::UnlockAchievement(Game.Game.Get(), TEXT("Impatient"), 60.f)->Activate();
		auto* Cancelled = UEFAsyncUnlockAchievement::UnlockAchievement(Game.Game.Get(), TEXT("Cancelled"));
		Cancelled->Activate();
		Cancelled->Cancel();

		TestFalse(TEXT("nothing is written at once"), IsFileThere());
		FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Broadcast();
		TestTrue(TEXT("a phone may end the app in the background, so there it is"), IsFileThere());
		FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Broadcast();
		FTestGame Second;
		TestEqual(TEXT("a second copy of the game leaves the file to the first"), Second.Get()->GetQueuedWriteCount(), 0);
	}
	TestEqual(TEXT("each caller hears that it need not repeat the call"), FString::Join(*Answers, TEXT(" ")), FString::Join(TArray<FString>({ Kept, Kept, Kept, Kept }), TEXT(" ")));
	TestTrue(TEXT("and so does a node"), State->Listener->FailureCount == 1 && State->Listener->LastFailure.Code == Kept);
	{
		FTestGame Game;
		TestEqual(TEXT("they wait, but not for a node with a timeout or a cancelled one"), Game.Get()->GetQueuedWriteCount(), 5);
	}
	{
		FTestGame Game;
		FEFPlatformCatalogEntry& Entry = State->Catalog->Achievements.AddDefaulted_GetRef();
		Entry.Id = TEXT("First");
		Entry.ProviderIds.Add(TEXT("Steam"), TEXT("ACH_FIRST"));
		Game.Get()->SetCatalogOverride(State->Catalog.Get());
		const auto Told = MakeShared<TArray<FString>>();
		UEFMessageSubsystem* Bus = Game.Game.GetSubsystem<UEFMessageSubsystem>();
		Bus->RegisterListener<FEFAchievementUnlockedMessage>(EFPlatformMessages::AchievementUnlocked,
			[Told](FGameplayTag, const FEFAchievementUnlockedMessage& Event) { Told->Add(Event.AchievementId.ToString()); });
		Bus->RegisterListener<FEFAchievementProgressMessage>(EFPlatformMessages::AchievementProgressSubmitted,
			[Told](FGameplayTag, const FEFAchievementProgressMessage& Event) { Told->Add(FString::Printf(TEXT("%s %.2f"), *Event.AchievementId.ToString(), Event.Progress)); });
		Bus->RegisterListener<FEFStatsSubmittedMessage>(EFPlatformMessages::StatsSubmitted,
			[Told](FGameplayTag, const FEFStatsSubmittedMessage& Event) { Told->Add(FString::Printf(TEXT("%d stats"), Event.StatIds.Num())); });
		Bus->RegisterListener<FEFScoreSubmittedMessage>(EFPlatformMessages::ScoreSubmitted,
			[Told](FGameplayTag, const FEFScoreSubmittedMessage& Event) { Told->Add(Event.LeaderboardId.ToString()); });

		UEFTestPlatformProvider* Steam = Game.Add(TEXT("Steam"), Features);
		Game.Get()->UnlockAchievement(TEXT("New"));
		TestEqual(TEXT("the older ones go first, in their order, with the ids that the store has now"), Steam->TakeCalls(),
			TEXT("Unlock ACH_FIRST, Progress Half, Kills 3 Best -7, Score Arena 9007199254740993, Unlock Node, Unlock New"));
		TestTrue(TEXT("a stat is still set or increased"), Steam->LastUpdates.Num() == 2
			&& Steam->LastUpdates[0].Mode == EEFStatUpdateMode::Increment && Steam->LastUpdates[1].Mode == EEFStatUpdateMode::Set);
		TestEqual(TEXT("the game hears of each, once"), FString::Join(*Told, TEXT(", ")), TEXT("First, Half 0.50, 2 stats, Arena, Node, New"));
		TestFalse(TEXT("and they have left the file"), IsFileThere());
	}

	// What belongs to an account waits for that account.
	const auto QueueFor = [&Features](const TCHAR* Account, FName AchievementId)
	{
		FTestGame Game;
		Game.Add(TEXT("EOS"), Features, /*bReady*/ false)->Account = Account;
		Game.Get()->UnlockAchievement(AchievementId);
	};
	QueueFor(TEXT("Player1"), TEXT("Mine"));
	{
		FTestGame Game;
		UEFTestPlatformProvider* Eos = Game.Add(TEXT("EOS"), Features);
		Eos->Account = TEXT("player1");  // somebody else: ids can differ only in case
		Game.Get()->FlushQueuedWrites();
		Game.Get()->UnlockAchievement(TEXT("Theirs"));
		TestEqual(TEXT("another player does not get it"), Eos->TakeCalls(), TEXT("Unlock Theirs"));
		TestTrue(TEXT("and it has not left the file for that"), IsFileThere());
		TestEqual(TEXT("their sign-out does not cancel it"), Game.Get()->DiscardQueuedWritesForProvider(TEXT("EOS"), Eos->Account), 0);
	}
	{
		FTestGame Game;
		UEFTestPlatformProvider* Eos = Game.Add(TEXT("EOS"), Features);
		Eos->Account = TEXT("Player1");
		Game.Get()->FlushQueuedWrites();
		TestEqual(TEXT("its own player does"), Eos->TakeCalls(), TEXT("Unlock Mine"));
	}
	QueueFor(TEXT("Player1"), TEXT("Mine"));
	TestTrue(TEXT("another one waits"), IsFileThere());
	{
		FTestGame Game;
		TestEqual(TEXT("signing out cancels those of earlier sessions too"), Game.Get()->DiscardQueuedWritesForProvider(TEXT("EOS"), TEXT("Player1")), 1);
	}
	TestFalse(TEXT("for good"), IsFileThere());

	// However many sessions it takes, each store gets a write once, and the one that serves it speaks for it.
	Settings->AlsoSendTo = { { EEFPlatformFeature::Stats, TEXT("EOS") }, { EEFPlatformFeature::Achievements, TEXT("EOS") } };
	{
		FTestGame Game;
		Game.Add(TEXT("Steam"), Features, /*bReady*/ false);
		Game.Add(TEXT("EOS"), Features, /*bReady*/ false);
		Game.Get()->UpdateStat(TEXT("Kills"), 1, EEFStatUpdateMode::Increment);
		Game.Get()->UnlockAchievement(TEXT("Both"));
	}
	const auto Play = [&Features](const bool bSteamReady, const bool bSteamAnswers)
	{
		FTestGame Game;
		UEFTestPlatformProvider* Steam = Game.Add(TEXT("Steam"), Features, bSteamReady);
		UEFTestPlatformProvider* Eos = Game.Add(TEXT("EOS"), Features);
		Steam->bHold = !bSteamAnswers;
		const auto Unlocks = MakeShared<int32>(0);
		Game.Game.GetSubsystem<UEFMessageSubsystem>()->RegisterListener<FEFAchievementUnlockedMessage>(EFPlatformMessages::AchievementUnlocked,
			[Unlocks](FGameplayTag, const FEFAchievementUnlockedMessage&) { ++*Unlocks; });
		Game.Get()->FlushQueuedWrites();
		return FString::Printf(TEXT("Steam: %s. EOS: %s. Announced: %d"), *Steam->TakeCalls(), *Eos->TakeCalls(), *Unlocks);
	};
	TestEqual(TEXT("the store that is ready gets both"), Play(/*bSteamReady*/ false, true), TEXT("Steam: . EOS: Kills 1, Unlock Both. Announced: 1"));
	TestEqual(TEXT("the other one in the next session"), Play(true, /*bSteamAnswers*/ false), TEXT("Steam: Kills 1, Unlock Both. EOS: . Announced: 0"));
	TestEqual(TEXT("and again what it has not confirmed"), Play(true, true), TEXT("Steam: Unlock Both. EOS: . Announced: 0"));
	Settings->AlsoSendTo.Reset();
	{
		FTestGame Game;
		Game.Add(TEXT("Steam"), Features, /*bReady*/ false);
		UEFTestPlatformProvider* Companion = Game.Add(TEXT("Discord"), Features, /*bReady*/ true, /*bCompanion*/ true);
		Game.Get()->UpdateStat(TEXT("Kills"), 2, EEFStatUpdateMode::Increment);
		TestEqual(TEXT("a companion does not wait for the store"), Companion->TakeCalls(), TEXT("Kills 2"));
	}
	{
		FTestGame Game;
		UEFTestPlatformProvider* Companion = Game.Add(TEXT("Discord"), Features, /*bReady*/ true, /*bCompanion*/ true);
		Game.Get()->FlushQueuedWrites();
		TestEqual(TEXT("it has the write, also when it stands in for the store later"), Companion->TakeCalls(), TEXT(""));
	}
	TestFalse(TEXT("nothing waits any more"), IsFileThere());

	// Without an answer, the store may have got it or not.
	{
		FTestGame Game;
		Game.Get()->UnlockAchievement(TEXT("Again"));
		Game.Get()->UpdateStat(TEXT("Kills"), 9, EEFStatUpdateMode::Increment);
	}
	AddExpectedMessage(TEXT("from an earlier session went to Steam, which answered"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2, false);
	{
		FTestGame Game;
		UEFTestPlatformProvider* Steam = Game.Add(TEXT("Steam"), Features);
		Steam->bHold = true;
		Game.Get()->FlushQueuedWrites();
		TestEqual(TEXT("both are sent"), Steam->TakeCalls(), TEXT("Unlock Again, Kills 9"));
		TestTrue(TEXT("what is not confirmed is back in the file at once"), IsFileThere());
	}
	{
		FTestGame Game;
		UEFTestPlatformProvider* Steam = Game.Add(TEXT("Steam"), Features);
		Steam->bHold = true;
		Game.Get()->FlushQueuedWrites();
		TestEqual(TEXT("an achievement is sent again, a stat would count twice"), Steam->TakeCalls(), TEXT("Unlock Again"));
		if (TestTrue(TEXT("the store holds its answer"), !!Steam->PendingReply))
		{
			Steam->PendingReply(FEFResult::TimedOut(Steam->Store, 1.f));
		}
	}
	{
		FTestGame Game;
		UEFTestPlatformProvider* Steam = Game.Add(TEXT("Steam"), Features);
		Steam->bFails = true;
		Game.Get()->FlushQueuedWrites();
		TestEqual(TEXT("and again after a timeout"), Steam->TakeCalls(), TEXT("Unlock Again"));
	}
	TestFalse(TEXT("but not after a clear no"), IsFileThere());

	// A file that something else has changed.
	AddExpectedMessage(TEXT("QueuedWrites.json is damaged"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	FFileHelper::SaveStringToFile(TEXT("{ \"writes\": [ { \"type\": \"Unl"), *File);
	{
		FTestGame Game;
		TestEqual(TEXT("half a file says nothing"), Game.Get()->GetQueuedWriteCount(), 0);
	}
	TestFalse(TEXT("and does not stay"), IsFileThere());
	FFileHelper::SaveStringToFile(FString(TEXT("{ \"writes\": [ 7, { \"type\": \"Unlock\", \"id\": \"NoTarget\" },"))
		+ TEXT("{ \"type\": \"Dance\", \"id\": \"A\", \"targets\": [ {} ] },")
		+ TEXT("{ \"type\": \"Score\", \"id\": \"B\", \"score\": \"many\", \"targets\": [ {} ] },")
		+ TEXT("{ \"type\": \"Stats\", \"stats\": [ { \"id\": \"C\" } ], \"targets\": [ {} ] },")
		+ TEXT("{ \"type\": \"Unlock\", \"id\": \"NoStore\", \"targets\": [ { \"extra\": true } ] },")
		+ TEXT("{ \"type\": \"Unlock\", \"id\": \"Good\", \"targets\": [ {} ] } ] }"), *File);
	{
		FTestGame Game;
		UEFTestPlatformProvider* Steam = Game.Add(TEXT("Steam"), Features);
		Game.Get()->FlushQueuedWrites();
		TestEqual(TEXT("only what can be used is"), Steam->TakeCalls(), TEXT("Unlock Good"));
	}

	Settings->bKeepQueuedWrites = false;
	{
		FTestGame Game;
		Answers = Game.Results;
		Game.Get()->UnlockAchievement(TEXT("Lost"), Game.Record());
	}
	TestEqual(TEXT("without the setting the write is cancelled"), Answers->Last(), FString(EFResultCodes::Cancelled));
	TestFalse(TEXT("and not written down"), IsFileThere());
	Settings->bKeepQueuedWrites = true;

	// While the game runs, the queue looks after the file by itself.
	State->LastGame = MakeShared<FTestGame>();
	State->LastGame->Get()->UnlockAchievement(TEXT("Waiting"));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the file, in case the game crashes"), IsFileThere));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([State, Features]() { State->LastGame->Add(TEXT("Steam"), Features); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the store"), [State]() { return State->LastGame->Added[0]->Unlocks.Num() > 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, IsFileThere]()
	{
		TestFalse(TEXT("the file goes as soon as nothing waits"), IsFileThere());
		State->LastGame.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformQueueCancellationTest, "ExtendedFoundation.Platform.CancelQueuedWrite",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformQueueCancellationTest::RunTest(const FString& Parameters)
{
	struct FState
	{
		EFPlatformTestPrivate::FScopedPlatformTestSettings Settings;
		EFTest::FScopedGameInstance Game;
		TStrongObjectPtr<UEFTestAsyncAction> Listener{ NewObject<UEFTestAsyncAction>() };
		TSharedRef<TOptional<FEFResult>> Retry = MakeShared<TOptional<FEFResult>>();
		TOptional<int64> Balance;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	UEFPlatformSubsystem* Platform = State->Game.GetSubsystem<UEFPlatformSubsystem>();
	if (!TestNotNull(TEXT("platform"), Platform)) return false;
	UEFLocalPlatformProvider* Local = EFPlatformTestPrivate::IsolateLocalProvider(Platform, State->Game.Get());
	if (!TestNotNull(TEXT("local"), Local)) return false;
	Platform->UnregisterProvider(Local);
	Platform->SetCatalogOverride(NewObject<UEFPlatformCatalog>());
	GetMutableDefault<UEFPlatformSettings>()->MaxQueuedWrites = 8;

	// Even identical writes are independent. A C++ retry must survive cancellation of the nodes.
	UGameInstance* Context = State->Game.Get();
	auto* Cancelled = UEFAsyncUpdateStat::UpdateStat(Context, TEXT("XP"), 10, EEFStatUpdateMode::Increment);
	Cancelled->OnFailure.AddDynamic(State->Listener.Get(), &UEFTestAsyncAction::ReceivePlatformFailure);
	Cancelled->Activate();
	Platform->UpdateStat(TEXT("XP"), 10, EEFStatUpdateMode::Increment, [Retry = State->Retry](const FEFResult& Result) { *Retry = Result; });
	auto* Expiring = UEFAsyncUpdateStat::UpdateStat(Context, TEXT("XP"), 10, EEFStatUpdateMode::Increment, 0.01f);
	Expiring->OnFailure.AddDynamic(State->Listener.Get(), &UEFTestAsyncAction::ReceivePlatformFailure);
	Expiring->Activate();
	TestEqual(TEXT("three independent writes"), Platform->GetQueuedWriteCount(), 3);
	Cancelled->Cancel();
	Cancelled->Cancel();
	TestEqual(TEXT("cancel takes only its own write"), Platform->GetQueuedWriteCount(), 2);
	TestTrue(TEXT("one cancellation"), State->Listener->FailureCount == 1 && State->Listener->LastFailure.IsCancelled());

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("write timeout"), [State]()
	{
		return State->Listener->FailureCount >= 2;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		auto* Queue = State->Game.GetSubsystem<UEFPlatformSubsystem>();
		TestTrue(TEXT("timeout reported"), State->Listener->LastFailure.IsTimedOut());
		TestFalse(TEXT("no blind retry advice for an increment"), State->Listener->LastFailure.bRetryable);
		TestEqual(TEXT("only the retry remains"), Queue->GetQueuedWriteCount(), 1);
		Queue->RegisterProvider(State->Game.GetSubsystem<UEFLocalPlatformProvider>());
		Queue->FlushQueuedWrites();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("independent increment"), [State]() { return State->Retry->IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("retry succeeded"), State->Retry->IsSet() && State->Retry->GetValue().IsSuccess());
		auto* Queue = State->Game.GetSubsystem<UEFPlatformSubsystem>();
		Queue->QueryStats({ TEXT("XP") }, [State](const FEFResult& Result, const TArray<FEFStatValue>& Stats)
		{
			State->Balance = Result.IsSuccess() && Stats.Num() == 1 ? Stats[0].Value : -1;
		});
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("XP readback"), [State]() { return State->Balance.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestEqual(TEXT("only one increment applied"), State->Balance.Get(-1), int64(10));
		TestEqual(TEXT("each node failed once"), State->Listener->FailureCount, 2);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformQueueOwnerTest, "ExtendedFoundation.Platform.QueuedWriteAccounts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformQueueOwnerTest::RunTest(const FString& Parameters)
{
	EFPlatformTestPrivate::FScopedPlatformTestSettings TestSettings;
	UEFPlatformSettings* Settings = GetMutableDefault<UEFPlatformSettings>();
	TGuardValue<bool> DisableLocalFallback(Settings->bLocalFallbackInEditor, false);
	TGuardValue<TArray<FName>> UseRegistrationOrder(Settings->ProviderOrder, TArray<FName>());
	EFTest::FScopedGameInstance Game;
	UEFPlatformSubsystem* Platform = Game.GetSubsystem<UEFPlatformSubsystem>();
	if (!TestNotNull(TEXT("the platform subsystem exists"), Platform))
	{
		return false;
	}
	EFPlatformTestPrivate::IsolateLocalProvider(Platform, Game.Get());
	TStrongObjectPtr<UEFTestPlatformProvider> First(NewObject<UEFTestPlatformProvider>(Game.Get()));
	TStrongObjectPtr<UEFTestPlatformProvider> Second(NewObject<UEFTestPlatformProvider>(Game.Get()));
	First->Store = TEXT("OtherStore");
	First->Account = TEXT("playfab-account");
	First->bHandlesAchievements = false;
	Second->Store = TEXT("AchievementStore");
	Platform->RegisterProvider(First.Get());
	Platform->RegisterProvider(Second.Get());
	Platform->SetCatalogOverride(NewObject<UEFPlatformCatalog>());

	// A login on a service without achievements must not cancel a future EOS unlock.
	const TSharedRef<TArray<FEFResult>> Results = MakeShared<TArray<FEFResult>>();
	const auto Collect = [Results](const FEFResult& Result) { Results->Add(Result); };
	Platform->UnlockAchievement(TEXT("BeforeLogin"), Collect);
	TestEqual(TEXT("the achievement waits for sign-in"), Platform->GetQueuedWriteCount(), 1);
	TestEqual(TEXT("unrelated sign-out leaves it queued"), Platform->DiscardQueuedWritesForUser(First->Account), 0);
	Second->Account = TEXT("eos-account");
	Second->bReady = true;
	Platform->FlushQueuedWrites();
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("delivered once to the achievement provider"), Second->Unlocks.Num(), 1);

	// Even matching account strings from two different stores are distinct.
	Second->bReady = false;
	First->bHandlesAchievements = true;
	First->Account = Second->Account;
	Settings->FeatureProviders.Add(EEFPlatformFeature::Achievements, Second->Store);
	Platform->UnlockAchievement(TEXT("Preferred"), Collect);
	TestEqual(TEXT("sign-out is provider-scoped"), Platform->DiscardQueuedWritesForProvider(First->Store, First->Account), 0);
	First->bReady = true;
	Platform->UnregisterProvider(Second.Get());
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("no cross-store fallback for a bound write"), First->Unlocks.Num(), 0);
	Platform->RegisterProvider(Second.Get());
	Second->bReady = true;
	Second->Account.Reset();
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("a bound write requires a verifiable identity"), Platform->GetQueuedWriteCount(), 1);
	Second->Account = First->Account;
	Platform->FlushQueuedWrites();
	TestTrue(TEXT("the same account receives the preferred-store unlock"),
		Second->Unlocks.Num() == 2 && Second->Unlocks[1] == TEXT("Preferred"));

	First->bReady = Second->bReady = false;
	Platform->UnlockAchievement(TEXT("OldAccount"), Collect);
	Second->Account = TEXT("EOS-account"); // A different account even if FString operators would ignore case.
	Second->bReady = true;
	AddExpectedMessage(TEXT("because the active user changed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("a real account switch cancels the write"), Platform->GetQueuedWriteCount(), 0);
	TestEqual(TEXT("the new user receives no unlock"), Second->Unlocks.Num(), 2);

	Second->bReady = false;
	Platform->UnlockAchievement(TEXT("SignedOut"), Collect);
	TestEqual(TEXT("a case-distinct id cannot discard the write"),
		Platform->DiscardQueuedWritesForProvider(Second->Store, First->Account), 0);
	TestEqual(TEXT("explicit sign-out cancels that account's write"),
		Platform->DiscardQueuedWritesForProvider(Second->Store, Second->Account), 1);
	TestEqual(TEXT("all callbacks are deferred"), Results->Num(), 0);
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("four queue callbacks"), [Results]() { return Results->Num() >= 4; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Results]()
	{
		TestEqual(TEXT("each write answered once"), Results->Num(), 4);
		TestEqual(TEXT("two sent"), Results->FilterByPredicate([](const FEFResult& R) { return R.IsSuccess(); }).Num(), 2);
		TestEqual(TEXT("two cancelled"), Results->FilterByPredicate([](const FEFResult& R) { return R.IsCancelled(); }).Num(), 2);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformDiscardQueueTest, "ExtendedFoundation.Platform.DiscardQueuedWritesAndProviderOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformDiscardQueueTest::RunTest(const FString& Parameters)
{
	// Verify default ProviderOrder includes Firebase before Local (Foundation 1.4).
	const UEFPlatformSettings* DefaultSettings = GetDefault<UEFPlatformSettings>();
	const int32 FirebaseIdx = DefaultSettings->ProviderOrder.IndexOfByKey(FName(TEXT("Firebase")));
	const int32 LocalIdx = DefaultSettings->ProviderOrder.IndexOfByKey(FName(TEXT("Local")));
	TestTrue(TEXT("Firebase is in default ProviderOrder"), FirebaseIdx != INDEX_NONE);
	TestTrue(TEXT("Firebase precedes Local in ProviderOrder"), FirebaseIdx < LocalIdx);

	struct FState
	{
		TSharedPtr<EFTest::FScopedGameInstance> Game = MakeShared<EFTest::FScopedGameInstance>();
		TOptional<FEFResult> DiscardedResult;
	};
	const TSharedRef<FState> State = MakeShared<FState>();

	UEFPlatformSubsystem* Platform = State->Game->GetSubsystem<UEFPlatformSubsystem>();
	// Unregister all providers so the write queues.
	for (UEFPlatformProviderSubsystem* P : Platform->GetProviders())
	{
		Platform->UnregisterProvider(P);
	}
	Platform->UnlockAchievement(TEXT("QueuedAch"), [State](const FEFResult& Result) { State->DiscardedResult = Result; });
	TestEqual(TEXT("1 write queued"), Platform->GetQueuedWriteCount(), 1);
	TestEqual(TEXT("discarded 1 write"), Platform->DiscardAllQueuedWrites(), 1);
	TestEqual(TEXT("queue empty after discard"), Platform->GetQueuedWriteCount(), 0);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("discarded callback"), [State]() { return State->DiscardedResult.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("discarded write answered Cancelled"), State->DiscardedResult->IsCancelled());
		State->Game.Reset();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformWriteReportTest, "ExtendedFoundation.Platform.WriteStatus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformWriteReportTest::RunTest(const FString& Parameters)
{
	const auto Test = MakeShared<EFPlatformTestPrivate::FTestPlatform>();
	auto* Store = Test->Add(TEXT("TestWriteStatus"), { EEFPlatformFeature::Stats }, false);
	Store->Account = TEXT("sensitive-account");
	auto Read = []()
	{
		for (const FEFServiceStatus& Status : FEFServiceStatusRegistry::Collect())
		{
			if (const FString* Detail = Status.Details.Find(TEXT("Writes / TestWriteStatus"))) return *Detail;
		}
		return FString();
	};
	auto* Queued = UEFAsyncUpdateStat::UpdateStat(Test->Game.Get(), TEXT("PrivateStat"), 123);
	Queued->Activate();
	const FString Waiting = Read();
	TestTrue(TEXT("queued item and age"), Waiting.Contains(TEXT("pending 1, oldest ")));
	TestFalse(TEXT("no account or request data"), Waiting.Contains(Store->Account) || Waiting.Contains(TEXT("PrivateStat")));
	Queued->Cancel();
	TestTrue(TEXT("pre-dispatch cancellation"), Read().Contains(TEXT("cancelled before dispatch 1")));

	Store->bReady = true;
	auto* Dispatched = UEFAsyncUpdateStat::UpdateStat(Test->Game.Get(), TEXT("PrivateStat"), 123);
	Dispatched->Activate();
	// The provider callback is deferred until the next tick. Cancel before it reaches the node.
	Dispatched->Cancel();
	TestTrue(TEXT("outcome unknown"), Read().Contains(TEXT("unknown after dispatch 1, late replies 0")));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("late reply counted"), [Test, Read]()
	{
		return Test->Get()->GetQueuedWriteCount() == 0 && Read().Contains(TEXT("unknown after dispatch 1, late replies 1"));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformCancelCopiesTest, "ExtendedFoundation.Platform.CancelQueuedCopies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformCancelCopiesTest::RunTest(const FString& Parameters)
{
	const auto Test = MakeShared<EFPlatformTestPrivate::FTestPlatform>();
	GetMutableDefault<UEFPlatformSettings>()->MaxQueuedWrites = 8;
	GetMutableDefault<UEFPlatformSettings>()->AlsoSendTo = { { EEFPlatformFeature::Stats, TEXT("EOS") } };
	Test->Get()->SetCatalogOverride(NewObject<UEFPlatformCatalog>());
	auto* Steam = Test->Add(TEXT("Steam"), { EEFPlatformFeature::Stats }, false);
	auto* Eos = Test->Add(TEXT("EOS"), { EEFPlatformFeature::Stats }, false);
	auto* Cancelled = UEFAsyncUpdateStat::UpdateStat(Test->Game.Get(), TEXT("XP"), 1, EEFStatUpdateMode::Increment);
	Cancelled->Activate();
	// Before sign-in either store can serve the primary request. The queue also
	// reserves each store's delivery if the other one becomes ready first.
	TestEqual(TEXT("one unassigned primary and two store copies"), Test->Get()->GetQueuedWriteCount(), 3);
	const auto HasWriteStatus = [](const TCHAR* Detail)
	{
		for (const FEFServiceStatus& Status : FEFServiceStatusRegistry::Collect())
		{
			const FString* Primary = Status.Details.Find(TEXT("Writes / Unassigned"));
			const FString* Usual = Status.Details.Find(TEXT("Writes / Steam"));
			const FString* Listed = Status.Details.Find(TEXT("Writes / EOS"));
			if (Primary && Usual && Listed && Primary->Contains(Detail) && Usual->Contains(Detail) && Listed->Contains(Detail))
			{
				return true;
			}
		}
		return false;
	};
	TestTrue(TEXT("each destination has exactly one outstanding request"), HasWriteStatus(TEXT("pending 1,")));
	Cancelled->Cancel();
	TestEqual(TEXT("primary and both copies removed"), Test->Get()->GetQueuedWriteCount(), 0);
	TestTrue(TEXT("all three entries cancelled before dispatch"), HasWriteStatus(TEXT("cancelled before dispatch 1,")));

	Steam->bReady = true;
	const auto Node = MakeShared<TStrongObjectPtr<UEFAsyncUpdateStat>>(
		UEFAsyncUpdateStat::UpdateStat(Test->Game.Get(), TEXT("XP"), 2, EEFStatUpdateMode::Increment, 5.f));
	Node->Get()->Activate();
	TestEqual(TEXT("only the second write went to Steam"), Steam->TakeCalls(), TEXT("XP 2"));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("primary completion"), [Node]() { return Node->Get()->IsFinished(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Eos]()
	{
		TestEqual(TEXT("the extra store still has its copy"), Test->Get()->GetQueuedWriteCount(), 1);
		Eos->bReady = true;
		Test->Get()->FlushQueuedWrites();
		TestEqual(TEXT("only the second write went to EOS"), Eos->TakeCalls(), TEXT("XP 2"));
		TestEqual(TEXT("queue is empty"), Test->Get()->GetQueuedWriteCount(), 0);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformMessageLifecycleTest, "ExtendedFoundation.Platform.MessageLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformMessageLifecycleTest::RunTest(const FString& Parameters)
{
	TGuardValue<bool> Broadcast(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true);
	EFPlatformTestPrivate::FTestPlatform Test;
	auto* Platform = Test.Get();
	auto* Bus = Test.Game.GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Message subsystem"), Bus)) return false;
	Bus->bRequireRegisteredChannels = true;

	const auto Changes = MakeShared<FString>();
	Bus->RegisterListener<FEFPlatformProviderMessage>(EFPlatformMessages::ProvidersChanged,
		[Changes](FGameplayTag, const FEFPlatformProviderMessage& Change)
		{
			*Changes += (Change.bRegistered ? TEXT("+") : TEXT("-")) + Change.Provider.ToString();
		});
	auto* Store = Test.Add(TEXT("Steam"), { EEFPlatformFeature::Stats, EEFPlatformFeature::Achievements });
	Store->Account = TEXT("Player");
	Platform->RegisterProvider(Store);
	Platform->UnregisterProvider(Store);
	Platform->UnregisterProvider(Store);
	Platform->RegisterProvider(Store);
	TestEqual(TEXT("Only actual transitions"), *Changes, TEXT("+Steam-Steam+Steam"));

	const auto Matches = MakeShared<TArray<FName>>();
	Bus->RegisterListenerFrom<FEFPlatformMatchFoundMessage>(Platform, EFPlatformMessages::MatchFound,
		[Matches](FGameplayTag, const FEFPlatformMatchFoundMessage& Event) { Matches->Add(Event.Provider); });
	Platform->NotifyMatchFound(NAME_None);
	Platform->NotifyMatchFound(TEXT("EOS"));
	Platform->NotifyMatchFound(TEXT("PlayFab"));
	Platform->NotifyMatchFound(TEXT("EOS"));
	{
		TGuardValue<bool> Silent(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, false);
		Platform->NotifyMatchFound(TEXT("EOS"));
	}
	TestTrue(TEXT("Providers own match identity, the platform owns routing and opt-out"),
		*Matches == TArray<FName>{ TEXT("EOS"), TEXT("PlayFab"), TEXT("EOS") });

	const auto Overlays = MakeShared<FString>();
	Bus->RegisterListener<FEFPlatformOverlayMessage>(EFPlatformMessages::OverlayChanged,
		[Overlays](FGameplayTag, const FEFPlatformOverlayMessage& Event)
		{
			*Overlays += (Event.bActive ? TEXT("+") : TEXT("-")) + Event.Provider.ToString();
		});
	Platform->NotifyOverlayChanged(TEXT("Steam"), false);
	Platform->NotifyOverlayChanged(TEXT("Steam"), true);
	Platform->NotifyOverlayChanged(TEXT("Steam"), true);
	Platform->NotifyOverlayChanged(TEXT("EOS"), true);
	Platform->NotifyOverlayChanged(TEXT("Steam"), false);
	{
		TGuardValue<bool> Silent(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, false);
		Platform->NotifyOverlayChanged(TEXT("EOS"), false);
	}
	Platform->NotifyOverlayChanged(TEXT("EOS"), false);
	TestEqual(TEXT("Independent stores and no replay when re-enabled"), *Overlays, TEXT("+Steam+EOS-Steam"));

	const auto Progress = MakeShared<TArray<float>>();
	const auto Unlocks = MakeShared<int32>(0);
	Bus->RegisterListener<FEFAchievementProgressMessage>(EFPlatformMessages::AchievementProgressSubmitted,
		[Progress](FGameplayTag, const FEFAchievementProgressMessage& Event) { Progress->Add(Event.Progress); });
	Bus->RegisterListener<FEFAchievementUnlockedMessage>(EFPlatformMessages::AchievementUnlocked,
		[Unlocks](FGameplayTag, const FEFAchievementUnlockedMessage&) { ++*Unlocks; });
	Platform->SetAchievementProgress(TEXT("Goal"), .5f);
	Platform->SetAchievementProgress(TEXT("Goal"), 1.f);
	TestTrue(TEXT("Full progress produces only the unlock"), *Unlocks == 1 && Progress->Num() == 1 && Progress->Last() == .5f);

	const auto Batches = MakeShared<TArray<FEFStatsSubmittedMessage>>();
	Bus->RegisterListener<FEFStatsSubmittedMessage>(EFPlatformMessages::StatsSubmitted,
		[Batches](FGameplayTag, const FEFStatsSubmittedMessage& Batch) { Batches->Add(Batch); });
	Store->bHold = true;
	const auto OK = FEFResult::Success(Store->Store);
	FEFStatUpdate One, Two;
	One.Id = TEXT("XP");
	Two.Id = TEXT("Kills");
	Platform->UpdateStats({ One, Two }, Test.Record());
	if (!TestTrue(TEXT("Store holds the response"), !!Store->PendingReply)) return false;
	auto Copy = Store->PendingReply;
	Store->PendingReply(OK);
	Copy(OK);
	TestTrue(TEXT("One batch of project identifiers"), Batches->Num() == 1 &&
		Batches->Last().StatIds == TArray<FName>{ One.Id, Two.Id } && Batches->Last().Provider == Store->Store);
	TestEqual(TEXT("Caller hears the first answer"), Test.Results->Last(), TEXT("Steam"));

	Platform->UpdateStat(One.Id, 1);
	Store->Account = TEXT("player");
	Store->PendingReply(OK);
	Platform->UpdateStat(One.Id, 2);
	Store->Account.Reset();
	TestEqual(TEXT("Sign-out invalidates in-flight announcements without cancelling sent calls"),
		Platform->DiscardQueuedWritesForProvider(Store->Store, TEXT("player")), 0);
	Store->Account = TEXT("player");
	Store->PendingReply(OK);
	Platform->UpdateStat(One.Id, 3);
	Platform->UnregisterProvider(Store);
	Platform->RegisterProvider(Store);
	Store->PendingReply(OK);
	auto* Cancelled = UEFAsyncUpdateStat::UpdateStat(Test.Game.Get(), One.Id, 4, EEFStatUpdateMode::Set);
	if (!TestNotNull(TEXT("Async write"), Cancelled)) return false;
	Cancelled->Activate();
	Cancelled->Cancel();
	Store->PendingReply(OK);
	TestEqual(TEXT("Old account, old registration and cancelled replies stay silent"), Batches->Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformWorkerCompletionTest, "ExtendedFoundation.Platform.WorkerCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformWorkerCompletionTest::RunTest(const FString&)
{
	struct FState
	{
		TGuardValue<bool> Broadcast{ GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true };
		EFPlatformTestPrivate::FTestPlatform Test;
	};
	const auto State = MakeShared<FState>();
	auto* Store = State->Test.Add(TEXT("Steam"), { EEFPlatformFeature::Stats });
	Store->bHold = true;
	const auto Order = MakeShared<FString>();
	auto* Bus = State->Test.Game.GetSubsystem<UEFMessageSubsystem>();
	if (!Bus) return false;
	Bus->RegisterListener<FEFStatsSubmittedMessage>(EFPlatformMessages::StatsSubmitted,
		[Order](FGameplayTag, const FEFStatsSubmittedMessage&)
		{
			if (IsInGameThread()) *Order += TEXT("batch ");
		});
	State->Test.Get()->UpdateStat(TEXT("Kills"), 1, EEFStatUpdateMode::Increment,
		[Order](const FEFResult& Result)
		{
			if (IsInGameThread() && Result.IsSuccess()) *Order += TEXT("caller ");
		});
	if (!Store->PendingReply) return false;
	// Copy only the provider callback and a value result to the worker. The marker follows
	// both postings on the game-thread queue, including the duplicate reply.
	const auto Drained = MakeShared<bool, ESPMode::ThreadSafe>(false);
	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask,
		[Reply = Store->PendingReply, OK = FEFResult::Success(Store->Store), Drained]()
		{
			const auto Copy = Reply;
			Reply(OK);
			Copy(OK);
			AsyncTask(ENamedThreads::GameThread, [Drained]() { *Drained = true; });
		});
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("both store responses"), [Drained]() { return *Drained; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Order]()
	{
		TestEqual(TEXT("One publication followed by one caller callback on the game thread"), *Order, TEXT("batch caller "));
		TestEqual(TEXT("No retry queued"), State->Test.Get()->GetQueuedWriteCount(), 0);
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformAlsoSendToTest, "ExtendedFoundation.Platform.AlsoSendTo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformAlsoSendToTest::RunTest(const FString& Parameters)
{
	using EFPlatformTestPrivate::FTestPlatform;
	const TSharedRef<FTestPlatform> Test = MakeShared<FTestPlatform>();
	GetMutableDefault<UEFPlatformSettings>()->AlsoSendTo = {
		{ EEFPlatformFeature::Achievements, TEXT("EOS") }, { EEFPlatformFeature::Stats, TEXT("EOS") },
		{ EEFPlatformFeature::CloudStorage, TEXT("EOS") }, { EEFPlatformFeature::Leaderboards, TEXT("EOS") } };
	TGuardValue<bool> Broadcast(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true);
	const TArray<EEFPlatformFeature> Features = { EEFPlatformFeature::Achievements, EEFPlatformFeature::Stats,
		EEFPlatformFeature::CloudStorage, EEFPlatformFeature::Leaderboards };
	UEFTestPlatformProvider* Steam = Test->Add(TEXT("Steam"), Features);
	UEFTestPlatformProvider* Eos = Test->Add(TEXT("EOS"), Features);
	UEFPlatformSubsystem* Platform = Test->Get();

	const TSharedRef<TArray<FName>> Announced = MakeShared<TArray<FName>>();
	Test->Game.GetSubsystem<UEFMessageSubsystem>()->RegisterListener<FEFAchievementUnlockedMessage>(EFPlatformMessages::AchievementUnlocked.GetTag(),
		[Announced](FGameplayTag, const FEFAchievementUnlockedMessage& Message) { Announced->Add(Message.Provider); });

	Platform->UnlockAchievement(TEXT("A"), Test->Record());
	TestEqual(TEXT("the serving store unlocks"), Steam->TakeCalls(), TEXT("Unlock A"));
	TestEqual(TEXT("the listed store unlocks as well"), Eos->TakeCalls(), TEXT("Unlock A"));
	TestTrue(TEXT("one unlock is announced once"), Announced->Num() == 1 && (*Announced)[0] == FName(TEXT("Steam")));
	TestEqual(TEXT("cloud files stay with one store"), Platform->GetExtraProviders(EEFPlatformFeature::CloudStorage).Num(), 0);

	const auto Scores = MakeShared<TArray<FEFScoreSubmittedMessage>>();
	Test->Game.GetSubsystem<UEFMessageSubsystem>()->RegisterListener<FEFScoreSubmittedMessage>(EFPlatformMessages::ScoreSubmitted,
		[Scores](FGameplayTag, const FEFScoreSubmittedMessage& Message) { Scores->Add(Message); });
	Platform->SubmitScore(TEXT("Arena"), 42, Test->Record());
	Steam->bFails = true;
	Platform->SubmitScore(TEXT("Arena"), 43, Test->Record());
	Platform->UnlockAchievement(TEXT("OnlyCopy"), Test->Record());
	Steam->bFails = false;
	const FString Sent(TEXT("Score Arena 42, Score Arena 43, Unlock OnlyCopy"));
	TestEqual(TEXT("Primary receives every write"), Steam->TakeCalls(), Sent);
	TestEqual(TEXT("Secondary receives every write"), Eos->TakeCalls(), Sent);
	TestTrue(TEXT("Only the serving store can announce a score"), Scores->Num() == 1 &&
		Scores->Last().Score == 42 && Scores->Last().LeaderboardId == TEXT("Arena") && Scores->Last().Provider == TEXT("Steam"));
	TestEqual(TEXT("A successful copy cannot announce a failed unlock"), Announced->Num(), 1);

	Eos->bFails = true;
	AddExpectedMessage(TEXT("went to EOS as well, which answered"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	{
		TGuardValue<bool> Silent(GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, false);
		Platform->UnlockAchievement(TEXT("B"), Test->Record());
		TestEqual(TEXT("A successful unlock with messages disabled stays local"), Announced->Num(), 1);
	}
	Eos->bFails = false;
	Steam->TakeCalls();
	Eos->TakeCalls();

	const auto BatchStores = MakeShared<TArray<FName>>();
	Test->Game.GetSubsystem<UEFMessageSubsystem>()->RegisterListener<FEFStatsSubmittedMessage>(EFPlatformMessages::StatsSubmitted,
		[BatchStores](FGameplayTag, const FEFStatsSubmittedMessage& Event) { BatchStores->Add(Event.Provider); });

	// The listed store is not ready: it gets every write later, in order.
	Eos->bReady = false;
	Platform->UpdateStat(TEXT("Kills"), 1, EEFStatUpdateMode::Increment, Test->Record());
	Platform->UpdateStat(TEXT("Kills"), 2, EEFStatUpdateMode::Increment, Test->Record());
	TestEqual(TEXT("the serving store does not wait for it"), Steam->TakeCalls(), TEXT("Kills 1, Kills 2"));
	TestEqual(TEXT("it has got nothing yet"), Eos->TakeCalls(), TEXT(""));
	Eos->bReady = true;
	Platform->UpdateStat(TEXT("Kills"), 3, EEFStatUpdateMode::Increment, Test->Record());
	TestEqual(TEXT("older writes go first"), Eos->TakeCalls(), TEXT("Kills 1, Kills 2, Kills 3"));
	TestEqual(TEXT("the serving store gets nothing twice"), Steam->TakeCalls(), TEXT("Kills 3"));

	// The listed store is ready first and serves the write. The usual one still gets it.
	Steam->bReady = false;
	Eos->bReady = false;
	Platform->UpdateStat(TEXT("Kills"), 4, EEFStatUpdateMode::Increment, Test->Record());
	Eos->bReady = true;
	Platform->FlushQueuedWrites();
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("it counts once where it served"), Eos->TakeCalls(), TEXT("Kills 4"));
	Platform->UpdateStat(TEXT("Kills"), 5, EEFStatUpdateMode::Increment, Test->Record());
	Steam->bReady = true;
	Platform->FlushQueuedWrites();
	TestTrue(TEXT("Each batch announced once by its serving provider"),
		*BatchStores == TArray<FName>{ TEXT("Steam"), TEXT("Steam"), TEXT("Steam"), TEXT("EOS"), TEXT("EOS") });
	TestEqual(TEXT("and once where it arrives late"), Steam->TakeCalls(), TEXT("Kills 4, Kills 5"));
	TestEqual(TEXT("the queue is empty"), Platform->GetQueuedWriteCount(), 0);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the answers"), [Test]() { return !Test->Results->Contains(FString(TEXT("no answer"))); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test]()
	{
		TestEqual(TEXT("every call hears from the store that served it"), FString::Join(*Test->Results, TEXT(" ")), TEXT("Steam Steam Failed Failed Steam Steam Steam Steam EOS EOS"));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformAlsoSendToLimitTest, "ExtendedFoundation.Platform.AlsoSendToLimit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformAlsoSendToLimitTest::RunTest(const FString& Parameters)
{
	using EFPlatformTestPrivate::FTestPlatform;
	const TSharedRef<FTestPlatform> Test = MakeShared<FTestPlatform>();
	GetMutableDefault<UEFPlatformSettings>()->AlsoSendTo = { { EEFPlatformFeature::Achievements, TEXT("EOS") } };
	GetMutableDefault<UEFPlatformSettings>()->MaxQueuedWrites = 2;
	UEFTestPlatformProvider* Steam = Test->Add(TEXT("Steam"), { EEFPlatformFeature::Achievements });
	UEFTestPlatformProvider* Eos = Test->Add(TEXT("EOS"), { EEFPlatformFeature::Achievements }, /*bReady*/ false);
	UEFPlatformSubsystem* Platform = Test->Get();

	// The player never signs in to EOS. Its waiting copies must not push out what Steam still has to get.
	Platform->UnlockAchievement(TEXT("A"), Test->Record());
	Platform->UnlockAchievement(TEXT("B"), Test->Record());
	Platform->UnlockAchievement(TEXT("C"), Test->Record());
	TestEqual(TEXT("two copies wait"), Platform->GetQueuedWriteCount(), 2);
	Steam->bReady = false;
	Platform->UnlockAchievement(TEXT("D"), Test->Record());
	Steam->bReady = true;
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("Steam misses nothing"), Steam->TakeCalls(), TEXT("Unlock A, Unlock B, Unlock C, Unlock D"));
	Eos->bReady = true;
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("EOS gets the latest two"), Eos->TakeCalls(), TEXT("Unlock C, Unlock D"));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the answers"), [Test]() { return !Test->Results->Contains(FString(TEXT("no answer"))); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test]()
	{
		TestEqual(TEXT("no call hears of a full queue"), FString::Join(*Test->Results, TEXT(" ")), TEXT("Steam Steam Steam Steam"));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformCompanionTest, "ExtendedFoundation.Platform.Companion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformCompanionTest::RunTest(const FString& Parameters)
{
	using EFPlatformTestPrivate::FTestPlatform;
	const TSharedRef<FTestPlatform> Test = MakeShared<FTestPlatform>();
	const TArray<EEFPlatformFeature> Features = { EEFPlatformFeature::Presence, EEFPlatformFeature::Achievements };
	UEFTestPlatformProvider* Companion = Test->Add(TEXT("Discord"), Features, /*bReady*/ true, /*bCompanion*/ true);
	UEFTestPlatformProvider* Steam = Test->Add(TEXT("Steam"), Features);
	Companion->Account = TEXT("80351110224678912");
	UEFPlatformSubsystem* Platform = Test->Get();

	TestEqual(TEXT("a companion does not take the store's place"), Platform->GetProviderName(EEFPlatformFeature::Presence), FName(TEXT("Steam")));
	TestFalse(TEXT("its user is not the player's store account"), Platform->GetLocalUser().bSignedIn);
	TestEqual(TEXT("the store's user is"), Platform->GetLocalUser().Provider, FName(TEXT("Steam")));

	// Nor does it take over a write that waits for the store, although its own user is known already.
	Steam->bReady = false;
	Platform->UnlockAchievement(TEXT("A"), Test->Record());
	TestEqual(TEXT("the companion has it at once"), Companion->TakeCalls(), TEXT("Unlock A"));
	Steam->bReady = true;
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("the store gets it when it is ready"), Steam->TakeCalls(), TEXT("Unlock A"));

	Platform->SetPresence(TEXT("Lobby"), { { TEXT("connect"), TEXT("1") }, { TEXT("Steam:group"), TEXT("2") }, { TEXT("discord:state"), TEXT("3") }, { TEXT("EOS:x"), TEXT("4") } }, Test->Record());
	TestEqual(TEXT("the store gets the general properties and its own"), Steam->TakeCalls(), TEXT("Lobby connect=1 group=2"));
	TestEqual(TEXT("the companion only its own"), Companion->TakeCalls(), TEXT("Lobby state=3"));

	// Not ready: only the latest presence is worth sending.
	Companion->bReady = false;
	Platform->SetPresence(TEXT("Map 0"), {}, Test->Record());
	Companion->bReady = true;
	Platform->SetPresence(TEXT("Map 1"), {}, Test->Record());
	TestEqual(TEXT("the store shows each"), Steam->TakeCalls(), TEXT("Map 0, Map 1"));
	TestEqual(TEXT("the companion the latest, once"), Companion->TakeCalls(), TEXT("Map 1"));
	Companion->bReady = false;
	Platform->SetPresence(TEXT("Map 2"), {}, Test->Record());
	Platform->SetPresence(TEXT("Map 3"), {}, Test->Record());
	Steam->TakeCalls();
	Companion->bReady = true;

	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([Test, Steam]()
	{
		// The companion does not wait for a store that is still starting.
		Test->Get()->FlushQueuedWrites();
		Steam->bReady = false;
		Test->Get()->SetPresence(TEXT("Map 4"), {}, Test->Record());

		// Without a store it serves the feature itself.
		Test->Get()->UnregisterProvider(Steam);
		Test->Get()->SetPresence(TEXT("Map 5"), {}, Test->Record());
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the answers"), [Test]() { return !Test->Results->Contains(FString(TEXT("no answer"))); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Companion]()
	{
		TestEqual(TEXT("the companion gets the latest once it is ready, then each one"), Companion->TakeCalls(), TEXT("Map 3, Map 4, Map 5"));
		TestEqual(TEXT("answers"), FString::Join(*Test->Results, TEXT(" ")), TEXT("Steam Steam Steam Steam Steam Steam NotAvailable Discord"));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFPlatformAlsoSendToAccountsTest, "ExtendedFoundation.Platform.AlsoSendToAccounts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFPlatformAlsoSendToAccountsTest::RunTest(const FString& Parameters)
{
	using EFPlatformTestPrivate::FTestPlatform;
	const TSharedRef<FTestPlatform> Test = MakeShared<FTestPlatform>();
	GetMutableDefault<UEFPlatformSettings>()->AlsoSendTo = { { EEFPlatformFeature::Achievements, TEXT("EOS") } };
	UEFTestPlatformProvider* Steam = Test->Add(TEXT("Steam"), { EEFPlatformFeature::Achievements });
	UEFTestPlatformProvider* Eos = Test->Add(TEXT("EOS"), { EEFPlatformFeature::Achievements }, /*bReady*/ false);
	Steam->Account = TEXT("SteamId");
	UEFPlatformSubsystem* Platform = Test->Get();

	// Nobody is signed in to EOS yet: its copy goes to whoever signs in first.
	Platform->UnlockAchievement(TEXT("A"), Test->Record());
	TestEqual(TEXT("a copy without an account outlives a sign-out"), Platform->DiscardQueuedWritesForProvider(TEXT("EOS"), FString()), 0);
	Eos->Account = TEXT("EosId1");
	Eos->bReady = true;
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("the first account gets it"), Eos->TakeCalls(), TEXT("Unlock A"));

	// From then on a copy belongs to that account.
	Eos->bReady = false;
	Platform->UnlockAchievement(TEXT("B"), Test->Record());
	TestEqual(TEXT("only a sign-out of EOS cancels it"), Platform->DiscardQueuedWritesForProvider(TEXT("Steam"), TEXT("EosId1")), 0);
	TestEqual(TEXT("and does"), Platform->DiscardQueuedWritesForProvider(TEXT("EOS"), TEXT("EosId1")), 1);
	Platform->UnlockAchievement(TEXT("C"), Test->Record());
	Eos->Account = TEXT("EosId2");
	Eos->bReady = true;
	AddExpectedMessage(TEXT("because the active user changed"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("another account does not get it"), Eos->TakeCalls(), TEXT(""));
	TestEqual(TEXT("Steam got everything"), Steam->TakeCalls(), TEXT("Unlock A, Unlock B, Unlock C"));

	// The write itself waits for the Steam account, its copy only for EOS.
	Steam->bReady = false;
	Eos->bReady = false;
	Platform->UnlockAchievement(TEXT("D"), Test->Record());
	Eos->bReady = true;
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("EOS does not wait for Steam"), Eos->TakeCalls(), TEXT("Unlock D"));
	Steam->bReady = true;
	Platform->FlushQueuedWrites();
	TestEqual(TEXT("Steam gets it once"), Steam->TakeCalls(), TEXT("Unlock D"));
	TestEqual(TEXT("the queue is empty"), Platform->GetQueuedWriteCount(), 0);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the answers"), [Test]() { return !Test->Results->Contains(FString(TEXT("no answer"))); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test]()
	{
		TestEqual(TEXT("what happens to the copies stays out of the answers"), FString::Join(*Test->Results, TEXT(" ")), TEXT("Steam Steam Steam Steam"));
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
