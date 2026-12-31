// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace EFPlayerSettingsStorage
{
  inline bool UsesLegacySlot(int32 User) { return User == 0; }

  inline FString Slot(int32 User, const FString& PrimarySlot)
  {
    // File backends can ignore UserIndex. Positional suffixes such as "_2" don't identify
    // the player who wrote them, so leave those files untouched.
    if (User < 0 || PrimarySlot.IsEmpty()) return {};
    if (UsesLegacySlot(User)) return PrimarySlot;
    return FString::Printf(TEXT("%s_User_%d"), *PrimarySlot, User);
  }

  inline bool CanAccess(int32 LoadedUser, int32 CurrentUser, bool bReadable)
  {
    return bReadable && LoadedUser >= 0 && LoadedUser == CurrentUser;
  }
}
