// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Subsystems/EFBAdminSubsystems.h"

#include "Core/EFBAdminCredentials.h"
#include "EFBAdminSettings.h"
#include "EFBLog.h"
#include "Engine/GameInstance.h"

bool UEFBAdminSubsystemBase::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UGameInstance* GI = Cast<UGameInstance>(Outer);
	FString DeniedReason;
	return EFBAdminCredentials::IsHostAllowed(GI, DeniedReason);
}

TSharedPtr<FEFBAdminClient> UEFBAdminSubsystemBase::GetAdminClient() const
{
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UEFBAdminAppSubsystem* AppSub = GI->GetSubsystem<UEFBAdminAppSubsystem>())
		{
			return AppSub->GetClient();
		}
	}
	return nullptr;
}

FEFBError UEFBAdminSubsystemBase::MakeNotReadyError(EEFBService Service) const
{
	if (const UGameInstance* GI = GetGameInstance())
	{
		if (const UEFBAdminAppSubsystem* AppSub = GI->GetSubsystem<UEFBAdminAppSubsystem>())
		{
			if (!AppSub->GetInitError().IsOk())
			{
				return AppSub->GetInitError();
			}
		}
	}
	return FEFBError::NotConfigured(Service, TEXT("Firebase Admin subsystem is not initialized."), true);
}

// ---------------------------------------------------------------------------
// UEFBAdminAppSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminAppSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	const UEFBAdminSettings* AdminSettings = UEFBAdminSettings::Get();
	if (!AdminSettings || !AdminSettings->bEnableAdmin)
	{
		InitError = FEFBError::NotConfigured(EEFBService::Admin, TEXT("UEFBAdminSettings::bEnableAdmin is false."), true);
		return;
	}

	AdminClient = FEFBAdminClient::CreateFromSettings(InitError, /*bRegisterStatusReporter=*/true);
	if (!AdminClient.IsValid())
	{
		UE_LOG(LogExtendedFirebaseAdmin, Warning, TEXT("Firebase Admin did not initialize: %s"), *InitError.ToString());
	}
}

void UEFBAdminAppSubsystem::Deinitialize()
{
	if (AdminClient.IsValid())
	{
		AdminClient->Shutdown();
		AdminClient.Reset();
	}
	Super::Deinitialize();
}

void UEFBAdminAppSubsystem::SetClientForTesting(TSharedPtr<FEFBAdminClient> InClient)
{
	if (AdminClient.IsValid())
	{
		AdminClient->Shutdown();
	}
	AdminClient = MoveTemp(InClient);
	InitError = AdminClient.IsValid() ? FEFBError::Ok(EEFBService::Admin, true) : FEFBError::NotConfigured(EEFBService::Admin, TEXT("Cleared."), true);
}

// ---------------------------------------------------------------------------
// UEFBAdminAuthSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminAuthSubsystem::GetUserByUid(const FString& Uid, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().GetUserByUid(Uid, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBAdminUserRecord()); }
}

void UEFBAdminAuthSubsystem::GetUserByEmail(const FString& Email, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().GetUserByEmail(Email, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBAdminUserRecord()); }
}

void UEFBAdminAuthSubsystem::GetUserByPhoneNumber(const FString& PhoneNumber, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().GetUserByPhoneNumber(PhoneNumber, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBAdminUserRecord()); }
}

void UEFBAdminAuthSubsystem::CreateUser(const FEFBAdminCreateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().CreateUser(Request, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBAdminUserRecord()); }
}

void UEFBAdminAuthSubsystem::UpdateUser(const FEFBAdminUpdateUserRequest& Request, TFunction<void(const FEFBError&, const FEFBAdminUserRecord&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().UpdateUser(Request, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBAdminUserRecord()); }
}

void UEFBAdminAuthSubsystem::SetCustomUserClaims(const FString& Uid, const FString& CustomClaimsJson, TFunction<void(const FEFBError&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().SetCustomUserClaims(Uid, CustomClaimsJson, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth)); }
}

void UEFBAdminAuthSubsystem::RevokeRefreshTokens(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().RevokeRefreshTokens(Uid, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth)); }
}

