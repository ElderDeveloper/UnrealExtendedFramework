// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "GameplayTagContainer.h"
#include "Result/EFResult.h"
#include "EFBBlueprintTestHelper.generated.h"

UENUM(BlueprintType)
enum class EEFBTestBlueprintRarity : uint8
{
	Common,
	Rare,
	Legendary
};

USTRUCT(BlueprintType)
struct FEFBTestBlueprintProfile
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	FString PlayerName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	int64 Gold = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	double Rating = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	bool bPremium = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	EEFBTestBlueprintRarity Rarity = EEFBTestBlueprintRarity::Common;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	FDateTime LastLoginUtc;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	FGameplayTag ClassTag;
};

UCLASS()
class UEFBTestBlueprintReceiver : public UObject
{
	GENERATED_BODY()

public:
	int32 SuccessCount = 0;
	int32 FailureCount = 0;
	int32 ProgressCount = 0;
	int32 ListenerUpdateCount = 0;
	FEFResult LastResult;
	FEFBError LastError;
	FEFBUser LastUser;
	FEFBDocument LastDocument;
	FEFBDatabaseSnapshot LastDbSnap;
	FString LastString;

	UFUNCTION()
	void HandleSimpleSuccess() { ++SuccessCount; }

	UFUNCTION()
	void HandleUserSuccess(const FEFBUser& User) { ++SuccessCount; LastUser = User; }

	UFUNCTION()
	void HandleDocumentSuccess(const FEFBDocument& Doc) { ++SuccessCount; LastDocument = Doc; }

	UFUNCTION()
	void HandleStringSuccess(const FString& Val) { ++SuccessCount; LastString = Val; }

	UFUNCTION()
	void HandleFailure(const FEFResult& Result, const FEFBError& Error) { ++FailureCount; LastResult = Result; LastError = Error; }

	UFUNCTION()
	void HandleProgress(const FEFBTransferProgress& Progress) { ++ProgressCount; }

	UFUNCTION()
	void HandleAuthUpdated(const FEFBUser& User, bool bSignedIn, EEFBAuthStateReason Reason) { ++ListenerUpdateCount; LastUser = User; }

	UFUNCTION()
	void HandleDbUpdated(const FEFBDatabaseSnapshot& Snap) { ++ListenerUpdateCount; LastDbSnap = Snap; }

	UFUNCTION()
	void HandleMessageUpdated(const FEFBRemoteMessage& Msg) { ++ListenerUpdateCount; }

	UFUNCTION()
	void HandleConfigUpdated(const TArray<FString>& Keys) { ++ListenerUpdateCount; LastString = FString::Join(Keys, TEXT(",")); }
};
