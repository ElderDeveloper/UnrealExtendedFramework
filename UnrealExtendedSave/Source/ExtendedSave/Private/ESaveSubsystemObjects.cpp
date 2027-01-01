// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveSubsystem.h"

#include "ESaveableInterface.h"
#include "ESaveObject.h"
#include "ESaveWorld.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "ExtendedSaveModule.h"

/**
 * The save subsystem's objects: the game's own save objects, which it makes, and the objects that the game
 * registers. Both live in the slot that is being played or in the player's profile.
 */

// Events

void ESaveEvents::BeforeSave(UObject* Object)
{
	if (IsValid(Object) && Object->GetClass()->ImplementsInterface(UESaveable::StaticClass()))
	{
		IESaveable::Execute_OnBeforeSave(Object);
	}
	if (ULocalPlayerSaveGame* PlayerSave = IsValid(Object) ? Cast<ULocalPlayerSaveGame>(Object) : nullptr)
	{
		PlayerSave->HandlePreSave();
	}
}

void ESaveEvents::AfterLoad(UObject* Object, const bool bFromSave)
{
	if (ULocalPlayerSaveGame* PlayerSave = IsValid(Object) ? Cast<ULocalPlayerSaveGame>(Object) : nullptr)
	{
		// No slot name: it is the save subsystem that writes it, and not the object itself.
		const UGameInstance* Game = Object->GetTypedOuter<UGameInstance>();
		PlayerSave->InitializeSaveGame(Game ? Game->GetFirstGamePlayer() : nullptr, FString(), bFromSave);
	}
	if (IsValid(Object) && Object->GetClass()->ImplementsInterface(UESaveable::StaticClass()))
	{
		IESaveable::Execute_OnAfterLoad(Object);
	}
}

// Ids

FName UESaveSubsystem::GetOwnSaveId(const UObject* Object)
{
	return IsValid(Object) && Object->GetClass()->ImplementsInterface(UESaveable::StaticClass()) ? IESaveable::Execute_GetSaveId(Object) : FName();
}

FName UESaveSubsystem::GetObjectId(const UObject& Object) const
{
	if (const FLiveSaveable* Known = LiveSaveables.FindByPredicate([&Object](const FLiveSaveable& Saveable) { return Saveable.Object.Get() == &Object; }))
	{
		return Known->Id;
	}
	for (const EESaveTarget Target : { EESaveTarget::Slot, EESaveTarget::Profile })
	{
		const TObjectPtr<USaveGame>* Known = GetSaveObjects(Target).Find(Object.GetClass());
		if (Known && *Known == &Object)
		{
			return UESaveGameData::GetSaveObjectId(Object.GetClass(), Target);
		}
	}
	return FName();
}

// Save objects

USaveGame* UESaveSubsystem::GetSaveObject(TSubclassOf<USaveGame> Class, EESaveTarget Target)
{
	if (!Class || Class->HasAnyClassFlags(CLASS_Abstract))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("There is no save object of class %s: %s"), *GetNameSafe(Class),
			Class ? TEXT("it is abstract. Ask for a class that is based on it.") : TEXT("choose a class."));
		return nullptr;
	}
	return FindOrMakeSaveObject(*Class.Get(), Target, nullptr);
}

USaveGame* UESaveSubsystem::FindOrMakeSaveObject(UClass& Class, const EESaveTarget Target, FESaveRestore* Joining)
{
	TMap<TObjectPtr<UClass>, TObjectPtr<USaveGame>>& Objects = Target == EESaveTarget::Profile ? ProfileObjects : SlotObjects;
	if (const TObjectPtr<USaveGame>* Known = Objects.Find(&Class))
	{
		return *Known;
	}

	const UESaveGameData* Data = GetData(Target);
	USaveGame* Object = NewObject<USaveGame>(this, &Class);
	Objects.Add(&Class, Object);
	const FESaveRecord* Record = Data->Records.Find(UESaveGameData::GetSaveObjectId(&Class, Target));
	const auto AddTo = [Object, Record](FESaveRestore& Restore)
	{
		Record ? Restore.Add(*Object, *Record, /*bWhole*/ true) : Restore.AddFresh(*Object);
	};

	if (Joining && Joining->IsFrom(*Data))
	{
		AddTo(*Joining);  // a load that is under way reads and tells it with the others
		return Object;
	}
	if (ObjectRestore && !WorldRestore && ObjectRestore->IsFrom(*Data))
	{
		// The saved level is still to open: what the object points to there is read when it has.
		const TSharedPtr<FESaveRestore> Waiting = ObjectRestore;
		AddTo(*Waiting);
		Waiting->ReadValues();
		Waiting->Notify();
		return Object;
	}
	FESaveRestore Restore(*this, *Data);
	AddTo(Restore);
	Restore.ReadValues();
	Restore.ReadMissing();
	Restore.Notify();
	return Object;
}