void UEFBAdminAuthSubsystem::DeleteUser(const FString& Uid, TFunction<void(const FEFBError&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().DeleteUser(Uid, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth)); }
}

void UEFBAdminAuthSubsystem::BatchDeleteUsers(const TArray<FString>& Uids, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().BatchDeleteUsers(Uids, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBBatchResult()); }
}

void UEFBAdminAuthSubsystem::ListUsers(int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBAdminListUsersResult&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().ListUsers(MaxResults, PageToken, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBAdminListUsersResult()); }
}

void UEFBAdminAuthSubsystem::GeneratePasswordResetLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().GeneratePasswordResetLink(Email, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FString()); }
}

void UEFBAdminAuthSubsystem::GenerateEmailVerificationLink(const FString& Email, TFunction<void(const FEFBError&, const FString& ActionLink)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().GenerateEmailVerificationLink(Email, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FString()); }
}

void UEFBAdminAuthSubsystem::VerifyIdToken(const FString& IdToken, bool bCheckRevoked, TFunction<void(const FEFBError&, const FEFBVerifiedIdToken&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().VerifyIdToken(IdToken, bCheckRevoked, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FEFBVerifiedIdToken()); }
}

void UEFBAdminAuthSubsystem::CreateCustomToken(const FString& Uid, const FString& DeveloperClaimsJson, TFunction<void(const FEFBError&, const FString&)> OnComplete, int32 ExpiresInSeconds)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Auth().CreateCustomToken(Uid, DeveloperClaimsJson, MoveTemp(OnComplete), ExpiresInSeconds); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Auth), FString()); }
}

// ---------------------------------------------------------------------------
// UEFBAdminFirestoreSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminFirestoreSubsystem::GetDocument(const FString& DocumentPath, TFunction<void(const FEFBError&, const FEFBDocument&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().GetDocument(DocumentPath, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore), FEFBDocument()); }
}

void UEFBAdminFirestoreSubsystem::SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().SetDocument(DocumentPath, Fields, Options, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore)); }
}

void UEFBAdminFirestoreSubsystem::UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().UpdateDocument(DocumentPath, Fields, Transforms, Options, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore)); }
}

void UEFBAdminFirestoreSubsystem::DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().DeleteDocument(DocumentPath, Options, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore)); }
}

void UEFBAdminFirestoreSubsystem::Commit(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId, const FString& TransactionId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().Commit(Batch, MoveTemp(OnComplete), DatabaseId, TransactionId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore)); }
}

void UEFBAdminFirestoreSubsystem::BatchWrite(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().BatchWrite(Batch, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore), FEFBBatchResult()); }
}

void UEFBAdminFirestoreSubsystem::BatchGet(const TArray<FString>& DocumentPaths, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&)> OnComplete, const FString& DatabaseId, const FString& TransactionId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().BatchGet(DocumentPaths, MoveTemp(OnComplete), DatabaseId, TransactionId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore), {}); }
}

void UEFBAdminFirestoreSubsystem::RunQuery(const FEFBFirestoreQuery& Query, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().RunQuery(Query, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore), FEFBQueryResult()); }
}

void UEFBAdminFirestoreSubsystem::RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().RunAggregationQuery(Query, Aggregations, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore), FEFBAggregationResult()); }
}

void UEFBAdminFirestoreSubsystem::ListDocuments(const FString& CollectionPath, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBDocument>&, const FString& NextPageToken)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().ListDocuments(CollectionPath, PageSize, PageToken, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore), {}, FString()); }
}

void UEFBAdminFirestoreSubsystem::BeginTransaction(bool bReadOnly, TFunction<void(const FEFBError&, const FString& TransactionId)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().BeginTransaction(bReadOnly, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore), FString()); }
}

void UEFBAdminFirestoreSubsystem::RollbackTransaction(const FString& TransactionId, TFunction<void(const FEFBError&)> OnComplete, const FString& DatabaseId)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().RollbackTransaction(TransactionId, MoveTemp(OnComplete), DatabaseId); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore)); }
}

