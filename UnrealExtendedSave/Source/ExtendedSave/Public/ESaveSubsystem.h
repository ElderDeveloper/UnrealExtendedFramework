// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "ESaveGameData.h"
#include "ESaveTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "GameplayTagContainer.h"
#include "Result/EFResult.h"
#if !UE_BUILD_SHIPPING
#include "Messages/EFGameplayTrace.h"
#endif
#include "Subsystems/GameInstanceSubsystem.h"
#include "Templates/SubclassOf.h"
#include "ESaveSubsystem.generated.h"

class AGameModeBase;
class APawn;
class APlayerController;
class FESaveCapture;
class FESaveRestore;
class FESaveWorldDirectory;
class UEFPlatformProviderSubsystem;
class UESaveableComponent;
class ULevel;
class UWorld;
struct FWorldContext;
struct FESaveCopy;
struct FESaveSnapshot;
struct FESaveWriteRequest;
struct FESaveCloudRequest;
struct FESaveSlotSync;
struct FESaveSlotWrite;
struct FESavePendingPack;
struct FESaveSteamSync;
struct FESaveSyncState;
struct FStreamableHandle;
enum class EESaveSyncAction : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESaveSlotEvent, const FString&, SlotName, bool, bSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FESaveSlotsChangedEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FESaveProfileEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FESaveCloudConflictEvent, const FString&, SlotName, const FESaveSlotInfo&, LocalSave, const FESaveSlotInfo&, CloudSave);

/**
 * Save games for one game instance.
 *
 *     UESaveSubsystem* Save = UESaveSubsystem::Get(this);
 *     Save->GetSaveObject<UMyProgress>()->Money += 50;
 *     Save->SaveSlot(TEXT("Slot1"), [](const FEFResult& Result) { ... }, TEXT("Chapter 3"));
 *     Save->LoadSlot(TEXT("Slot1"), EESaveLoadMode::OpenSavedLevel);
 *
 * What is saved:
 * - Save objects: the game's own USaveGame classes, with everything in them. One of each class for a slot
 *   (GetSaveObject), and one for the player's profile (GetProfileObject).
 * - Actors with a UESaveableComponent: their SaveGame properties and their components', their
 *   transform, whether a placed actor was destroyed, and runtime-spawned actors (spawned again on load).
 * - Objects that implement IESaveable and are registered with RegisterSaveable: their SaveGame properties.
 * - Slot metadata for menus: display name, time, play time, level, thumbnail, extra fields.
 *
 * The profile is one more save beside the slots, for what belongs to the player and not to one playthrough. It
 * is there as soon as this subsystem is, and is written after a slot is saved, when SaveProfile asks for it, and
 * when the game closes.
 *
 * How it is stored:
 * - Through Unreal's save game system (Saved/SaveGames on desktop, the platform's save storage on
 *   consoles), asynchronously.
 * - With bKeepBackup, each save goes to the older of two files, so the last good save survives a
 *   crash mid-write; loading falls back to the other copy when one is damaged or cut short.
 * - Each save carries the schema version; older saves are upgraded by UESaveMigration steps. A save of a
 *   newer version of the game is neither loaded nor replaced, here or in the cloud.
 * - Saves, loads, deletes and syncs run one at a time, in the order they were requested.
 * - With Save to Steam, every slot is kept on Steam Cloud too (see the Steam section below).
 *
 * Every call that takes a callback answers it exactly once, with an FEFResult (Source "Save").
 * Results are also broadcast on OnSlotSaved / OnSlotLoaded and as Extended.Save.* messages.
 */
