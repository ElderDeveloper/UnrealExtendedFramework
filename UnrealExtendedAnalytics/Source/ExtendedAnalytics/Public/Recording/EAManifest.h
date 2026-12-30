// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

// The local seal has a single, bounded wire representation. It never contains user-provided paths.
namespace EARecording
{
    struct FManifest
    {
        std::string ProjectId, SessionId, CaptureId, StartedUtc, EndedUtc;
        std::int64_t ElapsedMs = 0, Recorded = 0, Dropped = 0, SegmentCount = 0;
    };

    inline bool Digit(char C) { return C >= '0' && C <= '9'; }
    inline bool Lower(char C) { return C >= 'a' && C <= 'z'; }

    inline bool ValidProject(std::string_view Id)
    {
        if (Id.empty() || Id.size() > 64 || (!Lower(Id[0]) && !Digit(Id[0]))) return false;
        for (char C : Id) if (!Lower(C) && !Digit(C) && C != '_' && C != '-') return false;
        if (Id == "con" || Id == "prn" || Id == "aux" || Id == "nul") return false;
        return !(Id.size() == 4 && Digit(Id[3]) && (Id.substr(0, 3) == "com" || Id.substr(0, 3) == "lpt"));
    }

    inline bool Guid(std::string_view Id)
    {
        if (Id.size() != 36) return false;
        bool Nonzero = false;
        for (std::size_t I = 0; I < Id.size(); ++I)
        {
            const char C = Id[I];
            if (I == 8 || I == 13 || I == 18 || I == 23)
            {
                if (C != '-') return false;
                continue;
            }
            if (!Digit(C) && (C < 'a' || C > 'f')) return false;
            Nonzero |= C != '0';
        }
        return Nonzero;
    }

    inline bool Utc(std::string_view Time)
    {
        constexpr std::string_view Pattern = "0000-00-00T00:00:00.000Z";
        if (Time.size() != Pattern.size()) return false;
        for (std::size_t I = 0; I < Time.size(); ++I)
            if (Pattern[I] == '0' ? !Digit(Time[I]) : Pattern[I] != Time[I]) return false;
        const auto Pair = [&](int I) { return (Time[I] - '0') * 10 + Time[I + 1] - '0'; };
        const int Year = Pair(0) * 100 + Pair(2), Month = Pair(5), Day = Pair(8);
        if (!Year || !Month || Month > 12 || !Day) return false;
        const bool Leap = Year % 4 == 0 && (Year % 100 != 0 || Year % 400 == 0);
        const int Length[] = {31, Leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        return Day <= Length[Month - 1] && Pair(11) < 24 && Pair(14) < 60 && Pair(17) < 60;
    }

    inline std::string SegmentName(std::int64_t Index)
    {
        if (Index < 1 || Index > 999999) return {};
        const auto Digits = std::to_string(Index);
        return std::string(6 - Digits.size(), '0') + Digits + ".jsonl";
    }

    inline std::string WriteManifest(const FManifest& M)
    {
        if (!ValidProject(M.ProjectId) || !Guid(M.SessionId) || !Guid(M.CaptureId) ||
            !Utc(M.StartedUtc) || !Utc(M.EndedUtc) || M.ElapsedMs < 0 || M.Recorded < M.SegmentCount ||
            M.Dropped < 0 || M.SegmentCount < 1 || M.SegmentCount > 999999) return {};
        return "{\"schemaVersion\":1,\"projectId\":\"" + M.ProjectId + "\",\"sessionId\":\"" + M.SessionId +
            "\",\"captureId\":\"" + M.CaptureId + "\",\"startedUtc\":\"" + M.StartedUtc +
            "\",\"endedUtc\":\"" + M.EndedUtc + "\",\"elapsedMs\":" + std::to_string(M.ElapsedMs) +
            ",\"recorded\":" + std::to_string(M.Recorded) + ",\"dropped\":" + std::to_string(M.Dropped) +
            ",\"segmentCount\":" + std::to_string(M.SegmentCount) + ",\"sealed\":true}\n";
    }

    inline bool ParseManifest(std::string_view Input, FManifest& Out)
    {
        if (Input.empty() || Input.size() > 1024) return false;
        auto Rest = Input;
        auto Take = [&](std::string_view Prefix)
        {
            if (Rest.substr(0, Prefix.size()) != Prefix) return false;
            Rest.remove_prefix(Prefix.size());
            return true;
        };
        auto Field = [&](std::string_view Prefix, std::string& Value)
        {
            if (!Take(Prefix)) return false;
            const auto N = Rest.find('"');
            if (N == std::string_view::npos) return false;
            Value.assign(Rest.data(), N);
            Rest.remove_prefix(N + 1);
            return true;
        };
        auto Count = [&](std::string_view Prefix, std::int64_t& Value)
        {
            if (!Take(Prefix)) return false;
            const auto Result = std::from_chars(Rest.data(), Rest.data() + Rest.size(), Value);
            if (Result.ec != std::errc{}) return false;
            Rest.remove_prefix(Result.ptr - Rest.data());
            return true;
        };
        FManifest M;
        if (!Field("{\"schemaVersion\":1,\"projectId\":\"", M.ProjectId) ||
            !Field(",\"sessionId\":\"", M.SessionId) || !Field(",\"captureId\":\"", M.CaptureId) ||
            !Field(",\"startedUtc\":\"", M.StartedUtc) || !Field(",\"endedUtc\":\"", M.EndedUtc) ||
            !Count(",\"elapsedMs\":", M.ElapsedMs) || !Count(",\"recorded\":", M.Recorded) ||
            !Count(",\"dropped\":", M.Dropped) || !Count(",\"segmentCount\":", M.SegmentCount) ||
            Input != WriteManifest(M)) return false;
        Out = std::move(M);
        return true;
    }
}