void UEFBAdminFirestoreSubsystem::RunTransaction(
	const TArray<FString>& ReadPaths,
	TFunction<bool(const TArray<FEFBDocument>& ReadDocs, FEFBWriteBatch& OutWrites, FEFBError& OutAbortError)> Mutator,
	TFunction<void(const FEFBError&)> OnComplete,
	const FString& DatabaseId,
	int32 MaxAttempts)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Firestore().RunTransaction(ReadPaths, MoveTemp(Mutator), MoveTemp(OnComplete), DatabaseId, MaxAttempts); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Firestore)); }
}

// ---------------------------------------------------------------------------
// UEFBAdminDatabaseSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminDatabaseSubsystem::SetAuthVariableOverride(const FString& OverrideJson)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Database().SetAuthVariableOverride(OverrideJson); }
}

void UEFBAdminDatabaseSubsystem::GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete, bool bShallow, bool bRequestETag)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Database().GetValue(Path, MoveTemp(OnComplete), bShallow, bRequestETag); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Database), FEFBDatabaseSnapshot()); }
}

void UEFBAdminDatabaseSubsystem::Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Database().Query(Path, QuerySpec, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Database), FEFBDatabaseSnapshot()); }
}

void UEFBAdminDatabaseSubsystem::SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Database().SetValue(Path, Value, MoveTemp(OnComplete), IfMatchETag); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Database)); }
}

void UEFBAdminDatabaseSubsystem::UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Database().UpdateChildren(Path, Updates, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Database)); }
}

void UEFBAdminDatabaseSubsystem::PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Database().PushValue(Path, Value, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Database), FString()); }
}

void UEFBAdminDatabaseSubsystem::DeleteValue(const FString& Path, TFunction<void(const FEFBError&)> OnComplete, const FString& IfMatchETag)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Database().DeleteValue(Path, MoveTemp(OnComplete), IfMatchETag); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Database)); }
}

// ---------------------------------------------------------------------------
// UEFBAdminStorageSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminStorageSubsystem::UploadBytes(const FString& ObjectName, const TArray<uint8>& Bytes, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().UploadBytes(ObjectName, Bytes, Metadata, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage), FEFBStorageMetadata()); }
}

void UEFBAdminStorageSubsystem::DownloadBytes(const FString& ObjectName, TFunction<void(const FEFBError&, const TArray<uint8>&)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().DownloadBytes(ObjectName, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage), {}); }
}

void UEFBAdminStorageSubsystem::GetMetadata(const FString& ObjectName, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().GetMetadata(ObjectName, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage), FEFBStorageMetadata()); }
}

void UEFBAdminStorageSubsystem::UpdateMetadata(const FString& ObjectName, const FEFBStorageMetadata& Metadata, TFunction<void(const FEFBError&, const FEFBStorageMetadata&)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().UpdateMetadata(ObjectName, Metadata, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage), FEFBStorageMetadata()); }
}

void UEFBAdminStorageSubsystem::ListObjects(const FString& Prefix, int32 MaxResults, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBStorageListResult&)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().ListObjects(Prefix, MaxResults, PageToken, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage), FEFBStorageListResult()); }
}

void UEFBAdminStorageSubsystem::DeleteObject(const FString& ObjectName, TFunction<void(const FEFBError&)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().DeleteObject(ObjectName, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage)); }
}

void UEFBAdminStorageSubsystem::GetDownloadUrl(const FString& ObjectName, TFunction<void(const FEFBError&, const FString& DownloadUrl)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().GetDownloadUrl(ObjectName, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage), FString()); }
}

void UEFBAdminStorageSubsystem::GenerateSignedUrl(const FString& ObjectName, const FEFBSignedUrlOptions& Options, TFunction<void(const FEFBError&, const FString&)> OnComplete, const FString& BucketOverride)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Storage().GenerateSignedUrl(ObjectName, Options, MoveTemp(OnComplete), BucketOverride); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Storage), FString()); }
}

// ---------------------------------------------------------------------------
// UEFBAdminMessagingSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminMessagingSubsystem::Send(const FEFBAdminMessage& Message, TFunction<void(const FEFBError&, const FString&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Messaging().Send(Message, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Messaging), FString()); }
}

