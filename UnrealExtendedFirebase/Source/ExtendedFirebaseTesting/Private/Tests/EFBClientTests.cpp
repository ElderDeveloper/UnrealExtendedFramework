// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Ticker.h"
#include "Core/EFBAdminClient.h"
#include "Crypto/EFBJwt.h"
#include "EFBAppCheckSubsystem.h"
#include "EFBAppSubsystem.h"
#include "EFBAuthSubsystem.h"
#include "EFBCrashlyticsSubsystem.h"
#include "EFBDatabaseSubsystem.h"
#include "EFBFirestoreSubsystem.h"
#include "EFBFunctionsSubsystem.h"
#include "EFBInstallationsSubsystem.h"
#include "EFBJwtDecode.h"
#include "EFBMessages.h"
#include "EFBMessagingSubsystem.h"
#include "EFBRemoteConfigSubsystem.h"
#include "EFBStorageSubsystem.h"
#include "EFBTags.h"
#include "EFBTestHarness.h"
#include "HAL/FileManager.h"
#include "Http/EFHttpMock.h"
#include "Messages/EFMessageSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/Paths.h"
#include "Status/EFServiceStatus.h"

namespace
{
	FString MakeFakeJwt(const FString& Uid, const FString& Provider = TEXT("anonymous"), const FString& ExtraClaims = FString())
	{
		const FString Header = EFBJwtDecode::Base64UrlEncodeString(TEXT("{\"alg\":\"RS256\",\"typ\":\"JWT\"}"));
		FString Body = FString::Printf(TEXT("{\"sub\":\"%s\",\"iat\":1700000000,\"exp\":1700003600,\"auth_time\":1700000000,\"firebase\":{\"sign_in_provider\":\"%s\"}"), *Uid, *Provider);
		if (!ExtraClaims.IsEmpty())
		{
			Body += TEXT(",") + ExtraClaims;
		}
		Body += TEXT("}");
		return Header + TEXT(".") + EFBJwtDecode::Base64UrlEncodeString(Body) + TEXT(".fakesig");
	}

	/** Captures all log lines during a scope to assert zero secret leakage (§2.3 rule 10, §16.1). */
	class FEFBLogCaptureDevice final : public FOutputDevice
	{
	public:
		TArray<FString> Lines;

		FEFBLogCaptureDevice()
		{
			if (GLog)
			{
				GLog->AddOutputDevice(this);
			}
		}

		virtual ~FEFBLogCaptureDevice() override
		{
			if (GLog)
			{
				GLog->RemoveOutputDevice(this);
			}
		}

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			(void)Verbosity;
			(void)Category;
			if (V)
			{
				Lines.Add(FString(V));
			}
		}

		bool ContainsAny(const FString& Needle) const
		{
			for (const FString& Line : Lines)
			{
				if (Line.Contains(Needle))
				{
					return true;
				}
			}
			return false;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBClientAppAndAuthTest,
	"UnrealExtendedFirebase.Client.AppAndAuth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBClientAppAndAuthTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Harness;
	UEFBAppSubsystem* App = Harness.Get<UEFBAppSubsystem>();
	UEFBAuthSubsystem* Auth = Harness.Get<UEFBAuthSubsystem>();
	TestNotNull(TEXT("App subsystem"), App);
	TestNotNull(TEXT("Auth subsystem"), Auth);
	if (!App || !Auth) return false;

	// 1. Starting state queues WhenReady up to MaxCallsWhileStarting, then rejects overflow with ResourceExhausted (§11.4)
	App->SetStateForTesting(EEFServiceState::Starting);
	int32 ReadyCount = 0;
	int32 ExhaustedCount = 0;
	const int32 Cap = UEFBSettings::Get() ? UEFBSettings::Get()->MaxCallsWhileStarting : 64;
	for (int32 i = 0; i < Cap + 3; ++i)
	{
		App->WhenReady([&ReadyCount, &ExhaustedCount](const FEFBError& Err)
		{
			if (Err.IsOk()) ++ReadyCount;
			else if (Err.HasCode(EFBResultCodes::ResourceExhausted)) ++ExhaustedCount;
		});
	}
	Harness.PumpTicks(4);
	TestEqual(TEXT("Overflow calls rejected while Starting"), ExhaustedCount, 3);
	TestEqual(TEXT("Queued calls waiting"), ReadyCount, 0);

	App->SetStateForTesting(EEFServiceState::Ready);
	Harness.PumpTicks(4);
	TestEqual(TEXT("All queued calls flushed on Ready"), ReadyCount, Cap);

	// 2. Anonymous sign-in + persisted session restore + fingerprint mismatch check (§8.2, §11.5)
	Auth->SignOut();
	const FString FakeIdTok = MakeFakeJwt(TEXT("uid-anon-1"), TEXT("anonymous"));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:signUp"), 200,
		FString::Printf(TEXT("{\"idToken\":\"%s\",\"refreshToken\":\"ref-tok-1\",\"expiresIn\":\"3600\",\"localId\":\"uid-anon-1\"}"), *FakeIdTok));

	bool bSignedInDone = false;
	FEFBUser SignedUser;
	FEFBSignInOptions SignInOpts;
	SignInOpts.AccountFingerprint = TEXT("steam-fp-A");
	Auth->SignInAnonymously([&](const FEFBError& Err, const FEFBUser& User)
	{
		bSignedInDone = Err.IsOk();
		SignedUser = User;
	}, SignInOpts);
	TestFalse(TEXT("SignInAnonymously never completes synchronously"), bSignedInDone);
	Harness.PumpTicks(6);
	TestTrue(TEXT("SignInAnonymously succeeded"), bSignedInDone);
	TestEqual(TEXT("Signed-in uid"), SignedUser.Uid, TEXT("uid-anon-1"));
	TestTrue(TEXT("IsSignedIn"), Auth->IsSignedIn());

