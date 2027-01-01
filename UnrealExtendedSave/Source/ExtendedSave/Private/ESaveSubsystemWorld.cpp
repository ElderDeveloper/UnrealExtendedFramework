// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "Components/ActorComponent.h"
#include "ESaveableComponent.h"
#include "ESaveableInterface.h"
#include "ESaveInternal.h"
#include "ESaveObject.h"
#include "ESaveSettings.h"
#include "ESaveWorld.h"
#include "ESaveWriter.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "ExtendedSaveModule.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "UObject/Package.h"

/**
 * The save subsystem's world part: takes the state of actors and objects into the active save, and gives it back
 * to them.
 */

namespace ESaveWorldPrivate
{
	bool ShouldSaveComponent(const UActorComponent* Component)
	{
		return IsValid(Component) && !Component->IsA<UESaveableComponent>()
			&& (FESaveLayouts::HasMarks(Component->GetClass()) || Component->GetClass()->ImplementsInterface(UESaveable::StaticClass()));
	}

	FName MakePlayerSaveId(const FString& PlayerKey, const TCHAR* Role)
	{
		return FName(*FString::Printf(TEXT("%s:%s"), *PlayerKey, Role));
	}

#if !UE_BUILD_SHIPPING
	/** A marked variable of the class, or null. The ones that classes of Unreal have marked for themselves do not count. */
	const FProperty* FindMark(const UClass* Class)
	{
		for (TFieldIterator<FProperty> It(Class); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_SaveGame) && !ESaveValues::IsOfUnreal(It->GetOwnerClass()))
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** The same for the actor and its components. */
	const FProperty* FindMark(const AActor& Actor)
	{
		const FProperty* Mark = FindMark(Actor.GetClass());
		TInlineComponentArray<UActorComponent*> Components(&Actor);
		for (int32 Index = 0; Index < Components.Num() && !Mark; ++Index)
		{
			Mark = FindMark(Components[Index]->GetClass());
		}
		return Mark;
	}
#endif
}

// Names

FString UESaveSubsystem::GetWorldKey(const UWorld* World)
{
	return World ? UWorld::RemovePIEPrefix(World->GetPackage()->GetName()) : FString();
}

FString UESaveSubsystem::GetLevelKey(const AActor* Actor)
{
	return Actor ? GetLevelKey(Actor->GetLevel(), Actor->GetWorld()) : FString();
}

FString UESaveSubsystem::GetLevelKey(const ULevel* Level, const UWorld* World)
{
	// World Partition streams actors through generated cell levels whose names are not stable;
	// actor names are unique across the whole partitioned world, so the world is the key there.
	if (!Level || (World && World->GetWorldPartition() != nullptr))
	{
		return GetWorldKey(World);
	}
	return UWorld::RemovePIEPrefix(Level->GetPackage()->GetName());
}

FESaveWorldDirectory::FESaveWorldDirectory(UESaveSubsystem& InSave, FESaveRestore* InRestore)
	: Save(InSave)
	, Restore(InRestore)
{
}

FName FESaveWorldDirectory::GetId(const UObject& Object)
{
	const AActor* Actor = Cast<AActor>(&Object);
	if (!Actor)
	{
		return Save.GetObjectId(Object);
	}
	UESaveableComponent* Component = Actor->FindComponentByClass<UESaveableComponent>();
	if (Component && Component->CanBeRestored())
	{
		return Component->GetResolvedSaveId();
	}
	const FName FixedId = UESaveableComponent::GetFixedSaveId(*Actor);
	return FixedId.IsNone() ? Save.GetPlayerActorId(*Actor) : FixedId;
}

void FESaveWorldDirectory::AddSpawning(const FName Id, AActor& Actor)
{
	Spawning.Add(Id, &Actor);
}

