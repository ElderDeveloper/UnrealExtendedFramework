// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Actions/EFBAsyncActions.h"

#include "EFBAppCheckSubsystem.h"
#include "EFBAppSubsystem.h"
#include "EFBAuthSubsystem.h"
#include "EFBDatabaseSubsystem.h"
#include "EFBFirestoreSubsystem.h"
#include "EFBFunctionsSubsystem.h"
#include "EFBInstallationsSubsystem.h"
#include "EFBMessagingSubsystem.h"
#include "EFBPlatformProvider.h"
#include "EFBRemoteConfigSubsystem.h"
#include "EFBStorageSubsystem.h"

// ─── APP ───────────────────────────────────────────────────────────────────────

UEFBInitializeAppAction* UEFBInitializeAppAction::InitializeApp(UObject* WorldContextObject, FEFBAppOptions InOptionsOverride, float TimeoutSeconds)
{
	UEFBInitializeAppAction* Node = NewObject<UEFBInitializeAppAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->OptionsOverride = InOptionsOverride;
	return Node;
}

void UEFBInitializeAppAction::ExecuteAction()
{
	UEFBAppSubsystem* App = RequireGameInstanceSubsystem<UEFBAppSubsystem>();
	if (!App) return;
	const FEFBAppOptions* OverridePtr = OptionsOverride.ProjectId.IsEmpty() ? nullptr : &OptionsOverride;
	App->InitializeApp(OverridePtr);
	App->WhenReady(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnReady); }));
}

UEFBWaitForFirebaseAction* UEFBWaitForFirebaseAction::WaitForFirebase(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBWaitForFirebaseAction* Node = NewObject<UEFBWaitForFirebaseAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}

void UEFBWaitForFirebaseAction::ExecuteAction()
{
	UEFBAppSubsystem* App = RequireGameInstanceSubsystem<UEFBAppSubsystem>();
	if (!App) return;
	App->WhenReady(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnReady); }));
}

// ─── AUTH ──────────────────────────────────────────────────────────────────────

UEFBAuthSignInAnonymouslyAction* UEFBAuthSignInAnonymouslyAction::SignInAnonymously(UObject* WorldContextObject, FEFBSignInOptions InOptions, float TimeoutSeconds)
{
	UEFBAuthSignInAnonymouslyAction* Node = NewObject<UEFBAuthSignInAnonymouslyAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Options = InOptions;
	return Node;
}
void UEFBAuthSignInAnonymouslyAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->SignInAnonymously(MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }), Options);
}

UEFBAuthSignInEmailPasswordAction* UEFBAuthSignInEmailPasswordAction::SignInWithEmailPassword(UObject* WorldContextObject, const FString& InEmail, const FString& InPassword, FEFBSignInOptions InOptions, float TimeoutSeconds)
{
	UEFBAuthSignInEmailPasswordAction* Node = NewObject<UEFBAuthSignInEmailPasswordAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Email = InEmail; Node->Password = InPassword; Node->Options = InOptions;
	if (InEmail.IsEmpty() || InPassword.IsEmpty()) Node->FailWithFirebaseError(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Email and password are required.")));
	return Node;
}
void UEFBAuthSignInEmailPasswordAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->SignInWithEmailPassword(Email, Password, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }), Options);
}

UEFBAuthCreateUserEmailPasswordAction* UEFBAuthCreateUserEmailPasswordAction::CreateUserWithEmailPassword(UObject* WorldContextObject, const FString& InEmail, const FString& InPassword, FEFBSignInOptions InOptions, float TimeoutSeconds)
{
	UEFBAuthCreateUserEmailPasswordAction* Node = NewObject<UEFBAuthCreateUserEmailPasswordAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Email = InEmail; Node->Password = InPassword; Node->Options = InOptions;
	if (InEmail.IsEmpty() || InPassword.IsEmpty()) Node->FailWithFirebaseError(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Email and password are required.")));
	return Node;
}
void UEFBAuthCreateUserEmailPasswordAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->CreateUserWithEmailPassword(Email, Password, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }), Options);
}

UEFBAuthSignInCustomTokenAction* UEFBAuthSignInCustomTokenAction::SignInWithCustomToken(UObject* WorldContextObject, const FString& InCustomToken, FEFBSignInOptions InOptions, float TimeoutSeconds)
{
	UEFBAuthSignInCustomTokenAction* Node = NewObject<UEFBAuthSignInCustomTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->CustomToken = InCustomToken; Node->Options = InOptions;
	if (InCustomToken.IsEmpty()) Node->FailWithFirebaseError(FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom token is empty.")));
	return Node;
}
void UEFBAuthSignInCustomTokenAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->SignInWithCustomToken(CustomToken, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }), Options);
}

