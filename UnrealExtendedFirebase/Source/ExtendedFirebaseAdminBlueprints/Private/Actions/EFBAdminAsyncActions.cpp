// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Actions/EFBAdminAsyncActions.h"

#include "Crypto/EFBSignedUrl.h"
#include "Subsystems/EFBAdminSubsystems.h"

// ─── Admin Auth ────────────────────────────────────────────────────────────────

UEFBAdminGetUserByUidAction* UEFBAdminGetUserByUidAction::GetUserByUid(UObject* WorldContextObject, const FString& InUid, float TimeoutSeconds)
{
	UEFBAdminGetUserByUidAction* Node = NewObject<UEFBAdminGetUserByUidAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Uid = InUid;
	return Node;
}
void UEFBAdminGetUserByUidAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->GetUserByUid(Uid, MakeWeakCallback<const FEFBError&, const FEFBAdminUserRecord&>([this](const FEFBError& Err, const FEFBAdminUserRecord& User) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAdminGetUserByEmailAction* UEFBAdminGetUserByEmailAction::GetUserByEmail(UObject* WorldContextObject, const FString& InEmail, float TimeoutSeconds)
{
	UEFBAdminGetUserByEmailAction* Node = NewObject<UEFBAdminGetUserByEmailAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Email = InEmail;
	return Node;
}
void UEFBAdminGetUserByEmailAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->GetUserByEmail(Email, MakeWeakCallback<const FEFBError&, const FEFBAdminUserRecord&>([this](const FEFBError& Err, const FEFBAdminUserRecord& User) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAdminCreateUserAction* UEFBAdminCreateUserAction::CreateUser(UObject* WorldContextObject, const FEFBAdminCreateUserRequest& InRequest, float TimeoutSeconds)
{
	UEFBAdminCreateUserAction* Node = NewObject<UEFBAdminCreateUserAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Request = InRequest;
	return Node;
}
void UEFBAdminCreateUserAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->CreateUser(Request, MakeWeakCallback<const FEFBError&, const FEFBAdminUserRecord&>([this](const FEFBError& Err, const FEFBAdminUserRecord& User) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAdminUpdateUserAction* UEFBAdminUpdateUserAction::UpdateUser(UObject* WorldContextObject, const FEFBAdminUpdateUserRequest& InRequest, float TimeoutSeconds)
{
	UEFBAdminUpdateUserAction* Node = NewObject<UEFBAdminUpdateUserAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Request = InRequest;
	return Node;
}
void UEFBAdminUpdateUserAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->UpdateUser(Request, MakeWeakCallback<const FEFBError&, const FEFBAdminUserRecord&>([this](const FEFBError& Err, const FEFBAdminUserRecord& User) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAdminSetCustomClaimsAction* UEFBAdminSetCustomClaimsAction::SetCustomUserClaims(UObject* WorldContextObject, const FString& InUid, const FString& InClaimsJson, float TimeoutSeconds)
{
	UEFBAdminSetCustomClaimsAction* Node = NewObject<UEFBAdminSetCustomClaimsAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Uid = InUid; Node->CustomClaimsJson = InClaimsJson;
	return Node;
}
void UEFBAdminSetCustomClaimsAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->SetCustomUserClaims(Uid, CustomClaimsJson, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAdminRevokeRefreshTokensAction* UEFBAdminRevokeRefreshTokensAction::RevokeRefreshTokens(UObject* WorldContextObject, const FString& InUid, float TimeoutSeconds)
{
	UEFBAdminRevokeRefreshTokensAction* Node = NewObject<UEFBAdminRevokeRefreshTokensAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Uid = InUid;
	return Node;
}
void UEFBAdminRevokeRefreshTokensAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->RevokeRefreshTokens(Uid, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAdminDeleteUserAction* UEFBAdminDeleteUserAction::DeleteUser(UObject* WorldContextObject, const FString& InUid, float TimeoutSeconds)
{
	UEFBAdminDeleteUserAction* Node = NewObject<UEFBAdminDeleteUserAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Uid = InUid;
	return Node;
}
void UEFBAdminDeleteUserAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->DeleteUser(Uid, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAdminListUsersAction* UEFBAdminListUsersAction::ListUsers(UObject* WorldContextObject, int32 InMaxResults, const FString& InPageToken, float TimeoutSeconds)
{
	UEFBAdminListUsersAction* Node = NewObject<UEFBAdminListUsersAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->MaxResults = InMaxResults; Node->PageToken = InPageToken;
	return Node;
}
void UEFBAdminListUsersAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->ListUsers(MaxResults, PageToken, MakeWeakCallback<const FEFBError&, const FEFBAdminListUsersResult&>([this](const FEFBError& Err, const FEFBAdminListUsersResult& Res) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Res); }); }));
}

UEFBAdminVerifyIdTokenAction* UEFBAdminVerifyIdTokenAction::VerifyIdToken(UObject* WorldContextObject, const FString& InIdToken, bool bInCheckRevoked, float TimeoutSeconds)
{
	UEFBAdminVerifyIdTokenAction* Node = NewObject<UEFBAdminVerifyIdTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->IdToken = InIdToken; Node->bCheckRevoked = bInCheckRevoked;
	return Node;
}
void UEFBAdminVerifyIdTokenAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->VerifyIdToken(IdToken, bCheckRevoked, MakeWeakCallback<const FEFBError&, const FEFBVerifiedIdToken&>([this](const FEFBError& Err, const FEFBVerifiedIdToken& Tok) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tok); }); }));
}

UEFBAdminCreateCustomTokenAction* UEFBAdminCreateCustomTokenAction::CreateCustomToken(UObject* WorldContextObject, const FString& InUid, const FString& InClaims, int32 InExpiresIn, float TimeoutSeconds)
{
	UEFBAdminCreateCustomTokenAction* Node = NewObject<UEFBAdminCreateCustomTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Uid = InUid; Node->DeveloperClaimsJson = InClaims; Node->ExpiresInSeconds = InExpiresIn;
	return Node;
}
void UEFBAdminCreateCustomTokenAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->CreateCustomToken(Uid, DeveloperClaimsJson, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Tok) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tok); }); }), ExpiresInSeconds);
}