void FESaveWorldDirectory::Collect()
{
	SeenSerial = Save.LiveSerial;
	Known.Reset();
	for (UESaveableComponent* Component : Save.GetLiveComponents())
	{
		Known.Add(Component->GetResolvedSaveId(), Component->GetOwner());
	}
	for (const UESaveSubsystem::FLiveSaveable& Saveable : Save.LiveSaveables)
	{
		if (Saveable.Object.IsValid())
		{
			Known.Add(Saveable.Id, Saveable.Object);
		}
	}
}

UObject* FESaveWorldDirectory::Find(const FName Id)
{
	const TWeakObjectPtr<AActor>* Spawned = Spawning.Find(Id);
	if (Spawned && Spawned->IsValid())
	{
		return Spawned->Get();
	}
	if (SeenSerial != Save.LiveSerial)
	{
		Collect();
	}
	const TWeakObjectPtr<UObject>* Object = Known.Find(Id);
	if (Object && Object->IsValid())
	{
		return Object->Get();
	}
	if (UObject* SaveObject = Save.FindSaveObject(Id, Restore))
	{
		return SaveObject;
	}
	AActor* Placed = FindPlaced(Id.ToString());
	return Placed ? Placed : Save.FindPlayerActor(Id);
}

AActor* FESaveWorldDirectory::FindPlaced(const FString& Id) const
{
	const UWorld* World = Save.GetGameInstance() ? Save.GetGameInstance()->GetWorld() : nullptr;
	int32 Colon = INDEX_NONE;
	if (!World || Save.LeftWorld.Get() == World || !Id.FindLastChar(TEXT(':'), Colon))
	{
		return nullptr;
	}

	const FString LevelKey = Id.Left(Colon);
	const FName Name(*Id.Mid(Colon + 1));
	TArray<AActor*> Candidates = { World->GetAuthGameMode(), World->GetGameState() };
	for (ULevel* Level : World->GetLevels())
	{
		if (Level && UESaveSubsystem::GetLevelKey(Level, World) == LevelKey)
		{
			Candidates.Add(FindObjectFast<AActor>(Level, Name));
		}
	}
	for (AActor* Candidate : Candidates)
	{
		if (IsValid(Candidate) && UESaveableComponent::GetFixedSaveId(*Candidate) == FName(*Id))
		{
			return Candidate;
		}
	}
	return nullptr;
}

void FESaveWorldDirectory::Report(const FString& Subject, const FString& Problem)
{
	const FName Key(*Subject.Left(NAME_SIZE - 1));
	if (!Save.ReportedIds.Contains(Key))
	{
		Save.ReportedIds.Add(Key);
		UE_LOG(LogExtendedSave, Warning, TEXT("%s %s"), *Subject, *Problem);
	}
}

// Taking state

FESaveCapture::FESaveCapture(UESaveSubsystem& InSave, UESaveGameData& Data, const bool bInTells)
	: Destination(&Data)
	, Directory(InSave, nullptr)
	, Writer(Directory, Data.Names, bInTells)
	, Build(Data.FindOrAddCurrentBuild())
	, bTells(bInTells)
{
}

bool FESaveCapture::Capture(UESaveableComponent& Component, FESaveRecord& OutRecord)
{
	AActor* Owner = Component.GetOwner();
	const auto CanContinue = [&Component, Owner]() { return IsValid(&Component) && IsValid(Owner) && !Owner->IsActorBeingDestroyed(); };
	if (!CanContinue())
	{
		return false;
	}
	Component.OnSaving.Broadcast();
	if (!CanContinue())
	{
		return false;
	}
	ESaveEvents::BeforeSave(Owner);
	if (!CanContinue())
	{
		return false;
	}

	OutRecord = FESaveRecord();
	OutRecord.Id = Component.GetResolvedSaveId();
	OutRecord.World = UESaveSubsystem::GetWorldKey(Owner->GetWorld());
	OutRecord.bSpawned = Component.IsRespawnedOnLoad();
	OutRecord.bPlayer = Component.BelongsToPlayer();
	OutRecord.Class = OutRecord.bSpawned ? FSoftClassPath(Owner->GetClass()) : FSoftClassPath();
	OutRecord.bHasTransform = Component.bSaveTransform;
	OutRecord.Transform = Owner->GetActorTransform();
	OutRecord.Build = Build;

	TArray<UActorComponent*> Saved;
	if (Component.bSaveComponents)
	{
		TInlineComponentArray<UActorComponent*> OwnerComponents(Owner);
		for (UActorComponent* Other : OwnerComponents)
		{
			if (ESaveWorldPrivate::ShouldSaveComponent(Other))
			{
				ESaveEvents::BeforeSave(Other);
				if (!CanContinue())
				{
					return false;
				}
				Saved.Add(Other);
			}
		}
	}
	Writer.Write(*Owner, Saved, /*bWhole*/ false, OutRecord);
	return CanContinue() && !OutRecord.Id.IsNone();
}

