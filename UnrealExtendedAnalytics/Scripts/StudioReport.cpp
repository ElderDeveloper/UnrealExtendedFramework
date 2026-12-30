// Copyright Moon Punch Games. All Rights Reserved.
// One-way bridge from the production model to the standalone HTML renderer.
// The protocol includes approved game codes and measurements. Omit UUIDs and filesystem paths.
#include "EADashboard.h"
#include "EASessionImport.h"
#include <iostream>

namespace
{
    using namespace ExtendedAnalytics;
    std::string Quoted(std::string_view Text)
    {
        std::string Out = "\"";
        for (char C : Text)
        {
            if (C == '"' || C == '\\') Out += '\\';
            if (C == '\n') Out += "\\n";
            else if (static_cast<unsigned char>(C) >= 32) Out += C;
        }
        Out += '"';
        return Out;
    }

    template<typename Range, typename Print>
    void Array(const Range& Values, Print Emit)
    {
        std::cout << '[';
        bool First = true;
        for (const auto& Value : Values)
        {
            if (!First) std::cout << ',';
            First = false;
            Emit(Value);
        }
        std::cout << ']';
    }

    void PrintRow(const FDrillRow& Row)
    {
        std::cout << "{\"name\":" << Quoted(Row.Label) << ",\"detail\":" << Quoted(Row.Detail)
            << ",\"ratio\":" << (Row.Fraction ? std::to_string(*Row.Fraction) : "null") << ",\"windows\":";
        Array(Row.Windows, [](auto I){ std::cout << I; });
        std::cout << ",\"hits\":";
        Array(Row.Hits, [](const auto& P){ std::cout << '[' << P.first << ',' << P.second << ']'; });
        std::cout << '}';
    }

    void PrintReport(const FDashboard& D)
    {
        const auto& R = D.Report;
        std::cout << "{\"build\":" << Quoted(D.Filters[1]) << ",\"events\":" << R.Events << ",\"sessions\":" << R.Sessions
            << ",\"partial\":" << R.PartialWindows << ",\"starts\":" << R.Counts.Started << ",\"wins\":" << R.Counts.Completed
            << ",\"failed\":" << R.Counts.Failed << ",\"unfinished\":" << R.Counts.Unfinished
            << ",\"warning\":" << Quoted(D.Warning) << ",\"windows\":";
        Array(R.WindowIndices, [](auto I){ std::cout << I; });
        std::cout << ",\"tables\":";
        Array(D.Tables, [](const auto& Table){ Array(Table, PrintRow); });
        std::cout << '}';
    }

    void PrintWindow(const FWindow& Window)
    {
        std::cout << "{\"build\":" << Quoted(Window.Events.front().Build) << ",\"platform\":"
            << Quoted(Window.Events.front().Platform) << ",\"gaps\":" << Window.Gaps << ",\"rows\":";
        Array(Window.Events, [](const FEvent& E)
        {
            std::cout << '[' << Quoted(std::to_string(E.Sequence)) << ',' << Quoted(E.Timestamp) << ',' << Quoted(E.Name) << ',';
            std::string Details;
            for (const auto& [Key, Value] : E.Attributes)
            {
                if (!Details.empty()) Details += "   /   ";
                Details += Key + " " + Value;
            }
            std::cout << Quoted(Details) << ']';
        });
        std::cout << '}';
    }
}

int main(int Count, char** Args)
{
    if (Count != 2 && Count != 4) return 1;
    FPolicy Policy;
    Policy.LegacyProject = Args[1];
    FSessionImport Reader(Policy);
    std::array<char, 32768> Buffer;
    while (std::cin.read(Buffer.data(), Buffer.size()) || std::cin.gcount())
        if (!Reader.Feed({Buffer.data(), static_cast<std::size_t>(std::cin.gcount())})) return 2;
    if (!std::cin.eof()) return 2;
    auto Dataset = std::make_shared<FDataset>();
    auto& Data = Dataset->Snapshot;
    Data = Reader.Finish(true);
    if (Data.bLimitReached || !Data.Accepted || Data.Accepted > 5000 || Data.Windows.size() > 256) return 2;
    const auto Inventory = DescribeInput(Data);
    if (Inventory.Projects.size() != 1 || Inventory.Builds.size() > 12) return 3;
    const std::atomic<bool> Stop{false};
    std::cout << "{\"project\":" << Quoted(*Inventory.Projects.begin()) << ",\"from\":" << Quoted(Inventory.First)
        << ",\"through\":" << Quoted(Inventory.Last) << ",\"rejected\":" << Data.Rejected << ",\"omitted\":"
        << Data.IgnoredFields << ",\"duplicates\":" << Data.Duplicates << ",\"windows\":";
    Array(Data.Windows, PrintWindow);
    std::cout << ",\"panels\":";
    Array(PanelNames, [](auto Name){ std::cout << Quoted(Name); });
    std::cout << ",\"reports\":[";
    PrintReport(BuildDashboard(Dataset, {}, Stop));
    for (const auto& Build : Inventory.Builds)
    {
        FFilters Scope{};
        Scope[1] = Build;
        std::cout << ',';
        PrintReport(BuildDashboard(Dataset, Scope, Stop));
    }
    std::cout << "],\"comparison\":";
    if (Count == 4)
    {
        FFilters Compare{};
        Compare[1] = Args[2];
        Compare[2] = Args[3];
        auto View = BuildDashboard(Dataset, Compare, Stop);
        if (!View.Comparison || View.Comparison->bEmpty) return 4;
        PrintReport(View);
    }
    else std::cout << "null";
    std::cout << "}\n";
}
