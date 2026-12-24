// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EAnimStudioLayout.generated.h"

/**
 * One undoable move on the state graph. Positions are a user preference and live in the project's
 * per-user ini, which transactions do not cover. This object carries them through undo and redo.
 */
UCLASS()
class UEAnimBoardLayout : public UObject
{
	GENERATED_BODY()
public:
	static void Move(const FString& Section, const TMap<FString,FVector2D>& Before, const TMap<FString,FVector2D>& After, const FText& Reason);
	virtual void PostEditUndo() override;
private:
	void Store() const;
	UPROPERTY() FString Section;
	UPROPERTY() TMap<FString,FVector2D> Nodes;
};