// ─── Admin Firestore ───────────────────────────────────────────────────────────

UEFBAdminFirestoreGetDocumentAction* UEFBAdminFirestoreGetDocumentAction::GetDocument(UObject* WorldContextObject, const FString& InPath, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreGetDocumentAction* Node = NewObject<UEFBAdminFirestoreGetDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreGetDocumentAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->GetDocument(DocumentPath, MakeWeakCallback<const FEFBError&, const FEFBDocument&>([this](const FEFBError& Err, const FEFBDocument& Doc) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Doc); }); }), DatabaseId);
}

UEFBAdminFirestoreSetDocumentAction* UEFBAdminFirestoreSetDocumentAction::SetDocument(UObject* WorldContextObject, const FString& InPath, const TMap<FString, FEFBValue>& InFields, FEFBWriteOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreSetDocumentAction* Node = NewObject<UEFBAdminFirestoreSetDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->Fields = InFields; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreSetDocumentAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->SetDocument(DocumentPath, Fields, Options, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBAdminFirestoreDeleteDocumentAction* UEFBAdminFirestoreDeleteDocumentAction::DeleteDocument(UObject* WorldContextObject, const FString& InPath, FEFBWriteOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreDeleteDocumentAction* Node = NewObject<UEFBAdminFirestoreDeleteDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreDeleteDocumentAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->DeleteDocument(DocumentPath, Options, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBAdminFirestoreRunQueryAction* UEFBAdminFirestoreRunQueryAction::RunQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& InQuery, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreRunQueryAction* Node = NewObject<UEFBAdminFirestoreRunQueryAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Query = InQuery; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreRunQueryAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->RunQuery(Query, MakeWeakCallback<const FEFBError&, const FEFBQueryResult&>([this](const FEFBError& Err, const FEFBQueryResult& Res) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), DatabaseId);
}

// ─── Admin Database ────────────────────────────────────────────────────────────

UEFBAdminDatabaseGetValueAction* UEFBAdminDatabaseGetValueAction::GetValue(UObject* WorldContextObject, const FString& InPath, bool bInShallow, float TimeoutSeconds)
{
	UEFBAdminDatabaseGetValueAction* Node = NewObject<UEFBAdminDatabaseGetValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->bShallow = bInShallow;
	return Node;
}
void UEFBAdminDatabaseGetValueAction::ExecuteAction()
{
	UEFBAdminDatabaseSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminDatabaseSubsystem>();
	if (!Sub) return;
	Sub->GetValue(Path, MakeWeakCallback<const FEFBError&, const FEFBDatabaseSnapshot&>([this](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Snap); }); }), bShallow);
}

