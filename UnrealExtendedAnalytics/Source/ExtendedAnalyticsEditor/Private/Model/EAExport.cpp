// Copyright Moon Punch Games. All Rights Reserved.
#include "EAExport.h"
#include "EASessionImport.h"
#include "EASessionReader.h"

#include <iomanip>
#include <locale>
#include <sstream>

namespace ExtendedAnalytics::ExportPrivate
{
    static FExport Failure(const char* Error)
    {
        FExport Result;
        Result.Error = Error;
        return Result;
    }

    static std::string CsvText(std::string_view Text)
    {
        std::string Cell = "\"";
        // Quote every text cell and neutralize spreadsheet operators, including after whitespace.
        const auto First = Text.find_first_not_of(" \t\r\n");
        if (First != std::string_view::npos && std::string_view("=+-@").find(Text[First]) != std::string_view::npos)
            Cell += '\'';
        for (char C : Text)
        {
            if (C == '"') Cell += '"';
            Cell += static_cast<unsigned char>(C) < 0x20 ? ' ' : C;
        }
        Cell += '"';
        return Cell;
    }

    static std::string Decimal(std::optional<double> Value)
    {
        if (!Value) return "";
        std::ostringstream Out;
        Out.imbue(std::locale::classic());
        Out << std::setprecision(17) << *Value;
        return Out.str();
    }

    static void Quote(std::string& Out, std::string_view Value)
    {
        Out.push_back('"');
        for (const unsigned char C : Value)
        {
            if (C < 32)
            {
                constexpr char Digits[] = "0123456789abcdef";
                Out += "\\u00";
                Out.push_back(Digits[C >> 4]);
                Out.push_back(Digits[C & 15]);
            }
            else
            {
                if (C == '"' || C == '\\') Out.push_back('\\');
                Out.push_back(static_cast<char>(C));
            }
        }
        Out.push_back('"');
    }

    static std::string Encode(const FEvent& Event)
    {
        std::string Out = "{\"schemaVersion\":1";
        auto Member = [&](const char* Key, const std::string& Value)
        {
            Out.push_back(',');
            Quote(Out, Key);
            Out.push_back(':');
            Quote(Out, Value);
        };
        Member("projectId", Event.ProjectId);
        Member("sessionId", Event.SessionId);
        Member("sequence", std::to_string(Event.Sequence));
        Member("captureId", Event.CaptureId);
        Member("timestamp", Event.Timestamp);
        Member("build", Event.Build);
        Member("platform", Event.Platform);
        Member("environment", Event.Environment);
        Member("name", Event.Name);
        Out += ",\"attributes\":{";
        bool First = true;
        for (const auto& [Key, Value] : Event.Attributes)
        {
            if (!First) Out.push_back(',');
            First = false;
            Quote(Out, Key);
            Out.push_back(':');
            Quote(Out, Value);
        }
        Out += "}}";
        return Out;
    }
}

