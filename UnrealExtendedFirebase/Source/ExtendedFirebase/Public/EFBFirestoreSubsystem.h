// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBListenerHandle.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBCodecs.h"
#include "EFBDocument.h"
#include "EFBQuery.h"
#include "EFBTypes.h"
#include "EFBFirestoreSubsystem.generated.h"

/**
 * Client Cloud Firestore subsystem (§8.3, §11.6, §11.7).
 * Validates all inputs through EFBChecks before reaching either REST or Native back ends.
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBFirestoreSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnDocument = TFunction<void(const FEFBError&, const FEFBDocument&)>;
	using FOnSimple = TFunction<void(const FEFBError&)>;
	using FOnAddDocument = TFunction<void(const FEFBError&, const FString& NewDocumentPath)>;
	using FOnQuery = TFunction<void(const FEFBError&, const FEFBQueryResult&)>;
	using FOnAggregation = TFunction<void(const FEFBError&, const FEFBAggregationResult&)>;
	using FOnSnapshot = TFunction<void(const FEFBError&, const FEFBSnapshot&)>;
	using FTransactionMutator = TFunction<FEFBError(const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& OutWrites)>;

	static UEFBFirestoreSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "Firebase|Firestore")
	FEFBBackendCapabilities GetCapabilities() const;

	void GetDocument(const FString& DocumentPath, FOnDocument OnDone, const FEFBGetOptions& Options = FEFBGetOptions(), const FString& DatabaseId = FString());
	void SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, FOnSimple OnDone, const FEFBWriteOptions& Options = FEFBWriteOptions(), const FString& DatabaseId = FString());
	void UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, FOnSimple OnDone, const FEFBWriteOptions& Options = FEFBWriteOptions(), const FString& DatabaseId = FString());
	void AddDocument(const FString& CollectionPath, const TMap<FString, FEFBValue>& Fields, FOnAddDocument OnDone, const FString& DatabaseId = FString());
	void DeleteDocument(const FString& DocumentPath, FOnSimple OnDone, const FEFBWriteOptions& Options = FEFBWriteOptions(), const FString& DatabaseId = FString());
	void CommitBatch(const FEFBWriteBatch& Batch, FOnSimple OnDone, const FString& DatabaseId = FString());
	void RunQuery(const FEFBFirestoreQuery& Query, FOnQuery OnDone, const FEFBQueryOptions& Options = FEFBQueryOptions(), const FString& DatabaseId = FString());
	void RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, FOnAggregation OnDone, const FString& DatabaseId = FString());

	/** C++ only read-modify-write transaction with one unified shape across REST & Native (§11.7). */
	void RunTransaction(const TArray<FString>& ReadPaths, FTransactionMutator Mutator, FOnSimple OnDone, const FString& DatabaseId = FString(), const FEFBWriteOptions& Options = FEFBWriteOptions());

	/** Native back end listeners; answers NotAvailable on REST (§8.3, §11.6). */
	FEFBListenerHandle ListenToDocument(UObject* Owner, const FString& DocumentPath, FOnSnapshot OnSnapshot, const FEFBListenOptions& Options = FEFBListenOptions(), const FString& DatabaseId = FString());
	FEFBListenerHandle ListenToQuery(UObject* Owner, const FEFBFirestoreQuery& Query, FOnSnapshot OnSnapshot, const FEFBListenOptions& Options = FEFBListenOptions(), const FString& DatabaseId = FString());

	/** Offline cache / network controls (Native only; NotAvailable on REST, §8.3). */
	void SetNetworkEnabled(bool bEnabled, FOnSimple OnDone, const FString& DatabaseId = FString());
	void WaitForPendingWrites(FOnSimple OnDone, const FString& DatabaseId = FString());
	void ClearPersistence(FOnSimple OnDone, const FString& DatabaseId = FString());

	/** Typed C++ USTRUCT convenience helpers (§6.1). */
	template <typename TStruct>
	void GetDocumentAsStruct(const FString& DocumentPath, TFunction<void(const FEFBError&, const TStruct&)> OnDone, const FEFBGetOptions& Options = FEFBGetOptions(), const FString& DatabaseId = FString())
	{
		GetDocument(DocumentPath, [OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBDocument& Doc) mutable
		{
			if (!Err.IsOk())
			{
				if (OnDone) OnDone(Err, TStruct());
				return;
			}
			if (!Doc.bExists)
			{
				if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::NotFound, TEXT("Document does not exist."), false, 404, TEXT("NOT_FOUND")), TStruct());
				return;
			}
			TStruct Out{};
			const FEFBError ConvErr = EFBCodecs::FieldMapToStruct(Doc.Fields, Out);
			if (OnDone) OnDone(ConvErr, Out);
		}, Options, DatabaseId);
	}

	template <typename TStruct>
	void SetDocumentFromStruct(const FString& DocumentPath, const TStruct& InStruct, FOnSimple OnDone, const FEFBWriteOptions& Options = FEFBWriteOptions(), EEFBFieldNaming Naming = EEFBFieldNaming::AsAuthored, const FString& DatabaseId = FString())
	{
		TMap<FString, FEFBValue> Fields;
		const FEFBError ConvErr = EFBCodecs::StructToFieldMap(InStruct, Fields, Naming);
		if (!ConvErr.IsOk())
		{
			DeferError(ConvErr, MoveTemp(OnDone));
			return;
		}
		SetDocument(DocumentPath, Fields, MoveTemp(OnDone), Options, DatabaseId);
	}

	void SetBackend(TSharedPtr<IEFBFirestoreBackend> InBackend);

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Firestore; }

private:
	FString ResolveDatabaseId(const FString& OverrideDb) const;
	TSharedPtr<IEFBFirestoreBackend> GetOrCreateBackend();
	void HandleBeforeSignOut(bool bClearFirestoreCache);

	struct FTrackedListener
	{
		FEFBListenerHandle Handle;
		TFunction<void()> CancelForSignOut;
	};

	void PruneInactiveListeners();
	void StopAllListeners(bool bNotifyCancelled);
	FEFBListenerHandle TrackListener(UObject* Owner, FOnSnapshot OnSnapshot, TFunction<FEFBListenerHandle(FOnSnapshot)> AttachFn);

	TSharedPtr<IEFBFirestoreBackend> Backend;
	TArray<FTrackedListener> ActiveListeners;
	FDelegateHandle SignOutDelegateHandle;
};