UCLASS()
class EXTENDEDSAVE_API UESaveSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	using FOnSaved = TFunction<void(const FEFResult& Result)>;
	using FOnLoaded = TFunction<void(const FEFResult& Result, bool bRestoredFromBackup)>;
	using FOnCloudSynced = TFunction<void(const FEFResult& Result, bool bDownloaded)>;
	using FOnSteamSynced = TFunction<void(const FEFResult& Result, int32 Downloaded, int32 Uploaded)>;
	using FOnThumbnailLoaded = TFunction<void(const FEFResult& Result, const TArray<uint8>& ImageBytes)>;

	static UESaveSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// Slots

	/**
	 * Captures the world and writes it to SlotName. DisplayName is shown in slot lists; empty keeps the previous one.
	 * The save has the state of this call. What comes after it, such as another level or blocked saving, does not change
	 * it. Only while another save or load runs, or from inside one's callback, it waits and takes the state then.
	 */
	void SaveSlot(const FString& SlotName, FOnSaved OnDone = nullptr, const FString& DisplayName = FString());

	/**
	 * Saves soon: into the slot that is being played, or into the autosave slot when none is yet. Requests that come
	 * while one waits are answered by the same save, so call it whenever something worth saving has changed.
	 * A new game finishes the old request if saving is allowed. Loading another game discards the old request.
	 * WithinSeconds is the longest it may wait; -1 takes Request Save Delay of the project settings.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void RequestSave(float WithinSeconds = -1.f);

	/**
	 * Saves at once and returns when the files are written, together with the profile. The game stands still
	 * meanwhile, so use it only where nothing may come after it; Save When Game Closes in the project settings does
	 * this by itself. Without a name it saves where RequestSave would. A successful write also answers earlier
	 * queued saves for this slot in the current game. Requests issued during capture still run later.
	 */
	FEFResult SaveNow(const FString& SlotName = FString());

	/**
	 * Blocks every save while any reason is set, such as a cutscene or the final fight. Save Slot fails with Blocked, a
	 * requested save waits, and autosaves are left out. The profile is still saved, and loading works as always.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void SetSavingBlocked(FName Reason, bool bBlocked);

	UFUNCTION(BlueprintPure, Category = "Extended Save")
	bool IsSavingBlocked() const { return SaveBlockers.Num() > 0; }

	/**
	 * Reads SlotName, upgrades it to the current schema version and makes it the active save. With
	 * ApplyToCurrentWorld the world is restored now; with OpenSavedLevel the saved level opens and
	 * restores itself as it loads (the callback runs before the level has opened). DataOnly leaves the level to the game.
	 */
	void LoadSlot(const FString& SlotName, EESaveLoadMode Mode = EESaveLoadMode::ApplyToCurrentWorld, FOnLoaded OnDone = nullptr);

	/**
	 * Deletes both copies of the slot, and with Steam saves its cloud copy. Returns false when there was
	 * nothing to delete. The slot is gone from the list at once; while a save or load runs, its files
	 * go right after that.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	bool DeleteSlot(const FString& SlotName);

	/** Every slot, newest first, without loading them. Their thumbnails are left out: LoadSlotThumbnail reads one. */
	UFUNCTION(BlueprintPure, Category = "Extended Save")
	TArray<FESaveSlotInfo> GetSlots() const;

	/**
	 * Reads the image that the game stored with the slot's save, without loading the slot. The game goes on meanwhile.
	 * ImageBytes is empty for a save without one, which bHasThumbnail in the slot list says as well. Call it for the
	 * slots that a load menu shows, and again after OnSlotsChanged.
	 */
	void LoadSlotThumbnail(const FString& SlotName, FOnThumbnailLoaded OnDone);

	UFUNCTION(BlueprintPure, Category = "Extended Save")
	bool DoesSlotExist(const FString& SlotName) const;

	/**
	 * Forgets the active save: play time 0, save objects with their defaults. Actors and registered objects keep their
	 * current state. To leave a level for the new game, use StartNewGameInLevel: otherwise the level that is left still
	 * counts as a part of the new game, and is the same as before when the player comes back to it.
	 * Supersedes unfinished loads and their dependent saves. Call outside of save capture callbacks.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void StartNewGame();

	/**
	 * Starts a new game and opens its first level, which may be the one that is running. Save objects have their
	 * defaults as soon as this returns. Returns false during capture or when there is no such level.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	bool StartNewGameInLevel(TSoftObjectPtr<UWorld> Level);

	/**
	 * The slot that is being played: the one last loaded, or saved by the game. An autosave, or the save when the game
	 * closes, is a copy beside it. Only a game that has no slot yet goes on in its autosave. Empty before the first save.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save")
	FString GetActiveSlotName() const { return ActiveSlotName; }

	/** Seconds played since a new game, including the play time of the loaded save. */
	UFUNCTION(BlueprintPure, Category = "Extended Save")
	double GetPlayTimeSeconds() const;

	/**
	 * True while a save, load, delete or sync is running, and while a load opens its level. Requests
	 * made meanwhile wait their turn.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save")
	bool IsBusy() const { return bOperationRunning; }

	/** The state the next save writes: records and slot metadata. */
	UESaveGameData* GetActiveData() const { return ActiveData; }

	/**
	 * Reads a slot, or the profile, without loading it: for tools and tests, or to take something over from another
	 * slot. It comes as it was written, without migrations, and changes to it go nowhere. The game waits for the disk.
	 * None when there is no save that this version of the game can read.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Debug")
	UESaveGameData* PeekSlot(const FString& SlotName);

	/**
	 * True for a save made by a newer version of the game. This one cannot load it, does not save over it
	 * and leaves it as it is in the cloud; only deleting the slot frees it. For a load menu, which can ask
	 * the player to update the game.
	 */
	static bool IsFromNewerVersion(const FESaveSlotInfo& Info);

	/** Slot names may hold letters, digits, spaces, '-' and '_' (not "__"), up to 64 characters. */
	static bool IsValidSlotName(const FString& SlotName);

	// Slot metadata

	/** An image (PNG or JPEG bytes) stored with the next save, for load menus. LoadSlotThumbnail reads it back. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void SetNextSaveThumbnail(const TArray<uint8>& ImageBytes);

	/** An extra field stored in the slot metadata, e.g. Difficulty = Hard. An empty Value removes it. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void SetSlotExtra(const FString& Key, const FString& Value);

	// Save objects

	/**
	 * The save object of that class: in the slot that is being played, or in the profile. There is always one. A new
	 * game gives it its defaults and a load other values, but it stays the same object, so it can be kept in a
	 * variable. Everything in it is saved except Transient variables. None only for an abstract class.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Objects", meta = (DeterminesOutputType = "Class"))
	USaveGame* GetSaveObject(TSubclassOf<USaveGame> Class, EESaveTarget Target = EESaveTarget::Slot);

	template <typename T>
	T* GetSaveObject()
	{
		return Cast<T>(GetSaveObject(T::StaticClass(), EESaveTarget::Slot));
	}

	template <typename T>
	T* GetProfileObject()
	{
		return Cast<T>(GetSaveObject(T::StaticClass(), EESaveTarget::Profile));
	}

	/**
	 * Whether the slot that is being played, or the profile, was saved with an object of that class. False in a new
	 * game, and for the profile as long as the object has only its defaults.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Objects")
	bool HasSavedObject(TSubclassOf<USaveGame> Class, EESaveTarget Target = EESaveTarget::Slot) const;

	/**
	 * Takes over the values of an object that the game loaded with Unreal's own save functions, and returns the save
	 * object that has them now. For the move of older saves into this plugin: load the old file, adopt what is in it,
	 * then save. Neither the old object nor its file changes.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Objects")
	USaveGame* AdoptSaveObject(USaveGame* Object, EESaveTarget Target = EESaveTarget::Slot);

	// The player's profile

	/** Writes the profile, if anything in it changed. OnDone also answers when there was nothing to write. */
	void SaveProfile(FOnSaved OnDone = nullptr);

	/** Writes the profile soon; requests that come close together become one. As RequestSave. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Profile")
	void RequestProfileSave(float WithinSeconds = -1.f);

	/** Writes the profile, if anything in it changed, and returns when it is written. The game stands still meanwhile, as in SaveNow. */
	FEFResult SaveProfileNow();

	/**
	 * False when the profile's file is from a newer version of the game, or could not be upgraded. The game then goes
	 * on with an empty profile, and leaves the file as it is.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Profile")
	bool CanSaveProfile() const { return !bProfileLocked && IsIndexUserCurrent(); }

	/** Gives every object in the profile its defaults, for "delete my progress" in an options menu. Save Profile makes it last. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Profile")
	void ResetProfile();

	/**
	 * Brings the profile in line with the cloud, and merges both when each has something new (ProfileConflictPolicy).
	 * With Steam saves this happens by itself; for another store call it when the player has signed in.
	 * bDownloaded says whether the objects in the profile changed.
	 */
	void SyncProfileFromCloud(FOnCloudSynced OnDone = nullptr);

	/** The profile got other values: from the cloud, or because another Steam user plays. Not called for the first load, which is done before anything can listen. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Save|Profile")
	FESaveProfileEvent OnProfileLoaded;

	// Saveable objects

	/**
	 * Includes an object that implements IESaveable (and is not an actor with a UESaveableComponent)
	 * in saves of the slot, or in the profile. If its state is saved there, it is restored at once.
	 * Each id must be unique across both targets. Registering the same object again is safe.
	 * Replacing the profile resets registered profile properties to their defaults before restoration.
	 * OnAfterLoad also runs for a profile object whose record was removed.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void RegisterSaveable(UObject* Object, EESaveTarget Target = EESaveTarget::Slot);

	/** Stops saving the object. Its current state is kept in the active save. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void UnregisterSaveable(UObject* Object);

	/** A reference to a saved actor or object that can be kept while its level is gone. Not set for one without a Saveable component or save id. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|References")
	FESaveReference MakeReference(const UObject* Object);

	/** What the reference names, or None while it is not there: its level is not loaded, or it was destroyed. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|References", meta = (DeterminesOutputType = "Class"))
	UObject* FindReferenced(const FESaveReference& Reference, TSubclassOf<UObject> Class = nullptr);

	template <typename T>
	T* FindReferenced(const FESaveReference& Reference)
	{
		return Cast<T>(FindReferenced(Reference, T::StaticClass()));
	}

	/** Copies the state of every live saveable into the active save without writing to disk. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void CaptureWorldState();

	/**
	 * Restores the player's pawn, controller and player state from the active save. A load does this by
	 * itself, once, when the player has a pawn; use it for a player who left and joins again.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save")
	void RestorePlayer(APlayerController* Player);

	// Autosave

	/**
	 * Saves to the autosave slot now, or once the running save or load is done, unless autosave is blocked. RequestSave
	 * goes on to save into the slot that is being played.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Autosave")
	void RequestAutosave();

	/** Blocks autosaves while any reason is set, e.g. Cutscene, Combat, MainMenu. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Autosave")
	void SetAutosaveBlocked(FName Reason, bool bBlocked);

	/** Also true while all saving is blocked. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Autosave")
	bool IsAutosaveBlocked() const { return AutosaveBlockers.Num() > 0 || SaveBlockers.Num() > 0; }

	// Cloud: Steam with Save to Steam, otherwise whichever store serves the platform layer's cloud storage

	/**
	 * Uploads the slot's newest copy. A cloud save this machine has not seen is only replaced when
	 * CloudConflictPolicy says so; otherwise this fails with CloudConflict. One made by a newer version of
	 * the game is never replaced (NewerVersion).
	 */
	void UploadSlotToCloud(const FString& SlotName, FOnSaved OnDone = nullptr);

	/**
	 * Brings the slot in line with the cloud: takes over a save made elsewhere, uploads one made here,
	 * and lets CloudConflictPolicy decide when both sides changed. bDownloaded says whether the local
	 * slot was replaced; load it afterwards to use it. A slot missing from the cloud succeeds with
	 * bDownloaded false.
	 */
	void SyncSlotFromCloud(const FString& SlotName, FOnCloudSynced OnDone = nullptr);

	/** Slots waiting for Resolve Cloud Conflict (CloudConflictPolicy AskPlayer). */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Cloud")
	TArray<FString> GetCloudConflicts() const;

	/**
	 * Both saves of a slot in Get Cloud Conflicts, to show them side by side. On Cloud Conflict passes the
	 * same, but often comes while the game starts, before there is a menu. False when the slot has no conflict.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Cloud")
	bool GetCloudConflict(const FString& SlotName, FESaveSlotInfo& OutLocalSave, FESaveSlotInfo& OutCloudSave) const;

	/** Answers a conflict: keeps this machine's save or the cloud's and copies it to the other side. */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Cloud")
	void ResolveCloudConflict(const FString& SlotName, bool bKeepLocalSave);

	// Steam: every slot is kept here and on Steam Cloud. Without Steam nothing changes: slots are saved
	// on this machine, and go to Steam the next time it is there.

	/** Whether Steam saves are on: the player's own choice, or else Save to Steam in the project settings. */
	UFUNCTION(BlueprintPure, Category = "Extended Save|Steam")
	bool IsSteamSaveEnabled() const;

	/**
	 * The player's own choice, for an options menu. It is remembered on this machine. Turning Steam
	 * saves off keeps every slot here and leaves the ones on Steam as they are.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Save|Steam")
	void SetSteamSaveEnabled(bool bEnabled);

	UFUNCTION(BlueprintPure, Category = "Extended Save|Steam")
	EESaveSteamState GetSteamState() const;

	/**
	 * Brings every slot here and on Steam in line. It runs by itself when the game starts, before any
	 * load that was requested, and after each save; call it to wait for that, or to try again now.
	 */
	void SyncWithSteam(FOnSteamSynced OnDone = nullptr);

	UPROPERTY(BlueprintAssignable, Category = "Extended Save")
	FESaveSlotEvent OnSlotSaved;

	UPROPERTY(BlueprintAssignable, Category = "Extended Save")
	FESaveSlotEvent OnSlotLoaded;

	/** A slot was saved, deleted or came from the cloud: refresh the load menu. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Save")
	FESaveSlotsChangedEvent OnSlotsChanged;

	/** A slot changed both here and in the cloud. Show both saves and answer with Resolve Cloud Conflict. */
	UPROPERTY(BlueprintAssignable, Category = "Extended Save|Cloud")
	FESaveCloudConflictEvent OnCloudConflict;

	// Called by UESaveableComponent and UESaveWorldSubsystem

	void RegisterComponent(UESaveableComponent* Component);
	void UnregisterComponent(UESaveableComponent* Component);
	/** Restores the component's actor from the active save, unless that was done before; called at BeginPlay. The first one of a level restores the whole level. */
	void ApplyToComponent(UESaveableComponent* Component);
	/** Restores the level that starts, before any of its actors begins play. */
	void HandleWorldBeginPlay(UWorld& World);
	void NotifyComponentDestroyed(UESaveableComponent* Component);
	void NotifyComponentUnloaded(UESaveableComponent* Component);
	/** The game quits, or play-in-editor stops. Called as the actors of the level go; the first call means that all are still there. */
	void HandleGameEnding(UWorld& World);
	/**
	 * Gives the player's saveable actors ids that are the same every run. Does nothing for a null player.
	 * NewPawn: the pawn they are just taking over, which their controller does not name yet.
	 */
	void IdentifyPlayer(APlayerController* Player, const APawn* NewPawn = nullptr);
	/** The player has a pawn, or has logged in: restores what a load left waiting for them. */
	void HandlePlayerReady(APlayerController* Player, const APawn* NewPawn = nullptr);

	/** The key placed actors are saved under: their level's package, or the world's for World Partition. */
	static FString GetLevelKey(const AActor* Actor);
	static FString GetLevelKey(const ULevel* Level, const UWorld* World);

	/** The world's package name without the editor's PIE prefix. */
	static FString GetWorldKey(const UWorld* World);

	/** The file a copy (0 or 1) of a slot is written to. Some have a user in front of it, see GetFileName. */
	static FString GetCopyFileName(const FString& SlotName, int32 Copy);

	/** The same with the current Steam user in front of it, and in play-in-editor with the player it belongs to. */
	FString GetFileName(const FString& SlotName, int32 Copy) const { return UserPrefix + GetCopyFileName(SlotName, Copy); }

