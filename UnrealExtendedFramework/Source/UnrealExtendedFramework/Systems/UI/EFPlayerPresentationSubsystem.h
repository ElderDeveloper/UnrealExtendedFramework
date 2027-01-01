// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Systems/Input/EFInputMappingTypes.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "Messages/EFMessageSubsystem.h"
#include "EFPlayerPresentationSubsystem.generated.h"

class SWidget;
class UEFInputMappingComponent;
class UEFLoadingScreenSubsystem;
class UGameViewportClient;
class USoundMix;
class UUserWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEFPlayerRetryEvent, int64, FailedTransitionId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FEFPlayerNoticeEvent, FName, Key, FText, Message, int64, TransitionId);

/** Local-player windows and deferred notices. The project decides what retry means. */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFPlayerPresentationSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	/** Opt in once per local player. Only the first local player drives the shared music mix. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Presentation")
	void ConfigureTransitionUI(bool bOfferRetry, FEFInputMappingSpec ModalInput, USoundMix* MusicDuckMix);

	USoundMix* GetActiveDuckMix() const { return bMixPushed ? DuckMix.Get() : nullptr; }
	bool IsCinematicDuck() const { return bMixPushed && bCinematic; }
	bool IsLoadingDuck() const { return bMixPushed && LoadingId != 0; }

	/** Supply an unattached widget owned by this local player. Returns zero if it cannot be added. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Presentation")
	int64 PushPlayerModal(UUserWidget* Widget);

	/** Only the top window can be dismissed. Stale ids cannot pop a replacement. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Presentation")
	bool PopPlayerModal(int64 WindowId);

	UFUNCTION(BlueprintPure, Category="Extended Framework|Presentation")
	int64 GetTopPlayerModal() const;

	/** UI.Command.Back closes a window. UI.Command.Accept requests a retry on a retry window. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Presentation")
	bool HandlePresentationCommand(FName Command);

	/** Bind OnPlayerNotice first. Higher priority first, FIFO for ties. An id above zero deduplicates the same key for that transition. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Presentation")
	bool QueuePlayerNotice(FName Key, const FText& Message, int32 Priority, int64 TransitionId = 0);

	UFUNCTION(BlueprintCallable, Category="Extended Framework|Presentation")
	void BeginCinematicAudio();

	/** Call from both the cinematic finished and skipped events. Safe to call twice. */
	UFUNCTION(BlueprintCallable, Category="Extended Framework|Presentation")
	void EndCinematicAudio();

	UPROPERTY(BlueprintAssignable, Category="Extended Framework|Presentation")
	FEFPlayerRetryEvent OnRetryRequested;

	/** No usable local viewport, focus or mapping was available for ten seconds after failure. */
	UPROPERTY(BlueprintAssignable, Category="Extended Framework|Presentation")
	FEFPlayerRetryEvent OnRetryUnavailable;

	/** Bind a toast presenter. Delivery waits until the local UI is clear of loading and modals. */
	UPROPERTY(BlueprintAssignable, Category="Extended Framework|Presentation")
	FEFPlayerNoticeEvent OnPlayerNotice;

private:
	friend class FEFPresentationQueueTest;

	struct FWindow
	{
		int64 Id = 0;
		int64 RetryId = 0;
		int32 UserIndex = INDEX_NONE;
		TWeakObjectPtr<UGameViewportClient> Viewport;
		TWeakObjectPtr<UEFInputMappingComponent> Input;
		FEFInputMappingHandle Mapping;
		TWeakPtr<SWidget> PreviousFocus;
		TSharedPtr<SWidget> Layer;
	};
	struct FNotice
	{
		FName Key;
		FText Message;
		int32 Priority = 0;
		int64 TransitionId = 0;
	};
	struct FDelivered
	{
		FName Key;
		int64 TransitionId = 0;
	};

	void BindLoading();
	void ObserveLoading(UEFLoadingScreenSubsystem& Screen);
	void StopObservingLoading();
	void PhaseChanged(const FEFLoadingTransition& Transition);
	void TransitionFinished(const FEFLoadingTransition& Transition);
	void UpdateAudio();
	bool Enqueue(FName Key, const FText& Message, int32 Priority, int64 TransitionId);
	void ScheduleDelivery();
	bool Deliver(float Delta);
	int64 PushLayer(const TSharedRef<SWidget>& Content, int64 RetryId);
	void CloseWindows();
	void DismissObsoleteRetry();
	bool IsLoading() const;

	UPROPERTY(Transient)
	FEFInputMappingSpec ModalMapping;

	UPROPERTY(Transient)
	TObjectPtr<USoundMix> DuckMix;

	TWeakObjectPtr<UEFLoadingScreenSubsystem> Loading;
	FEFMessageListenerHandle LoadingPhases, LoadingFinished;
	TArray<FWindow> Windows;
	TArray<FNotice> Pending;
	TArray<FDelivered> Delivered;
	FTSTicker::FDelegateHandle DeliveryTicker;
	int64 NextWindowId = 1;
	int64 LoadingId = 0;
	int64 PendingRetry = 0;
	int64 LastFinishedId = 0;
	bool bRetryEnabled = false;
	bool bCinematic = false;
	bool bMixPushed = false;
	double RetryDeadline = 0;
	bool bCloseRequested = false;
	bool bMutating = false;
	bool bClosing = false;
};
