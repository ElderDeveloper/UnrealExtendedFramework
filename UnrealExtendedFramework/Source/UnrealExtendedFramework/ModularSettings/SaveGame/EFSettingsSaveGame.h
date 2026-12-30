// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "GameplayTagContainer.h"
#include "EFSettingsSaveGame.generated.h"

/** One device family's device-scoped values (graphics, display) that differ from that family's defaults. */
USTRUCT()
struct UNREALEXTENDEDFRAMEWORK_API FEFDeviceScopedValues
{
  GENERATED_BODY()

  UPROPERTY(VisibleAnywhere, Category = "Settings")
  TMap<FGameplayTag, FString> Values;
};

/**
 * SaveGame object to store all modular settings.
 * We store values as strings mapped to GameplayTags for maximum flexibility.
 *
 * Version 1 (DevilofthePlague2026 and DOP before device rules): StoredSettings held every local
 * setting's value. Version 2: only values that differ from the default are stored, user-scoped ones in
 * StoredSettings and device-scoped ones per device family in DeviceScopedSettings, so a player who never
 * touched a setting follows the device default, including after a patch changes it.
 */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFSettingsSaveGame : public USaveGame {
  GENERATED_BODY()

public:
  static constexpr int32 SparseSaveVersion = 2;

  // Save format version for migration. The default stays 1 on purpose: tagged serialization leaves out a
  // value equal to the default, so a version 1 file has no SaveVersion at all, and a default of 2 would
  // read such a file as version 2. Writers set SparseSaveVersion explicitly.
  UPROPERTY(VisibleAnywhere, Category = "Settings")
  int32 SaveVersion = 1;

  // Map of Setting Tag -> Value as String (for local subsystem settings). From version 2, user-scoped
  // settings only, and only values that differ from the default.
  UPROPERTY(VisibleAnywhere, Category = "Settings")
  TMap<FGameplayTag, FString> StoredSettings;

  // Version 2: device family -> device-scoped values that differ from that family's defaults. Every
  // family read from disk is written back, so a Steam Deck saving does not erase a PC's graphics from a
  // cloud-synced file.
  UPROPERTY(VisibleAnywhere, Category = "Settings")
  TMap<FString, FEFDeviceScopedValues> DeviceScopedSettings;

  // Map of Setting Tag -> Value as String (for player component settings)
  UPROPERTY(VisibleAnywhere, Category = "Settings")
  TMap<FGameplayTag, FString> PlayerSettings;
};

/**
 * Reads the settings files without losing one.
 *
 * A file that is there but cannot be read (cut short by a crash or a full disk, damaged by a cloud sync) counts as
 * no file, and the next save would replace it with the defaults. It is copied to "<slot>_unreadable" first, so the
 * player's choices can still be recovered from it.
 */
namespace EFSettingsSlots
{
  /** The settings in a slot. Null when the slot is empty, and when its file cannot be read (which keeps a copy of it). */
  UNREALEXTENDEDFRAMEWORK_API UEFSettingsSaveGame* Load(const FString& SlotName, int32 UserIndex);

  /**
   * For a load that came back with nothing, such as an asynchronous one: keeps a copy when there is a file after all.
   * True when there is one, so the settings start over although the player had saved some.
   */
  UNREALEXTENDEDFRAMEWORK_API bool KeepUnreadable(const FString& SlotName, int32 UserIndex);

  /** The slot an unreadable file is copied to. */
  UNREALEXTENDEDFRAMEWORK_API FString GetUnreadableSlotName(const FString& SlotName);

  /** Copies a file as it is, through the save system, so it works on every platform and a cloud save keeps it too. */
  UNREALEXTENDEDFRAMEWORK_API bool Copy(const FString& FromSlotName, const FString& ToSlotName, int32 UserIndex);
}
