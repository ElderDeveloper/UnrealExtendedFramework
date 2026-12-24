// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "EFBRestClient.h"

/** Cloud Firestore v1 REST implementation of IEFBFirestoreBackend (§7.3, §8.3, §11.3, §11.7). */
class FEFBRestFirestoreBackend final : public IEFBFirestoreBackend, public TSharedFromThis<FEFBRestFirestoreBackend>
{
public:
	FEFBRestFirestoreBackend(FString InProjectId, TSharedRef<FEFBRestClient> InRestClient);

	virtual FEFBBackendCapabilities GetCapabilities() const override;
	virtual void GetDocument(const FString& DocumentPath, const FEFBGetOptions& Options, TFunction<void(const FEFBError&, const FEFBDocument&)> OnDone, const FString& DatabaseId) override;
	virtual void SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override;
	virtual void UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override;
	virtual void AddDocument(const FString& CollectionPath, const TMap<FString, FEFBValue>& Fields, TFunction<void(const FEFBError&, const FString& NewDocumentPath)> OnDone, const FString& DatabaseId) override;
	virtual void DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override;
	virtual void CommitBatch(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override;
	virtual void RunQuery(const FEFBFirestoreQuery& Query, const FEFBQueryOptions& Options, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnDone, const FString& DatabaseId) override;
	virtual void RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnDone, const FString& DatabaseId) override;
	virtual void RunTransaction(const TArray<FString>& ReadPaths, TFunction<FEFBError(const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& OutWrites)> Mutator, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId, const FEFBWriteOptions& Options = FEFBWriteOptions()) override;
	virtual FEFBListenerHandle ListenToDocument(const FString& DocumentPath, const FEFBListenOptions& Options, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString& DatabaseId) override;
	virtual FEFBListenerHandle ListenToQuery(const FEFBFirestoreQuery& Query, const FEFBListenOptions& Options, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString& DatabaseId) override;
	virtual void SetNetworkEnabled(bool bEnabled, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override;
	virtual void WaitForPendingWrites(TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override;
	virtual void ClearPersistence(TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override;

private:
	void BeginTransaction(const FString& DatabaseId, const FString& RetryTransactionId, float TimeoutSeconds, TFunction<void(const FEFBError&, const FString& TxId)> OnDone);
	void BatchGetInTransaction(const FString& DatabaseId, const FString& TxId, const TArray<FString>& ReadPaths, float TimeoutSeconds, TFunction<void(const FEFBError&, const TMap<FString, FEFBDocument>& Docs)> OnDone);
	void CommitInTransaction(const FString& DatabaseId, const FString& TxId, const FEFBWriteBatch& Batch, float TimeoutSeconds, TFunction<void(const FEFBError&)> OnDone);
	void RollbackTransaction(const FString& DatabaseId, const FString& TxId);

	FString ProjectId;
	TSharedRef<FEFBRestClient> RestClient;
};