UEFBAuthSignInCredentialAction* UEFBAuthSignInCredentialAction::SignInWithCredential(UObject* WorldContextObject, const FEFBCredential& InCredential, float TimeoutSeconds)
{
	UEFBAuthSignInCredentialAction* Node = NewObject<UEFBAuthSignInCredentialAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Credential = InCredential;
	return Node;
}
void UEFBAuthSignInCredentialAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->SignInWithCredential(Credential, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAuthLinkCredentialAction* UEFBAuthLinkCredentialAction::LinkWithCredential(UObject* WorldContextObject, const FEFBCredential& InCredential, float TimeoutSeconds)
{
	UEFBAuthLinkCredentialAction* Node = NewObject<UEFBAuthLinkCredentialAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Credential = InCredential;
	return Node;
}
void UEFBAuthLinkCredentialAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->LinkWithCredential(Credential, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAuthUnlinkProviderAction* UEFBAuthUnlinkProviderAction::UnlinkProvider(UObject* WorldContextObject, const FString& InProviderId, float TimeoutSeconds)
{
	UEFBAuthUnlinkProviderAction* Node = NewObject<UEFBAuthUnlinkProviderAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ProviderId = InProviderId;
	return Node;
}
void UEFBAuthUnlinkProviderAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->UnlinkProvider(ProviderId, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAuthGetIdTokenAction* UEFBAuthGetIdTokenAction::GetIdToken(UObject* WorldContextObject, bool bInForceRefresh, float TimeoutSeconds)
{
	UEFBAuthGetIdTokenAction* Node = NewObject<UEFBAuthGetIdTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->bForceRefresh = bInForceRefresh;
	return Node;
}
void UEFBAuthGetIdTokenAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->GetIdToken(bForceRefresh, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Token) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Token); }); }));
}

UEFBAuthReloadUserAction* UEFBAuthReloadUserAction::ReloadUser(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBAuthReloadUserAction* Node = NewObject<UEFBAuthReloadUserAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBAuthReloadUserAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->ReloadUser(MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAuthUpdateProfileAction* UEFBAuthUpdateProfileAction::UpdateProfile(UObject* WorldContextObject, const FString& InDisplayName, const FString& InPhotoUrl, float TimeoutSeconds)
{
	UEFBAuthUpdateProfileAction* Node = NewObject<UEFBAuthUpdateProfileAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DisplayName = InDisplayName; Node->PhotoUrl = InPhotoUrl;
	return Node;
}
void UEFBAuthUpdateProfileAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->UpdateProfile(DisplayName, PhotoUrl, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& User) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(User); }); }));
}

UEFBAuthUpdatePasswordAction* UEFBAuthUpdatePasswordAction::UpdatePassword(UObject* WorldContextObject, const FString& InNewPassword, float TimeoutSeconds)
{
	UEFBAuthUpdatePasswordAction* Node = NewObject<UEFBAuthUpdatePasswordAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->NewPassword = InNewPassword;
	return Node;
}
void UEFBAuthUpdatePasswordAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->UpdatePassword(NewPassword, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAuthSendPasswordResetAction* UEFBAuthSendPasswordResetAction::SendPasswordResetEmail(UObject* WorldContextObject, const FString& InEmail, float TimeoutSeconds)
{
	UEFBAuthSendPasswordResetAction* Node = NewObject<UEFBAuthSendPasswordResetAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Email = InEmail;
	return Node;
}
void UEFBAuthSendPasswordResetAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->SendPasswordResetEmail(Email, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAuthSendEmailVerificationAction* UEFBAuthSendEmailVerificationAction::SendEmailVerification(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBAuthSendEmailVerificationAction* Node = NewObject<UEFBAuthSendEmailVerificationAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBAuthSendEmailVerificationAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->SendEmailVerification(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBAuthDeleteAccountAction* UEFBAuthDeleteAccountAction::DeleteAccount(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBAuthDeleteAccountAction* Node = NewObject<UEFBAuthDeleteAccountAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBAuthDeleteAccountAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->DeleteAccount(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

// ─── FIRESTORE ─────────────────────────────────────────────────────────────────

UEFBFirestoreGetDocumentAction* UEFBFirestoreGetDocumentAction::GetDocument(UObject* WorldContextObject, const FString& InPath, FEFBGetOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreGetDocumentAction* Node = NewObject<UEFBFirestoreGetDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreGetDocumentAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->GetDocument(DocumentPath, MakeWeakCallback<const FEFBError&, const FEFBDocument&>([this](const FEFBError& Err, const FEFBDocument& Doc) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Doc); }); }), Options, DatabaseId);
}

UEFBFirestoreSetDocumentAction* UEFBFirestoreSetDocumentAction::SetDocument(UObject* WorldContextObject, const FString& InPath, const TMap<FString, FEFBValue>& InFields, FEFBWriteOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreSetDocumentAction* Node = NewObject<UEFBFirestoreSetDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->Fields = InFields; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreSetDocumentAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->SetDocument(DocumentPath, Fields, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), Options, DatabaseId);
}

UEFBFirestoreUpdateDocumentAction* UEFBFirestoreUpdateDocumentAction::UpdateDocument(UObject* WorldContextObject, const FString& InPath, const TMap<FString, FEFBValue>& InFields, const TArray<FEFBFieldTransform>& InTransforms, FEFBWriteOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreUpdateDocumentAction* Node = NewObject<UEFBFirestoreUpdateDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->Fields = InFields; Node->Transforms = InTransforms; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreUpdateDocumentAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->UpdateDocument(DocumentPath, Fields, Transforms, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), Options, DatabaseId);
}

