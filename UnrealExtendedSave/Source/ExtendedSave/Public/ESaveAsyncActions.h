// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/EFAsyncActionBase.h"
#include "ESaveTypes.h"
#include "ESaveAsyncActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FESaveSucceededPin);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESaveLoadedPin, bool, bRestoredFromBackup);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESaveThumbnailPin, const TArray<uint8>&, ImageBytes);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESaveCloudSyncedPin, bool, bDownloaded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESaveSteamSyncedPin, int32, Downloaded, int32, Uploaded);

/** Base for the save nodes: failure pin, result source. */
UCLASS(Abstract)
class EXTENDEDSAVE_API UESaveAsyncActionBase : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FEFAsyncFailurePin OnFailure;

protected:
	virtual void BroadcastFailure(const FEFResult& Result) override { OnFailure.Broadcast(Result); }
	virtual FName GetResultSource() const override { return TEXT("Save"); }
};

UCLASS()
class EXTENDEDSAVE_API UESaveAsyncSaveSlot : public UESaveAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable)
	FESaveSucceededPin OnSaved;

	/**
	 * Captures the world and writes it to the slot. The save has the state of this moment, whatever the next node does.
	 * Display Name is shown in slot lists; empty keeps the slot's previous name.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Save Game To Slot (Extended)"))
	static UESaveAsyncSaveSlot* SaveGameToSlot(UObject* WorldContextObject, const FString& SlotName, const FString& DisplayName, float TimeoutSeconds = 0.f);

protected:
	virtual void ExecuteAction() override;

private:
	FString RequestedSlotName;
	FString RequestedDisplayName;
};

UCLASS()
class EXTENDEDSAVE_API UESaveAsyncLoadSlot : public UESaveAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Restored From Backup: the newest copy could not be read and the previous save was loaded. */
	UPROPERTY(BlueprintAssignable)
	FESaveLoadedPin OnLoaded;

	/** Reads the slot and restores the current level (Apply To Current World), opens the saved one (Open Saved Level), or fills only the objects (Data Only). */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Load Game From Slot (Extended)"))
	static UESaveAsyncLoadSlot* LoadGameFromSlot(UObject* WorldContextObject, const FString& SlotName, EESaveLoadMode Mode = EESaveLoadMode::ApplyToCurrentWorld, float TimeoutSeconds = 0.f);

protected:
	virtual void ExecuteAction() override;

private:
	FString RequestedSlotName;
	EESaveLoadMode RequestedMode = EESaveLoadMode::ApplyToCurrentWorld;
};

UCLASS()
class EXTENDEDSAVE_API UESaveAsyncLoadThumbnail : public UESaveAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Image Bytes: the PNG or JPEG that the game stored with the save. Empty when it has none. */
	UPROPERTY(BlueprintAssignable)
	FESaveThumbnailPin OnLoaded;

	/** Reads the image of a slot for a load menu, without loading the slot. Import Buffer as Texture 2D turns it into a texture. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Load Save Slot Thumbnail"))
	static UESaveAsyncLoadThumbnail* LoadSaveSlotThumbnail(UObject* WorldContextObject, const FString& SlotName, float TimeoutSeconds = 0.f);

protected:
	virtual void ExecuteAction() override;

private:
	FString RequestedSlotName;
};

UCLASS()
class EXTENDEDSAVE_API UESaveAsyncSyncFromCloud : public UESaveAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Downloaded: the local slot was replaced by the cloud copy. Load the slot to use it. */
	UPROPERTY(BlueprintAssignable)
	FESaveCloudSyncedPin OnSynced;

	UFUNCTION(BlueprintCallable, Category = "Extended Save|Cloud", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Sync Save Slot From Cloud"))
	static UESaveAsyncSyncFromCloud* SyncSlotFromCloud(UObject* WorldContextObject, const FString& SlotName, float TimeoutSeconds = 60.f);

protected:
	virtual void ExecuteAction() override;

private:
	FString RequestedSlotName;
};

UCLASS()
class EXTENDEDSAVE_API UESaveAsyncSaveProfile : public UESaveAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Also when nothing in it had changed. */
	UPROPERTY(BlueprintAssignable)
	FESaveSucceededPin OnSaved;

	/** Writes the player's profile, if anything in it changed. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Profile", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Save Player Profile (Extended)"))
	static UESaveAsyncSaveProfile* SavePlayerProfile(UObject* WorldContextObject, float TimeoutSeconds = 0.f);

protected:
	virtual void ExecuteAction() override;
};

UCLASS()
class EXTENDEDSAVE_API UESaveAsyncSyncProfile : public UESaveAsyncActionBase
{
	GENERATED_BODY()

public:
	/** Downloaded: the objects in the profile have other values now. */
	UPROPERTY(BlueprintAssignable)
	FESaveCloudSyncedPin OnSynced;

	/** Brings the profile in line with the cloud, after the player has signed in. With Steam saves it happens by itself. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Profile", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Sync Player Profile From Cloud"))
	static UESaveAsyncSyncProfile* SyncPlayerProfile(UObject* WorldContextObject, float TimeoutSeconds = 60.f);

protected:
	virtual void ExecuteAction() override;
};

UCLASS()
class EXTENDEDSAVE_API UESaveAsyncSyncWithSteam : public UESaveAsyncActionBase
{
	GENERATED_BODY()

public:
	/** How many slots came from Steam and how many went there. */
	UPROPERTY(BlueprintAssignable)
	FESaveSteamSyncedPin OnSynced;

	/**
	 * Brings every slot on this machine and on Steam Cloud in line. This runs by itself when the game
	 * starts and after each save; use it to wait for that before showing a load menu.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Steam", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", DisplayName = "Sync Saves With Steam"))
	static UESaveAsyncSyncWithSteam* SyncSavesWithSteam(UObject* WorldContextObject, float TimeoutSeconds = 30.f);

protected:
	virtual void ExecuteAction() override;
};
