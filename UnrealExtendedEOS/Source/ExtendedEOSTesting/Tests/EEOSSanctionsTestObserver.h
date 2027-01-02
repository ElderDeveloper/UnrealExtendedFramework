// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Shared/EEOSTypes.h"
#include "UObject/Object.h"
#include "EEOSSanctionsTestObserver.generated.h"

/** Records what UEEOSSanctionsSubsystem answers. */
UCLASS()
class UEEOSSanctionsTestObserver : public UObject
{
	GENERATED_BODY()
public:
	TArray<FEEOSSanctionCheck> Checks;
	TArray<FString> QueriedPlayers;
	TArray<FEEOSSanction> LastQueried;
	bool bLastQueriedSuccess = false;
	UFUNCTION() void Completed(const FEEOSSanctionCheck& Check) { Checks.Add(Check); }
	UFUNCTION() void Queried(bool bSuccess, const FString& TargetUserId, const TArray<FEEOSSanction>& Sanctions)
	{ QueriedPlayers.Add(TargetUserId); LastQueried = Sanctions; bLastQueriedSuccess = bSuccess; }
};
