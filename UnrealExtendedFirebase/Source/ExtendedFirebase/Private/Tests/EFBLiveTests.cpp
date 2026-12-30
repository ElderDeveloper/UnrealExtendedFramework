// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "EFBRestEndpoints.h"
#include "HAL/PlatformProcess.h"
#include "Http/EFHttpMock.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Misc/CommandLine.h"
#include "Rest/EFBRestInstallationsBackend.h"
#include "Rest/EFBRestRemoteConfigBackend.h"

namespace EFBLiveTests
{
	// Keep this smoke test independent of the game's active app, credential store and
	// activated template. Only the installation registered by this run may be deleted.
	struct FResult
	{
		bool bRegistered = false;
		bool bRefreshed = false;
		bool bFetched = false;
		bool bDeleted = false;
		bool Passed() const { return bRegistered && bRefreshed && bFetched && bDeleted; }
	};

	static bool WaitUntil(TFunctionRef<bool()> Ready, double TimeoutSeconds)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		while (!Ready() && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FHttpModule::Get().GetHttpManager().Tick(0.01f);
			FTSTicker::GetCoreTicker().Tick(0.01f);
			FPlatformProcess::Sleep(0.01f);
		}
		return Ready();
	}

	static FResult Probe(const FString& Project, const FString& AppId, const FString& ApiKey)
	{
		FEFBRestClientConfig Config;
		Config.ProjectId = Project;
		Config.DefaultMaxRetries = 0;
		Config.DefaultTimeoutSeconds = 10.f;
		const auto Client = MakeShared<FEFBRestClient>(Config);
		const auto Installations = MakeShared<FEFBRestInstallationsBackend>(Project, AppId, ApiKey, Client);
		const auto Remote = MakeShared<FEFBRestRemoteConfigBackend>(Project, AppId, ApiKey, Client);
		const auto Result = MakeShared<FResult>();
		const auto Registration = MakeShared<FEFBInstallationRecord>();
		const auto Token = MakeShared<FString>();
		const auto Registered = MakeShared<bool>(false);
		const FString Fid = EFBRestEndpoints::GenerateInstallationFid();
		Installations->RegisterInstallation(Fid, [Result, Registration, Fid, Registered](const FEFBError& Error, const FEFBInstallationRecord& Record)
		{
			Result->bRegistered = Error.IsOk() && Record.Fid == Fid && !Record.RefreshToken.IsEmpty();
			if (Result->bRegistered) *Registration = Record;
			*Registered = true;
		});
		if (WaitUntil([Registered] { return *Registered; }, 15) && Result->bRegistered)
		{
			const auto Refreshed = MakeShared<bool>(false);
			Installations->GenerateAuthToken(Fid, Registration->RefreshToken,
				[Result, Token, Refreshed](const FEFBError& Error, const FString& Value, int64 Lifetime)
			{
				Result->bRefreshed = Error.IsOk() && !Value.IsEmpty() && Lifetime > 0;
				if (Result->bRefreshed) *Token = Value;
				*Refreshed = true;
			});
			if (WaitUntil([Refreshed] { return *Refreshed; }, 15) && Result->bRefreshed)
			{
				const auto Fetched = MakeShared<bool>(false);
				Remote->Fetch(Fid, *Token, FString(), FString(), {}, 10.f,
					[Result, Fetched](const FEFBError& Error, const FEFBRemoteConfigFetchOutcome& Outcome)
				{
					Result->bFetched = Error.IsOk() && (Outcome.State == TEXT("UPDATE") ||
						Outcome.State == TEXT("NO_CHANGE") || Outcome.State == TEXT("NO_TEMPLATE") ||
						Outcome.State == TEXT("EMPTY_CONFIG"));
					*Fetched = true;
				});
				WaitUntil([Fetched] { return *Fetched; }, 15);
			}

			// A failed token refresh or fetch still needs the original refresh token for cleanup.
			const auto Deleted = MakeShared<bool>(false);
			Installations->DeleteInstallation(Fid, Registration->RefreshToken, [Result, Deleted](const FEFBError& Error)
			{
				Result->bDeleted = Error.IsOk() || Error.HttpStatus == 404;
				*Deleted = true;
			});
			WaitUntil([Deleted] { return *Deleted; }, 15);
		}
		Client->Shutdown();
		return *Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBLiveSuiteGateTest, "UnrealExtendedFirebase.Live.SmokeGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBLiveSuiteGateTest::RunTest(const FString&)
{
	if (!FParse::Param(FCommandLine::Get(), TEXT("FirebaseRunLiveTests")))
	{
		AddInfo(TEXT("Skipped live test. Requires -FirebaseRunLiveTests and a dedicated test project."));
		return true;
	}

	const FString Project = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_LIVE_TEST_PROJECT_ID"));
	const FString AppId = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_LIVE_TEST_APP_ID"));
	const FString ApiKey = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_LIVE_TEST_API_KEY"));
	if (Project.IsEmpty() || Project.StartsWith(TEXT("demo-")) || AppId.IsEmpty() || ApiKey.IsEmpty())
	{
		AddError(TEXT("Provide FIREBASE_LIVE_TEST_PROJECT_ID, FIREBASE_LIVE_TEST_APP_ID and FIREBASE_LIVE_TEST_API_KEY for a dedicated live project."));
		return false;
	}

	const EFBLiveTests::FResult Result = EFBLiveTests::Probe(Project, AppId, ApiKey);
	TestTrue(TEXT("Fresh installation registered"), Result.bRegistered);
	if (Result.bRegistered)
	{
		TestTrue(TEXT("Installation auth token refreshed"), Result.bRefreshed);
		if (Result.bRefreshed) TestTrue(TEXT("Remote Config fetched"), Result.bFetched);
		TestTrue(TEXT("Temporary installation deleted"), Result.bDeleted);
	}
	return Result.Passed();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBInstallationProbeTest, "UnrealExtendedFirebase.Client.InstallationProbe",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBInstallationProbeTest::RunTest(const FString&)
{
	FEFScopedHttpMock Mock;
	const auto Run = [&Mock](int32 RefreshStatus, int32 FetchStatus, int32 DeleteStatus)
	{
		Mock->Reset();
		Mock->AddResponse(EEFHttpVerb::Post, TEXT("authTokens:generate"), RefreshStatus,
			TEXT("{\"token\":\"refreshed\",\"expiresIn\":\"3600s\"}"));
		Mock->AddResponse(EEFHttpVerb::Post, TEXT("firebaseinstallations.googleapis.com"), 200,
			TEXT("{\"refreshToken\":\"temporary\"}"));
		Mock->AddResponse(EEFHttpVerb::Post, TEXT("firebaseremoteconfig.googleapis.com"), FetchStatus,
			TEXT("{\"state\":\"UPDATE\",\"entries\":{\"mode\":\"test\"}}"));
		Mock->AddResponse(EEFHttpVerb::Delete, TEXT("firebaseinstallations.googleapis.com"), DeleteStatus);
		return EFBLiveTests::Probe(TEXT("demo-efb-tests"), TEXT("1:123:web:test"), TEXT("test-key"));
	};
	TestTrue(TEXT("Complete live probe over mock transport"), Run(200, 200, 200).Passed());
	if (TestEqual(TEXT("Four requests in a successful probe"), Mock->GetRequests().Num(), 4))
	{
		TestEqual(TEXT("Fetch uses refreshed token"), Mock->GetRequests()[2].Headers.FindRef(
			TEXT("X-Goog-Firebase-Installations-Auth")), FString(TEXT("refreshed")));
	}
	const auto FailedRefresh = Run(403, 200, 200);
	TestTrue(TEXT("Failed refresh skips fetch and cleans up"), !FailedRefresh.Passed() &&
		FailedRefresh.bDeleted && Mock->CountRequests(TEXT("firebaseremoteconfig.googleapis.com")) == 0);
	const auto FailedFetch = Run(200, 403, 200);
	TestTrue(TEXT("Failed fetch cleans up"), !FailedFetch.Passed() && FailedFetch.bDeleted);
	TestFalse(TEXT("Failed cleanup fails the probe"), Run(200, 200, 403).Passed());
	return true;
}

#endif
