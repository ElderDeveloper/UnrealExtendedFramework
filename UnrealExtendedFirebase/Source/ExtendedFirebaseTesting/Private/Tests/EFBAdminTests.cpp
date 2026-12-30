// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Ticker.h"
#include "Core/EFBAdminClient.h"
#include "Core/EFBAdminCredentials.h"
#include "Core/EFBAdminTokenManager.h"
#include "Crypto/EFBAdminAuthCrypto.h"
#include "Crypto/EFBJwt.h"
#include "Crypto/EFBSignedUrl.h"
#include "EFBJwtDecode.h"
#include "EFBTestClock.h"
#include "Http/EFHttpMock.h"
#include "Misc/Paths.h"
#include "Services/EFBAdminServices.h"

namespace
{
	void PumpAdminTicker(int32 Ticks = 10, float Delta = 0.05f)
	{
		for (int32 i = 0; i < Ticks; ++i)
		{
			FTSTicker::GetCoreTicker().Tick(Delta);
		}
	}

	FString EscapeJsonPem(const FString& Pem)
	{
		FString Out = Pem;
		Out.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
		Out.ReplaceInline(TEXT("\r"), TEXT(""));
		Out.ReplaceInline(TEXT("\n"), TEXT("\\n"));
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBAdminCryptoAndSignedUrlTest,
	"UnrealExtendedFirebase.Admin.CryptoAndSignedUrls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBAdminCryptoAndSignedUrlTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("Admin compiled in for Editor/Dev test"), EFBJwt::IsAdminCompiledIn());

	FString PrivPem, PubPem, CertPem, ModN, ExpE;
	FEFBError Err;
	TestTrue(TEXT("Generated runtime RSA-2048 keypair"), EFBJwt::GenerateTestRsa2048KeyPair(PrivPem, PubPem, CertPem, ModN, ExpE, Err));
	TestFalse(TEXT("Private key PEM non-empty"), PrivPem.IsEmpty());
	TestFalse(TEXT("Cert PEM non-empty"), CertPem.IsEmpty());
	TestFalse(TEXT("JWK n/e non-empty"), ModN.IsEmpty() || ExpE.IsEmpty());

	// Sign & verify with Cert, PublicKey, and JWK RSA
	FString CompactJwt;
	const FString Payload = TEXT("{\"sub\":\"u1\",\"aud\":\"demo-proj\",\"iss\":\"https://securetoken.google.com/demo-proj\",\"iat\":1000,\"exp\":2000}");
	TestTrue(TEXT("RS256 sign succeeded"), EFBJwt::SignJwtRs256(Payload, PrivPem, TEXT("kid-1"), CompactJwt, Err));

	FEFBDecodedJwt Decoded;
	TestTrue(TEXT("Verify with X.509 cert succeeded"), EFBJwt::VerifyRs256WithCertPem(CompactJwt, CertPem, Decoded, Err));
	TestEqual(TEXT("Verified subject"), Decoded.Subject, TEXT("u1"));
	TestEqual(TEXT("Verified kid"), Decoded.KeyId, TEXT("kid-1"));
	TestTrue(TEXT("Verify with PublicKey PEM succeeded"), EFBJwt::VerifyRs256WithPublicKeyPem(CompactJwt, PubPem, Decoded, Err));
	TestTrue(TEXT("Verify with JWK RSA succeeded"), EFBJwt::VerifyRs256WithJwkRsa(CompactJwt, ModN, ExpE, Decoded, Err));

	// Tampered signature must fail (mutate a non-padding character in the middle of the signature)
	FString Tampered = CompactJwt;
	const int32 MutateIdx = FMath::Max(0, Tampered.Len() - 12);
	Tampered[MutateIdx] = (Tampered[MutateIdx] == TEXT('A')) ? TEXT('B') : TEXT('A');
	TestFalse(TEXT("Tampered JWT rejected"), EFBJwt::VerifyRs256WithCertPem(Tampered, CertPem, Decoded, Err));

	// alg: none and HS256 must be rejected
	const FString NoneJwt = EFBJwtDecode::Base64UrlEncodeString(TEXT("{\"alg\":\"none\",\"typ\":\"JWT\"}")) + TEXT(".")
		+ EFBJwtDecode::Base64UrlEncodeString(Payload) + TEXT(".");
	TestFalse(TEXT("alg:none rejected by VerifyRs256"), EFBJwt::VerifyRs256WithCertPem(NoneJwt, CertPem, Decoded, Err));

	const FString Hs256Jwt = EFBJwtDecode::Base64UrlEncodeString(TEXT("{\"alg\":\"HS256\",\"typ\":\"JWT\"}")) + TEXT(".")
		+ EFBJwtDecode::Base64UrlEncodeString(Payload) + TEXT(".AAAA");
	TestFalse(TEXT("HS256 rejected by VerifyRs256"), EFBJwt::VerifyRs256WithCertPem(Hs256Jwt, CertPem, Decoded, Err));

	// Cloud Storage V4 Signed URL (§9.4)
	FEFBSignedUrlOptions UrlOpts;
	UrlOpts.Method = TEXT("GET");
	UrlOpts.ExpirationSeconds = 3600;
	UrlOpts.TimestampUtc = FDateTime(2026, 12, 10, 12, 0, 0);
	FString SignedUrl;
	TestTrue(TEXT("V4 signed URL generated"), FEFBSignedUrl::GenerateLocal(TEXT("demo-bucket"), TEXT("saves/slot 1.sav"), TEXT("sa@demo.iam.gserviceaccount.com"), PrivPem, UrlOpts, SignedUrl, Err));
	TestTrue(TEXT("Signed URL host"), SignedUrl.StartsWith(TEXT("https://storage.googleapis.com/demo-bucket/saves/slot%201.sav?")));
	TestTrue(TEXT("Signed URL algorithm"), SignedUrl.Contains(TEXT("X-Goog-Algorithm=GOOG4-RSA-SHA256")));
	TestTrue(TEXT("Signed URL date"), SignedUrl.Contains(TEXT("X-Goog-Date=20261210T120000Z")));
	TestTrue(TEXT("Signed URL hex signature"), SignedUrl.Contains(TEXT("&X-Goog-Signature=")));

	// Reject > 7 days
	UrlOpts.ExpirationSeconds = FEFBSignedUrl::MaxExpirationSeconds + 1;
	TestFalse(TEXT("Expiration > 7 days rejected"), FEFBSignedUrl::GenerateLocal(TEXT("demo-bucket"), TEXT("a.bin"), TEXT("sa@demo.iam.gserviceaccount.com"), PrivPem, UrlOpts, SignedUrl, Err));

	// GCS V4 Signed URL golden vectors verified byte-for-byte against official @google-cloud/storage URLSigner (§9.4, §16.1)
	{
		FEFBSignedUrlOptions Golden1;
		Golden1.Method = TEXT("GET");
		Golden1.ExpirationSeconds = 900;
		Golden1.TimestampUtc = FDateTime(2026, 12, 15, 12, 0, 0);
		Golden1.ExtensionHeaders.Add(TEXT("x-goog-meta-foo"), TEXT("  a\t  b  "));
		Golden1.QueryParameters.Add(TEXT("response-content-disposition"), TEXT("attachment; filename=\"a b.sav\""));

		FEFBSignedUrlParts Parts1;
		TestTrue(TEXT("V4 Golden Case 1 BuildParts"), FEFBSignedUrl::BuildParts(TEXT("example-bucket"), TEXT("saves/slot 1.sav"), TEXT("sa@demo.iam.gserviceaccount.com"), Golden1, Parts1, Err));
		TestEqual(TEXT("V4 Golden Case 1 StringToSign matches @google-cloud/storage"),
			Parts1.StringToSign,
			TEXT("GOOG4-RSA-SHA256\n20261215T120000Z\n20261215/auto/storage/goog4_request\n0688e80d77ccd056884e996803cc8305187724bccab0de4bf0cd9ae2f2503067"));
		const TArray<uint8> FixedSig = { 0xde, 0xad, 0xbe, 0xef };
		TestEqual(TEXT("V4 Golden Case 1 Final URL matches @google-cloud/storage"),
			FEFBSignedUrl::FinalizeFromSignature(Parts1, FixedSig),
			TEXT("https://storage.googleapis.com/example-bucket/saves/slot%201.sav?X-Goog-Algorithm=GOOG4-RSA-SHA256&X-Goog-Credential=sa%40demo.iam.gserviceaccount.com%2F20261215%2Fauto%2Fstorage%2Fgoog4_request&X-Goog-Date=20261215T120000Z&X-Goog-Expires=900&X-Goog-SignedHeaders=host%3Bx-goog-meta-foo&response-content-disposition=attachment%3B%20filename%3D%22a%20b.sav%22&X-Goog-Signature=deadbeef"));

		FEFBSignedUrlOptions Golden2;
		Golden2.Method = TEXT("PUT");
		Golden2.ContentType = TEXT("application/octet-stream");
		Golden2.ExpirationSeconds = 3600;
		Golden2.TimestampUtc = FDateTime(2026, 12, 15, 12, 0, 0);
		Golden2.ExtensionHeaders.Add(TEXT("x-goog-content-sha256"), TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));

		FEFBSignedUrlParts Parts2;
		TestTrue(TEXT("V4 Golden Case 2 BuildParts"), FEFBSignedUrl::BuildParts(TEXT("example-bucket"), TEXT("saves/slot 1.sav"), TEXT("sa@demo.iam.gserviceaccount.com"), Golden2, Parts2, Err));
		TestEqual(TEXT("V4 Golden Case 2 StringToSign (x-goog-content-sha256) matches @google-cloud/storage"),
			Parts2.StringToSign,
			TEXT("GOOG4-RSA-SHA256\n20261215T120000Z\n20261215/auto/storage/goog4_request\n07ce096f4a46c2453d7dd84f0f6d077f8b4e60b3b705b3e78de085b8b79b7e03"));
		TestEqual(TEXT("V4 Golden Case 2 Final URL matches @google-cloud/storage"),
			FEFBSignedUrl::FinalizeFromSignature(Parts2, FixedSig),
			TEXT("https://storage.googleapis.com/example-bucket/saves/slot%201.sav?X-Goog-Algorithm=GOOG4-RSA-SHA256&X-Goog-Credential=sa%40demo.iam.gserviceaccount.com%2F20261215%2Fauto%2Fstorage%2Fgoog4_request&X-Goog-Date=20261215T120000Z&X-Goog-Expires=3600&X-Goog-SignedHeaders=content-type%3Bhost%3Bx-goog-content-sha256&X-Goog-Signature=deadbeef"));

		// Reject CRLF header injection, host override, and invalid object names
		FEFBSignedUrlOptions BadHdr = Golden1;
		BadHdr.ExtensionHeaders.Add(TEXT("x-goog-meta-evil"), TEXT("val\r\ninjected: 1"));
		TestFalse(TEXT("CRLF in extension header rejected"), FEFBSignedUrl::BuildParts(TEXT("b"), TEXT("a.bin"), TEXT("sa@demo.iam.gserviceaccount.com"), BadHdr, Parts1, Err));

		FEFBSignedUrlOptions BadHost = Golden1;
		BadHost.ExtensionHeaders.Add(TEXT("Host"), TEXT("evil.example.com"));
		TestFalse(TEXT("Host override rejected"), FEFBSignedUrl::BuildParts(TEXT("b"), TEXT("a.bin"), TEXT("sa@demo.iam.gserviceaccount.com"), BadHost, Parts1, Err));

		TestFalse(TEXT("ACME challenge path rejected"), FEFBSignedUrl::BuildParts(TEXT("b"), TEXT(".well-known/acme-challenge/tok"), TEXT("sa@demo.iam.gserviceaccount.com"), Golden1, Parts1, Err));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBAdminCredentialsAndTokensTest,
	"UnrealExtendedFirebase.Admin.CredentialsAndTokenManager",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBAdminCredentialsAndTokensTest::RunTest(const FString& Parameters)
{
	// Reject authorized_user and external_account (§9.2)
	FEFBServiceAccountInfo Info;
	FEFBError Err;
	TestFalse(TEXT("authorized_user rejected"), EFBAdminCredentials::ParseServiceAccountJson(TEXT("{\"type\":\"authorized_user\",\"client_id\":\"abc\"}"), Info, Err));
	TestTrue(TEXT("authorized_user error is NotAvailable"), Err.HasCode(EFBResultCodes::NotAvailable));

	TestFalse(TEXT("external_account rejected"), EFBAdminCredentials::ParseServiceAccountJson(TEXT("{\"type\":\"external_account\",\"audience\":\"abc\"}"), Info, Err));
	TestTrue(TEXT("external_account error is NotAvailable"), Err.HasCode(EFBResultCodes::NotAvailable));

	// Reject paths inside Content/ or Config/ (§9.1)
	TestTrue(TEXT("Content path flagged"), EFBAdminCredentials::IsPathInsideProjectContentOrConfig(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("key.json"))));
	TestTrue(TEXT("Config path flagged"), EFBAdminCredentials::IsPathInsideProjectContentOrConfig(FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("sa.json"))));
	TestFalse(TEXT("LoadServiceAccountFile refuses Content path"), EFBAdminCredentials::LoadServiceAccountFile(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("key.json")), Info, Err));
	TestTrue(TEXT("Refusal code is PermissionDenied"), Err.HasCode(EFBResultCodes::PermissionDenied));

	// OAuth2 token exchange, caching, single-flight & clock-skew re-sign (§9.3)
	FString PrivPem, PubPem, CertPem, ModN, ExpE;
	TestTrue(TEXT("Generated RSA key"), EFBJwt::GenerateTestRsa2048KeyPair(PrivPem, PubPem, CertPem, ModN, ExpE, Err));

	FEFBServiceAccountInfo Cred;
	Cred.ProjectId = TEXT("demo-proj");
	Cred.ClientEmail = TEXT("srv@demo-proj.iam.gserviceaccount.com");
	Cred.PrivateKeyId = TEXT("secret-kid-never-log");
	Cred.PrivateKeyPem = PrivPem;
	Cred.ResolvedSource = EEFBAdminCredentialSource::EnvironmentJson;

	FEFScopedHttpMock Mock;
	TSharedRef<FEFBTestClock> TestClock = MakeShared<FEFBTestClock>();
	TSharedRef<FEFBServerClock> ServerClock = MakeShared<FEFBServerClock>(TestClock);
	TSharedRef<FEFBAdminTokenManager> Mgr = MakeShared<FEFBAdminTokenManager>(Cred, TArray<FString>(), 300.0, TestClock, ServerClock);

	// Simulate first exchange failing with invalid_grant + Date header (clock skew), second succeeding!
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("oauth2.googleapis.com/token"), 400,
		TEXT("{\"error\":\"invalid_grant\",\"error_description\":\"Invalid JWT: Token must be a short-lived token (60 minutes) and in a reasonable timeframe. Check your iat and exp values.\"}"),
		{ { TEXT("Date"), TEXT("Thu, 10 Dec 2026 12:10:00 GMT") } }, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("oauth2.googleapis.com/token"), 200,
		TEXT("{\"access_token\":\"ya29.test-access-token\",\"expires_in\":3600,\"token_type\":\"Bearer\",\"scope\":\"private-test-scope\"}"), {}, /*bOnce=*/false);

	// Concurrent callers share one exchange (single-flight)
	FString Tok1, Tok2;
	bool bDone1 = false, bDone2 = false;
	Mgr->GetAccessToken(false, [&Tok1, &bDone1](const FEFBError& E, const FString& T) { if (E.IsOk()) Tok1 = T; bDone1 = true; });
	Mgr->GetAccessToken(false, [&Tok2, &bDone2](const FEFBError& E, const FString& T) { if (E.IsOk()) Tok2 = T; bDone2 = true; });
	PumpAdminTicker(15);

	TestTrue(TEXT("Both concurrent token calls completed"), bDone1 && bDone2);
	TestEqual(TEXT("Token 1 received after clock-skew re-sign"), Tok1, TEXT("ya29.test-access-token"));
	TestEqual(TEXT("Token 2 received same token"), Tok2, TEXT("ya29.test-access-token"));
	TestEqual(TEXT("Exactly 2 OAuth requests (1 invalid_grant + 1 re-sign)"), Mock->CountRequests(TEXT("oauth2.googleapis.com/token")), 2);

	// Cached call performs zero network requests
	FString Tok3;
	Mgr->GetAccessToken(false, [&Tok3](const FEFBError& E, const FString& T) { if (E.IsOk()) Tok3 = T; });
	TestEqual(TEXT("Cached token returned immediately"), Tok3, TEXT("ya29.test-access-token"));
	TestEqual(TEXT("Still 2 OAuth requests"), Mock->CountRequests(TEXT("oauth2.googleapis.com/token")), 2);

	// Status reporter never leaks token or private_key_id (§9.3)
	const FEFServiceStatus Status = Mgr->BuildStatus();
	TestEqual(TEXT("Status state Ready"), Status.State, EEFServiceState::Ready);
	TestFalse(TEXT("Status summary has no token"), Status.Summary.Contains(TEXT("ya29.test-access-token")));
	TestEqual(TEXT("Project remains visible in status"), Status.Details.FindRef(TEXT("ProjectId")), Cred.ProjectId);
	TestFalse(TEXT("No token expiration in status"), Status.Details.Contains(TEXT("TokenExpiresUtc")));
	TestFalse(TEXT("No scopes in status"), Status.Details.Contains(TEXT("Scopes")));
	for (const TPair<FString, FString>& Detail : Status.Details)
	{
		TestFalse(TEXT("Status details never leak token"), Detail.Value.Contains(TEXT("ya29.test-access-token")));
		TestFalse(TEXT("Status details never leak private_key_id"), Detail.Value.Contains(TEXT("secret-kid-never-log")));
	}

	// Advancing clock past exp - margin triggers refresh
	TestClock->AdvanceSeconds(3350.0);
	bool bRefreshed = false;
	Mgr->GetAccessToken(false, [&bRefreshed](const FEFBError& E, const FString&) { bRefreshed = E.IsOk(); });
	PumpAdminTicker(10);
	TestTrue(TEXT("Expired token refreshed"), bRefreshed);
	TestEqual(TEXT("3rd OAuth request sent after expiry margin"), Mock->CountRequests(TEXT("oauth2.googleapis.com/token")), 3);

	// Google ID token source via private key (target_audience) + single-flight coalescing
	Mock->Reset();
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("oauth2.googleapis.com/token"), 200, TEXT("{\"id_token\":\"oidc.id.tok\"}"), {}, true);
	FString GoogleIdTok1, GoogleIdTok2;
	Mgr->GetGoogleIdToken(TEXT("https://my-fn.run.app"), false, [&GoogleIdTok1](const FEFBError& E, const FString& T) { if (E.IsOk()) GoogleIdTok1 = T; });
	Mgr->GetGoogleIdToken(TEXT("https://my-fn.run.app"), false, [&GoogleIdTok2](const FEFBError& E, const FString& T) { if (E.IsOk()) GoogleIdTok2 = T; });
	PumpAdminTicker(10);
	TestEqual(TEXT("Google ID token 1 fetched"), GoogleIdTok1, TEXT("oidc.id.tok"));
	TestEqual(TEXT("Google ID token 2 coalesced"), GoogleIdTok2, TEXT("oidc.id.tok"));
	TestEqual(TEXT("Single-flight sent 1 Google ID token request"), Mock->CountRequests(TEXT("oauth2.googleapis.com/token")), 1);

	Mgr->Shutdown();

	// Keyless GCE metadata probe: transient 503 after reaching metadata once does NOT poison reachability (§9.2)
	FEFBAdminTokenManager::ResetMetadataProbeForTesting();
	Mock->Reset();
	FEFBServiceAccountInfo KeylessCred;
	KeylessCred.ProjectId = TEXT("demo-proj");
	KeylessCred.bKeyless = true;
	KeylessCred.ResolvedSource = EEFBAdminCredentialSource::MetadataServer;
	TSharedRef<FEFBAdminTokenManager> KeylessMgr = MakeShared<FEFBAdminTokenManager>(KeylessCred, TArray<FString>(), 300.0, TestClock, ServerClock);

	Mock->AddResponse(EEFHttpVerb::Get, TEXT("service-accounts/default/token"), 200, TEXT("{\"access_token\":\"ya29.meta-1\",\"expires_in\":3600}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("service-accounts/default/token"), 503, TEXT("transient"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("service-accounts/default/token"), 200, TEXT("{\"access_token\":\"ya29.meta-2\",\"expires_in\":3600}"), {}, true);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("service-accounts/default/email"), 200, TEXT("gce-sa@demo-proj.iam.gserviceaccount.com\n"), {}, true);

	FString MetaTok1, MetaTok2, MetaEmail;
	KeylessMgr->GetAccessToken(false, [&MetaTok1](const FEFBError& E, const FString& T) { if (E.IsOk()) MetaTok1 = T; });
	PumpAdminTicker(10);
	TestEqual(TEXT("Metadata token 1 fetched"), MetaTok1, TEXT("ya29.meta-1"));

	// Force refresh hits transient 503; subsequent force refresh must STILL probe metadata (not permanently poisoned)
	bool bTransientFailed = false;
	KeylessMgr->GetAccessToken(true, [&bTransientFailed](const FEFBError& E, const FString&) { bTransientFailed = !E.IsOk(); });
	PumpAdminTicker(10);
	TestTrue(TEXT("Transient 503 surfaced error"), bTransientFailed);
	TestClock->AdvanceSeconds(5.0);
	KeylessMgr->GetAccessToken(true, [&MetaTok2](const FEFBError& E, const FString& T) { if (E.IsOk()) MetaTok2 = T; });
	PumpAdminTicker(10);
	TestEqual(TEXT("Metadata recovered after transient 503"), MetaTok2, TEXT("ya29.meta-2"));

	KeylessMgr->ResolveServiceAccountEmail([&MetaEmail](const FEFBError& E, const FString& Email) { if (E.IsOk()) MetaEmail = Email; });
	PumpAdminTicker(10);
	TestEqual(TEXT("Keyless metadata email resolved and trimmed"), MetaEmail, TEXT("gce-sa@demo-proj.iam.gserviceaccount.com"));

	KeylessMgr->Shutdown();
	FEFBAdminTokenManager::ResetMetadataProbeForTesting();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBAdminAuthCryptoAndVerifiersTest,
	"UnrealExtendedFirebase.Admin.AuthCryptoAndVerifiers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBAdminAuthCryptoAndVerifiersTest::RunTest(const FString& Parameters)
{
	FString PrivPem, PubPem, CertPem, ModN, ExpE;
	FEFBError Err;
	TestTrue(TEXT("Generated RSA key"), EFBJwt::GenerateTestRsa2048KeyPair(PrivPem, PubPem, CertPem, ModN, ExpE, Err));

	FEFScopedHttpMock Mock;
	TSharedRef<FEFBTestClock> TestClock = MakeShared<FEFBTestClock>();
	const int64 NowUnix = TestClock->NowUtc().ToUnixTimestamp();

	FEFBAdminClientConfig Cfg;
	Cfg.ProjectId = TEXT("demo-proj");
	Cfg.ProjectNumber = TEXT("123456789");
	Cfg.Credential.ProjectId = TEXT("demo-proj");
	Cfg.Credential.ClientEmail = TEXT("srv@demo-proj.iam.gserviceaccount.com");
	Cfg.Credential.PrivateKeyId = TEXT("kid-main");
	Cfg.Credential.PrivateKeyPem = PrivPem;
	Cfg.Clock = TestClock;
	TSharedRef<FEFBAdminClient> Client = FEFBAdminClient::Create(Cfg);

	// 1. Custom token minting + reserved claim rejection (§9.4)
	FString MintedCustomToken;
	Client->Auth().CreateCustomToken(TEXT("player-42"), TEXT("{\"role\":\"gm\"}"), [&MintedCustomToken](const FEFBError& E, const FString& T)
	{
		if (E.IsOk()) MintedCustomToken = T;
	});
	TestFalse(TEXT("Custom token minted"), MintedCustomToken.IsEmpty());
	FEFBDecodedJwt CustomDecoded;
	TestTrue(TEXT("Minted custom token verifies against public key"), EFBJwt::VerifyRs256WithPublicKeyPem(MintedCustomToken, PubPem, CustomDecoded, Err));
	TestTrue(TEXT("Custom token payload includes uid"), CustomDecoded.PayloadJson.Contains(TEXT("\"uid\":\"player-42\"")));

	FEFBError ReservedErr;
	Client->Auth().CreateCustomToken(TEXT("player-42"), TEXT("{\"firebase\":true}"), [&ReservedErr](const FEFBError& E, const FString&) { ReservedErr = E; });
	TestTrue(TEXT("Reserved claim 'firebase' rejected"), ReservedErr.HasCode(EFBResultCodes::InvalidArgument));

	Client->Auth().CreateCustomToken(TEXT("player-42"), TEXT("{\"user_id\":\"x\"}"), [&ReservedErr](const FEFBError& E, const FString&) { ReservedErr = E; });
	TestTrue(TEXT("Reserved claim 'user_id' rejected"), ReservedErr.HasCode(EFBResultCodes::InvalidArgument));

	// 2. ID Token Verifier: s-maxage vs max-age parsing, valid RS256, missing auth_time, multi-aud, expired, revoked & disabled (§9.4)
	const FString CertsJson = FString::Printf(TEXT("{\"kid-1\":\"%s\"}"), *EscapeJsonPem(CertPem));
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("securetoken@system.gserviceaccount.com"), 200, CertsJson, { { TEXT("Cache-Control"), TEXT("public, s-maxage=10, max-age=3600") } });
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("oauth2.googleapis.com/token"), 200, TEXT("{\"access_token\":\"ya29.admin\",\"expires_in\":3600}"));

	const FString ValidIdPayload = FString::Printf(
		TEXT("{\"iss\":\"https://securetoken.google.com/demo-proj\",\"aud\":\"demo-proj\",\"sub\":\"uid-1\",\"iat\":%lld,\"auth_time\":%lld,\"exp\":%lld,\"email\":\"a@b.com\",\"email_verified\":true,\"firebase\":{\"sign_in_provider\":\"password\"},\"tier\":\"vip\"}"),
		NowUnix - 60, NowUnix - 120, NowUnix + 3600);
	FString ValidIdToken;
	TestTrue(TEXT("Signed test ID token"), EFBJwt::SignJwtRs256(ValidIdPayload, PrivPem, TEXT("kid-1"), ValidIdToken, Err));

	FEFBVerifiedIdToken Verified;
	bool bVerifiedOk = false;
	Client->Auth().VerifyIdToken(ValidIdToken, false, [&Verified, &bVerifiedOk](const FEFBError& E, const FEFBVerifiedIdToken& V)
	{
		bVerifiedOk = E.IsOk();
		Verified = V;
	});
	PumpAdminTicker(15);
	TestTrue(TEXT("Valid RS256 ID token verified"), bVerifiedOk);
	TestEqual(TEXT("Verified uid"), Verified.Uid, TEXT("uid-1"));
	TestEqual(TEXT("Verified email"), Verified.Email, TEXT("a@b.com"));
	TestEqual(TEXT("Verified provider"), Verified.SignInProvider, TEXT("password"));

	// Missing auth_time rejected
	const FString NoAuthTimePayload = FString::Printf(
		TEXT("{\"iss\":\"https://securetoken.google.com/demo-proj\",\"aud\":\"demo-proj\",\"sub\":\"uid-1\",\"iat\":%lld,\"exp\":%lld}"),
		NowUnix - 60, NowUnix + 3600);
	FString NoAuthTimeTok;
	TestTrue(TEXT("Signed no-auth_time token"), EFBJwt::SignJwtRs256(NoAuthTimePayload, PrivPem, TEXT("kid-1"), NoAuthTimeTok, Err));
	FEFBError NoAuthTimeErr;
	Client->Auth().VerifyIdToken(NoAuthTimeTok, false, [&NoAuthTimeErr](const FEFBError& E, const FEFBVerifiedIdToken&) { NoAuthTimeErr = E; });
	PumpAdminTicker(10);
	TestTrue(TEXT("ID token missing auth_time rejected"), NoAuthTimeErr.HasCode(EFBResultCodes::Unauthenticated));

	// Multiple audiences array rejected for Firebase ID tokens
	const FString MultiAudPayload = FString::Printf(
		TEXT("{\"iss\":\"https://securetoken.google.com/demo-proj\",\"aud\":[\"demo-proj\",\"other\"],\"sub\":\"uid-1\",\"iat\":%lld,\"auth_time\":%lld,\"exp\":%lld}"),
		NowUnix - 60, NowUnix - 60, NowUnix + 3600);
	FString MultiAudTok;
	TestTrue(TEXT("Signed multi-aud token"), EFBJwt::SignJwtRs256(MultiAudPayload, PrivPem, TEXT("kid-1"), MultiAudTok, Err));
	FEFBError MultiAudErr;
	Client->Auth().VerifyIdToken(MultiAudTok, false, [&MultiAudErr](const FEFBError& E, const FEFBVerifiedIdToken&) { MultiAudErr = E; });
	PumpAdminTicker(10);
	TestTrue(TEXT("ID token with multi-aud array rejected"), MultiAudErr.HasCode(EFBResultCodes::Unauthenticated));

	// Revocation check catches validSince > auth_time
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:lookup"), 200,
		FString::Printf(TEXT("{\"users\":[{\"localId\":\"uid-1\",\"disabled\":false,\"validSince\":\"%lld\"}]}"), NowUnix - 30), {}, /*bOnce=*/true);
	FEFBError RevokedErr;
	Client->Auth().VerifyIdToken(ValidIdToken, true, [&RevokedErr](const FEFBError& E, const FEFBVerifiedIdToken&) { RevokedErr = E; });
	PumpAdminTicker(15);
	TestTrue(TEXT("Revoked token detected via validSince"), RevokedErr.HasCode(EFBResultCodes::SessionExpired));

	// Disabled user check
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:lookup"), 200,
		TEXT("{\"users\":[{\"localId\":\"uid-1\",\"disabled\":true}]}"), {}, /*bOnce=*/true);
	FEFBError DisabledErr;
	Client->Auth().VerifyIdToken(ValidIdToken, true, [&DisabledErr](const FEFBError& E, const FEFBVerifiedIdToken&) { DisabledErr = E; });
	PumpAdminTicker(15);
	TestTrue(TEXT("Disabled user detected"), DisabledErr.HasCode(EFBResultCodes::UserDisabled));

	// Expired ID token rejected
	const FString ExpiredPayload = FString::Printf(
		TEXT("{\"iss\":\"https://securetoken.google.com/demo-proj\",\"aud\":\"demo-proj\",\"sub\":\"uid-1\",\"iat\":%lld,\"auth_time\":%lld,\"exp\":%lld}"),
		NowUnix - 7200, NowUnix - 7200, NowUnix - 60);
	FString ExpiredToken;
	TestTrue(TEXT("Signed expired token"), EFBJwt::SignJwtRs256(ExpiredPayload, PrivPem, TEXT("kid-1"), ExpiredToken, Err));
	FEFBError ExpErr;
	Client->Auth().VerifyIdToken(ExpiredToken, false, [&ExpErr](const FEFBError& E, const FEFBVerifiedIdToken&) { ExpErr = E; });
	PumpAdminTicker(10);
	TestTrue(TEXT("Expired ID token rejected"), ExpErr.HasCode(EFBResultCodes::SessionExpired));

	// 3. App Check Verifier (JWKS + bConsume) & Minter (§9.4)
	const FString JwksJson = FString::Printf(TEXT("{\"keys\":[{\"kty\":\"RSA\",\"kid\":\"ac-kid-1\",\"n\":\"%s\",\"e\":\"%s\"}]}"), *ModN, *ExpE);
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("firebaseappcheck.googleapis.com/v1/jwks"), 200, JwksJson);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":verifyAppCheckToken"), 200, TEXT("{\"alreadyConsumed\":true}"));
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":exchangeCustomToken"), 200, TEXT("{\"token\":\"ac.minted.tok\",\"ttl\":\"3600s\"}"));

	const FString AcPayload = FString::Printf(
		TEXT("{\"iss\":\"https://firebaseappcheck.googleapis.com/123456789\",\"aud\":[\"projects/123456789\",\"projects/demo-proj\"],\"sub\":\"1:123456789:web:abc\",\"iat\":%lld,\"exp\":%lld}"),
		NowUnix - 30, NowUnix + 1800);
	FString AcToken;
	TestTrue(TEXT("Signed App Check token"), EFBJwt::SignJwtRs256(AcPayload, PrivPem, TEXT("ac-kid-1"), AcToken, Err));

	FEFBVerifiedAppCheckToken AcVerified;
	bool bAcOk = false;
	Client->AppCheck().VerifyToken(AcToken, /*bConsume=*/true, [&AcVerified, &bAcOk](const FEFBError& E, const FEFBVerifiedAppCheckToken& V)
	{
		bAcOk = E.IsOk();
		AcVerified = V;
	});
	PumpAdminTicker(15);
	TestTrue(TEXT("App Check JWKS + consume succeeded"), bAcOk);
	TestEqual(TEXT("Verified App Check AppId"), AcVerified.AppId, TEXT("1:123456789:web:abc"));
	TestTrue(TEXT("alreadyConsumed propagated"), AcVerified.bAlreadyConsumed);

	// Verify :verifyAppCheckToken body has app_check_token and does NOT send invalid limited_use field
	bool bFoundConsumeReq = false;
	for (const FEFHttpMockRecordedRequest& R : Mock->GetRequests())
	{
		if (R.Url.Contains(TEXT(":verifyAppCheckToken")))
		{
			bFoundConsumeReq = true;
			TestTrue(TEXT("verifyAppCheckToken body contains app_check_token"), R.Body.Contains(TEXT("\"app_check_token\"")));
			TestFalse(TEXT("verifyAppCheckToken body omits invalid limited_use field"), R.Body.Contains(TEXT("limited_use")));
		}
	}
	TestTrue(TEXT("verifyAppCheckToken request recorded"), bFoundConsumeReq);

	FEFBMintedAppCheckToken MintedAc;
	bool bMintOk = false;
	Client->AppCheck().CreateToken(TEXT("1:123456789:web:abc"), 3600, [&MintedAc, &bMintOk](const FEFBError& E, const FEFBMintedAppCheckToken& M)
	{
		bMintOk = E.IsOk();
		MintedAc = M;
	});
	PumpAdminTicker(15);
	TestTrue(TEXT("App Check token minted"), bMintOk);
	TestEqual(TEXT("Minted App Check token value"), MintedAc.Token, TEXT("ac.minted.tok"));
	TestEqual(TEXT("Minted App Check ttl"), MintedAc.TtlSeconds, static_cast<int64>(3600));

	Client->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBAdminServicesAndServerTemplateTest,
	"UnrealExtendedFirebase.Admin.ServicesAndServerTemplate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FEFBAdminServicesAndServerTemplateTest::RunTest(const FString& Parameters)
{
	FEFScopedHttpMock Mock;
	TSharedRef<FEFBTestClock> TestClock = MakeShared<FEFBTestClock>();

	FEFBAdminClientConfig Cfg;
	Cfg.ProjectId = TEXT("demo-proj");
	Cfg.DatabaseUrl = TEXT("https://demo-proj-default-rtdb.firebaseio.com");
	Cfg.StorageBucket = TEXT("demo-proj.firebasestorage.app");
	Cfg.Ga4MeasurementId = TEXT("G-TEST123");
	Cfg.Ga4ApiSecretOverride = TEXT("secret-ga4-for-test");
	Cfg.Credential.ProjectId = TEXT("demo-proj");
	Cfg.Credential.bEmulator = true;
	Cfg.Credential.ResolvedSource = EEFBAdminCredentialSource::Emulator;
	Cfg.Clock = TestClock;
	TSharedRef<FEFBAdminClient> Client = FEFBAdminClient::Create(Cfg);

	// 1. Admin Auth BatchDeleteUsers partial per-item errors (§9.5, §11.11)
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("accounts:batchDelete"), 200,
		TEXT("{\"errors\":[{\"index\":1,\"localId\":\"u2\",\"message\":\"USER_NOT_FOUND\"}]}"));
	FEFBBatchResult DelBatch;
	bool bDelOk = false;
	Client->Auth().BatchDeleteUsers({ TEXT("u1"), TEXT("u2"), TEXT("u3") }, [&DelBatch, &bDelOk](const FEFBError& E, const FEFBBatchResult& R)
	{
		bDelOk = E.IsOk();
		DelBatch = R;
	});
	PumpAdminTicker(10);
	TestTrue(TEXT("BatchDeleteUsers succeeded"), bDelOk);
	TestEqual(TEXT("BatchDeleteUsers 2 succeeded"), DelBatch.SucceededCount(), 2);
	TestEqual(TEXT("BatchDeleteUsers 1 failed"), DelBatch.FailedCount(), 1);
	TestTrue(TEXT("Item 1 mapped to UserNotFound"), DelBatch.Items[1].Error.HasCode(EFBResultCodes::UserNotFound));

	// 2. Admin Database auth_variable_override query parameter (§9.5)
	Client->Database().SetAuthVariableOverride(TEXT("{\"uid\":\"server-impersonated\"}"));
	Mock->AddResponse(EEFHttpVerb::Get, TEXT("/scores.json"), 200, TEXT("{\"b\":20,\"a\":10}"));
	FEFBDatabaseSnapshot DbSnap;
	bool bDbOk = false;
	FEFBDatabaseQuery DbQ;
	DbQ.OrderBy = EEFBDatabaseOrderBy::Value;
	Client->Database().Query(TEXT("scores"), DbQ, [&DbSnap, &bDbOk](const FEFBError& E, const FEFBDatabaseSnapshot& S)
	{
		bDbOk = E.IsOk();
		DbSnap = S;
	});
	PumpAdminTicker(10);
	TestTrue(TEXT("Admin Database Query succeeded"), bDbOk);
	TestEqual(TEXT("Sorted by value: a first"), DbSnap.OrderedChildKeys.Num() == 2 ? DbSnap.OrderedChildKeys[0] : FString(), TEXT("a"));
	const FEFHttpMockRecordedRequest& LastDbReq = Mock->GetRequests().Last();
	TestTrue(TEXT("auth_variable_override attached to RTDB URL"), LastDbReq.Url.Contains(TEXT("auth_variable_override=")));
	TestFalse(TEXT("Admin RTDB URL never carries ?access_token= query secret (R20)"), LastDbReq.Url.Contains(TEXT("access_token=")));
	TestTrue(TEXT("Admin RTDB sends Authorization Bearer header (R20)"), LastDbReq.Headers.FindRef(TEXT("Authorization")).StartsWith(TEXT("Bearer ")));

	// 2b. Admin Firestore RunTransaction retries ABORTED with retryTransaction + backoff (no rollback on ABORTED!)
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":beginTransaction"), 200, TEXT("{\"transaction\":\"tx-1\"}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":batchGet"), 200,
		TEXT("[{\"found\":{\"name\":\"projects/demo-proj/databases/(default)/documents/counters/c1\",\"fields\":{\"val\":{\"integerValue\":\"1\"}}}}]"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":commit"), 409,
		TEXT("{\"error\":{\"code\":409,\"status\":\"ABORTED\",\"message\":\"Contention\"}}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":beginTransaction"), 200, TEXT("{\"transaction\":\"tx-2\"}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":batchGet"), 200,
		TEXT("[{\"found\":{\"name\":\"projects/demo-proj/databases/(default)/documents/counters/c1\",\"fields\":{\"val\":{\"integerValue\":\"2\"}}}}]"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT(":commit"), 200, TEXT("{\"writeResults\":[{}]}"), {}, /*bOnce=*/true);

	int32 AdminTxAttempts = 0;
	bool bAdminTxOk = false;
	Client->Firestore().RunTransaction({ TEXT("counters/c1") },
		[&AdminTxAttempts](const TArray<FEFBDocument>& Reads, FEFBWriteBatch& OutWrites, FEFBError&) -> bool
		{
			++AdminTxAttempts;
			const int64 Cur = Reads.Num() > 0 ? Reads[0].GetField(TEXT("val")).AsInt64(0) : 0;
			OutWrites.Set(TEXT("counters/c1"), {{ TEXT("val"), FEFBValue::MakeInt64(Cur + 1) }});
			return true;
		},
		[&bAdminTxOk](const FEFBError& E) { bAdminTxOk = E.IsOk(); });
	PumpAdminTicker(25, 0.05f);
	TestTrue(TEXT("Admin RunTransaction retried ABORTED and succeeded"), bAdminTxOk);
	TestEqual(TEXT("Admin RunTransaction mutator ran twice"), AdminTxAttempts, 2);
	TestEqual(TEXT("Admin RunTransaction never rolled back on ABORTED"), Mock->CountRequests(TEXT(":rollback")), 0);
	bool bSawRetryTx = false;
	for (const FEFHttpMockRecordedRequest& R : Mock->GetRequests())
	{
		if (R.Url.Contains(TEXT(":beginTransaction")) && R.Body.Contains(TEXT("\"retryTransaction\":\"tx-1\"")))
		{
			bSawRetryTx = true;
		}
	}
	TestTrue(TEXT("Second beginTransaction carried retryTransaction token"), bSawRetryTx);

	// 3. Admin Messaging: SubscribeToTopic uses new v1 topicSubscriptions and treats 409 ALREADY_EXISTS as Ok (§9.5)
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("topicSubscriptions"), 409, TEXT("{\"error\":{\"code\":409,\"status\":\"ALREADY_EXISTS\",\"message\":\"Already subscribed\"}}"));
	bool bSubOk = false;
	Client->Messaging().SubscribeToTopic(TEXT("fid-registration-1"), TEXT("patch_notes"), [&bSubOk](const FEFBError& E) { bSubOk = E.IsOk(); });
	PumpAdminTicker(10);
	TestTrue(TEXT("Topic subscribe ALREADY_EXISTS treated as Ok"), bSubOk);

	// SendEach returns FEFBBatchResult
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("messages:send"), 200, TEXT("{\"name\":\"projects/demo-proj/messages/m1\"}"), {}, /*bOnce=*/true);
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("messages:send"), 404, TEXT("{\"error\":{\"code\":404,\"status\":\"NOT_FOUND\",\"message\":\"Unregistered\"}}"), {}, /*bOnce=*/true);
	FEFBAdminMessage M1; M1.TargetTokenOrInstallationId = TEXT("reg1"); M1.NotificationTitle = TEXT("Hi");
	FEFBAdminMessage M2; M2.TargetTokenOrInstallationId = TEXT("reg2"); M2.NotificationTitle = TEXT("Hi");
	FEFBBatchResult SendBatch;
	bool bSendEachOk = false;
	Client->Messaging().SendEach({ M1, M2 }, [&SendBatch, &bSendEachOk](const FEFBError& E, const FEFBBatchResult& R)
	{
		bSendEachOk = E.IsOk();
		SendBatch = R;
	});
	PumpAdminTicker(15);
	TestTrue(TEXT("SendEach completed"), bSendEachOk);
	TestEqual(TEXT("SendEach 1 succeeded"), SendBatch.SucceededCount(), 1);
	TestEqual(TEXT("SendEach 1 failed"), SendBatch.FailedCount(), 1);

	// 4. Remote Config Server Template Local Evaluator + golden vectors verified against firebase-admin v13.10.0 (§9.5, §16.1)
	TestEqual(TEXT("RC golden bucket ('', 'player-99')"), FEFBAdminRemoteConfig::ComputePercentMicroBucket(TEXT(""), TEXT("player-99")), 23915608LL);
	TestEqual(TEXT("RC golden bucket ('seed1', 'player-99')"), FEFBAdminRemoteConfig::ComputePercentMicroBucket(TEXT("seed1"), TEXT("player-99")), 99552145LL);
	TestEqual(TEXT("RC golden bucket ('exp_2026', 'uid:abc-123')"), FEFBAdminRemoteConfig::ComputePercentMicroBucket(TEXT("exp_2026"), TEXT("uid:abc-123")), 80601153LL);
	TestEqual(TEXT("RC golden bucket ('s', '0')"), FEFBAdminRemoteConfig::ComputePercentMicroBucket(TEXT("s"), TEXT("0")), 93326942LL);
	TestEqual(TEXT("RC golden bucket UTF-8 ('unicode-seed', 'oyuncu-çğü')"),
		FEFBAdminRemoteConfig::ComputePercentMicroBucket(TEXT("unicode-seed"), FString(UTF8_TO_TCHAR("oyuncu-\xc3\xa7\xc4\x9f\xc3\xbc"))), 62059434LL);

	const int64 BucketA = FEFBAdminRemoteConfig::ComputePercentMicroBucket(TEXT("seed1"), TEXT("player-99"));
	TestEqual(TEXT("Micro-percent bucket matches golden"), BucketA, 99552145LL);

	const FString ServerTemplateJson = FString::Printf(TEXT(R"({
		"conditions": [
			{
				"name": "false_literal_must_not_match",
				"condition": { "true": false }
			},
			{
				"name": "proto_false_obj",
				"condition": { "false": {} }
			},
			{
				"name": "vip_rollout",
				"condition": {
					"andCondition": {
						"conditions": [
							{ "customSignal": { "customSignalKey": "tier", "customSignalOperator": "STRING_EXACTLY_MATCHES", "targetCustomSignalValues": [" vip "] } },
							{ "customSignal": { "customSignalKey": "client_ver", "customSignalOperator": "SEMANTIC_VERSION_GREATER_EQUAL", "targetCustomSignalValues": ["1.2.0"] } },
							{ "customSignal": { "customSignalKey": "level", "customSignalOperator": "NUMERIC_GREATER_THAN", "targetCustomSignalValues": ["10"] } },
							{ "percent": { "seed": "seed1", "percentOperator": "LESS_OR_EQUAL", "microPercent": %lld } }
						]
					}
				}
			},
			{
				"name": "regex_beta",
				"condition": {
					"customSignal": { "customSignalKey": "build_tag", "customSignalOperator": "STRING_CONTAINS_REGEX", "targetCustomSignalValues": ["^beta-[0-9]+$"] }
				}
			},
			{
				"name": "fallback_true",
				"condition": { "true": {} }
			}
		],
		"parameters": {
			"drop_rate": {
				"defaultValue": { "value": "1.0" },
				"conditionalValues": {
					"false_literal_must_not_match": { "value": "999.0" },
					"proto_false_obj": { "value": "888.0" },
					"vip_rollout": { "value": "2.5" },
					"regex_beta": { "value": "2.0" },
					"fallback_true": { "value": "1.5" }
				}
			},
			"in_app_override": {
				"defaultValue": { "value": "server_default" },
				"conditionalValues": {
					"fallback_true": { "useInAppDefault": true }
				}
			},
			"motd": {
				"defaultValue": { "value": "Welcome" }
			}
		}
	})"), BucketA);

	FEFBServerConfigEvalContext Ctx;
	Ctx.RandomizationId = TEXT("player-99");
	Ctx.CustomSignals.Add(TEXT("tier"), TEXT("vip"));
	Ctx.CustomSignals.Add(TEXT("client_ver"), TEXT("1.2")); // equals 1.2.0 via SemVer zero-padding
	Ctx.CustomSignals.Add(TEXT("level"), TEXT("25"));
	Ctx.CustomSignals.Add(TEXT("build_tag"), TEXT("beta-42"));

	TMap<FString, FString> Resolved;
	FEFBError EvalErr;
	TestTrue(TEXT("Server template evaluated"), FEFBAdminRemoteConfig::EvaluateServerTemplate(ServerTemplateJson, Ctx, Resolved, EvalErr));
	TestEqual(TEXT("vip_rollout matched first (true:false and false:{} skipped)"), Resolved.FindRef(TEXT("drop_rate")), TEXT("2.5"));
	TestEqual(TEXT("defaultValue fallback used"), Resolved.FindRef(TEXT("motd")), TEXT("Welcome"));
	TestFalse(TEXT("useInAppDefault omits parameter instead of falling back to server default"), Resolved.Contains(TEXT("in_app_override")));

	// Non-numeric level ("25abc") must fail strict numeric check -> falls through to regex_beta!
	Ctx.CustomSignals.Add(TEXT("level"), TEXT("25abc"));
	TestTrue(TEXT("Server template evaluated with non-numeric level"), FEFBAdminRemoteConfig::EvaluateServerTemplate(ServerTemplateJson, Ctx, Resolved, EvalErr));
	TestEqual(TEXT("Strict numeric rejected '25abc' and fell through to regex_beta"), Resolved.FindRef(TEXT("drop_rate")), TEXT("2.0"));

	// Without regex match, falls through to protobuf {"true": {}} fallback_true
	Ctx.CustomSignals.Add(TEXT("build_tag"), TEXT("release"));
	TestTrue(TEXT("Server template evaluated for release tag"), FEFBAdminRemoteConfig::EvaluateServerTemplate(ServerTemplateJson, Ctx, Resolved, EvalErr));
	TestEqual(TEXT("fallback_true matched via protobuf empty object"), Resolved.FindRef(TEXT("drop_rate")), TEXT("1.5"));

	// 5. Admin Analytics server event send
	Mock->AddResponse(EEFHttpVerb::Post, TEXT("/mp/collect"), 204, FString());
	FEFBAdminAnalyticsEvent PurchaseEv;
	PurchaseEv.Name = TEXT("purchase");
	PurchaseEv.Params.Add(TEXT("currency"), TEXT("USD"));
	bool bGaOk = false;
	Client->Analytics().SendEvents(TEXT("client-123"), TEXT("uid-1"), { PurchaseEv }, [&bGaOk](const FEFBError& E) { bGaOk = E.IsOk(); });
	PumpAdminTicker(10);
	TestTrue(TEXT("Admin GA4 server event sent"), bGaOk);

	Client->Shutdown();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
