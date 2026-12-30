// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveLibrary.h"

#include "ESaveSubsystem.h"

TArray<FESaveSlotInfo> UESaveLibrary::GetSaveSlots(const UObject* WorldContextObject)
{
	const UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save ? Save->GetSlots() : TArray<FESaveSlotInfo>();
}

bool UESaveLibrary::DoesSaveSlotExist(const UObject* WorldContextObject, const FString& SlotName)
{
	const UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save && Save->DoesSlotExist(SlotName);
}

bool UESaveLibrary::IsSaveFromNewerVersion(const FESaveSlotInfo& Slot)
{
	return UESaveSubsystem::IsFromNewerVersion(Slot);
}

bool UESaveLibrary::DeleteSaveSlot(const UObject* WorldContextObject, const FString& SlotName)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save && Save->DeleteSlot(SlotName);
}

void UESaveLibrary::StartNewSaveGame(const UObject* WorldContextObject)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->StartNewGame();
	}
}

bool UESaveLibrary::StartNewSaveGameInLevel(const UObject* WorldContextObject, TSoftObjectPtr<UWorld> Level)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save && Save->StartNewGameInLevel(Level);
}

void UESaveLibrary::RequestSave(const UObject* WorldContextObject, float WithinSeconds)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->RequestSave(WithinSeconds);
	}
}

bool UESaveLibrary::SaveGameNow(const UObject* WorldContextObject, const FString& SlotName)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save && Save->SaveNow(SlotName).IsSuccess();
}

void UESaveLibrary::SetSavingBlocked(const UObject* WorldContextObject, FName Reason, bool bBlocked)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->SetSavingBlocked(Reason, bBlocked);
	}
}

USaveGame* UESaveLibrary::GetSaveObject(const UObject* WorldContextObject, TSubclassOf<USaveGame> Class)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save ? Save->GetSaveObject(Class, EESaveTarget::Slot) : nullptr;
}

USaveGame* UESaveLibrary::GetProfileObject(const UObject* WorldContextObject, TSubclassOf<USaveGame> Class)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save ? Save->GetSaveObject(Class, EESaveTarget::Profile) : nullptr;
}

void UESaveLibrary::RequestProfileSave(const UObject* WorldContextObject, float WithinSeconds)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->RequestProfileSave(WithinSeconds);
	}
}

FESaveReference UESaveLibrary::MakeSaveReference(const UObject* WorldContextObject, const UObject* Object)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save ? Save->MakeReference(Object) : FESaveReference();
}

UObject* UESaveLibrary::FindReferencedObject(const UObject* WorldContextObject, const FESaveReference& Reference, TSubclassOf<UObject> Class)
{
	UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save ? Save->FindReferenced(Reference, Class) : nullptr;
}

void UESaveLibrary::RequestAutosave(const UObject* WorldContextObject)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->RequestAutosave();
	}
}

void UESaveLibrary::SetAutosaveBlocked(const UObject* WorldContextObject, FName Reason, bool bBlocked)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->SetAutosaveBlocked(Reason, bBlocked);
	}
}

void UESaveLibrary::RegisterSaveable(const UObject* WorldContextObject, UObject* Object, EESaveTarget Target)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->RegisterSaveable(Object, Target);
	}
}

bool UESaveLibrary::IsSteamSaveEnabled(const UObject* WorldContextObject)
{
	const UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save && Save->IsSteamSaveEnabled();
}

void UESaveLibrary::SetSteamSaveEnabled(const UObject* WorldContextObject, bool bEnabled)
{
	if (UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject))
	{
		Save->SetSteamSaveEnabled(bEnabled);
	}
}

EESaveSteamState UESaveLibrary::GetSteamSaveState(const UObject* WorldContextObject)
{
	const UESaveSubsystem* Save = UESaveSubsystem::Get(WorldContextObject);
	return Save ? Save->GetSteamState() : EESaveSteamState::Off;
}