UEFBAdminDatabaseSetValueAction* UEFBAdminDatabaseSetValueAction::SetValue(UObject* WorldContextObject, const FString& InPath, const FEFBValue& InValue, float TimeoutSeconds)
{
	UEFBAdminDatabaseSetValueAction* Node = NewObject<UEFBAdminDatabaseSetValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->Value = InValue;
	return Node;
}
void UEFBAdminDatabaseSetValueAction::ExecuteAction()
{
	UEFBAdminDatabaseSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminDatabaseSubsystem>();
	if (!Sub) return;
	Sub->SetValue(Path, Value, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAdminDatabaseDeleteValueAction* UEFBAdminDatabaseDeleteValueAction::DeleteValue(UObject* WorldContextObject, const FString& InPath, float TimeoutSeconds)
{
	UEFBAdminDatabaseDeleteValueAction* Node = NewObject<UEFBAdminDatabaseDeleteValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath;
	return Node;
}
void UEFBAdminDatabaseDeleteValueAction::ExecuteAction()
{
	UEFBAdminDatabaseSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminDatabaseSubsystem>();
	if (!Sub) return;
	Sub->DeleteValue(Path, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

// ─── Admin Storage, Messaging, Remote Config, App Check, Analytics ─────────────

UEFBAdminStorageUploadBytesAction* UEFBAdminStorageUploadBytesAction::UploadBytes(UObject* WorldContextObject, const FString& InName, const TArray<uint8>& InBytes, FEFBStorageMetadata InMeta, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageUploadBytesAction* Node = NewObject<UEFBAdminStorageUploadBytesAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectName = InName; Node->Bytes = InBytes; Node->Metadata = InMeta; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageUploadBytesAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	Sub->UploadBytes(ObjectName, Bytes, Metadata, MakeWeakCallback<const FEFBError&, const FEFBStorageMetadata&>([this](const FEFBError& Err, const FEFBStorageMetadata& Meta) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Meta); }); }), BucketOverride);
}

UEFBAdminStorageDownloadBytesAction* UEFBAdminStorageDownloadBytesAction::DownloadBytes(UObject* WorldContextObject, const FString& InName, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageDownloadBytesAction* Node = NewObject<UEFBAdminStorageDownloadBytesAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectName = InName; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageDownloadBytesAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	Sub->DownloadBytes(ObjectName, MakeWeakCallback<const FEFBError&, const TArray<uint8>&>([this](const FEFBError& Err, const TArray<uint8>& Data) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Data); }); }), BucketOverride);
}

UEFBAdminStorageDeleteObjectAction* UEFBAdminStorageDeleteObjectAction::DeleteObject(UObject* WorldContextObject, const FString& InName, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageDeleteObjectAction* Node = NewObject<UEFBAdminStorageDeleteObjectAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectName = InName; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageDeleteObjectAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	Sub->DeleteObject(ObjectName, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), BucketOverride);
}

UEFBAdminStorageGenerateSignedUrlAction* UEFBAdminStorageGenerateSignedUrlAction::GenerateSignedUrl(UObject* WorldContextObject, const FString& InName, const FString& InMethod, int32 InExpirationSeconds, const FString& InContentType, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageGenerateSignedUrlAction* Node = NewObject<UEFBAdminStorageGenerateSignedUrlAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectName = InName; Node->HttpMethod = InMethod; Node->ExpirationSeconds = InExpirationSeconds; Node->ContentType = InContentType; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageGenerateSignedUrlAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	FEFBSignedUrlOptions Opts;
	Opts.Method = HttpMethod.IsEmpty() ? TEXT("GET") : HttpMethod;
	Opts.ExpirationSeconds = ExpirationSeconds;
	Opts.ContentType = ContentType;
	Sub->GenerateSignedUrl(ObjectName, Opts, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Url) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Url); }); }), BucketOverride);
}

UEFBAdminMessagingSendAction* UEFBAdminMessagingSendAction::SendMessage(UObject* WorldContextObject, const FEFBAdminMessage& InMsg, float TimeoutSeconds)
{
	UEFBAdminMessagingSendAction* Node = NewObject<UEFBAdminMessagingSendAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Message = InMsg;
	return Node;
}
void UEFBAdminMessagingSendAction::ExecuteAction()
{
	UEFBAdminMessagingSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminMessagingSubsystem>();
	if (!Sub) return;
	Sub->Send(Message, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& MsgName) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(MsgName); }); }));
}

