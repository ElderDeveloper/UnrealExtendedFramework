// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "Assets/EFAssetLoading.h"
#include "Components/ActorComponent.h"
#include "ESaveableComponent.h"
#include "ESaveableInterface.h"
#include "ESaveInternal.h"
#include "ESaveMigration.h"
#include "ESaveSerialization.h"
#include "ESaveSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "ExtendedSaveModule.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Platform/EFPlatformSubsystem.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"
#include "Status/EFServiceStatus.h"
#include "Subsystems/EFSubsystems.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace ESaveMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Saving, "Extended.Save.Saving", "A save is about to capture the world.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Saved, "Extended.Save.Saved", "A save slot was written (payload FESaveMessage).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Loaded, "Extended.Save.Loaded", "A save slot was loaded (payload FESaveMessage).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SlotsChanged, "Extended.Save.SlotsChanged", "The list of save slots changed (payload FESaveMessage).");
}

namespace ESavePrivate
{
	const TCHAR* const BackupSuffix = TEXT("__backup");

	void NextTick(TFunction<void()> Work)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Work = MoveTemp(Work)](float)
		{
			Work();
			return false;
		}));
	}

	FEFResult MakeNewerVersionResult(const FString& Save, const FESaveSlotInfo& Info)
	{
		return FEFResult::Failure(Source, ESaveResultCodes::NewerVersion, Info.FileFormat > ESaveFormat::Slot
			? FString::Printf(TEXT("%s has file format %d; this build reads up to %d"), *Save, Info.FileFormat, ESaveFormat::Slot)
			: FString::Printf(TEXT("%s has schema version %d; this build reads up to %d"), *Save, Info.SchemaVersion, UESaveSettings::Get()->CurrentSchemaVersion));
	}

	void NotifyBeforeSave(UObject* Object)
	{
		if (Object && Object->GetClass()->ImplementsInterface(UESaveable::StaticClass()))
		{
			IESaveable::Execute_OnBeforeSave(Object);
		}
	}

	void NotifyAfterLoad(UObject* Object)
	{
		if (Object && Object->GetClass()->ImplementsInterface(UESaveable::StaticClass()))
		{
			IESaveable::Execute_OnAfterLoad(Object);
		}
	}

	bool ShouldSaveComponent(const UActorComponent* Component)
	{
		return Component && !Component->IsA<UESaveableComponent>()
			&& (ESaveSerialization::HasSaveGameProperties(Component->GetClass()) || Component->GetClass()->ImplementsInterface(UESaveable::StaticClass()));
	}

	FName GetObjectSaveId(UObject* Object)
	{
		return (Object && Object->GetClass()->ImplementsInterface(UESaveable::StaticClass())) ? IESaveable::Execute_GetSaveId(Object) : NAME_None;
	}
}

// Index

FESaveSlotInfo* UESaveIndex::FindSlot(const FString& SlotName)
{
	return Slots.FindByPredicate([&SlotName](const FESaveSlotInfo& Info) { return Info.SlotName == SlotName; });
}

const FESaveSlotInfo* UESaveIndex::FindSlot(const FString& SlotName) const
{
	return Slots.FindByPredicate([&SlotName](const FESaveSlotInfo& Info) { return Info.SlotName == SlotName; });
}

void UESaveIndex::RecordSlot(const FESaveSlotInfo& Info, int32 Copy)
{
	NewestCopy.Add(Info.SlotName, Copy);
	LastSaveSequence = FMath::Max(LastSaveSequence, Info.SaveSequence);
	if (FESaveSlotInfo* Existing = FindSlot(Info.SlotName))
	{
		*Existing = Info;
	}
	else
	{
		Slots.Add(Info);
	}
}

void UESaveIndex::RemoveSlot(const FString& SlotName)
{
	Slots.RemoveAll([&SlotName](const FESaveSlotInfo& Info) { return Info.SlotName == SlotName; });
	NewestCopy.Remove(SlotName);
}

int32 UESaveGameData::RenameSavedProperty(FName OldName, FName NewName)
{
	int32 Renamed = 0;
	auto RenameIn = [OldName, NewName, &Renamed](TMap<FName, FString>& Properties)
	{
		FString Value;
		if (Properties.RemoveAndCopyValue(OldName, Value))
		{
			Properties.Add(NewName, MoveTemp(Value));
			++Renamed;
		}
	};
	for (TPair<FName, FESaveRecord>& Pair : Records)
	{
		RenameIn(Pair.Value.Properties);
		for (FESaveComponentRecord& Component : Pair.Value.Components)
		{
			RenameIn(Component.Properties);
		}
	}
	return Renamed;
}

TArray<FName> UESaveGameData::GetRecordIds() const
{
	TArray<FName> Ids;
	Records.GetKeys(Ids);
	return Ids;
}

// Subsystem

UESaveSubsystem* UESaveSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UESaveSubsystem>(WorldContextObject);
}

void UESaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();
	Collection.InitializeDependency<UEFPlatformSubsystem>();

	ActiveData = NewObject<UESaveGameData>(this);
	PlayTimeStartSeconds = FPlatformTime::Seconds();

	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UESaveSubsystem::HandlePostLoadMap);
	PostLoginHandle = FGameModeEvents::OnGameModePostLoginEvent().AddUObject(this, &UESaveSubsystem::HandlePostLogin);
	if (GEngine)
	{
		TravelFailureHandle = GEngine->OnTravelFailure().AddUObject(this, &UESaveSubsystem::HandleTravelFailure);
	}

	const UESaveSettings* Settings = UESaveSettings::Get();
	TArray<FSoftObjectPath> MigrationPaths;
	for (const TSoftClassPtr<UESaveMigration>& MigrationClass : Settings->Migrations)
	{
		if (!MigrationClass.IsNull() && !MigrationClass.Get())
		{
			MigrationPaths.Add(MigrationClass.ToSoftObjectPath());
		}
	}
	MigrationPreloadHandle = EFAssets::Preload(MoveTemp(MigrationPaths));

	if (Settings->AutosaveIntervalSeconds > 0.f)
	{
		AutosaveTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UESaveSubsystem::TickAutosave),
			FMath::Max(Settings->AutosaveIntervalSeconds, 1.f));
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Save"), [WeakThis]
	{
		FEFServiceStatus Status;
		const UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			Status.State = EEFServiceState::Unavailable;
			return Status;
		}
		Status.State = EEFServiceState::Ready;
		Status.Summary = FString::Printf(TEXT("active slot %s, %d slot(s), %d saveable actor(s), %d object(s)%s"),
			This->ActiveSlotName.IsEmpty() ? TEXT("(none)") : *This->ActiveSlotName,
			This->SlotIndex ? This->SlotIndex->Slots.Num() : 0, This->LiveComponents.Num(), This->LiveSaveables.Num(),
			This->bOperationRunning ? TEXT(", busy") : TEXT(""));
		if (This->PendingOperations.Num() > 0)
		{
			Status.Details.Add(TEXT("Waiting"), FString::Printf(TEXT("%d save/load request(s)"), This->PendingOperations.Num()));
		}
		if (This->AutosaveBlockers.Num() > 0)
		{
			TArray<FString> Reasons;
			for (const FName& Reason : This->AutosaveBlockers)
			{
				Reasons.Add(Reason.ToString());
			}
			Status.Details.Add(TEXT("Autosave blocked"), FString::Join(Reasons, TEXT(", ")));
		}
		Status.Details.Add(TEXT("Play time"), FString::Printf(TEXT("%.0f s"), This->GetPlayTimeSeconds()));
		Status.Details.Add(TEXT("Steam"), StaticEnum<EESaveSteamState>()->GetNameStringByValue(static_cast<int64>(This->GetSteamState())));
		return Status;
	});

	// Last: this picks the list of slots and may start the first sync.
	InitializeCloud(Collection);
}

void UESaveSubsystem::Deinitialize()
{
	FEFServiceStatusRegistry::Unregister(StatusHandle);
	StatusHandle = 0;
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	PostLoadMapHandle.Reset();
	FGameModeEvents::OnGameModePostLoginEvent().Remove(PostLoginHandle);
	PostLoginHandle.Reset();
	if (GEngine)
	{
		GEngine->OnTravelFailure().Remove(TravelFailureHandle);
	}
	TravelFailureHandle.Reset();
	if (AutosaveTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AutosaveTickerHandle);
		AutosaveTickerHandle.Reset();
	}
	DeinitializeCloud();

	TArray<FOperation> Waiting = MoveTemp(PendingOperations);
	PendingOperations.Reset();
	for (FOperation& Operation : Waiting)
	{
		if (Operation.Cancel)
		{
			Operation.Cancel(FEFResult::Cancelled(ESavePrivate::Source));
		}
	}

	// Writes the platform already has go on without this object; whoever waits for the list is answered now.
	if (bIndexWriteNeeded)
	{
		StartIndexWrite();
	}
	const TArray<TFunction<void(bool)>> Callbacks = MoveTemp(IndexWriteCallbacks);
	IndexWriteCallbacks.Reset();
	for (const TFunction<void(bool)>& Callback : Callbacks)
	{
		Callback(true);
	}

	// Other subsystems may save once more as they shut down after this one. Nothing that is still under way
	// will report back, so such a save must not wait for it.
	bOperationRunning = false;
	bIndexWriteRunning = false;
	SavingSlot.Reset();
	LevelToOpen.Reset();

	MigrationPreloadHandle.Reset();
	Super::Deinitialize();
}

// Names and keys

bool UESaveSubsystem::IsValidSlotName(const FString& SlotName)
{
	if (SlotName.IsEmpty() || SlotName.Len() > 64 || SlotName.Contains(TEXT("__")) || SlotName.TrimStartAndEnd() != SlotName
		|| SlotName == UESaveSettings::Get()->IndexSlotName)
	{
		return false;
	}
	for (const TCHAR Character : SlotName)
	{
		if (!FChar::IsAlnum(Character) && Character != TEXT(' ') && Character != TEXT('-') && Character != TEXT('_'))
		{
			return false;
		}
	}
	return true;
}

