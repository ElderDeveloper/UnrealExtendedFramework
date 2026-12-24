// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBListenerHandle.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBDocument.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "EFBDatabaseSubsystem.generated.h"

/**
 * Client Firebase Realtime Database subsystem (§8.4, §11.6, §11.7).
 * Supports SSE streaming listeners on REST (Foundation 1.4), client-sorted queries,
 * ETag compare-and-set transactions, and native OnDisconnect hooks.
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBDatabaseSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnSnapshot = TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)>;
	using FOnSimple = TFunction<void(const FEFBError&)>;
	using FOnPush = TFunction<void(const FEFBError&, const FString& GeneratedKey)>;
	using FTransactionMutator = TFunction<bool(const FEFBValue& Current, FEFBValue& OutNext)>;

	static UEFBDatabaseSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Firebase|Database")
	FEFBBackendCapabilities GetCapabilities() const;

	void GetValue(const FString& Path, FOnSnapshot OnDone, bool bShallow = false);
	void Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, FOnSnapshot OnDone);
	void SetValue(const FString& Path, const FEFBValue& Value, FOnSimple OnDone);
	void UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, FOnSimple OnDone);
	void PushValue(const FString& Path, const FEFBValue& Value, FOnPush OnDone);
	void RemoveValue(const FString& Path, FOnSimple OnDone);
	void SetPriority(const FString& Path, const FEFBValue& Priority, FOnSimple OnDone);
	void RunTransaction(const FString& Path, FTransactionMutator Mutator, FOnSnapshot OnDone);

	FEFBListenerHandle ListenToPath(UObject* Owner, const FString& Path, FOnSnapshot OnSnapshot);

	// Native presence hooks (NotAvailable on REST; use UEFBPlatformProvider heartbeat on REST, §8.4)
	void OnDisconnectSetValue(const FString& Path, const FEFBValue& Value, FOnSimple OnDone);
	void OnDisconnectUpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, FOnSimple OnDone);
	void OnDisconnectRemoveValue(const FString& Path, FOnSimple OnDone);
	void OnDisconnectCancel(const FString& Path, FOnSimple OnDone);

	/** Convenience server timestamp sentinel value {".sv": "timestamp"} (§8.4). */
	static FEFBValue MakeServerTimestampSentinel();

	void SetBackend(TSharedPtr<IEFBDatabaseBackend> InBackend);

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Database; }

private:
	TSharedPtr<IEFBDatabaseBackend> GetOrCreateBackend();
	void HandleBeforeSignOut(bool bClearCache);
	void HandleResume();

	TSharedPtr<IEFBDatabaseBackend> Backend;
	FDelegateHandle SignOutHandle;
	FDelegateHandle ResumeHandle;
};
