// Copyright Moon Punch Games. All Rights Reserved.
// Host-side smoke test and count-only preview. Never echo file paths or source data.
#include "EASessionImport.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <fstream>
#include <iostream>
#include <utility>

using namespace ExtendedAnalytics;

static int Fail(const char* Message)
{
    std::cerr << Message << '\n';
    return 1;
}

static void CheckSample(const FSnapshot& Data)
{
    assert(Data.Accepted == 11 && Data.IgnoredFields == 8 && Data.Windows.size() == 2);
    assert(!Data.bDeferredTail && !Data.Rejected && !Data.Duplicates && !Data.Conflicts);
    const auto& A = Data.Windows[0];
    const auto& B = Data.Windows[1];
    assert(A.bLegacy && A.Events.size() == 8 && A.bHasStart && A.bHasEnd && !A.Gaps);
    assert(A.Started == 2 && A.Completed == 1 && A.Failed == 1 && !A.Unfinished && !A.Unmatched);
    assert(A.Events[2].Attributes.at("reason") == "fall" && A.Events[4].Attributes.at("score") == "85");
    assert(A.Events[5].Name == "resource_source" && A.Events[5].Attributes.at("amount") == "100");
    assert(A.Events[6].Name == "resource_sink" && A.Events[6].Attributes.at("amount") == "30");
    assert(!B.bLegacy && B.Events.size() == 3 && B.bHasStart && !B.bHasEnd && B.Gaps == 1);
    assert(B.Started == 1 && !B.Completed && !B.Failed && B.Unfinished == 1 && !B.Unmatched);
    assert(B.Events.back().Name == "design_event" && B.Events.back().Sequence == 4);
    assert(A.SessionId != B.SessionId && A.ProjectId == B.ProjectId);
}

int main(int Argc, char** Argv)
{
    // mode, optional legacy project (empty allowed), then one to sixteen files.
    if (Argc < 4 || Argc > 19) return Fail("Expected 1 to 16 session recordings");
    const std::string_view Mode = Argv[1];
    FPolicy Policy;
    Policy.LegacyProject = Argv[2];
    FSessionImport Import(std::move(Policy));
    std::array<char, 32 * 1024> Block;
    for (int I = 3; I < Argc; ++I)
    {
        std::ifstream File(Argv[I], std::ios::binary | std::ios::ate);
        if (!File) return Fail("Could not open recording");
        std::streamoff Size = File.tellg();
        if (Size < 0 || Size > static_cast<std::streamoff>(FSessionImport::MaxFileBytes))
            return Fail("Invalid recording size");
        File.seekg(0);
        while (Size > 0)
        {
            const auto Bytes = std::min<std::streamoff>(Size, Block.size());
            if (!File.read(Block.data(), Bytes)) return Fail("Could not read recording");
            if (!Import.Feed({Block.data(), static_cast<std::size_t>(Bytes)})) return Fail("Selection limit exceeded");
            Size -= Bytes;
        }
        if (!Import.EndSource(Mode != "live")) return Fail("Selection limit exceeded");
    }
    const auto Data = Import.Finish(false);
    if (Data.bLimitReached) return Fail("Selection limit exceeded");
    if (Mode == "sample") CheckSample(Data);
    std::cout << "Accepted " << Data.Accepted << ", rejected " << Data.Rejected << ", duplicate " << Data.Duplicates
        << ", conflicting " << Data.Conflicts << ", omitted fields " << Data.IgnoredFields
        << ", deferred tail " << Data.bDeferredTail << '\n';
    int Number = 0;
    for (const auto& W : Data.Windows)
    {
        std::cout << "Window " << ++Number << (W.bLegacy ? " (legacy)" : " (v1)") << "   events " << W.Events.size()
            << ", starts " << W.Started << ", wins " << W.Completed << ", failures " << W.Failed
            << ", unfinished " << W.Unfinished << ", unmatched " << W.Unmatched << ", gaps " << W.Gaps
            << ", missing start " << !W.bHasStart << ", missing end " << !W.bHasEnd << '\n';
    }
    return Data.Accepted ? 0 : 2;
}