FString UESaveSubsystem::GetCopyFileName(const FString& SlotName, int32 Copy)
{
	return Copy == 0 ? SlotName : SlotName + ESavePrivate::BackupSuffix;
}

FString UESaveSubsystem::GetWorldKey(const UWorld* World)
{
	return World ? UWorld::RemovePIEPrefix(World->GetPackage()->GetName()) : FString();
}

FString UESaveSubsystem::GetLevelKey(const AActor* Actor)
{
	if (!Actor)
	{
		return FString();
	}
	const UWorld* World = Actor->GetWorld();
	const ULevel* Level = Actor->GetLevel();
	// World Partition streams actors through generated cell levels whose names are not stable;
	// actor names are unique across the whole partitioned world, so the world is the key there.
	if (!Level || (World && World->GetWorldPartition() != nullptr))
	{
		return GetWorldKey(World);
	}
	return UWorld::RemovePIEPrefix(Level->GetPackage()->GetName());
}

// Operation queue

void UESaveSubsystem::RunOrQueue(FOperation&& Operation)
{
	if (bOperationRunning)
	{
		UE_LOG(LogExtendedSave, Verbose, TEXT("%s waits for the running save/load."), *Operation.Description);
		PendingOperations.Add(MoveTemp(Operation));
		return;
	}
	bOperationRunning = true;
	Operation.Run();
}

void UESaveSubsystem::FinishOperation()
{
	bOperationRunning = false;
	if (PendingOperations.Num() > 0)
	{
		FOperation Next = MoveTemp(PendingOperations[0]);
		PendingOperations.RemoveAt(0);
		bOperationRunning = true;
#if !UE_BUILD_SHIPPING
		// The next operation belongs to its own caller, even when launched inline.
		EFGameplayTrace::FScope ClearCompletedTrace(EFGameplayTrace::FContinuation{});
#endif
		Next.Run();
	}
}

const UESaveSubsystem::FOperation* UESaveSubsystem::FindWaitingChange(const FString& SlotName) const
{
	const FOperation* Last = nullptr;
	for (const FOperation& Operation : PendingOperations)
	{
		if (Operation.ChangedSlot == SlotName)
		{
			Last = &Operation;
		}
	}
	return Last;
}

bool UESaveSubsystem::IsAboutToBeDeleted(const FString& SlotName) const
{
	const FOperation* Change = FindWaitingChange(SlotName);
	return Change && Change->bDeletes;
}

// Files

bool UESaveSubsystem::DoFilesExist(const FString& SlotName) const
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	return UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, 0), UserIndex)
		|| UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, 1), UserIndex);
}

int32 UESaveSubsystem::GetCopyToWrite(const FString& SlotName) const
{
	// Over the older copy; the newer one stays intact until the write has succeeded.
	const int32* Newest = SlotIndex->NewestCopy.Find(SlotName);
	return UESaveSettings::Get()->bKeepBackup && Newest ? 1 - *Newest : 0;
}

UESaveGameData* UESaveSubsystem::ReadSave(const TArray<uint8>& Bytes, FESaveSeal& OutSeal) const
{
	const ESaveFile::EState State = ESaveFile::Check(Bytes, OutSeal);
	if (State == ESaveFile::EState::Damaged || OutSeal.bDeleted || OutSeal.Format > ESaveFormat::Slot)
	{
		return nullptr;
	}
	UESaveGameData* Data = ESaveFile::Holds(Bytes, UESaveGameData::StaticClass()) ? Cast<UESaveGameData>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
	if (!Data)
	{
		return nullptr;
	}

	if (State == ESaveFile::EState::Unsealed)
	{
		// From a build without seals, unless the save says it had one: then its end is missing. Every
		// build writes the save time near the start, so a save without one is not whole either.
		if (Data->Info.bSealed || Data->Info.SaveTimeUtc.GetTicks() == 0)
		{
			return nullptr;
		}
		OutSeal.Sequence = Data->Info.SaveSequence;
		OutSeal.Revision = ESaveFile::MakeRevision(Bytes);
		OutSeal.TimeUtc = Data->Info.SaveTimeUtc;
	}
	// A save from another machine gets its place in this machine's order through its seal.
	Data->Info.SaveSequence = OutSeal.Sequence;
	Data->Info.Revision = OutSeal.Revision;
	Data->Info.FileFormat = OutSeal.Format;
	return Data;
}

bool UESaveSubsystem::ReadInfo(const TArray<uint8>& Bytes, FESaveSlotInfo& OutInfo) const
{
	FESaveSeal Seal;
	if (const UESaveGameData* Data = ReadSave(Bytes, Seal))
	{
		OutInfo = Data->Info;
		return true;
	}
	if (Seal.Format <= ESaveFormat::Slot)
	{
		return false;
	}
	OutInfo = FESaveSlotInfo();
	OutInfo.bSealed = true;
	OutInfo.FileFormat = Seal.Format;
	OutInfo.SaveTimeUtc = Seal.TimeUtc;
	OutInfo.SaveSequence = Seal.Sequence;
	OutInfo.Revision = Seal.Revision;
	return true;
}

bool UESaveSubsystem::IsFromNewerVersion(const FESaveSlotInfo& Info)
{
	return Info.FileFormat > ESaveFormat::Slot || Info.SchemaVersion > UESaveSettings::Get()->CurrentSchemaVersion;
}

bool UESaveSubsystem::AddCopy(int32 Copy, const TArray<uint8>& Bytes, TArray<FESaveCopy>& InOutCopies) const
{
	FESaveSeal Seal;
	const ESaveFile::EState State = ESaveFile::Check(Bytes, Seal);
	if (State == ESaveFile::EState::Damaged || (State == ESaveFile::EState::Unsealed && !ReadSave(Bytes, Seal)))
	{
		return false;
	}

	FESaveCopy Read;
	Read.Copy = Copy;
	Read.Seal = Seal;
	Read.Bytes = Bytes;
	const bool bNewer = InOutCopies.Num() > 0 && Seal.Sequence > InOutCopies[0].Seal.Sequence;
	InOutCopies.Insert(MoveTemp(Read), bNewer ? 0 : InOutCopies.Num());
	return true;
}

void UESaveSubsystem::ReadCopies(const FString& SlotName, TFunction<void(TArray<FESaveCopy>& Copies, bool bLostCopy)> OnDone)
{
	struct FReads
	{
		TArray<FESaveCopy> Copies;
		int32 Remaining = 0;
		bool bLostCopy = false;
	};
	const TSharedRef<FReads> Reads = MakeShared<FReads>();

	TArray<int32> Existing;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		if (UGameplayStatics::DoesSaveGameExist(GetFileName(SlotName, Copy), UESaveSettings::Get()->UserIndex))
		{
			Existing.Add(Copy);
		}
	}
	if (Existing.Num() == 0)
	{
		OnDone(Reads->Copies, false);
		return;
	}

	Reads->Remaining = Existing.Num();
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	for (const int32 Copy : Existing)
	{
		ESaveFile::Read(GetFileName(SlotName, Copy), [WeakThis, Reads, SlotName, Copy, OnDone](const TArray<uint8>& Bytes)
		{
			const UESaveSubsystem* This = WeakThis.Get();
			if (This && !This->AddCopy(Copy, Bytes, Reads->Copies))
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("Copy %d of %s could not be read: it is damaged, cut short or not a save."), Copy, *SlotName);
				Reads->bLostCopy = true;
			}
			if (--Reads->Remaining == 0)
			{
				OnDone(Reads->Copies, Reads->bLostCopy);
			}
		});
	}
}

bool UESaveSubsystem::LearnSlot(const FString& SlotName, const TArray<FESaveCopy>& Copies)
{
	for (const FESaveCopy& Copy : Copies)
	{
		FESaveSlotInfo Info;
		if (ReadInfo(Copy.Bytes, Info))
		{
			Info.SlotName = SlotName;
			SlotIndex->RecordSlot(Info, Copy.Copy);
			return true;
		}
	}
	return false;
}

void UESaveSubsystem::WithKnownSlot(const FString& SlotName, bool bNeedsRevision, TFunction<void()> Then)
{
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	const bool bKnown = Listed && SlotIndex->NewestCopy.Contains(SlotName) && (Listed->Revision.IsValid() || !bNeedsRevision);
	if (bKnown || !DoFilesExist(SlotName))
	{
		Then();
		return;
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	ReadCopies(SlotName, [WeakThis, SlotName, Then = MoveTemp(Then)](TArray<FESaveCopy>& Copies, bool)
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->LearnSlot(SlotName, Copies);
		}
		Then();
	});
}

bool UESaveSubsystem::RemoveSlot(const FString& SlotName)
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	bool bDeleted = false;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = GetFileName(SlotName, Copy);
		if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex))
		{
			bDeleted |= UGameplayStatics::DeleteGameInSlot(FileName, UserIndex);
		}
	}

	SlotIndex->RemoveSlot(SlotName);
	if (ActiveSlotName == SlotName)
	{
		ActiveSlotName.Reset();
	}
	return bDeleted;
}

// The list of slots

void UESaveSubsystem::SelectUser(const FString& SteamUserId)
{
	if (SlotIndex && bIndexWriteNeeded)
	{
		WriteIndexNow(SlotIndex, UserPrefix);  // the next write is about another list
	}

	UserPrefix.Reset();
	LoadIndex();
	UESaveIndex* Shared = SlotIndex;

	// Without Steam, go on with the saves of whoever played last.
	const FString User = SteamUserId.IsEmpty() ? Shared->LastSteamUser : SteamUserId;
	UserPrefix = MakeUserPrefix(User);
	if (UserPrefix.IsEmpty())
	{
		return;
	}

	LoadIndex();
	bool bUpdateShared = Shared->LastSteamUser != User;
	Shared->LastSteamUser = User;
	const bool bNewUser = SlotIndex->WriteCount == 0 && SlotIndex->Slots.Num() == 0;
	if (bNewUser && Shared->AdoptedBy.IsEmpty() && Shared->Slots.Num() > 0)
	{
		// Saves from before Steam saves were turned on go to the first user who plays.
		AdoptSlots(*Shared);
		Shared->AdoptedBy = User;
		bUpdateShared = true;
	}
	if (bUpdateShared)
	{
		WriteIndexNow(Shared, FString());
	}
}

