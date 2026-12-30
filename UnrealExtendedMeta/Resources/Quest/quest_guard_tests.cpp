// Copyright Moon Punch Games. All Rights Reserved.
// Host-only tests. With -DEMETA_TEST_SDK, compile the production account logic
// against the reviewed C headers with local response fixtures and no vendor code.
#include "../../Source/ExtendedMetaQuest/Private/EMetaQuestGuards.h"
#include <cassert>
#include <iostream>
#include <string>

#ifdef EMETA_TEST_SDK
#include "../../Source/ExtendedMetaQuest/Private/EMetaQuestIdentity.h"
struct ovrUser { ovrID Id; };
struct ovrUserAccountAgeCategory { ovrAccountAgeCategory Age; };
struct ovrMessage { ovrUser* User; ovrUserAccountAgeCategory* Age; };
static ovrID Viewer = 0;
extern "C" {
ovrID ovr_GetLoggedInUserID() { return Viewer; }
ovrUserHandle ovr_Message_GetUser(ovrMessageHandle M) { return M->User; }
ovrID ovr_User_GetID(ovrUserHandle U) { return U->Id; }
ovrUserAccountAgeCategoryHandle ovr_Message_GetUserAccountAgeCategory(ovrMessageHandle M) { return M->Age; }
ovrAccountAgeCategory ovr_UserAccountAgeCategory_GetAgeCategory(ovrUserAccountAgeCategoryHandle A) { return A->Age; }
}

static void TestSDK()
{
    using namespace EMetaQuest;
    ovrUser U{};
    ovrUserAccountAgeCategory A{};
    ovrMessage M{};
    ovrID Out = 1;
    assert(VerifyIdentity(nullptr, 1, Out) == EIdentity::Missing && !Out);
    assert(VerifyIdentity(&M, 1, Out) == EIdentity::Missing && !Out);
    assert(!IsAdult(nullptr) && !IsAdult(&M));
    M = {&U, &A};
    for (ovrID Expected : {0, 1, 2})
    for (ovrID Current : {0, 1, 2})
    for (ovrID Returned : {0, 1, 2})
    {
        U.Id = Returned;
        Viewer = Current;
        const auto Result = VerifyIdentity(&M, Expected, Out);
        if (Returned == 0) assert(Result == EIdentity::Missing);
        else if (Returned != Current || (Expected != 0 && Expected != Current)) assert(Result == EIdentity::Changed);
        else if (!Expected) assert(Result == EIdentity::Recheck);
        else assert(Result == EIdentity::Verified);
        assert(Out == (Result == EIdentity::Verified ? Current : 0));
    }
    for (auto Age : {ovrAccountAgeCategory_Unknown, ovrAccountAgeCategory_Ch, ovrAccountAgeCategory_Tn, ovrAccountAgeCategory_Ad})
    {
        A.Age = Age;
        assert(IsAdult(&M) == (Age == ovrAccountAgeCategory_Ad));
    }
    std::cout << "Quest C-header identity and age fixtures passed.\n";
}
#endif

static void TestQueuedAccounts()
{
    using EMetaQuest::FQueueOwner;
    using Event = EMetaQuest::EQueueObservation;
    constexpr std::uint64_t A = UINT64_MAX - 1;
    constexpr std::uint64_t B = UINT64_MAX;
    FQueueOwner Queue;
    // No published ID means no queue owner, even across provisional changes.
    assert(!Queue.Observe(A, Event::Checking));
    assert(!Queue.Observe(B, Event::Checking));
    assert(!Queue.Observe(0, Event::SignedOut));
    assert(!Queue.Observe(A, Event::Ready));

    // A background pause itself emits no observation. Unknown identities and a
    // failed startup are inconclusive. Same-user recovery preserves bound writes.
    assert(!Queue.Observe(0, Event::Checking));
    assert(!Queue.Observe(0, Event::Ready));
    assert(!Queue.Observe(A, Event::Checking));
    assert(!Queue.Observe(A, Event::Ready));
    assert(Queue.Observe(B, Event::Active) == A);
    assert(!Queue.Observe(B, Event::Active)); // cancellation runs only once
    assert(!Queue.Observe(0, Event::SignedOut)); // B was never made ready

    assert(!Queue.Observe(A, Event::Ready));
    assert(Queue.Observe(0, Event::Active) == A);
    assert(!Queue.Observe(0, Event::Active));
    assert(!Queue.Observe(B, Event::Ready));
    assert(!Queue.Observe(0, Event::Checking));
    assert(Queue.Observe(0, Event::SignedOut) == B);
    assert(!Queue.Observe(0, Event::SignedOut));

    // Return from pause as a different user, before the new account passes its age gate.
    assert(!Queue.Observe(A, Event::Ready));
    assert(Queue.Observe(B, Event::Checking) == A);
    assert(!Queue.Observe(B, Event::Ready));
    assert(Queue.Observe(A, Event::Ready) == B);
    assert(Queue.Observe(0, Event::SignedOut) == A);
    std::cout << "Quest queued account transitions passed.\n";
}

int main()
{
#ifdef NDEBUG
#error "Quest checks must run with assertions enabled"
#endif
    using namespace EMetaQuest;
    TestQueuedAccounts();
    FSubmission Pending{9, 12};
    assert(Pending.Accepts({9, 12}, 9));
    assert(!Pending.Accepts({9, 12}, 10)); // completed under a new account
    assert(!Pending.Accepts({8, 12}, 9));  // same native ID from an old generation
    assert(!Pending.Accepts({9, 11}, 9));  // previous page or cancelled request
    assert(!FSubmission{}.Accepts({}, 0));
    for (bool Entitled : {false, true})
    for (bool Mixed : {false, true})
    for (bool Adult : {false, true})
    for (int Bound : {0, 1, 2})
    for (int ViewerId : {0, 1, 2})
    {
        const bool Allowed = AccountAllowed(Entitled, Mixed, Adult, Bound, ViewerId);
        assert(Allowed == (Entitled && (Adult || !Mixed) && Bound > 0 && Bound == ViewerId));
    }

    TGroupGate<std::string> Group;
    assert(!Group.Leave("old"));
    auto First = Group.Begin("room|lobby|A");
    assert(!Group.bJoinable && Group.Confirm(First, true) && Group.bJoinable);
    auto Second = Group.Begin("room|lobby|B");
    assert(!Group.Leave("room|lobby|A"));
    assert(!Group.Confirm(First, true) && !Group.bJoinable);
    assert(Group.Leave("room|lobby|B"));
    assert(!Group.Confirm(Second, true)); // late set cannot reopen a departed room
    auto Third = Group.Begin("room|lobby|B");
    assert(Group.Confirm(Third, false) && !Group.bJoinable);
    Group.Reset();
    assert(!Group.Confirm(Third, true));
    std::cout << "Quest account, stale completion and lobby guards passed.\n";
#ifdef EMETA_TEST_SDK
    TestSDK();
#endif
}