UEFBAdminMessagingSubscribeTopicAction* UEFBAdminMessagingSubscribeTopicAction::SubscribeToTopic(UObject* WorldContextObject, const FString& InReg, const FString& InTopic, float TimeoutSeconds)
{
	UEFBAdminMessagingSubscribeTopicAction* Node = NewObject<UEFBAdminMessagingSubscribeTopicAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Registration = InReg; Node->Topic = InTopic;
	return Node;
}
void UEFBAdminMessagingSubscribeTopicAction::ExecuteAction()
{
	UEFBAdminMessagingSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminMessagingSubsystem>();
	if (!Sub) return;
	Sub->SubscribeToTopic(Registration, Topic, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAdminMessagingUnsubscribeTopicAction* UEFBAdminMessagingUnsubscribeTopicAction::UnsubscribeFromTopic(UObject* WorldContextObject, const FString& InReg, const FString& InTopic, float TimeoutSeconds)
{
	UEFBAdminMessagingUnsubscribeTopicAction* Node = NewObject<UEFBAdminMessagingUnsubscribeTopicAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Registration = InReg; Node->Topic = InTopic;
	return Node;
}
void UEFBAdminMessagingUnsubscribeTopicAction::ExecuteAction()
{
	UEFBAdminMessagingSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminMessagingSubsystem>();
	if (!Sub) return;
	Sub->UnsubscribeFromTopic(Registration, Topic, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAdminRemoteConfigGetTemplateAction* UEFBAdminRemoteConfigGetTemplateAction::GetTemplate(UObject* WorldContextObject, bool bInServerTemplate, float TimeoutSeconds)
{
	UEFBAdminRemoteConfigGetTemplateAction* Node = NewObject<UEFBAdminRemoteConfigGetTemplateAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->bServerTemplate = bInServerTemplate;
	return Node;
}
void UEFBAdminRemoteConfigGetTemplateAction::ExecuteAction()
{
	UEFBAdminRemoteConfigSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminRemoteConfigSubsystem>();
	if (!Sub) return;
	auto Cb = MakeWeakCallback<const FEFBError&, const FEFBRemoteConfigTemplate&>([this](const FEFBError& Err, const FEFBRemoteConfigTemplate& Tpl) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tpl); }); });
	if (bServerTemplate) Sub->GetServerTemplate(MoveTemp(Cb));
	else Sub->GetTemplate(MoveTemp(Cb));
}

UEFBAdminAppCheckVerifyTokenAction* UEFBAdminAppCheckVerifyTokenAction::VerifyToken(UObject* WorldContextObject, const FString& InToken, bool bInConsume, float TimeoutSeconds)
{
	UEFBAdminAppCheckVerifyTokenAction* Node = NewObject<UEFBAdminAppCheckVerifyTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->AppCheckToken = InToken; Node->bConsume = bInConsume;
	return Node;
}
void UEFBAdminAppCheckVerifyTokenAction::ExecuteAction()
{
	UEFBAdminAppCheckSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAppCheckSubsystem>();
	if (!Sub) return;
	Sub->VerifyToken(AppCheckToken, bConsume, MakeWeakCallback<const FEFBError&, const FEFBVerifiedAppCheckToken&>([this](const FEFBError& Err, const FEFBVerifiedAppCheckToken& Tok) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tok); }); }));
}

UEFBAdminAppCheckCreateTokenAction* UEFBAdminAppCheckCreateTokenAction::CreateToken(UObject* WorldContextObject, const FString& InAppId, int32 InTtl, float TimeoutSeconds)
{
	UEFBAdminAppCheckCreateTokenAction* Node = NewObject<UEFBAdminAppCheckCreateTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->AppId = InAppId; Node->TtlSeconds = InTtl;
	return Node;
}
void UEFBAdminAppCheckCreateTokenAction::ExecuteAction()
{
	UEFBAdminAppCheckSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAppCheckSubsystem>();
	if (!Sub) return;
	Sub->CreateToken(AppId, TtlSeconds, MakeWeakCallback<const FEFBError&, const FEFBMintedAppCheckToken&>([this](const FEFBError& Err, const FEFBMintedAppCheckToken& Tok) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tok); }); }));
}

