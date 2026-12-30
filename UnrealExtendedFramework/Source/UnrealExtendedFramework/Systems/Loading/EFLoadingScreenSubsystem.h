// Copyright Moon Punch Games. All Rights Reserved.

// EFLoadingScreenSubsystem.h — Async loading screen owner (GameInstanceSubsystem)
#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "Assets/EFAssetLoadTypes.h"
#include "Async/EFPendingCalls.h"
#include "Delegates/Delegate.h"
#include "Engine/StreamableManager.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"
#include "UObject/StrongObjectPtr.h"
#include "EFLoadingScreenSubsystem.generated.h"

class SWidget;
class SEFLoadingScreenWidget;
class UEFAssetLoadSubsystem;
class UMaterialInterface;
class UTexture2D;
class UWorld;
struct FWorldContext;

DECLARE_LOG_CATEGORY_EXTERN(LogEFLoadingScreen, Log, All);

/**
 * Answers "may the loading screen come down yet?" for one game system. Return false to keep it up.
 * Asked on every readiness poll, so keep it cheap and side-effect free.
 */
DECLARE_DELEGATE_RetVal_OneParam(bool, FEFLoadingScreenReadinessQuery, const UWorld* /*World*/);

/**
 * Shared owner for the Extended Framework async loading screen.
 *
 * ShowLoadingScreen() puts the same Slate surface up twice: through MoviePlayer, which covers the
 * blocking map load, and as a game-viewport overlay, which covers everything after it. That split
 * exists because MoviePlayer stops at map load while the world is usually still streaming in.
 *
 * Hiding is driven by world readiness rather than by the map finishing: after PostLoadMap a poll
 * waits until the world is READY — actors initialized, every streaming level that should be loaded
 * and visible is so, World Partition streaming complete, no holds outstanding and every registered
 * readiness query answering true — then an optional settle delay. The poll runs on the core
 * ticker with real time, so a paused world can neither stall it nor stop its timeout.
 *
 * Map travel is automatic: the subsystem binds PreLoadMap / PostLoadMap for ITS OWN game instance
 * (other PIE instances are ignored) and raises the screen on every travel unless
 * bShowAutomaticallyOnMapTravel is off. A manual flow can still do:
 *
 *     Subsystem->ShowLoadingScreen();                          // before travelling
 *     // ... wait GetMapTravelDelay() so the screen is actually up ...
 *     World->ServerTravel(...) / UGameplayStatics::OpenLevel(...);
 *
 * Two ways a game extends the readiness gate:
 *
 *  - HOLDS cover work that has no map load of its own, e.g. streaming a sub-level set inside one
 *    persistent world. RequestLoadingScreenHold() raises the viewport overlay if nothing is up and
 *    keeps it up. WorldReadinessMaxWaitTime bounds a visible hold even before the last release.
 *    Releasing the last hold starts a fresh readiness wait, as does completing a map load.
 *    Holds added during a readiness wait share its deadline. A timeout discards and logs all holds.
 *
 *  - QUERIES let a system veto the hide without owning a hold: RegisterReadinessQuery() adds a
 *    delegate that is asked when the other gates have passed. Useful for "my replicated state
 *    has not arrived yet" style conditions where the system does not know when it started waiting.
 *
 * HideLoadingScreen() is only needed for a boot/main-menu flow that never travels, or to abort.
 */
UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFLoadingScreenSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Prepare a transition, leaving travel to the caller. NAME_None monitors the current world. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Transitions")
	int64 BeginLoadingTransition(FName TargetMap, UEFLoadingTransitionProfile* Profile = nullptr);

	/** Standalone only. After required assets and the travel delay, hand the level to OpenLevel. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Transitions")
	int64 OpenLoadingLevel(FName TargetMap, UEFLoadingTransitionProfile* Profile = nullptr);

	/** Manual hand-off when seamless travel supplies no map delegates. Checks the current map. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Transitions")
	bool CompleteLoadingTravel(int64 TransitionId);

	/** Stops only this transition's wait and presentation. Never reverses an engine travel. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Transitions")
	bool CancelLoadingTransition(int64 TransitionId);

	/** Returns zero if this callback belongs to an obsolete transition. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Transitions")
	int32 RequestTransitionHold(int64 TransitionId, FName Reason);

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Loading|Transitions")
	FEFLoadingTransition GetActiveLoadingTransition() const;

	/** Searches the active record and the last 16 completed records of this game instance. */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Loading|Transitions")
	bool FindLoadingTransition(int64 TransitionId, FEFLoadingTransition& Transition) const;

	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Loading|Transitions")
	FEFLoadingTransitionEvent OnLoadingPhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "Extended Framework|Loading|Transitions")
	FEFLoadingTransitionEvent OnLoadingTransitionFinished;

	FEFLoadingTransitionNativeEvent OnLoadingPhaseChangedNative;
	FEFLoadingTransitionNativeEvent OnLoadingTransitionFinishedNative;

	using FLoadingCallback = TFunction<void(const FEFResult&, const FEFLoadingTransition&)>;
	/** May answer synchronously, including unknown or evicted IDs. The returned ID is for this listener only. */
	int64 WaitForLoadingTransition(int64 TransitionId, FLoadingCallback Callback, bool bPreparationOnly = false);
	bool CancelLoadingWait(int64 CallId);

	/**
	 * Raises the loading screen. Safe to call while it is already up: a screen that came up as a
	 * viewport overlay (a hold, or the previous travel's readiness wait still running) gets its
	 * MoviePlayer half prepared here, so a back-to-back travel is still covered during the block.
	 * Returns false only when neither MoviePlayer nor a viewport could take it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading")
	bool ShowLoadingScreen();

	/** Takes the screen down at once. Does not touch holds — an explicit hide is an abort. */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading")
	void HideLoadingScreen();

	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading")
	void HideAllLoadingScreens();

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Loading")
	bool IsLoadingScreenVisible() const;

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Loading|Travel")
	float GetMapTravelDelay() const;

	/**
	 * Keeps the loading screen up until the matching ReleaseLoadingScreenHold(), raising the
	 * viewport overlay first if nothing is showing. Reason is only for the log. Returns the hold id.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Holds")
	int32 RequestLoadingScreenHold(FName Reason);

	/**
	 * Releases one hold. When it was the last one and no map load is in flight, the readiness
	 * wait starts on the current world and the screen hides once that passes. Unknown ids are
	 * ignored, so releasing after a timeout already discarded the hold is harmless.
	 */
	UFUNCTION(BlueprintCallable, Category = "Extended Framework|Loading|Holds")
	void ReleaseLoadingScreenHold(int32 HoldId);

	UFUNCTION(BlueprintPure, Category = "Extended Framework|Loading|Holds")
	bool HasLoadingScreenHolds() const { return ActiveHolds.Num() > 0; }

	/** Adds a veto checked after actors, holds and streaming. Unregister before the owner dies. */
	FDelegateHandle RegisterReadinessQuery(FEFLoadingScreenReadinessQuery Query);
	FDelegateHandle RegisterReadinessQuery(FEFLoadingScreenReadinessQuery Query, FName QueryName);
	void UnregisterReadinessQuery(FDelegateHandle Handle);

	/** Optional game-owned presentation. The bool selects the blocking MoviePlayer surface. */
	using FWidgetFactory = TFunction<TSharedPtr<SWidget>(UTexture2D*, const FText&, bool)>;
	void SetWidgetFactory(FWidgetFactory Factory)
	{
		if (Factory) WidgetFactory = MakeShared<FWidgetFactory>(MoveTemp(Factory));
		else WidgetFactory.Reset();
	}

	/**
	 * True when the given world has finished initializing actors and streaming (level streaming and
	 * World Partition), no hold is outstanding and every readiness query agrees. Exposed so a boot
	 * flow that never travels can run the same readiness test.
	 */
	UFUNCTION(BlueprintPure, Category = "Extended Framework|Loading")
	bool IsWorldReadyToHideLoadingScreen(UWorld* World) const;

