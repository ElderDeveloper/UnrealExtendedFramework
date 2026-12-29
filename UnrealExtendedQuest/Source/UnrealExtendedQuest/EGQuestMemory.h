// Copyright Csaba Molnar, Daniel Butum. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

#include "EGQuestMemory.generated.h"


/**
 * The nodes one quest context has entered.
 *
 * The component copies these GUIDs into the track checkpoint when saving an active run.
 */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDQUEST_API FEGQuestHistory
{
	GENERATED_USTRUCT_BODY()
public:
	FEGQuestHistory() {}

	void Add(const FGuid& NodeGUID);

public:
	// Set of already visited node GUIDs
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|History")
	TSet<FGuid> VisitedNodeGUIDs;
};
