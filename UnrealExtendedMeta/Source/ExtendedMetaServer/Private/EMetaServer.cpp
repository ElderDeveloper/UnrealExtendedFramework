// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaServer.h"
#include "EFFoundationVersion.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 18, "UnrealExtendedMeta");

#include "Dom/JsonObject.h"
#include "HAL/PlatformMisc.h"
#include "Http/EFHttpClient.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

IMPLEMENT_MODULE(FDefaultModuleImpl, ExtendedMetaServer)

void FEMetaServerCall::Cancel() const
{
    if (const TSharedPtr<FEFHttpOperation> Active = Operation.Pin())
        Active->Cancel();
}

namespace EMetaServerPrivate
{
    const FName Source(TEXT("MetaServer"));
    using FDone = FEMetaServer::FDone;
    using FBody = TSharedRef<FJsonObject>;

    FEMetaServerCall Reject(FDone Done)
    {
        if (Done)
            Done(FEFResult::NotAvailable(Source, TEXT("Server operation disabled or misconfigured.")), EMetaServerState::Failed);
        return FEMetaServerCall();
    }

    bool ValidOrigin(const FString& Origin)
    {
        if (!Origin.StartsWith(TEXT("https://")) || Origin.Len() <= 8 || Origin.Len() > 261)
            return false;
        for (int32 I = 8; I < Origin.Len(); ++I)
        {
            const TCHAR Ch = Origin[I];
            if (!((Ch >= 'a' && Ch <= 'z') || (Ch >= 'A' && Ch <= 'Z') ||
                (Ch >= '0' && Ch <= '9') || Ch == '-' || Ch == '.'))
                return false;
        }
        return true;
    }

    EMetaServerState ParseState(const FString& Path, const FString& Data)
    {
        TSharedPtr<FJsonObject> Reply;
        FString State;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Data), Reply) ||
            !Reply.IsValid() || !Reply->TryGetStringField(TEXT("state"), State))
            return EMetaServerState::Failed;
        if (Path == TEXT("/v1/quest/reconcile"))
        {
            if (State == TEXT("granted")) return EMetaServerState::Granted;
            if (State == TEXT("consumed")) return EMetaServerState::Consumed;
            if (State == TEXT("review")) return EMetaServerState::Review;
            if (State == TEXT("revoked")) return EMetaServerState::Revoked;
        }
        if (Path == TEXT("/v1/mobile/decision") && State == TEXT("updated")) return EMetaServerState::Updated;
        if (Path == TEXT("/v1/mobile/event") && State == TEXT("sent")) return EMetaServerState::Sent;
        return EMetaServerState::Failed;
    }

    FEMetaServerCall Post(const FString& Origin, const FString& Path, const FString& Key,
        const FBody& Body, FDone Done)
    {
        if (!ValidOrigin(Origin) || Key.Len() < 32 || Key.Len() > 256)
            return Reject(MoveTemp(Done));
        for (TCHAR Ch : Key)
        {
            if (Ch < 33 || Ch > 126)
                return Reject(MoveTemp(Done));
        }

        FEFHttpRequest Request;
        Request.Url = Origin + Path;
        Request.LogUrlOverride = TEXT("https://meta-service.invalid") + Path;
        Request.Verb = EEFHttpVerb::Post;
        Request.TimeoutSeconds = 35.f;
        Request.MaxRetries = 0;
        Request.MaxResponseBytes = 4096;
        Request.ResponseBodyMode = EEFHttpResponseBodyMode::Text;
        Request.bLogFailuresAsWarnings = false;
        Request.Headers.Add(TEXT("Authorization"), TEXT("Bearer ") + Key);
        Request.Headers.Add(TEXT("X-Request-Id"), FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower));
        Request.Headers.Add(TEXT("X-Timestamp"), LexToString(FDateTime::UtcNow().ToUnixTimestamp()));
        if (!FJsonSerializer::Serialize(Body, TJsonWriterFactory<>::Create(&Request.Body)))
            return Reject(MoveTemp(Done));
        return FEMetaServerCall(FEFHttpOperation::Start(Request,
            [Done = MoveTemp(Done), Path](const FEFHttpResponse& Response)
            {
                if (!Done) return;
                if (Response.Result == EEFHttpResult::Cancelled)
                {
                    Done(FEFResult::Cancelled(Source), EMetaServerState::Failed);
                    return;
                }
                const EMetaServerState State = Response.Result == EEFHttpResult::Success && Response.StatusCode == 200
                    ? ParseState(Path, Response.Body) : EMetaServerState::Failed;
                if (State == EMetaServerState::Failed || State == EMetaServerState::Review || State == EMetaServerState::Revoked)
                {
                    Done(FEFResult::Failure(Source, TEXT("NotConfirmed"),
                        TEXT("Server operation was not confirmed."), false, Response.StatusCode), State);
                    return;
                }
                Done(FEFResult::Success(Source), State);
            }));
    }

    FEMetaServerCall Send(const TCHAR* Path, const TCHAR* Credential, const FBody& Body, FDone Done)
    {
        return Post(FPlatformMisc::GetEnvironmentVariable(TEXT("EMETA_BACKEND_ORIGIN")), Path,
            FPlatformMisc::GetEnvironmentVariable(Credential), Body, MoveTemp(Done));
    }
}