void UESaveSubsystem::LoadIndex()
{
	bool bLost = false;
	SlotIndex = ReadIndex(UserPrefix, bLost);
	if (!SlotIndex)
	{
		SlotIndex = NewObject<UESaveIndex>(this);
		RebuildIndex(bLost);
	}

	// Slots deleted outside the game (or never finished) leave the list.
	SlotIndex->Slots.RemoveAll([this](const FESaveSlotInfo& Info) { return !DoFilesExist(Info.SlotName); });
}

void UESaveSubsystem::AdoptSlots(const UESaveIndex& Shared)
{
	const int32 UserIndex = UESaveSettings::Get()->UserIndex;
	for (const FESaveSlotInfo& Info : Shared.Slots)
	{
		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
			const FString FileName = GetCopyFileName(Info.SlotName, Copy);
			TArray<uint8> Bytes;
			if (UGameplayStatics::DoesSaveGameExist(FileName, UserIndex) && UGameplayStatics::LoadDataFromSlot(Bytes, FileName, UserIndex))
			{
				UGameplayStatics::SaveDataToSlot(Bytes, UserPrefix + FileName, UserIndex);
			}
		}
	}
	SlotIndex->Slots = Shared.Slots;
	SlotIndex->NewestCopy = Shared.NewestCopy;
	SlotIndex->LastSaveSequence = Shared.LastSaveSequence;
	WriteIndexNow(SlotIndex, UserPrefix);
	UE_LOG(LogExtendedSave, Log, TEXT("%d slot(s) saved before Steam saves were on now belong to this Steam user."), Shared.Slots.Num());
}

UESaveIndex* UESaveSubsystem::ReadIndex(const FString& Prefix, bool& bOutLost)
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	UESaveIndex* Newest = nullptr;
	UESaveIndex* Other = nullptr;
	bool bFound = false;
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		const FString FileName = Prefix + GetCopyFileName(Settings->IndexSlotName, Copy);
		if (!UGameplayStatics::DoesSaveGameExist(FileName, Settings->UserIndex))
		{
			continue;
		}

		bFound = true;
		TArray<uint8> Bytes;
		FESaveSeal Seal;
		UESaveIndex* Index = nullptr;
		if (UGameplayStatics::LoadDataFromSlot(Bytes, FileName, Settings->UserIndex))
		{
			const ESaveFile::EState State = ESaveFile::Check(Bytes, Seal);
			const bool bReadable = State != ESaveFile::EState::Damaged && Seal.Format <= ESaveFormat::List && ESaveFile::Holds(Bytes, UESaveIndex::StaticClass());
			Index = bReadable ? Cast<UESaveIndex>(UGameplayStatics::LoadGameFromMemory(Bytes)) : nullptr;
			if (Index && Index->bSealed && State == ESaveFile::EState::Unsealed)
			{
				Index = nullptr;  // cut short
			}
		}
		if (!Index)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The slot list %s could not be read; its other copy or the slots themselves are used."), *FileName);
		}
		else if (!Newest || Index->WriteCount > Newest->WriteCount)
		{
			Other = Newest;
			Newest = Index;
		}
		else
		{
			Other = Index;
		}
	}

	if (Other)
	{
		// A build of the game from before the list had two files writes only the first, so either can know
		// a save that the other does not.
		for (const FESaveSlotInfo& Info : Other->Slots)
		{
			const FESaveSlotInfo* Known = Newest->FindSlot(Info.SlotName);
			const int32* Copy = Other->NewestCopy.Find(Info.SlotName);
			if (Copy && (!Known || Known->SaveSequence < Info.SaveSequence))
			{
				Newest->RecordSlot(Info, *Copy);
			}
		}
		Newest->LastSaveSequence = FMath::Max(Newest->LastSaveSequence, Other->LastSaveSequence);
	}
	bOutLost = bFound && !Newest;
	return Newest;
}

void UESaveSubsystem::RebuildIndex(bool bLost)
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	ISaveGameSystem* SaveSystem = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	TArray<FString> FileNames;
	if (!SaveSystem || !SaveSystem->GetSaveGameNames(FileNames, Settings->UserIndex))
	{
		return;  // the platform cannot name its files: slots are listed again as they are saved
	}

	TSet<FString> SlotNames;
	bool bOurs = bLost;
	for (const FString& FileName : FileNames)
	{
		if (!UserPrefix.IsEmpty() && !FileName.StartsWith(UserPrefix))
		{
			continue;
		}
		FString SlotName = FileName.RightChop(UserPrefix.Len());
		const bool bBackup = SlotName.RemoveFromEnd(ESavePrivate::BackupSuffix);
		if (IsValidSlotName(SlotName))
		{
			SlotNames.Add(SlotName);
			bOurs |= bBackup || !UserPrefix.IsEmpty();
		}
	}
	// A game that saves in its own way has files here too, maybe many and large. Without a sign that
	// this plugin wrote any of them, none is read.
	if (!bOurs)
	{
		return;
	}

	for (const FString& SlotName : SlotNames)
	{
		TArray<FESaveCopy> Copies;
		for (int32 Copy = 0; Copy < 2; ++Copy)
		{
			const FString FileName = GetFileName(SlotName, Copy);
			TArray<uint8> Bytes;
			if (UGameplayStatics::DoesSaveGameExist(FileName, Settings->UserIndex)
				&& UGameplayStatics::LoadDataFromSlot(Bytes, FileName, Settings->UserIndex))
			{
				AddCopy(Copy, Bytes, Copies);
			}
		}
		LearnSlot(SlotName, Copies);
	}
	if (SlotIndex->Slots.Num() > 0)
	{
		UE_LOG(LogExtendedSave, Log, TEXT("The slot list was put together again from the files of %d slot(s)."), SlotIndex->Slots.Num());
		WriteIndexNow(SlotIndex, UserPrefix);
	}
}

bool UESaveSubsystem::SealIndex(UESaveIndex* Index, TArray<uint8>& OutBytes)
{
	Index->bSealed = true;
	++Index->WriteCount;
	if (!UGameplayStatics::SaveGameToMemory(Index, OutBytes))
	{
		return false;
	}
	FESaveSeal Seal;
	Seal.Format = ESaveFormat::List;
	Seal.Sequence = Index->WriteCount;
	Seal.TimeUtc = FDateTime::UtcNow();
	ESaveFile::Seal(OutBytes, Seal);
	return true;
}

void UESaveSubsystem::WriteIndex(TFunction<void(bool bWritten)> OnDone)
{
	if (OnDone)
	{
		NextIndexWriteCallbacks.Add(MoveTemp(OnDone));
	}
	bIndexWriteNeeded = true;
	if (!bIndexWriteRunning)
	{
		StartIndexWrite();
	}
}

void UESaveSubsystem::StartIndexWrite()
{
	bIndexWriteNeeded = false;
	bIndexWriteRunning = true;
	IndexWriteCallbacks.Append(MoveTemp(NextIndexWriteCallbacks));
	NextIndexWriteCallbacks.Reset();

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
	if (!SealIndex(SlotIndex, *Bytes))
	{
		ESavePrivate::NextTick([WeakThis]()
		{
			if (UESaveSubsystem* This = WeakThis.Get())
			{
				This->FinishIndexWrite(false);
			}
		});
		return;
	}

	// Both files get the same list, one after the other: whenever the game is cut off, one is whole.
	struct FWrites
	{
		int32 Remaining = 2;
		bool bWritten = false;
	};
	const TSharedRef<FWrites> Writes = MakeShared<FWrites>();
	for (int32 Copy = 0; Copy < 2; ++Copy)
	{
		ESaveFile::Write(UserPrefix + GetCopyFileName(UESaveSettings::Get()->IndexSlotName, Copy), Bytes, [WeakThis, Writes](bool bWritten)
		{
			Writes->bWritten |= bWritten;
			UESaveSubsystem* This = WeakThis.Get();
			if (--Writes->Remaining == 0 && This)
			{
				This->FinishIndexWrite(Writes->bWritten);
			}
		});
	}
}

void UESaveSubsystem::FinishIndexWrite(bool bWritten)
{
	bIndexWriteRunning = false;
	const TArray<TFunction<void(bool)>> Callbacks = MoveTemp(IndexWriteCallbacks);
	IndexWriteCallbacks.Reset();
	if (bIndexWriteNeeded)
	{
		StartIndexWrite();
	}
	for (const TFunction<void(bool)>& Callback : Callbacks)
	{
		Callback(bWritten);
	}
}

void UESaveSubsystem::WriteIndexNow(UESaveIndex* Index, const FString& Prefix)
{
	TArray<uint8> Bytes;
	if (SealIndex(Index, Bytes))
	{
		const UESaveSettings* Settings = UESaveSettings::Get();
		UGameplayStatics::SaveDataToSlot(Bytes, Prefix + GetCopyFileName(Settings->IndexSlotName, 1), Settings->UserIndex);
		UGameplayStatics::SaveDataToSlot(Bytes, Prefix + GetCopyFileName(Settings->IndexSlotName, 0), Settings->UserIndex);
	}
}

void UESaveSubsystem::UpdateSharedIndex(TFunctionRef<void(UESaveIndex&)> Change)
{
	if (UserPrefix.IsEmpty())
	{
		Change(*SlotIndex);
		WriteIndex();
		return;
	}
	bool bLost = false;
	UESaveIndex* Shared = ReadIndex(FString(), bLost);
	if (!Shared)
	{
		Shared = NewObject<UESaveIndex>(this);
	}
	Change(*Shared);
	WriteIndexNow(Shared, FString());
}