private:
	friend class FESaveCapture;
	friend class FESaveRestore;
	friend class FESaveWorldDirectory;

	struct FLiveSaveable
	{
		TWeakObjectPtr<UObject> Object;
		/** Stable for this registration. Asking the game for the id while walking the list may change it. */
		FName Id;
		EESaveTarget Target = EESaveTarget::Slot;
	};

	struct FOperation
	{
		FString Description;
		/** The slot it saves or deletes; empty for anything else. */
		FString ChangedSlot;
		/** A manual save's label, also used if SaveNow supplies its snapshot before it runs. */
		FString DisplayName;
		bool bDeletes = false;
		/** A load, or a new level: a save that stands behind it is about another game than the one that runs now. */
		bool bChangesGame = false;
		TFunction<void()> Run;
		/** For a save or a delete: does it at once, while the game waits, and answers the caller. */
		TFunction<void()> Finish;
		/** Answers the operation's caller when it never got to run. */
		TFunction<void(const FEFResult&)> Cancel;
	};

	/** Requests that wait for others of their kind. */
	struct FRequested
	{
		FTSTicker::FDelegateHandle Ticker;
		double Due = 0.0;
		/** Includes requests coalesced into an existing ticker during a capture. */
		uint64 Serial = 0;
	};

	void RunOrQueue(FOperation&& Operation);
	void FinishOperation();
	/** The last waiting request that saves or deletes the slot, or null. */
	const FOperation* FindWaitingChange(const FString& SlotName) const;
	/** Whether the slot counts as gone already, though its delete still waits. */
	bool IsAboutToBeDeleted(const FString& SlotName) const;

	// Saving (ESaveSubsystemSaving.cpp)

	/** A callback during capture or restoration must not replace the data being traversed. */
	bool IsTransferringState() const;
	/** False when saving is blocked, or the slot holds a save of a newer version. */
	bool CanSaveSlot(const FString& SlotName, FEFResult& OutProblem) const;
	/** False when the slot holds a save of a newer version. */
	bool CanReplaceSlot(const FString& SlotName, FEFResult& OutProblem) const;
	/** Takes the state of the game into the active save, and returns it as it goes into that slot. An empty display name keeps the slot's own. */
	TSharedRef<FESaveSnapshot> CaptureSlot(const FString& SlotName, const FString& DisplayName);
	/** The write failed: the active save is again what it was, with what the game has given it meanwhile. */
	void UndoSlotCapture(FESaveSlotInfo& Before);
	/** Tells everyone but the caller how a save went. */
	void ReportSaved(const FString& SlotName, const FEFResult& Result, bool bSameGame = true);
	void DoSave(const FString& SlotName, const FString& DisplayName, const FESaveWriteRequest& Request);
	/** Takes the state of the game, and has it written as soon as it is known which of the slot's files is the older one. */
	void CaptureAndWrite(const FString& SlotName, const FString& DisplayName, const FESaveWriteRequest& Request);
	/** Writes SavingSnapshot, together with the list of slots. bCurrent: the slot's files were looked at. */
	void WriteSavingSnapshot(const FString& SlotName, const FESaveWriteRequest& Request, bool bCurrent);
	/** bReported: everyone but the caller knows already. */
	void FinishSave(const FString& SlotName, const FEFResult& Result, const FESaveWriteRequest& Request, bool bReported);
	/** The same on the next tick: the caller of Save Slot may still be in that call. */
	void FinishSaveLater(const FString& SlotName, const FEFResult& Result, const FESaveWriteRequest& Request, bool bReported);
	/** Goes on behind a save that FinishSavingSnapshot has written. Returns false when there was none. */
	bool FinishEarlySave(const FString& SlotName, const FESaveWriteRequest& Request);
	/** Saves the slot while the game waits. bAutosave: see SelectSavedSlot. Taken: the state to save, when it was taken before. */
	FEFResult SaveSlotNow(const FString& SlotName, const FString& DisplayName, bool bAnswerWaiting = false, bool bAutosave = false,
		const TSharedPtr<FESaveSnapshot>& Taken = nullptr);
	/**
	 * The slot was saved, and is the one that is being played from now on. An autosave, or the save when the game closes,
	 * only takes that place when the next requested save would go there anyway.
	 */
	void SelectSavedSlot(const FString& SlotName, bool bAutosave);
	/** Does the saves that wait for their turn, as long as they are about the game that runs now. bForClosing: gives up on everything else. */
	void FinishWaitingSaves(bool bForClosing);
	/** Writes the running save now when it is not on its way to the disk yet. Its callback consumes EarlyResult. */
	void FinishSavingSnapshot();
	/** Deletes the slot now if that waits for its turn. */
	void FinishWaitingDeletes(const FString& SlotName);
	/** The slot that is being played, or the autosave slot. */
	FString GetSlotToSave() const;
	void Schedule(FRequested& Requested, float WithinSeconds, bool (UESaveSubsystem::*Tick)(float));
	static void Unschedule(FRequested& Requested);
	bool TickRequestedSave(float DeltaTime);
	bool TickRequestedProfileSave(float DeltaTime);
	static void SetBlocked(TSet<FName>& Blockers, FName Reason, bool bBlocked);
	/** Writes everything that has yet to be written, and the closing save if the project wants one, while the game waits. */
	void SaveForClosing();
	/** bRepaired: the slot was just fetched from Steam because no copy here could be read; that is tried once. */
	void DoLoad(const FString& SlotName, EESaveLoadMode Mode, FOnLoaded OnDone, bool bRepaired = false);
	void FinishLoad(const FString& SlotName, EESaveLoadMode Mode, UESaveGameData* Data, bool bRestoredFromBackup, FOnLoaded OnDone);
	void FailLoad(const FString& SlotName, const FEFResult& Failure, const FOnLoaded& OnDone);
	void OpenLevel(const FString& LevelName);
	bool IsOpeningLevel() const { return !LevelToOpen.IsEmpty(); }
	/** Lets waiting requests run once the level a load opened is there, or could not be opened. */
	void FinishOpeningLevel();
	void DoDelete(const FString& SlotName);
	/** Deletes the slot's files and remembers to delete the cloud's. */
	bool DeleteNow(const FString& SlotName);
	/** Whether SlotName is one that this subsystem writes: a slot, or the profile. */
	static bool IsOwnSlotName(const FString& SlotName);
	static bool IsProfile(const FString& SlotName);
	/** Follows renamed classes and brings the save to the current schema version. */
	bool RunMigrations(UESaveGameData* Data, FEFResult& OutFailure) const;

	// Files

	bool DoFilesExist(const FString& SlotName) const;
	/** A deferred backup check must never be redirected onto the verified source. */
	bool HasRotationSource(const FESaveSlotWrite& Write) const;
	/** Check the actual destination after queueing. Only pending writes need a blocking takeover on shutdown. */
	void CheckWriteDestination(const FString& SlotName, int32 Copy, TFunction<void(bool)> Then,
		const TSharedPtr<FESaveSlotWrite>& Pending = nullptr, bool bFinishOnShutdown = true);
	/** An explicit delete can remove a later version of this slot, but never a different file. */
	bool OwnsLocalFiles(const FString& SlotName) const;
	/** Whether nothing is in the files that the slot has: its first save never got that far. */
	bool AreFilesBlank(const FString& SlotName) const;
	/** Deletes the slot's files, the newer one last: when the game crashes in between, the slot still has its last save. */
	bool DeleteFiles(const FString& SlotName) const;
	/** Deletes the slot's files and takes it off the list. */
	bool RemoveSlot(const FString& SlotName);
	/** The copy the next save writes over: the older one with backups, otherwise always the first. */
	int32 GetCopyToWrite(const FString& SlotName) const;
	/** Reads the slot's files off the game thread. Copies holds the readable ones, newest first; bLostCopy: one could not be read. */
	void ReadCopies(const FString& SlotName, TFunction<void(TArray<FESaveCopy>& Copies, bool bLostCopy)> OnDone, bool bReportDamage = true);
	/** The same, and the game waits for it. */
	TArray<FESaveCopy> ReadCopiesNow(const FString& SlotName) const;
	/** Data as it is now, for a write that may begin later. */
	static TSharedRef<FESaveSnapshot> TakeSnapshot(UESaveGameData& Data);
	/** Gives the snapshot of Data its place among the saves, packs it, and lists it as the slot's newest copy. */
	TSharedRef<FESaveSlotWrite> PrepareWrite(const FString& SlotName, UESaveGameData& Data, FESaveSnapshot& Snapshot, FESavePendingPack& Pack);
	/** Start the list and destination checks only after the sealed buffer has been published. */
	void StartPreparedWrite(const TSharedRef<FESaveSlotWrite>& Write, TFunction<void(const FESaveSlotWrite&)> OnDone);
	/** The write did not happen: the slot still holds what it held before. */
	void TakeBackWrite(const FESaveSlotWrite& Write);
	/** Writes a snapshot of Data off the game thread as the slot's newest copy, together with the list of slots. */
	void WriteSlot(const FString& SlotName, UESaveGameData& Data, const TSharedRef<FESaveSnapshot>& Snapshot, TFunction<void(const FESaveSlotWrite& Write)> OnDone);
	/** The same, and the game waits for it. */
	FESaveSlotWrite WriteSlotNow(const FString& SlotName, UESaveGameData& Data, const TSharedRef<FESaveSnapshot>& Snapshot);
	/** Check the disk before rotating a slot. A prior write can have succeeded without updating the list. */
	void RefreshSlotForWrite(const FString& SlotName, TFunction<void(bool)> Then = nullptr);
	/** Discover the latest valid revision when the slot is missing from the list. */
	void WithKnownSlot(const FString& SlotName, TFunction<void()> Then);
	/** Lists the newest of the copies that were read. Returns false when none can be used. */
	bool LearnSlot(const FString& SlotName, const TArray<FESaveCopy>& Copies);
	/** The image of the save that the slot holds, when that save is the active one. Null when only its file has the image. */
	const TArray<uint8>* FindThumbnail(const FString& SlotName) const;

	// The list of slots

	/** Picks the list to use: the current Steam user's, or the one that belongs to nobody. */
	void SelectUser(const FString& SteamUserId);
	/** Reads the list of UserPrefix into SlotIndex, or puts it together from the slot files. */
	void LoadIndex();
	/** The newer of the list's two files, or null. */
	UESaveIndex* ReadIndex(const FString& Prefix);
	/** Fills an empty list from the slot files, where the platform can name them. */
	void RebuildIndex();
	/** Copies the slots that belong to nobody to the current Steam user, unless they have one of that name. */
	void AdoptSlots(const UESaveIndex& Shared);
	/** Writes the list off the game thread. Writes asked for while one runs become one more write after it. */
	void WriteIndex(TFunction<void(bool bWritten)> OnDone = nullptr);
	void StartIndexWrite();
	void WriteCheckedIndex(int32 First);
	void FinishIndexWrite(bool bWritten);
	/** The same, and the game waits for it. Prefix is the user's whose list it is. */
	bool WriteIndexNow(UESaveIndex* Index, const FString& Prefix);
	/** Starts the writes in SlotWritesDue. A list that names those slots is on its way. */
	void StartSlotWrites();
	/** False if the platform still owns an outstanding write after the timeout. */
	bool FinishWrites();
	/** Changes the list that belongs to nobody and writes it. */
	void UpdateSharedIndex(TFunctionRef<void(UESaveIndex&)> Change);
	/** The list as a sealed file. */
	static bool SealIndex(UESaveIndex* Index, TArray<uint8>& OutBytes);
	void NotifySlotsChanged(const FString& SlotName);

	// Actors and objects (ESaveSubsystemWorld.cpp)

	/** Goes on with another save, or an empty one. Whatever was about the last one is over. */
	void SetActiveData(UESaveGameData* Data);
	/** The record the component's actor still has to be restored from. Marks it as restored either way. */
	bool TakeRecord(UESaveableComponent& Component, FESaveRecord& OutRecord);
	/** Adds every live actor that still has to be restored. */
	void AddLiveComponents(FESaveRestore& Restore);
	/** Restores a level that starts, or with bLoaded one that is running: actors that came after the save go, and missing ones are spawned. */
	void RestoreWorld(UWorld& World, bool bLoaded);
	/** Writes the actor's state into the active save because its level goes. */
	void KeepState(UESaveableComponent& Component, FESaveCapture& Capture);
	void HandlePreLoadMap(const FWorldContext& Context, const FString& MapName);
	TArray<UESaveableComponent*> GetLiveComponents() const;
