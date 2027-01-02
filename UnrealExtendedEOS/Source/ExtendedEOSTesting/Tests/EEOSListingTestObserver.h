// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Shared/EEOSTypes.h"
#include "UObject/Object.h"
#include "EEOSListingTestObserver.generated.h"

/** Counts what the services answer to a request for a list. */
UCLASS(Transient)
class UEEOSListingTestObserver : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION() void Listed(bool bSuccess, const TArray<FString>& FileNames) { bSuccess ? ++Successes : ++Failures; }
	UFUNCTION() void FriendsRead(bool bSuccess, const TArray<FEEOSFriendInfo>& Friends) { bSuccess ? ++Successes : ++Failures; }
	int32 Successes = 0;
	int32 Failures = 0;
};
