// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Ticker.h"
#include "EFBAuthorizers.h"
#include "EFBEmulator.h"
#include "EFBErrors.h"
#include "EFBRestClient.h"
#include "EFBRestEndpoints.h"
#include "EFBRetryPolicy.h"
#include "EFBTestClock.h"
#include "Http/EFHttpMock.h"

namespace
{
	void PumpCoreTicker(int32 Ticks = 8, float DeltaSeconds = 0.05f)
	{
		for (int32 Index = 0; Index < Ticks; ++Index)
		{
			FTSTicker::GetCoreTicker().Tick(DeltaSeconds);
		}
	}

	/** Manual-release HTTP transport for testing concurrency caps and strict write ordering deterministically. */
	class FManualQueueHttpTransport final : public IEFHttpTransport
	{
	public:
		struct FHeldCall
		{
			FEFHttpRequest Request;
			FString FinalUrl;
			TFunction<void(const FEFHttpResponse&)> OnResponse;
		};

		TArray<FHeldCall> Pending;
		TArray<FString> DispatchOrder;
		int32 MaxSimultaneousSeen = 0;

		virtual void Send(const FEFHttpRequest& Request, const FString& FinalUrl, TFunction<void(const FEFHttpResponse&)> OnResponse) override
		{
			DispatchOrder.Add(FinalUrl);
			Pending.Add(FHeldCall{ Request, FinalUrl, MoveTemp(OnResponse) });
			MaxSimultaneousSeen = FMath::Max(MaxSimultaneousSeen, Pending.Num());
		}