#if !UE_BUILD_SHIPPING
	/** Tells the developer about actors with marked variables that nothing saves. */
	void ReportUnsavedMarks(const UWorld& World);
#endif
	/** Whether the component is in a level that a load has left: its state is about another game than the active save. */
	bool IsLeftBehind(const UESaveableComponent& Component) const;

	// Objects (ESaveSubsystemObjects.cpp)

	/** The save that objects of that target go into. */
	UESaveGameData* GetData(EESaveTarget Target) const { return Target == EESaveTarget::Profile ? ProfileData : ActiveData; }
	const TMap<TObjectPtr<UClass>, TObjectPtr<USaveGame>>& GetSaveObjects(EESaveTarget Target) const { return Target == EESaveTarget::Profile ? ProfileObjects : SlotObjects; }
	/** Joining: a load that asks for the object. If it is from the same save, it reads and tells a new one with its others. */
	USaveGame* FindOrMakeSaveObject(UClass& Class, EESaveTarget Target, FESaveRestore* Joining);
	/** The same by id; null when that is not one of a save object, or its class is gone. */
	UObject* FindSaveObject(FName Id, FESaveRestore* Joining);
	/** The id of a save object or a registered one, or None. */
	FName GetObjectId(const UObject& Object) const;
	/** What an object says its id is, or None. */
	static FName GetOwnSaveId(const UObject* Object);
	/** Gives To, an object of the same class, the values of From. Neither is told. */
	void CopyState(UObject& From, UObject& To, bool bWhole);
	/** Another object of the same class, with its defaults. */
	static UObject* MakeFresh(const UObject& Object);
	/** Gives the object's saved variables their defaults. */
	void ResetState(UObject& Object, bool bWhole);
	/** Writes the state of the live objects into their save. Returns whether that changed. */
	bool CaptureObjects(EESaveTarget Target, FESaveCapture& Capture);
	bool CaptureObject(UObject& Object, FName Id, bool bWhole, EESaveTarget Target, FESaveCapture& Capture);
	/** Adds the live objects to a load. bResetAll: also registered ones start from their defaults, not only save objects. */
	void AddObjects(EESaveTarget Target, bool bResetAll, FESaveRestore& Restore);
	/** Gives the objects of the slot their state from the active save. RestoreWorld goes on with them when the level is there. */
	void RestoreObjects();
	void ForgetSaveable(const UObject* Object);
	/** The files with these objects were written, or not. */
	void TellSaved(EESaveTarget Target, bool bSuccess);

	// The profile (ESaveSubsystemProfile.cpp)

	/** Reads the current user's profile and gives it to the objects that use it. */
	void LoadProfile();
	/** Replaces the whole profile, including the values of objects that have no record in it. */
	void SetProfileData(UESaveGameData& Data);
	/** Writes the state of the profile's objects into it. Returns whether the profile has something that its file has not. */
	bool CaptureProfile();
	void DoSaveProfile(const FESaveWriteRequest& Request);
	void FinishSaveProfile(const FEFResult& Result, const FESaveWriteRequest& Request);
	void ReportProfileSaved(const FEFResult& Result);
	/** Why CanSaveProfile says no. */
	FEFResult MakeProfileLockedResult() const;
	/** Brings the profile and the cloud's in line; the counterpart of CompareSlot. */
	void CompareProfile(const TSharedRef<FESaveSlotSync>& Sync);
	void ApplyCloudProfile(const TSharedRef<FESaveSlotSync>& Sync, EESaveSyncAction Action);
	/** Puts the cloud's profile and this one together. */
	void MergeProfile(const UESaveGameData& Cloud, bool bCloudIsNewer);
	/** An object as a save has it, for a comparison. Live: the game's own object, if there is one. Null when its class is gone. */
	UObject* MakeTemporary(const UESaveGameData& Data, const FESaveRecord& Record, const UObject* Live);
	/** Writes the profile as it is now and sends it to the cloud. */
	void WriteAndUploadProfile(const TSharedRef<FESaveSlotSync>& Sync, EESaveSyncAction Done);

	// Players

	/** The same for a player in every run: local players by index, others by their online id. Empty when unknown. */
	FString GetPlayerKey(const APlayerController* Player) const;
	/** The player's saveable actors: controller, player state and pawn. */
	TArray<UESaveableComponent*> GetPlayerComponents(const APlayerController* Player, const APawn* NewPawn) const;
	/** The id of a player's controller, state or pawn, saveable or not; None for other actors. */
	FName GetPlayerActorId(const AActor& Actor) const;
	AActor* FindPlayerActor(FName Id) const;
	void HandlePostLogin(AGameModeBase* GameMode, APlayerController* Player);

	void HandlePostLoadMap(UWorld* LoadedWorld);
	void HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString);
	bool TickAutosave(float DeltaTime);
	/** Whether World is part of the game being played, rather than a menu or a loading level. */
	bool IsAutosaveLevel(const UWorld* World) const;
	void Broadcast(const FNativeGameplayTag& Channel, const FString& SlotName, bool bSuccess, bool bRestoredFromBackup);

	// Cloud (ESaveSubsystemCloud.cpp)

	/** Reads the player's choice, finds the Steam user and selects their slots. */
	void InitializeCloud(FSubsystemCollectionBase& Collection);
	void DeinitializeCloud();
	void EnsureCloudTicker();
	/** Steam's provider, whether or not it can be used now. */
	UEFPlatformProviderSubsystem* FindSteamProvider() const;
	/** The provider slots are synced with, or null when it cannot be used now. */
	UEFPlatformProviderSubsystem* GetCloudProvider() const;
	/** The same, or null when the store or its user is not the one slots were last compared with. */
	UEFPlatformProviderSubsystem* GetComparedProvider() const;
	void BindCloudRequest(FESaveCloudRequest& Request) const;
	bool IsCloudRequestCurrent(const FESaveCloudRequest& Request) const;
	bool IsCloudOwnerCurrent(const FESaveCloudRequest& Request) const;
	FString GetCloudFileName(const FString& SlotName) const;
	/** The slot a cloud file belongs to, or empty when it is not one of this plugin's. */
	FString GetSlotOfCloudFile(const FString& FileName) const;
	/** What a Steam user's file names start with; for no user what every file name starts with. */
	FString MakeUserPrefix(const FString& SteamUserId) const;
	/** The store, its user and the cloud file prefix. Without a prefix this remains "Firebase:uid". */
	static FString GetCloudOwner(const UEFPlatformProviderSubsystem& Provider);
	/** Forgets what was in line with another store or user. */
	void CheckSyncedWith(const UEFPlatformProviderSubsystem& Provider);
	void SetCloudComparisonOwner(const FString& Owner);
	/** Keep pending deletes within the current file prefix, including when Steam is offline. */
	void BindDeleteNamespace();
	void DoSteamSync(const TSharedRef<FESaveSteamSync>& Sync);
	void SyncNextSlot(const TSharedRef<FESaveSteamSync>& Sync);
	void FinishSteamSync(const TSharedRef<FESaveSteamSync>& Sync);
	void QueueSlotSync(const FString& SlotName, TOptional<bool> KeepLocal);
	/** The game asks for a sync of a slot, or of the profile. */
	void RequestSlotSync(const FString& SlotName, FOnCloudSynced OnDone);

	void StartSlotSync(const TSharedRef<FESaveSlotSync>& Sync);
	/** What the cloud has of the slot was just read: fills in State.Synced. */
	void FindCommonSave(const FESaveSlotSync& Sync, FESaveSyncState& State);
	/** The cloud has that save, and this machine has it too or one that came after it. The list still has to be written. */
	void NoteCommonSave(const FString& SlotName, const FGuid& Revision);
	void CompareSlot(const TSharedRef<FESaveSlotSync>& Sync);
	EESaveSyncAction ResolveConflict(FESaveSlotSync& Sync, const FESaveSlotInfo& Local, FEFResult& OutProblem);
	void UploadSlot(const TSharedRef<FESaveSlotSync>& Sync);
	void UploadBytes(const TSharedRef<FESaveSlotSync>& Sync, const TArray<uint8>& Bytes, const FESaveSlotInfo& Info);
	/** Writes a revision or a deletion marker for the account that was compared. */
	void WriteCloudRevision(const TSharedRef<FESaveSlotSync>& Sync, const TArray<uint8>& Bytes, FGuid Revision, EESaveSyncAction Action);
	/** The cloud has a save that came from here. The list still has to be written. */
	void NoteUploaded(const FString& SlotName, const FGuid& Revision);
	void DownloadSlot(const TSharedRef<FESaveSlotSync>& Sync);
	void MarkDeletedInCloud(const TSharedRef<FESaveSlotSync>& Sync, const FGuid& Revision);
	/** The cloud knows that the slot was deleted. The list still has to be written. */
	void NoteDeletedInCloud(const FString& SlotName);

	/** Sends a save that was just written to the cloud, then runs Then. Waits for Steam, which is quick; not for other stores. */
	void SyncAfterSave(const FString& SlotName, const TSharedRef<TArray<uint8>>& Bytes, TFunction<void()> Then);
	/** Gives Steam a save and returns when Steam has it. Only when CanSendToSteamNow says yes. */
	void SendToSteamNow(const FString& SlotName, const TArray<uint8>& Bytes, const FESaveSlotInfo* VerifiedInfo = nullptr);
	/** The same for every slot that Steam does not have as it is here, or still has although it was deleted: once the game has ended, nobody hears an answer. */
	void SendRestToSteamNow();
	/** Writes the slot's file on Steam and returns whether it is there. */
	bool WriteToSteamNow(const FString& SlotName, const TArray<uint8>& Bytes);
	/** Whether nothing on Steam can be lost by that: what it has of the slot is known, and came from here or was taken over. */
	bool CanSendToSteamNow(const FString& SlotName) const;
	/** With bUploadToCloud: remembers that the slot has to be uploaded, until it is. */
	void NoteUploadDue(const FString& SlotName);
	/** Uploads what could not be sent before: nobody was signed in, no connection, the store was full. */
	void RetryUploads();
	/** Uploads to a store that may take a while, one save of a slot at a time. Bytes null: reads the slot's newest copy. */
	void UploadInBackground(const FString& SlotName, const TSharedPtr<TArray<uint8>>& Bytes);
	/** Gets the slot from Steam because no copy here can be read. Runs Then with false when that is not possible. */
	void FetchUnreadableSlot(const FString& SlotName, TFunction<void(bool bFetched)> Then);
	/** Which save the slot holds, as far as the list knows. */
	FGuid GetListedRevision(const FString& SlotName) const;
	/** Whether the slot holds the save that the cloud was last known to have. */
	bool IsInLineWithCloud(const FString& SlotName) const;
	bool HasSlotsToSync() const;
	/** Logs the first of a row of problems and puts the next attempt off. */
	void ReportCloudProblem(const FString& Problem);
	bool TickCloud(float DeltaTime);

	UPROPERTY(Transient)
	TObjectPtr<UESaveGameData> ActiveData;

	UPROPERTY(Transient)
	TObjectPtr<UESaveGameData> ProfileData;

	UPROPERTY(Transient)
	TObjectPtr<UESaveIndex> SlotIndex;

	/** Changing the platform user in settings cannot retarget an already loaded list or a pending write. */
	int32 IndexUser = INDEX_NONE;
	bool IsIndexUserCurrent() const;

	/** The save objects that the game has asked for, in the slot that is being played. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UClass>, TObjectPtr<USaveGame>> SlotObjects;

	/** The same in the profile. */
	UPROPERTY(Transient)
	TMap<TObjectPtr<UClass>, TObjectPtr<USaveGame>> ProfileObjects;

	/** In front of every file name, for the players of one play-in-editor session. Empty otherwise. */
	FString InstancePrefix;
	/** That, and the current Steam user, so that accounts sharing a machine never share saves. */
	FString UserPrefix;

	TSet<TWeakObjectPtr<UESaveableComponent>> LiveComponents;
	TArray<FLiveSaveable> LiveSaveables;
	/** Save callbacks can unregister themselves or ask for another capture. */
	TSet<const UObject*> CapturingObjects;
	bool bCapturingWorld = false;
	/** Counts up whenever one of the two above, or an id in them, changes. */
	int32 LiveSerial = 0;
	/** Counts up with every load, so that each actor is restored from it once. */
	int32 NumLoads = 0;
	/** Set while a level is restored. */
	FESaveRestore* WorldRestore = nullptr;
	/** Serves all actors that unload in the same frame. */
	TSharedPtr<FESaveCapture> UnloadCapture;
	uint64 UnloadFrame = 0;
	/** Objects outside of the level that were restored before it was there: what they point to in it is read when it starts. */
	TSharedPtr<FESaveRestore> ObjectRestore;
	/** The level that the game has left. Its actors are still there, but their state has been kept, or is not about the active save. */
	TWeakObjectPtr<UWorld> LeftWorld;
	/** The level that was restored as it started. */
	TWeakObjectPtr<UWorld> StartedWorld;
	TArray<FOperation> PendingOperations;
	/** The slot the running operation saves, or empty. */
	FString SavingSlot;
	FString SavingDisplayName;
	bool bSavingAutosave = false;
	/** What the running save has taken, while its slot's files are looked at. */
	TSharedPtr<FESaveSnapshot> SavingSnapshot;
	/** The result of the running save, when it was finished on the game thread before it came to write. */
	TOptional<FEFResult> EarlyResult;
	FRequested RequestedSave;
	FRequested RequestedProfileSave;
	/** Slots that SaveForClosing has saved. */
	TSet<FString> ClosedSlots;
	/** Finds what an FESaveReference names. */
	TSharedPtr<FESaveWorldDirectory> References;
	/** Save ids of players' actors a load has not restored yet. */
	TSet<FName> PlayersToRestore;
	/** Save ids and actors a problem was logged about, so each is logged once. */
	TSet<FName> ReportedIds;