private:
	friend class FEFLoadingScreenWaitTest;
	friend class FEFLoadingScreenTravelFailureTest;
	friend class FEFLoadingTransitionTest;
	friend class FEFLoadingProfileTest;
	friend class FEFLoadingTrackedAssetsTest;

	int64 StartTransition(FName TargetMap, UEFLoadingTransitionProfile* Profile, bool bOpenLevel);
	void StartImplicitTransition();
	void PrepareTransitionAssets(int64 Id);
	void StartTrackedGroup(int64 Id, const TArray<FSoftObjectPath>& Paths, bool bRequired);
	void RequiredAssetsLoaded(int64 Id, const FEFAssetBatchResult* Batch = nullptr);
	void SetPhase(EEFLoadingPhase Phase);
	void SetReadiness(bool bReady, TArray<FString> Blockers, TArray<FEFLoadingQueryCheck> Checks);
	void FinishTransition(const FEFResult& Result, bool bKeepHolds = false);
	void CompleteWaiters(const FEFLoadingTransition& Snapshot, bool bPreparationOnly);
	bool PollPreparation(double Now);
	void StopPresentation();
	bool CanPresent() const;
	bool IsFastPresentation() const { return ActiveProfile && ActiveProfile->UsesResidentVisuals(); }
	bool IsCurrent(int64 Id) const { return Id > 0 && ActiveTransition.TransitionId == Id; }
	static bool MatchesMap(const FString& Expected, const FString& Actual);
	static FString MapPackage(FString Map);
	static constexpr int32 HistorySize = 16;

	UPROPERTY(Transient)
	TObjectPtr<UEFLoadingTransitionProfile> ActiveProfile;
	FEFLoadingTransition ActiveTransition;
	TArray<FEFLoadingTransition> History;
	int64 LastTransitionId = 0;
	bool bShuttingDown = false;
	bool bExplicitTransition = false;
	bool bOpenWhenPrepared = false;
	bool bOpenDispatched = false;
	int64 HandlingPostLoadId = 0;
	FString DetachedOpenTarget;
	double PreparedAtSeconds = 0.0;
	double MapStartedAtSeconds = -1.0;
	TArray<FSoftObjectPath> RequiredPaths;
	TSharedPtr<FStreamableHandle> RequiredHandle;
	TSharedPtr<FStreamableHandle> VisualHandle;
	struct FTrackedAssetGroup
	{
		TWeakObjectPtr<UEFAssetLoadSubsystem> Loader;
		FEFAssetRequestId Request;
		FEFAssetLease Lease;
		void Retire() const;
	};
	FTrackedAssetGroup TrackedRequired;
	FTrackedAssetGroup TrackedVisuals;
	struct FWaiter
	{
		int64 TransitionId;
		bool bPreparationOnly;
	};
	TMap<int64, FWaiter> Waiters;
	TEFPendingCalls<const FEFResult&, const FEFLoadingTransition&> PendingCalls;

	/**
	 * Starts loading the configured background images, tip font and layer materials, so the first loading
	 * screen (often the MoviePlayer one, drawn while the game thread is blocked) does not load them there.
	 */
	void PreloadLoadingScreenAssets();
	/** Picks the texture, tip and layer materials once per loading session, so every widget in the session matches. */
	void PrepareLoadingSession();
	TSharedRef<SWidget> CreateLoadingScreenWidget(bool bForMoviePlayer=false);
	TWeakPtr<SEFLoadingScreenWidget> DefaultViewportWidget;
	/** Keep a factory alive if it replaces itself while constructing a widget. */
	TSharedPtr<FWidgetFactory> WidgetFactory;
	bool bCallingWidgetFactory = false;
	UTexture2D* ResolveLoadingScreenTexture() const;
	FText ResolveLoadingTip() const;
	/** Loads one material per UEFLoadingScreenSettings::MaterialLayers row into ActiveLayerMaterials, null where a row has none. */
	void ResolveMaterialLayers();
	/**
	 * Forces the textures a layer material samples to full resolution before the blocking load, where
	 * nothing streams them in. In an editor build it first waits for any of them that is still compiling.
	 */
	static void MakeMaterialTexturesResident(UMaterialInterface* Material);
	bool ShowViewportLoadingScreen();
	/** Hands MoviePlayer the widget for the next blocking load. False when MoviePlayer is unavailable. */
	bool SetupMoviePlayerLoadingScreen();
	void StopMoviePlayerLoadingScreen();
	void RemoveViewportLoadingScreen(const TSharedPtr<SWidget>& Widget);
	void HandlePreLoadMap(const FWorldContext& WorldContext, const FString& MapName);
	void HandlePostLoadMap(UWorld* LoadedWorld);
	void HandleScopedTravelFailure(UWorld* FailedWorld);
	bool IsOnlyGameInstance() const;
	void AbortPendingTravel();
	enum class EWaitPhase : uint8 { Idle, Holds, World, Preparation };

	void EnsureHoldWait();
	/** Switches from the hold deadline to the world's own readiness and settle delay. */
	void BeginWorldReadinessWait(UWorld* World);
	void StartPolling(EWaitPhase Phase);
	bool TickWait(float DeltaTime);
	bool PollWait(double Now);
	void ClearPolling();
	/** Supply Blockers for diagnostics so logging never invokes a readiness delegate again. */
	bool CheckWorldReadiness(const UWorld* World, TArray<FString>* Blockers, TArray<FEFLoadingQueryCheck>* Checks = nullptr) const;
	void AppendHoldReasons(TArray<FString>& Blockers) const;
	/** Level streaming + World Partition part of the readiness test, without holds or queries. */
	bool IsWorldStreamingSettled(const UWorld* World) const;

	TSharedPtr<SWidget> ViewportLoadingScreenWidget;
	/** Keeps the preloaded background images and tip font in memory for the game instance's lifetime. */
	TSharedPtr<FStreamableHandle> LoadingScreenAssetsHandle;
	TStrongObjectPtr<UTexture2D> ActiveBackgroundTexture;
	bool bBackgroundResolved = false;
	FText ActiveLoadingTip;
	bool bLoadingTipResolved = false;
	/** Same order as the settings rows. Held here so the map load's garbage collection cannot take them mid-screen. */
	TArray<TStrongObjectPtr<UMaterialInterface>> ActiveLayerMaterials;
	bool bMaterialLayersResolved = false;

	TWeakObjectPtr<UWorld> PendingLoadedWorld;
	EWaitPhase WaitPhase = EWaitPhase::Idle;
	/** Invalidates a readiness result if a callback replaced the wait while it was running. */
	uint64 WaitGeneration = 0;
	FTSTicker::FDelegateHandle WaitTickerHandle;
	double WaitStartedAtSeconds = 0.0;
	double WorldReadySinceSeconds = -1.0;

	FDelegateHandle PreLoadMapHandle;
	FDelegateHandle PostLoadMapHandle;
	FDelegateHandle TravelFailureHandle;
	FDelegateHandle NetworkFailureHandle;
	bool bLoadingScreenRequested = false;
	bool bUsingMoviePlayerLoadingScreen = false;
	/** Set by this instance's own PreLoadMap; the next PostLoadMap is only handled while it is set. */
	bool bAwaitingPostLoadMap = false;
	/** Another client's failure can be followed by a global null PostLoadMap after its world disappears. */
	bool bOtherInstanceFailedDuringTravel = false;

	TMap<int32, FName> ActiveHolds;
	TMap<int32, int64> HoldOwners;
	int32 NextHoldId = 1;
	TArray<FEFLoadingScreenReadinessQuery> ReadinessQueries;
	TMap<FDelegateHandle, FName> QueryNames;
};