UEFBFirestoreAddDocumentAction* UEFBFirestoreAddDocumentAction::AddDocument(UObject* WorldContextObject, const FString& InCollection, const TMap<FString, FEFBValue>& InFields, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreAddDocumentAction* Node = NewObject<UEFBFirestoreAddDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->CollectionPath = InCollection; Node->Fields = InFields; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreAddDocumentAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->AddDocument(CollectionPath, Fields, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& NewPath) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(NewPath); }); }), DatabaseId);
}

UEFBFirestoreDeleteDocumentAction* UEFBFirestoreDeleteDocumentAction::DeleteDocument(UObject* WorldContextObject, const FString& InPath, FEFBWriteOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreDeleteDocumentAction* Node = NewObject<UEFBFirestoreDeleteDocumentAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DocumentPath = InPath; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreDeleteDocumentAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->DeleteDocument(DocumentPath, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), Options, DatabaseId);
}

UEFBFirestoreCommitBatchAction* UEFBFirestoreCommitBatchAction::CommitBatch(UObject* WorldContextObject, const FEFBWriteBatch& InBatch, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreCommitBatchAction* Node = NewObject<UEFBFirestoreCommitBatchAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Batch = InBatch; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreCommitBatchAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->CommitBatch(Batch, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBFirestoreRunQueryAction* UEFBFirestoreRunQueryAction::RunQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& InQuery, FEFBQueryOptions InOptions, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreRunQueryAction* Node = NewObject<UEFBFirestoreRunQueryAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Query = InQuery; Node->Options = InOptions; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreRunQueryAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->RunQuery(Query, MakeWeakCallback<const FEFBError&, const FEFBQueryResult&>([this](const FEFBError& Err, const FEFBQueryResult& Res) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), Options, DatabaseId);
}

UEFBFirestoreRunAggregationAction* UEFBFirestoreRunAggregationAction::RunAggregationQuery(UObject* WorldContextObject, const FEFBFirestoreQuery& InQuery, const TArray<FEFBAggregationSpec>& InAggs, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreRunAggregationAction* Node = NewObject<UEFBFirestoreRunAggregationAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Query = InQuery; Node->Aggregations = InAggs; Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreRunAggregationAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->RunAggregationQuery(Query, Aggregations, MakeWeakCallback<const FEFBError&, const FEFBAggregationResult&>([this](const FEFBError& Err, const FEFBAggregationResult& Res) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), DatabaseId);
}

// ─── DATABASE ──────────────────────────────────────────────────────────────────

UEFBDatabaseGetValueAction* UEFBDatabaseGetValueAction::GetValue(UObject* WorldContextObject, const FString& InPath, bool bInShallow, float TimeoutSeconds)
{
	UEFBDatabaseGetValueAction* Node = NewObject<UEFBDatabaseGetValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->bShallow = bInShallow;
	return Node;
}
void UEFBDatabaseGetValueAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->GetValue(Path, MakeWeakCallback<const FEFBError&, const FEFBDatabaseSnapshot&>([this](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Snap); }); }), bShallow);
}

UEFBDatabaseSetValueAction* UEFBDatabaseSetValueAction::SetValue(UObject* WorldContextObject, const FString& InPath, const FEFBValue& InValue, float TimeoutSeconds)
{
	UEFBDatabaseSetValueAction* Node = NewObject<UEFBDatabaseSetValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->Value = InValue;
	return Node;
}
void UEFBDatabaseSetValueAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->SetValue(Path, Value, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBDatabaseUpdateChildrenAction* UEFBDatabaseUpdateChildrenAction::UpdateChildren(UObject* WorldContextObject, const FString& InPath, const TMap<FString, FEFBValue>& InUpdates, float TimeoutSeconds)
{
	UEFBDatabaseUpdateChildrenAction* Node = NewObject<UEFBDatabaseUpdateChildrenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->Updates = InUpdates;
	return Node;
}
void UEFBDatabaseUpdateChildrenAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->UpdateChildren(Path, Updates, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBDatabasePushValueAction* UEFBDatabasePushValueAction::PushValue(UObject* WorldContextObject, const FString& InPath, const FEFBValue& InValue, float TimeoutSeconds)
{
	UEFBDatabasePushValueAction* Node = NewObject<UEFBDatabasePushValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->Value = InValue;
	return Node;
}
void UEFBDatabasePushValueAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->PushValue(Path, Value, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Key) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Key); }); }));
}