UObject* UESaveSubsystem::FindSaveObject(const FName Id, FESaveRestore* Joining)
{
	EESaveTarget Target = EESaveTarget::Slot;
	FSoftClassPath ClassPath;
	if (!UESaveGameData::ReadSaveObjectId(Id, Target, ClassPath))
	{
		return nullptr;
	}
	ClassPath.FixupCoreRedirects();
	UClass* Class = ClassPath.TryLoadClass<USaveGame>();
	return Class && !Class->HasAnyClassFlags(CLASS_Abstract) ? FindOrMakeSaveObject(*Class, Target, Joining) : nullptr;
}

bool UESaveSubsystem::HasSavedObject(TSubclassOf<USaveGame> Class, EESaveTarget Target) const
{
	return Class && GetData(Target)->Records.Contains(UESaveGameData::GetSaveObjectId(Class, Target));
}

USaveGame* UESaveSubsystem::AdoptSaveObject(USaveGame* Object, EESaveTarget Target)
{
	USaveGame* Own = IsValid(Object) ? GetSaveObject(Object->GetClass(), Target) : nullptr;
	if (Own && Own != Object)
	{
		CopyState(*Object, *Own, /*bWhole*/ true);
		ESaveEvents::AfterLoad(Own, /*bFromSave*/ true);
	}
	return Own;
}

void UESaveSubsystem::CopyState(UObject& From, UObject& To, const bool bWhole)
{
	// The way through a save brings the objects along that live in it, instead of pointing to those of the other one.
	UESaveGameData* Copy = NewObject<UESaveGameData>(this);
	FESaveRecord Record;
	FESaveCapture(*this, *Copy, /*bTells*/ false).Capture(From, FName(TEXT("Copy")), bWhole, Record);
	FESaveRestore Restore(*this, *Copy);
	Restore.Add(To, Record, bWhole);
	Restore.ReadValues();
	Restore.ReadMissing();
}

UObject* UESaveSubsystem::MakeFresh(const UObject& Object)
{
	// A new object rather than the default object of its class: what lives in that one cannot be told from an asset.
	return NewObject<UObject>(Object.GetOuter(), Object.GetClass(), NAME_None, RF_Transient);
}

void UESaveSubsystem::ResetState(UObject& Object, const bool bWhole)
{
	CopyState(*MakeFresh(Object), Object, bWhole);
}

void UESaveSubsystem::TellSaved(const EESaveTarget Target, const bool bSuccess)
{
	TArray<TWeakObjectPtr<USaveGame>> Saved;
	for (const TPair<TObjectPtr<UClass>, TObjectPtr<USaveGame>>& Pair : GetSaveObjects(Target))
	{
		Saved.Add(Pair.Value.Get());
	}
	for (const TWeakObjectPtr<USaveGame>& Object : Saved)
	{
		if (ULocalPlayerSaveGame* PlayerSave = Cast<ULocalPlayerSaveGame>(Object.Get()))
		{
			PlayerSave->HandlePostSave(bSuccess);
		}
	}
}

// References

FESaveReference UESaveSubsystem::MakeReference(const UObject* Object)
{
	FESaveReference Reference;
	if (IsValid(Object))
	{
		Reference.Id = FESaveWorldDirectory(*this, nullptr).GetId(*Object);
		if (Reference.Id.IsNone())
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("No save could find %s again, so there is no reference to it. Give an actor a Saveable component; register any other object."), *Object->GetName());
		}
	}
	return Reference;
}