FEMetaServerCall FEMetaServer::Reconcile(const FString& UserId, const FString& FreshNonce,
    const FString& Sku, const FString& PurchaseId, FDone Done)
{
#if EMETA_SERVER_VERIFYPURCHASES
    const auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("user_id"), UserId);
    Body->SetStringField(TEXT("nonce"), FreshNonce);
    Body->SetStringField(TEXT("sku"), Sku);
    Body->SetStringField(TEXT("purchase_id"), PurchaseId);
    return EMetaServerPrivate::Send(TEXT("/v1/quest/reconcile"), TEXT("EMETA_COMMERCE_KEY"), Body, MoveTemp(Done));
#else
    return EMetaServerPrivate::Reject(MoveTemp(Done));
#endif
}

FEMetaServerCall FEMetaServer::SetDecision(const FString& AppId, const FGuid& InstallId,
    int32 Revision, bool bAuthorized, FDone Done)
{
#if EMETA_SERVER_CONVERSIONS
    const auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("app_id"), AppId);
    Body->SetStringField(TEXT("anon_id"), InstallId.ToString(EGuidFormats::DigitsWithHyphensLower));
    Body->SetNumberField(TEXT("revision"), Revision);
    Body->SetBoolField(TEXT("authorized"), bAuthorized);
    return EMetaServerPrivate::Send(TEXT("/v1/mobile/decision"), TEXT("EMETA_DECISION_KEY"), Body, MoveTemp(Done));
#else
    return EMetaServerPrivate::Reject(MoveTemp(Done));
#endif
}

