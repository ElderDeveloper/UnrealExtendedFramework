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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESaveSteamSyncTest, "UnrealExtendedSave.SteamSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESaveSteamSyncTest::RunTest(const FString& Parameters)
{
	const TSharedRef<ESaveTest::FSteamState> State = MakeShared<ESaveTest::FSteamState>();
	UESaveSubsystem* Save = State->GetSave();
	TestTrue(TEXT("Steam saves are on"), Save->IsSteamSaveEnabled());
	TestTrue(TEXT("files are kept apart per Steam user"), !State->UserPrefix.IsEmpty() && !UESaveSubsystem::IsValidSlotName(State->UserPrefix + State->Slot));
	Save->SetValue(TEXT("Step"), TEXT("1"));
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
		TestEqual(TEXT("with its values"), ESaveTest::GetValue(LatentSave, TEXT("Step")), FString(TEXT("1")));
		TestTrue(TEXT("and is listed"), ESaveTest::IsListed(LatentSave, State->Slot));
		TestTrue(TEXT("the slot is deleted"), LatentSave->DeleteSlot(State->Slot));
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the delete on Steam"), [State]() { return !State->GetSave()->IsBusy() && State->GetSave()->GetSteamState() == EESaveSteamState::UpToDate; }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([State]()
	{
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->ReadCloudFile(State->Slot + TEXT(".sav"), [State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the file on Steam"), [State]() { return State->CloudFile.IsSet(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		FESaveSeal Seal;
		TestTrue(TEXT("Steam keeps a mark of the delete for the player's other computers"), ESaveFile::Check(State->CloudFile.GetValue(), Seal) == ESaveFile::EState::Intact && Seal.bDeleted);

		State->Restart(/*bElsewhere*/ false);
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the sync after a restart"), [State]() { return !State->GetSave()->IsBusy(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestFalse(TEXT("the slot stays deleted"), State->GetSave()->DoesSlotExist(State->Slot));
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
	Save->SetValue(TEXT("Step"), TEXT("here"));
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
		Other->Info.SaveTimeUtc = FDateTime::UtcNow();
		Other->Info.SchemaVersion = 1;
		Other->Info.bSealed = true;
		Other->Values.Add(TEXT("Step"), TEXT("there"));
		TArray<uint8> Bytes;
		TestTrue(TEXT("the other save is written"), UGameplayStatics::SaveGameToMemory(Other, Bytes));
		FESaveSeal Seal;
		Seal.Sequence = 1;
		Seal.Revision = FGuid::NewGuid();
		Seal.TimeUtc = Other->Info.SaveTimeUtc;
		ESaveFile::Seal(Bytes, Seal);
		State->Saved.Reset();
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->WriteCloudFile(State->Slot + TEXT(".sav"), Bytes, [State](const FEFResult& Result) { State->Saved = Result; });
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
		LatentSave->ResolveCloudConflict(State->Slot, /*bKeepLocalSave*/ false);
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Loaded = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the load"), [State]() { return State->Loaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
	{
		TestTrue(TEXT("the slot loads"), State->Loaded->IsSuccess());
		TestEqual(TEXT("with the save that was chosen"), ESaveTest::GetValue(State->GetSave(), TEXT("Step")), FString(TEXT("there")));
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
	Save->SetValue(TEXT("Step"), TEXT("here"));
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
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->WriteCloudFile(State->Slot + TEXT(".sav"), *NewerFile, [State](const FEFResult& Result) { State->Saved = Result; });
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
		State->Game->GetSubsystem<UEFLocalPlatformProvider>()->ReadCloudFile(State->Slot + TEXT(".sav"), [State](const FEFResult&, const TArray<uint8>& Bytes) { State->CloudFile = Bytes; });
		LatentSave->LoadSlot(State->Slot, EESaveLoadMode::ApplyToCurrentWorld, [State](const FEFResult& Result, bool) { State->Loaded = Result; });
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("both saves"), [State]() { return State->CloudFile.IsSet() && State->Loaded.IsSet(); }, 30.f));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State, NewerFile]()
	{
		TestTrue(TEXT("the newer save stays on Steam, though the one here is more recent"), State->CloudFile.GetValue() == *NewerFile);
		TestTrue(TEXT("the one here still loads"), State->Loaded->IsSuccess());
		TestEqual(TEXT("with its values"), ESaveTest::GetValue(State->GetSave(), TEXT("Step")), FString(TEXT("here")));
		State->Finish();
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