UObject* UESaveSubsystem::FindReferenced(const FESaveReference& Reference, TSubclassOf<UObject> Class)
{
	if (!Reference.IsSet())
	{
		return nullptr;
	}
	if (!References)
	{
		References = MakeShared<FESaveWorldDirectory>(*this, nullptr);
	}
	UObject* Object = References->Find(Reference.Id);
	return IsValid(Object) && (!Class || Object->IsA(Class)) ? Object : nullptr;
}

// All objects of a target

bool UESaveSubsystem::CaptureObjects(const EESaveTarget Target, FESaveCapture& Capture)
{
	// On Before Save is game code, which may ask for more save objects and register or unregister others: this walks a list of its own.
	struct FEntry
	{
		TWeakObjectPtr<UObject> Object;
		FName Id;
		bool bWhole = false;
	};
	TArray<FEntry> Entries;
	for (const TPair<TObjectPtr<UClass>, TObjectPtr<USaveGame>>& Pair : GetSaveObjects(Target))
	{
		Entries.Add({ Pair.Value.Get(), UESaveGameData::GetSaveObjectId(Pair.Key.Get(), Target), true });
	}
	for (const FLiveSaveable& Saveable : LiveSaveables)
	{
		if (Saveable.Target == Target)
		{
			Entries.Add({ Saveable.Object, Saveable.Id, false });
		}
	}

	const int32 InitialSerial = LiveSerial;
	bool bChanged = false;
	for (const FEntry& Entry : Entries)
	{
		if (!Capture.IsFor(GetData(Target)))
		{
			break;
		}
		UObject* Object = Entry.Object.Get();
		if (!Entry.bWhole && LiveSerial != InitialSerial && !LiveSaveables.ContainsByPredicate([&Entry, Target](const FLiveSaveable& Live)
		{
			return Live.Target == Target && Live.Object == Entry.Object && Live.Id == Entry.Id;
		}))
		{
			continue;  // another callback already unregistered it and kept its state
		}
		if (Object && !Entry.Id.IsNone())
		{
			bChanged |= CaptureObject(*Object, Entry.Id, Entry.bWhole, Target, Capture);
		}
	}
	return bChanged;
}

bool UESaveSubsystem::CaptureObject(UObject& Object, const FName Id, const bool bWhole, const EESaveTarget Target, FESaveCapture& Capture)
{
	if (CapturingObjects.Contains(&Object))
	{
		return false;
	}
	CapturingObjects.Add(&Object);
	FESaveRecord Record;  // not a reference into the records: On Before Save may change them
	Capture.Capture(Object, Id, bWhole, Record);
	CapturingObjects.Remove(&Object);
	if (!IsValid(&Object) || !Capture.IsFor(GetData(Target)))
	{
		return false;
	}
	TMap<FName, FESaveRecord>& Records = GetData(Target)->Records;
	const FESaveRecord* Known = Records.Find(Id);
	if (Known && Known->HasSameState(Record))
	{
		return false;
	}
	if (!Known && Target == EESaveTarget::Profile)
	{
		// An object that was only looked at is nothing to save, and nothing that stands against the profile of another machine.
		FESaveRecord Defaults;
		FESaveCapture(*this, *GetData(Target), /*bTells*/ false).Capture(*MakeFresh(Object), Id, bWhole, Defaults);
		if (Defaults.HasSameState(Record))
		{
			return false;
		}
	}
	Records.Add(Id, MoveTemp(Record));
	return true;
}

void UESaveSubsystem::AddObjects(const EESaveTarget Target, const bool bResetAll, FESaveRestore& Restore)
{
	const UESaveGameData* Data = GetData(Target);
	for (const TPair<TObjectPtr<UClass>, TObjectPtr<USaveGame>>& Pair : GetSaveObjects(Target))
	{
		// The save may not know every variable, and the object still has the values of another game.
		ResetState(*Pair.Value, /*bWhole*/ true);
		if (const FESaveRecord* Record = Data->Records.Find(UESaveGameData::GetSaveObjectId(Pair.Key.Get(), Target)))
		{
			Restore.Add(*Pair.Value, *Record, /*bWhole*/ true);
		}
		else
		{
			Restore.AddFresh(*Pair.Value);
		}
	}
	for (const FLiveSaveable& Saveable : LiveSaveables)
	{
		UObject* Object = Saveable.Target == Target ? Saveable.Object.Get() : nullptr;
		const FESaveRecord* Record = Object ? Data->Records.Find(Saveable.Id) : nullptr;
		if (Object && bResetAll)
		{
			ResetState(*Object, /*bWhole*/ false);
		}
		if (Record)
		{
			Restore.Add(*Object, *Record, /*bWhole*/ false);
		}
		else if (Object && bResetAll)
		{
			// Let the object rebuild any runtime state that would otherwise survive the reset.
			Restore.AddFresh(*Object);
		}
	}
}