UEFBAdminAnalyticsSendEventsAction* UEFBAdminAnalyticsSendEventsAction::SendServerEvents(UObject* WorldContextObject, const FString& InClientId, const FString& InUserId, const TArray<FEFBAdminAnalyticsEvent>& InEvents, bool bInDebug, float TimeoutSeconds)
{
	UEFBAdminAnalyticsSendEventsAction* Node = NewObject<UEFBAdminAnalyticsSendEventsAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ClientId = InClientId; Node->UserId = InUserId; Node->Events = InEvents; Node->bDebugValidate = bInDebug;
	return Node;
}
void UEFBAdminAnalyticsSendEventsAction::ExecuteAction()
{
	UEFBAdminAnalyticsSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAnalyticsSubsystem>();
	if (!Sub) return;
	Sub->SendEvents(ClientId, UserId, Events, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), bDebugValidate);
}

// ─── Additional Admin Auth, Firestore, Database, Storage, Messaging & Remote Config Actions ───

UEFBAdminGetUserByPhoneAction* UEFBAdminGetUserByPhoneAction::GetUserByPhoneNumber(UObject* WorldContextObject, const FString& InPhone, float TimeoutSeconds)
{
	UEFBAdminGetUserByPhoneAction* Node = NewObject<UEFBAdminGetUserByPhoneAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->PhoneNumber = InPhone;
	return Node;
}
void UEFBAdminGetUserByPhoneAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->GetUserByPhoneNumber(PhoneNumber, MakeWeakCallback<const FEFBError&, const FEFBAdminUserRecord&>([this](const FEFBError& Err, const FEFBAdminUserRecord& User) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAdminBatchDeleteUsersAction* UEFBAdminBatchDeleteUsersAction::BatchDeleteUsers(UObject* WorldContextObject, const TArray<FString>& InUids, float TimeoutSeconds)
{
	UEFBAdminBatchDeleteUsersAction* Node = NewObject<UEFBAdminBatchDeleteUsersAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Uids = InUids;
	return Node;
}
void UEFBAdminBatchDeleteUsersAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->BatchDeleteUsers(Uids, MakeWeakCallback<const FEFBError&, const FEFBBatchResult&>([this](const FEFBError& Err, const FEFBBatchResult& Res) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Res); }); }));
}

UEFBAdminGeneratePasswordResetLinkAction* UEFBAdminGeneratePasswordResetLinkAction::GeneratePasswordResetLink(UObject* WorldContextObject, const FString& InEmail, float TimeoutSeconds)
{
	UEFBAdminGeneratePasswordResetLinkAction* Node = NewObject<UEFBAdminGeneratePasswordResetLinkAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Email = InEmail;
	return Node;
}
void UEFBAdminGeneratePasswordResetLinkAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->GeneratePasswordResetLink(Email, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Link) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Link); }); }));
}

UEFBAdminGenerateEmailVerificationLinkAction* UEFBAdminGenerateEmailVerificationLinkAction::GenerateEmailVerificationLink(UObject* WorldContextObject, const FString& InEmail, float TimeoutSeconds)
{
	UEFBAdminGenerateEmailVerificationLinkAction* Node = NewObject<UEFBAdminGenerateEmailVerificationLinkAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Email = InEmail;
	return Node;
}
void UEFBAdminGenerateEmailVerificationLinkAction::ExecuteAction()
{
	UEFBAdminAuthSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminAuthSubsystem>();
	if (!Sub) return;
	Sub->GenerateEmailVerificationLink(Email, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Link) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Link); }); }));
}

