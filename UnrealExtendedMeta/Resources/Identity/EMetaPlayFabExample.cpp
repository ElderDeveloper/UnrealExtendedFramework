// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaPlayFabExample.h"
#include "Http/EFHttpClient.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Shared/EPFSettings.h"

namespace EMetaFacebook
{
    static bool PlayFabBody(const FString& TitleId, const FEMetaReply& Reply, bool bLink, FString& Body)
    {
        if (!Valid(Reply) || TitleId.IsEmpty() || TitleId.Len() > 63) return false;
        for (TCHAR Ch : TitleId)
        {
            if (!((Ch >= 'a' && Ch <= 'z') || (Ch >= 'A' && Ch <= 'Z') || (Ch >= '0' && Ch <= '9')))
                return false;
        }
        const auto Data = MakeShared<FJsonObject>();
        Data->SetStringField(Reply.Data.FindChecked(TEXT("TokenType")), Reply.Data.FindChecked(TEXT("Token")));
        if (bLink)
            Data->SetBoolField(TEXT("ForceLink"), false);
        else
        {
            Data->SetStringField(TEXT("TitleId"), TitleId);
            Data->SetBoolField(TEXT("CreateAccount"), false);
        }
        return FJsonSerializer::Serialize(Data, TJsonWriterFactory<>::Create(&Body));
    }

    static FEFResult ReadPlayFab(const FEFHttpResponse& Response, bool bLink, FEPFAuthContext& Context)
    {
        TSharedPtr<FJsonObject> Json;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response.Body), Json) || !Json.IsValid())
            return Failure();
        double Code = 0;
        const TSharedPtr<FJsonObject>* Data = nullptr;
        if (Response.Result != EEFHttpResult::Success || Response.StatusCode != 200 ||
            !Json->TryGetNumberField(TEXT("code"), Code) || Code != 200 ||
            !Json->TryGetObjectField(TEXT("data"), Data) || !Data || !Data->IsValid())
        {
            FString Error;
            Json->TryGetStringField(TEXT("error"), Error);
            return Failure(Error == TEXT("AccountAlreadyLinked") || Error == TEXT("LinkedAccountAlreadyClaimed"));
        }
        if (!bLink)
        {
            if (!(*Data)->TryGetStringField(TEXT("SessionTicket"), Context.SessionTicket)
                || !(*Data)->TryGetStringField(TEXT("PlayFabId"), Context.PlayFabId)
                || Context.PlayFabId.IsEmpty() || !Context.HasSessionTicket())
                return Failure();
            const TSharedPtr<FJsonObject>* Token = nullptr;
            const TSharedPtr<FJsonObject>* Entity = nullptr;
            if ((*Data)->TryGetObjectField(TEXT("EntityToken"), Token) && Token && Token->IsValid()
                && (*Token)->TryGetObjectField(TEXT("Entity"), Entity) && Entity && Entity->IsValid())
            {
                (*Token)->TryGetStringField(TEXT("EntityToken"), Context.EntityToken);
                (*Entity)->TryGetStringField(TEXT("Type"), Context.EntityType);
                (*Entity)->TryGetStringField(TEXT("Id"), Context.EntityId);
            }
        }
        return FEFResult::Success(TEXT("MetaIdentity"));
    }
}

void UEMetaPlayFabExample::Authenticate(uint64 ExpectedGeneration, const FString& ExpectedTicket, EMetaFacebook::EIntent Intent,
    const FEMetaReply& Reply, EMetaFacebook::FDone Done)
{
    const UEPFSettings* Settings = GetSettings();
    const bool bLink = Intent == EMetaFacebook::EIntent::Link;
    FEFHttpRequest Request;
    if (bClosing || Active.IsValid() || !Settings || !Settings->ApiBaseUrlOverride.IsEmpty()
        || ExpectedGeneration != GetSessionGeneration() || bLink != IsAuthenticated() || bLink == ExpectedTicket.IsEmpty()
        || !ExpectedTicket.Equals(GetSessionTicket(), ESearchCase::CaseSensitive)
        || !EMetaFacebook::PlayFabBody(Settings->TitleId, Reply, bLink, Request.Body))
    {
        if (Done) Done(EMetaFacebook::Failure());
        return;
    }
    Request.Url = Settings->GetApiBaseUrl() + (bLink ? TEXT("/Client/LinkFacebookAccount") : TEXT("/Client/LoginWithFacebook"));
    Request.LogUrlOverride = TEXT("https://title.playfabapi.com/Client/identity");
    Request.Verb = EEFHttpVerb::Post;
    Request.MaxResponseBytes = 1024 * 1024;
    Request.MaxRetries = 0;
    Request.bLogFailuresAsWarnings = false;
    Request.TimeoutSeconds = 15.f;
    if (bLink) Request.Headers.Add(TEXT("X-Authorization"), ExpectedTicket);
    Pending = MoveTemp(Done);
    TWeakObjectPtr<UEMetaPlayFabExample> Weak(this);
    Active = FEFHttpOperation::Start(Request, [Weak, ExpectedTicket, bLink, ExpectedGeneration](const FEFHttpResponse& Response)
    {
        UEMetaPlayFabExample* Self = Weak.Get();
        if (!Self || Self->bClosing) return;
        if (ExpectedGeneration != Self->GetSessionGeneration()
            || !ExpectedTicket.Equals(Self->GetSessionTicket(), ESearchCase::CaseSensitive)
            || bLink != Self->IsAuthenticated())
        {
            Self->Finish(FEFResult::Cancelled(TEXT("MetaIdentity")));
            return;
        }
        FEPFAuthContext Context;
        const FEFResult Result = EMetaFacebook::ReadPlayFab(Response, bLink, Context);
        if (!bLink && Result.IsSuccess()) Self->SetSharedAuthContext(Context);
        Self->Finish(Result);
    });
}