UEFBDatabaseRemoveValueAction* UEFBDatabaseRemoveValueAction::RemoveValue(UObject* WorldContextObject, const FString& InPath, float TimeoutSeconds)
{
	UEFBDatabaseRemoveValueAction* Node = NewObject<UEFBDatabaseRemoveValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath;
	return Node;
}
void UEFBDatabaseRemoveValueAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->RemoveValue(Path, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBDatabaseQueryAction* UEFBDatabaseQueryAction::Query(UObject* WorldContextObject, const FString& InPath, const FEFBDatabaseQuery& InQuerySpec, float TimeoutSeconds)
{
	UEFBDatabaseQueryAction* Node = NewObject<UEFBDatabaseQueryAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath; Node->QuerySpec = InQuerySpec;
	return Node;
}
void UEFBDatabaseQueryAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->Query(Path, QuerySpec, MakeWeakCallback<const FEFBError&, const FEFBDatabaseSnapshot&>([this](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Snap); }); }));
}

// ─── STORAGE ───────────────────────────────────────────────────────────────────

UEFBStoragePutBytesAction* UEFBStoragePutBytesAction::PutBytes(UObject* WorldContextObject, const FString& InObjectPath, const TArray<uint8>& InBytes, FEFBTransferOptions InOptions, float TimeoutSeconds)
{
	UEFBStoragePutBytesAction* Node = NewObject<UEFBStoragePutBytesAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath; Node->Bytes = InBytes; Node->Options = InOptions;
	return Node;
}
void UEFBStoragePutBytesAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	TransferHandle = Storage->PutBytes(ObjectPath, Bytes,
		MakeWeakCallback<const FEFBError&, const FEFBStorageMetadata&>([this](const FEFBError& Err, const FEFBStorageMetadata& Meta) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Meta); }); }),
		Options,
		MakeWeakCallback<const FEFBTransferProgress&>([this](const FEFBTransferProgress& Prog) { OnProgress.Broadcast(Prog); }));
}

UEFBStoragePutFileAction* UEFBStoragePutFileAction::PutFile(UObject* WorldContextObject, const FString& InObjectPath, const FString& InLocalFilePath, FEFBTransferOptions InOptions, float TimeoutSeconds)
{
	UEFBStoragePutFileAction* Node = NewObject<UEFBStoragePutFileAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath; Node->LocalFilePath = InLocalFilePath; Node->Options = InOptions;
	return Node;
}
void UEFBStoragePutFileAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	TransferHandle = Storage->PutFile(ObjectPath, LocalFilePath,
		MakeWeakCallback<const FEFBError&, const FEFBStorageMetadata&>([this](const FEFBError& Err, const FEFBStorageMetadata& Meta) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Meta); }); }),
		Options,
		MakeWeakCallback<const FEFBTransferProgress&>([this](const FEFBTransferProgress& Prog) { OnProgress.Broadcast(Prog); }));
}

UEFBStorageGetBytesAction* UEFBStorageGetBytesAction::GetBytes(UObject* WorldContextObject, const FString& InObjectPath, FEFBTransferOptions InOptions, float TimeoutSeconds)
{
	UEFBStorageGetBytesAction* Node = NewObject<UEFBStorageGetBytesAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath; Node->Options = InOptions;
	return Node;
}
void UEFBStorageGetBytesAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	TransferHandle = Storage->GetBytes(ObjectPath,
		MakeWeakCallback<const FEFBError&, const TArray<uint8>&>([this](const FEFBError& Err, const TArray<uint8>& Data) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Data); }); }),
		Options,
		MakeWeakCallback<const FEFBTransferProgress&>([this](const FEFBTransferProgress& Prog) { OnProgress.Broadcast(Prog); }));
}

UEFBStorageGetFileAction* UEFBStorageGetFileAction::GetFile(UObject* WorldContextObject, const FString& InObjectPath, const FString& InLocalFilePath, FEFBTransferOptions InOptions, float TimeoutSeconds)
{
	UEFBStorageGetFileAction* Node = NewObject<UEFBStorageGetFileAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath; Node->LocalFilePath = InLocalFilePath; Node->Options = InOptions;
	return Node;
}
void UEFBStorageGetFileAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	TransferHandle = Storage->GetFile(ObjectPath, LocalFilePath,
		MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }),
		Options,
		MakeWeakCallback<const FEFBTransferProgress&>([this](const FEFBTransferProgress& Prog) { OnProgress.Broadcast(Prog); }));
}

UEFBStorageGetDownloadUrlAction* UEFBStorageGetDownloadUrlAction::GetDownloadUrl(UObject* WorldContextObject, const FString& InObjectPath, float TimeoutSeconds)
{
	UEFBStorageGetDownloadUrlAction* Node = NewObject<UEFBStorageGetDownloadUrlAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath;
	return Node;
}
void UEFBStorageGetDownloadUrlAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	Storage->GetDownloadUrl(ObjectPath, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Url) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Url); }); }));
}

