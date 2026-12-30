// Copyright Moon Punch Games. All Rights Reserved.
#include "../Source/ExtendedAnalyticsEditor/Private/Model/EASessionReader.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <locale>

namespace
{
    using namespace ExtendedAnalytics;
    using E = EReadError;

    // Do not print the row or rejected values, even for negative tests.
    void Check(bool bPass, int Line)
    {
        if (!bPass)
        {
            std::cerr << "Reader check failed on line " << Line << '\n';
            std::exit(1);
        }
    }
#define CHECK(Condition) Check((Condition), __LINE__)

    std::string Legacy()
    {
        return R"({"name":"session_start","timestamp":"2026-12-30T10:20:34.000Z",)"
               R"("sessionId":"2265E998-022E-4C24-83C6-967629A8760A","sequence":1,)"
               R"("attributes":{"project":"sample-game","build":"++UE5+Release-5.8-CL-123","platform":"Win64"}})";
    }

    std::string Current()
    {
        return R"({"schemaVersion":1,"projectId":"sample-game","sessionId":"2265e998-022e-4c24-83c6-967629a8760a",)"
               R"("sequence":"14","captureId":"955b74aa-2935-46fb-a2c5-889838748a32","timestamp":"2026-12-30T10:20:34.000Z",)"
               R"("build":"playtest-42","platform":"Win64","environment":"playtest","name":"level_failed",)"
               R"("attributes":{"level":"harbor","attempt_id":"a2","reason":"fall","duration_ms":"24500"}})";
    }

    std::string Change(std::string Row, std::string_view Old, std::string_view Replacement)
    {
        const auto At = Row.find(Old);
        CHECK(At != std::string::npos);
        Row.replace(At, Old.size(), Replacement);
        return Row;
    }

    std::string Extra(std::string_view Fields, bool bAttributes = true)
    {
        std::string Row = Legacy();
        Row.insert(Row.size() - (bAttributes ? 2 : 1), "," + std::string(Fields));
        return Row;
    }

    FEvent Read(std::string_view Row, std::size_t Ignored = 0, const FPolicy& Policy = {})
    {
        FEvent Event;
        std::size_t Count = 99;
        CHECK(ReadEvent(Row, Policy, Event, Count) == E::None);
        CHECK(Count == Ignored);
        return Event;
    }

    void Reject(std::string_view Row, E Expected = E::Count)
    {
        FEvent Event = Read(Current());
        std::size_t Count = 42;
        const E Actual = ReadEvent(Row, {}, Event, Count);
        CHECK(Actual != E::None && Actual != E::Count);
        CHECK(Expected == E::Count || Actual == Expected);
        CHECK(Event == FEvent{} && Count == 0);
    }