#if !UE_BUILD_SHIPPING
	/** Classes of actors that ReportUnsavedMarks is done with. Only compared, never used. */
	TSet<const UClass*> ClassesLookedAt;
#endif
	TSet<FName> AutosaveBlockers;
	TSet<FName> SaveBlockers;
	TArray<uint8> NextThumbnail;
	FString ActiveSlotName;
	/** Set from a load that opens a level until that level has loaded; other requests wait meanwhile. */
	FString LevelToOpen;
	double PlayTimeBaseSeconds = 0.0;
	double PlayTimeStartSeconds = 0.0;
	FTSTicker::FDelegateHandle AutosaveTickerHandle;
	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle PostLoginHandle;
	FDelegateHandle TravelFailureHandle;
	FDelegateHandle TerminateHandle;
	FDelegateHandle ExitCommandHandle;
	/** Keeps the configured migration classes loaded, so migrating an old save does not hitch. */
	TSharedPtr<FStreamableHandle> MigrationPreloadHandle;
	int32 StatusHandle = 0;
	bool bOperationRunning = false;
	/** Incremented when a new game supersedes an outstanding load, including its cloud retry. */
	uint64 GameGeneration = 0;
	/** A synchronous save can select a different slot while a previous write is waiting for the platform. */
	uint64 SlotSelection = 0;
	uint64 SavingGame = 0;
	bool bStartingNewGame = false;
	bool bRestoringSlot = false;
	bool bCapturingSlot = false;
	bool bReportingSlot = false;
	/** The running operation loads a save or opens a level. */
	bool bGameChanges = false;
	/** The running save has taken the state of the game. */
	bool bStateTaken = false;
	/** SaveForClosing runs. */
	bool bClosing = false;
	/** Actual result to deliver to operations still waiting on the slot list during shutdown. */
	bool bClosingIndexWritten = false;
	/** The game ends, and its level is taken apart. */
	bool bEnding = false;
	/** Set while a load restores the world, so destroying actors it does not need is not recorded. */
	bool bApplying = false;
	/** A game was started, loaded or saved, so there is something for the autosave timer to save. */
	bool bGameInProgress = false;
	/** ProfileData has something that its file has not. */
	bool bProfileChanged = false;
	/** A game callback must not start another profile capture inside the current one. */
	bool bInsideProfileSave = false;
	/** Restore notifications must not trigger a recursive ResetProfile. */
	bool bRestoringProfile = false;
	/** The profile's file must stay as it is; see CanSaveProfile. */
	bool bProfileLocked = false;
	bool bAutosaveQueued = false;

	/** Per user, keep the last good copy of the list intact until the other write succeeds. */
	TMap<FString, int32> NewestIndexCopies;
	/** Callbacks of the index write that runs, and of the one that has to follow it. */
	TArray<TFunction<void(bool)>> IndexWriteCallbacks;
	TArray<TFunction<void(bool)>> NextIndexWriteCallbacks;
	/** Ignore completions already drained by Deinitialize. Later shutdown saves can still write. */
	bool bDeinitialized = false;
	bool bIndexWriteRunning = false;
	bool bIndexWriteNeeded = false;
	/** Game thread only. A blocking save can claim a pending pack before its ticker runs. */
	TMap<FGuid, TSharedPtr<FESavePendingPack>> PendingPacks;
	/**
	 * Writes of slot files that start behind the next write of the list. Whether a save that the list names was written
	 * can be looked up at the next start, while nobody would know of one that it does not name.
	 */
	TArray<TFunction<void()>> SlotWritesDue;
	/** Existing destinations are checked off-thread. FinishWrites can take over a pending check once. */
	TMap<FGuid, TFunction<void()>> PendingFileChecks;

	// Cloud

	/** The exact pair offered to the player, including the local revision at that time. */
	struct FCloudConflict
	{
		FESaveSlotInfo Local;
		FESaveSlotInfo Cloud;
	};
	TMap<FString, FCloudConflict> CloudConflicts;
	/** Slots UploadInBackground is sending -> whether they were saved again meanwhile. */
	struct FBackgroundUpload
	{
		bool bAgain = false;
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::FContinuation NextTrace;
#endif
	};
	TMap<FString, FBackgroundUpload> BackgroundUploads;
	FTSTicker::FDelegateHandle CloudTickerHandle;
	double NextCloudAttemptSeconds = 0.0;
	/** The player's own choice; unset follows the project settings. */
	TOptional<bool> SteamChoice;
	/** Every slot was compared with Steam since the game started or Steam became available. */
	bool bSteamSynced = false;
	/** The slots that Steam had a file of then, whatever is in it. */
	TSet<FString> SteamSlots;
	/** The save that the cloud has of a slot, as it was last seen since then; an invalid id for none. */
	TMap<FString, FGuid> CloudSaves;
	/** Counts the saves given to the cloud, in their order. */
	int64 LastUpload = 0;
	/** Slot name -> the number of the latest successful write. Older reads and callbacks are stale. */
	TMap<FString, int64> CompletedUploads;
	/** Invalidate outstanding requests even if the player immediately switches back. */
	uint64 CloudRequestGeneration = 1;
	bool bSteamSyncing = false;
	bool bCloudProblemReported = false;
};
