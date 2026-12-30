// Copyright Moon Punch Games. All Rights Reserved.

#include "EFSettingsSaveGame.h"

#include "Kismet/GameplayStatics.h"
#include "UnrealExtendedFramework/ModularSettings/Device/EFModularSettingsDeviceRules.h"

UEFSettingsSaveGame* EFSettingsSlots::Load(const FString& SlotName, int32 UserIndex)
{
  if (!UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
  {
    return nullptr;
  }

  UEFSettingsSaveGame* Loaded = Cast<UEFSettingsSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, UserIndex));
  if (!Loaded)
  {
    KeepUnreadable(SlotName, UserIndex);
  }
  return Loaded;
}

bool EFSettingsSlots::KeepUnreadable(const FString& SlotName, int32 UserIndex)
{
  if (!UGameplayStatics::DoesSaveGameExist(SlotName, UserIndex))
  {
    return false;
  }

  const FString CopyName = GetUnreadableSlotName(SlotName);
  if (Copy(SlotName, CopyName, UserIndex))
  {
    UE_LOG(LogEFDeviceSettings, Warning, TEXT("Settings file '%s' cannot be read, so the settings start from their defaults. Kept a copy of it as '%s'."),
      *SlotName, *CopyName);
  }
  else
  {
    UE_LOG(LogEFDeviceSettings, Error, TEXT("Settings file '%s' cannot be read, and it could not be copied to '%s' either. The next save replaces it."),
      *SlotName, *CopyName);
  }
  return true;
}

FString EFSettingsSlots::GetUnreadableSlotName(const FString& SlotName)
{
  return SlotName + TEXT("_unreadable");
}

bool EFSettingsSlots::Copy(const FString& FromSlotName, const FString& ToSlotName, int32 UserIndex)
{
  TArray<uint8> Bytes;
  return UGameplayStatics::LoadDataFromSlot(Bytes, FromSlotName, UserIndex)
    && UGameplayStatics::SaveDataToSlot(Bytes, ToSlotName, UserIndex);
}