UEFBStorageGetMetadataAction* UEFBStorageGetMetadataAction::GetMetadata(UObject* WorldContextObject, const FString& InObjectPath, float TimeoutSeconds)
{
	UEFBStorageGetMetadataAction* Node = NewObject<UEFBStorageGetMetadataAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath;
	return Node;
}
void UEFBStorageGetMetadataAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	Storage->GetMetadata(ObjectPath, MakeWeakCallback<const FEFBError&, const FEFBStorageMetadata&>([this](const FEFBError& Err, const FEFBStorageMetadata& Meta) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Meta); }); }));
}

UEFBStorageUpdateMetadataAction* UEFBStorageUpdateMetadataAction::UpdateMetadata(UObject* WorldContextObject, const FString& InObjectPath, const FEFBStorageMetadata& InMetadata, float TimeoutSeconds)
{
	UEFBStorageUpdateMetadataAction* Node = NewObject<UEFBStorageUpdateMetadataAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath; Node->Metadata = InMetadata;
	return Node;
}
void UEFBStorageUpdateMetadataAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	Storage->UpdateMetadata(ObjectPath, Metadata, MakeWeakCallback<const FEFBError&, const FEFBStorageMetadata&>([this](const FEFBError& Err, const FEFBStorageMetadata& Meta) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Meta); }); }));
}

UEFBStorageListAction* UEFBStorageListAction::ListObjects(UObject* WorldContextObject, const FString& InPrefix, int32 InMaxResults, const FString& InPageToken, bool bInIncludeMetadata, float TimeoutSeconds)
{
	UEFBStorageListAction* Node = NewObject<UEFBStorageListAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Prefix = InPrefix; Node->MaxResults = InMaxResults; Node->PageToken = InPageToken; Node->bIncludeMetadata = bInIncludeMetadata;
	return Node;
}
void UEFBStorageListAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	Storage->List(Prefix, MaxResults, PageToken, MakeWeakCallback<const FEFBError&, const FEFBStorageListResult&>([this](const FEFBError& Err, const FEFBStorageListResult& Res) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), bIncludeMetadata);
}

UEFBStorageDeleteObjectAction* UEFBStorageDeleteObjectAction::DeleteObject(UObject* WorldContextObject, const FString& InObjectPath, float TimeoutSeconds)
{
	UEFBStorageDeleteObjectAction* Node = NewObject<UEFBStorageDeleteObjectAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ObjectPath = InObjectPath;
	return Node;
}
void UEFBStorageDeleteObjectAction::ExecuteAction()
{
	UEFBStorageSubsystem* Storage = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!Storage) return;
	Storage->DeleteObject(ObjectPath, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

// ─── FUNCTIONS, REMOTE CONFIG, APP CHECK, MESSAGING, INSTALLATIONS, ERASURE ───

UEFBFunctionsCallAction* UEFBFunctionsCallAction::CallFunction(UObject* WorldContextObject, const FString& InName, const FEFBValue& InPayload, FEFBCallOptions InOptions, float TimeoutSeconds)
{
	UEFBFunctionsCallAction* Node = NewObject<UEFBFunctionsCallAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->FunctionName = InName; Node->Payload = InPayload; Node->Options = InOptions;
	return Node;
}
void UEFBFunctionsCallAction::ExecuteAction()
{
	UEFBFunctionsSubsystem* Fn = RequireGameInstanceSubsystem<UEFBFunctionsSubsystem>();
	if (!Fn) return;
	Fn->CallFunction(FunctionName, Payload, Options, MakeWeakCallback<const FEFBError&, const FEFBCallResult&>([this](const FEFBError& Err, const FEFBCallResult& Res) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Res); }); }));
}

UEFBFunctionsCallByUrlAction* UEFBFunctionsCallByUrlAction::CallFunctionByUrl(UObject* WorldContextObject, const FString& InUrl, const FEFBValue& InPayload, FEFBCallOptions InOptions, float TimeoutSeconds)
{
	UEFBFunctionsCallByUrlAction* Node = NewObject<UEFBFunctionsCallByUrlAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Url = InUrl; Node->Payload = InPayload; Node->Options = InOptions;
	return Node;
}
void UEFBFunctionsCallByUrlAction::ExecuteAction()
{
	UEFBFunctionsSubsystem* Fn = RequireGameInstanceSubsystem<UEFBFunctionsSubsystem>();
	if (!Fn) return;
	Fn->CallFunctionByUrl(Url, Payload, Options, MakeWeakCallback<const FEFBError&, const FEFBCallResult&>([this](const FEFBError& Err, const FEFBCallResult& Res) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Res); }); }));
}

UEFBRemoteConfigFetchAction* UEFBRemoteConfigFetchAction::Fetch(UObject* WorldContextObject, float InMinInterval, float TimeoutSeconds)
{
	UEFBRemoteConfigFetchAction* Node = NewObject<UEFBRemoteConfigFetchAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->MinIntervalOverride = InMinInterval;
	return Node;
}
void UEFBRemoteConfigFetchAction::ExecuteAction()
{
	UEFBRemoteConfigSubsystem* Rc = RequireGameInstanceSubsystem<UEFBRemoteConfigSubsystem>();
	if (!Rc) return;
	Rc->Fetch(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), MinIntervalOverride);
}

