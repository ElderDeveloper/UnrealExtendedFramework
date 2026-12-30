// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaQuestSession.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EMetaQuestGuards.h"
#include "EMetaQuestProvider.h"
#include "Misc/AutomationTest.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaQuestBoundaryTest, "UnrealExtendedMeta.Quest.InputBoundaries",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEMetaQuestBoundaryTest::RunTest(const FString&)
{
    using namespace EMetaQuest;
    int64 Number = 0;
    TestTrue(TEXT("64-bit score"), ParseInteger(TEXT("9223372036854775807"), Number) && Number == MAX_int64);
    TestFalse(TEXT("Overflow"), ParseInteger(TEXT("9223372036854775808"), Number));
    TestFalse(TEXT("Trailing text"), ParseInteger(TEXT("1junk"), Number));
    TestFalse(TEXT("Blank"), ParseInteger(TEXT(""), Number));
    TestFalse(TEXT("Untrusted session URL"), IsIdentifier(TEXT("https://example.org")));
    TestFalse(TEXT("Oversized session"), IsIdentifier(FString::ChrN(129, 'a')));
    TestTrue(TEXT("Opaque session"), IsIdentifier(TEXT("ABC_012-a:3")));
    TestFalse(TEXT("Case-sensitive products"), ContainsId({TEXT("Token")}, TEXT("token")));

    FSession Session;
    Session.Policy.Destinations.Add(TEXT("Lobby"));
    TestFalse(TEXT("Flat apps do not offer Group Presence"), Session.Policy.Social());
    Session.Policy.bImmersive = true;
    TestTrue(TEXT("Mapped immersive app"), Session.Policy.Social());
    Session.Joins.AddDefaulted_GetRef().Lobby = TEXT("Lobby123");
    FEMetaQuestJoin Value;
    TestFalse(TEXT("Withheld until ready"), Session.Take(Value));
    Session.Status.bAccountReady = true;
    TestFalse(TEXT("Missing binding stays closed"), Session.Take(Value));
    Session.StillOwner = [] { return false; };
    TestFalse(TEXT("Switched account cannot drain the queue"), Session.Take(Value));
    Session.StillOwner = [] { return true; };
    TestTrue(TEXT("Delivered once"), Session.Take(Value) && Value.Lobby == TEXT("Lobby123"));
    TestFalse(TEXT("Cannot re-read"), Session.Take(Value));

    // The native bridge pauses without a new observation. On resume the SDK
    // may return zero before it reports the same account or a different one.
    FQueueOwner Queue;
    TestTrue(TEXT("Publishing the initial user cancels nothing"), Queue.Observe(11, EQueueObservation::Ready) == 0);
    TestTrue(TEXT("Unknown user on resume is inconclusive"), Queue.Observe(0, EQueueObservation::Checking) == 0);
    TestTrue(TEXT("The same user keeps pending writes"), Queue.Observe(11, EQueueObservation::Ready) == 0);
    TestTrue(TEXT("A switch during suspension retires only the previous user"),
        Queue.Observe(22, EQueueObservation::Checking) == 11);
    TestTrue(TEXT("Verification of the new user cannot cancel twice"), Queue.Observe(22, EQueueObservation::Ready) == 0);
    TestTrue(TEXT("Confirmed sign-out retires the new user"), Queue.Observe(0, EQueueObservation::SignedOut) == 22);
    return true;
}

#if !WITH_EMETA_QUEST
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaQuestNoSdkTest, "UnrealExtendedMeta.Quest.NoSdkRegistration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEMetaQuestNoSdkTest::RunTest(const FString&)
{
    TestFalse(TEXT("An SDK-free build cannot select Quest"), EMeta::BuildProfile() == TEXT("Quest"));
    EFTest::FScopedGameInstance Game;
    UEFPlatformSubsystem* Platform = Game.GetSubsystem<UEFPlatformSubsystem>();
    if (!TestNotNull(TEXT("Foundation platform is initialized"), Platform)) return false;
    TestNull(TEXT("No Quest subsystem was created"), Game.GetSubsystem<UEMetaQuestProvider>());
    TestNull(TEXT("No Quest store registered with Foundation"), Platform->FindProvider(TEXT("MetaQuest")));
    return true;
}
#endif
#endif