    void Formats()
    {
        const auto A = Read(" \t" + Legacy() + "\r");
        CHECK(A.bLegacy && A.ProjectId == "sample-game" && A.CaptureId == "legacy");
        CHECK(A.Build == "++UE5+Release-5.8-CL-123" && A.Platform == "Win64" && A.Environment.empty());
        CHECK(A.SessionId == "2265e998-022e-4c24-83c6-967629a8760a" && A.Sequence == 1);
        CHECK(A.Attributes.empty());
        const auto B = Read(Current());
        CHECK(!B.bLegacy && B.SessionId == A.SessionId && B.ProjectId == A.ProjectId);
        CHECK(B.Name == "level_failed" && B.Timestamp == "2026-12-30T10:20:34.000Z");
        CHECK(B.CaptureId == "955b74aa-2935-46fb-a2c5-889838748a32" && B.Sequence == 14);
        CHECK(B.Build == "playtest-42" && B.Platform == "Win64" && B.Environment == "playtest");
        CHECK(B.Attributes.size() == 4 && B.Attributes.at("duration_ms") == "24500");
        CHECK(Read(Change(Current(), R"("level":)", R"("project":"wrong","build":"shadow","level":)"), 2) == B);
        auto Reordered = Change(Current(), R"("schemaVersion":1,)", "");
        Reordered.insert(Reordered.size() - 1, R"(,"schemaVersion":1)");
        CHECK(Read(Reordered) == B);

        const auto Missing = Change(Legacy(), R"("project":"sample-game",)", "");
        Reject(Missing, E::MissingProject);
        const FPolicy Policy{"legacy-project", {"Gameplay.Score"}};
        CHECK(Read(Missing, 0, Policy).ProjectId == "legacy-project");
        CHECK(Read(Legacy(), 0, Policy).ProjectId == A.ProjectId);
        const auto ExtraName = Change(Missing, "session_start", "Gameplay.Score");
        CHECK(Read(ExtraName, 0, Policy).Name == "Gameplay.Score");
        Reject(Change(Legacy(), "session_start", "Gameplay.Score"), E::BlockedEvent);
        Reject(Change(Legacy(), "sample-game", "../escape"), E::InvalidField);
        CHECK(Read(Change(Legacy(), "Win64", "unsupported host platform"), 1).Platform.empty());
        CHECK(Read(Change(Legacy(), A.Build, "local build / debug"), 1).Build.empty());
        for (const auto* Name : {"session_start", "session_end", "level_started", "level_completed", "level_failed",
                                 "resource_source", "resource_sink", "design_event"})
            CHECK(Read(Change(Legacy(), "session_start", Name)).Name == Name);
        for (const auto* Version : {"0", "2", "1.0", "true", R"("1")"})
            Reject(Change(Current(), R"("schemaVersion":1)", R"("schemaVersion":)" + std::string(Version)),
                   E::UnsupportedVersion);
        Reject(Extra(R"("captureId":"legacy")", false), E::UnsupportedVersion);
        Reject(Change(Current(), R"("projectId":"sample-game",)", ""), E::MissingProject);
        Reject(Change(Current(), R"("environment":"playtest",)", ""), E::InvalidField);
        Reject(Change(Current(), B.SessionId, "00000000-0000-0000-0000-000000000000"), E::InvalidSession);
        Reject(Change(Current(), B.CaptureId, "legacy"), E::InvalidSession);
        Reject(Change(Current(), B.SessionId, "2265e998-022e-4c24-83c6-967629a8760g"), E::InvalidSession);
    }

    void SequencesAndTimes()
    {
        const auto Sequence = [](const char* Text)
        {
            return Change(Legacy(), R"("sequence":1)", R"("sequence":)" + std::string(Text));
        };
        CHECK(Read(Sequence("9007199254740991")).Sequence == 9007199254740991LL);
        for (const auto* Bad : {"0", "-1", "01", "+1", "1e0", "1.0", R"("1")", "null", "9007199254740992",
                                "9007199254740993", "9223372036854775807", "1.00000000000000000000001"})
            Reject(Sequence(Bad), E::InvalidSequence);
        CHECK(Read(Change(Current(), "14", "9223372036854775807")).Sequence == std::numeric_limits<std::int64_t>::max());
        CHECK(Read(Change(Current(), "14", "9007199254740993")).Sequence == 9007199254740993LL);
        for (const auto* Bad : {"0", "00", "01", "+1", "-1", "", "1.0", " 1", "1 ", R"(\u0031)", "9223372036854775808"})
            Reject(Change(Current(), "14", Bad), E::InvalidSequence);
        Reject(Change(Current(), R"("14")", "14"), E::InvalidSequence);
        const std::string When = "2026-12-30T10:20:34.000Z";
        for (const auto* Time : {"2000-02-29T23:59:59Z", "2024-02-29T00:00:00.1Z", "2024-02-29T00:00:00.123456789Z"})
            CHECK(Read(Change(Current(), When, Time)).Timestamp == Time);
        for (const auto* Time : {"1900-02-29T00:00:00Z", "2025-04-31T00:00:00Z", "2025-13-01T00:00:00Z",
                                 "0000-01-01T00:00:00Z", "2025-01-01T24:00:00Z", "2025-01-01T00:60:00Z",
                                 "2025-01-01T00:00:60Z", "2025-01-01T00:00:00.Z", "2025-01-01T00:00:00+00:00",
                                 "2025-01-01T00:00:00.1234567890Z", "", "2025-01-01T00:00:00"})
            Reject(Change(Current(), When, Time), E::InvalidTime);
    }