void FESaveCapture::Capture(UObject& Object, const FName Id, const bool bWhole, FESaveRecord& OutRecord)
{
	if (bTells)
	{
		ESaveEvents::BeforeSave(&Object);
		if (!IsValid(&Object))
		{
			return;
		}
	}
	const UESaveObject* SaveObject = Cast<UESaveObject>(&Object);
	OutRecord = FESaveRecord();
	OutRecord.Id = Id;
	OutRecord.Class = FSoftClassPath(Object.GetClass());
	OutRecord.Version = SaveObject ? SaveObject->DataVersion : 0;
	OutRecord.Build = Build;
	Writer.Write(Object, {}, bWhole, OutRecord);
}

// Giving it back to a group

FESaveRestore::FESaveRestore(UESaveSubsystem& InSave, const UESaveGameData& Data)
	: Save(InSave)
	, Source(&Data)
	, Directory(InSave, this)
	, Reader(Directory, Data)
{
}

FESaveRestore::~FESaveRestore() = default;

void FESaveRestore::Add(UESaveableComponent& Component, const FESaveRecord& Record)
{
	AActor* Owner = Component.GetOwner();
	if (!IsValid(Owner))
	{
		return;
	}
	if (Record.bDestroyed)
	{
		if (Component.bRememberDestruction)
		{
			Owner->Destroy();
		}
		return;
	}

	// A place in another level means nothing here: an actor with a fixed id, or a player who joins late,
	// can carry its state into a different level.
	if (Record.bHasTransform && Component.bSaveTransform && Record.World == UESaveSubsystem::GetWorldKey(Owner->GetWorld()))
	{
		Owner->SetActorTransform(Record.Transform, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
		if (!IsValid(Owner) || !IsValid(&Component))
		{
			return;  // something at that place destroyed it
		}
		if (APawn* Pawn = Component.BelongsToPlayer() ? Cast<APawn>(Owner) : nullptr)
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

	FESaveRecord Taken = Record;
	if (!Component.bSaveComponents)
	{
		Taken.Components.Reset();
	}
	FTold& Told = ToTell.AddDefaulted_GetRef();
	Told.Object = Owner;
	Told.Component = &Component;
	Told.Subject = Reader.Add(*Owner, Taken, /*bWhole*/ false);
	for (const FESaveComponentRecord& ComponentRecord : Taken.Components)
	{
		Told.SavedComponents.Add(ComponentRecord.Name);
	}
}

void FESaveRestore::Add(UObject& Object, const FESaveRecord& Record, const bool bWhole)
{
	FTold& Told = ToTell.AddDefaulted_GetRef();
	Told.Object = &Object;
	Told.Subject = Reader.Add(Object, Record, bWhole);
	Told.SavedVersion = Record.Version;
}

void FESaveRestore::AddFresh(UObject& Object)
{
	ToTell.AddDefaulted_GetRef().Object = &Object;
}

void FESaveRestore::SpawnMissing(UWorld& World)
{
	if (!Save.ActiveData)
	{
		return;
	}
	const FString WorldKey = UESaveSubsystem::GetWorldKey(&World);
	TSet<FName> LiveIds;
	for (UESaveableComponent* Component : Save.GetLiveComponents())
	{
		LiveIds.Add(Component->GetResolvedSaveId());
	}

	// Constructing an actor runs game code, which may change the records.
	TArray<FESaveRecord> ToSpawn;
	for (const TPair<FName, FESaveRecord>& Pair : Save.ActiveData->Records)
	{
		const FESaveRecord& Record = Pair.Value;
		if (Record.bSpawned && !Record.bDestroyed && Record.World == WorldKey && !LiveIds.Contains(Record.Id))
		{
			ToSpawn.Add(Record);
		}
	}

	for (const FESaveRecord& Record : ToSpawn)
	{
		FSoftClassPath ClassPath = Record.Class;
		ClassPath.FixupCoreRedirects();
		UClass* Class = ClassPath.TryLoadClass<AActor>();
		if (!Class || Class->HasAnyClassFlags(CLASS_Abstract))
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("The saved actor %s (%s) could not be spawned: its class is gone or abstract."), *Record.Id.ToString(), *Record.Class.ToString());
			continue;
		}
		if (World.GetNetMode() == NM_Client && Class->GetDefaultObject<AActor>()->GetIsReplicated())
		{
			continue;  // the server spawns it and sends it here
		}
		AActor* Actor = World.SpawnActorDeferred<AActor>(Class, Record.Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Actor)
		{
			continue;
		}
		Directory.AddSpawning(Record.Id, *Actor);
		FSpawned& Entry = Spawned.AddDefaulted_GetRef();
		Entry.Actor = Actor;
		Entry.Id = Record.Id;
		Entry.Transform = Record.Transform;
		// One added in its Blueprint is only created by FinishSpawning; RegisterComponent identifies it then.
		if (UESaveableComponent* Component = Actor->FindComponentByClass<UESaveableComponent>())
		{
			Component->SetRuntimeSaveId(Record.Id);
			++Save.LiveSerial;
		}
	}
}