UEFBAdminFirestoreUpdateDocumentAction* UEFBAdminFirestoreUpdateDocumentAction::UpdateDocument(UObject* WorldContextObject, const FString& InPath, const TMap<FString, FEFBValue>& InFields, const TArray<FEFBFieldTransform>& InTransforms, FEFBWriteOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreUpdateDocumentAction* Node = NewObject<UEFBAdminFirestoreUpdateDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->Fields = InFields; Node->Transforms = InTransforms; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreUpdateDocumentAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->UpdateDocument(DocumentPath, Fields, Transforms, Options, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBAdminFirestoreCommitBatchAction* UEFBAdminFirestoreCommitBatchAction::CommitBatch(UObject* WorldContextObject, const FEFBWriteBatch& InBatch, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreCommitBatchAction* Node = NewObject<UEFBAdminFirestoreCommitBatchAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Batch = InBatch; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreCommitBatchAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->Commit(Batch, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBAdminFirestoreBatchWriteAction* UEFBAdminFirestoreBatchWriteAction::BatchWrite(UObject* WorldContextObject, const FEFBWriteBatch& InBatch, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreBatchWriteAction* Node = NewObject<UEFBAdminFirestoreBatchWriteAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Batch = InBatch; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreBatchWriteAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->BatchWrite(Batch, MakeWeakCallback<const FEFBError&, const FEFBBatchResult&>([this](const FEFBError& Err, const FEFBBatchResult& Res) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), DatabaseId);
}

UEFBAdminFirestoreBatchGetAction* UEFBAdminFirestoreBatchGetAction::BatchGet(UObject* WorldContextObject, const TArray<FString>& InPaths, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreBatchGetAction* Node = NewObject<UEFBAdminFirestoreBatchGetAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPaths = InPaths; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreBatchGetAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->BatchGet(DocumentPaths, MakeWeakCallback<const FEFBError&, const TArray<FEFBDocument>&>([this](const FEFBError& Err, const TArray<FEFBDocument>& Docs) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Docs); }); }), DatabaseId);
}

UEFBAdminFirestoreRunAggregationAction* UEFBAdminFirestoreRunAggregationAction::RunAggregationQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& InQuery, const TArray<FEFBAggregationSpec>& InAggs, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreRunAggregationAction* Node = NewObject<UEFBAdminFirestoreRunAggregationAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Query = InQuery; Node->Aggregations = InAggs; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreRunAggregationAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->RunAggregationQuery(Query, Aggregations, MakeWeakCallback<const FEFBError&, const FEFBAggregationResult&>([this](const FEFBError& Err, const FEFBAggregationResult& Res) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), DatabaseId);
}

UEFBAdminFirestoreListDocumentsAction* UEFBAdminFirestoreListDocumentsAction::ListDocuments(UObject* WorldContextObject, const FString& InCollection, int32 InPageSize, const FString& InPageToken, const FString& InDb, float TimeoutSeconds)
{
	UEFBAdminFirestoreListDocumentsAction* Node = NewObject<UEFBAdminFirestoreListDocumentsAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->CollectionPath = InCollection; Node->PageSize = InPageSize; Node->PageToken = InPageToken; Node->DatabaseId = InDb;
	return Node;
}
void UEFBAdminFirestoreListDocumentsAction::ExecuteAction()
{
	UEFBAdminFirestoreSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminFirestoreSubsystem>();
	if (!Sub) return;
	Sub->ListDocuments(CollectionPath, PageSize, PageToken, MakeWeakCallback<const FEFBError&, const TArray<FEFBDocument>&, const FString&>([this](const FEFBError& Err, const TArray<FEFBDocument>& Docs, const FString& NextToken) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Docs, NextToken); }); }), DatabaseId);
}

UEFBAdminDatabaseQueryAction* UEFBAdminDatabaseQueryAction::Query(UObject* WorldContextObject, const FString& InPath, const FEFBDatabaseQuery& InQuerySpec, float TimeoutSeconds)
{
	UEFBAdminDatabaseQueryAction* Node = NewObject<UEFBAdminDatabaseQueryAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->QuerySpec = InQuerySpec;
	return Node;
}
void UEFBAdminDatabaseQueryAction::ExecuteAction()
{
	UEFBAdminDatabaseSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminDatabaseSubsystem>();
	if (!Sub) return;
	Sub->Query(Path, QuerySpec, MakeWeakCallback<const FEFBError&, const FEFBDatabaseSnapshot&>([this](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Snap); }); }));
}

UEFBAdminDatabaseUpdateChildrenAction* UEFBAdminDatabaseUpdateChildrenAction::UpdateChildren(UObject* WorldContextObject, const FString& InPath, const TMap<FString, FEFBValue>& InUpdates, float TimeoutSeconds)
{
	UEFBAdminDatabaseUpdateChildrenAction* Node = NewObject<UEFBAdminDatabaseUpdateChildrenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->Updates = InUpdates;
	return Node;
}
void UEFBAdminDatabaseUpdateChildrenAction::ExecuteAction()
{
	UEFBAdminDatabaseSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminDatabaseSubsystem>();
	if (!Sub) return;
	Sub->UpdateChildren(Path, Updates, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAdminDatabasePushValueAction* UEFBAdminDatabasePushValueAction::PushValue(UObject* WorldContextObject, const FString& InPath, const FEFBValue& InValue, float TimeoutSeconds)
{
	UEFBAdminDatabasePushValueAction* Node = NewObject<UEFBAdminDatabasePushValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->Value = InValue;
	return Node;
}
void UEFBAdminDatabasePushValueAction::ExecuteAction()
{
	UEFBAdminDatabaseSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminDatabaseSubsystem>();
	if (!Sub) return;
	Sub->PushValue(Path, Value, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Key) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Key); }); }));
}

