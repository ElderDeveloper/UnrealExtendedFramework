// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESaveFile.h"
#include "ESaveInternal.h"
#include "ESaveSubsystem.h"
#include "ESaveTestFixture.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Platform/EFLocalPlatformProvider.h"
#include "Platform/EFPlatformSettings.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/StrongObjectPtr.h"

namespace ESaveTest
{
	/** Turns Steam saves on, with the foundation's Local provider and a throwaway folder in the place of Steam. */
	struct FScopedFakeSteam
	{
		FScopedFakeSteam()
		{
			UEFPlatformSettings* Platform = GetMutableDefault<UEFPlatformSettings>();
			bSavedEnableLocal = Platform->bEnableLocalProvider;
			bSavedLocalCloud = Platform->bLocalProviderCloudStorage;
			Platform->bEnableLocalProvider = true;
			Platform->bLocalProviderCloudStorage = true;

			Root = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("ESaveSteam"), FGuid::NewGuid().ToString());
			UEFLocalPlatformProvider::SetStorageRootForTests(Root);
			SavedProviderName = ESaveSync::SteamProviderName;
			ESaveSync::SteamProviderName = UEFLocalPlatformProvider::ProviderName;

			UESaveSettings* Settings = GetMutableDefault<UESaveSettings>();
			Settings->bSaveToSteam = true;
			Settings->bSaveToSteamInEditor = true;
		}

		~FScopedFakeSteam()
		{
			UEFPlatformSettings* Platform = GetMutableDefault<UEFPlatformSettings>();
			Platform->bEnableLocalProvider = bSavedEnableLocal;
			Platform->bLocalProviderCloudStorage = bSavedLocalCloud;
			ESaveSync::SteamProviderName = SavedProviderName;
			UEFLocalPlatformProvider::SetStorageRootForTests(FString());
			IFileManager::Get().DeleteDirectory(*Root, /*RequireExists*/ false, /*Tree*/ true);
		}

		FScopedFakeSteam(const FScopedFakeSteam&) = delete;
		FScopedFakeSteam& operator=(const FScopedFakeSteam&) = delete;