void UESaveSubsystem::NotifySlotsChanged(const FString& SlotName)
{
	OnSlotsChanged.Broadcast();
	Broadcast(ESaveMessages::SlotsChanged, SlotName, true, false);
}

// Slots

TArray<FESaveSlotInfo> UESaveSubsystem::GetSlots() const
{
	TArray<FESaveSlotInfo> Slots = SlotIndex ? SlotIndex->Slots : TArray<FESaveSlotInfo>();
	Slots.RemoveAll([this](const FESaveSlotInfo& Info) { return IsAboutToBeDeleted(Info.SlotName); });
	Slots.Sort([](const FESaveSlotInfo& A, const FESaveSlotInfo& B) { return A.SaveTimeUtc > B.SaveTimeUtc; });
	return Slots;
}

bool UESaveSubsystem::DoesSlotExist(const FString& SlotName) const
{
	return IsValidSlotName(SlotName) && !IsAboutToBeDeleted(SlotName) && DoFilesExist(SlotName);
}

bool UESaveSubsystem::DeleteSlot(const FString& SlotName)
{
	const bool bToBeSaved = SavingSlot == SlotName || FindWaitingChange(SlotName) != nullptr;
	if (!IsValidSlotName(SlotName) || IsAboutToBeDeleted(SlotName) || (!bToBeSaved && !DoFilesExist(SlotName) && !SlotIndex->FindSlot(SlotName)))
	{
		return false;
	}

	// A save of this slot that was asked for earlier would bring the slot back, so the delete waits its
	// turn. The slot counts as gone from now on.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Delete %s"), *SlotName);
	Operation.ChangedSlot = SlotName;
	Operation.bDeletes = true;
	Operation.Run = [WeakThis, SlotName]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoDelete(SlotName);
		}
	};
	Operation.Cancel = [WeakThis, SlotName](const FEFResult&)
	{
		// The game quits before it was the delete's turn. The player was told the slot is gone.
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->bOperationRunning = true;
			This->DoDelete(SlotName);
			// A save of the slot may still be on its way to the disk and would bring it back.
			ESaveFile::Delete(This->GetFileName(SlotName, 0));
			ESaveFile::Delete(This->GetFileName(SlotName, 1));
		}
	};
	RunOrQueue(MoveTemp(Operation));
	return !DoesSlotExist(SlotName);
}

void UESaveSubsystem::DoDelete(const FString& SlotName)
{
	const bool bSteam = IsSteamSaveEnabled();
	if (bSteam)
	{
		// The cloud's copy goes too, as soon as Steam can be reached; see QueueSlotSync below.
		FGuid Synced;
		SlotIndex->SyncedRevisions.RemoveAndCopyValue(SlotName, Synced);
		SlotIndex->CloudDeletes.Add(SlotName, Synced);
	}
	CloudConflicts.Remove(SlotName);
	SlotIndex->UploadsDue.Remove(SlotName);
	RemoveSlot(SlotName);
	WriteIndex();
	NotifySlotsChanged(SlotName);
	FinishOperation();
	if (bSteam && GetCloudProvider())
	{
		QueueSlotSync(SlotName, TOptional<bool>());
	}
}

void UESaveSubsystem::StartNewGame()
{
	ActiveData = NewObject<UESaveGameData>(this);
	ActiveSlotName.Reset();
	NextThumbnail.Reset();
	PlayersToRestore.Reset();
	PlayTimeBaseSeconds = 0.0;
	PlayTimeStartSeconds = FPlatformTime::Seconds();
	bGameInProgress = true;
}

double UESaveSubsystem::GetPlayTimeSeconds() const
{
	return PlayTimeBaseSeconds + (FPlatformTime::Seconds() - PlayTimeStartSeconds);
}

// Save

/** The original caller and observation live together through queueing, local writes and any Steam wait. */
struct FESaveWriteRequest
{
	UESaveSubsystem::FOnSaved OnDone;
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FContinuation Trace;

	void Observe(const UESaveSubsystem* Save, bool bQueued, bool bAuto)
	{
		Trace = EFGameplayTrace::Capture(Save);
		if (!Trace.Id) return;
		Trace.Emit(TEXT("Save.Request"), EEFTraceOutcome::Info, bAuto ? TEXT("Autosave") : TEXT("Manual"), Save);
		if (bQueued) Trace.Emit(TEXT("Save.Queued"), EEFTraceOutcome::Info, TEXT("Waiting for another operation"), Save);
	}
#endif

	void Complete(const FEFResult& Result) const
	{
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::FScope Scope(Trace);
		if (Trace.Id) Trace.Emit(TEXT("Save.Result"), Result.IsSuccess() ? EEFTraceOutcome::Accepted : EEFTraceOutcome::Rejected,
			ESavePrivate::OutcomeLabel(Result));
#endif
		if (OnDone) OnDone(Result);
	}
};

void UESaveSubsystem::SaveSlot(const FString& SlotName, FOnSaved OnDone, const FString& DisplayName)
{
	const bool bValid = IsValidSlotName(SlotName);
	const TSharedRef<FESaveWriteRequest> Request = MakeShared<FESaveWriteRequest>();
	Request->OnDone = MoveTemp(OnDone);
#if !UE_BUILD_SHIPPING
	Request->Observe(this, bValid && bOperationRunning, false);
#endif
	if (!bValid)
	{
		ESavePrivate::NextTick([Request, SlotName]()
		{
			Request->Complete(FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *SlotName)));
		});
		return;
	}

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Save %s"), *SlotName);
	Operation.ChangedSlot = SlotName;
	Operation.Run = [WeakThis, SlotName, DisplayName, Request]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoSave(SlotName, DisplayName, *Request);
		}
	};
	Operation.Cancel = [Request](const FEFResult& Result) { Request->Complete(Result); };
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::DoSave(const FString& SlotName, const FString& DisplayName, const FESaveWriteRequest& Request)
{
	SavingSlot = SlotName;
	// Which copy is the older one must be certain before it is written over.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	WithKnownSlot(SlotName, /*bNeedsRevision*/ false, [WeakThis, SlotName, DisplayName, Request]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->CaptureAndWrite(SlotName, DisplayName, Request);
		}
		else
		{
			Request.Complete(FEFResult::Cancelled(ESavePrivate::Source));
		}
	});
}

void UESaveSubsystem::CaptureAndWrite(const FString& SlotName, const FString& DisplayName, const FESaveWriteRequest& Request)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope CaptureScope(Request.Trace);
	if (Request.Trace.Id) Request.Trace.Emit(TEXT("Save.Capture"), EEFTraceOutcome::Info, TEXT("Checking local copy"), this);
#endif
	const FESaveSlotInfo* Held = SlotIndex->FindSlot(SlotName);
	if (Held && IsFromNewerVersion(*Held) && DoFilesExist(SlotName))
	{
		// Progress that this build cannot even show. Going over it is for the player to decide, by deleting the slot.
		const FEFResult Failure = ESavePrivate::MakeNewerVersionResult(FString::Printf(TEXT("the save in %s"), *SlotName), *Held);
		UE_LOG(LogExtendedSave, Warning, TEXT("Saving %s failed: %s. Delete the slot to use it again."), *SlotName, *Failure.ToString());
		FinishSave(SlotName, Failure, Request);
		return;
	}

	Broadcast(ESaveMessages::Saving, SlotName, true, false);
	CaptureWorldState();

	FESaveSlotInfo& Info = ActiveData->Info;
	Info.SlotName = SlotName;
	const FESaveSlotInfo* Listed = SlotIndex->FindSlot(SlotName);
	const TOptional<FESaveSlotInfo> Previous = Listed ? TOptional<FESaveSlotInfo>(*Listed) : TOptional<FESaveSlotInfo>();
	if (!DisplayName.IsEmpty())
	{
		Info.DisplayName = DisplayName;
	}
	else if (Info.DisplayName.IsEmpty() || ActiveSlotName != SlotName)
	{
		// The active save may carry another slot's name: keep the name this slot already has.
		Info.DisplayName = Previous.IsSet() && !Previous->DisplayName.IsEmpty() ? Previous->DisplayName : SlotName;
	}
	Info.SaveTimeUtc = FDateTime::UtcNow();
	Info.PlayTimeSeconds = GetPlayTimeSeconds();
	Info.LevelName = GetWorldKey(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr);
	Info.SchemaVersion = UESaveSettings::Get()->CurrentSchemaVersion;
	Info.FileFormat = ESaveFormat::Slot;
	Info.BuildVersion = FApp::GetBuildVersion();
	Info.SaveSequence = ++SlotIndex->LastSaveSequence;
	Info.Revision = FGuid::NewGuid();
	Info.bSealed = true;
	if (NextThumbnail.Num() > 0)
	{
		Info.Thumbnail = MoveTemp(NextThumbnail);
		NextThumbnail.Reset();
	}

	struct FWrites
	{
		TSharedRef<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
		int32 Remaining = 2;
		bool bSlotWritten = false;
		bool bIndexWritten = false;
	};
	const TSharedRef<FWrites> Writes = MakeShared<FWrites>();
	if (!UGameplayStatics::SaveGameToMemory(ActiveData, *Writes->Bytes))
	{
		FinishSave(SlotName, FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::WriteFailed, FString::Printf(TEXT("%s could not be put into a file"), *SlotName)), Request);
		return;
	}
	FESaveSeal Seal;
	Seal.Format = Info.FileFormat;
	Seal.Sequence = Info.SaveSequence;
	Seal.Revision = Info.Revision;
	Seal.TimeUtc = Info.SaveTimeUtc;
	ESaveFile::Seal(*Writes->Bytes, Seal);

	const int32 Copy = GetCopyToWrite(SlotName);
	const int32 PreviousCopy = SlotIndex->NewestCopy.FindRef(SlotName);
	SlotIndex->RecordSlot(Info, Copy);
	NoteUploadDue(SlotName);

	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	const TFunction<void()> HandleWritten = [WeakThis, Writes, SlotName, Previous, PreviousCopy, Request]()
	{
		if (--Writes->Remaining > 0)
		{
			return;
		}
#if !UE_BUILD_SHIPPING
		EFGameplayTrace::FScope WriteScope(Request.Trace);
		if (Request.Trace.Id)
		{
			Request.Trace.Emit(TEXT("Save.Local"), Writes->bSlotWritten ? EEFTraceOutcome::Changed : EEFTraceOutcome::Rejected,
				!Writes->bSlotWritten ? TEXT("WriteFailed") : Writes->bIndexWritten ? TEXT("Slot and index written") : TEXT("Slot written, index failed"), WeakThis.Get());
		}
#endif
		const FEFResult Result = Writes->bSlotWritten
			? FEFResult::Success(ESavePrivate::Source)
			: FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::WriteFailed, FString::Printf(TEXT("%s could not be written"), *SlotName));
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			Request.Complete(Result);
			return;
		}

		if (!Writes->bSlotWritten)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("Saving %s failed: the save game system could not write it."), *SlotName);
			// The slot still holds what it held before.
			if (Previous.IsSet())
			{
				This->SlotIndex->RecordSlot(*Previous, PreviousCopy);
			}
			else
			{
				This->SlotIndex->RemoveSlot(SlotName);
			}
			This->WriteIndex();
			This->FinishSave(SlotName, Result, Request);
			return;
		}

		if (!Writes->bIndexWritten)
		{
			// Not a failed save: the slot's files say themselves which is the newer.
			UE_LOG(LogExtendedSave, Warning, TEXT("%s was saved, but the slot list could not be written; menus may show older details of it after a restart."), *SlotName);
		}
		UE_LOG(LogExtendedSave, Log, TEXT("Saved %s."), *SlotName);
		This->ActiveSlotName = SlotName;
		This->bGameInProgress = true;
		This->SyncAfterSave(SlotName, Writes->Bytes, [WeakThis, SlotName, Result, Request]()
		{
			if (UESaveSubsystem* Self = WeakThis.Get())
			{
				Self->FinishSave(SlotName, Result, Request);
			}
			else
			{
				Request.Complete(Result);
			}
		});
	};

	// Both writes start now, so a game that quits before they are done still gets both. The list goes
	// first: a slot it names that was never written is dropped at the next start, while one it does not
	// name would not show up in a load menu.
	WriteIndex([Writes, HandleWritten](bool bWritten)
	{
		Writes->bIndexWritten = bWritten;
		HandleWritten();
	});
	ESaveFile::Write(GetFileName(SlotName, Copy), Writes->Bytes, [Writes, HandleWritten](bool bWritten)
	{
		Writes->bSlotWritten = bWritten;
		HandleWritten();
	});
}