void UEFBAdminMessagingSubsystem::SendEach(const TArray<FEFBAdminMessage>& Messages, TFunction<void(const FEFBError&, const FEFBBatchResult&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Messaging().SendEach(Messages, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Messaging), FEFBBatchResult()); }
}

void UEFBAdminMessagingSubsystem::SubscribeToTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Messaging().SubscribeToTopic(Registration, Topic, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Messaging)); }
}

void UEFBAdminMessagingSubsystem::UnsubscribeFromTopic(const FString& Registration, const FString& Topic, TFunction<void(const FEFBError&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Messaging().UnsubscribeFromTopic(Registration, Topic, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Messaging)); }
}

void UEFBAdminMessagingSubsystem::ListTopicSubscriptions(const FString& Registration, int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const FEFBTopicSubscriptionList&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Messaging().ListTopicSubscriptions(Registration, PageSize, PageToken, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Messaging), FEFBTopicSubscriptionList()); }
}

// ---------------------------------------------------------------------------
// UEFBAdminRemoteConfigSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminRemoteConfigSubsystem::GetTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->RemoteConfig().GetTemplate(MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::RemoteConfig), FEFBRemoteConfigTemplate()); }
}

void UEFBAdminRemoteConfigSubsystem::ValidateTemplate(const FEFBRemoteConfigTemplate& Template, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->RemoteConfig().ValidateTemplate(Template, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::RemoteConfig), FEFBRemoteConfigTemplate()); }
}

void UEFBAdminRemoteConfigSubsystem::PublishTemplate(const FEFBRemoteConfigTemplate& Template, bool bForce, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->RemoteConfig().PublishTemplate(Template, bForce, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::RemoteConfig), FEFBRemoteConfigTemplate()); }
}

void UEFBAdminRemoteConfigSubsystem::ListVersions(int32 PageSize, const FString& PageToken, TFunction<void(const FEFBError&, const TArray<FEFBRemoteConfigVersion>&, const FString&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->RemoteConfig().ListVersions(PageSize, PageToken, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::RemoteConfig), {}, FString()); }
}

void UEFBAdminRemoteConfigSubsystem::Rollback(const FString& VersionNumber, TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->RemoteConfig().Rollback(VersionNumber, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::RemoteConfig), FEFBRemoteConfigTemplate()); }
}

void UEFBAdminRemoteConfigSubsystem::GetServerTemplate(TFunction<void(const FEFBError&, const FEFBRemoteConfigTemplate&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->RemoteConfig().GetServerTemplate(MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::RemoteConfig), FEFBRemoteConfigTemplate()); }
}

// ---------------------------------------------------------------------------
// UEFBAdminAppCheckSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminAppCheckSubsystem::VerifyToken(const FString& AppCheckToken, bool bConsume, TFunction<void(const FEFBError&, const FEFBVerifiedAppCheckToken&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->AppCheck().VerifyToken(AppCheckToken, bConsume, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::AppCheck), FEFBVerifiedAppCheckToken()); }
}

void UEFBAdminAppCheckSubsystem::CreateToken(const FString& AppId, int32 TtlSeconds, TFunction<void(const FEFBError&, const FEFBMintedAppCheckToken&)> OnComplete)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->AppCheck().CreateToken(AppId, TtlSeconds, MoveTemp(OnComplete)); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::AppCheck), FEFBMintedAppCheckToken()); }
}

// ---------------------------------------------------------------------------
// UEFBAdminAnalyticsSubsystem
// ---------------------------------------------------------------------------

void UEFBAdminAnalyticsSubsystem::SendEvents(const FString& ClientId, const FString& UserId, const TArray<FEFBAdminAnalyticsEvent>& Events, TFunction<void(const FEFBError&)> OnComplete, bool bDebugValidate)
{
	if (TSharedPtr<FEFBAdminClient> C = GetAdminClient()) { C->Analytics().SendEvents(ClientId, UserId, Events, MoveTemp(OnComplete), bDebugValidate); }
	else if (OnComplete) { OnComplete(MakeNotReadyError(EEFBService::Analytics)); }
}