UEFBAdminStorageGetMetadataAction* UEFBAdminStorageGetMetadataAction::GetMetadata(UObject* WorldContextObject, const FString& InName, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageGetMetadataAction* Node = NewObject<UEFBAdminStorageGetMetadataAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectName = InName; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageGetMetadataAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	Sub->GetMetadata(ObjectName, MakeWeakCallback<const FEFBError&, const FEFBStorageMetadata&>([this](const FEFBError& Err, const FEFBStorageMetadata& Meta) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Meta); }); }), BucketOverride);
}

UEFBAdminStorageUpdateMetadataAction* UEFBAdminStorageUpdateMetadataAction::UpdateMetadata(UObject* WorldContextObject, const FString& InName, const FEFBStorageMetadata& InMeta, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageUpdateMetadataAction* Node = NewObject<UEFBAdminStorageUpdateMetadataAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectName = InName; Node->Metadata = InMeta; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageUpdateMetadataAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	Sub->UpdateMetadata(ObjectName, Metadata, MakeWeakCallback<const FEFBError&, const FEFBStorageMetadata&>([this](const FEFBError& Err, const FEFBStorageMetadata& Meta) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Meta); }); }), BucketOverride);
}

UEFBAdminStorageListObjectsAction* UEFBAdminStorageListObjectsAction::ListObjects(UObject* WorldContextObject, const FString& InPrefix, int32 InMaxResults, const FString& InPageToken, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageListObjectsAction* Node = NewObject<UEFBAdminStorageListObjectsAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Prefix = InPrefix; Node->MaxResults = InMaxResults; Node->PageToken = InPageToken; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageListObjectsAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	Sub->ListObjects(Prefix, MaxResults, PageToken, MakeWeakCallback<const FEFBError&, const FEFBStorageListResult&>([this](const FEFBError& Err, const FEFBStorageListResult& Res) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), BucketOverride);
}

UEFBAdminStorageGetDownloadUrlAction* UEFBAdminStorageGetDownloadUrlAction::GetDownloadUrl(UObject* WorldContextObject, const FString& InName, const FString& InBucket, float TimeoutSeconds)
{
	UEFBAdminStorageGetDownloadUrlAction* Node = NewObject<UEFBAdminStorageGetDownloadUrlAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectName = InName; Node->BucketOverride = InBucket;
	return Node;
}
void UEFBAdminStorageGetDownloadUrlAction::ExecuteAction()
{
	UEFBAdminStorageSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminStorageSubsystem>();
	if (!Sub) return;
	Sub->GetDownloadUrl(ObjectName, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Url) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Url); }); }), BucketOverride);
}

UEFBAdminMessagingSendEachAction* UEFBAdminMessagingSendEachAction::SendEach(UObject* WorldContextObject, const TArray<FEFBAdminMessage>& InMessages, float TimeoutSeconds)
{
	UEFBAdminMessagingSendEachAction* Node = NewObject<UEFBAdminMessagingSendEachAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Messages = InMessages;
	return Node;
}
void UEFBAdminMessagingSendEachAction::ExecuteAction()
{
	UEFBAdminMessagingSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminMessagingSubsystem>();
	if (!Sub) return;
	Sub->SendEach(Messages, MakeWeakCallback<const FEFBError&, const FEFBBatchResult&>([this](const FEFBError& Err, const FEFBBatchResult& Res) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Res); }); }));
}

