// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "Kismet/GameplayStatics.h"
#include "ModularSettings/Components/EFPlayerSettingsComponent.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/SaveGame/EFSettingsSaveGame.h"
#include "ModularSettings/SaveGame/EFSettingsWrites.h"
#include "ModularSettings/UI/EFSettingsWidgetBase.h"
#include "Testing/EFTestHelpers.h"

/** The private steps of the settings classes, for tests that take them one at a time. */
struct FEFSettingsTestAccess
{
	// Files of their own: a test neither reads nor replaces the settings of the project it runs in.
	static constexpr const TCHAR* LocalSlot = TEXT("EFSettingsTest");
	static constexpr const TCHAR* PlayerSlot = TEXT("EFPlayerSettingsTest");

	static void DeleteFiles()
	{
		for (const TCHAR* Slot : { LocalSlot, PlayerSlot })
		{
			UGameplayStatics::DeleteGameInSlot(Slot, 0);
			UGameplayStatics::DeleteGameInSlot(FString(Slot) + TEXT("_v1"), 0);
			UGameplayStatics::DeleteGameInSlot(EFSettingsSlots::GetUnreadableSlotName(Slot), 0);
		}
	}

	// ---- UEFModularSettingsSubsystem ----

	/** Takes the project's settings out and turns to the test file. */
	static void Empty(UEFModularSettingsSubsystem& Subsystem)
	{
		FEFSettingsWrites::ForSlot(Subsystem.SaveSlotName, 0)->Flush();
		Subsystem.SaveSlotName = LocalSlot;
		Subsystem.FailedSnapshot = nullptr;
		Subsystem.PersistedSnapshot = nullptr;
		Subsystem.SaveStatus = EEFSettingsSaveStatus::Idle;
		Subsystem.LastChanges.Reset();
		Subsystem.SourceAssets.Reset();
		Subsystem.SlotGuard = FEFSettingsSlotGuard();
		Subsystem.Settings.Reset();
		Subsystem.PreviousSettingsSnapshot.Reset();
		Subsystem.LoadedUserValues.Reset();
		Subsystem.LoadedDeviceBuckets.Reset();
		Subsystem.HeldValues.Reset();
		Subsystem.DeviceScopedTags.Reset();
	}

	/** A reload also applies the loaded values, as at startup. */
	static void LoadAndApply(UEFModularSettingsSubsystem& Subsystem)
	{
		Subsystem.LoadFromDisk();
	}

	/** What the settings change in the game's views. */
	static const FEFViewAdjustments& GetViewAdjustments(const UEFModularSettingsSubsystem& Subsystem) { return Subsystem.ViewAdjustments; }

	/** What the save that follows a setting applied at once writes. */
	static const UEFSettingsSaveGame* BuildConfirmedSave(UEFModularSettingsSubsystem& Subsystem) { return Subsystem.BuildSaveGame(/*bConfirmedOnly*/ true); }

	static void FailBackup(UEFModularSettingsSubsystem& Subsystem, bool bFail)
	{
		Subsystem.SlotGuard.bFailBackupForTest = bFail;
	}

	static uint64 BeginAsyncLoad(UEFModularSettingsSubsystem& Subsystem) { return Subsystem.BeginAsyncLoad(); }

	static void CompleteAsyncLoad(UEFModularSettingsSubsystem& Subsystem, uint64 Request, USaveGame* Loaded)
	{
		Subsystem.HandleAsyncLoadComplete(LocalSlot, 0, Loaded, Request);
	}

	// ---- UEFPlayerSettingsComponent ----

	static void FailBackup(UEFPlayerSettingsComponent& Component, bool bFail)
	{
		Component.SlotGuard.bFailBackupForTest = bFail;
	}

	static void WritePlayer(UEFPlayerSettingsComponent& Component) { Component.WritePlayerSettings(); }

	static UEFPlayerSettingsComponent* AddPlayerComponent(AActor& Owner, bool bBeginPlay, bool bFailBackup = false, int32 PlatformUser = 0)
	{
		UEFPlayerSettingsComponent* Component = NewObject<UEFPlayerSettingsComponent>(&Owner);
		Component->FirstSaveSlotName = PlayerSlot;
		Component->TestPlatformUser = PlatformUser;
		FailBackup(*Component, bFailBackup);
		Component->RegisterComponent();
		if (bBeginPlay && !Component->HasBegunPlay())
		{
			Component->BeginPlay();
		}
		return Component;
	}

