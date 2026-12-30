// Copyright Moon Punch Games. All Rights Reserved.
#include "../Source/ExtendedMeta/Private/EMetaPolicy.h"
#include <cassert>
#include <limits>
#include <string>

int main()
{
    using namespace EMetaPolicy;
    static_assert(Completion(false,true,10,9) == ECompletion::Current);
    static_assert(Completion(false,true,10,10) == ECompletion::TimedOut);
    static_assert(Completion(false,true,10,11) == ECompletion::TimedOut);
    static_assert(Completion(false,false,10,11) == ECompletion::Stale);
    static_assert(Completion(true,true,10,9) == ECompletion::Stale);
    static_assert(Completion(false,true,std::numeric_limits<double>::quiet_NaN(),2) == ECompletion::TimedOut);
    static_assert(EventType("tutorial_completed") == EEvent::Tutorial);
    static_assert(EventType("registration_completed") == EEvent::Registration);
    static_assert(EventType("level_achieved") == EEvent::Level);
    static_assert(EventType("level_end") == EEvent::LevelEnd);
    static_assert(EventType("purchase_confirmed") == EEvent::Purchase);
    static_assert(EventType("subscription_confirmed") == EEvent::Subscription);
    for (auto Bad : {"Tutorial_Completed", "Purchase", "level_end ", "Extended.Meta.State",
                     "Quest.UserProof", "Mobile.Event", "Mobile.Start", "purchase_refunded", ""})
        assert(EventType(Bad) == EEvent::Reject);
    assert(EventType(std::string_view("level_end\0forged", 16)) == EEvent::Reject);
    for (unsigned N = 0; N < 256; ++N)
    {
        const char C = static_cast<char>(N);
        const bool Good = (N >= 48 && N <= 57) || (N >= 65 && N <= 90) || (N >= 97 && N <= 122)
            || N == 45 || N == 95;
        assert(Identifier(std::string_view(&C, 1)) == Good);
    }
    assert(Identifier(std::string(64, 'x')));
    // Cover every consent, age, region, tracking requirement and authorization combination.
    for (unsigned Decisions = 0; Decisions < 32; ++Decisions)
    {
        bool Expected = (Decisions & 7) == 7 && (Decisions & 24) != 8;
        assert(MayMeasure(Decisions & 1, Decisions & 2, Decisions & 4, Decisions & 8, Decisions & 16) == Expected);
    }
    static_assert(Currency("USD") && Currency("JPY") && Currency("EUR"));
    static_assert(!Currency("usd") && !Currency("ZZZ") && !Currency("XUA"));
    for (auto Good : {"0.01","1","1.0000","999999999999.9999"}) assert(Amount(Good));
    for (auto Bad : {"","00","0.0","-1","3.14159","99e6","01"," 1","NaN",".5","2.","3.0.0","1,50","1000000000000"})
        assert(!Amount(Bad));
    assert(Identifier("s2_intro-1") && !Identifier("private@example.org") && !Identifier(std::string(65, 'x')));
    FWindow Permission;
    assert(!Permission.Accept(true,1));
    Permission.Open(7);
    assert(!Permission.Accept(true,7) && !Permission.Accept(false,8) && Permission.Accept(true,8));
    assert(!Permission.Accept(true,8) && !Permission.Accept(true,6));
    Permission.Close();
    assert(!Permission.Accept(true,9));
    Permission.Open(14);
    assert(!Permission.Accept(true,11) && Permission.Accept(true,15));
    // A callback can revoke permission and grant a new session window during a send.
    FWindow Next;
    unsigned Delivered = 0;
    for (int64_t Seq : {16,17,18})
    {
        if (!Permission.Accept(true, Seq)) continue;
        ++Delivered;
        Permission.Close();
        Next.Open(19);
        assert(!Next.Accept(true,19)); // Reentrant flush with a buffered event from the gap.
    }
    assert(Delivered == 1 && !Next.Accept(true,18) && Next.Accept(true,20));
}