UEFBRemoteConfigActivateAction* UEFBRemoteConfigActivateAction::ActivateRemoteConfig(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBRemoteConfigActivateAction* Node = NewObject<UEFBRemoteConfigActivateAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBRemoteConfigActivateAction::ExecuteAction()
{
	UEFBRemoteConfigSubsystem* Rc = RequireGameInstanceSubsystem<UEFBRemoteConfigSubsystem>();
	if (!Rc) return;
	Rc->Activate(MakeWeakCallback<const FEFBError&, bool>([this](const FEFBError& Err, bool bChanged) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(bChanged); }); }));
}

UEFBRemoteConfigFetchAndActivateAction* UEFBRemoteConfigFetchAndActivateAction::FetchAndActivate(UObject* WorldContextObject, float InMinInterval, float TimeoutSeconds)
{
	UEFBRemoteConfigFetchAndActivateAction* Node = NewObject<UEFBRemoteConfigFetchAndActivateAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->MinIntervalOverride = InMinInterval;
	return Node;
}
void UEFBRemoteConfigFetchAndActivateAction::ExecuteAction()
{
	UEFBRemoteConfigSubsystem* Rc = RequireGameInstanceSubsystem<UEFBRemoteConfigSubsystem>();
	if (!Rc) return;
	Rc->FetchAndActivate(MakeWeakCallback<const FEFBError&, bool>([this](const FEFBError& Err, bool bChanged) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(bChanged); }); }), MinIntervalOverride);
}

UEFBAppCheckGetTokenAction* UEFBAppCheckGetTokenAction::GetAppCheckToken(UObject* WorldContextObject, bool bInForceRefresh, float TimeoutSeconds)
{
	UEFBAppCheckGetTokenAction* Node = NewObject<UEFBAppCheckGetTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->bForceRefresh = bInForceRefresh;
	return Node;
}
void UEFBAppCheckGetTokenAction::ExecuteAction()
{
	UEFBAppCheckSubsystem* Ac = RequireGameInstanceSubsystem<UEFBAppCheckSubsystem>();
	if (!Ac) return;
	Ac->GetAppCheckToken(bForceRefresh, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Tok) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Tok); }); }));
}

UEFBAppCheckGetLimitedUseTokenAction* UEFBAppCheckGetLimitedUseTokenAction::GetLimitedUseAppCheckToken(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBAppCheckGetLimitedUseTokenAction* Node = NewObject<UEFBAppCheckGetLimitedUseTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBAppCheckGetLimitedUseTokenAction::ExecuteAction()
{
	UEFBAppCheckSubsystem* Ac = RequireGameInstanceSubsystem<UEFBAppCheckSubsystem>();
	if (!Ac) return;
	Ac->GetLimitedUseAppCheckToken(MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Tok) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Tok); }); }));
}

UEFBMessagingRequestPermissionAction* UEFBMessagingRequestPermissionAction::RequestPermission(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBMessagingRequestPermissionAction* Node = NewObject<UEFBMessagingRequestPermissionAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBMessagingRequestPermissionAction::ExecuteAction()
{
	UEFBMessagingSubsystem* Msg = RequireGameInstanceSubsystem<UEFBMessagingSubsystem>();
	if (!Msg) return;
	Msg->RequestPermission(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBMessagingRegisterAction* UEFBMessagingRegisterAction::Register(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBMessagingRegisterAction* Node = NewObject<UEFBMessagingRegisterAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBMessagingRegisterAction::ExecuteAction()
{
	UEFBMessagingSubsystem* Msg = RequireGameInstanceSubsystem<UEFBMessagingSubsystem>();
	if (!Msg) return;
	Msg->Register(MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& RegId) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(RegId); }); }));
}