	static void SetPlatformUser(UEFPlayerSettingsComponent& Component, int32 User) { Component.TestPlatformUser = User; }
	static void Flush(UEFPlayerSettingsComponent& Component) { Component.ExecutePendingSave(); }

	static void EndPlay(UEFPlayerSettingsComponent& Component) { Component.EndPlay(EEndPlayReason::Quit); }

	/** The server receives the owning client's newest change. */
	static void ReceiveChange(UEFPlayerSettingsComponent& Server, const UEFPlayerSettingsComponent& Client, FGameplayTag Tag, const FString& Value, int32 Request)
	{
		check(Request <= Client.LastRequest);
		Server.ServerUpdateSetting_Implementation(Tag, Value, Request);
	}
	static int32 GetLastRequest(const UEFPlayerSettingsComponent& Client) { return Client.LastRequest; }

	/** A client receives the server's runtime settings, as property replication delivers them. */
	static void Replicate(const UEFPlayerSettingsComponent& Server, UEFPlayerSettingsComponent& Client)
	{
		// The array is always as long as the server's. Its settings arrive without their tag, so they are left out here.
		Client.Settings.SetNum(Server.Settings.Num());
		Client.OnRep_Settings();
		Client.RuntimeSettingDefinitions = Server.RuntimeSettingDefinitions;
		Client.OnRep_RuntimeSettingDefinitions();
	}

	// ---- UEFSettingsWidgetBase ----

	static void SetUpRow(UEFSettingsWidgetBase& Row, const FGameplayTag& Tag, EEFSettingConfirmationType ConfirmationType)
	{
		Row.SettingsTag = Tag;
		Row.ConfirmationType = ConfirmationType;
	}
};

/** A game whose settings subsystem starts without settings and saves to the test file. */
class FEFSettingsFixture
{
public:
	EFTest::FScopedGameInstance Game;
	UEFModularSettingsSubsystem* Subsystem = nullptr;

	FEFSettingsFixture()
	{
		Subsystem = Game.GetSubsystem<UEFModularSettingsSubsystem>();
		check(Subsystem);
		FEFSettingsTestAccess::DeleteFiles();
		FEFSettingsTestAccess::Empty(*Subsystem);
	}

	~FEFSettingsFixture()
	{
		// Nothing of the test's may be written over the project's own settings when the game shuts down.
		FEFSettingsTestAccess::Empty(*Subsystem);
		FEFSettingsTestAccess::DeleteFiles();
	}

	/** A setting that is not registered yet, so the test can still author it. */
	template <typename SettingType>
	SettingType* Make(const FGameplayTag& Tag) const
	{
		SettingType* Setting = NewObject<SettingType>(Subsystem);
		Setting->SettingTag = Tag;
		return Setting;
	}

	static void WriteFile(const TCHAR* Slot, const FGameplayTag& Tag, const FString& Value)
	{
		UEFSettingsSaveGame* Save = NewObject<UEFSettingsSaveGame>();
		Save->SaveVersion = UEFSettingsSaveGame::SparseSaveVersion;
		Save->StoredSettings.Add(Tag, Value);
		Save->PlayerSettings.Add(Tag, Value);
		UGameplayStatics::SaveGameToSlot(Save, Slot, 0);
	}

	/** The local value in the test file; empty when it holds none. */
	static FString ReadLocal(const FGameplayTag& Tag)
	{
		const UEFSettingsSaveGame* Save = EFSettingsSlots::Load(FEFSettingsTestAccess::LocalSlot, 0);
		return Save ? Save->StoredSettings.FindRef(Tag) : FString();
	}

	/** The player's value in the test file; empty when it holds none. */
	static FString ReadPlayer(const FGameplayTag& Tag)
	{
		const UEFSettingsSaveGame* Save = EFSettingsSlots::Load(FEFSettingsTestAccess::PlayerSlot, 0);
		return Save ? Save->PlayerSettings.FindRef(Tag) : FString();
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS
