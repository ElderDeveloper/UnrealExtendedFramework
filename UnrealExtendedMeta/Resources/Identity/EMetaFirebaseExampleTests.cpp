// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaFirebaseExample.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaFirebaseExampleTest, "UnrealExtendedMeta.Example.Firebase",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEMetaFirebaseExampleTest::RunTest(const FString&)
{
    FEMetaReply Reply;
    Reply.Result = FEFResult::Success(TEXT("MetaMobile"));
    Reply.Data.Add(TEXT("Token"), TEXT("fixture"));
    Reply.Data.Add(TEXT("TokenType"), TEXT("AccessToken"));
    FEFBCredential Credential;
    TestTrue(TEXT("Classic login"), EMetaFacebook::FirebaseCredential(Reply, Credential)
        && Credential.ProviderId == TEXT("facebook.com") && !Credential.AccessToken.IsEmpty()
        && Credential.Token.IsEmpty() && Credential.RawNonce.IsEmpty());
    Reply.Data.Add(TEXT("TokenType"), TEXT("AuthenticationToken"));
    TestFalse(TEXT("Missing nonce"), EMetaFacebook::FirebaseCredential(Reply, Credential));
    Reply.Data.Add(TEXT("RawNonce"), TEXT("fixture-nonce"));
    TestTrue(TEXT("OIDC credential"), EMetaFacebook::FirebaseCredential(Reply, Credential)
        && Credential.AccessToken.IsEmpty() && !Credential.Token.IsEmpty() && !Credential.RawNonce.IsEmpty());
    Reply.Result = FEFResult::Success(TEXT("MetaQuest"));
    TestFalse(TEXT("Reject other sources"), EMetaFacebook::FirebaseCredential(Reply, Credential));
    TestTrue(TEXT("Link stays on the exact account"),
        EMetaFacebook::FirebaseUserMatches(TEXT("Ab1"), TEXT("Ab1"), true, TEXT("Ab1")));
    TestFalse(TEXT("Link rejects a case-only switch from the original account"),
        EMetaFacebook::FirebaseUserMatches(TEXT("Ab1"), TEXT("Ab1"), true, TEXT("ab1")));
    TestFalse(TEXT("Sign-in rejects a case-only difference from the active account"),
        EMetaFacebook::FirebaseUserMatches(TEXT("Ab1"), TEXT("ab1"), false, FString()));
    TestFalse(TEXT("An empty UID never confirms sign-in"),
        EMetaFacebook::FirebaseUserMatches(FString(), FString(), false, FString()));
    return true;
}
#endif