void UEMetaPlayFabExample::Finish(const FEFResult& Result)
{
    Active.Reset();
    EMetaFacebook::FDone Done = MoveTemp(Pending);
    Pending = nullptr;
    if (Done) Done(Result);
}

void UEMetaPlayFabExample::CancelPending()
{
    if (!Active.IsValid()) return;
    Active->Cancel(false);
    Finish(FEFResult::Cancelled(TEXT("MetaIdentity")));
}

void UEMetaPlayFabExample::Deinitialize()
{
    bClosing = true;
    CancelPending();
    Super::Deinitialize();
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Auth/EPFAuthSubsystem.h"
#include "Http/EFHttpMock.h"
#include "Misc/AutomationTest.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaPlayFabExampleTest, "UnrealExtendedMeta.Example.PlayFab",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEMetaPlayFabExampleTest::RunTest(const FString&)
{
    FEMetaReply Reply;
    Reply.Result = FEFResult::Success(TEXT("MetaMobile"));
    Reply.Data.Add(TEXT("Token"), TEXT("fixture"));
    Reply.Data.Add(TEXT("TokenType"), TEXT("AuthenticationToken"));
    FString Body;
    TestFalse(TEXT("Reject missing raw nonce"), EMetaFacebook::PlayFabBody(TEXT("A1"), Reply, true, Body));
    Reply.Data.Add(TEXT("RawNonce"), TEXT("fixture-nonce"));
    TestTrue(TEXT("Limited link"), EMetaFacebook::PlayFabBody(TEXT("A1"), Reply, true, Body));
    TestTrue(TEXT("Only send the Limited credential"), Body.Contains(TEXT("AuthenticationToken"))
        && !Body.Contains(TEXT("AccessToken")) && !Body.Contains(TEXT("fixture-nonce")));
    TSharedPtr<FJsonObject> Data;
    bool bForce = true;
    TestTrue(TEXT("Never force a link"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Body), Data)
        && Data.IsValid() && Data->TryGetBoolField(TEXT("ForceLink"), bForce) && !bForce);
    FEFHttpResponse Response;
    Response.StatusCode = 400;
    Response.Body = TEXT("{\"error\":\"LinkedAccountAlreadyClaimed\"}");
    FEPFAuthContext Context;
    TestTrue(TEXT("Credential collision"), EMetaFacebook::ReadPlayFab(Response, true, Context).HasCode(TEXT("AccountConflict")));
    TestFalse(TEXT("No new session after conflict"), Context.HasSessionTicket());

    // A logout while the native dialog is open can leave two identical empty
    // tickets. Neither the dialog reply nor a late HTTP success may sign in.
    struct FState
    {
        TGuardValue<FString> Title{GetMutableDefault<UEPFSettings>()->TitleId, FString(TEXT("A1"))};
        TGuardValue<FString> Base{GetMutableDefault<UEPFSettings>()->ApiBaseUrlOverride, FString()};
        FEFScopedHttpMock Mock;
        EFTest::FScopedGameInstance Game;
        int32 Rejections = 0;
        int32 Completions = 0;
        bool bCancelled = false;
    };
    const auto State = MakeShared<FState>();
    auto* Auth = State->Game.GetSubsystem<UEPFAuthSubsystem>();
    auto* Bridge = State->Game.GetSubsystem<UEMetaPlayFabExample>();
    if (!TestNotNull(TEXT("Auth subsystem"), Auth) || !TestNotNull(TEXT("Example bridge"), Bridge)) return false;
    const uint64 Before = Bridge->GetSessionGeneration();
    Auth->Logout();
    Bridge->Authenticate(Before, {}, EMetaFacebook::EIntent::SignIn, Reply, [State](const FEFResult& Result)
    {
        if (Result.HasCode(TEXT("IdentityRejected"))) ++State->Rejections;
    });
    TestEqual(TEXT("Stale dialog refused"), State->Rejections, 1);
    TestEqual(TEXT("No request for stale dialog"), State->Mock->CountRequests(TEXT("/Client/LoginWithFacebook")), 0);
    State->Mock->AddResponse(EEFHttpVerb::Post, TEXT("/Client/LoginWithFacebook"), 200,
        TEXT(R"({"code":200,"data":{"SessionTicket":"synthetic","PlayFabId":"old"}})"));
    Bridge->Authenticate(Bridge->GetSessionGeneration(), {}, EMetaFacebook::EIntent::SignIn, Reply,
        [State](const FEFResult& Result)
        {
            ++State->Completions;
            State->bCancelled = Result.IsCancelled();
        });
    Auth->Logout();
    ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Late Facebook reply"), [State]() { return State->Completions > 0; }));
    ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, State]()
    {
        TestEqual(TEXT("One request for current dialog"), State->Mock->CountRequests(TEXT("/Client/LoginWithFacebook")), 1);
        TestEqual(TEXT("One completion"), State->Completions, 1);
        TestTrue(TEXT("Success after logout becomes cancellation"), State->bCancelled);
        TestFalse(TEXT("Late reply cannot restore a session"), State->Game.GetSubsystem<UEPFAuthSubsystem>()->IsLoggedIn());
    }));
    return true;
}
#endif