UEFBMessagingUnregisterAction* UEFBMessagingUnregisterAction::Unregister(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBMessagingUnregisterAction* Node = NewObject<UEFBMessagingUnregisterAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBMessagingUnregisterAction::ExecuteAction()
{
	UEFBMessagingSubsystem* Msg = RequireGameInstanceSubsystem<UEFBMessagingSubsystem>();
	if (!Msg) return;
	Msg->Unregister(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBMessagingSubscribeTopicAction* UEFBMessagingSubscribeTopicAction::SubscribeToTopic(UObject* WorldContextObject, const FString& InTopic, float TimeoutSeconds)
{
	UEFBMessagingSubscribeTopicAction* Node = NewObject<UEFBMessagingSubscribeTopicAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Topic = InTopic;
	return Node;
}
void UEFBMessagingSubscribeTopicAction::ExecuteAction()
{
	UEFBMessagingSubsystem* Msg = RequireGameInstanceSubsystem<UEFBMessagingSubsystem>();
	if (!Msg) return;
	Msg->SubscribeToTopic(Topic, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBMessagingUnsubscribeTopicAction* UEFBMessagingUnsubscribeTopicAction::UnsubscribeFromTopic(UObject* WorldContextObject, const FString& InTopic, float TimeoutSeconds)
{
	UEFBMessagingUnsubscribeTopicAction* Node = NewObject<UEFBMessagingUnsubscribeTopicAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Topic = InTopic;
	return Node;
}
void UEFBMessagingUnsubscribeTopicAction::ExecuteAction()
{
	UEFBMessagingSubsystem* Msg = RequireGameInstanceSubsystem<UEFBMessagingSubsystem>();
	if (!Msg) return;
	Msg->UnsubscribeFromTopic(Topic, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBInstallationsGetIdAction* UEFBInstallationsGetIdAction::GetInstallationId(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBInstallationsGetIdAction* Node = NewObject<UEFBInstallationsGetIdAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBInstallationsGetIdAction::ExecuteAction()
{
	UEFBInstallationsSubsystem* Inst = RequireGameInstanceSubsystem<UEFBInstallationsSubsystem>();
	if (!Inst) return;
	Inst->GetInstallationId(MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Fid) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Fid); }); }));
}

UEFBInstallationsGetTokenAction* UEFBInstallationsGetTokenAction::GetInstallationToken(UObject* WorldContextObject, bool bInForceRefresh, float TimeoutSeconds)
{
	UEFBInstallationsGetTokenAction* Node = NewObject<UEFBInstallationsGetTokenAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->bForceRefresh = bInForceRefresh;
	return Node;
}
void UEFBInstallationsGetTokenAction::ExecuteAction()
{
	UEFBInstallationsSubsystem* Inst = RequireGameInstanceSubsystem<UEFBInstallationsSubsystem>();
	if (!Inst) return;
	Inst->GetInstallationToken(bForceRefresh, MakeWeakCallback<const FEFBError&, const FString&>([this](const FEFBError& Err, const FString& Tok) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Tok); }); }));
}

UEFBInstallationsDeleteAction* UEFBInstallationsDeleteAction::DeleteInstallation(UObject* WorldContextObject, float TimeoutSeconds)
{
	UEFBInstallationsDeleteAction* Node = NewObject<UEFBInstallationsDeleteAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	return Node;
}
void UEFBInstallationsDeleteAction::ExecuteAction()
{
	UEFBInstallationsSubsystem* Inst = RequireGameInstanceSubsystem<UEFBInstallationsSubsystem>();
	if (!Inst) return;
	Inst->DeleteInstallation(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBDeleteUserAndDataAction* UEFBDeleteUserAndDataAction::DeleteUserAndData(UObject* WorldContextObject, const TArray<FString>& InExtraBoards, float TimeoutSeconds)
{
	UEFBDeleteUserAndDataAction* Node = NewObject<UEFBDeleteUserAndDataAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->ExtraLeaderboardIds = InExtraBoards;
	return Node;
}
void UEFBDeleteUserAndDataAction::ExecuteAction()
{
	UEFBPlatformProvider* Provider = RequireGameInstanceSubsystem<UEFBPlatformProvider>();
	if (!Provider) return;
	Provider->DeleteUserAndData(MakeWeakCallback<const FEFBBatchResult&>([this](const FEFBBatchResult& BatchRes)
	{
		if (FinishAction())
		{
			OnCompleted.Broadcast(BatchRes);
		}
	}), ExtraLeaderboardIds);
}

// ─── ADDITIONAL CLIENT ACTIONS (AUTH / FIRESTORE / DATABASE / STORAGE) ─────────

UEFBAuthReauthenticateAction* UEFBAuthReauthenticateAction::ReauthenticateWithCredential(UObject* WorldContextObject, const FEFBCredential& InCred, float TimeoutSeconds)
{
	UEFBAuthReauthenticateAction* Node = NewObject<UEFBAuthReauthenticateAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Credential = InCred;
	return Node;
}
void UEFBAuthReauthenticateAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->Reauthenticate(Credential, MakeWeakCallback<const FEFBError&, const FEFBUser&>([this](const FEFBError& Err, const FEFBUser& U) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(U); }); }));
}

