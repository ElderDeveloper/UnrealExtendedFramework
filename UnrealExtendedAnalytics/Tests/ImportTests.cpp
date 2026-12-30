// Copyright Moon Punch Games. All Rights Reserved.
#include "EASessionImport.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <numeric>

namespace
{
    using namespace ExtendedAnalytics;
    const std::string SessionA = "2265e998-022e-4c24-83c6-967629a8760a";
    const std::string SessionB = "2265e998-022e-4c24-83c6-967629a8760b";
    const std::string CaptureA = "955b74aa-2935-46fb-a2c5-889838748a32";
    const std::string CaptureB = "955b74aa-2935-46fb-a2c5-889838748a33";
    const std::string Attempt = R"("level":"harbor","attempt_id":"a1")";
    const std::string Retry = R"("level":"harbor","attempt_id":"a2")";

    std::string Row(std::int64_t Sequence, const std::string& Name = "session_start",
                    const std::string& Fields = {}, const std::string& Capture = CaptureA,
                    const std::string& Session = SessionA, const std::string& Project = "demo")
    {
        return R"({"schemaVersion":1,"projectId":")" + Project + R"(","sessionId":")" + Session +
            R"(","captureId":")" + Capture + R"(","sequence":")" + std::to_string(Sequence) +
            R"(","timestamp":"2026-12-30T10:20:34.000Z","build":"playtest-42","platform":"Win64",)"
            R"("environment":"playtest","name":")" + Name + R"(","attributes":{)" + Fields + "}}";
    }

    std::string Legacy(const std::string& PrivateValue)
    {
        return R"({"name":"session_start","sessionId":")" + SessionA +
            R"(","sequence":1,"timestamp":"2026-12-30T10:20:34.000Z","userId":")" +
            PrivateValue + R"(","attributes":{}})";
    }

    void TestFraming()
    {
        FSessionImport Import({"demo", {}});
        assert(Import.Feed({}) && Import.EndSource(true));
        const std::string Input = Legacy("private-\xc3\xa9") + "\r\n" + Legacy("other");
        for (char Byte : Input)
            assert(Import.Feed(std::string_view(&Byte, 1)));
        assert(Import.EndSource(true));
        assert(Import.Feed("{") && Import.EndSource(false));
        assert(Import.Feed(Row(2) + "\n") && Import.EndSource(false));
        assert(Import.Feed(Row(3)) && Import.EndSource(false));
        assert(Import.Feed("{") && Import.EndSource(true));
        const auto Result = Import.Finish(false);
        assert(Result.Accepted == 2 && Result.Rejected == 1 && Result.Duplicates == 1);
        assert(Result.bDeferredTail && Result.Windows.size() == 2 && Result.IgnoredFields == 2);
        assert(Result.Errors[static_cast<std::size_t>(EReadError::InvalidJson)] == 1);
        const auto& Old = Result.Windows.back();
        assert(Old.bLegacy && Old.CaptureId == "legacy" && Old.Events[0].Attributes.empty());

        // A new selection reuses only the policy.
        assert(Import.Feed(Legacy("ignored")));
        const auto Sealed = Import.Finish(true);
        assert(Sealed.Accepted == 1 && Sealed.Rejected == 0 && !Sealed.bDeferredTail);
        assert(Import.Feed(Row(1).substr(0, 7)));
        const auto Live = Import.Finish(false);
        assert(Live.bDeferredTail && Live.Accepted == 0 && Live.Rejected == 0);
    }

    void TestLineBoundaries()
    {
        FSessionImport Import({});
        std::string AtCap = Row(1);
        AtCap.resize(MaxLineBytes, ' ');
        assert(Import.Feed(AtCap + "\r") && Import.Feed("\n"));
        assert(Import.Feed(AtCap + " \n"));
        for (int Index = 0; Index < 8; ++Index)
            assert(Import.Feed(AtCap));
        assert(Import.Feed("\n" + Row(2) + "\n"));
        assert(Import.Feed(AtCap + "xx") && Import.EndSource(false));
        assert(Import.Feed(AtCap + "xx"));
        const auto Result = Import.Finish(true);
        assert(Result.Accepted == 2 && Result.Rejected == 3 && Result.bDeferredTail);
        assert(Result.Errors[static_cast<std::size_t>(EReadError::TooLong)] == 3);
    }

    void TestIdentity()
    {
        std::vector<std::string> Rows{
            Row(1), Row(1), Legacy("hidden"), // no implicit legacy or version priority
            Row(2), Row(2, "session_start", {}, CaptureB),
            Row(3, "level_started", Attempt), Row(3, "level_started", Retry),
            Row(4), Row(4), Row(4, "session_start", {}, CaptureA, SessionB),
            Row(4, "session_start", {}, CaptureA, SessionA, "other"), "{"
        };
        for (int Pass = 0; Pass < 2; ++Pass)
        {
            FSessionImport Import({"demo", {}});
            for (const auto& Line : Rows)
                assert(Import.Feed(Line) && Import.EndSource(true));
            const auto Result = Import.Finish(false);
            assert(Result.Accepted == 3 && Result.Duplicates == 1 && Result.Windows.size() == 3);
            assert(Result.Conflicts == 7 && Result.Rejected == 8);
            assert(std::accumulate(Result.Errors.begin(), Result.Errors.end(), Result.Conflicts) == Result.Rejected);
            for (const auto& Window : Result.Windows)
                assert(Window.Events.size() == 1 && Window.Events.front().Sequence == 4);
            std::reverse(Rows.begin(), Rows.end());
        }
    }

    void TestOrderAndIsolation()
    {
        constexpr auto Last = std::numeric_limits<std::int64_t>::max();
        FSessionImport Import({});
        for (const auto& Line : {
            Row(Last, "session_end"), Row(10, "level_failed", Attempt), Row(11, "level_started", Retry),
            Row(2, "level_started", Attempt), Row(1), Row(Last - 1, "level_completed", Retry),
            Row(20, "level_started", Attempt, CaptureB), Row(21, "level_completed", Attempt, CaptureA, SessionB),
            Row(22, "level_completed", Attempt, CaptureA, SessionA, "other")})
            assert(Import.Feed(Line + "\n"));
        const auto Result = Import.Finish(false);
        assert(Result.Windows.size() == 4 && Result.Accepted == 9 && Result.Rejected == 0);
        const auto& First = Result.Windows[0];
        assert(First.bHasStart && First.bHasEnd && First.Gaps == 2);
        assert(First.Events[1].Sequence == 2 && First.Events[2].Sequence == 10 && First.Events.back().Sequence == Last);
        assert(First.Started == 2 && First.Completed == 1 && First.Failed == 1 && First.Unfinished == 0);
        const auto& Split = Result.Windows[1];
        assert(!Split.bHasStart && !Split.bHasEnd && Split.Gaps == 0 && Split.Unfinished == 1);
        assert(Result.Windows[2].Unmatched == 1 && Result.Windows[3].Unmatched == 1);
    }

    void TestAttempts()
    {
        FSessionImport Import({});
        const std::string OtherLevel = R"("level":"dock","attempt_id":"a1")";
        for (const auto& Line : {
            Row(1, "level_completed", Attempt), Row(2, "level_started", Attempt),
            Row(3, "level_started", Attempt), Row(4, "level_started", OtherLevel),
            Row(5, "level_failed", OtherLevel), Row(6, "level_completed", OtherLevel),
            Row(7, "level_completed", Attempt), Row(8, "level_started", Retry),
            Row(9, "level_started", R"("level":"harbor")"), Row(10, "level_failed", R"("attempt_id":"a2")"),
            Row(11, "level_completed", Retry, CaptureB)})
            assert(Import.Feed(Line + "\n"));
        const auto Result = Import.Finish(false);
        assert(Result.Accepted == 11 && Result.Windows.size() == 2);
        const auto& Window = Result.Windows[0];
        assert(Window.Started == 3 && Window.Completed == 1 && Window.Failed == 1);
        assert(Window.Unmatched == 5 && Window.Unfinished == 1);
        assert(Result.Windows[1].Started == 0 && Result.Windows[1].Unmatched == 1);
    }

    void CheckLimited(const FSnapshot& Result)
    {
        assert(Result.bLimitReached && Result.Windows.empty() && !Result.bDeferredTail);
        assert(!Result.Accepted && !Result.Rejected && !Result.Conflicts && !Result.Duplicates && !Result.IgnoredFields);
        assert(std::accumulate(Result.Errors.begin(), Result.Errors.end(), std::size_t{}) == 0);
    }

    void TestCumulativeCaps()
    {
        FSessionImport Import({});
        const std::string Chunk(MaxLineBytes, 'x');
        static_assert(FSessionImport::MaxFileBytes % MaxLineBytes == 0);
        for (int Pass = 0; Pass < 2; ++Pass)
        {
            for (std::size_t Bytes = 0; Bytes < FSessionImport::MaxFileBytes; Bytes += Chunk.size())
                assert(Import.Feed(Chunk));
            assert(Import.EndSource(false));
            if (Pass == 0)
                assert(Import.Finish(false).bDeferredTail);
            else
            {
                assert(!Import.Feed("x") && !Import.Feed({}) && !Import.EndSource(false));
                CheckLimited(Import.Finish(false));
            }
        }

        const std::string BadRows(FSessionImport::MaxRecords - 1, '\n');
        assert(Import.Feed(BadRows + Row(1)));
        const auto Exact = Import.Finish(true);
        assert(Exact.Accepted == 1 && Exact.Rejected == FSessionImport::MaxRecords - 1);
        assert(Import.Feed(Row(1) + "\n" + BadRows) && Import.EndSource(true));
        assert(Import.Feed(Row(1)));
        CheckLimited(Import.Finish(true));
        assert(Import.Feed(BadRows) && !Import.Feed("\n\n"));
        CheckLimited(Import.Finish(false));

        for (int Pass = 0; Pass < 2; ++Pass)
        {
            for (std::size_t Index = 1; Index <= FSessionImport::MaxWindows; ++Index)
            {
                const auto Capture = CaptureA.substr(0, 24) + std::to_string(100000000000ULL + Index);
                assert(Import.Feed(Row(Pass ? 1 : Index, "session_start", {}, Capture) + "\n"));
            }
            if (Pass == 0)
                assert(Import.Finish(false).Windows.size() == FSessionImport::MaxWindows);
            else
            {
                // Different captures conflict on one identity but still consume the window budget.
                assert(!Import.Feed(Row(1) + "\n"));
                CheckLimited(Import.Finish(false));
            }
        }
    }
}

int main()
{
    TestFraming();
    TestLineBoundaries();
    TestIdentity();
    TestOrderAndIsolation();
    TestAttempts();
    TestCumulativeCaps();
}