	private:
		FString Root;
		FName SavedProviderName;
		bool bSavedEnableLocal = true;
		bool bSavedLocalCloud = false;
	};

	/** What the Steam tests keep between their steps. */
	struct FSteamState
	{
		FSteamState()
			: Settings(MakeShared<FScopedSettings>())
			, Steam(MakeShared<FScopedFakeSteam>())
			, Game(MakeShared<EFTest::FScopedGameInstance>())
			, Slot(MakeSlotName())
		{
			// Every file of this user starts with the same characters, which end before the slot's name.
			UserPrefix = GetSave()->GetFileName(FString(), 0);
		}

		UESaveSubsystem* GetSave() const { return Game->GetSubsystem<UESaveSubsystem>(); }

		/** The slot's file on Steam. */
		FString GetCloudFileName() const { return ESavePrivate::TestPrefix + Slot + TEXT(".sav"); }

		/** What the level's actors report first when the player quits: Steam is still there then. */
		void Quit() const { GetSave()->HandleGameEnding(*Game->GetWorld()); }

		/** Ends the game and starts it again; bElsewhere on a computer that has none of the user's files. */
		void Restart(bool bElsewhere)
		{
			Game.Reset();
			if (bElsewhere)
			{
				DeleteUserFiles();
			}
			Game = MakeShared<EFTest::FScopedGameInstance>();
		}

		void DeleteUserFiles() const
		{
			DeleteFiles(UserPrefix + Slot);
			DeleteFiles(UserPrefix + Settings->IndexSlot);
			DeleteFiles(UserPrefix + GetDefault<UESaveSettings>()->ProfileSlotName);
		}

		void Finish()
		{
			Game.Reset();
			DeleteUserFiles();
			Steam.Reset();
			Settings.Reset();
		}

		TSharedPtr<FScopedSettings> Settings;
		TSharedPtr<FScopedFakeSteam> Steam;
		TSharedPtr<EFTest::FScopedGameInstance> Game;
		FString Slot;
		FString UserPrefix;
		TOptional<FEFResult> Saved;
		TOptional<FEFResult> Loaded;
		TOptional<TArray<uint8>> CloudFile;
		FGuid PreservedRevision;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSyncRulesTest, "UnrealExtendedSave.SyncRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSyncRulesTest::RunTest(const FString& Parameters)
{
	const FGuid A = FGuid::NewGuid();
	const FGuid B = FGuid::NewGuid();
	const FGuid C = FGuid::NewGuid();
	const TOptional<FGuid> None;
	auto Decide = [](const TOptional<FGuid>& Local, const TOptional<FGuid>& Cloud, const FGuid& Synced, bool bDeletedInCloud = false, bool bDeletedHere = false)
	{
		FESaveSyncState State;
		State.Local = Local;
		State.Cloud = Cloud;
		State.Synced = Synced;
		State.bDeletedInCloud = bDeletedInCloud;
		State.bDeletedHere = bDeletedHere;
		return ESaveSync::Decide(State);
	};

	TestTrue(TEXT("nothing anywhere: nothing to do"), Decide(None, None, FGuid()) == EESaveSyncAction::None);
	TestTrue(TEXT("only here: upload"), Decide(A, None, FGuid()) == EESaveSyncAction::Upload);
	TestTrue(TEXT("gone from the cloud without a delete: upload again, never delete"), Decide(A, None, A) == EESaveSyncAction::Upload);
	TestTrue(TEXT("only in the cloud: download"), Decide(None, A, FGuid()) == EESaveSyncAction::Download);
	TestTrue(TEXT("the same on both sides: nothing to do"), Decide(A, A, FGuid()) == EESaveSyncAction::None);
	TestTrue(TEXT("changed here: upload"), Decide(B, A, A) == EESaveSyncAction::Upload);
	TestTrue(TEXT("changed there: download"), Decide(A, B, A) == EESaveSyncAction::Download);
	TestTrue(TEXT("changed on both sides: conflict"), Decide(B, C, A) == EESaveSyncAction::Conflict);
	TestTrue(TEXT("never compared before: conflict"), Decide(A, B, FGuid()) == EESaveSyncAction::Conflict);
	TestTrue(TEXT("deleted there: delete here"), Decide(A, A, A, true) == EESaveSyncAction::DeleteLocal);
	TestTrue(TEXT("deleted there, but changed here: keep and upload"), Decide(B, A, A, true) == EESaveSyncAction::Upload);
	TestTrue(TEXT("deleted there and not here: nothing to do"), Decide(None, A, FGuid(), true) == EESaveSyncAction::None);
	TestTrue(TEXT("deleted here: delete there"), Decide(None, A, A, false, true) == EESaveSyncAction::DeleteCloud);
	TestTrue(TEXT("deleted here, but changed there: download"), Decide(None, B, A, false, true) == EESaveSyncAction::Download);
	TestTrue(TEXT("deleted here and saved again: upload"), Decide(B, A, A, false, true) == EESaveSyncAction::Upload);
	return true;
}

#if !UE_BUILD_SHIPPING
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveGameplayTraceTest, "UnrealExtendedSave.GameplayTrace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveGameplayTraceTest::RunTest(const FString& Parameters)
{
	struct FProof
	{
		TArray<FEFGameplayTraceEntry> Rows;
		FDelegateHandle Listener;
		uint64 First = 0;
		uint64 Second = 0;
		uint64 Invalid = 0;
		uint64 Explicit = 0;
		int32 Answers = 0;
		int32 ExpectedAnswers = 0;
	};
	const auto State = MakeShared<ESaveTest::FSteamState>();
	const auto Proof = MakeShared<FProof>();
	UESaveSubsystem* Save = State->GetSave();
	UGameInstance* Game = State->Game->Get();
	Proof->Listener = EFGameplayTrace::OnRecord().AddLambda([Proof, Game](const UGameInstance* Owner, const FEFGameplayTraceEntry& Entry)
	{
		if (Owner == Game) Proof->Rows.Add(Entry);
	});
	const auto CheckAnswer = [Proof](uint64 ExpectedId, bool bExpected)
	{
		++Proof->Answers;
		if (bExpected && EFGameplayTrace::CurrentId() == ExpectedId) ++Proof->ExpectedAnswers;
	};

	// Start a second operation before the first returns. Clear the playtest before
	// any async work finishes so a late event cannot borrow a later step.
	EFGameplayTrace::SetPlaytest(Game, TEXT("SaveTrial"), 2, 3);
	{
		const auto Trace = EFGameplayTrace::Capture(Save);
		Proof->First = Trace.Id;
		EFGameplayTrace::FScope Scope(Trace);
		ESaveTest::Step(Save) = TEXT("SecretPayload");
		Save->SaveSlot(State->Slot, [Proof, CheckAnswer](const FEFResult& R)
		{
			CheckAnswer(Proof->First, R.IsSuccess());
		}, TEXT("SecretTitle"));
	}
	EFGameplayTrace::SetPlaytest(Game, TEXT("SaveTrial"), 2, 4);
	{
		const auto Trace = EFGameplayTrace::Capture(Save);
		Proof->Second = Trace.Id;
		EFGameplayTrace::FScope Scope(Trace);
		Save->SaveSlot(State->Slot, [Proof, CheckAnswer](const FEFResult& R)
		{
			CheckAnswer(Proof->Second, R.IsSuccess());
		});
	}
	{
		const auto Trace = EFGameplayTrace::Capture(Save);
		Proof->Explicit = Trace.Id;
		EFGameplayTrace::FScope Scope(Trace);
		Save->SyncSlotFromCloud(State->Slot, [Proof, CheckAnswer](const FEFResult& R, bool bDownloaded)
		{
			CheckAnswer(Proof->Explicit, R.IsSuccess() && !bDownloaded);
		});
	}
	{
		const auto Trace = EFGameplayTrace::Capture(Save);
		Proof->Invalid = Trace.Id;
		EFGameplayTrace::FScope Scope(Trace);
		Save->SaveSlot(TEXT("Secret/Invalid"), [Proof, CheckAnswer](const FEFResult& R)
		{
			CheckAnswer(Proof->Invalid, R.HasCode(EFResultCodes::InvalidArgument));
		});
		Save->UploadSlotToCloud(TEXT("Secret/Invalid"), [Proof, CheckAnswer](const FEFResult& R)
		{
			CheckAnswer(Proof->Invalid, R.HasCode(EFResultCodes::InvalidArgument));
		});
	}
	EFGameplayTrace::ClearPlaytest(Game);
	TestEqual(TEXT("callbacks remain asynchronous"), Proof->Answers, 0);
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("save and cloud callbacks"), [Proof]() { return Proof->Answers >= 5; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Proof]()
	{
		EFGameplayTrace::OnRecord().Remove(Proof->Listener);
		TestEqual(TEXT("each callback answered once"), Proof->Answers, 5);
		TestEqual(TEXT("caller context survives completion"), Proof->ExpectedAnswers, 5);
		TestTrue(TEXT("separate requests have distinct chains"), Proof->First && Proof->Second && Proof->First != Proof->Second);
		const auto Find = [Proof](uint64 Id, const TCHAR* Stage)
		{
			return Proof->Rows.IndexOfByPredicate([Id, Stage](const FEFGameplayTraceEntry& Row)
			{
				return Row.Id == Id && Row.Stage == Stage;
			});
		};
		for (const FEFGameplayTraceEntry& Row : Proof->Rows)
		{
			if (Row.Id != Proof->First && Row.Id != Proof->Second && Row.Id != Proof->Invalid && Row.Id != Proof->Explicit) continue;
			TestTrue(TEXT("the submitting playtest step is preserved"),
				Row.Playtest == TEXT("SaveTrial") && Row.Attempt == 2 && Row.Step == (Row.Id == Proof->First ? 3 : 4));
			TestTrue(TEXT("no slot, data, display name or error text in the observation"),
				!Row.Detail.Contains(TEXT("Secret")) && !Row.Detail.Contains(State->Slot));
		}
		for (uint64 Id : {Proof->First, Proof->Second})
		{
			const int32 Start = Find(Id, TEXT("Save.Request"));
			const int32 Local = Find(Id, TEXT("Save.Local"));
			const int32 Cloud = Find(Id, TEXT("Cloud.Request"));
			const int32 End = Find(Id, TEXT("Cloud.Result"));
			if (TestTrue(TEXT("local write precedes the cloud operation"), Start >= 0 && Local > Start && Cloud > Local && End > Cloud))
			{
				const FEFGameplayTraceEntry& Written = Proof->Rows[Local];
				const FEFGameplayTraceEntry& Sent = Proof->Rows[End];
				TestTrue(TEXT("save and cloud have their own clocks"), Written.Operation && Written.Operation == Proof->Rows[Start].Operation &&
					Sent.Operation && Sent.Operation != Written.Operation && Sent.Operation == Proof->Rows[Cloud].Operation &&
					Written.ElapsedMs >= 0 && Sent.ElapsedMs >= 0);
				TestTrue(TEXT("the upload completed"), Sent.Outcome == EEFTraceOutcome::Changed && Sent.Detail == TEXT("Upload Success"));
			}
		}
		TestTrue(TEXT("the later save queued"), Find(Proof->Second, TEXT("Save.Queued")) != INDEX_NONE);
		TestTrue(TEXT("the explicit sync retained its own chain"), Find(Proof->Explicit, TEXT("Cloud.Queued")) != INDEX_NONE &&
			Find(Proof->Explicit, TEXT("Cloud.Result")) != INDEX_NONE);
		const int32 Rejected = Find(Proof->Invalid, TEXT("Save.Result"));
		const int32 FailedCloud = Find(Proof->Invalid, TEXT("Cloud.Result"));
		TestTrue(TEXT("invalid requests rejected before disk or cloud access"),
			Rejected >= 0 && Proof->Rows[Rejected].Outcome == EEFTraceOutcome::Rejected &&
			FailedCloud >= 0 && Proof->Rows[FailedCloud].Outcome == EEFTraceOutcome::Rejected &&
			Find(Proof->Invalid, TEXT("Save.Local")) == INDEX_NONE && Find(Proof->Invalid, TEXT("Cloud.Start")) == INDEX_NONE);
		State->Finish();
	}));
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamSyncTest, "UnrealExtendedSave.SteamSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamSyncTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	UESaveSubsystem* Save = State->GetSave();
	TestTrue(TEXT("Steam saves are on"), Save->IsSteamSaveEnabled());
	TestTrue(TEXT("files are kept apart per Steam user"), !State->UserPrefix.IsEmpty() && !UESaveSubsystem::IsValidSlotName(State->UserPrefix + State->Slot));
	ESaveTest::Step(Save) = TEXT("1");
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the save succeeds"), State->Saved->IsSuccess());
		TestTrue(TEXT("and is on Steam when it is answered"), State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate);

		State->Restart(/*bElsewhere*/ true);
		State->GetSave()->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Loaded = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load on another computer"), [State]() { return State->Loaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->GetSave();
		TestTrue(TEXT("the slot came from Steam before it was loaded"), State->Loaded->IsSuccess());
		TestEqual(TEXT("with its values"), ESaveTest::Step(LatentSave), FString(TEXT("1")));
		TestTrue(TEXT("and is listed"), ESaveTest::IsListed(LatentSave, State->Slot));
		TestTrue(TEXT("the slot is deleted"), LatentSave->DeleteSlot(State->Slot));
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the delete on Steam"), [State]() { return !State->GetSave()->IsBusy() && State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([State]()
	{
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->ReadCloudFile(State->GetCloudFileName(), [State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the file on Steam"), [State]() { return State->CloudFile.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		FESaveSeal Seal;
		TestTrue(TEXT("Steam keeps a mark of the delete for the player's other computers"), ESaveFile::Check(State->CloudFile.GetValue(), Seal) && Seal.bDeleted);

		State->Restart(/*bElsewhere*/ false);
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sync after a restart"), [State]() { return !State->GetSave()->IsBusy(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestFalse(TEXT("the slot stays deleted"), State->GetSave()->DoesSlotExist(State->Slot));

		// The Local provider defers its reply. Turning Steam off before then must retire the pass,
		// even when the same provider still serves ordinary cloud calls.
		State->Saved.Reset();
		State->GetSave()->SyncWithSteam([State](const FEFResult& Result, int32, int32) { State->Saved = Result; });
		GetMutableDefault<UESaveSettings>()->bSaveToSteamInEditor = false;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the superseded Steam pass"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the old list cannot start more operations"), State->Saved.IsSet() && State->Saved->IsCancelled());
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamQuitTest, "UnrealExtendedSave.SteamQuitDuringASave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamQuitTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	GetMutableDefault<UESaveSettings>()->CloudConflictPolicy = EESaveCloudConflictPolicy::AskPlayer;

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first sync"), [State]() { return !State->GetSave()->IsBusy() && State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([State]()
	{
		// The game ends in the frame it saves in. By then all of it has to be on Steam: later nobody hears an answer.
		ESaveTest::Step(State->GetSave()) = TEXT("last");
		// Large enough to queue compression. Closing must finish it before reading from disk for Steam.
		TArray<uint8>& Bulk = State->GetSave()->GetSaveObject<UESaveTestBulkProgress>()->Bytes;
		Bulk.Init(0x5a, 1024 * 1024);
		Bulk.Last() = 0xa5;
		State->GetSave()->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Hat"));
		State->GetSave()->SaveSlot(State->Slot);
		State->Quit();
		State->Restart(/*bElsewhere*/ true);
		State->GetSave()->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Loaded = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load on another computer"), [State]() { return State->Loaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the slot was on Steam"), State->Loaded->IsSuccess());
		TestEqual(TEXT("with its last values"), ESaveTest::Step(State->GetSave()), FString(TEXT("last")));
		TArray<uint8>& Bulk = State->GetSave()->GetSaveObject<UESaveTestBulkProgress>()->Bytes;
		TestTrue(TEXT("the entire large save reached Steam before shutdown"),
			Bulk.Num() == 1024 * 1024 && Bulk[0] == 0x5a && Bulk.Last() == 0xa5);
		Bulk.Reset();
		TestTrue(TEXT("and so was the profile"), State->GetSave()->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Contains(TEXT("Hat")));

		ESaveTest::Step(State->GetSave()) = TEXT("later");
		State->GetSave()->SaveSlot(State->Slot);
		State->Quit();
		State->Restart(/*bElsewhere*/ false);
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the next start"), [State]() { return !State->GetSave()->IsBusy(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("both sides have the same"), State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate);
		TestEqual(TEXT("and nobody is asked which save to keep"), State->GetSave()->GetCloudConflicts().Num(), 0);
		UESaveSubsystem* Save = State->GetSave();
		// Keep the current Steam copy, then leave only a stale backup on disk after a save.
		// Closing must not send that backup in place of the revision the slot index names.
		const int32 User = GetDefault<UESaveSettings>()->UserIndex;
		const FString First = Save->GetFileName(State->Slot, 0);
		TArray<uint8> Old;
		TestTrue(TEXT("the first copy is available"), UGameplayStatics::LoadDataFromSlot(Old, First, User));
		ESaveTest::Step(Save) = TEXT("safe on Steam");
		TestTrue(TEXT("one newer save reaches Steam"), Save->SaveNow(State->Slot).IsSuccess());
		for (const FESaveSlotInfo& Info : Save->GetSlots())
		{
			if (Info.SlotName == State->Slot) State->PreservedRevision = Info.Revision;
		}
		TestTrue(TEXT("recorded the revision on Steam"), State->PreservedRevision.IsValid());
		{
			TGuardValue<bool> Offline(GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage, false);
			ESaveTest::Step(Save) = TEXT("unfinished");
			TestTrue(TEXT("the latest save stays local"), Save->SaveNow(State->Slot).IsSuccess());
		}
		ESaveFile::WaitForWrites();
		TestTrue(TEXT("put the old copy back"), UGameplayStatics::SaveDataToSlot(Old, First, User));
		UGameplayStatics::DeleteGameInSlot(Save->GetFileName(State->Slot, 1), User);
		State->Saved.Reset();
		Save->UploadSlotToCloud(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the upload with only a stale backup"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("an older backup cannot replace the newer Steam copy"), State->Saved.IsSet() && State->Saved->HasCode(ESaveResultCodes::Corrupt));
		State->Quit();
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->ReadCloudFile(State->GetCloudFileName(), [State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the preserved cloud file"), [State]() { return State->CloudFile.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		FESaveSeal Seal;
		TestTrue(TEXT("Steam kept its good copy"), State->CloudFile.IsSet() && ESaveFile::Check(State->CloudFile.GetValue(), Seal)
			&& Seal.Revision == State->PreservedRevision);
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamLostListTest, "UnrealExtendedSave.SteamLostList",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamLostListTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	GetMutableDefault<UESaveSettings>()->CloudConflictPolicy = EESaveCloudConflictPolicy::AskPlayer;

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first sync"), [State]() { return !State->GetSave()->IsBusy() && State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([State]()
	{
		ESaveTest::Step(State->GetSave()) = TEXT("first");
		State->GetSave()->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("a save that Steam has"), [State]() { return State->Saved.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		// The game goes on without Steam. Then the list of slots is lost, and with it what this computer and Steam had in common.
		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = false;
		ESaveTest::Step(State->GetSave()) = TEXT("second");
		TestTrue(TEXT("the slot is saved without Steam"), State->GetSave()->SaveNow(State->Slot).IsSuccess());
		State->Quit();
		State->Game.Reset();
		ESaveTest::DeleteFiles(State->UserPrefix + State->Settings->IndexSlot);

		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = true;
		State->Restart(/*bElsewhere*/ false);
		State->Saved.Reset();
		State->GetSave()->SyncWithSteam([State](const FEFResult& Result, int32, int32) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sync"), [State]() { return State->Saved.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		// The later save names the one that was in the slot before it.
		TestEqual(TEXT("nobody is asked which save to keep"), State->GetSave()->GetCloudConflicts().Num(), 0);
		State->Restart(/*bElsewhere*/ true);
		State->GetSave()->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Loaded = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load on another computer"), [State]() { return State->Loaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the slot is on Steam"), State->Loaded->IsSuccess());
		TestEqual(TEXT("with the later save"), ESaveTest::Step(State->GetSave()), FString(TEXT("second")));
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamDeleteTest, "UnrealExtendedSave.SteamCrashDuringADelete",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamDeleteTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first sync"), [State]() { return !State->GetSave()->IsBusy() && State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->GetSave();
		TestTrue(TEXT("the slot is saved"), LatentSave->SaveNow(State->Slot).IsSuccess());
		TestTrue(TEXT("and on Steam"), LatentSave->GetSteamState() == EESaveSteamState::UpToDate);
		const int32 UserIndex = GetDefault<UESaveSettings>()->UserIndex;
		const FString FileName = LatentSave->GetFileName(State->Slot, 0);
		TArray<uint8> Bytes;
		TestTrue(TEXT("its file can be read"), UGameplayStatics::LoadDataFromSlot(Bytes, FileName, UserIndex));

		// Deleted without Steam. Then the file is there again, as if the game had crashed before it was gone.
		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = false;
		TestTrue(TEXT("the slot is deleted"), LatentSave->DeleteSlot(State->Slot));
		State->Game.Reset();
		TestTrue(TEXT("the file is back"), UGameplayStatics::SaveDataToSlot(Bytes, FileName, UserIndex));

		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = true;
		State->Restart(/*bElsewhere*/ false);
		TestFalse(TEXT("the next start finishes the delete"), State->GetSave()->DoesSlotExist(State->Slot));
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the delete on Steam"), [State]() { return !State->GetSave()->IsBusy() && State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestFalse(TEXT("Steam does not bring the slot back"), State->GetSave()->DoesSlotExist(State->Slot));
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamStaleIndexTest, "UnrealExtendedSave.SteamStaleIndex",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamStaleIndexTest::RunTest(const FString& Parameters)
{
	struct FState : ESaveTest::FSteamState
	{
		FGuid LocalRevision;
		FGuid RemoteRevision;

		// Advance a slot without updating its index, as happens when the slot write alone succeeds.
		TArray<uint8> NextVersion(const FESaveSlotInfo& Previous, FGuid& NewRevision) const
		{
			UESaveGameData* Data = NewObject<UESaveGameData>();
			Data->Info = Previous;
			Data->Info.EarlierRevisions.Insert(Previous.Revision, 0);
			FESaveSeal Seal;
			Seal.Format = ESaveFormat::Slot;
			Seal.Sequence = Previous.SaveSequence + 1;
			Seal.Revision = FGuid::NewGuid();
			Seal.TimeUtc = FDateTime::UtcNow();
			NewRevision = Seal.Revision;
			TArray<uint8> Bytes = ESaveFile::Pack(*Data);
			ESaveFile::Seal(Bytes, Seal);
			return Bytes;
		}
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	const auto Compare = [State]()
	{
		State->Saved.Reset();
		State->GetSave()->SyncSlotFromCloud(State->Slot, [State](const FEFResult& Result, bool) { State->Saved = Result; });
	};
	GetMutableDefault<UESaveSettings>()->CloudConflictPolicy = EESaveCloudConflictPolicy::AskPlayer;
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the initial sync"), [State]() { return !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Compare]()
	{
		UESaveSubsystem* Save = State->GetSave();
		Save->SetNextSaveThumbnail({ 8, 9 });
		TestTrue(TEXT("the common save is listed"), Save->SaveNow(State->Slot).IsSuccess());
		const FESaveSlotInfo& Common = Save->GetActiveData()->Info;
		TestTrue(TEXT("a newer local copy arrived without its index"), UGameplayStatics::SaveDataToSlot(
			State->NextVersion(Common, State->LocalRevision), Save->GetFileName(State->Slot, 1), UESaveSettings::Get()->UserIndex));
		TestTrue(TEXT("another machine deleted the common save"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(State->GetCloudFileName(), ESaveFile::MakeDeletedMark(Common.Revision)).IsSuccess());
		Compare();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the stale delete"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, Compare]()
	{
		UESaveSubsystem* Save = State->GetSave();
		const UESaveGameData* Latest = Save->PeekSlot(State->Slot);
		if (!TestTrue(TEXT("the later local save survived"), State->Saved.IsSet() && State->Saved->IsSuccess()
			&& Latest && Latest->Info.Revision == State->LocalRevision))
		{
			return;
		}
		// Both machines now advance independently. The index still names their common parent.
		TestTrue(TEXT("the next local write missed the index too"), UGameplayStatics::SaveDataToSlot(
			State->NextVersion(Latest->Info, State->LocalRevision), Save->GetFileName(State->Slot, 0), UESaveSettings::Get()->UserIndex));
		TestTrue(TEXT("the remote changed independently"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(State->GetCloudFileName(), State->NextVersion(Latest->Info, State->RemoteRevision)).IsSuccess());
		Compare();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the concurrent edits"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		FESaveSlotInfo Local;
		FESaveSlotInfo Remote;
		TestTrue(TEXT("the player is offered both actual revisions"), State->Saved.IsSet() && State->Saved->HasCode(ESaveResultCodes::CloudConflict)
			&& State->GetSave()->GetCloudConflict(State->Slot, Local, Remote)
			&& Local.Revision == State->LocalRevision && Remote.Revision == State->RemoteRevision);
		const TArray<uint8> Image = { 8, 9 };
		TestTrue(TEXT("with the images in their files"), Local.Thumbnail == Image && Remote.Thumbnail == Image);

		// The other machine saves again. An upload compares with that without reading the slot first.
		TestTrue(TEXT("the remote changed once more"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(State->GetCloudFileName(), State->NextVersion(Remote, State->RemoteRevision)).IsSuccess());
		State->Saved.Reset();
		State->GetSave()->UploadSlotToCloud(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the refused upload"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		FESaveSlotInfo Local;
		FESaveSlotInfo Remote;
		TestTrue(TEXT("the player is offered the newer revision"), State->Saved.IsSet() && State->Saved->HasCode(ESaveResultCodes::CloudConflict)
			&& State->GetSave()->GetCloudConflict(State->Slot, Local, Remote)
			&& Local.Revision == State->LocalRevision && Remote.Revision == State->RemoteRevision);
		const TArray<uint8> Image = { 8, 9 };
		TestTrue(TEXT("with both images again"), Local.Thumbnail == Image && Remote.Thumbnail == Image);
		const UESaveGameData* Latest = State->GetSave()->PeekSlot(State->Slot);
		TestTrue(TEXT("the unlisted copy was not overwritten"), Latest && Latest->Info.Revision == State->LocalRevision);
		const TArray<uint8> DamagedBackup = { 'E', 'S', 'A', 'V' };
		TestTrue(TEXT("only the older backup is damaged"), UGameplayStatics::SaveDataToSlot(
			DamagedBackup, State->GetSave()->GetFileName(State->Slot, 1), UESaveSettings::Get()->UserIndex));
		State->GetSave()->ResolveCloudConflict(State->Slot, /*bKeepLocalSave*/ false);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the player's choice"), [State]() { return !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const UESaveGameData* Latest = State->GetSave()->PeekSlot(State->Slot);
		TestTrue(TEXT("a damaged backup does not block an authorized download"), Latest && Latest->Info.Revision == State->RemoteRevision);
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamConflictTest, "UnrealExtendedSave.SteamOfflineAndConflict",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamConflictTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	GetMutableDefault<UESaveSettings>()->CloudConflictPolicy = EESaveCloudConflictPolicy::AskPlayer;

	// Steam cannot be reached while this computer saves.
	GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = false;
	UESaveSubsystem* Save = State->GetSave();
	ESaveTest::Step(Save) = TEXT("here");
	Save->SetNextSaveThumbnail({ 1, 2 });
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save without Steam"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("saving works without Steam"), State->Saved->IsSuccess());
		TestTrue(TEXT("and the state says so"), State->GetSave()->GetSteamState() == EESaveSteamState::NotAvailable);

		// Meanwhile another computer put its own save of the slot on Steam.
		UESaveGameData* Other = NewObject<UESaveGameData>();
		Other->Info.SlotName = State->Slot;
		Other->Info.DisplayName = TEXT("Elsewhere");
		Other->Info.Thumbnail = { 3, 4, 5 };
		Other->Info.SaveTimeUtc = FDateTime::UtcNow();
		Other->Info.SchemaVersion = 1;
		FESaveRecord Progress;
		Progress.Id = UESaveGameData::GetSaveObjectId(UESaveTestProgress::StaticClass());
		Other->Records.Add(Progress.Id, Progress);
		Other->SetSavedVariable(Progress.Id, TEXT("Step"), TEXT("there"));
		TArray<uint8> Bytes = ESaveFile::Pack(*Other);
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Sequence = 1;
		Seal.Revision = FGuid::NewGuid();
		Seal.TimeUtc = Other->Info.SaveTimeUtc;
		ESaveFile::Seal(Bytes, Seal);
		State->CloudFile = Bytes;
		State->Saved.Reset();
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->WriteCloudFile(State->GetCloudFileName(), Bytes, [State](const FEFResult& Result) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the other computer's save"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([State]()
	{
		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = true;
		State->Saved.Reset();
		State->GetSave()->SyncWithSteam([State](const FEFResult& Result, int32, int32) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sync"), [State]() { return State->Saved.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->GetSave();
		TestTrue(TEXT("the player is asked which save to keep"), LatentSave->GetCloudConflicts().Contains(State->Slot) && LatentSave->GetSteamState() == EESaveSteamState::Conflict);
		FESaveSlotInfo Here;
		FESaveSlotInfo There;
		TestTrue(TEXT("a menu can show both"), LatentSave->GetCloudConflict(State->Slot, Here, There));
		TestEqual(TEXT("the one from here"), Here.DisplayName, State->Slot);
		TestEqual(TEXT("and the one from Steam"), There.DisplayName, FString(TEXT("Elsewhere")));
		const TArray<uint8> ImageHere = { 1, 2 };
		const TArray<uint8> ImageThere = { 3, 4, 5 };
		TestTrue(TEXT("each with its image"), Here.Thumbnail == ImageHere && There.Thumbnail == ImageThere);

		// While the menu is open, the other computer saves again. The old answer must not overwrite it.
		FESaveSeal Seal;
		ESaveFile::Check(State->CloudFile.GetValue(), Seal);
		Seal.Revision = FGuid::NewGuid();
		State->PreservedRevision = Seal.Revision;
		ESaveFile::Seal(State->CloudFile.GetValue(), Seal);
		TestTrue(TEXT("the other machine saved again"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(State->GetCloudFileName(), State->CloudFile.GetValue()).IsSuccess());
		LatentSave->ResolveCloudConflict(State->Slot, /*bKeepLocalSave*/ true);
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the updated conflict"), [State]() { return !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->GetSave();
		FESaveSlotInfo Here;
		FESaveSlotInfo There;
		TestTrue(TEXT("the menu gets the newer revision"), LatentSave->GetCloudConflict(State->Slot, Here, There) && There.Revision == State->PreservedRevision);
		State->PreservedRevision = Here.Revision;
		ESaveTest::Step(LatentSave) = TEXT("new local progress");
		TestTrue(TEXT("the player saved again while choosing"), LatentSave->SaveNow(State->Slot).IsSuccess());
		LatentSave->ResolveCloudConflict(State->Slot, /*bKeepLocalSave*/ false);
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the newer local revision"), [State]() { return !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->GetSave();
		FESaveSlotInfo Here;
		FESaveSlotInfo There;
		TestTrue(TEXT("the old answer does not overwrite new local progress"), LatentSave->GetCloudConflict(State->Slot, Here, There) && Here.Revision != State->PreservedRevision);
		LatentSave->ResolveCloudConflict(State->Slot, /*bKeepLocalSave*/ false);
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Loaded = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load"), [State]() { return State->Loaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the slot loads"), State->Loaded->IsSuccess());
		TestEqual(TEXT("with the save that was chosen"), ESaveTest::Step(State->GetSave()), FString(TEXT("there")));
		TestEqual(TEXT("and nothing is left to ask"), State->GetSave()->GetCloudConflicts().Num(), 0);
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamNewerVersionTest, "UnrealExtendedSave.SteamNewerVersion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamNewerVersionTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();

	// Steam cannot be reached while this computer saves.
	GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = false;
	UESaveSubsystem* Save = State->GetSave();
	ESaveTest::Step(Save) = TEXT("here");
	Save->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });

	// Another computer already has the next version of the game, which saves in a format of its own.
	const TSharedRef<TArray<uint8>> NewerFile = MakeShared<TArray<uint8>>();
	for (int32 Index = 0; Index < 2000; ++Index)
	{
		NewerFile->Add(static_cast<uint8>(Index * 31 + 7));
	}
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::Slot + 1;
	Seal.Sequence = 1;
	Seal.Revision = FGuid::NewGuid();
	Seal.TimeUtc = FDateTime::UtcNow() - FTimespan::FromHours(1);
	ESaveFile::Seal(*NewerFile, Seal);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the save without Steam"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([State, NewerFile]()
	{
		State->Saved.Reset();
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->WriteCloudFile(State->GetCloudFileName(), *NewerFile, [State](const FEFResult& Result) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the other computer's save"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = true;
		State->Saved.Reset();
		AddExpectedMessage(TEXT("file format"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0, false);
		State->GetSave()->SyncWithSteam([State](const FEFResult& Result, int32, int32) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sync"), [State]() { return State->Saved.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* LatentSave = State->GetSave();
		TestTrue(TEXT("the sync says why the slot is not in line"), State->Saved->HasCode(ESaveResultCodes::NewerVersion));
		TestEqual(TEXT("the player is not asked about a save this game cannot load"), LatentSave->GetCloudConflicts().Num(), 0);
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->ReadCloudFile(State->GetCloudFileName(), [State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Loaded = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("both saves"), [State]() { return State->CloudFile.IsSet() && State->Loaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, NewerFile]()
	{
		TestTrue(TEXT("the newer save stays on Steam, though the one here is more recent"), State->CloudFile.GetValue() == *NewerFile);
		TestTrue(TEXT("the one here still loads"), State->Loaded->IsSuccess());
		TestEqual(TEXT("with its values"), ESaveTest::Step(State->GetSave()), FString(TEXT("here")));
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamPrefixTest, "UnrealExtendedSave.SteamPrefixPersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamPrefixTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	ESaveTest::Step(State->GetSave()) = TEXT("keep");
	State->GetSave()->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the original sync"), [State]() { return State->Saved.IsSet() && !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		// A legacy provider:user entry does not prove this copy ever existed in the new prefix.
		TestTrue(TEXT("an unrelated deletion marker exists"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(TEXT("First_") + State->GetCloudFileName(), ESaveFile::MakeDeletedMark(FGuid::NewGuid())).IsSuccess());
		State->Game.Reset();
		GetMutableDefault<UESaveSettings>()->CloudFilePrefix = TEXT("First_");
		State->Restart(false);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("sync with a custom prefix"), [State]() { return !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Save = State->GetSave();
		TestTrue(TEXT("the unrelated marker did not remove local progress"), Save->DoesSlotExist(State->Slot));
		TArray<uint8> Bytes;
		TestTrue(TEXT("the local save is readable"), UGameplayStatics::LoadDataFromSlot(Bytes, Save->GetFileName(State->Slot, 0), UESaveSettings::Get()->UserIndex));
		TestTrue(TEXT("a second prefix has an identical revision"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(TEXT("Second_") + State->GetCloudFileName(), Bytes).IsSuccess());
		{
			const TGuardValue<bool> Offline(GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage, false);
			TestTrue(TEXT("the delete waits for the first prefix"), Save->DeleteSlot(State->Slot));
			State->Game.Reset();
		}
		GetMutableDefault<UESaveSettings>()->CloudFilePrefix = TEXT("Second_");
		State->Restart(false);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("sync with another prefix"), [State]() { return !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestNotNull(TEXT("the new namespace can restore its own copy despite the previous delete"), State->GetSave()->PeekSlot(State->Slot));
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamUploadIntegrityTest, "UnrealExtendedSave.SteamUploadIntegrity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamUploadIntegrityTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	ESaveTest::Step(State->GetSave()) = TEXT("good");
	State->GetSave()->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the initial upload"), [State]() { return State->Saved.IsSet() && !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Save = State->GetSave();
		State->PreservedRevision = Save->GetActiveData()->Info.Revision;
		TestTrue(TEXT("the original save reached Steam"), State->Saved.IsSet() && State->Saved->IsSuccess() && State->PreservedRevision.IsValid());
		{
			const TGuardValue<bool> Offline(GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage, false);
			ESaveTest::Step(Save) = TEXT("local");
			TestTrue(TEXT("a second revision is local only"), Save->SaveNow(State->Slot).IsSuccess());
		}

		// Simulate a faulty writer. The envelope is intact and matches the index, but the body
		// contains two records with the same id. Upload must not strand other devices on it.
		UESaveGameData* Broken = NewObject<UESaveGameData>();
		Broken->Info = Save->GetActiveData()->Info;
		FESaveRecord Record;
		Record.Id = TEXT("Duplicate");
		Broken->Records.Add(Record.Id, Record);
		Broken->Records.Add(TEXT("Another"), Record);
		TArray<uint8> Bytes = ESaveFile::Pack(*Broken);
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Sequence = Broken->Info.SaveSequence;
		Seal.Revision = Broken->Info.Revision;
		Seal.TimeUtc = Broken->Info.SaveTimeUtc;
		ESaveFile::Seal(Bytes, Seal);
		FESaveSlotInfo Header;
		TestTrue(TEXT("a valid header masks a broken body"), ESaveFile::UnpackInfo(Bytes, Header) && Header.Revision == Seal.Revision && !ESaveFile::Unpack(Bytes));
		TestTrue(TEXT("replace only the newest copy"), UGameplayStatics::SaveDataToSlot(Bytes, Save->GetFileName(State->Slot, 1), UESaveSettings::Get()->UserIndex));
		State->Saved.Reset();
		Save->UploadSlotToCloud(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the broken upload"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("an unreadable local save cannot be uploaded"), State->Saved.IsSet() && State->Saved->HasCode(ESaveResultCodes::Corrupt));
		const TGuardValue<bool> NoClosingSave(GetMutableDefault<UESaveSettings>()->bSaveWhenGameCloses, false);
		State->Quit();
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->ReadCloudFile(State->GetCloudFileName(),
			[State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the preserved remote save"), [State]() { return State->CloudFile.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const UESaveGameData* Preserved = State->CloudFile.IsSet() ? ESaveFile::Unpack(State->CloudFile.GetValue()) : nullptr;
		TestTrue(TEXT("the final upload also left the good cloud revision intact"), Preserved && Preserved->Info.Revision == State->PreservedRevision);
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamFileOwnershipTest, "UnrealExtendedSave.SteamFileOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamFileOwnershipTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	ESaveTest::Step(State->GetSave()) = TEXT("here");
	State->GetSave()->SaveSlot(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first upload"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Save = State->GetSave();
		TestTrue(TEXT("the slot is in sync"), State->Saved->IsSuccess() && Save->GetSteamState() == EESaveSteamState::UpToDate);
		State->Saved.Reset();
		Save->SyncSlotFromCloud(State->Slot, [State](const FEFResult& Result, bool) { State->Saved = Result; });
		GetMutableDefault<UESaveSettings>()->CloudFilePrefix = TEXT("Other_");
		UEFLocalPlatformProvider* Store = State->Game->GetSubsystem<UEFLocalPlatformProvider>();
		const FString Other = TEXT("Other_") + State->GetCloudFileName();
		const TArray<uint8> Foreign = { 1, 2, 3, 4 };
		TestTrue(TEXT("the other prefix is in use"), Store->WriteCloudFileNow(Other, Foreign).IsSuccess());
		TestTrue(TEXT("local saving still works"), Save->SaveNow(State->Slot).IsSuccess());
		Store->ReadCloudFile(Other, [State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the prefix change"), [State]() { return State->CloudFile.IsSet() && State->Saved.IsSet() && !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const TArray<uint8> Foreign = { 1, 2, 3, 4 };
		TestTrue(TEXT("a queued sync stays bound to its prefix"), State->Saved.IsSet() && State->Saved->IsCancelled());
		TestTrue(TEXT("the old listing cannot authorize writes to another prefix"), State->CloudFile.IsSet() && State->CloudFile.GetValue() == Foreign);
		GetMutableDefault<UESaveSettings>()->CloudFilePrefix.Reset();
		State->CloudFile.Reset();
		State->Saved.Reset();
		UESaveSubsystem* Save = State->GetSave();
		Save->SyncSlotFromCloud(State->Slot, [State](const FEFResult& Result, bool) { State->Saved = Result; });
		Save->SetSteamSaveEnabled(false);
		Save->SetSteamSaveEnabled(true);
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the replacement sync"), [State]() { return State->Saved.IsSet() && !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("turning Steam back on does not revive a pending request"), State->Saved->IsCancelled());
		UESaveGameData* Wrong = NewObject<UESaveGameData>();
		Wrong->Info.SlotName = GetDefault<UESaveSettings>()->ProfileSlotName;
		Wrong->Info.SchemaVersion = 1;
		TArray<uint8> Bytes = ESaveFile::Pack(*Wrong);
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Revision = FGuid::NewGuid();
		Seal.Sequence = 1;
		Seal.TimeUtc = FDateTime::UtcNow();
		ESaveFile::Seal(Bytes, Seal);
		TestTrue(TEXT("put a profile in the slot's place"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(State->GetCloudFileName(), Bytes).IsSuccess());
		State->Saved.Reset();
		State->GetSave()->SyncSlotFromCloud(State->Slot, [State](const FEFResult& Result, bool) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the misplaced file"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("a profile is not accepted as a slot"), State->Saved->HasCode(ESaveResultCodes::Corrupt));
		const TArray<uint8> Foreign = { 1, 2, 3, 4 };
		TestTrue(TEXT("another application took the file name"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(State->GetCloudFileName(), Foreign).IsSuccess());
		State->Saved.Reset();
		State->GetSave()->UploadSlotToCloud(State->Slot, [State](const FEFResult& Result) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the refused upload"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestFalse(TEXT("a previous sync grants no ownership over foreign files"), State->Saved->IsSuccess());
		TestTrue(TEXT("an immediate local save still works"), State->GetSave()->SaveNow(State->Slot).IsSuccess());
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->ReadCloudFile(State->GetCloudFileName(),
			[State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the untouched file"), [State]() { return State->CloudFile.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const TArray<uint8> Foreign = { 1, 2, 3, 4 };
		TestTrue(TEXT("even an immediate write respects the foreign file"), State->CloudFile.GetValue() == Foreign);

		const FString Protected = State->Slot + TEXT(" Native");
		const FString Local = State->GetSave()->GetFileName(Protected, 0);
		TestTrue(TEXT("an ordinary Unreal save exists locally"), UGameplayStatics::SaveGameToSlot(
			NewObject<UESaveGameData>(), Local, UESaveSettings::Get()->UserIndex));
		UESaveGameData* Remote = NewObject<UESaveGameData>();
		Remote->Info.SlotName = Protected;
		TArray<uint8> Bytes = ESaveFile::Pack(*Remote);
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Sequence = 1;
		Seal.TimeUtc = FDateTime::UtcNow();
		Seal.Revision = FGuid::NewGuid();
		ESaveFile::Seal(Bytes, Seal);
		TestTrue(TEXT("a valid remote slot has the same name"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(ESavePrivate::TestPrefix + Protected + TEXT(".sav"), Bytes).IsSuccess());
		AddExpectedMessage(TEXT("it is damaged, cut short or not a save"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		State->Saved.Reset();
		State->GetSave()->SyncSlotFromCloud(Protected, [State](const FEFResult& Result, bool) { State->Saved = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the refused download"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const FString Local = State->GetSave()->GetFileName(State->Slot + TEXT(" Native"), 0);
		TestTrue(TEXT("downloads respect a local file owned by another system"), State->Saved.IsSet() && State->Saved->HasCode(ESaveResultCodes::Blocked));
		TestNotNull(TEXT("the original Unreal save remains readable"), Cast<UESaveGameData>(
			UGameplayStatics::LoadGameFromSlot(Local, UESaveSettings::Get()->UserIndex)));
		ESaveTest::DeleteFiles(Local);
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveProfileReentryTest, "UnrealExtendedSave.ProfileSaveReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveProfileReentryTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	const FString ProfileName = ESaveTest::MakeSlotName();
	const TGuardValue<FString> Profile(GetMutableDefault<UESaveSettings>()->ProfileSlotName, ProfileName);
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		UESaveTestObject* Object = NewObject<UESaveTestObject>();
		Save->RegisterSaveable(Object, EESaveTarget::Profile);
		Object->Score = 42;
		TOptional<FEFResult> Nested;
		Object->BeforeSave = [&Nested, Save]()
		{
			if (!Nested.IsSet())
			{
				Nested = FEFResult::Success(ESavePrivate::Source);
				Nested = Save->SaveProfileNow();
			}
		};
		TestTrue(TEXT("the outer save writes the profile"), Save->SaveProfileNow().IsSuccess());
		TestTrue(TEXT("a second save inside capture is blocked"), Nested.IsSet() && Nested->HasCode(ESaveResultCodes::Blocked));
		TestEqual(TEXT("the profile was captured once"), Object->BeforeSaveCalls, 1);
		Object->BeforeSave = nullptr;
		Save->UnregisterSaveable(Object);
	}
	ESaveTest::DeleteFiles(ESaveTest::GetFileName(ProfileName, 0));
	ESaveTest::DeleteFiles(ESaveTest::GetFileName(Settings.IndexSlot, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveProfileFallbackTest, "UnrealExtendedSave.ProfileBackupSurvivesRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveProfileFallbackTest::RunTest(const FString& Parameters)
{
	ESaveTest::FScopedSettings Settings;
	const FString ProfileName = ESaveTest::MakeSlotName();
	const TGuardValue<FString> Profile(GetMutableDefault<UESaveSettings>()->ProfileSlotName, ProfileName);
	const FString First = ESaveTest::GetFileName(ProfileName, 0);
	const int32 User = GetDefault<UESaveSettings>()->UserIndex;
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		Save->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Hat"));
		TestTrue(TEXT("the first profile is saved"), Save->SaveProfileNow().IsSuccess());
	}
	TArray<uint8> Good;
	TestTrue(TEXT("the first file exists"), UGameplayStatics::LoadDataFromSlot(Good, First, User));

	// The next copy has a valid seal and metadata but duplicate record IDs in its body.
	UESaveGameData* Broken = NewObject<UESaveGameData>();
	Broken->Info.SlotName = ProfileName;
	Broken->Info.SchemaVersion = 1;
	FESaveRecord Record;
	Record.Id = TEXT("Duplicate");
	Broken->Records.Add(Record.Id, Record);
	Broken->Records.Add(TEXT("Other"), Record);
	TArray<uint8> Bytes = ESaveFile::Pack(*Broken);
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::Slot;
	Seal.Sequence = 100;
	Seal.Revision = FGuid::NewGuid();
	Seal.TimeUtc = FDateTime::UtcNow();
	ESaveFile::Seal(Bytes, Seal);
	TestTrue(TEXT("the damaged profile is newer"), UGameplayStatics::SaveDataToSlot(Bytes, ESaveTest::GetFileName(ProfileName, 1), User));
	{
		EFTest::FScopedGameInstance Game;
		UESaveSubsystem* Save = Game.GetSubsystem<UESaveSubsystem>();
		UESaveTestUnlocks* Player = Save->GetProfileObject<UESaveTestUnlocks>();
		TestTrue(TEXT("the older profile loads"), Player->Unlocks.Contains(TEXT("Hat")));
		Player->Unlocks.Add(TEXT("Scarf"));
		TestTrue(TEXT("progress can be saved again"), Save->SaveProfileNow().IsSuccess());
	}
	TArray<uint8> Backup;
	TestTrue(TEXT("the only good backup was not overwritten"), UGameplayStatics::LoadDataFromSlot(Backup, First, User) && Backup == Good);
	ESaveTest::DeleteFiles(First);
	ESaveTest::DeleteFiles(ESaveTest::GetFileName(Settings.IndexSlot, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveRemoteProfileResetTest, "UnrealExtendedSave.RemoteProfileReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveRemoteProfileResetTest::RunTest(const FString& Parameters)
{
	struct FState : ESaveTest::FSteamState
	{
		TStrongObjectPtr<UESaveTestObject> Registered;
		bool bDownloaded = false;
	};
	const TSharedRef<FState> State = MakeShared<FState>();
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the initial profile sync"), [State]() { return !State->GetSave()->IsBusy(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Save = State->GetSave();
		State->Registered.Reset(NewObject<UESaveTestObject>());
		Save->RegisterSaveable(State->Registered.Get(), EESaveTarget::Profile);
		State->Registered->Score = 42;
		State->Registered->Unlocked.Add(TEXT("Hat"));
		TestTrue(TEXT("the local profile contains progress"), Save->SaveProfileNow().IsSuccess());

		const FString ProfileName = UESaveSettings::Get()->ProfileSlotName;
		const UESaveGameData* Local = Save->PeekSlot(ProfileName);
		if (!TestNotNull(TEXT("the local profile is readable"), Local))
		{
			State->Saved = FEFResult::Cancelled(ESavePrivate::Source);
			return;
		}
		// Another device received this revision and then reset its profile. This is an
		// authoritative successor, so no object from the old revision should be merged back.
		UESaveGameData* Empty = NewObject<UESaveGameData>();
		Empty->Info.SlotName = ProfileName;
		Empty->Info.SchemaVersion = UESaveSettings::Get()->CurrentSchemaVersion;
		Empty->Info.EarlierRevisions.Add(Local->Info.Revision);
		FESaveSeal Seal;
		Seal.Format = ESaveFormat::Slot;
		Seal.Sequence = Local->Info.SaveSequence + 1;
		Seal.Revision = FGuid::NewGuid();
		Seal.TimeUtc = FDateTime::UtcNow();
		State->PreservedRevision = Seal.Revision;
		TArray<uint8> Bytes = ESaveFile::Pack(*Empty);
		ESaveFile::Seal(Bytes, Seal);
		TestTrue(TEXT("the later reset is on the other device"), State->Game->GetSubsystem<UEFLocalPlatformProvider>()
			->WriteCloudFileNow(ESavePrivate::TestPrefix + ProfileName + TEXT(".sav"), Bytes).IsSuccess());
		// A failed destination check must also protect live state. The downloaded reset
		// cannot be applied before the platform finishes checking the older copy.
		TestTrue(TEXT("another system owns the profile destination"), UGameplayStatics::SaveGameToSlot(
			NewObject<UESaveGameData>(), Save->GetFileName(ProfileName, 1), UESaveSettings::Get()->UserIndex));
		Save->SyncProfileFromCloud([State](const FEFResult& Result, bool) { State->Saved = Result; });
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the protected profile destination"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Save = State->GetSave();
		TestTrue(TEXT("the profile download was blocked"), State->Saved.IsSet() && State->Saved->HasCode(ESaveResultCodes::Blocked));
		TestEqual(TEXT("the local score is unchanged"), State->Registered->Score, 42);
		TestEqual(TEXT("no restore was broadcast"), State->Registered->AfterLoadCalls, 0);
		const FString Destination = Save->GetFileName(UESaveSettings::Get()->ProfileSlotName, 1);
		const int32 User = UESaveSettings::Get()->UserIndex;
		TestNotNull(TEXT("the native profile destination is intact"), Cast<UESaveGameData>(UGameplayStatics::LoadGameFromSlot(Destination, User)));
		TestTrue(TEXT("the destination is released for a retry"), UGameplayStatics::DeleteGameInSlot(Destination, User));
		State->Saved.Reset();
		Save->SyncProfileFromCloud([State](const FEFResult& Result, bool bDownloaded)
		{
			State->Saved = Result;
			State->bDownloaded = bDownloaded;
		});
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the authoritative profile reset"), [State]() { return State->Saved.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		UESaveSubsystem* Save = State->GetSave();
		TestTrue(TEXT("the profile was downloaded"), State->Saved.IsSet() && State->Saved->IsSuccess() && State->bDownloaded);
		TestEqual(TEXT("the old score was cleared"), State->Registered->Score, 0);
		TestTrue(TEXT("the old collection was cleared"), State->Registered->Unlocked.IsEmpty());
		TestEqual(TEXT("the registered object can rebuild its runtime state"), State->Registered->AfterLoadCalls, 1);
		TestTrue(TEXT("the next save succeeds"), Save->SaveProfileNow().IsSuccess());
		const UESaveGameData* Profile = Save->PeekSlot(UESaveSettings::Get()->ProfileSlotName);
		TestTrue(TEXT("the save did not recreate stale progress"), Profile && Profile->Records.IsEmpty()
			&& Profile->Info.Revision == State->PreservedRevision);
		State->Registered->Score = 12;
		Save->ResetProfile();
		TestTrue(TEXT("a local reset also notifies the object once"), State->Registered->Score == 0 && State->Registered->AfterLoadCalls == 2);
		State->Finish();
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamProfileTest, "UnrealExtendedSave.SteamProfileOfTwoComputers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamProfileTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	State->GetSave()->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Hat"));
	State->GetSave()->SaveProfile([State](const FEFResult& Result) { State->Saved = Result; });

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the profile of the first computer"), [State]() { return State->Saved.IsSet() && !State->GetSave()->IsBusy(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the profile is saved"), State->Saved->IsSuccess());

		// The second computer has a profile of its own from an evening without Steam.
		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = false;
		State->Restart(/*bElsewhere*/ true);
		TestEqual(TEXT("without Steam it starts empty"), State->GetSave()->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Num(), 0);
		State->GetSave()->GetProfileObject<UESaveTestUnlocks>()->Unlocks.Add(TEXT("Scarf"));
		TestTrue(TEXT("and is saved"), State->GetSave()->SaveNow(State->Slot).IsSuccess());

		GetMutableDefault<UEFPlatformSettings>()->bLocalProviderCloudStorage = true;
		State->Restart(/*bElsewhere*/ false);
		// The merge notification must guard against a recursive reset just like a direct replacement.
		State->GetSave()->OnProfileLoaded.AddDynamic(State->GetSave(), &UESaveSubsystem::ResetProfile);
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sync"), [State]() { return !State->GetSave()->IsBusy() && State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		const TSet<FName>& Unlocks = State->GetSave()->GetProfileObject<UESaveTestUnlocks>()->Unlocks;
		TestTrue(TEXT("the player has what both computers had"), Unlocks.Num() == 2 && Unlocks.Contains(TEXT("Hat")) && Unlocks.Contains(TEXT("Scarf")));
		State->Finish();
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