    void Locale()
    {
        // Exercise a decimal-comma locale without depending on OS locale packs.
        struct Comma : std::numpunct<char>
        {
            char do_decimal_point() const override { return ','; }
            char do_thousands_sep() const override { return '.'; }
            std::string do_grouping() const override { return "\3"; }
        };
        const auto Original = std::locale::global(std::locale(std::locale::classic(), new Comma));
        CHECK(Read(Extra(R"("value":"1234.5","score":"-12345")")).Attributes.at("value") == "1234.5");
        Reject(Extra(R"("value":"1.234,5")"), E::InvalidField);
        Reject(Extra(R"("score":"-12.345")"), E::InvalidField);
        std::locale::global(Original);
    }

    void Privacy()
    {
        const auto Baseline = Read(Legacy());
        CHECK(Read(Extra(R"("userId":"private","secret":"sample","extra":false,"other":42,"more":null)", false), 5)
              == Baseline);
        CHECK(Read(Extra(R"("user_id":"private","token":"sensitive","receipt":"proof","image":"bytes","coords":"x")"), 5)
              == Baseline);
        const auto All = Read(Extra(R"("level":"a","map":"map","attempt_id":"a2","reason":"fall","duration_ms":"0",)"
                                    R"("score":"-12","durationSeconds":"90","currency":"gold","amount":"100","scale":"0",)"
                                    R"("item_type":"pickup","item_id":"object","category":"menu","action":"open",)"
                                    R"("value":"-1.25e2","unit":"ms")"));
        CHECK(All.Attributes.size() == 16 && All.Attributes.at("value") == "-1.25e2");
        for (const auto* Bad : {R"("level":"free text")", R"("map":"../private")", R"("attempt_id":"a@b")",
                                 R"("duration_ms":"-1")", R"("score":"1.2")", R"("amount":"0")", R"("amount":"-1")",
                                 R"("scale":"19")", R"("scale":"-1")", R"("value":"NaN")", R"("value":"inf")",
                                 R"("value":"1e999")", R"("value":"1,2")", R"("value":"0.")", R"("value":".5")"})
            Reject(Extra(Bad), E::InvalidField);
        CHECK(Read(Extra(R"("l\u0065vel":"har\u0062or")")).Attributes.at("level") == "harbor");
        Reject(Extra(R"("level":"a","l\u0065vel":"b")"), E::DuplicateKey);
        Reject(Extra(R"("\u006eame":"level_completed")", false), E::DuplicateKey);
        Reject(Extra(R"("private":"a","private":"b")"), E::DuplicateKey);
        Reject(Extra(R"("map":"abc\u0000def")"), E::InvalidField);
        Reject(Extra("\"level\":\"" + std::string(65, 'a') + "\""), E::InvalidField);
        const auto LongName = std::string(129, 'a');
        FEvent Event;
        std::size_t Count = 0;
        CHECK(ReadEvent(Change(Legacy(), "session_start", LongName), {"", {LongName}}, Event, Count) == E::BlockedEvent);
    }