UEFBAdminMessagingListTopicSubscriptionsAction* UEFBAdminMessagingListTopicSubscriptionsAction::ListTopicSubscriptions(UObject* WorldContextObject, const FString& InReg, int32 InPageSize, const FString& InPageToken, float TimeoutSeconds)
{
	UEFBAdminMessagingListTopicSubscriptionsAction* Node = NewObject<UEFBAdminMessagingListTopicSubscriptionsAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Registration = InReg; Node->PageSize = InPageSize; Node->PageToken = InPageToken;
	return Node;
}
void UEFBAdminMessagingListTopicSubscriptionsAction::ExecuteAction()
{
	UEFBAdminMessagingSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminMessagingSubsystem>();
	if (!Sub) return;
	Sub->ListTopicSubscriptions(Registration, PageSize, PageToken, MakeWeakCallback<const FEFBError&, const FEFBTopicSubscriptionList&>([this](const FEFBError& Err, const FEFBTopicSubscriptionList& List) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(List); }); }));
}

UEFBAdminRemoteConfigValidateTemplateAction* UEFBAdminRemoteConfigValidateTemplateAction::ValidateTemplate(UObject* WorldContextObject, const FEFBRemoteConfigTemplate& InTemplate, float TimeoutSeconds)
{
	UEFBAdminRemoteConfigValidateTemplateAction* Node = NewObject<UEFBAdminRemoteConfigValidateTemplateAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Template = InTemplate;
	return Node;
}
void UEFBAdminRemoteConfigValidateTemplateAction::ExecuteAction()
{
	UEFBAdminRemoteConfigSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminRemoteConfigSubsystem>();
	if (!Sub) return;
	Sub->ValidateTemplate(Template, MakeWeakCallback<const FEFBError&, const FEFBRemoteConfigTemplate&>([this](const FEFBError& Err, const FEFBRemoteConfigTemplate& Tpl) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tpl); }); }));
}

UEFBAdminRemoteConfigPublishTemplateAction* UEFBAdminRemoteConfigPublishTemplateAction::PublishTemplate(UObject* WorldContextObject, const FEFBRemoteConfigTemplate& InTemplate, bool bInForce, float TimeoutSeconds)
{
	UEFBAdminRemoteConfigPublishTemplateAction* Node = NewObject<UEFBAdminRemoteConfigPublishTemplateAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Template = InTemplate; Node->bForce = bInForce;
	return Node;
}
void UEFBAdminRemoteConfigPublishTemplateAction::ExecuteAction()
{
	UEFBAdminRemoteConfigSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminRemoteConfigSubsystem>();
	if (!Sub) return;
	Sub->PublishTemplate(Template, bForce, MakeWeakCallback<const FEFBError&, const FEFBRemoteConfigTemplate&>([this](const FEFBError& Err, const FEFBRemoteConfigTemplate& Tpl) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tpl); }); }));
}

UEFBAdminRemoteConfigListVersionsAction* UEFBAdminRemoteConfigListVersionsAction::ListVersions(UObject* WorldContextObject, int32 InPageSize, const FString& InPageToken, float TimeoutSeconds)
{
	UEFBAdminRemoteConfigListVersionsAction* Node = NewObject<UEFBAdminRemoteConfigListVersionsAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->PageSize = InPageSize; Node->PageToken = InPageToken;
	return Node;
}
void UEFBAdminRemoteConfigListVersionsAction::ExecuteAction()
{
	UEFBAdminRemoteConfigSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminRemoteConfigSubsystem>();
	if (!Sub) return;
	Sub->ListVersions(PageSize, PageToken, MakeWeakCallback<const FEFBError&, const TArray<FEFBRemoteConfigVersion>&, const FString&>([this](const FEFBError& Err, const TArray<FEFBRemoteConfigVersion>& Versions, const FString& NextToken) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Versions, NextToken); }); }));
}

UEFBAdminRemoteConfigRollbackAction* UEFBAdminRemoteConfigRollbackAction::Rollback(UObject* WorldContextObject, const FString& InVersion, float TimeoutSeconds)
{
	UEFBAdminRemoteConfigRollbackAction* Node = NewObject<UEFBAdminRemoteConfigRollbackAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->VersionNumber = InVersion;
	return Node;
}
void UEFBAdminRemoteConfigRollbackAction::ExecuteAction()
{
	UEFBAdminRemoteConfigSubsystem* Sub = RequireGameInstanceSubsystem<UEFBAdminRemoteConfigSubsystem>();
	if (!Sub) return;
	Sub->Rollback(VersionNumber, MakeWeakCallback<const FEFBError&, const FEFBRemoteConfigTemplate&>([this](const FEFBError& Err, const FEFBRemoteConfigTemplate& Tpl) { CompleteFromAdminError(Err, [&]() { OnSuccess.Broadcast(Tpl); }); }));
}