void UESaveSubsystem::FinishSave(const FString& SlotName, const FEFResult& Result, const FESaveWriteRequest& Request)
{
#if !UE_BUILD_SHIPPING
	EFGameplayTrace::FScope CompletionScope(Request.Trace);
#endif
	SavingSlot.Reset();
	Request.Complete(Result);
	OnSlotSaved.Broadcast(SlotName, Result.IsSuccess());
	Broadcast(ESaveMessages::Saved, SlotName, Result.IsSuccess(), false);
	if (Result.IsSuccess())
	{
		NotifySlotsChanged(SlotName);
	}
	FinishOperation();
}

// Load

void UESaveSubsystem::LoadSlot(const FString& SlotName, EESaveLoadMode Mode, FOnLoaded OnDone)
{
	if (!IsValidSlotName(SlotName))
	{
		ESavePrivate::NextTick([OnDone = MoveTemp(OnDone), SlotName]()
		{
			if (OnDone)
			{
				OnDone(FEFResult::InvalidArgument(ESavePrivate::Source, FString::Printf(TEXT("'%s' is not a valid slot name"), *SlotName)), false);
			}
		});
		return;
	}

	const TSharedRef<FOnLoaded> Callback = MakeShared<FOnLoaded>(MoveTemp(OnDone));
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);

	FOperation Operation;
	Operation.Description = FString::Printf(TEXT("Load %s"), *SlotName);
	Operation.Run = [WeakThis, SlotName, Mode, Callback]()
	{
		if (UESaveSubsystem* This = WeakThis.Get())
		{
			This->DoLoad(SlotName, Mode, *Callback);
		}
	};
	Operation.Cancel = [Callback](const FEFResult& Result)
	{
		if (*Callback)
		{
			(*Callback)(Result, false);
		}
	};
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::DoLoad(const FString& SlotName, EESaveLoadMode Mode, FOnLoaded OnDone, bool bRepaired)
{
	if (!DoFilesExist(SlotName))
	{
		FailLoad(SlotName, FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::NotFound, FString::Printf(TEXT("there is no save in slot %s"), *SlotName)), OnDone);
		return;
	}

	// Both copies are read: the game may have quit after a save was written and before the list said so.
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	ReadCopies(SlotName, [WeakThis, SlotName, Mode, OnDone, bRepaired](TArray<FESaveCopy>& Copies, bool bLostCopy)
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			if (OnDone)
			{
				OnDone(FEFResult::Cancelled(ESavePrivate::Source), false);
			}
			return;
		}

		for (const FESaveCopy& Copy : Copies)
		{
			FESaveSeal Seal;
			UESaveGameData* Data = This->ReadSave(Copy.Bytes, Seal);
			FESaveSlotInfo Info = Data ? Data->Info : FESaveSlotInfo();
			if (!Data && !This->ReadInfo(Copy.Bytes, Info))
			{
				bLostCopy = true;
				continue;
			}

			Info.SlotName = SlotName;
			const FESaveSlotInfo* Listed = This->SlotIndex->FindSlot(SlotName);
			const int32* Newest = This->SlotIndex->NewestCopy.Find(SlotName);
			if (!Listed || Listed->Revision != Info.Revision || !Newest || *Newest != Copy.Copy)
			{
				// The next save writes over the other copy: after a fallback that is the damaged one,
				// never the backup that now holds the only good save.
				This->SlotIndex->RecordSlot(Info, Copy.Copy);
				This->WriteIndex();
			}
			if (!Data || IsFromNewerVersion(Info))
			{
				// Not the older copy instead: the player would go on from there and leave this progress behind.
				const FEFResult Failure = ESavePrivate::MakeNewerVersionResult(TEXT("the save"), Info);
				UE_LOG(LogExtendedSave, Warning, TEXT("Loading %s failed: %s"), *SlotName, *Failure.ToString());
				This->FailLoad(SlotName, Failure, OnDone);
				return;
			}
			Data->Info.SlotName = SlotName;
			This->FinishLoad(SlotName, Mode, Data, /*bRestoredFromBackup*/ bLostCopy, OnDone);
			return;
		}

		// Whatever the list says, this machine does not have that save any more. A cloud may.
		if (FESaveSlotInfo* Listed = This->SlotIndex->FindSlot(SlotName))
		{
			Listed->Revision.Invalidate();
		}
		const TFunction<void(bool)> GoOn = [WeakThis, SlotName, Mode, OnDone](bool bFetched)
		{
			UESaveSubsystem* Self = WeakThis.Get();
			if (Self && bFetched)
			{
				Self->DoLoad(SlotName, Mode, OnDone, /*bRepaired*/ true);
			}
			else if (Self)
			{
				Self->FailLoad(SlotName, FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::Corrupt, FString::Printf(TEXT("no copy of %s could be read"), *SlotName)), OnDone);
			}
			else if (OnDone)
			{
				OnDone(FEFResult::Cancelled(ESavePrivate::Source), false);
			}
		};
		if (bRepaired)
		{
			GoOn(false);
			return;
		}
		This->FetchUnreadableSlot(SlotName, GoOn);
	});
}

void UESaveSubsystem::FailLoad(const FString& SlotName, const FEFResult& Failure, const FOnLoaded& OnDone)
{
	if (OnDone)
	{
		OnDone(Failure, false);
	}
	OnSlotLoaded.Broadcast(SlotName, false);
	Broadcast(ESaveMessages::Loaded, SlotName, false, false);
	FinishOperation();
}

bool UESaveSubsystem::RunMigrations(UESaveGameData* Data, FEFResult& OutFailure) const
{
	const UESaveSettings* Settings = UESaveSettings::Get();
	const int32 Current = Settings->CurrentSchemaVersion;
	int32 Version = FMath::Max(Data->Info.SchemaVersion, 1);

	TArray<UESaveMigration*> Steps;
	for (const TSoftClassPtr<UESaveMigration>& MigrationClass : Settings->Migrations)
	{
		if (UClass* Class = EFAssets::Resolve(MigrationClass, TEXT("UESaveSubsystem::RunMigrations")))
		{
			if (UESaveMigration* Step = Class->GetDefaultObject<UESaveMigration>())
			{
				Steps.Add(Step);
			}
		}
		else if (!MigrationClass.IsNull())
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The save migration %s could not be loaded."), *MigrationClass.ToString());
		}
	}

	while (Version < Current)
	{
		UESaveMigration** Step = Steps.FindByPredicate([Version](const UESaveMigration* Candidate) { return Candidate->FromVersion == Version; });
		if (Step)
		{
			UE_LOG(LogExtendedSave, Log, TEXT("Migrating %s from schema version %d with %s."), *Data->Info.SlotName, Version, *(*Step)->GetClass()->GetName());
			if (!(*Step)->Migrate(Data))
			{
				OutFailure = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::MigrationFailed,
					FString::Printf(TEXT("%s could not upgrade the save from schema version %d"), *(*Step)->GetClass()->GetName(), Version));
				return false;
			}
		}
		++Version;
	}
	Data->Info.SchemaVersion = Current;
	return true;
}

