// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "AnimationTrialMode.generated.h"

UCLASS()
class AAnimationTrialMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AAnimationTrialMode();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
private:
	UPROPERTY() TObjectPtr<class UEAnimSurfaceComponent> Surface;
	UPROPERTY() TObjectPtr<class ACameraActor> Camera;
	UPROPERTY() TObjectPtr<class ATrialViews> ViewProbe;
	UPROPERTY() TObjectPtr<class UEAnimPhysics> Physics;
	UPROPERTY() TObjectPtr<class UEAnimMotionProgram> PhysicsProgram;
	double Elapsed = 0;
	FString CollisionTrace;
	bool StartElbow(class UEAnimMotionBank* Bank);
	void StepElbow(double Delta);
	TSharedPtr<struct FTrialStairs> StairTrial;
	bool StartStairs();
	void StepStairs(double Delta);
	UFUNCTION()
	void StairContact(class UPrimitiveComponent* Body,AActor* Other,UPrimitiveComponent* OtherBody,
		FVector NormalImpulse,const FHitResult& Hit);
	TSharedPtr<class FTrialCrowd> ProviderCrowd;
	TSharedPtr<struct FTrialSelector> Selector;
	TSharedPtr<struct FTrialStress> Stress;
	bool bTrialViews = false, bTiming = false, bForceMiss = false, bTexture = false;
	int32 Frame = 0;
	int32 Population = 1;
	UPROPERTY() TObjectPtr<class UStaticMesh> FloorMesh;
	TArray<double> Timings, Game, Render, GPU;
	uint64 HighWater = 0;
	int32 Consecutive = 0, Worst = 0;
	double Recovery = 0, Longest = 0;
	int32 AttackPercent = -1;
	int32 JointCount = 0, VertexCount = 0, TriangleCount = 0;
	bool bUnique = false, bDirect = false, bMeasure = false, bSmoke = false;
	uint32 CommandHash = 24017;
	FString FrameCSV, TakeCSV;
	TSharedPtr<class FTrialRaster, ESPMode::ThreadSafe> Raster;
	TSharedPtr<class FTrialLitView, ESPMode::ThreadSafe> LitView;
	int32 TakePreparationTicks = 0;
	UPROPERTY() TObjectPtr<class USkeletalMeshComponent> Native;
	UPROPERTY() TObjectPtr<class UAnimSequence> Loop;
	UPROPERTY() TObjectPtr<class UAnimSequence> ReachClip;
	UPROPERTY() TObjectPtr<class UEAnimMotionBank> TakeBank;
	bool StartTake(UEAnimMotionBank* Bank, bool bNative);
	bool StepTake(const FVector& Eye);
	TArray<double> Submission;
	int32 PeakPalettes = 0, PeakUpload = 0, PeakContacts = 0, PeakLayers = 0, PeakShapes = 0;
};