void FESaveRestore::Identify(UESaveableComponent& Component) const
{
	for (const FSpawned& Entry : Spawned)
	{
		if (Entry.Actor.Get() == Component.GetOwner())
		{
			Component.SetRuntimeSaveId(Entry.Id);
		}
	}
}

bool FESaveRestore::IsSpawning(const AActor* Actor) const
{
	return Spawned.ContainsByPredicate([Actor](const FSpawned& Entry) { return !Entry.bFinished && Entry.Actor.Get() == Actor; });
}

void FESaveRestore::FinishSpawning()
{
	for (FSpawned& Entry : Spawned)
	{
		Entry.bFinished = true;
		AActor* Actor = Entry.Actor.Get();
		if (!Actor)
		{
			continue;
		}
		Actor->FinishSpawning(Entry.Transform);
		if (IsValid(Actor) && !Actor->FindComponentByClass<UESaveableComponent>())
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("%s was spawned from a save but has no Saveable component; its state cannot be restored."), *Actor->GetClass()->GetName());
		}
	}
}

void FESaveRestore::ReadValues()
{
	Reader.ReadValues();
}

void FESaveRestore::ReadMissing()
{
	Directory.Refresh();
	Reader.ReadMissing();
}

void FESaveRestore::Upgrade()
{
	for (int32 Index = 0; Index < ToTell.Num(); ++Index)  // this runs game code, which may ask for more save objects
	{
		FTold& Entry = ToTell[Index];
		UESaveObject* Object = Entry.Subject == INDEX_NONE || Entry.bUpgraded ? nullptr : Cast<UESaveObject>(Entry.Object.Get());
		const int32 SavedVersion = Entry.SavedVersion;
		Entry.bUpgraded = true;
		if (Object && SavedVersion < Object->DataVersion)
		{
			Object->OnUpgrade(SavedVersion);
		}
		else if (Object && SavedVersion > Object->DataVersion)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("%s was saved with version %d, and this build knows version %d: the next save loses what is new in it. Raise Current Schema Version together with the version of an object, and older builds leave the save alone."),
				*Object->GetClass()->GetName(), SavedVersion, Object->DataVersion);
		}
	}
}