FEMetaServerCall FEMetaServer::Submit(const FEMetaConversion& Event, FDone Done)
{
#if EMETA_SERVER_CONVERSIONS
    const auto Body = MakeShared<FJsonObject>();
    Body->SetStringField(TEXT("app_id"), Event.AppId);
    Body->SetStringField(TEXT("anon_id"), Event.InstallId.ToString(EGuidFormats::DigitsWithHyphensLower));
    Body->SetNumberField(TEXT("revision"), Event.DecisionRevision);
    Body->SetStringField(TEXT("event_id"), Event.EventId.ToString(EGuidFormats::DigitsWithHyphensLower));
    Body->SetNumberField(TEXT("event_time"), static_cast<double>(Event.EventTimeUtc));
    Body->SetStringField(TEXT("platform"), Event.Platform);
    Body->SetStringField(TEXT("os_version"), Event.OSVersion);
    Body->SetBoolField(TEXT("tracking"), Event.bTrackingAuthorized);
    Body->SetStringField(TEXT("event_name"), Event.Name);
    if (Event.Name == TEXT("Purchase"))
    {
        Body->SetNumberField(TEXT("cents"), Event.Cents);
        Body->SetStringField(TEXT("currency"), Event.Currency);
    }
    return EMetaServerPrivate::Send(TEXT("/v1/mobile/event"), TEXT("EMETA_EVENTS_KEY"), Body, MoveTemp(Done));
#else
    return EMetaServerPrivate::Reject(MoveTemp(Done));
#endif
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Http/EFHttpMock.h"
#include "Misc/AutomationTest.h"

namespace EMetaServerPrivate
{
    struct FCheckResult
    {
        int32 Answers = 0;
        bool bAccepted = false;
        bool bRedacted = false;
    };

    class FCheckRelay final : public IAutomationLatentCommand
    {
    public:
        explicit FCheckRelay(FAutomationTestBase* InTest) : Test(InTest) {}

        virtual bool Update() override
        {
            if (!Mock)
            {
                Mock = MakeUnique<FEFScopedHttpMock>();
                const FString Url(TEXT("https://fixture.invalid"));
                const FString Commerce(TEXT("/v1/quest/reconcile"));
                const FString Events(TEXT("/v1/mobile/event"));
                (*Mock)->AddResponse(EEFHttpVerb::Post, Commerce, 200, TEXT("{\"state\":\"consumed\"}"));
                (*Mock)->AddResponse(EEFHttpVerb::Post, Events, 401, TEXT("mock-vendor-error"));
                const FString Key = FString::ChrN(32, TEXT('x'));
                Deadline = FPlatformTime::Seconds() + 4.0;
                A = Post(Url, Commerce, Key, MakeShared<FJsonObject>(), [ResultState = Checks](const FEFResult& Result, EMetaServerState State)
                {
                    ResultState->bAccepted = Result.IsSuccess() && State == EMetaServerState::Consumed;
                    ++ResultState->Answers;
                });
                B = Post(Url, Events, Key, MakeShared<FJsonObject>(), [ResultState = Checks](const FEFResult& Result, EMetaServerState State)
                {
                    ResultState->bRedacted = !Result.IsSuccess() && Result.HttpStatus == 401
                        && State == EMetaServerState::Failed && !Result.Message.Contains(TEXT("mock-vendor-error"));
                    ++ResultState->Answers;
                });
                return false;
            }
            if (Checks->Answers < 2 && FPlatformTime::Seconds() < Deadline)
                return false;
            if (Checks->Answers != 2)
            {
                Test->AddError(TEXT("Server relay callback count mismatch"));
                A.Cancel();
                B.Cancel();
            }
            Test->TestTrue(TEXT("Validated grant reply"), Checks->bAccepted);
            Test->TestTrue(TEXT("Redacted rejection"), Checks->bRedacted);
            Test->TestEqual(TEXT("No automatic retries"), (*Mock)->GetRequests().Num(), 2);
            return true;
        }
    private:
        FAutomationTestBase* Test;
        TUniquePtr<FEFScopedHttpMock> Mock;
        FEMetaServerCall A, B;
        TSharedRef<FCheckResult> Checks = MakeShared<FCheckResult>();
        double Deadline = 0.0;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaServerTest, "UnrealExtendedMeta.Server.Relay",
    EAutomationTestFlags::ServerContext | EAutomationTestFlags::ProductFilter)

bool FEMetaServerTest::RunTest(const FString&)
{
    using namespace EMetaServerPrivate;
    TestFalse(TEXT("No plaintext"), ValidOrigin(TEXT("http://fixture.invalid")));
    TestFalse(TEXT("No redirects in origin"), ValidOrigin(TEXT("https://fixture.invalid/redirect")));
    TestTrue(TEXT("Reject wrong endpoint data"),
        ParseState(TEXT("/v1/quest/reconcile"), TEXT("{\"state\":\"sent\"}")) == EMetaServerState::Failed);
    ADD_LATENT_AUTOMATION_COMMAND(FCheckRelay(this));
    return true;
}
#endif