void UESaveSubsystem::FinishLoad(const FString& SlotName, EESaveLoadMode Mode, UESaveGameData* Data, bool bRestoredFromBackup, FOnLoaded OnDone)
{
	FEFResult Failure;
	if (!RunMigrations(Data, Failure))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("Loading %s failed: %s"), *SlotName, *Failure.ToString());
		FailLoad(SlotName, Failure, OnDone);
		return;
	}

	// The saved level is opened even when it is the current one: only a fresh level brings back placed
	// actors that were destroyed after the save.
	const bool bOpenLevel = Mode == EESaveLoadMode::OpenSavedLevel && !Data->Info.LevelName.IsEmpty();
	if (bOpenLevel && !FPackageName::DoesPackageExist(Data->Info.LevelName))
	{
		Failure = FEFResult::Failure(ESavePrivate::Source, ESaveResultCodes::LevelNotFound,
			FString::Printf(TEXT("%s was saved in %s, which no longer exists"), *SlotName, *Data->Info.LevelName));
		UE_LOG(LogExtendedSave, Warning, TEXT("Loading %s failed: %s"), *SlotName, *Failure.ToString());
		FailLoad(SlotName, Failure, OnDone);
		return;
	}

	if (bRestoredFromBackup)
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("The newest copy of %s could not be read; the save from %s was loaded instead."), *SlotName, *Data->Info.SaveTimeUtc.ToString());
	}

	ActiveData = Data;
	ActiveSlotName = SlotName;
	PlayTimeBaseSeconds = Data->Info.PlayTimeSeconds;
	PlayTimeStartSeconds = FPlatformTime::Seconds();
	bGameInProgress = true;

	// Each player gets their state back once, when they have a pawn: now, in the level that opens, or
	// when they join.
	PlayersToRestore.Reset();
	for (const TPair<FName, FESaveRecord>& Pair : ActiveData->Records)
	{
		if (Pair.Value.bPlayer)
		{
			PlayersToRestore.Add(Pair.Key);
		}
	}

	// Objects that are not actors are restored in every mode. A copy: OnAfterLoad may register or
	// unregister saveables.
	const TArray<TWeakObjectPtr<UObject>> Saveables = LiveSaveables;
	for (const TWeakObjectPtr<UObject>& Weak : Saveables)
	{
		if (UObject* Object = Weak.Get())
		{
			if (const FESaveRecord* Record = ActiveData->Records.Find(ESavePrivate::GetObjectSaveId(Object)))
			{
				ApplyRecordToObject(Object, *Record);
			}
		}
	}

	if (bOpenLevel)
	{
		// The current level's actors must not write their state over the save, neither as they unload
		// nor in a save made before the level has opened: other requests wait until then.
		LevelToOpen = Data->Info.LevelName;
		UE_LOG(LogExtendedSave, Log, TEXT("Loaded %s; opening %s."), *SlotName, *Data->Info.LevelName);
		OpenSavedLevel(Data->Info.LevelName);
	}
	else
	{
		ApplyToCurrentWorld();
		UE_LOG(LogExtendedSave, Log, TEXT("Loaded %s."), *SlotName);
	}

	if (OnDone)
	{
		OnDone(FEFResult::Success(ESavePrivate::Source), bRestoredFromBackup);
	}
	OnSlotLoaded.Broadcast(SlotName, true);
	Broadcast(ESaveMessages::Loaded, SlotName, true, bRestoredFromBackup);
	if (!bOpenLevel)
	{
		FinishOperation();
	}
}

void UESaveSubsystem::OpenSavedLevel(const FString& LevelName)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (World && (World->GetNetMode() == NM_ListenServer || World->GetNetMode() == NM_DedicatedServer))
	{
		// Takes the connected players along; opening the level would drop them.
		if (World->ServerTravel(LevelName))
		{
			return;
		}
		UE_LOG(LogExtendedSave, Warning, TEXT("The game mode refused to travel to %s; it is opened without the connected players."), *LevelName);
	}
	UGameplayStatics::OpenLevel(GetGameInstance(), FName(*LevelName));
}

void UESaveSubsystem::FinishOpeningLevel()
{
	if (IsOpeningLevel())
	{
		LevelToOpen.Reset();
		FinishOperation();
	}
}

// Capture and apply

TArray<UESaveableComponent*> UESaveSubsystem::GetLiveComponents() const
{
	TArray<UESaveableComponent*> Result;
	for (const TWeakObjectPtr<UESaveableComponent>& Weak : LiveComponents)
	{
		UESaveableComponent* Component = Weak.Get();
		if (Component && Component->HasSaveAuthority() && Component->GetWorld() && Component->GetWorld()->IsGameWorld())
		{
			Result.Add(Component);
		}
	}
	return Result;
}

void UESaveSubsystem::CaptureWorldState()
{
	if (const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			IdentifyPlayer(It->Get());
		}
	}

	// OnSaving and OnBeforeSave run game code that may destroy saveables, register or unregister them
	// and add or remove records: records are captured into a local, never through a reference into
	// Records, and the lists walked are copies.
	TSet<FName> CapturedIds;
	for (UESaveableComponent* Component : GetLiveComponents())
	{
		if (!IsValid(Component) || !IsValid(Component->GetOwner()))
		{
			continue;  // destroyed by an earlier callback; its destruction is recorded
		}
		if (!Component->CanBeRestored())
		{
			const FName Class = Component->GetOwner()->GetClass()->GetFName();
			if (!ReportedIds.Contains(Class))
			{
				ReportedIds.Add(Class);
				UE_LOG(LogExtendedSave, Warning, TEXT("%s is not saved: the game creates it anew every time, so a load could not tell which one the state belongs to. Give its Saveable component a Save Id."), *Class.ToString());
			}
			continue;
		}
		const FName Id = Component->GetResolvedSaveId();
		if (!Id.IsNone())
		{
			FESaveRecord Record;
			CaptureComponent(Component, Record);
			if (IsValid(Component))  // an actor that destroyed itself while saving is recorded already
			{
				bool bTwice = false;
				CapturedIds.Add(Id, &bTwice);
				if (bTwice && !ReportedIds.Contains(Id))
				{
					ReportedIds.Add(Id);
					UE_LOG(LogExtendedSave, Warning, TEXT("Two saveable actors use the save id %s (%s is one): only one of them is saved."), *Id.ToString(), *GetNameSafe(Component->GetOwner()));
				}
				ActiveData->Records.Add(Id, MoveTemp(Record));
			}
		}
	}

	const TArray<TWeakObjectPtr<UObject>> Saveables = LiveSaveables;
	for (const TWeakObjectPtr<UObject>& Weak : Saveables)
	{
		if (UObject* Object = Weak.Get())
		{
			const FName Id = ESavePrivate::GetObjectSaveId(Object);
			if (!Id.IsNone())
			{
				FESaveRecord Record;
				CaptureObject(Object, Record);
				ActiveData->Records.Add(Id, MoveTemp(Record));
			}
		}
	}
}

void UESaveSubsystem::CaptureComponent(UESaveableComponent* Component, FESaveRecord& OutRecord)
{
	AActor* Owner = Component->GetOwner();
	Component->OnSaving.Broadcast();
	ESavePrivate::NotifyBeforeSave(Owner);

	OutRecord.Id = Component->GetResolvedSaveId();
	OutRecord.World = GetWorldKey(Owner->GetWorld());
	OutRecord.bSpawned = Component->IsRespawnedOnLoad();
	OutRecord.bPlayer = Component->BelongsToPlayer();
	OutRecord.ActorClass = OutRecord.bSpawned ? FSoftClassPath(Owner->GetClass()) : FSoftClassPath();
	OutRecord.bDestroyed = false;
	OutRecord.bHasTransform = Component->bSaveTransform;
	OutRecord.Transform = Owner->GetActorTransform();
	ESaveSerialization::Capture(Owner, OutRecord.Properties);

	OutRecord.Components.Reset();
	if (Component->bSaveComponents)
	{
		TInlineComponentArray<UActorComponent*> OwnerComponents(Owner);
		for (UActorComponent* Other : OwnerComponents)
		{
			if (ESavePrivate::ShouldSaveComponent(Other))
			{
				ESavePrivate::NotifyBeforeSave(Other);
				FESaveComponentRecord& ComponentRecord = OutRecord.Components.AddDefaulted_GetRef();
				ComponentRecord.Name = Other->GetFName();
				ESaveSerialization::Capture(Other, ComponentRecord.Properties);
			}
		}
	}
}

void UESaveSubsystem::CaptureObject(UObject* Object, FESaveRecord& OutRecord)
{
	ESavePrivate::NotifyBeforeSave(Object);
	OutRecord.Id = ESavePrivate::GetObjectSaveId(Object);
	OutRecord.World.Reset();
	OutRecord.bSpawned = false;
	OutRecord.bPlayer = false;
	OutRecord.bDestroyed = false;
	OutRecord.bHasTransform = false;
	OutRecord.Components.Reset();
	ESaveSerialization::Capture(Object, OutRecord.Properties);
}