void FESaveRestore::Notify()
{
	// Game code runs from here on. It may destroy actors, and restore more with a restore of its own.
	Upgrade();
	const TArray<FTold> Told = MoveTemp(ToTell);
	ToTell.Reset();
	TSet<UObject*> ToldInner;  // two actors may point to the same one
	for (const FTold& Entry : Told)
	{
		UObject* Object = Entry.Object.Get();
		if (!Object)
		{
			continue;
		}
		const bool bFromSave = Entry.Subject != INDEX_NONE;
		for (UObject* Inner : bFromSave ? Reader.GetInnerObjects(Entry.Subject) : TArray<UObject*>())
		{
			bool bToldBefore = false;
			ToldInner.Add(Inner, &bToldBefore);
			if (!bToldBefore)
			{
				ESaveEvents::AfterLoad(Inner, bFromSave);
			}
		}
		if (AActor* Actor = Cast<AActor>(Object))
		{
			TInlineComponentArray<UActorComponent*> Components(Actor);
			for (UActorComponent* Component : Components)
			{
				if (Component && Entry.SavedComponents.Contains(Component->GetFName()))
				{
					ESaveEvents::AfterLoad(Component, bFromSave);
				}
			}
		}
		ESaveEvents::AfterLoad(Object, bFromSave);
		if (UESaveableComponent* Component = Entry.Component.Get())
		{
			Component->OnLoaded.Broadcast();
		}
	}
}

// Taking state into the active save

TArray<UESaveableComponent*> UESaveSubsystem::GetLiveComponents() const
{
	TArray<UESaveableComponent*> Result;
	for (const TWeakObjectPtr<UESaveableComponent>& Weak : LiveComponents)
	{
		UESaveableComponent* Component = Weak.Get();
		if (Component && IsValid(Component->GetOwner()) && Component->HasSaveAuthority()
			&& Component->GetWorld() && Component->GetWorld()->IsGameWorld() && !IsLeftBehind(*Component))
		{
			Result.Add(Component);
		}
	}
	return Result;
}

void UESaveSubsystem::CaptureWorldState()
{
	if (bCapturingWorld || !ActiveData)
	{
		return;
	}
	const TGuardValue<bool> Capturing(bCapturingWorld, true);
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
	FESaveCapture Capture(*this, *ActiveData);
	TSet<FName> CapturedIds;
	for (UESaveableComponent* Component : GetLiveComponents())
	{
		if (!IsValid(Component) || !IsValid(Component->GetOwner()) || IsLeftBehind(*Component))
		{
			continue;  // destroyed by an earlier callback, which is recorded, or part of a level the game has left
		}
		if (!Component->CanBeRestored())
		{
			Capture.GetDirectory().Report(Component->GetOwner()->GetClass()->GetName(),
				TEXT("is not saved: the game creates it anew every time, so a load could not tell which one the state belongs to. Give its Saveable component a Save Id."));
			continue;
		}
		FESaveRecord Record;
		CapturingObjects.Add(Component);
		const bool bCaptured = Capture.Capture(*Component, Record);
		CapturingObjects.Remove(Component);
		if (bCaptured && Capture.IsFor(ActiveData))
		{
			const FName Id = Record.Id;  // OnSaving may have changed the id
			bool bTwice = false;
			CapturedIds.Add(Id, &bTwice);
			if (bTwice)
			{
				Capture.GetDirectory().Report(Id.ToString(), FString::Printf(TEXT("is the save id of two saveable actors, and %s is one of them: only one is saved."), *GetNameSafe(Component->GetOwner())));
			}
			ActiveData->Records.Add(Id, MoveTemp(Record));
		}
	}

	CaptureObjects(EESaveTarget::Slot, Capture);
#if !UE_BUILD_SHIPPING
	if (const UWorld* World = UESaveSettings::Get()->bReportUnsavedMarks && GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr)
	{
		ReportUnsavedMarks(*World);
	}
#endif
}

