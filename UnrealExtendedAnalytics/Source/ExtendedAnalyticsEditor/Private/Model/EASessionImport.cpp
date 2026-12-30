// Copyright Moon Punch Games. All Rights Reserved.
#include "EASessionImport.h"

#include "EASessionReader.h"
#include <utility>

namespace ExtendedAnalytics
{
    namespace
    {
        auto WindowKey(const FEvent& Event)
        {
            return std::make_tuple(Event.ProjectId, Event.SessionId, Event.CaptureId);
        }

        void Summarize(FWindow& Window)
        {
            const FEvent& First = Window.Events.front();
            Window.ProjectId = First.ProjectId;
            Window.SessionId = First.SessionId;
            Window.CaptureId = First.CaptureId;
            Window.bLegacy = First.bLegacy;

            // Views point to immutable attributes in this fully assembled window.
            std::map<std::pair<std::string_view, std::string_view>, bool> Closed;
            std::int64_t Previous = 0;
            for (const FEvent& Event : Window.Events)
            {
                if (Previous != 0 && Event.Sequence - Previous > 1)
                    ++Window.Gaps;
                Previous = Event.Sequence;
                Window.bHasStart |= Event.Name == "session_start";
                Window.bHasEnd |= Event.Name == "session_end";

                const bool bStart = Event.Name == "level_started";
                const bool bComplete = Event.Name == "level_completed";
                if (!bStart && !bComplete && Event.Name != "level_failed")
                    continue;

                const auto Level = Event.Attributes.find("level");
                const auto Attempt = Event.Attributes.find("attempt_id");
                if (Level == Event.Attributes.end() || Level->second.empty() ||
                    Attempt == Event.Attributes.end() || Attempt->second.empty())
                {
                    ++Window.Unmatched;
                    continue;
                }

                const std::pair<std::string_view, std::string_view> Key{Level->second, Attempt->second};
                if (bStart)
                {
                    if (Closed.try_emplace(Key, false).second)
                        ++Window.Started;
                    else
                        ++Window.Unmatched;
                    continue;
                }

                const auto Match = Closed.find(Key);
                if (Match == Closed.end() || Match->second)
                {
                    ++Window.Unmatched;
                    continue;
                }
                Match->second = true;
                if (bComplete)
                    ++Window.Completed;
                else
                    ++Window.Failed;
            }
            Window.Unfinished = Window.Started - Window.Completed - Window.Failed;
        }
    }

    FSessionImport::FSessionImport(FPolicy InPolicy) : Policy(std::move(InPolicy))
    {
    }

    bool FSessionImport::ExceedLimit()
    {
        Records.clear();
        Windows.clear();
        Line.clear();
        bOversized = false;
        Snapshot = {};
        Snapshot.bLimitReached = true;
        return false;
    }

    bool FSessionImport::Feed(std::string_view Bytes)
    {
        if (Snapshot.bLimitReached)
            return false;
        if (Bytes.size() > MaxFileBytes - ByteCount)
            return ExceedLimit();
        ByteCount += Bytes.size();

        while (!Bytes.empty())
        {
            const auto LF = Bytes.find('\n');
            const auto Part = Bytes.substr(0, LF);
            // Reserve one extra byte for a CR split from its LF by a read boundary.
            if (!bOversized)
            {
                if (Part.size() > MaxLineBytes + 1 - Line.size())
                {
                    bOversized = true;
                    Line.clear();
                }
                else
                    Line.append(Part);
            }
            if (LF == std::string_view::npos)
                break;
            if (!ReadLine(true))
                return false;
            Bytes.remove_prefix(LF + 1);
        }
        return true;
    }

    bool FSessionImport::ReadLine(bool bDelimited)
    {
        if (RecordCount == MaxRecords)
            return ExceedLimit();
        ++RecordCount;

        if (bDelimited && !Line.empty() && Line.back() == '\r')
            Line.pop_back();
        FEvent Event;
        std::size_t Ignored = 0;
        const auto Error = bOversized || Line.size() > MaxLineBytes
            ? EReadError::TooLong : ReadEvent(Line, Policy, Event, Ignored);
        Line.clear();
        bOversized = false;
        if (Error != EReadError::None)
        {
            ++Snapshot.Errors[static_cast<std::size_t>(Error)];
            ++Snapshot.Rejected;
            return true;
        }
        Snapshot.IgnoredFields += Ignored;

        // Count every valid window even if a later conflict removes its last event.
        Windows.try_emplace(WindowKey(Event));
        if (Windows.size() > MaxWindows)
            return ExceedLimit();

        // Capture is deliberately outside the immutable identity. Compare only
        // the approved projection, so discarded private data cannot affect equality.
        auto& Record = Records[std::make_tuple(Event.ProjectId, Event.SessionId, Event.Sequence)];
        if (Record.Occurrences == 0)
            Record.Event = std::move(Event);
        else if (Record.Event != Event)
            Record.bConflict = true;
        ++Record.Occurrences;
        return true;
    }

    bool FSessionImport::EndSource(bool bSealed)
    {
        if (Snapshot.bLimitReached)
            return false;
        if (!bOversized && Line.empty())
            return true;
        if (bSealed)
            return ReadLine(false);
        Snapshot.bDeferredTail = true;
        Line.clear();
        bOversized = false;
        return true;
    }

    FSnapshot FSessionImport::Finish(bool bSealed)
    {
        EndSource(bSealed);
        // Records iterate in numeric sequence order within each project/session.
        // Delay totals until all variants are known, including duplicates seen
        // before the first conflict. A conflicting key rejects every occurrence.
        for (auto& Entry : Records)
        {
            auto& Record = Entry.second;
            if (Record.bConflict)
            {
                Snapshot.Rejected += Record.Occurrences;
                Snapshot.Conflicts += Record.Occurrences;
                continue;
            }
            ++Snapshot.Accepted;
            Snapshot.Duplicates += Record.Occurrences - 1;
            auto& Window = Windows.find(WindowKey(Record.Event))->second;
            Window.Events.push_back(std::move(Record.Event));
        }
        for (auto& Entry : Windows)
        {
            auto& Window = Entry.second;
            if (!Window.Events.empty())
            {
                Summarize(Window);
                Snapshot.Windows.push_back(std::move(Window));
            }
        }

        Records.clear();
        Windows.clear();
        ByteCount = RecordCount = 0;
        return std::exchange(Snapshot, {});
    }
}