void UESaveSubsystem::ApplyRecordToComponent(UESaveableComponent* Component, const FESaveRecord& Record)
{
	AActor* Owner = Component->GetOwner();
	if (!Owner)
	{
		return;
	}

	if (Record.bDestroyed)
	{
		if (Component->bRememberDestruction)
		{
			Owner->Destroy();
		}
		return;
	}

	// A place in another level means nothing here: an actor with a fixed id, or a player who joins late,
	// can carry its state into a different level.
	if (Record.bHasTransform && Component->bSaveTransform && Record.World == GetWorldKey(Owner->GetWorld()))
	{
		Owner->SetActorTransform(Record.Transform, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		if (APawn* Pawn = Component->BelongsToPlayer() ? Cast<APawn>(Owner) : nullptr)
		{
			// A pawn turns to where its controller looks, and the game mode points a new player along
			// their start spot right after this. Look where the save looked.
			ESavePrivate::NextTick([WeakPawn = TWeakObjectPtr<APawn>(Pawn), Rotation = Record.Transform.Rotator()]()
			{
				const APawn* Restored = WeakPawn.Get();
				if (AController* Controller = Restored ? Restored->GetController() : nullptr)
				{
					Controller->ClientSetRotation(Rotation, /*bResetCamera*/ true);
				}
			});
		}
	}
	ESaveSerialization::Restore(Owner, Record.Properties);

	if (Component->bSaveComponents && Record.Components.Num() > 0)
	{
		TInlineComponentArray<UActorComponent*> OwnerComponents(Owner);
		for (const FESaveComponentRecord& ComponentRecord : Record.Components)
		{
			UActorComponent* const* Match = OwnerComponents.FindByPredicate([&ComponentRecord](const UActorComponent* Candidate)
			{
				return Candidate && Candidate->GetFName() == ComponentRecord.Name;
			});
			if (Match)
			{
				ESaveSerialization::Restore(*Match, ComponentRecord.Properties);
				ESavePrivate::NotifyAfterLoad(*Match);
			}
		}
	}

	ESavePrivate::NotifyAfterLoad(Owner);
	Component->OnLoaded.Broadcast();
}

void UESaveSubsystem::ApplyRecordToObject(UObject* Object, const FESaveRecord& Record)
{
	ESaveSerialization::Restore(Object, Record.Properties);
	ESavePrivate::NotifyAfterLoad(Object);
}

void UESaveSubsystem::ApplyToCurrentWorld()
{
	TGuardValue<bool> ApplyingGuard(bApplying, true);

	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (World)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			IdentifyPlayer(It->Get());
		}
	}
	for (UESaveableComponent* Component : GetLiveComponents())
	{
		if (!IsValid(Component) || !IsValid(Component->GetOwner()))
		{
			continue;  // destroyed by an earlier record
		}
		const FName Id = Component->GetResolvedSaveId();
		if (const FESaveRecord* Record = ActiveData->Records.Find(Id))
		{
			PlayersToRestore.Remove(Id);
			const FESaveRecord RecordCopy = *Record;  // OnAfterLoad may change the records
			ApplyRecordToComponent(Component, RecordCopy);
		}
		else if (Component->IsRespawnedOnLoad())
		{
			// Spawned after the save was made: it was not there then.
			Component->GetOwner()->Destroy();
		}
	}
	RespawnMissingActors(World);
}

void UESaveSubsystem::RespawnMissingActors(UWorld* World)
{
	if (!World || !ActiveData)
	{
		return;
	}

	const FString WorldKey = GetWorldKey(World);
	TSet<FName> LiveIds;
	for (UESaveableComponent* Component : GetLiveComponents())
	{
		LiveIds.Add(Component->GetResolvedSaveId());
	}

	TArray<FESaveRecord> ToSpawn;
	for (const TPair<FName, FESaveRecord>& Pair : ActiveData->Records)
	{
		const FESaveRecord& Record = Pair.Value;
		if (Record.bSpawned && !Record.bDestroyed && Record.World == WorldKey && !LiveIds.Contains(Record.Id))
		{
			ToSpawn.Add(Record);
		}
	}

	for (const FESaveRecord& Record : ToSpawn)
	{
		UClass* Class = Record.ActorClass.TryLoadClass<AActor>();
		if (!Class)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The saved actor %s (%s) could not be spawned: its class is gone."), *Record.Id.ToString(), *Record.ActorClass.ToString());
			continue;
		}
		if (World->GetNetMode() == NM_Client && Class->GetDefaultObject<AActor>()->GetIsReplicated())
		{
			continue;  // the server spawns it and sends it here
		}

		AActor* Actor = World->SpawnActorDeferred<AActor>(Class, Record.Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Actor)
		{
			continue;
		}
		UESaveableComponent* Saveable = Actor->FindComponentByClass<UESaveableComponent>();
		if (Saveable)
		{
			Saveable->SetRuntimeSaveId(Record.Id);
		}
		Actor->FinishSpawning(Record.Transform);
		if (!IsValid(Actor))
		{
			continue;
		}

		if (!Saveable)
		{
			// A Saveable component added in the actor's Blueprint is only created by FinishSpawning,
			// and may already have begun play under a generated id: give it the saved id and restore it.
			Saveable = Actor->FindComponentByClass<UESaveableComponent>();
			if (Saveable)
			{
				Saveable->SetRuntimeSaveId(Record.Id);
				ApplyToComponent(Saveable);

				// Its child actors go by its id, which they could not know while they began play.
				TArray<AActor*> Children;
				Actor->GetAllChildActors(Children, /*bIncludeDescendants*/ true);
				for (AActor* Child : Children)
				{
					ApplyToComponent(IsValid(Child) ? Child->FindComponentByClass<UESaveableComponent>() : nullptr);
				}
			}
			else
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("%s was spawned from a save but has no Saveable component; its state cannot be restored."), *Class->GetName());
			}
			continue;
		}

		// A world that has begun play restores it in BeginPlay; otherwise do it now.
		if (!Saveable->HasBegunPlay())
		{
			ApplyToComponent(Saveable);
		}
	}
}

// Component and object registration

void UESaveSubsystem::RegisterComponent(UESaveableComponent* Component)
{
	if (Component)
	{
		LiveComponents.Add(Component);
	}
}

void UESaveSubsystem::UnregisterComponent(UESaveableComponent* Component)
{
	LiveComponents.Remove(Component);
}

void UESaveSubsystem::ApplyToComponent(UESaveableComponent* Component)
{
	if (!Component || !ActiveData || !Component->HasSaveAuthority())
	{
		return;
	}

	const FName Id = Component->GetResolvedSaveId();
	const bool bWaiting = PlayersToRestore.Remove(Id) > 0;
	if (Component->BelongsToPlayer() && Component->SaveId.IsNone() && !bWaiting)
	{
		return;  // a load restores a player once; from level to level the game carries their state itself
	}
	if (const FESaveRecord* Record = ActiveData->Records.Find(Id))
	{
		const FESaveRecord RecordCopy = *Record;  // applying may change the records (a destroyed actor)
		ApplyRecordToComponent(Component, RecordCopy);
	}
}

void UESaveSubsystem::NotifyComponentDestroyed(UESaveableComponent* Component)
{
	UnregisterComponent(Component);
	if (!Component || !ActiveData || bApplying || IsOpeningLevel() || !Component->HasSaveAuthority())
	{
		return;
	}
	if (Component->BelongsToPlayer())
	{
		return;  // the player comes back with a new pawn; until then the save keeps their last state
	}

	const FName Id = Component->GetResolvedSaveId();
	if (Id.IsNone())
	{
		return;
	}

	if (!Component->IsPlacedInLevel())
	{
		// A spawned actor that is gone is simply not spawned again.
		ActiveData->Records.Remove(Id);
	}
	else if (Component->bRememberDestruction)
	{
		FESaveRecord& Record = ActiveData->Records.FindOrAdd(Id);
		Record = FESaveRecord();
		Record.Id = Id;
		Record.World = GetWorldKey(Component->GetWorld());
		Record.bDestroyed = true;
	}
}

void UESaveSubsystem::NotifyComponentUnloaded(UESaveableComponent* Component)
{
	if (Component && ActiveData && !IsOpeningLevel() && UESaveSettings::Get()->bKeepStateOfUnloadedLevels
		&& Component->HasSaveAuthority() && !Component->BelongsToPlayer() && Component->CanBeRestored())
	{
		const FName Id = Component->GetResolvedSaveId();
		if (!Id.IsNone())
		{
			FESaveRecord Record;  // not a reference into Records: OnSaving and OnBeforeSave may change them
			CaptureComponent(Component, Record);
			ActiveData->Records.Add(Id, MoveTemp(Record));
		}
	}
	UnregisterComponent(Component);
}

void UESaveSubsystem::RegisterSaveable(UObject* Object)
{
	if (!Object)
	{
		return;
	}
	if (!Object->GetClass()->ImplementsInterface(UESaveable::StaticClass()))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("RegisterSaveable: %s does not implement the Saveable interface."), *Object->GetName());
		return;
	}
	const FName Id = ESavePrivate::GetObjectSaveId(Object);
	if (Id.IsNone())
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("RegisterSaveable: %s returns no save id; it is not saved."), *Object->GetName());
		return;
	}

	LiveSaveables.RemoveAll([Object](const TWeakObjectPtr<UObject>& Weak) { return !Weak.IsValid() || Weak.Get() == Object; });
	LiveSaveables.Add(Object);

	if (const FESaveRecord* Record = ActiveData->Records.Find(Id))
	{
		ApplyRecordToObject(Object, *Record);
	}
}

void UESaveSubsystem::UnregisterSaveable(UObject* Object)
{
	if (Object && ActiveData)
	{
		const FName Id = ESavePrivate::GetObjectSaveId(Object);
		if (!Id.IsNone())
		{
			FESaveRecord Record;  // not a reference into Records: OnBeforeSave may change them
			CaptureObject(Object, Record);
			ActiveData->Records.Add(Id, MoveTemp(Record));
		}
	}
	LiveSaveables.RemoveAll([Object](const TWeakObjectPtr<UObject>& Weak) { return !Weak.IsValid() || Weak.Get() == Object; });
}

// Players

FString UESaveSubsystem::GetPlayerKey(const APlayerController* Player) const
{
	if (!Player)
	{
		return FString();
	}
	if (const ULocalPlayer* LocalPlayer = Player->GetLocalPlayer())
	{
		return FString::Printf(TEXT("Player%d"), FMath::Max(GetGameInstance()->GetLocalPlayers().IndexOfByKey(LocalPlayer), 0));
	}
	// A player on another machine goes by their online id, or by their name when the game uses no online
	// service: everyone finds their own state again, whoever joins first.
	const APlayerState* PlayerState = Player->PlayerState;
	if (PlayerState && PlayerState->GetUniqueId().IsValid())
	{
		return TEXT("Player_") + PlayerState->GetUniqueId().ToString();
	}
	return PlayerState && !PlayerState->GetPlayerName().IsEmpty() ? TEXT("PlayerNamed_") + PlayerState->GetPlayerName() : FString();
}