#if !UE_BUILD_SHIPPING
void UESaveSubsystem::ReportUnsavedMarks(const UWorld& World)
{
	for (const ULevel* Level : World.GetLevels())
	{
		if (!Level)
		{
			continue;
		}
		for (const AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor) || ClassesLookedAt.Contains(Actor->GetClass()) || Actor->FindComponentByClass<UESaveableComponent>() || !GetObjectId(*Actor).IsNone())
			{
				continue;
			}
			ClassesLookedAt.Add(Actor->GetClass());
			if (const FProperty* Mark = ESaveWorldPrivate::FindMark(*Actor))
			{
				UE_LOG(LogExtendedSave, Warning, TEXT("%s is not saved, although %s.%s is marked SaveGame: it has no Saveable component."),
					*Actor->GetClass()->GetName(), *Mark->GetOwnerClass()->GetName(), *Mark->GetName());
			}
		}
	}
}
#endif

// Giving it back

bool UESaveSubsystem::TakeRecord(UESaveableComponent& Component, FESaveRecord& OutRecord)
{
	if (!ActiveData || !Component.HasSaveAuthority() || IsLeftBehind(Component))
	{
		return false;
	}
	const FName Id = Component.GetResolvedSaveId();
	const bool bPlayer = Component.BelongsToPlayer() && Component.SaveId.IsNone();
	const bool bWaiting = PlayersToRestore.Remove(Id) > 0;
	// A load restores a player once; from level to level the game carries their state itself.
	const bool bRestored = bPlayer || Component.RestoredLoad == NumLoads;
	Component.RestoredLoad = NumLoads;
	const FESaveRecord* Record = bRestored && !bWaiting ? nullptr : ActiveData->Records.Find(Id);
	if (Record)
	{
		OutRecord = *Record;  // restoring may change the records
	}
	return Record != nullptr;
}

void UESaveSubsystem::ApplyToComponent(UESaveableComponent* Component)
{
	if (!IsValid(Component) || !IsValid(Component->GetOwner()))
	{
		return;
	}

	// The first actor of a level to begin play brings the others with it. All of them are there by now, and none
	// has to wait for another whose state it uses.
	TArray<UESaveableComponent*> Group = { Component };
	if (Component->IsPlacedInLevel() && Component->RestoredLoad != NumLoads)
	{
		const ULevel* Level = Component->GetOwner()->GetLevel();
		for (UESaveableComponent* Other : GetLiveComponents())
		{
			if (Other != Component && Other->IsPlacedInLevel() && Other->GetOwner()->GetLevel() == Level)
			{
				Group.Add(Other);
			}
		}
	}

	TArray<FESaveRecord> Records;
	TArray<UESaveableComponent*> Components;
	for (UESaveableComponent* Member : Group)
	{
		FESaveRecord Record;
		if (TakeRecord(*Member, Record))
		{
			Components.Add(Member);
			Records.Add(MoveTemp(Record));
		}
	}
	if (Components.Num() == 0)
	{
		return;
	}

	// Streaming levels and late players can restore outside LoadSlot. Their callbacks
	// must not replace the active game while this group is still being applied.
	const TGuardValue<bool> Restoring(bRestoringSlot, true);
	TOptional<FESaveRestore> Own;
	FESaveRestore& Restore = WorldRestore ? *WorldRestore : Own.Emplace(*this, *ActiveData);
	for (int32 Index = 0; Index < Components.Num(); ++Index)
	{
		if (IsValid(Components[Index]))  // the one before it may have destroyed it
		{
			Restore.Add(*Components[Index], Records[Index]);
		}
	}
	Restore.ReadValues();
	if (Own.IsSet())
	{
		// Otherwise the load that is spawning it does this, when all are there.
		Own->ReadMissing();
		Own->Notify();
	}
}