		void CompleteAt(int32 Index, int32 StatusCode, const FString& Body)
		{
			if (!Pending.IsValidIndex(Index))
			{
				return;
			}
			FHeldCall Call = MoveTemp(Pending[Index]);
			Pending.RemoveAt(Index);

			FEFHttpResponse Resp;
			Resp.StatusCode = StatusCode;
			Resp.Body = Body;
			Resp.ContentType = TEXT("application/json");
			Resp.Result = EFHttp::IsSuccessStatus(StatusCode) ? EEFHttpResult::Success : EEFHttpResult::HttpError;
			Resp.Attempts = 1;
			Call.OnResponse(Resp);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBRestEndpointsTest,
	"UnrealExtendedFirebase.Rest.EndpointsAndBuilders",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBRestEndpointsTest::RunTest(const FString& Parameters)
{
	// Repeated query params for updateMask.fieldPaths (§7.4)
	const FString DocUrl = EFBRestEndpoints::FirestoreDocumentUrl(TEXT("my-proj"), TEXT("(default)"), TEXT("players/u1"));
	TestTrue(TEXT("Firestore doc URL has documents path"), DocUrl.Contains(TEXT("/projects/my-proj/databases/(default)/documents/players/u1")));

	const FString Masked = EFBRestEndpoints::AppendRepeatedQueryParam(DocUrl, TEXT("updateMask.fieldPaths"), { TEXT("score"), TEXT("stats.hp") });
	TestTrue(TEXT("First updateMask present"), Masked.Contains(TEXT("updateMask.fieldPaths=score")));
	TestTrue(TEXT("Second updateMask present"), Masked.Contains(TEXT("&updateMask.fieldPaths=stats.hp")));

	// Commit body builder
	FEFBWriteBatch Batch;
	FEFBWriteOp SetOp;
	SetOp.Kind = EEFBWriteOpKind::Set;
	SetOp.DocumentPath = TEXT("players/u1");
	SetOp.Fields.Add(TEXT("name"), FEFBValue::MakeString(TEXT("Ada")));
	Batch.Operations.Add(SetOp);
	const FString CommitBody = EFBRestEndpoints::BuildFirestoreCommitBody(TEXT("my-proj"), TEXT("(default)"), Batch, TEXT("tx123"));
	TestTrue(TEXT("Commit body contains writes"), CommitBody.Contains(TEXT("\"writes\"")));
	TestTrue(TEXT("Commit body contains transaction"), CommitBody.Contains(TEXT("\"transaction\":\"tx123\"")));

	// Firestore AutoId & RTDB push id
	const FString AutoId = EFBRestEndpoints::GenerateFirestoreAutoId();
	TestEqual(TEXT("Firestore AutoId length"), AutoId.Len(), 20);

	const FString PushA = EFBRestEndpoints::GenerateDatabasePushId(1700000000000LL);
	const FString PushB = EFBRestEndpoints::GenerateDatabasePushId(1700000001000LL);
	TestEqual(TEXT("RTDB push id length"), PushA.Len(), 20);
	TestTrue(TEXT("RTDB push id increases monotonically with time (ASCII)"), PushA.Compare(PushB, ESearchCase::CaseSensitive) < 0);

	// RTDB query builder
	FEFBDatabaseQuery DbQuery;
	DbQuery.OrderBy = EEFBDatabaseOrderBy::Child;
	DbQuery.OrderByChildPath = TEXT("score");
	DbQuery.bHasStartAt = true;
	DbQuery.StartAtValue = FEFBValue::MakeInt64(10);
	DbQuery.LimitToLast = 5;
	const FString DbUrl = EFBRestEndpoints::BuildDatabaseQueryUrl(TEXT("https://my-proj-default-rtdb.firebaseio.com"), TEXT("scores/global"), DbQuery, true);
	TestTrue(TEXT("RTDB URL ends with .json before query"), DbUrl.Contains(TEXT("/scores/global.json?")));
	TestTrue(TEXT("RTDB URL contains orderBy"), DbUrl.Contains(TEXT("orderBy=")));
	TestTrue(TEXT("RTDB URL contains limitToLast=5"), DbUrl.Contains(TEXT("limitToLast=5")));
	TestTrue(TEXT("RTDB URL contains print=silent"), DbUrl.Contains(TEXT("print=silent")));

	// Storage multipart builder
	const TArray<uint8> Payload = { 0x41, 0x42, 0x43 };
	const TArray<uint8> Multipart = EFBRestEndpoints::BuildMultipartUploadBody(TEXT("{\"contentType\":\"application/octet-stream\"}"), Payload, TEXT("application/octet-stream"), TEXT("ef_boundary"));
	const FString MultipartPreview = FString(UTF8_TO_TCHAR(reinterpret_cast<const char*>(Multipart.GetData())));
	TestTrue(TEXT("Multipart starts with boundary"), MultipartPreview.Contains(TEXT("--ef_boundary")));
	TestTrue(TEXT("Multipart closes with ending boundary"), MultipartPreview.Contains(TEXT("--ef_boundary--")));

	// Installations FID format (§7.3)
	const FString Fid = EFBRestEndpoints::GenerateInstallationFid();
	TestEqual(TEXT("FID length is 22"), Fid.Len(), 22);
	const TCHAR FirstChar = Fid[0];
	TestTrue(TEXT("FID starts with c, d, e or f"), FirstChar == TEXT('c') || FirstChar == TEXT('d') || FirstChar == TEXT('e') || FirstChar == TEXT('f'));

	// FCM topic subscriptions uses new v1 endpoint, never deprecated IID
	const FString TopicUrl = EFBRestEndpoints::FcmTopicSubscriptionsUrl(TEXT("my-proj"), TEXT("regTok"), TEXT("news"));
	TestTrue(TEXT("FCM topic URL uses fcm.googleapis.com/v1"), TopicUrl.Contains(TEXT("fcm.googleapis.com/v1/projects/my-proj/registrations/regTok/topicSubscriptions")));
	TestFalse(TEXT("FCM topic URL does not use deprecated iid.googleapis.com"), TopicUrl.Contains(TEXT("iid.googleapis.com")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBRestEmulatorAndAuthorizersTest,
	"UnrealExtendedFirebase.Rest.EmulatorAndAuthorizers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBRestEmulatorAndAuthorizersTest::RunTest(const FString& Parameters)
{
	// Emulator URL rewriting
	FEFBEmulatorConfig Emu;
	Emu.bEnabled = true;
	Emu.Host = TEXT("127.0.0.1");
	Emu.AuthPort = 9099;
	Emu.FirestorePort = 8080;
	Emu.DatabasePort = 9000;
	Emu.StoragePort = 9199;
	Emu.FunctionsPort = 5001;

	const FString AuthRewritten = Emu.RewriteUrl(EEFBService::Auth, TEXT("https://identitytoolkit.googleapis.com/v1/accounts:signUp"), TEXT("demo-proj"));
	TestEqual(TEXT("Auth emulator rewrite"), AuthRewritten, TEXT("http://127.0.0.1:9099/identitytoolkit.googleapis.com/v1/accounts:signUp"));

	const FString FsRewritten = Emu.RewriteUrl(EEFBService::Firestore, TEXT("https://firestore.googleapis.com/v1/projects/demo-proj/databases/(default)/documents/a/b"), TEXT("demo-proj"));
	TestEqual(TEXT("Firestore emulator rewrite"), FsRewritten, TEXT("http://127.0.0.1:8080/v1/projects/demo-proj/databases/(default)/documents/a/b"));

	const FString DbRewritten = Emu.RewriteUrl(EEFBService::Database, TEXT("https://demo-proj-default-rtdb.firebaseio.com/users/1.json?shallow=true"), TEXT("demo-proj"));
	TestTrue(TEXT("Database emulator host/port"), DbRewritten.StartsWith(TEXT("http://127.0.0.1:9000/users/1.json")));
	TestTrue(TEXT("Database emulator ns param"), DbRewritten.Contains(TEXT("ns=demo-proj-default-rtdb")));

	const FString RcRewritten = Emu.RewriteUrl(EEFBService::RemoteConfig, TEXT("https://firebaseremoteconfig.googleapis.com/v1/projects/demo-proj/namespaces/firebase:fetch"), TEXT("demo-proj"));
	TestTrue(TEXT("RemoteConfig has no emulator and stays HTTPS"), RcRewritten.StartsWith(TEXT("https://firebaseremoteconfig.googleapis.com/")));

	// Per-service headers (API key & App Check scoping §7.1)
	TSharedRef<FEFBDelegateAuthorizer> Auth = MakeShared<FEFBDelegateAuthorizer>();
	Auth->ApiKey = TEXT("AIzaFakeKey1234567890");
	Auth->bDatabaseUseQueryAuth = true;
	Auth->TokenProvider = [](bool, TFunction<void(const FEFBError&, const FString&)> Cb)
	{
		Cb(FEFBError::Ok(EEFBService::Auth), TEXT("id-token-1"));
	};
	Auth->AppCheckProvider = [](bool, bool, TFunction<void(const FEFBError&, const FString&)> Cb)
	{
		Cb(FEFBError::Ok(EEFBService::AppCheck), TEXT("ac-token-1"));
	};

	// Firestore gets API key + Bearer + X-Firebase-AppCheck
	FEFHttpRequest FsReq;
	Auth->Authorize(EEFBService::Firestore, FsReq, [](const FEFBError&) {});
	Auth->AttachAppCheck(EEFBService::Firestore, false, FsReq, [](const FEFBError&) {});
	TestEqual(TEXT("Firestore API key"), FsReq.Headers.FindRef(TEXT("X-Goog-Api-Key")), TEXT("AIzaFakeKey1234567890"));
	TestEqual(TEXT("Firestore Bearer"), FsReq.Headers.FindRef(TEXT("Authorization")), TEXT("Bearer id-token-1"));
	TestEqual(TEXT("Firestore AppCheck"), FsReq.Headers.FindRef(TEXT("X-Firebase-AppCheck")), TEXT("ac-token-1"));

	// Realtime Database gets auth= and ac= query params and NO API key
	FEFHttpRequest DbReq;
	Auth->Authorize(EEFBService::Database, DbReq, [](const FEFBError&) {});
	Auth->AttachAppCheck(EEFBService::Database, false, DbReq, [](const FEFBError&) {});
	TestFalse(TEXT("RTDB gets no API key"), DbReq.Headers.Contains(TEXT("X-Goog-Api-Key")));
	TestEqual(TEXT("RTDB auth query param"), DbReq.QueryParameters.FindRef(TEXT("auth")), TEXT("id-token-1"));
	TestEqual(TEXT("RTDB ac query param"), DbReq.QueryParameters.FindRef(TEXT("ac")), TEXT("ac-token-1"));

	// Storage gets Bearer and AppCheck and NO API key
	FEFHttpRequest StorageReq;
	Auth->Authorize(EEFBService::Storage, StorageReq, [](const FEFBError&) {});
	Auth->AttachAppCheck(EEFBService::Storage, false, StorageReq, [](const FEFBError&) {});
	TestFalse(TEXT("Storage gets no API key"), StorageReq.Headers.Contains(TEXT("X-Goog-Api-Key")));
	TestEqual(TEXT("Storage AppCheck"), StorageReq.Headers.FindRef(TEXT("X-Firebase-AppCheck")), TEXT("ac-token-1"));

	// Remote Config gets API key and NO App Check
	FEFHttpRequest RcReq;
	Auth->Authorize(EEFBService::RemoteConfig, RcReq, [](const FEFBError&) {});
	Auth->AttachAppCheck(EEFBService::RemoteConfig, false, RcReq, [](const FEFBError&) {});
	TestTrue(TEXT("RemoteConfig gets API key"), RcReq.Headers.Contains(TEXT("X-Goog-Api-Key")));
	TestFalse(TEXT("RemoteConfig gets no AppCheck"), RcReq.Headers.Contains(TEXT("X-Firebase-AppCheck")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBRestReplayAndSpecialStatusTest,
	"UnrealExtendedFirebase.Rest.ReplayDatabase401AndSpecialStatuses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBRestReplayAndSpecialStatusTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	TSharedRef<FEFBTestClock> TestClock = MakeShared<FEFBTestClock>();
	TSharedRef<FEFBServerClock> ServerClock = MakeShared<FEFBServerClock>(TestClock);

	int32 TokenGeneration = 1;
	int32 TokenRefreshCalls = 0;
	int32 AppCheckGeneration = 1;
	int32 AppCheckRefreshCalls = 0;

	TSharedRef<FEFBDelegateAuthorizer> Authorizer = MakeShared<FEFBDelegateAuthorizer>();
	Authorizer->bDatabaseUseQueryAuth = true;
	Authorizer->TokenProvider = [&TokenGeneration, &TokenRefreshCalls](bool bForceRefresh, TFunction<void(const FEFBError&, const FString&)> Cb)
	{
		if (bForceRefresh)
		{
			++TokenRefreshCalls;
			++TokenGeneration;
		}
		Cb(FEFBError::Ok(EEFBService::Auth), FString::Printf(TEXT("tok-%d"), TokenGeneration));
	};
	Authorizer->AppCheckProvider = [&AppCheckGeneration, &AppCheckRefreshCalls](bool bForceRefresh, bool, TFunction<void(const FEFBError&, const FString&)> Cb)
	{
		if (bForceRefresh)
		{
			++AppCheckRefreshCalls;
			++AppCheckGeneration;
		}
		Cb(FEFBError::Ok(EEFBService::AppCheck), FString::Printf(TEXT("ac-%d"), AppCheckGeneration));
	};

	FEFBRestClientConfig Cfg;
	Cfg.ProjectId = TEXT("demo-proj");
	Cfg.DefaultAuthorizer = Authorizer;
	Cfg.Clock = TestClock;
	Cfg.ServerClock = ServerClock;
	Cfg.DefaultMaxRetries = 0;
	TSharedRef<FEFBRestClient> Client = MakeShared<FEFBRestClient>(Cfg);

	// 1. Firestore 401 triggers exactly one refresh + replay and succeeds
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/documents/players/u1"), 401, TEXT("{\"error\":{\"code\":401,\"status\":\"UNAUTHENTICATED\",\"message\":\"Invalid credentials\"}}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/documents/players/u1"), 200, TEXT("{\"name\":\"projects/demo-proj/databases/(default)/documents/players/u1\"}"),
		{ { TEXT("Date"), TEXT("Thu, 10 Dec 2026 12:05:00 GMT") } }, /*bOnce=*/true);

	bool bDone = false;
	FEFBRestResponse LastResp;
	FEFBRestRequest FsReq;
	FsReq.Service = EEFBService::Firestore;
	FsReq.Http.Verb = EEFHttpVerb::Get;
	FsReq.Http.Url = TEXT("https://firestore.googleapis.com/v1/projects/demo-proj/databases/(default)/documents/players/u1");
	Client->Send(FsReq, [&bDone, &LastResp](const FEFBRestResponse& R) { LastResp = R; bDone = true; });
	TestFalse(TEXT("Callback must not run synchronously inside Send"), bDone);
	PumpCoreTicker(10);

	TestTrue(TEXT("Firestore 401 replay succeeded"), bDone && LastResp.IsOk());
	TestEqual(TEXT("Token refreshed once"), TokenRefreshCalls, 1);
	TestEqual(TEXT("Two HTTP attempts made"), Mock->CountRequests(TEXT("/documents/players/u1")), 2);
	TestEqual(TEXT("Second request used refreshed Bearer token"), Mock->GetRequests().Last().Headers.FindRef(TEXT("Authorization")), TEXT("Bearer tok-2"));
	TestTrue(TEXT("ServerClock calibrated from Date header"), ServerClock->HasServerEstimate());
	TestEqual(TEXT("ServerClock offset +300s"), static_cast<int64>(FMath::RoundToInt64(ServerClock->GetOffsetSeconds())), static_cast<int64>(300));

	// 2. Realtime Database 401 Permission denied MUST NOT trigger token refresh (§7.1)
	Mock->Reset();
	const int32 RefreshBefore = TokenRefreshCalls;
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/secret.json"), 401, TEXT("{\"error\":\"Permission denied\"}"), {}, /*bOnce=*/true);
	bDone = false;
	FEFBRestRequest DbPermReq;
	DbPermReq.Service = EEFBService::Database;
	DbPermReq.Http.Verb = EEFHttpVerb::Get;
	DbPermReq.Http.Url = TEXT("https://demo-proj.firebaseio.com/secret.json");
	Client->Send(DbPermReq, [&bDone, &LastResp](const FEFBRestResponse& R) { LastResp = R; bDone = true; });
	PumpCoreTicker(10);

	TestTrue(TEXT("RTDB permission denied completed"), bDone);
	TestTrue(TEXT("Mapped to PermissionDenied"), LastResp.Error.HasCode(EFBResultCodes::PermissionDenied));
	TestEqual(TEXT("No token refresh on RTDB permission denied"), TokenRefreshCalls, RefreshBefore);
	TestEqual(TEXT("Only 1 request sent"), Mock->CountRequests(TEXT("/secret.json")), 1);

	// 3. Realtime Database 401 "Auth token is expired" DOES refresh and replay
	Mock->Reset();
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/profile.json"), 401, TEXT("{\"error\":\"Auth token is expired\"}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/profile.json"), 200, TEXT("{\"hp\":100}"), {}, /*bOnce=*/true);
	bDone = false;
	FEFBRestRequest DbExpReq;
	DbExpReq.Service = EEFBService::Database;
	DbExpReq.Http.Verb = EEFHttpVerb::Get;
	DbExpReq.Http.Url = TEXT("https://demo-proj.firebaseio.com/profile.json");
	Client->Send(DbExpReq, [&bDone, &LastResp](const FEFBRestResponse& R) { LastResp = R; bDone = true; });
	PumpCoreTicker(10);

	TestTrue(TEXT("RTDB expired token replay succeeded"), bDone && LastResp.IsOk());
	TestEqual(TEXT("Token refreshed on expired RTDB token"), TokenRefreshCalls, RefreshBefore + 1);

	// 4. App Check 401 rejection refreshes App Check once and replays
	Mock->Reset();
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("/callableFn"), 401, TEXT("{\"error\":{\"status\":\"UNAUTHENTICATED\",\"message\":\"Firebase App Check token is invalid.\"}}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("/callableFn"), 200, TEXT("{\"result\":{\"ok\":true}}"), {}, /*bOnce=*/true);
	bDone = false;
	FEFBRestRequest FnReq;
	FnReq.Service = EEFBService::Functions;
	FnReq.bIsCallable = true;
	FnReq.Http.Verb = EEFHttpVerb::Post;
	FnReq.Http.Url = TEXT("https://us-central1-demo-proj.cloudfunctions.net/callableFn");
	FnReq.Http.Body = TEXT("{\"data\":{}}");
	Client->Send(FnReq, [&bDone, &LastResp](const FEFBRestResponse& R) { LastResp = R; bDone = true; });
	PumpCoreTicker(10);

	TestTrue(TEXT("App Check refresh + replay succeeded"), bDone && LastResp.IsOk());
	TestEqual(TEXT("App Check refreshed once"), AppCheckRefreshCalls, 1);
	TestEqual(TEXT("Second callable request carried refreshed AppCheck header"), Mock->GetRequests().Last().Headers.FindRef(TEXT("X-Firebase-AppCheck")), TEXT("ac-2"));

	// 5. 308 Resume Incomplete accepted when bAllowResumable308 is set (§7.4)
	Mock->Reset();
	Mock->AddResponse(EEFHttpVerb::Put, TEXT("/upload/session1"), 308, FString(), { { TEXT("Range"), TEXT("bytes=0-262143") } }, /*bOnce=*/true);
	bDone = false;
	FEFBRestRequest UploadReq;
	UploadReq.Service = EEFBService::Storage;
	UploadReq.bExpectJson = false;
	UploadReq.bAllowResumable308 = true;
	UploadReq.Http.Verb = EEFHttpVerb::Put;
	UploadReq.Http.Url = TEXT("https://firebasestorage.googleapis.com/upload/session1");
	Client->Send(UploadReq, [&bDone, &LastResp](const FEFBRestResponse& R) { LastResp = R; bDone = true; });
	PumpCoreTicker(10);

	TestTrue(TEXT("308 accepted as Ok"), bDone && LastResp.IsOk());
	TestEqual(TEXT("308 StatusCode preserved"), LastResp.StatusCode, 308);
	TestEqual(TEXT("Range header preserved"), LastResp.GetHeader(TEXT("range")), TEXT("bytes=0-262143"));

	// 6. Captive portal HTML 200 OK rejected when bExpectJson = true (§7.4)
	Mock->Reset();
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/documents/portal"), 200, TEXT("<!DOCTYPE html><html><body>Wi-Fi Login</body></html>"), { { TEXT("Content-Type"), TEXT("text/html") } }, /*bOnce=*/true);
	bDone = false;
	FEFBRestRequest PortalReq;
	PortalReq.Service = EEFBService::Firestore;
	PortalReq.Http.Verb = EEFHttpVerb::Get;
	PortalReq.Http.Url = TEXT("https://firestore.googleapis.com/v1/projects/demo-proj/databases/(default)/documents/portal");
	Client->Send(PortalReq, [&bDone, &LastResp](const FEFBRestResponse& R) { LastResp = R; bDone = true; });
	PumpCoreTicker(10);

	TestTrue(TEXT("Captive portal completed"), bDone);
	TestFalse(TEXT("Captive portal is not Ok"), LastResp.IsOk());
	TestTrue(TEXT("Captive portal mapped to Unavailable"), LastResp.Error.HasCode(EFBResultCodes::Unavailable));
	TestTrue(TEXT("Captive portal is retryable"), LastResp.Error.IsRetryable());

	// A gateway may lose the response after a write was committed upstream.
	Client->SetDefaultMaxRetries(2);
	FnReq.RetryKind = EEFBRetryKind::NonIdempotentWrite;
	for (const int32 Status : { 0, 408, 503 })
	{
		Mock->Reset();
		if (Status == 0) Mock->AddFailure(EEFHttpVerb::Post, TEXT("/callableFn"));
		else Mock->AddResponse(EEFHttpVerb::Post, TEXT("/callableFn"), Status, TEXT("{}"));
		bDone = false;
		Client->Send(FnReq, [&bDone, &LastResp](const FEFBRestResponse& R) { LastResp = R; bDone = true; });
		PumpCoreTicker(32, 0.25f);
		TestEqual(TEXT("No automatic replay"), Mock->CountRequests(TEXT("/callableFn")), 1);
		TestTrue(TEXT("Ambiguous write reported once without retry advice"), bDone && LastResp.Attempts == 1
			&& !LastResp.IsOk() && !LastResp.Error.IsRetryable() && LastResp.Error.WriteOutcome == EEFBWriteOutcome::Unknown);
	}

	Client->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBRestConcurrencyWriteOrderAndBreakerTest,
	"UnrealExtendedFirebase.Rest.ConcurrencyWriteOrderAndCircuitBreaker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBRestConcurrencyWriteOrderAndBreakerTest::RunTest(const FString& Parameters)
{
	TSharedRef<FManualQueueHttpTransport> Manual = MakeShared<FManualQueueHttpTransport>();
	TSharedPtr<IEFHttpTransport> PrevTransport = EFHttp::GetTransportOverride();
	EFHttp::SetTransportOverride(Manual);

	TSharedRef<FEFBTestClock> TestClock = MakeShared<FEFBTestClock>();

	FEFBRestClientConfig Cfg;
	Cfg.ProjectId = TEXT("demo-proj");
	Cfg.Clock = TestClock;
	Cfg.MaxConcurrentRequests = 2;
	Cfg.DefaultMaxRetries = 0;
	Cfg.CircuitBreakerThreshold = 3;
	Cfg.CircuitBreakerOpenSeconds = 30.0;
	TSharedRef<FEFBRestClient> Client = MakeShared<FEFBRestClient>(Cfg);

	// 1. Concurrency cap of 2 with 4 independent requests
	int32 Completed = 0;
	for (int32 i = 0; i < 4; ++i)
	{
		FEFBRestRequest Req;
		Req.Service = EEFBService::Firestore;
		Req.Http.Verb = EEFHttpVerb::Get;
		Req.Http.Url = FString::Printf(TEXT("https://firestore.googleapis.com/v1/r/%d"), i);
		Client->Send(Req, [&Completed](const FEFBRestResponse& R)
		{
			if (R.IsOk())
			{
				++Completed;
			}
		});
	}

	TestEqual(TEXT("Only 2 requests dispatched immediately"), Manual->Pending.Num(), 2);
	TestEqual(TEXT("2 requests queued"), Client->GetQueuedCount(), 2);

	while (Manual->Pending.Num() > 0)
	{
		Manual->CompleteAt(0, 200, TEXT("{}"));
		PumpCoreTicker(2);
	}
	TestEqual(TEXT("All 4 requests completed"), Completed, 4);
	TestEqual(TEXT("Max simultaneous never exceeded 2"), Manual->MaxSimultaneousSeen, 2);

	// 2. Per-path write ordering (§11.7)
	Manual->DispatchOrder.Reset();
	TArray<FString> CompletionOrder;

	auto SendWrite = [&](const FString& Key, const FString& Tag)
	{
		FEFBRestRequest Req;
		Req.Service = EEFBService::Firestore;
		Req.bIsWrite = true;
		Req.WriteOrderKey = Key;
		Req.Http.Verb = EEFHttpVerb::Patch;
		Req.Http.Url = FString::Printf(TEXT("https://firestore.googleapis.com/v1/w/%s"), *Tag);
		Client->Send(Req, [&CompletionOrder, Tag](const FEFBRestResponse&) { CompletionOrder.Add(Tag); });
	};

	SendWrite(TEXT("players/u1"), TEXT("u1_first"));
	SendWrite(TEXT("players/u1"), TEXT("u1_second"));
	SendWrite(TEXT("players/u2"), TEXT("u2_first"));

	// u1_first and u2_first should both be in flight; u1_second must wait for u1_first!
	TestEqual(TEXT("2 writes in flight (u1_first & u2_first)"), Manual->Pending.Num(), 2);
	TestTrue(TEXT("u1_first dispatched"), Manual->DispatchOrder.Contains(TEXT("https://firestore.googleapis.com/v1/w/u1_first")));
	TestTrue(TEXT("u2_first dispatched"), Manual->DispatchOrder.Contains(TEXT("https://firestore.googleapis.com/v1/w/u2_first")));
	TestFalse(TEXT("u1_second held back while u1_first in flight"), Manual->DispatchOrder.Contains(TEXT("https://firestore.googleapis.com/v1/w/u1_second")));

	// Finish u2_first first; u1_second must STILL wait for u1_first
	Manual->CompleteAt(1, 200, TEXT("{}"));
	PumpCoreTicker(2);
	TestFalse(TEXT("u1_second still waiting for u1_first"), Manual->DispatchOrder.Contains(TEXT("https://firestore.googleapis.com/v1/w/u1_second")));

	// Finish u1_first -> u1_second dispatches
	Manual->CompleteAt(0, 200, TEXT("{}"));
	PumpCoreTicker(2);
	TestTrue(TEXT("u1_second dispatched after u1_first completed"), Manual->DispatchOrder.Contains(TEXT("https://firestore.googleapis.com/v1/w/u1_second")));

	Manual->CompleteAt(0, 200, TEXT("{}"));
	PumpCoreTicker(2);
	TestEqual(TEXT("Completion order preserved u1_first before u1_second"), CompletionOrder.IndexOfByKey(TEXT("u1_first")) < CompletionOrder.IndexOfByKey(TEXT("u1_second")), true);

	// 3. Per-service circuit breaker (§11.10)
	TArray<bool> BreakerEvents;
	Client->OnCircuitBreakerChanged = [&BreakerEvents](EEFBService, bool bOpen) { BreakerEvents.Add(bOpen); };

	// 404s must NOT open the breaker
	for (int32 i = 0; i < 4; ++i)
	{
		FEFBRestRequest Req;
		Req.Service = EEFBService::Storage;
		Req.Http.Verb = EEFHttpVerb::Get;
		Req.Http.Url = TEXT("https://firebasestorage.googleapis.com/v0/b/b/o/missing");
		Client->Send(Req, [](const FEFBRestResponse&) {});
		Manual->CompleteAt(0, 404, TEXT("{\"error\":{\"code\":404,\"message\":\"Not Found\"}}"));
		PumpCoreTicker(2);
	}
	TestFalse(TEXT("404s do not open circuit breaker"), Client->GetCircuitBreaker(EEFBService::Storage).IsOpen());

	// 3 consecutive 503s open the Storage breaker
	for (int32 i = 0; i < 3; ++i)
	{
		FEFBRestRequest Req;
		Req.Service = EEFBService::Storage;
		Req.Http.Verb = EEFHttpVerb::Get;
		Req.Http.Url = TEXT("https://firebasestorage.googleapis.com/v0/b/b/o/down");
		Client->Send(Req, [](const FEFBRestResponse&) {});
		Manual->CompleteAt(0, 503, TEXT("{\"error\":{\"code\":503,\"status\":\"UNAVAILABLE\"}}"));
		PumpCoreTicker(2);
	}
	TestTrue(TEXT("3x 503 opens Storage circuit breaker"), Client->GetCircuitBreaker(EEFBService::Storage).IsOpen());

	// While open, next Storage call fails fast without touching transport
	const int32 DispatchedBefore = Manual->DispatchOrder.Num();
	FEFBRestResponse FastFailResp;
	bool bFastFailed = false;
	{
		FEFBRestRequest Req;
		Req.Service = EEFBService::Storage;
		Req.Http.Verb = EEFHttpVerb::Get;
		Req.Http.Url = TEXT("https://firebasestorage.googleapis.com/v0/b/b/o/blocked");
		Client->Send(Req, [&FastFailResp, &bFastFailed](const FEFBRestResponse& R) { FastFailResp = R; bFastFailed = true; });
	}
	PumpCoreTicker(4);
	TestTrue(TEXT("Open breaker failed fast"), bFastFailed && FastFailResp.Error.HasCode(EFBResultCodes::Unavailable) && FastFailResp.Error.Reason == TEXT("CIRCUIT_OPEN"));
	TestEqual(TEXT("Open breaker did not dispatch HTTP request"), Manual->DispatchOrder.Num(), DispatchedBefore);

	// Advance clock past 30s open duration -> half-open probe succeeds -> breaker closes
	TestClock->AdvanceSeconds(31.0);
	bool bProbeOk = false;
	{
		FEFBRestRequest Req;
		Req.Service = EEFBService::Storage;
		Req.Http.Verb = EEFHttpVerb::Get;
		Req.Http.Url = TEXT("https://firebasestorage.googleapis.com/v0/b/b/o/probe");
		Client->Send(Req, [&bProbeOk](const FEFBRestResponse& R) { bProbeOk = R.IsOk(); });
	}
	TestEqual(TEXT("Half-open probe dispatched"), Manual->Pending.Num(), 1);
	Manual->CompleteAt(0, 200, TEXT("{}"));
	PumpCoreTicker(4);
	TestTrue(TEXT("Half-open probe succeeded"), bProbeOk);
	TestFalse(TEXT("Breaker closed after successful probe"), Client->GetCircuitBreaker(EEFBService::Storage).IsOpen());

	// 4. Cancel delivers Cancelled cleanly
	bool bGotCancelled = false;
	{
		FEFBRestRequest Req;
		Req.Service = EEFBService::Firestore;
		Req.Http.Verb = EEFHttpVerb::Get;
		Req.Http.Url = TEXT("https://firestore.googleapis.com/v1/cancelme");
		const FEFBRestRequestHandle Handle = Client->Send(Req, [&bGotCancelled](const FEFBRestResponse& R)
		{
			bGotCancelled = R.Error.HasCode(EFBResultCodes::Cancelled);
		});
		Client->Cancel(Handle);
	}
	TestTrue(TEXT("Cancel delivered Cancelled"), bGotCancelled);

	Client->Shutdown();
	EFHttp::SetTransportOverride(PrevTransport);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