namespace ExtendedAnalytics
{
    FExport ExportCsv(const FReport& Report)
    {
        using namespace ExportPrivate;
        if (!Report.Error.empty()) return Failure("Cannot export an invalid report");
        FExport Result;
        Result.Fields = {"project", "build", "section", "group", "metric", "value", "unit", "scale", "detail"};
        Result.Text = "project,build,section,group,metric,value,unit,scale,detail\r\n";
        const std::string Prefix = CsvText(Report.Options.ProjectId) + "," + CsvText(Report.Options.Build) + ",";
        auto Add = [&](const std::string& Section, const std::string& Group, const char* Metric,
                       const std::string& Number, const char* Unit, const std::string& Scale = "",
                       const std::string& Detail = "")
        {
            if (!Result.Error.empty()) return;
            const std::string Row = Prefix + CsvText(Section) + "," + CsvText(Group) + "," + Metric + "," + Number +
                                    "," + Unit + "," + Scale + "," + CsvText(Detail) + "\r\n";
            if (Row.size() > FSessionImport::MaxFileBytes - Result.Text.size())
            {
                Result = Failure("CSV exceeds the export limit. Narrow the selected scope.");
                return;
            }
            Result.Text += Row;
            ++Result.Rows;
        };
        const auto& Options = Report.Options;
        Add("filters", "from", "inclusive", "", "UTC", "", Options.FromUtc);
        Add("filters", "to", "exclusive", "", "UTC", "", Options.ToUtc);
        Add("filters", "observed_through", "inclusive", "", "UTC", "", Report.ObservedThroughUtc);
        Add("filters", "mapping", "version", "", "", "", Options.MappingVersion);
        Add("filters", "environment", "equals", "", "", "", Options.Environment);
        Add("filters", "platform", "equals", "", "", "", Options.Platform);
        Add("filters", "level", "equals", "", "", "", Options.Level);
        Add("filters", "map", "equals", "", "", "", Options.Map);
        Add("filters", "completeness", "equals", "", "", "", Options.Completeness == ECompleteness::Any ? "any" :
            Options.Completeness == ECompleteness::Complete ? "complete" : "partial");
        Add("overview", "", "observed", std::to_string(Report.Sessions), "sessions");
        Add("overview", "", "measured", std::to_string(Report.CompleteSessions), "sessions");
        Add("overview", "", "events", std::to_string(Report.Events), "events");
        Add("overview", "", "mean", Decimal(Report.MeanSeconds), "seconds");
        Add("overview", "", "median", Decimal(Report.MedianSeconds), "seconds");
        const auto Counts = [&](const char* Section, const std::string& Group, const FCounts& C)
        {
            Add(Section, Group, "started", std::to_string(C.Started), "attempts");
            Add(Section, Group, "completed", std::to_string(C.Completed), "attempts");
            Add(Section, Group, "failed", std::to_string(C.Failed), "attempts");
            Add(Section, Group, "unfinished", std::to_string(C.Unfinished), "attempts");
            Add(Section, Group, "retries", std::to_string(C.Retries), "attempts");
            Add(Section, Group, "win_rate", Decimal(C.WinRate()), "fraction");
            Add(Section, Group, "failure_rate", Decimal(C.FailureRate()), "fraction");
            Add(Section, Group, "completion_per_start", Decimal(C.CompletionRate()), "fraction");
        };
        Counts("progression", "", Report.Counts);
        for (const auto& Level : Report.Levels)
        {
            Counts("level", Level.Level, Level.Counts);
            Add("level", Level.Level, "mean_completion", Decimal(Level.MeanCompletionMs), "milliseconds");
            for (const auto& [Reason, Indices] : Level.FailuresByReason)
                Add("level", Level.Level, "failure_reason", std::to_string(Indices.size()), "attempts", "", Reason);
        }
        for (const auto& [Day, Values] : Report.Daily) Counts("utc_day", Day, Values);
        Add("funnel", "", "max_elapsed", Options.FunnelLimitMs ? std::to_string(*Options.FunnelLimitMs) : "",
            "milliseconds", "", "Increasing sequence within one capture window. Blank limit means unbounded.");
        for (std::size_t I = 0; I < Report.Funnel.size(); ++I)
        {
            const auto& Step = Report.Funnel[I];
            const std::string Label = std::to_string(I + 1) + " " + Step.Name;
            if (I < Options.Funnel.size())
                for (const auto& [Key, Value] : Options.Funnel[I].Conditions)
                    Add("funnel", Label, "condition", "", "", "", Key + "=" + Value);
            Add("funnel", Label, "reached", std::to_string(Step.Reached), "windows");
            Add("funnel", Label, "drop_off", std::to_string(Step.DropOff), "windows");
            Add("funnel", Label, "from_first", Decimal(Step.FromFirst), "fraction");
            Add("funnel", Label, "from_previous", Decimal(Step.FromPrevious), "fraction");
        }
        for (const auto& Group : Report.Economy)
        {
            const std::string Scale = std::to_string(Group.Scale);
            auto Units = [&](const char* Section, const FFlow& Flow, const std::string& Reason)
            {
                if (Flow.bOverflow)
                {
                    Add(Section, Group.Currency, "overflow", "", "base_units", Scale, Reason);
                    return;
                }
                Add(Section, Group.Currency, "sources", std::to_string(Flow.Sources), "base_units", Scale, Reason);
                Add(Section, Group.Currency, "sinks", std::to_string(Flow.Sinks), "base_units", Scale, Reason);
                Add(Section, Group.Currency, "net", std::to_string(Flow.Net), "base_units", Scale, Reason);
            };
            Units("economy", Group.Total, "");
            for (const auto& [Reason, Flow] : Group.Reasons) Units("reason", Flow, Reason);
        }
        return Result;
    }

    FExport ExportJsonl(const FSnapshot& Data, const FReport& Report, const FPolicy& Policy)
    {
        using namespace ExportPrivate;
        if (!Report.Error.empty() || Data.bLimitReached) return Failure("Cannot export an invalid selection");
        // Revalidate the selected offsets before serializing from the supplied snapshot.
        const auto Expected = MakeReport(Data, Report.Options);
        if (!Expected.Error.empty() || Expected.Windows.size() != Report.Windows.size())
            return Failure("Export selection changed. Refresh the report.");
        FExport Result;
        Result.Fields = {"schemaVersion", "projectId", "sessionId", "sequence", "captureId", "timestamp",
                         "build", "platform", "environment", "name", "attributes"};
        for (std::size_t W = 0; W < Report.Windows.size(); ++W)
        {
            const auto& Selection = Report.Windows[W];
            if (Selection.WindowIndex != Expected.Windows[W].WindowIndex ||
                Selection.EventIndices != Expected.Windows[W].EventIndices)
                return Failure("Export selection changed. Refresh the report.");
            const auto& Window = Data.Windows[Selection.WindowIndex];
            for (const auto Index : Selection.EventIndices)
            {
                if (Index >= Window.Events.size()) return Failure("Selection no longer available");
                const auto& Event = Window.Events[Index];
                if (Event.ProjectId != Report.Options.ProjectId || Event.CaptureId != Window.CaptureId ||
                    Event.SessionId != Window.SessionId || Event.bLegacy != Window.bLegacy)
                    return Failure("Mismatched export scope");
                if (Event.bLegacy)
                {
                    ++Result.ExcludedLegacy;
                    continue;
                }
                // Reapply the same field policy at the boundary. Never promote a legacy event
                // by inventing missing account boundaries or labels.
                FEvent Sanitized;
                std::size_t Omitted = 0;
                if (ReadEvent(Encode(Event), Policy, Sanitized, Omitted) != EReadError::None)
                    return Failure("Row rejected by the active export policy");
                Result.OmittedFields += Omitted;
                for (const auto& [Key, Value] : Sanitized.Attributes) Result.Fields.insert("attributes." + Key);
                const auto Row = Encode(Sanitized);
                if (Result.Rows >= FSessionImport::MaxRecords || Row.size() + 1 > FSessionImport::MaxFileBytes - Result.Text.size())
                    return Failure("JSONL exceeds the export limit. Narrow the selected scope.");
                Result.Text += Row;
                Result.Text.push_back('\n');
                ++Result.Rows;
            }
        }
        return Result;
    }
}