void UESaveSubsystem::AddLiveComponents(FESaveRestore& Restore)
{
	for (UESaveableComponent* Component : GetLiveComponents())
	{
		FESaveRecord Record;
		if (IsValid(Component) && IsValid(Component->GetOwner()) && !IsLeftBehind(*Component) && !Restore.IsSpawning(Component->GetOwner()) && TakeRecord(*Component, Record))
		{
			Restore.Add(*Component, Record);
		}
	}
}

void UESaveSubsystem::RestoreWorld(UWorld& World, const bool bLoaded)
{
	if (WorldRestore)
	{
		return;
	}
	// WorldRestore must be clear before notification so newly spawned actors get
	// their own restore. Keep the game transition guard until all callbacks return.
	const TGuardValue<bool> Restoring(bRestoringSlot, true);
	for (FConstPlayerControllerIterator It = World.GetPlayerControllerIterator(); It; ++It)
	{
		IdentifyPlayer(It->Get());
	}

	FESaveRestore Restore(*this, *ActiveData);
	WorldRestore = &Restore;
	if (bLoaded)
	{
		const TGuardValue<bool> ApplyingGuard(bApplying, true);
		for (UESaveableComponent* Component : GetLiveComponents())
		{
			if (IsValid(Component) && IsValid(Component->GetOwner()) && Component->IsRespawnedOnLoad() && !ActiveData->Records.Contains(Component->GetResolvedSaveId()))
			{
				// Spawned after the save was made: it was not there then.
				Component->GetOwner()->Destroy();
			}
		}
	}

	// Those that are missing exist before the first value is read, so that any actor can point to any other.
	Restore.SpawnMissing(World);
	{
		const TGuardValue<bool> ApplyingGuard(bApplying, bApplying || bLoaded);
		AddLiveComponents(Restore);
	}
	Restore.ReadValues();
	Restore.FinishSpawning();
	// In a level that has yet to begin play, the spawned ones did not ask for their state themselves.
	AddLiveComponents(Restore);
	Restore.ReadValues();
	Restore.ReadMissing();
	WorldRestore = nullptr;

	// Objects outside of the level got their state before it was there. They are told first, unless they were before it opened.
	const TSharedPtr<FESaveRestore> Objects = MoveTemp(ObjectRestore);
	ObjectRestore.Reset();
	if (Objects)
	{
		Objects->ReadMissing();
		Objects->Notify();
	}
	Restore.Notify();
}

void UESaveSubsystem::HandleWorldBeginPlay(UWorld& World)
{
	if (ActiveData && World.GetGameInstance() == GetGameInstance())
	{
		if (LeftWorld.Get() != &World)
		{
			LeftWorld.Reset();
			++LiveSerial;
		}
		StartedWorld = &World;
		RestoreWorld(World, /*bLoaded*/ false);
	}
}

// Components and objects

void UESaveSubsystem::RegisterComponent(UESaveableComponent* Component)
{
	if (Component)
	{
		LiveComponents.Add(Component);
		++LiveSerial;
		if (WorldRestore)
		{
			WorldRestore->Identify(*Component);
		}
	}
}

void UESaveSubsystem::UnregisterComponent(UESaveableComponent* Component)
{
	LiveComponents.Remove(Component);
	++LiveSerial;
}

bool UESaveSubsystem::IsLeftBehind(const UESaveableComponent& Component) const
{
	return LeftWorld.IsValid() && Component.GetWorld() == LeftWorld.Get();
}

void UESaveSubsystem::NotifyComponentDestroyed(UESaveableComponent* Component)
{
	UnregisterComponent(Component);
	if (!Component || !ActiveData || bApplying || IsLeftBehind(*Component) || !Component->HasSaveAuthority())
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
	if (Component && ActiveData && !IsLeftBehind(*Component))
	{
		// The actors of a level unload one after the other: what was found out for one of them serves them all.
		if (!UnloadCapture || UnloadFrame != GFrameCounter)
		{
			UnloadCapture = MakeShared<FESaveCapture>(*this, *ActiveData);
			UnloadFrame = GFrameCounter;
		}
		const TSharedPtr<FESaveCapture> Capture = UnloadCapture;
		KeepState(*Component, *Capture);
	}
	UnregisterComponent(Component);
}

