// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "ESQLSubsystem.generated.h"

/** Shared by Extended.SQL.Ready and Extended.SQL.Closed. Query the subsystem for the current session. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLSessionEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Extended SQL")
	FString ProfileId;
};

/** Explicit game-instance ownership. Map changes keep sessions, PIE copies use separate worlds. */
UCLASS(BlueprintType)
class EXTENDEDSQL_API UESQLSubsystem final : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	/** A backend is registered for memory worlds and read-only catalogs. Open still validates each profile and image. */
	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(DisplayName="Supports SQL Memory Sessions"))
	static bool SupportsSQLMemorySessions();
	/** Native database and slot backend available. Individual paths may still be inaccessible. */
	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(DisplayName="Supports SQL Native Files"))
	static bool SupportsSQLNativeFiles();
	FESQLResult OpenSession(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out);
	/** Trusted UFS files only. Install all bundled contracts before announcing session readiness. */
	FESQLResult OpenMemoryProfile(const FString& ProfileId);
	struct FContractSource { FString Sql, Json; };
	/** Read one published generation without a game instance. Standalone editors can customize the
	 *  memory profile before FESQLSession::Open, then load the returned contracts before use. */
	static FESQLResult ReadMemoryBundle(const FString& ProfileId, FESQLProfile& Out, TArray<FContractSource>& Contracts);
	/** Synchronously inspect resident data and configure the candidate before Ready.
	 * Do not submit work, retain the session or call back into the subsystem here. */
	using FBundleCheck = FESQLResult (*)(FESQLSession&);
	FESQLResult OpenCheckedBundle(const FString& ProfileId, const FString& SlotId, bool bCreateIfMissing,
		FBundleCheck CheckBundle, TConstArrayView<FESQLRelease> History = {});
	/** Release plan that OpenCheckedBundle uses for a staged profile. Pass the same History. */
	static FESQLResult ReadBundlePlan(const FString& ProfileId, FESQLWorldPlan& Out, TConstArrayView<FESQLRelease> History = {});
	/** Open the selected managed world. Only initialize with world.sql and seed.sql when the slot is absent. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(DisplayName="Open SQL Durable Profile"))
	bool OpenDurableProfile(const FString& ProfileId, const FString& SlotId, FString& Error, bool bCreateIfMissing = true);
	/** Absolute slot path including any PIE suffix. Empty for invalid IDs or an unresolved PIE context. */
	UFUNCTION(BlueprintPure, Category="Extended SQL", meta=(DisplayName="Get SQL Durable Profile Path"))
	FString GetDurableProfilePath(const FString& ProfileId, const FString& SlotId) const;
	/** Read the original version-1 world and seed exactly as used by the durable opener. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(DisplayName="Load SQL Bundle Release"))
	bool LoadBundleRelease(const FString& ProfileId, FESQLRelease& Release, FString& Error) const;
	/** Drain and close the profile in this game instance. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL", meta=(DisplayName="Close SQL Profile"))
	bool CloseProfile(const FString& ProfileId, FString& Error);
	/** Validate another existing durable bundle slot privately, then flush and replace the active session. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL")
	bool SwitchSQLSave(const FString& ProfileId, const FString& SlotId, FString& Error);
	/** Capture these once per new managed request. Keep the original values when retrying. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Writes", meta=(WorldContext="WorldContextObject"))
	static bool GetSQLReceiptScope(UObject* WorldContextObject, const FString& ProfileId, FString& WorldId, int64& Epoch);
	TSharedPtr<FESQLSession> FindSession(const FString& ProfileId) const;
	/** Resolve an open session for a Blueprint context, matching the exact profile ID. */
	static TSharedPtr<FESQLSession> FindOpenSession(UObject* Context, const FString& ProfileId);
	FESQLResult CloseSession(const FString& ProfileId);
#if WITH_EDITOR
	/** Every session of this play instance, the replicas of a guest included. */
	void GetPlaySessions(TArray<TSharedPtr<FESQLSession>>& Out) const;
	/** Shows a session in the PIE inspector that does not belong to this subsystem. Its owner keeps it. */
	void ShowPlaySession(const TSharedRef<FESQLSession>& Session, EESQLRole Role);
#endif

private:
	friend class FESQLBundlesTest;
	friend class FESQLSetupTest;
	friend class FESQLWorldRowsTest;
	static FESQLResult ReadBundle(const FString& ContentRoot, FESQLProfile& Profile,
		FESQLRelease& Release, TArray<FContractSource>& Sources);
	FESQLResult OpenBundle(const FString& ProfileId, const FString& SlotId, bool bCreateIfMissing,
		const FString& ContentRoot, const FString& SaveRoot, bool bSwitch = false, FBundleCheck CheckBundle = nullptr,
		TConstArrayView<FESQLRelease> History = {});
	FESQLResult OpenConfigured(const FESQLProfile& Profile, TSharedPtr<FESQLSession>& Out,
		TConstArrayView<FContractSource> Sources, TConstArrayView<FESQLRelease> Initial = {}, bool bSwitch = false,
		FBundleCheck CheckBundle = nullptr);
	void OnWorldTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void UpdateSessions();
	void Detach();
	TWeakObjectPtr<UWorld> BoundWorld;
	FDelegateHandle UpdateHandle;
	TMap<FString, TSharedPtr<FESQLSession>> Sessions;
#if WITH_EDITOR
	TArray<TWeakPtr<FESQLSession>> Shown;
#endif
	TSet<FString> Switching;
	/** Worlds that were closed and not announced yet. One closed from inside its own update stays open until that update ends. */
	TMap<FString, TWeakPtr<FESQLSession>> Closing;
	void AnnounceClosed();
	bool bClosing = false;
};
