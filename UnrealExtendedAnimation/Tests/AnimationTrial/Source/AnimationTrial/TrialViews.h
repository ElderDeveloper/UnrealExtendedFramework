// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TrialViews.generated.h"

/** Opt-in packaged rendering probe. Runs after the ordinary trial driver. */
UCLASS()
class ATrialViews final : public AActor
{
	GENERATED_BODY()
public:
	ATrialViews();
	void Start(AActor* Driver, class UEAnimSurfaceComponent* Surface, class UEAnimMotionBank* Source, class UEAnimPart* Body);
	virtual void Tick(float DeltaSeconds) override;
	bool ReadyForTake();

private:
	UPROPERTY() TObjectPtr<class USceneCaptureComponent2D> Capture;
	UPROPERTY() TObjectPtr<class UEAnimSurfaceComponent> Main;
	UPROPERTY() TObjectPtr<class UEAnimSurfaceComponent> Caster;
	UPROPERTY() TObjectPtr<class UEAnimSurfaceComponent> CullCell;
	UPROPERTY() TObjectPtr<class UEAnimMotionBank> Bank;
	UPROPERTY() TObjectPtr<class UEAnimPart> Part;
	UPROPERTY() TObjectPtr<class UEAnimPageSet> Pages;
	UPROPERTY() TArray<TObjectPtr<class UEAnimMotionPage>> Payload;
	TSharedPtr<struct FTrialViewsState> Trial;
};
