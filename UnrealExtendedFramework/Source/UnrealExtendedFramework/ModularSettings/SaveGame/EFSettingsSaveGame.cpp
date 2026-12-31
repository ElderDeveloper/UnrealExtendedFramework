// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsSaveGame.h"

#include "Kismet/GameplayStatics.h"
#include "UnrealExtendedFramework/ModularSettings/Device/EFModularSettingsDeviceRules.h"

UEFSettingsSaveGame* EFSettingsSlots::Load(const FString& SlotName, int32 UserIndex)
{
  return FEFSettingsSlotGuard().Load(SlotName, UserIndex);
}

UEFSettingsSaveGame* FEFSettingsSlotGuard::Load(const FString& SlotName, int32 UserIndex)
{
  if (!UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
  {
    PendingBackup.Reset();
    return nullptr;
  }

  UEFSettingsSaveGame* Loaded = Cast<UEFSettingsSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex));
  AfterLoad(SlotName, UserIndex, Loaded);
  return Loaded;
}

bool FEFSettingsSlotGuard::AfterLoad(const FString& SlotName, int32 UserIndex, const UEFSettingsSaveGame* Loaded)
{
  PendingBackup.Reset();
  if (!Loaded && UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
  {
    PendingBackup = EFSettingsSlots::GetUnreadableSlotName(SlotName);
    if (CanWrite(SlotName, UserIndex))
    {
      UE_LOG(LogEFDeviceSettings, Warning, TEXT("Settings file '%s' cannot be read, so the settings start from their defaults. Kept a copy of it as '%s'."),
        *SlotName, *EFSettingsSlots::GetUnreadableSlotName(SlotName));
      return true;
    }
  }
  return false;
}

bool FEFSettingsSlotGuard::CanWrite(const FString& SlotName, int32 UserIndex)
{
  if (PendingBackup.IsEmpty())
  {
    return true;
  }
#if WITH_DEV_AUTOMATION_TESTS
  if (bFailBackupForTest)
  {
    return false;
  }
#endif
  if (!EFSettingsSlots::Copy(SlotName, PendingBackup, UserIndex))
  {
    UE_LOG(LogEFDeviceSettings, Error, TEXT("Could not back up settings '%s' to '%s'. Saving is blocked until the backup succeeds."),
      *SlotName, *PendingBackup);
    return false;
  }
  PendingBackup.Reset();
  return true;
}

bool EFSettingsSlots::KeepUnreadable(const FString& SlotName, int32 UserIndex)
{
  return FEFSettingsSlotGuard().AfterLoad(SlotName, UserIndex, nullptr);
}

FString EFSettingsSlots::GetUnreadableSlotName(const FString& SlotName)
{
  return SlotName + TEXT("_unreadable");
}

bool EFSettingsSlots::Copy(const FString& FromSlotName, const FString& ToSlotName, int32 UserIndex)
{
  TArray<uint8> Bytes;
  if (!UGameplayStatics::LoadDataFromSlot(Bytes, FromSlotName, UserIndex))
  {
    return false;
  }

  // A partial copy from a previous attempt is not enough to allow a migration.
  TArray<uint8> Kept;
  if (UGameplayStatics::DoesSaveGameExist(ToSlotName, UserIndex)
    && UGameplayStatics::LoadDataFromSlot(Kept, ToSlotName, UserIndex) && Kept == Bytes)
  {
    return true;
  }
  Kept.Reset();
  return UGameplayStatics::SaveDataToSlot(Bytes, ToSlotName, UserIndex)
    && UGameplayStatics::LoadDataFromSlot(Kept, ToSlotName, UserIndex) && Kept == Bytes;
}
