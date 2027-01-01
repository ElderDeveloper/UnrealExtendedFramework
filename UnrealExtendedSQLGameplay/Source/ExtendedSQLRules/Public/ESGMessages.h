// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFFoundationVersion.h"
#include "NativeGameplayTags.h"
#include "ESGMessages.generated.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
namespace ESGMessages
{
	EXTENDEDSQLRULES_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(DialogueChanged);
	EXTENDEDSQLRULES_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(QuestChanged);
	EXTENDEDSQLRULES_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(RewardCommitted);
	EXTENDEDSQLRULES_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(InventoryChanged);
}
#endif

/** One notification per category and committed scope revision. Contains no receipt or event body. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGCommitMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "SQL Gameplay") FString ProfileId;
	UPROPERTY(BlueprintReadOnly, Category = "SQL Gameplay") FString Scope;
	UPROPERTY(BlueprintReadOnly, Category = "SQL Gameplay") int64 Revision = 0;
};