void UESaveSubsystem::RestoreObjects()
{
	ObjectRestore = MakeShared<FESaveRestore>(*this, *ActiveData);
	AddObjects(EESaveTarget::Slot, /*bResetAll*/ false, *ObjectRestore);
	ObjectRestore->ReadValues();
}

// Registered objects

void UESaveSubsystem::RegisterSaveable(UObject* Object, EESaveTarget Target)
{
	if (!IsValid(Object))
	{
		return;
	}
	if (!Object->GetClass()->ImplementsInterface(UESaveable::StaticClass()))
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("RegisterSaveable: %s does not implement the Saveable interface."), *Object->GetName());
		return;
	}
	const FName Id = GetOwnSaveId(Object);
	if (!IsValid(Object))
	{
		return;  // GetSaveId can run game code
	}
	if (Id.IsNone())
	{
		UE_LOG(LogExtendedSave, Warning, TEXT("RegisterSaveable: %s returns no save id; it is not saved.%s"), *Object->GetName(),
			Object->IsA<USaveGame>() ? TEXT(" A save object needs none: get it with Get Save Object instead of creating it.") : TEXT(""));
		return;
	}

	for (const FLiveSaveable& Live : LiveSaveables)
	{
		// A saved reference carries only the id. Slot and profile registrations share one directory.
		if (Live.Id != Id || !Live.Object.IsValid())
		{
			continue;
		}
		if (Live.Object.Get() != Object)
		{
			UE_LOG(LogExtendedSave, Warning, TEXT("RegisterSaveable: %s is already registered as %s. Give %s a distinct save id."), *Live.Object->GetName(), *Id.ToString(), *Object->GetName());
			return;
		}
		if (Live.Target == Target)
		{
			return;
		}
	}

	ForgetSaveable(Object);
	FLiveSaveable& Saveable = LiveSaveables.AddDefaulted_GetRef();
	Saveable.Id = Id;
	Saveable.Object = Object;
	Saveable.Target = Target;
	const UESaveGameData* Data = GetData(Target);
	if (const FESaveRecord* Record = Data->Records.Find(Id))
	{
		// Registrations between a data-only load and the next world need the same
		// deferred actor-reference pass as save objects requested during that window.
		if (ObjectRestore && !WorldRestore && ObjectRestore->IsFrom(*Data))
		{
			const TSharedPtr<FESaveRestore> Waiting = ObjectRestore;
			Waiting->Add(*Object, *Record, /*bWhole*/ false);
			Waiting->ReadValues();
			Waiting->Notify();
			return;
		}
		FESaveRestore Restore(*this, *Data);
		Restore.Add(*Object, *Record, /*bWhole*/ false);
		Restore.ReadValues();
		Restore.ReadMissing();
		Restore.Notify();
	}
}

void UESaveSubsystem::UnregisterSaveable(UObject* Object)
{
	const FLiveSaveable* Known = LiveSaveables.FindByPredicate([Object](const FLiveSaveable& Saveable) { return Object && Saveable.Object.Get() == Object; });
	const FName Id = Known ? Known->Id : FName();
	if (!Id.IsNone() && !CapturingObjects.Contains(Object))
	{
		const EESaveTarget Target = Known->Target;
		FESaveCapture Capture(*this, *GetData(Target));
		const bool bChanged = CaptureObject(*Object, Id, /*bWhole*/ false, Target, Capture);
		bProfileChanged |= bChanged && Target == EESaveTarget::Profile;
	}
	ForgetSaveable(Object);
}

void UESaveSubsystem::ForgetSaveable(const UObject* Object)
{
	LiveSaveables.RemoveAll([Object](const FLiveSaveable& Saveable) { return !Saveable.Object.IsValid() || Saveable.Object.Get() == Object; });
	++LiveSerial;
}