void UESaveSubsystem::KeepState(UESaveableComponent& Component, FESaveCapture& Capture)
{
	if (UESaveSettings::Get()->bKeepStateOfUnloadedLevels && Component.HasSaveAuthority() && !Component.BelongsToPlayer()
		&& Component.CanBeRestored() && !CapturingObjects.Contains(&Component))
	{
		const TGuardValue<bool> Capturing(bCapturingWorld, true);
		CapturingObjects.Add(&Component);
		FESaveRecord Record;  // not a reference into Records: OnSaving and OnBeforeSave may change them
		if (Capture.Capture(Component, Record) && Capture.IsFor(ActiveData))
		{
			const FName Id = Record.Id;
			ActiveData->Records.Add(Id, MoveTemp(Record));
		}
		CapturingObjects.Remove(&Component);
	}
}

void UESaveSubsystem::HandlePreLoadMap(const FWorldContext& Context, const FString& MapName)
{
	UWorld* World = Context.World();
	if (!World || !ActiveData || Context.OwningGameInstance != GetGameInstance() || LeftWorld.Get() == World)
	{
		return;
	}

	// The level's state is kept now, while everything in it is still there. As it is torn down the players' actors go
	// first, and the others could no longer say that they point to them.
	FESaveCapture Capture(*this, *ActiveData);
	for (UESaveableComponent* Component : GetLiveComponents())
	{
		if (IsValid(Component) && IsValid(Component->GetOwner()) && Component->GetWorld() == World)
		{
			KeepState(*Component, Capture);
		}
	}
	LeftWorld = World;
	++LiveSerial;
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

FName UESaveSubsystem::GetPlayerActorId(const AActor& Actor) const
{
	const UWorld* World = Actor.GetWorld();
	if (!World)
	{
		return FName();
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Player = It->Get();
		if (!Player)
		{
			continue;
		}
		const APlayerState* PlayerState = Player->PlayerState;
		const TCHAR* const Role = Player == &Actor ? TEXT("Controller") : PlayerState == &Actor ? TEXT("State") : Player->GetPawn() == &Actor ? TEXT("Pawn") : nullptr;
		const FString Key = Role ? GetPlayerKey(Player) : FString();
		if (!Key.IsEmpty())
		{
			return ESaveWorldPrivate::MakePlayerSaveId(Key, Role);
		}
	}
	return FName();
}

AActor* UESaveSubsystem::FindPlayerActor(FName Id) const
{
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!World || LeftWorld.Get() == World || !Id.ToString().StartsWith(TEXT("Player")))
	{
		return nullptr;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Player = It->Get();
		if (Player)
		{
			AActor* const Actors[] = { Player, Player->PlayerState, Player->GetPawn() };
			for (AActor* Actor : Actors)
			{
				if (Actor && GetPlayerActorId(*Actor) == Id)
				{
					return Actor;
				}
			}
		}
	}
	return nullptr;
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
	if (!IsValid(Player) || (LeftWorld.IsValid() && Player->GetWorld() == LeftWorld.Get()))
	{
		return;
	}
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
		const FName Id = ESaveWorldPrivate::MakePlayerSaveId(Key, Role);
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
		++LiveSerial;
	}
}

void UESaveSubsystem::HandlePlayerReady(APlayerController* Player, const APawn* NewPawn)
{
	IdentifyPlayer(Player, NewPawn);
	for (UESaveableComponent* Component : GetPlayerComponents(Player, NewPawn))
	{
		// One that has yet to begin play is restored then.
		if (IsValid(Component) && Component->BelongsToPlayer() && Component->HasBegunPlay() && PlayersToRestore.Contains(Component->GetResolvedSaveId()))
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