UEFBAuthSendVerifyAndChangeEmailAction* UEFBAuthSendVerifyAndChangeEmailAction::SendVerifyAndChangeEmail(UObject* WorldContextObject, const FString& InNewEmail, float TimeoutSeconds)
{
	UEFBAuthSendVerifyAndChangeEmailAction* Node = NewObject<UEFBAuthSendVerifyAndChangeEmailAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->NewEmail = InNewEmail;
	return Node;
}
void UEFBAuthSendVerifyAndChangeEmailAction::ExecuteAction()
{
	UEFBAuthSubsystem* Auth = RequireGameInstanceSubsystem<UEFBAuthSubsystem>();
	if (!Auth) return;
	Auth->SendVerifyAndChangeEmail(NewEmail, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBFirestoreSetNetworkEnabledAction* UEFBFirestoreSetNetworkEnabledAction::SetNetworkEnabled(UObject* WorldContextObject, bool bInEnabled, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreSetNetworkEnabledAction* Node = NewObject<UEFBFirestoreSetNetworkEnabledAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->bEnabled = bInEnabled;
	Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreSetNetworkEnabledAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->SetNetworkEnabled(bEnabled, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBFirestoreWaitForPendingWritesAction* UEFBFirestoreWaitForPendingWritesAction::WaitForPendingWrites(UObject* WorldContextObject, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreWaitForPendingWritesAction* Node = NewObject<UEFBFirestoreWaitForPendingWritesAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreWaitForPendingWritesAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->WaitForPendingWrites(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBFirestoreClearPersistenceAction* UEFBFirestoreClearPersistenceAction::ClearPersistence(UObject* WorldContextObject, const FString& InDb, float TimeoutSeconds)
{
	UEFBFirestoreClearPersistenceAction* Node = NewObject<UEFBFirestoreClearPersistenceAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->DatabaseId = InDb;
	return Node;
}
void UEFBFirestoreClearPersistenceAction::ExecuteAction()
{
	UEFBFirestoreSubsystem* Fs = RequireGameInstanceSubsystem<UEFBFirestoreSubsystem>();
	if (!Fs) return;
	Fs->ClearPersistence(MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }), DatabaseId);
}

UEFBDatabaseSetPriorityAction* UEFBDatabaseSetPriorityAction::SetPriority(UObject* WorldContextObject, const FString& InPath, const FEFBValue& InPriority, float TimeoutSeconds)
{
	UEFBDatabaseSetPriorityAction* Node = NewObject<UEFBDatabaseSetPriorityAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath;
	Node->Priority = InPriority;
	return Node;
}
void UEFBDatabaseSetPriorityAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->SetPriority(Path, Priority, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBDatabaseOnDisconnectSetValueAction* UEFBDatabaseOnDisconnectSetValueAction::OnDisconnectSetValue(UObject* WorldContextObject, const FString& InPath, const FEFBValue& InValue, float TimeoutSeconds)
{
	UEFBDatabaseOnDisconnectSetValueAction* Node = NewObject<UEFBDatabaseOnDisconnectSetValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath;
	Node->Value = InValue;
	return Node;
}
void UEFBDatabaseOnDisconnectSetValueAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->OnDisconnectSetValue(Path, Value, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBDatabaseOnDisconnectRemoveValueAction* UEFBDatabaseOnDisconnectRemoveValueAction::OnDisconnectRemoveValue(UObject* WorldContextObject, const FString& InPath, float TimeoutSeconds)
{
	UEFBDatabaseOnDisconnectRemoveValueAction* Node = NewObject<UEFBDatabaseOnDisconnectRemoveValueAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath;
	return Node;
}
void UEFBDatabaseOnDisconnectRemoveValueAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->OnDisconnectRemoveValue(Path, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBDatabaseOnDisconnectCancelAction* UEFBDatabaseOnDisconnectCancelAction::OnDisconnectCancel(UObject* WorldContextObject, const FString& InPath, float TimeoutSeconds)
{
	UEFBDatabaseOnDisconnectCancelAction* Node = NewObject<UEFBDatabaseOnDisconnectCancelAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Path = InPath;
	return Node;
}
void UEFBDatabaseOnDisconnectCancelAction::ExecuteAction()
{
	UEFBDatabaseSubsystem* Db = RequireGameInstanceSubsystem<UEFBDatabaseSubsystem>();
	if (!Db) return;
	Db->OnDisconnectCancel(Path, MakeWeakCallback<const FEFBError&>([this](const FEFBError& Err) { CompleteSimple(Err, OnSuccess); }));
}

UEFBStorageListAllAction* UEFBStorageListAllAction::ListAllObjects(UObject* WorldContextObject, const FString& InPrefix, bool bInIncludeMetadata, bool bInRecursive, float TimeoutSeconds)
{
	UEFBStorageListAllAction* Node = NewObject<UEFBStorageListAllAction>();
	Node->InitAsyncAction(WorldContextObject, TimeoutSeconds);
	Node->Prefix = InPrefix;
	Node->bIncludeMetadata = bInIncludeMetadata;
	Node->bRecursive = bInRecursive;
	return Node;
}
void UEFBStorageListAllAction::ExecuteAction()
{
	UEFBStorageSubsystem* St = RequireGameInstanceSubsystem<UEFBStorageSubsystem>();
	if (!St) return;
	St->ListAll(Prefix, MakeWeakCallback<const FEFBError&, const FEFBStorageListResult&>([this](const FEFBError& Err, const FEFBStorageListResult& Res) { CompleteFromFirebaseError(Err, [&]() { OnSuccess.Broadcast(Res); }); }), bIncludeMetadata, bRecursive);
}