    void Mapping()
    {
        FPolicy Profile;
        Profile.EventRoles = {{"Progress.Died", "level_failed"}};
        Profile.FieldAliases = {{"stage", "level"}, {"failure_code", "reason"}, {"attempt", "attempt_id"}};
        CHECK(ValidMapping(Profile));
        const auto Row = Change(Extra(R"("stage":"harbor","failure_code":"fall","attempt":"try1","token":"private")"),
            "session_start", "Progress.Died");
        const auto Event = Read(Row, 1, Profile);
        CHECK(Event.Name == "level_failed" && Event.Attributes.size() == 3 &&
            Event.Attributes.at("level") == "harbor" && Event.Attributes.at("attempt_id") == "try1");
        FEvent Out;
        std::size_t Ignored = 0;
        CHECK(ReadEvent(Change(Row, R"("stage":)", R"("level":"other","stage":)"), Profile, Out, Ignored)
            == E::DuplicateKey);
        CHECK(ReadEvent(Change(Current(), "level_failed", "Progress.Died"), Profile, Out, Ignored)
            == E::BlockedEvent);
        CHECK(Read(Change(Current(), "\"level\"", "\"stage\""), 1, Profile).Attributes.count("level") == 0);
        Profile.EventRoles.emplace("level_started", "level_completed");
        CHECK(!ValidMapping(Profile));
        Profile.EventRoles.clear();
        Profile.FieldAliases.emplace("userId", "level");
        CHECK(!ValidMapping(Profile));
        Profile.FieldAliases.clear();
        Profile.ExtraEventNames.emplace("bad id");
        CHECK(!ValidMapping(Profile));
    }

    void MalformedInput()
    {
        const auto Base = Legacy();
        Reject("");
        Reject("{}");
        Reject(Base + Base);
        Reject(Base + "\n");
        Reject(Base + '\0');
        Reject(Base + "junk");
        Reject(Change(Base, R"("attributes":{)", R"("attributes":[)"));
        Reject(Extra(R"("x":[1,2])"));
        Reject(Extra(R"("level":1)"));
        Reject(Extra(R"("x":{"a":"b"})", false));
        Reject(Extra(R"("x":1e9999)", false));
        Reject(Extra(R"("x":"\x20")"));
        Reject(Extra(R"("x":"\uD800")"));
        Reject(Extra(R"("x":"\uDFFF")"));
        Reject(Extra(R"("x":"\uD800\u0020")"));
        Reject(Extra(R"("x":"\u110G")"));
        Reject(Extra(R"("x":"unclosed)"));
        Reject(Extra(R"("x":"trailing",)"));
        Reject(Extra("\"x\":\"abc\ndef\""));
        CHECK(Read(Extra(R"("x":"\uD83D\uDE80","other":"\n\\\b\f\r\t\/\"")"), 2) == Read(Base));
        CHECK(Read(Extra("\"x\":\"\xf0\x9f\x9a\x80\""), 1) == Read(Base));
        Reject(Extra("\"\xf0\x9f\x9a\x80\":\"1\",\"\\ud83d\\ude80\":\"2\""), E::DuplicateKey);
        for (const auto* Bad : {"\x80", "\xc0\x80", "\xe0\x80\x81", "\xed\xa0\x80", "\xf0\x80\x80\x80",
                                "\xf4\x90\x80\x80", "\xf5\x80\x80\x80", "\xc2", "\xe2\x82", "\xf0\x90\x80"})
            Reject(Extra("\"x\":\"" + std::string(Bad) + "\""), E::InvalidUtf8);
        const auto Exact = Base + std::string(MaxLineBytes - Base.size(), ' ');
        CHECK(Read(Exact) == Read(Base));
        Reject(Exact + " ", E::TooLong);
        std::string Flood = R"("x":"value")";
        for (int I = 0; I < 128; ++I) Flood += ",\"k" + std::to_string(I) + "\":\"\"";
        Reject(Extra(Flood), E::InvalidField);
        for (std::size_t N = 0; N < Base.size(); ++N) Reject(std::string_view(Base).substr(0, N));
    }
}

int main()
{
    Formats();
    SequencesAndTimes();
    Locale();
    Privacy();
    Mapping();
    MalformedInput();
    std::cout << "Session reader format, identity, timestamp, field policy and hostile input tests passed.\n";
}