	// 3. ID token refresh when clock advances past margin (§11.5, §11.12)
	const FString RefreshedTok = MakeFakeJwt(TEXT("uid-anon-1"), TEXT("anonymous"), TEXT("\"tier\":\"gold\""));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("securetoken.googleapis.com"), 200,
		FString::Printf(TEXT("{\"id_token\":\"%s\",\"refresh_token\":\"ref-tok-2\",\"expires_in\":\"3600\"}"), *RefreshedTok));

	Harness.Clock->AdvanceSeconds(3500.0); // past 3600 - 300s margin
	FString ReceivedToken;
	Auth->GetIdToken(false, [&](const FEFBError& Err, const FString& Tok)
	{
		if (Err.IsOk()) ReceivedToken = Tok;
	});
	Harness.PumpTicks(6);
	TestEqual(TEXT("Refreshed ID token returned"), ReceivedToken, RefreshedTok);

	// 4. Link conflict maps to CredentialAlreadyInUse (§8.2)
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:signInWithIdp"), 400,
		TEXT("{\"error\":{\"code\":400,\"message\":\"FEDERATED_USER_ID_ALREADY_LINKED\"}}"));
	FEFBError LinkErr;
	Auth->LinkWithCredential(FEFBCredential::MakeIdpToken(TEXT("google.com"), TEXT("fake-google-id-tok")),
		[&](const FEFBError& Err, const FEFBUser&) { LinkErr = Err; });
	Harness.PumpTicks(6);
	TestEqual(TEXT("Link conflict code"), LinkErr.Result.Code, FString(EFBResultCodes::CredentialAlreadyInUse));

	// 4b. Matching fingerprint restores saved session; mismatched fingerprint signs out and clears persisted session (§11.5)
	const bool bRestoredMatch = Auth->TryRestoreSavedSession(TEXT("steam-fp-A"));
	TestTrue(TEXT("Matching fingerprint restores saved session"), bRestoredMatch);
	const bool bRestoredMismatch = Auth->TryRestoreSavedSession(TEXT("steam-fp-B"));
	TestFalse(TEXT("Mismatched fingerprint rejects saved session"), bRestoredMismatch);
	TestFalse(TEXT("Mismatched fingerprint signs out active session"), Auth->IsSignedIn());
	TestFalse(TEXT("Persisted session cleared after mismatch"), Auth->TryRestoreSavedSession(TEXT("steam-fp-A")));

	// 5. Credential provider request + late answer drop (§8.2, §11.5)
	Auth->SignOut();
	int32 ProviderCalls = 0;
	TFunction<void(const FEFBError&, const FEFBCredential&)> CapturedSubmit;
	Auth->SetCredentialProvider([&](TFunction<void(const FEFBError&, const FEFBCredential&)> Submit)
	{
		++ProviderCalls;
		CapturedSubmit = MoveTemp(Submit);
	});
	const FString CustomIdTok = MakeFakeJwt(TEXT("steam:76561198000000001"), TEXT("custom"));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:signInWithCustomToken"), 200,
		FString::Printf(TEXT("{\"idToken\":\"%s\",\"refreshToken\":\"ref-custom\",\"expiresIn\":\"3600\",\"localId\":\"steam:76561198000000001\"}"), *CustomIdTok));

	FEFBUser CustomUser;
	Auth->RequestSignInFromCredentialProvider([&](const FEFBError& Err, const FEFBUser& U)
	{
		if (Err.IsOk()) CustomUser = U;
	});
	TestEqual(TEXT("Credential provider invoked once"), ProviderCalls, 1);
	if (CapturedSubmit)
	{
		CapturedSubmit(FEFBError::Ok(EEFBService::Auth), FEFBCredential::MakeCustomToken(TEXT("fake-custom-jwt")));
		CapturedSubmit(FEFBError::Ok(EEFBService::Auth), FEFBCredential::MakeCustomToken(TEXT("duplicate-jwt")));
	}
	Harness.PumpTicks(8);
	TestEqual(TEXT("Custom token user signed in"), CustomUser.Uid, TEXT("steam:76561198000000001"));

	Auth->SignOut();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBClientFirestoreAndDatabaseTest,
	"UnrealExtendedFirebase.Client.FirestoreAndDatabase",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBClientFirestoreAndDatabaseTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Harness;
	UEFBFirestoreSubsystem* Fs = Harness.Get<UEFBFirestoreSubsystem>();
	UEFBDatabaseSubsystem* Db = Harness.Get<UEFBDatabaseSubsystem>();
	TestNotNull(TEXT("Firestore subsystem"), Fs);
	TestNotNull(TEXT("Database subsystem"), Db);
	if (!Fs || !Db) return false;

	// 1. Firestore GetDocument validation + success
	FEFBError InvalidPathErr;
	Fs->GetDocument(TEXT("players"), [&](const FEFBError& Err, const FEFBDocument&) { InvalidPathErr = Err; });
	Harness.PumpTicks(4);
	TestEqual(TEXT("Odd-segment doc path rejected"), InvalidPathErr.Result.Code, FString(EFBResultCodes::InvalidArgument));

	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/documents/players/p1"), 200,
		TEXT("{\"name\":\"projects/demo-efb-test/databases/(default)/documents/players/p1\",\"fields\":{\"score\":{\"integerValue\":\"42\"}}}"));
	FEFBDocument LoadedDoc;
	Fs->GetDocument(TEXT("players/p1"), [&](const FEFBError& Err, const FEFBDocument& Doc)
	{
		if (Err.IsOk()) LoadedDoc = Doc;
	});
	Harness.PumpTicks(6);
	TestTrue(TEXT("Firestore doc exists"), LoadedDoc.bExists);
	TestEqual(TEXT("Firestore doc score"), LoadedDoc.GetField(TEXT("score")).AsInt64(), 42LL);

	// 2. Firestore AddDocument generates client AutoId with exists=false; ALREADY_EXISTS on retry counts as Applied (§11.3)
	Harness.Get<UEFBAppSubsystem>()->GetRestClient()->SetDefaultMaxRetries(2);
	Mock->AddResponse(EEFHttpVerb::Patch, TEXT("/documents/runs/"), 503,
		TEXT("{\"error\":{\"code\":503,\"message\":\"Transient\",\"status\":\"UNAVAILABLE\"}}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Patch, TEXT("/documents/runs/"), 409,
		TEXT("{\"error\":{\"code\":409,\"message\":\"Document already exists\",\"status\":\"ALREADY_EXISTS\"}}"), {}, /*bOnce=*/true);
	FString AddedPath;
	TMap<FString, FEFBValue> AddFields;
	AddFields.Add(TEXT("tag"), FEFBValue::MakeString(TEXT("ok")));
	Fs->AddDocument(TEXT("runs"), AddFields, [&](const FEFBError& Err, const FString& NewPath)
	{
		if (Err.IsOk()) AddedPath = NewPath;
	});
	Harness.PumpTicks(30, 0.25f);
	TestTrue(TEXT("AddDocument succeeded after 503 -> ALREADY_EXISTS retry"), AddedPath.StartsWith(TEXT("runs/")));
	Harness.Get<UEFBAppSubsystem>()->GetRestClient()->SetDefaultMaxRetries(0);

	// 3. Firestore Transaction rolls back when mutator returns error (§11.7)
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":beginTransaction"), 200, TEXT("{\"transaction\":\"tx-rb-1\"}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":batchGet"), 200,
		TEXT("[{\"found\":{\"name\":\"projects/demo-efb-test/databases/(default)/documents/wallets/u1\",\"fields\":{\"coins\":{\"integerValue\":\"5\"}}}}]"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":rollback"), 200, TEXT("{}"), {}, true);
	FEFBError TxErr;
	Fs->RunTransaction({ TEXT("wallets/u1") },
		[](const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch&) -> FEFBError
		{
			const FEFBDocument* Doc = Reads.Find(TEXT("wallets/u1"));
			if (!Doc || Doc->GetField(TEXT("coins")).AsInt64() < 100)
			{
				return FEFBError::Make(EEFBService::Firestore, EFBResultCodes::FailedPrecondition, TEXT("Insufficient coins"));
			}
			return FEFBError::Ok(EEFBService::Firestore);
		},
		[&](const FEFBError& Err) { TxErr = Err; });
	Harness.PumpTicks(10);
	TestEqual(TEXT("Transaction returned mutator FailedPrecondition"), TxErr.Result.Code, FString(EFBResultCodes::FailedPrecondition));
	TestEqual(TEXT("Firestore rollback endpoint called"), Mock->CountRequests(TEXT(":rollback")), 1);

	// 4. RTDB query client-side sorting (§8.4)
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("scores.json"), 200,
		TEXT("{\"c\":{\"score\":30},\"a\":{\"score\":10},\"b\":{\"score\":20}}"));
	FEFBDatabaseQuery DbQ;
	DbQ.OrderBy = EEFBDatabaseOrderBy::Child;
	DbQ.OrderByChildPath = TEXT("score");
	FEFBDatabaseSnapshot QSnap;
	Db->Query(TEXT("scores"), DbQ, [&](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap)
	{
		if (Err.IsOk()) QSnap = Snap;
	});
	Harness.PumpTicks(6);
	TestEqual(TEXT("Ordered child count"), QSnap.OrderedChildKeys.Num(), 3);
	if (QSnap.OrderedChildKeys.Num() == 3)
	{
		TestEqual(TEXT("Ordered[0]"), QSnap.OrderedChildKeys[0], TEXT("a"));
		TestEqual(TEXT("Ordered[1]"), QSnap.OrderedChildKeys[1], TEXT("b"));
		TestEqual(TEXT("Ordered[2]"), QSnap.OrderedChildKeys[2], TEXT("c"));
	}

	// 5. RTDB ETag 412 transaction retry without extra GET (§8.4, §11.7)
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("counter.json"), 200, TEXT("10"), { { TEXT("ETag"), TEXT("etag-1") } }, true);
	Mock->AddResponse(EEFHttpVerb::Put, TEXT("counter.json"), 412, TEXT("15"), { { TEXT("ETag"), TEXT("etag-2") } }, true);
	Mock->AddResponse(EEFHttpVerb::Put, TEXT("counter.json"), 200, TEXT("16"), { { TEXT("ETag"), TEXT("etag-3") } }, true);

	FEFBDatabaseSnapshot TxSnap;
	int32 MutatorRuns = 0;
	Db->RunTransaction(TEXT("counter"),
		[&MutatorRuns](const FEFBValue& Current, FEFBValue& OutNext) -> bool
		{
			++MutatorRuns;
			OutNext = FEFBValue::MakeInt64(Current.AsInt64() + 1);
			return true;
		},
		[&](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap)
		{
			if (Err.IsOk()) TxSnap = Snap;
		});
	Harness.PumpTicks(10);
	TestEqual(TEXT("ETag mutator ran twice (initial + 412 retry)"), MutatorRuns, 2);
	TestEqual(TEXT("ETag transaction final value"), TxSnap.Value.AsInt64(), 16LL);

	// 6. RTDB SSE multi-chunk streaming listener: put + slash-key patch + keep-alive + cancel -> PermissionDenied (§8.4, §11.6)
	Mock->AddStreamResponse(EEFHttpVerb::Get, TEXT("live/room.json"), 200, {
		TEXT("event: put\nda"),
		TEXT("ta: {\"path\":\"/\",\"data\":{\"hp\":100,\"stats\":{\"mp\":50}}}\n\n"),
		TEXT("event: keep-alive\ndata: null\n\n"),
		TEXT("event: patch\ndata: {\"path\":\"/\",\"data\":{\"hp\":80,\"stats/mp\":35}}\n\n"),
		TEXT("event: cancel\ndata: null\n\n")
	});

	TArray<int64> ObservedHp;
	int64 ObservedNestedMp = -1;
	FEFBError StreamEndErr;
	FEFBListenerHandle SseHandle = Db->ListenToPath(nullptr, TEXT("live/room"), [&](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap)
	{
		if (Err.IsOk())
		{
			if (const FEFBValue* Hp = Snap.Value.AsMap().Find(TEXT("hp")))
			{
				ObservedHp.Add(Hp->AsInt64());
			}
			if (const FEFBValue* Stats = Snap.Value.AsMap().Find(TEXT("stats")))
			{
				if (const FEFBValue* Mp = Stats->AsMap().Find(TEXT("mp")))
				{
					ObservedNestedMp = Mp->AsInt64();
				}
			}
		}
		else
		{
			StreamEndErr = Err;
		}
	});
	Harness.PumpTicks(12);
	TestEqual(TEXT("SSE delivered put + patch snapshots"), ObservedHp.Num(), 2);
	if (ObservedHp.Num() == 2)
	{
		TestEqual(TEXT("SSE put hp"), ObservedHp[0], 100LL);
		TestEqual(TEXT("SSE patch hp"), ObservedHp[1], 80LL);
		TestEqual(TEXT("SSE slash-key patch updated nested stats/mp"), ObservedNestedMp, 35LL);
	}
	TestEqual(TEXT("SSE cancel mapped to PermissionDenied"), StreamEndErr.Result.Code, FString(EFBResultCodes::PermissionDenied));
	SseHandle.Remove();

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBClientStorageFunctionsConfigTest,
	"UnrealExtendedFirebase.Client.StorageFunctionsConfigAndServices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBClientStorageFunctionsConfigTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Harness;
	UEFBStorageSubsystem* Storage = Harness.Get<UEFBStorageSubsystem>();
	UEFBFunctionsSubsystem* Functions = Harness.Get<UEFBFunctionsSubsystem>();
	UEFBInstallationsSubsystem* Installations = Harness.Get<UEFBInstallationsSubsystem>();
	UEFBRemoteConfigSubsystem* RC = Harness.Get<UEFBRemoteConfigSubsystem>();
	UEFBAppCheckSubsystem* AppCheck = Harness.Get<UEFBAppCheckSubsystem>();
	UEFBMessagingSubsystem* Messaging = Harness.Get<UEFBMessagingSubsystem>();
	UEFBCrashlyticsSubsystem* Crashlytics = Harness.Get<UEFBCrashlyticsSubsystem>();

	TestNotNull(TEXT("Storage"), Storage);
	TestNotNull(TEXT("Functions"), Functions);
	TestNotNull(TEXT("Installations"), Installations);
	TestNotNull(TEXT("RemoteConfig"), RC);
	TestNotNull(TEXT("AppCheck"), AppCheck);
	TestNotNull(TEXT("Messaging"), Messaging);
	TestNotNull(TEXT("Crashlytics"), Crashlytics);
	if (!Storage || !Functions || !Installations || !RC || !AppCheck || !Messaging || !Crashlytics) return false;

	// 1. Storage multipart upload (<= 256 KiB) + GetFile temp+rename (§8.5)
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("firebasestorage.googleapis.com/v0/b/"), 200,
		TEXT("{\"name\":\"saves/slot0.bin\",\"bucket\":\"demo-efb-test.firebasestorage.app\",\"size\":\"4\",\"contentType\":\"application/octet-stream\"}"), {}, true);
	FEFBStorageMetadata UploadedMeta;
	const TArray<uint8> UploadPayload = { 1, 2, 3, 4 };
	Storage->PutBytes(TEXT("saves/slot0.bin"), UploadPayload, [&](const FEFBError& Err, const FEFBStorageMetadata& Meta)
	{
		if (Err.IsOk()) UploadedMeta = Meta;
	});
	Harness.PumpTicks(8);
	TestEqual(TEXT("Uploaded object name"), UploadedMeta.Name, TEXT("saves/slot0.bin"));

	// GetFile writes to temp and renames cleanly
	Mock->AddBinaryResponse(EEFHttpVerb::Get, TEXT("alt=media"), 200, { 0x55, 0x45, 0x46, 0x21 });
	const FString TargetFile = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ExtendedFirebase"), TEXT("test_download_slot0.bin"));
	IFileManager::Get().Delete(*TargetFile);
	bool bDownloadOk = false;
	Storage->GetFile(TEXT("saves/slot0.bin"), TargetFile, [&](const FEFBError& Err) { bDownloadOk = Err.IsOk(); });
	Harness.PumpTicks(8);
	TestTrue(TEXT("GetFile succeeded"), bDownloadOk);
	TArray<uint8> DiskBytes;
	TestTrue(TEXT("Downloaded file exists on disk"), FFileHelper::LoadFileToArray(DiskBytes, *TargetFile));
	TestEqual(TEXT("Downloaded byte count"), DiskBytes.Num(), 4);
	IFileManager::Get().Delete(*TargetFile);

	// 2. Cloud Functions callable + body error.status wins over HTTP 200 (§7.3, §8.6)
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("/echoScore"), 200,
		TEXT("{\"result\":{\"accepted\":true,\"rank\":{\"@type\":\"type.googleapis.com/google.protobuf.Int64Value\",\"value\":\"7\"}}}"));
	FEFBCallResult CallRes;
	TMap<FString, FEFBValue> CallPayload;
	CallPayload.Add(TEXT("score"), FEFBValue::MakeInt64(999));
	Functions->CallFunction(TEXT("echoScore"), FEFBValue::MakeMap(CallPayload), FEFBCallOptions(),
		[&](const FEFBError& Err, const FEFBCallResult& Res)
		{
			if (Err.IsOk()) CallRes = Res;
		});
	Harness.PumpTicks(8);
	TestEqual(TEXT("Callable int64 unwrapped"), CallRes.Data.AsMap().FindRef(TEXT("rank")).AsInt64(), 7LL);

	Mock->AddResponse(EEFHttpVerb::Post, TEXT("/failBody"), 200,
		TEXT("{\"error\":{\"status\":\"PERMISSION_DENIED\",\"message\":\"Denied by function\"}}"));
	FEFBError CallableErr;
	Functions->CallFunction(TEXT("failBody"), FEFBValue::MakeNull(), FEFBCallOptions(),
		[&](const FEFBError& Err, const FEFBCallResult&) { CallableErr = Err; });
	Harness.PumpTicks(8);
	TestEqual(TEXT("Callable body error.status wins over HTTP 200"), CallableErr.Result.Code, FString(EFBResultCodes::PermissionDenied));

	// 3. Installations register + Remote Config fetch + manual Activate + getters (§8.7, §8.12)
	Installations->ClearCachedRecordForTesting();
	RC->ResetCacheForTesting();
	RC->SetDefaults({ { TEXT("motd"), TEXT("default_hi") }, { TEXT("max_players"), TEXT("4") } });
	TestEqual(TEXT("Default value before fetch"), RC->GetString(TEXT("motd")), TEXT("default_hi"));

	Mock->AddResponse(EEFHttpVerb::Post, TEXT("firebaseinstallations.googleapis.com"), 200,
		TEXT("{\"fid\":\"cABCDEFGHIJKLMNOPQRSTU\",\"refreshToken\":\"fis-ref-1\",\"authToken\":{\"token\":\"fis-tok-1\",\"expiresIn\":\"604800s\"}}"));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("firebaseremoteconfig.googleapis.com"), 200,
		TEXT("{\"state\":\"UPDATE\",\"entries\":{\"motd\":\"hello_remote\",\"max_players\":\"16\",\"feature_x\":\"true\"}}"),
		{ { TEXT("ETag"), TEXT("etag-rc-1") } });

	// Concurrent Fetch() calls coalesce to a single HTTP fetch request (§8.7)
	bool bFetchOk1 = false, bFetchOk2 = false;
	const int32 RcReqsBefore = Mock->CountRequests(TEXT("firebaseremoteconfig.googleapis.com"));
	RC->Fetch([&](const FEFBError& Err) { bFetchOk1 = Err.IsOk(); }, 0.f);
	RC->Fetch([&](const FEFBError& Err) { bFetchOk2 = Err.IsOk(); }, 0.f);
	Harness.PumpTicks(10);
	TestTrue(TEXT("Remote Config concurrent fetch 1 succeeded"), bFetchOk1);
	TestTrue(TEXT("Remote Config concurrent fetch 2 coalesced and succeeded"), bFetchOk2);
	TestEqual(TEXT("Concurrent Remote Config Fetch coalesced to 1 HTTP request"), Mock->CountRequests(TEXT("firebaseremoteconfig.googleapis.com")) - RcReqsBefore, 1);
	TestEqual(TEXT("Unactivated value stays default"), RC->GetString(TEXT("motd")), TEXT("default_hi"));

	bool bActivatedChanged = false;
	RC->Activate([&](const FEFBError& Err, bool bChanged) { if (Err.IsOk()) bActivatedChanged = bChanged; });
	Harness.PumpTicks(6);
	TestTrue(TEXT("Activate reported changed"), bActivatedChanged);
	TestEqual(TEXT("Activated string"), RC->GetString(TEXT("motd")), TEXT("hello_remote"));
	TestEqual(TEXT("Activated int64"), RC->GetInt64(TEXT("max_players")), 16LL);
	TestTrue(TEXT("Activated bool"), RC->GetBool(TEXT("feature_x")));

	// 4. App Check Custom Provider + Limited-use bypasses cache (§8.8)
	int32 CustomCalls = 0;
	AppCheck->SetCustomProvider([&CustomCalls](bool bLimitedUse, TFunction<void(const FEFBError&, const FString&, int64)> Done)
	{
		++CustomCalls;
		Done(FEFBError::Ok(EEFBService::AppCheck),
			bLimitedUse ? FString::Printf(TEXT("limited-tok-%d"), CustomCalls) : FString::Printf(TEXT("cached-tok-%d"), CustomCalls),
			3600);
	});
	FString Ac1, Ac2, AcLim;
	AppCheck->GetAppCheckToken(false, [&](const FEFBError&, const FString& T) { Ac1 = T; });
	Harness.PumpTicks(6);
	AppCheck->GetAppCheckToken(false, [&](const FEFBError&, const FString& T) { Ac2 = T; });
	Harness.PumpTicks(6);
	AppCheck->GetLimitedUseAppCheckToken([&](const FEFBError&, const FString& T) { AcLim = T; });
	Harness.PumpTicks(6);
	TestEqual(TEXT("Standard App Check token cached"), Ac1, Ac2);
	TestEqual(TEXT("Limited-use App Check token fresh"), AcLim, TEXT("limited-tok-2"));

	// 5. Messaging NotAvailable on desktop + topic validation (§8.10)
	TestFalse(TEXT("Messaging unavailable on desktop"), Messaging->IsMessagingAvailable());
	FEFBError BadTopicErr, GoodTopicErr;
	Messaging->SubscribeToTopic(TEXT("bad topic/name!"), [&](const FEFBError& E) { BadTopicErr = E; });
	Messaging->SubscribeToTopic(TEXT("valid_topic-1"), [&](const FEFBError& E) { GoodTopicErr = E; });
	Harness.PumpTicks(6);
	TestEqual(TEXT("Invalid topic rejected first"), BadTopicErr.Result.Code, FString(EFBResultCodes::InvalidArgument));
	TestEqual(TEXT("Valid topic answers NotAvailable on desktop"), GoodTopicErr.Result.Code, FString(EFBResultCodes::NotAvailable));

	// 6. Crashlytics desktop mirrors SetCustomKey & SetUserId with 64-key cap and 1024-byte UTF-8 truncation (§8.11)
	TestFalse(TEXT("Crashlytics cloud reporting unavailable on desktop"), Crashlytics->IsCrashReportingAvailable());
	Crashlytics->SetCustomKey(TEXT("build_branch"), TEXT("main"));
	Crashlytics->SetUserId(TEXT("player_hash_123"));
	TestEqual(TEXT("Crashlytics custom key recorded"), Crashlytics->GetRecordedGameDataForTesting().FindRef(TEXT("build_branch")), TEXT("main"));
	TestEqual(TEXT("Crashlytics user id recorded"), Crashlytics->GetRecordedGameDataForTesting().FindRef(TEXT("UserId")), TEXT("player_hash_123"));

	// Enforce 64-key slot budget (existing keys overwrite cleanly, 65th distinct key dropped)
	for (int32 i = 0; i < 70; ++i)
	{
		Crashlytics->SetCustomKey(FString::Printf(TEXT("slot_k_%d"), i), TEXT("v"));
	}
	TestFalse(TEXT("69th custom key dropped after 64-slot Crashlytics budget"), Crashlytics->GetRecordedGameDataForTesting().Contains(TEXT("slot_k_69")));
	// Oversized UTF-8 value truncated cleanly to <= 1024 bytes
	FString LongVal;
	for (int32 i = 0; i < 600; ++i) LongVal += FString(UTF8_TO_TCHAR("\xc3\xa9")); // 2-byte UTF-8 'é' x 600 = 1200 bytes
	Crashlytics->SetCustomKey(TEXT("build_branch"), LongVal);
	const FString TruncatedVal = Crashlytics->GetRecordedGameDataForTesting().FindRef(TEXT("build_branch"));
	TestTrue(TEXT("Crashlytics UTF-8 truncated <= 1024 bytes"), FTCHARToUTF8(*TruncatedVal).Length() <= 1024);

	// A pending cache hit must not leak either value after installation deletion.
	int32 CancelledReads = 0;
	Installations->GetInstallationId([&](const FEFBError& Err, const FString& Id)
	{
		if (Err.HasCode(EFBResultCodes::Cancelled) && Id.IsEmpty()) ++CancelledReads;
	});
	Installations->GetInstallationIdAndToken(false, [&](const FEFBError& Err, const FString& Id, const FString& Token)
	{
		if (Err.HasCode(EFBResultCodes::Cancelled) && Id.IsEmpty() && Token.IsEmpty()) ++CancelledReads;
	});
	Mock->AddResponse(EEFHttpVerb::Delete, TEXT("firebaseinstallations.googleapis.com"), 200);
	bool bDeletedInstallation = false;
	Installations->DeleteInstallation([&](const FEFBError& Err) { bDeletedInstallation = Err.IsOk(); });
	Harness.PumpTicks(8);
	TestTrue(TEXT("Deleted test installation"), bDeletedInstallation);
	TestEqual(TEXT("Both queued cache hits were cancelled with empty values"), CancelledReads, 2);
	Installations->ClearCachedRecordForTesting();
	RC->ResetCacheForTesting();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBRuntimeLifecycleAndClockTest,
	"UnrealExtendedFirebase.Runtime.LifecycleAndClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBRuntimeLifecycleAndClockTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	FEFBTestGameInstance Harness;
	UEFBAppSubsystem* App = Harness.Get<UEFBAppSubsystem>();
	UEFBAuthSubsystem* Auth = Harness.Get<UEFBAuthSubsystem>();
	TestNotNull(TEXT("App"), App);
	TestNotNull(TEXT("Auth"), Auth);
	if (!App || !Auth) return false;

	// Sign in, then simulate resume/clock gap -> ID token marked stale and refreshed on next GetIdToken (§11.9)
	const FString Tok1 = MakeFakeJwt(TEXT("uid-life-1"));
	const FString Tok2 = MakeFakeJwt(TEXT("uid-life-1"), TEXT("anonymous"), TEXT("\"seq\":2"));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:signUp"), 200,
		FString::Printf(TEXT("{\"idToken\":\"%s\",\"refreshToken\":\"ref-life-1\",\"expiresIn\":\"3600\",\"localId\":\"uid-life-1\"}"), *Tok1));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("securetoken.googleapis.com"), 200,
		FString::Printf(TEXT("{\"id_token\":\"%s\",\"refresh_token\":\"ref-life-2\",\"expires_in\":\"3600\"}"), *Tok2));

	Auth->SignOut();
	Auth->SignInAnonymously(nullptr);
	Harness.PumpTicks(6);
	TestTrue(TEXT("Signed in before resume"), Auth->IsSignedIn());

	// Broadcast clock-gap/resume event
	App->OnClockGapOrResume.Broadcast();
	FString TokenAfterResume;
	Auth->GetIdToken(false, [&](const FEFBError& Err, const FString& T) { if (Err.IsOk()) TokenAfterResume = T; });
	Harness.PumpTicks(6);
	TestEqual(TEXT("Resume forced refresh of stale token"), TokenAfterResume, Tok2);

	// Deinitialize delivers Cancelled to queued Starting waiters (§11.1)
	App->SetStateForTesting(EEFServiceState::Starting);
	FEFBError ShutdownErr;
	App->WhenReady([&ShutdownErr](const FEFBError& E) { ShutdownErr = E; });
	Harness.Shutdown();
	Harness.PumpTicks(4);
	TestEqual(TEXT("Shutdown cancelled pending WhenReady waiter"), ShutdownErr.Result.Code, FString(EFBResultCodes::Cancelled));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBPrivacyZeroSecretLeakageTest,
	"UnrealExtendedFirebase.Privacy.ZeroSecretLeakage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBPrivacyZeroSecretLeakageTest::RunTest(const FString& Parameters)
{
	const FString FakeIdToken = MakeFakeJwt(TEXT("SECRET_UID_998877"), TEXT("password"));
	const FString FakeRefreshToken = TEXT("SECRET_REFRESH_TOKEN_XYZ");
	const FString FakeEmail = TEXT("secret.player.9988@example.com");
	const FString FakePassword = TEXT("SuperSecretPassword!99");
	const FString FakeDownloadToken = TEXT("SECRET_DL_TOKEN_445566");
	const FString FakeFid = TEXT("cSECRET_FID_0123456789");
	const FString FakeFisToken = TEXT("SECRET_FIS_AUTH_TOKEN_77");
	const FString FakeAppCheckDebug = TEXT("SECRET_APPCHECK_DEBUG_88");
	const FString FakeAppCheckToken = TEXT("SECRET_APPCHECK_JWT_99");
	const FString FakeAdminPrivKeyId = TEXT("SECRET_ADMIN_KID_112233");
	const FString FakeAdminAccessToken = TEXT("ya29.SECRET_ADMIN_OAUTH_TOKEN_4455");
	const FString FakeFcmToken = TEXT("fcm_SECRET_REGISTRATION_TOKEN_6677:APA91bFakePayload");

	FEFScopedHttpMock Mock;
	FEFBLogCaptureDevice LogCapture;
	FEFBTestGameInstance Harness;

	UEFBAppSubsystem* App = Harness.Get<UEFBAppSubsystem>();
	UEFBAuthSubsystem* Auth = Harness.Get<UEFBAuthSubsystem>();
	UEFBStorageSubsystem* Storage = Harness.Get<UEFBStorageSubsystem>();
	UEFBInstallationsSubsystem* Installations = Harness.Get<UEFBInstallationsSubsystem>();
	UEFBAppCheckSubsystem* AppCheck = Harness.Get<UEFBAppCheckSubsystem>();
	if (!App || !Auth || !Storage || !Installations || !AppCheck) return false;

	// Capture message bus broadcasts
	FString CapturedMessages;
	if (UEFMessageSubsystem* MsgBus = Harness.Get<UEFMessageSubsystem>())
	{
		MsgBus->RegisterListener(EFBTags::FirebaseRoot, [&](FGameplayTag Tag, const FInstancedStruct& Payload)
		{
			CapturedMessages += Tag.ToString() + TEXT(" ");
			if (const FEFBAuthStateMessage* AuthMsg = Payload.GetPtr<FEFBAuthStateMessage>())
			{
				CapturedMessages += AuthMsg->ProviderId + TEXT(" ");
			}
			else if (const FEFBAppInitializedMessage* AppMsg = Payload.GetPtr<FEFBAppInitializedMessage>())
			{
				CapturedMessages += AppMsg->ProjectId + TEXT(" ") + AppMsg->AppName + TEXT(" ");
			}
		}, EEFMessageMatch::PartialMatch);
	}

	// Exercise Auth, Storage download URL, Installations, App Check
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:signInWithPassword"), 200,
		FString::Printf(TEXT("{\"idToken\":\"%s\",\"refreshToken\":\"%s\",\"expiresIn\":\"3600\",\"localId\":\"SECRET_UID_998877\",\"email\":\"%s\"}"),
			*FakeIdToken, *FakeRefreshToken, *FakeEmail));
	Auth->SignInWithEmailPassword(FakeEmail, FakePassword, nullptr);
	Harness.PumpTicks(6);

	Mock->AddResponse(EEFHttpVerb::Get, TEXT("firebasestorage.googleapis.com/v0/b/"), 200,
		FString::Printf(TEXT("{\"name\":\"saves/p.bin\",\"bucket\":\"demo-efb-test.firebasestorage.app\",\"downloadTokens\":\"%s\"}"), *FakeDownloadToken));
	FString DlUrl;
	Storage->GetDownloadUrl(TEXT("saves/p.bin"), [&](const FEFBError&, const FString& U) { DlUrl = U; });
	Harness.PumpTicks(6);
	TestTrue(TEXT("Download URL contains token for caller"), DlUrl.Contains(FakeDownloadToken));

	Installations->ClearCachedRecordForTesting();
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("firebaseinstallations.googleapis.com"), 200,
		FString::Printf(TEXT("{\"fid\":\"%s\",\"refreshToken\":\"fis-ref-secret\",\"authToken\":{\"token\":\"%s\",\"expiresIn\":\"604800s\"}}"),
			*FakeFid, *FakeFisToken));
	Installations->GetInstallationToken(true, nullptr);
	Harness.PumpTicks(6);

	AppCheck->SetDebugTokenForTesting(FakeAppCheckDebug);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("exchangeDebugToken"), 200,
		FString::Printf(TEXT("{\"token\":\"%s\",\"ttl\":\"3600s\"}"), *FakeAppCheckToken));
	AppCheck->GetAppCheckToken(true, nullptr);
	Harness.PumpTicks(6);

	// Also exercise Admin OAuth2 exchange, Custom Token minting, and FCM token send to verify zero Admin secret leakage (§9.3, §16.1)
	FString PrivPem, PubPem, CertPem, ModN, ExpE;
	FEFBError KeyErr;
	FString MintedCustomTok;
	TSharedPtr<FEFBAdminClient> AdminClient;
	if (EFBJwt::IsAdminCompiledIn() && EFBJwt::GenerateTestRsa2048KeyPair(PrivPem, PubPem, CertPem, ModN, ExpE, KeyErr))
	{
		FEFBAdminClientConfig AdminCfg;
		AdminCfg.ProjectId = TEXT("demo-efb-test");
		AdminCfg.Credential.ProjectId = TEXT("demo-efb-test");
		AdminCfg.Credential.ClientEmail = TEXT("srv@demo-efb-test.iam.gserviceaccount.com");
		AdminCfg.Credential.PrivateKeyId = FakeAdminPrivKeyId;
		AdminCfg.Credential.PrivateKeyPem = PrivPem;
		AdminCfg.Clock = Harness.Clock;
		AdminClient = FEFBAdminClient::Create(AdminCfg);
		AdminClient->GetTokenManager()->RegisterStatusReporter();

		Mock->AddResponse(EEFHttpVerb::Post, TEXT("oauth2.googleapis.com/token"), 200,
			FString::Printf(TEXT("{\"access_token\":\"%s\",\"expires_in\":3600}"), *FakeAdminAccessToken));
		Mock->AddResponse(EEFHttpVerb::Post, TEXT("messages:send"), 200, TEXT("{\"name\":\"projects/demo-efb-test/messages/m-priv\"}"));

		AdminClient->Auth().CreateCustomToken(TEXT("SECRET_UID_998877"), FString(),
			[&MintedCustomTok](const FEFBError& E, const FString& Tok) { if (E.IsOk()) MintedCustomTok = Tok; });
		FEFBAdminMessage PushMsg;
		PushMsg.TargetTokenOrInstallationId = FakeFcmToken;
		PushMsg.NotificationTitle = TEXT("Test");
		AdminClient->Messaging().Send(PushMsg, nullptr);
		Harness.PumpTicks(12);
	}

	// Collect Extended.Status (while Admin reporter is still active) and Doctor report
	bool bSawSignedInStatus = false;
	FString StatusAndDoctor = App->BuildRuntimeDoctorReport();
	for (const FEFServiceStatus& St : FEFServiceStatusRegistry::Collect())
	{
		if (St.Service == FName(TEXT("Firebase")) && St.Summary.Contains(TEXT("demo-efb-test")))
		{
			bSawSignedInStatus = bSawSignedInStatus || St.Details.FindRef(TEXT("SignedIn")) == TEXT("true");
			TestFalse(TEXT("No auth provider in status"), St.Details.Contains(TEXT("AuthProvider")));
			TestTrue(TEXT("Environment remains visible in status"), St.Details.Contains(TEXT("Environment")));
			TestTrue(TEXT("App name remains visible in status"), St.Details.Contains(TEXT("AppName")));
		}
		StatusAndDoctor += St.Summary + TEXT(" ");
		for (const auto& Pair : St.Details)
		{
			StatusAndDoctor += Pair.Key + TEXT("=") + Pair.Value + TEXT(" ");
		}
	}
	TestTrue(TEXT("Status shows sign-in state"), bSawSignedInStatus);
	if (AdminClient.IsValid())
	{
		AdminClient->GetTokenManager()->UnregisterStatusReporter();
		AdminClient->Shutdown();
		AdminClient.Reset();
	}

	TArray<FString> ForbiddenSecrets = {
		FakeIdToken,
		FakeRefreshToken,
		TEXT("SECRET_UID_998877"),
		FakeEmail,
		FakePassword,
		FakeDownloadToken,
		FakeFid,
		FakeFisToken,
		FakeAppCheckDebug,
		FakeAppCheckToken,
		FakeAdminPrivKeyId,
		FakeAdminAccessToken,
		FakeFcmToken
	};
	if (!MintedCustomTok.IsEmpty())
	{
		ForbiddenSecrets.Add(MintedCustomTok);
	}

	for (const FString& Secret : ForbiddenSecrets)
	{
		TestFalse(*FString::Printf(TEXT("Log must not contain secret (%s)"), *Secret.Left(14)), LogCapture.ContainsAny(Secret));
		TestFalse(*FString::Printf(TEXT("Status/Doctor must not contain secret (%s)"), *Secret.Left(14)), StatusAndDoctor.Contains(Secret));
		TestFalse(*FString::Printf(TEXT("Message bus must not contain secret (%s)"), *Secret.Left(14)), CapturedMessages.Contains(Secret));
	}

	Auth->SignOut();
	Installations->ClearCachedRecordForTesting();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