TArray<UESaveableComponent*> UESaveSubsystem::GetPlayerComponents(const APlayerController* Player, const APawn* NewPawn) const
{
	TArray<UESaveableComponent*> Components;
	if (Player)
	{
		const AActor* Actors[] = { Player, Player->PlayerState, NewPawn ? NewPawn : Player->GetPawn() };
		for (const AActor* Actor : Actors)
		{
			if (UESaveableComponent* Component = Actor ? Actor->FindComponentByClass<UESaveableComponent>() : nullptr)
			{
				Components.Add(Component);
			}
		}
	}
	return Components;
}

void UESaveSubsystem::IdentifyPlayer(APlayerController* Player, const APawn* NewPawn)
{
	const FString Key = GetPlayerKey(Player);
	if (Key.IsEmpty())
	{
		return;
	}

	for (UESaveableComponent* Component : GetPlayerComponents(Player, NewPawn))
	{
		if (Component->BelongsToPlayer() || Component->IsPlacedInLevel())
		{
			continue;
		}

		const AActor* Owner = Component->GetOwner();
		const TCHAR* const Role = Owner == Player ? TEXT("Controller") : Owner->IsA<APlayerState>() ? TEXT("State") : TEXT("Pawn");
		const FName Id(*FString::Printf(TEXT("%s:%s"), *Key, Role));
		bool bTaken = false;
		for (UESaveableComponent* Other : GetLiveComponents())
		{
			if (Other != Component && Other->GetPlayerSaveId() == Id)
			{
				// Their earlier pawn still exists. One of the same class, or one spawned for them just now,
				// takes its place: they respawned and left a body. Anything else they got into, such as a
				// vehicle, stays an actor like any other.
				bTaken = Other->GetOwner()->GetClass() != Owner->GetClass() && Owner->GetGameTimeSinceCreation() > 0.f;
				if (!bTaken)
				{
					Other->SetPlayerSaveId(NAME_None);
				}
			}
		}
		if (bTaken)
		{
			continue;
		}

		if (ActiveData && Component->SaveId.IsNone())
		{
			// It may have been recorded as an ordinary actor before the player took control of it.
			ActiveData->Records.Remove(Component->GetResolvedSaveId());
		}
		Component->SetPlayerSaveId(Id);
	}
}

void UESaveSubsystem::HandlePlayerReady(APlayerController* Player, const APawn* NewPawn)
{
	IdentifyPlayer(Player, NewPawn);
	for (UESaveableComponent* Component : GetPlayerComponents(Player, NewPawn))
	{
		// One that has yet to begin play is restored then.
		if (Component->BelongsToPlayer() && Component->HasBegunPlay() && PlayersToRestore.Contains(Component->GetResolvedSaveId()))
		{
			ApplyToComponent(Component);
		}
	}
}

void UESaveSubsystem::RestorePlayer(APlayerController* Player)
{
	IdentifyPlayer(Player);
	for (UESaveableComponent* Component : GetPlayerComponents(Player, nullptr))
	{
		if (Component->BelongsToPlayer())
		{
			PlayersToRestore.Add(Component->GetResolvedSaveId());
		}
	}
	HandlePlayerReady(Player);
}

void UESaveSubsystem::HandlePostLogin(AGameModeBase* GameMode, APlayerController* Player)
{
	if (Player && Player->GetGameInstance() == GetGameInstance())
	{
		HandlePlayerReady(Player);
	}
}

// Values and metadata

void UESaveSubsystem::SetValue(FName Key, const FString& Value)
{
	if (!Key.IsNone())
	{
		ActiveData->Values.Add(Key, Value);
	}
}

bool UESaveSubsystem::GetValue(FName Key, FString& OutValue) const
{
	if (const FString* Found = ActiveData ? ActiveData->Values.Find(Key) : nullptr)
	{
		OutValue = *Found;
		return true;
	}
	OutValue.Reset();
	return false;
}

void UESaveSubsystem::RemoveValue(FName Key)
{
	ActiveData->Values.Remove(Key);
}

void UESaveSubsystem::SetNextSaveThumbnail(const TArray<uint8>& ImageBytes)
{
	NextThumbnail = ImageBytes;
}

void UESaveSubsystem::SetSlotExtra(const FString& Key, const FString& Value)
{
	if (Key.IsEmpty())
	{
		return;
	}
	if (Value.IsEmpty())
	{
		ActiveData->Info.Extra.Remove(Key);
	}
	else
	{
		ActiveData->Info.Extra.Add(Key, Value);
	}
}

// Autosave

void UESaveSubsystem::RequestAutosave()
{
	FESaveWriteRequest Request;
#if !UE_BUILD_SHIPPING
	Request.Observe(this, bOperationRunning && !IsAutosaveBlocked() && !bAutosaveQueued, true);
#endif
	if (IsAutosaveBlocked() || bAutosaveQueued)
	{
#if !UE_BUILD_SHIPPING
		if (Request.Trace.Id) Request.Trace.Emit(TEXT("Save.Result"), IsAutosaveBlocked() ? EEFTraceOutcome::Skipped : EEFTraceOutcome::Duplicate,
			IsAutosaveBlocked() ? TEXT("Blocked") : TEXT("Already queued"), this);
#endif
		UE_LOG(LogExtendedSave, Verbose, TEXT("Autosave skipped: %s."), IsAutosaveBlocked() ? TEXT("blocked") : TEXT("one is waiting already"));
		return;
	}
	const FString SlotName = UESaveSettings::Get()->AutosaveSlotName;
	if (!IsValidSlotName(SlotName))
	{
#if !UE_BUILD_SHIPPING
		if (Request.Trace.Id) Request.Trace.Emit(TEXT("Save.Result"), EEFTraceOutcome::Rejected, TEXT("InvalidArgument"), this);
#endif
		UE_LOG(LogExtendedSave, Warning, TEXT("Autosave skipped: '%s' (AutosaveSlotName) is not a valid slot name."), *SlotName);
		return;
	}

	bAutosaveQueued = true;
	TWeakObjectPtr<UESaveSubsystem> WeakThis(this);
	FOperation Operation;
	Operation.Description = TEXT("Autosave");
	Operation.ChangedSlot = SlotName;
#if !UE_BUILD_SHIPPING
	if (Request.Trace.Id) Operation.Cancel = [Request](const FEFResult& Result) { Request.Complete(Result); };
#endif
	Operation.Run = [WeakThis, SlotName, Request]()
	{
		UESaveSubsystem* This = WeakThis.Get();
		if (!This)
		{
			return;
		}
		This->bAutosaveQueued = false;
		if (This->IsAutosaveBlocked())
		{
#if !UE_BUILD_SHIPPING
			if (Request.Trace.Id) Request.Trace.Emit(TEXT("Save.Result"), EEFTraceOutcome::Skipped, TEXT("Blocked while queued"), This);
#endif
			This->FinishOperation();  // a cutscene or a fight began while it waited
			return;
		}
		This->DoSave(SlotName, FString(), Request);
	};
	RunOrQueue(MoveTemp(Operation));
}

void UESaveSubsystem::SetAutosaveBlocked(FName Reason, bool bBlocked)
{
	const FName Key = Reason.IsNone() ? FName(TEXT("Default")) : Reason;
	if (bBlocked)
	{
		AutosaveBlockers.Add(Key);
	}
	else
	{
		AutosaveBlockers.Remove(Key);
	}
}

bool UESaveSubsystem::TickAutosave(float DeltaTime)
{
	if (!bOperationRunning && IsAutosaveLevel(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr))
	{
		RequestAutosave();
	}
	return true;
}

bool UESaveSubsystem::IsAutosaveLevel(const UWorld* World) const
{
	if (!World || !World->IsGameWorld())
	{
		return false;
	}
	const FString LevelName = GetWorldKey(World);
	if (UESaveSettings::Get()->LevelsWithoutAutosave.ContainsByPredicate([&LevelName](const TSoftObjectPtr<UWorld>& Level) { return Level.GetLongPackageName() == LevelName; }))
	{
		return false;
	}
	if (GetLiveComponents().Num() > 0)
	{
		return true;
	}

	// Objects such as a quest log live through menus too, so they alone do not say that a game runs.
	// Before one was started, loaded or saved, an autosave would write an empty game over a real one.
	if (!bGameInProgress || LiveSaveables.Num() == 0)
	{
		return false;
	}
	for (const TPair<FName, FESaveRecord>& Pair : ActiveData->Records)
	{
		if (!Pair.Value.World.IsEmpty())
		{
			return false;  // this game saves actors and the level has none: a menu or a loading level
		}
	}
	return true;
}

void UESaveSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	if (!LoadedWorld || LoadedWorld->GetGameInstance() != GetGameInstance())
	{
		return;
	}
	RespawnMissingActors(LoadedWorld);
	for (FConstPlayerControllerIterator It = LoadedWorld->GetPlayerControllerIterator(); It; ++It)
	{
		HandlePlayerReady(It->Get());
	}

	// Seamless travel passes through a transition level first. Any other level means that the game went
	// somewhere else instead, which ends the wait as well.
	if (GetWorldKey(LoadedWorld) == LevelToOpen || !LoadedWorld->IsInSeamlessTravel())
	{
		FinishOpeningLevel();
	}
}

void UESaveSubsystem::HandleTravelFailure(UWorld* World, ETravelFailure::Type FailureType, const FString& ErrorString)
{
	if (IsOpeningLevel() && (!World || World->GetGameInstance() == GetGameInstance()))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("The saved level could not be opened (%s): %s"), ETravelFailure::ToString(FailureType), *ErrorString);
		FinishOpeningLevel();
	}
}

// Messages

void UESaveSubsystem::Broadcast(const FNativeGameplayTag& Channel, const FString& SlotName, bool bSuccess, bool bRestoredFromBackup)
{
	if (!UESaveSettings::Get()->bBroadcastMessages)
	{
		return;
	}
	if (UEFMessageSubsystem* Messages = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFMessageSubsystem>() : nullptr)
	{
		FESaveMessage Message;
		Message.SlotName = SlotName;
		Message.bSuccess = bSuccess;
		Message.bRestoredFromBackup = bRestoredFromBackup;
		Messages->BroadcastMessage(Channel.GetTag(), Message);
	}
}
