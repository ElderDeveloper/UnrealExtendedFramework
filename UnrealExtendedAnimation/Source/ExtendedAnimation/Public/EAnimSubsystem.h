// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/EFPendingCalls.h"
#include "Components/ActorComponent.h"
#include "EAnimPlayback.h"
#include "Subsystems/WorldSubsystem.h"
#include "EAnimSubsystem.generated.h"

class UEAnimSurfaceComponent;

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimHandle
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Animation") int64 World = 0;
	UPROPERTY(BlueprintReadOnly, Category="Animation") int32 Slot = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category="Animation") int64 Generation = 0;
	bool operator==(const FEAnimHandle&) const = default;
	bool IsSet() const { return Slot != INDEX_NONE && Generation != 0; }
};

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimToken
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Animation") FEAnimHandle Handle;
	UPROPERTY(BlueprintReadOnly, Category="Animation") int64 Serial = 0;
	bool operator==(const FEAnimToken&) const = default;
};

UENUM(BlueprintType)
enum class EEAnimDriver : uint8 { Component, Program, Batch };

USTRUCT(BlueprintType)
struct EXTENDEDANIMATION_API FEAnimStep
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FEAnimHandle Handle;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double Seconds = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double PresentationSeconds = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double Distance = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") double ExternalTime = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") FName Trigger;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TMap<FName, float> Inputs;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEAnimTerminal, FEAnimToken, Token, FEFResult, Result);
DECLARE_MULTICAST_DELEGATE_TwoParams(FEAnimOnEvent, FEAnimToken, const FEAnimEvent&);
DECLARE_MULTICAST_DELEGATE_TwoParams(FEAnimOnStarted, FEAnimToken, FName);
DECLARE_MULTICAST_DELEGATE_TwoParams(FEAnimOnSeek, FEAnimToken, double);
DECLARE_MULTICAST_DELEGATE_TwoParams(FEAnimOnStep, FEAnimToken, const FEAnimStep&);

UCLASS()
class EXTENDEDANIMATION_API UEAnimSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	using FReply = TFunction<void(const FEFResult&)>;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	UFUNCTION(BlueprintCallable, Category="Extended Animation") FEAnimHandle Acquire(UEAnimMotionProgram* Program, EEAnimDriver Driver, FEFResult& Result);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") FEAnimToken Play(FEAnimHandle Handle, FName State);
	FEAnimToken PlayWithReply(FEAnimHandle Handle, FName State, FReply Callback);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Pause(FEAnimToken Token, bool bPaused);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Seek(FEAnimToken Token, double Seconds);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Submit(FEAnimStep Step);
	/** Supply absolute audio or presentation seconds. Increment LineSerial when replacing a line. */
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool SubmitFace(FEAnimToken Token, FName Head, int64 LineSerial,
		double PresentationSeconds, const TMap<FName,float>& Values, float Confidence = 1.f);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Advance(FEAnimHandle Handle, double Seconds);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") int32 AdvanceBatch(const TArray<FEAnimStep>& Steps);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Stop(FEAnimToken Token);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Release(FEAnimHandle Handle);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool QuerySocket(FEAnimHandle Handle, FName Socket, FTransform& Transform) const;
	void ListHandles(TArray<FEAnimHandle>& Out) const;
	const FEAnimPlayback* Inspect(FEAnimHandle Handle) const;
	bool AdvanceComponent(FEAnimHandle Handle, double Seconds);
	int32 EvaluateBatch(TConstArrayView<FEAnimHandle> Handles, TArray<TArray<FTransform>>& Poses, bool bShare) const;
	FEAnimOnEvent OnEvent;
	FEAnimOnStarted OnStarted;
	FEAnimOnSeek OnSeek;
	FEAnimOnStep OnStep;
	UPROPERTY(BlueprintAssignable, Category="Extended Animation") FEAnimTerminal OnTerminal;
	int64 Preload(TSoftObjectPtr<UEAnimMotionProgram> Asset, FReply Callback);
	bool CancelPreload(int64 Request);
	UEAnimMotionProgram* Loaded(int64 Request) const;
private:
	struct FSlot
	{
		FEAnimHandle Handle;
		FEAnimPlayback Playback;
		EEAnimDriver Driver = EEAnimDriver::Program;
		int64 Serial = 0;
		bool bPaused = false, bStepping = false;
	};
	TArray<TSharedPtr<FSlot>> Slots;
	TArray<int32> FreeSlots;
	int64 WorldId = 0, Generation = 0;
	TEFPendingCalls<const FEFResult&> Replies, Loads;
	TMap<int64, TFunction<void()>> InFlight;
	TMap<int64, TStrongObjectPtr<UEAnimMotionProgram>> Ready;
	TSharedPtr<FSlot> Find(FEAnimHandle Handle) const;
	bool StepSlot(FEAnimStep Step, EEAnimDriver Driver);
	bool Finish(FEAnimToken Token, const FEFResult& Result);
	void NotifyTerminal(FEAnimToken Token, const FEFResult& Result);
	void Dispatch(FEAnimToken Token);
};

UCLASS(ClassGroup=(Animation), meta=(BlueprintSpawnableComponent))
class EXTENDEDANIMATION_API UEAnimPlaybackComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UEAnimPlaybackComponent();
	const FEAnimFabric* GetGarmentState() const { return GarmentState.Get(); }
	/** Optional spheres in rig component space. */
	TArray<FSphere> GarmentColliders;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TObjectPtr<UEAnimMotionProgram> Program;
	/** If no program is set, each take is playable by ID. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TObjectPtr<UEAnimMotionBank> Bank;
	UPROPERTY(BlueprintReadOnly, Category="Animation") FString SurfaceError;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") TObjectPtr<UEAnimSurfaceComponent> Surface;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation") bool bAutoPlay = true;
	UPROPERTY(BlueprintReadOnly, Category="Animation") FEAnimToken Active;
	UFUNCTION(BlueprintCallable, Category="Extended Animation") FEFResult Bind();
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Play(FName State);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Pause(bool bPaused);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Seek(double Seconds);
	UFUNCTION(BlueprintCallable, Category="Extended Animation") bool Stop();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
private:
	TWeakObjectPtr<UEAnimSubsystem> Runtime;
	TFunction<void()> CancelParts;
	TSharedPtr<FEAnimFabric> GarmentState;
	uint64 LastTeleport = 0;
	bool bSurfacePaused = false;
	bool bLoadingParts = false;
	void PrepareSurface(UEAnimMotionBank* Source);
	void Present(bool bReset, double DeltaSeconds = 0);
};
