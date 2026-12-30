// Copyright Moon Punch Games. All Rights Reserved.
#include "EASessionReader.h"

#include <charconv>
#include <cmath>
#include <locale>
#include <sstream>
#include <utility>

namespace ExtendedAnalytics::ReaderPrivate
{
    using FTextView = std::string_view;
    using EError = EReadError;

    static bool Digit(char C) { return C >= '0' && C <= '9'; }

    static int Hex(char C)
    {
        if (Digit(C)) return C - '0';
        if (C >= 'a' && C <= 'f') return C - 'a' + 10;
        if (C >= 'A' && C <= 'F') return C - 'A' + 10;
        return -1;
    }

    // Validate even discarded strings. Reject overlong encodings, surrogate scalars and > U+10FFFF.
    static bool ValidUtf8(FTextView Bytes)
    {
        for (std::size_t I = 0; I < Bytes.size();)
        {
            const auto First = static_cast<unsigned char>(Bytes[I++]);
            if (First < 0x80) continue;
            if (First < 0xc2 || First > 0xf4) return false;
            const std::size_t Count = First < 0xe0 ? 1 : First < 0xf0 ? 2 : 3;
            if (Bytes.size() - I < Count) return false;
            const auto Second = static_cast<unsigned char>(Bytes[I]);
            if ((First == 0xe0 && Second < 0xa0) || (First == 0xed && Second >= 0xa0) ||
                (First == 0xf0 && Second < 0x90) || (First == 0xf4 && Second >= 0x90)) return false;
            for (std::size_t N = 0; N < Count; ++N)
                if ((Bytes[I++] & 0xc0) != 0x80) return false;
        }
        return true;
    }

    static void AppendScalar(std::string& Out, unsigned Code)
    {
        if (Code < 0x80)
        {
            Out.push_back(static_cast<char>(Code));
            return;
        }
        const int Extra = Code < 0x800 ? 1 : Code < 0x10000 ? 2 : 3;
        const unsigned Prefix = Extra == 1 ? 0xc0 : Extra == 2 ? 0xe0 : 0xf0;
        Out.push_back(static_cast<char>(Prefix | (Code >> (6 * Extra))));
        for (int I = Extra - 1; I >= 0; --I)
            Out.push_back(static_cast<char>(0x80 | ((Code >> (6 * I)) & 0x3f)));
    }

    static bool Identifier(FTextView Text, std::size_t Limit = 64, bool bBuild = false)
    {
        if (Text.empty() || Text.size() > Limit || Text.back() == '.' || Text.find("..") != FTextView::npos)
            return false;
        for (char C : Text)
        {
            if (Digit(C) || (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z')) continue;
            if (C != '_' && C != '-' && C != '.' && !(bBuild && C == '+')) return false;
        }
        return true;
    }

    static bool Uuid(std::string& Id)
    {
        if (Id.size() != 36) return false;
        bool bNonzero = false;
        for (std::size_t I = 0; I < Id.size(); ++I)
        {
            if (I == 8 || I == 13 || I == 18 || I == 23)
            {
                if (Id[I] != '-') return false;
                continue;
            }
            const int Value = Hex(Id[I]);
            if (Value < 0) return false;
            bNonzero |= Value != 0;
            Id[I] = "0123456789abcdef"[Value];
        }
        return bNonzero;
    }

    static bool UtcTime(FTextView Text)
    {
        if (Text.size() < 20 || Text.size() > 30 || Text.back() != 'Z') return false;
        constexpr FTextView Pattern = "0000-00-00T00:00:00";
        for (std::size_t I = 0; I < Pattern.size(); ++I)
            if (Pattern[I] == '0' ? !Digit(Text[I]) : Text[I] != Pattern[I]) return false;
        if (Text.size() != 20)
        {
            if (Text.size() < 22 || Text[19] != '.') return false;
            for (std::size_t I = 20; I + 1 < Text.size(); ++I)
                if (!Digit(Text[I])) return false;
        }
        const auto Pair = [Text](int I) { return (Text[I] - '0') * 10 + (Text[I + 1] - '0'); };
        const int Year = Pair(0) * 100 + Pair(2), Month = Pair(5), Day = Pair(8);
        if (Year == 0 || Month < 1 || Month > 12 || Day == 0) return false;
        const bool bLeap = Year % 4 == 0 && (Year % 100 != 0 || Year % 400 == 0);
        const int Days[] = {31, bLeap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        return Day <= Days[Month - 1] && Pair(11) < 24 && Pair(14) < 60 && Pair(17) < 60;
    }

    static bool Integer(FTextView Text, std::int64_t& Result)
    {
        if (Text.empty() || Text.size() > 20 || (Text.size() > 1 && Text.front() == '0') ||
            Text.starts_with("-0")) return false;
        const char* End = Text.data() + Text.size();
        const auto Parsed = std::from_chars(Text.data(), End, Result);
        return Parsed.ec == std::errc{} && Parsed.ptr == End;
    }

    // JSON number grammar plus a finite range check. Never use floating point for identity.
    static bool Measurement(FTextView Text)
    {
        if (Text.empty() || Text.size() > 64) return false;
        std::size_t I = Text.front() == '-' ? 1 : 0;
        auto Digits = [&]()
        {
            const std::size_t Begin = I;
            while (I < Text.size() && Digit(Text[I])) ++I;
            return I > Begin;
        };
        if (I < Text.size() && Text[I] == '0') ++I;
        else if (!Digits()) return false;
        if (I < Text.size() && Text[I] == '.')
        {
            ++I;
            if (!Digits()) return false;
        }
        if (I < Text.size() && (Text[I] == 'e' || Text[I] == 'E'))
        {
            ++I;
            if (I < Text.size() && (Text[I] == '+' || Text[I] == '-')) ++I;
            if (!Digits()) return false;
        }
        if (I != Text.size()) return false;
        // Some UE toolchains only provide integer std::from_chars.
        std::istringstream Input{std::string(Text)};
        Input.imbue(std::locale::classic());
        double Value = 0;
        return (Input >> Value) && Input.eof() && std::isfinite(Value);
    }

    static bool ApprovedEvent(const std::string& Name, const FPolicy& Policy)
    {
        return Identifier(Name, 128) &&
            (Name == "session_start" || Name == "session_end" || Name == "level_started" ||
             Name == "level_completed" || Name == "level_failed" || Name == "resource_source" ||
             Name == "resource_sink" || Name == "design_event" || Policy.ExtraEventNames.contains(Name));
    }

    // The project may opt into known gameplay aliases only. In particular a profile
    // cannot reclassify a user ID, arbitrary text or an SDK token as an approved field.
    static bool SupportedAlias(FTextView From, FTextView To)
    {
        return ((From == "level_id" || From == "stage" || From == "stage_id") && To == "level") ||
               ((From == "attempt" || From == "run_key") && To == "attempt_id") ||
               ((From == "failure_code" || From == "reason_code") && To == "reason") ||
               (From == "elapsed_ms" && To == "duration_ms") ||
               (From == "points" && To == "score") ||
               (From == "currency_code" && To == "currency") ||
               (From == "quantity" && To == "amount") ||
               (From == "map_id" && To == "map");
    }

    // This grammar admits exactly one root object and one flat string map. Tokens are checked
    // before conversion so neither duplicate keys nor ambiguous legacy numbers pass through a DOM.
    class FLineReader
    {
    public:
        FLineReader(FTextView Line, const FPolicy& Input) : Rest(Line), Policy(Input) {}

        EError Parse()
        {
            Space();
            const EError Result = Object(false);
            if (Result != EError::None) return Result;
            Space();
            if (!Rest.empty()) return EError::InvalidJson;
            if (!bAttributesSeen) return EError::InvalidField;
            if (!bVersionSeen)
            {
                if (auto Role = Policy.EventRoles.find(Event.Name); Role != Policy.EventRoles.end())
                {
                    if (!Identifier(Event.Name, 128) || ApprovedEvent(Event.Name, {}) ||
                        !ApprovedEvent(Role->second, {})) return EError::BlockedEvent;
                    Event.Name = Role->second;
                }
                for (auto& Alias : Aliases)
                {
                    const auto Error = StoreField(Alias.first, std::move(Alias.second));
                    if (Error != EError::None) return Error;
                    --Ignored;
                }
            }
            if (!ApprovedEvent(Event.Name, Policy)) return EError::BlockedEvent;
            if (!Uuid(Event.SessionId)) return EError::InvalidSession;
            if (!UtcTime(Event.Timestamp)) return EError::InvalidTime;
            Event.bLegacy = !bVersionSeen;
            if (bTextSequence != bVersionSeen || Event.Sequence <= 0 ||
                (Event.bLegacy && Event.Sequence > 9007199254740991LL)) return EError::InvalidSequence;
            if (Event.bLegacy)
            {
                if (bVersionedField) return EError::UnsupportedVersion;
                Event.CaptureId = "legacy";
                // Labels counted as ignored while decoding are promoted only on legacy rows.
                if (!LegacyProject.empty())
                {
                    Event.ProjectId = std::move(LegacyProject);
                    --Ignored;
                }
                else
                {
                    if (Policy.LegacyProject.size() > 64) return EError::InvalidField;
                    Event.ProjectId = Policy.LegacyProject;
                }
                if (Identifier(LegacyBuild, 64, true))
                {
                    Event.Build = std::move(LegacyBuild);
                    --Ignored;
                }
                if (Identifier(LegacyPlatform))
                {
                    Event.Platform = std::move(LegacyPlatform);
                    --Ignored;
                }
            }
            else
            {
                if (!Uuid(Event.CaptureId)) return EError::InvalidSession;
                if (!Identifier(Event.Build, 64, true) || !Identifier(Event.Platform) ||
                    !Identifier(Event.Environment)) return EError::InvalidField;
            }
            if (Event.ProjectId.empty()) return EError::MissingProject;
            if (!Identifier(Event.ProjectId)) return EError::InvalidField;
            return EError::None;
        }

        FEvent Event;
        std::size_t Ignored = 0;

    private:
        FTextView Rest;
        const FPolicy& Policy;
        std::vector<std::pair<std::string, std::string>> Aliases;
        bool bVersionSeen = false, bAttributesSeen = false, bTextSequence = false, bVersionedField = false;
        std::string LegacyProject, LegacyBuild, LegacyPlatform;

        void Space()
        {
            while (!Rest.empty() && (Rest.front() == ' ' || Rest.front() == '\t' || Rest.front() == '\r'))
                Rest.remove_prefix(1);
        }

        bool Consume(char C)
        {
            if (Rest.empty() || Rest.front() != C) return false;
            Rest.remove_prefix(1);
            return true;
        }

        bool HexUnit(unsigned& Unit)
        {
            if (Rest.size() < 4) return false;
            Unit = 0;
            for (int I = 0; I < 4; ++I)
            {
                const int Part = Hex(Rest[I]);
                if (Part < 0) return false;
                Unit = Unit * 16 + static_cast<unsigned>(Part);
            }
            Rest.remove_prefix(4);
            return true;
        }

        // A null destination validates an excluded value without allocating a copy.
        bool String(std::string* Target)
        {
            if (!Consume('"')) return false;
            while (!Rest.empty())
            {
                char C = Rest.front();
                Rest.remove_prefix(1);
                if (C == '"') return true;
                if (static_cast<unsigned char>(C) < 0x20) return false;
                if (C == '\\')
                {
                    if (Rest.empty()) return false;
                    C = Rest.front();
                    Rest.remove_prefix(1);
                    if (C == 'u')
                    {
                        unsigned Code;
                        if (!HexUnit(Code) || (Code >= 0xdc00 && Code <= 0xdfff)) return false;
                        if (Code >= 0xd800 && Code <= 0xdbff)
                        {
                            unsigned Low;
                            if (!Consume('\\') || !Consume('u') || !HexUnit(Low) ||
                                Low < 0xdc00 || Low > 0xdfff) return false;
                            Code = 0x10000 + (Code - 0xd800) * 1024 + Low - 0xdc00;
                        }
                        if (Target) AppendScalar(*Target, Code);
                        continue;
                    }
                    constexpr FTextView Escapes = "\"\\/bfnrt";
                    const std::size_t Index = Escapes.find(C);
                    if (Index == FTextView::npos) return false;
                    C = "\"\\/\b\f\n\r\t"[Index];
                }
                if (Target) Target->push_back(C);
            }
            return false;
        }

        FTextView Token()
        {
            const FTextView Text = Rest.substr(0, Rest.find_first_of(",} \t\r"));
            Rest.remove_prefix(Text.size());
            return Text;
        }

        EError Object(bool bAttributes)
        {
            if (!Consume('{')) return EError::InvalidJson;
            Space();
            if (Consume('}')) return EError::None;
            std::set<std::string> Seen;
            for (;;)
            {
                std::string Key;
                if (!String(&Key)) return EError::InvalidJson;
                if (Key.size() > 128 || Seen.size() >= 128) return EError::InvalidField;
                if (!Seen.insert(Key).second) return EError::DuplicateKey;
                Space();
                if (!Consume(':')) return EError::InvalidJson;
                Space();
                const EError Result = bAttributes ? Attribute(Key) : Field(Key);
                if (Result != EError::None) return Result;
                Space();
                if (Consume('}')) return EError::None;
                if (!Consume(',')) return EError::InvalidJson;
                Space();
            }
        }

        EError Field(FTextView Key)
        {
            if (Key == "attributes")
            {
                bAttributesSeen = true;
                return Object(true);
            }
            if (Key == "schemaVersion")
            {
                bVersionSeen = true;
                return Token() == "1" ? EError::None : EError::UnsupportedVersion;
            }
            if (Key == "sequence")
            {
                bTextSequence = Consume('"');
                const FTextView Number = bTextSequence ? Rest.substr(0, Rest.find('"')) : Token();
                if (bTextSequence)
                {
                    Rest.remove_prefix(Number.size());
                    if (!Consume('"')) return EError::InvalidJson;
                }
                return Integer(Number, Event.Sequence) ? EError::None : EError::InvalidSequence;
            }
            std::string* Value = nullptr;
            if (Key == "name") Value = &Event.Name;
            else if (Key == "sessionId") Value = &Event.SessionId;
            else if (Key == "timestamp") Value = &Event.Timestamp;
            else if (Key == "projectId") Value = &Event.ProjectId;
            else if (Key == "captureId") Value = &Event.CaptureId;
            else if (Key == "build") Value = &Event.Build;
            else if (Key == "environment") Value = &Event.Environment;
            else if (Key == "platform") Value = &Event.Platform;
            else
            {
                ++Ignored;
                if (Key != "userId" && !Rest.empty() && Rest.front() != '"')
                {
                    const FTextView Scalar = Token();
                    return Scalar == "true" || Scalar == "false" || Scalar == "null" || Measurement(Scalar)
                        ? EError::None : EError::InvalidJson;
                }
            }
            if (Value && Key != "name" && Key != "sessionId" && Key != "timestamp") bVersionedField = true;
            return String(Value) ? EError::None : EError::InvalidJson;
        }

        EError Attribute(const std::string& Key)
        {
            if (Key == "project" || Key == "build" || Key == "platform")
            {
                ++Ignored;
                auto& Label = Key == "project" ? LegacyProject : Key == "build" ? LegacyBuild : LegacyPlatform;
                return String(&Label) ? EError::None : EError::InvalidJson;
            }
            if (auto It = Policy.FieldAliases.find(Key); It != Policy.FieldAliases.end())
            {
                if (!SupportedAlias(Key, It->second)) return EError::InvalidField;
                ++Ignored;
                Aliases.emplace_back(It->second, std::string{});
                return String(&Aliases.back().second) ? EError::None : EError::InvalidJson;
            }
            if (!ApprovedKey(Key))
            {
                ++Ignored;
                return String(nullptr) ? EError::None : EError::InvalidJson;
            }
            std::string Value;
            if (!String(&Value)) return EError::InvalidJson;
            return StoreField(Key, std::move(Value));
        }

        static bool IsTag(FTextView Key)
        {
            return Key == "level" || Key == "map" || Key == "attempt_id" || Key == "reason" ||
                Key == "currency" || Key == "item_type" || Key == "item_id" || Key == "category" ||
                Key == "action" || Key == "unit";
        }

        static bool ApprovedKey(FTextView Key)
        {
            return IsTag(Key) || Key == "value" || Key == "duration_ms" || Key == "durationSeconds" || Key == "score" ||
                Key == "amount" || Key == "scale";
        }

        EError StoreField(const std::string& Key, std::string Value)
        {
            if (!IsTag(Key) && Key != "value")
            {
                std::int64_t Number = 0;
                if (!Integer(Value, Number) || (Key != "score" && Number < 0) ||
                    (Key == "amount" && Number == 0) || (Key == "scale" && Number > 18))
                    return EError::InvalidField;
            }
            else if (IsTag(Key) ? !Identifier(Value) : !Measurement(Value)) return EError::InvalidField;
            if (!Event.Attributes.emplace(Key, std::move(Value)).second) return EError::DuplicateKey;
            return EError::None;
        }
    };
}

namespace ExtendedAnalytics
{
    bool ValidMapping(const FPolicy& Policy)
    {
        if (Policy.EventRoles.size() > 128 || Policy.ExtraEventNames.size() > 128 ||
            Policy.FieldAliases.size() > 16) return false;
        for (const auto& Entry : Policy.EventRoles)
            if (!ReaderPrivate::Identifier(Entry.first, 128) || ReaderPrivate::ApprovedEvent(Entry.first, {}) ||
                !ReaderPrivate::ApprovedEvent(Entry.second, {})) return false;
        for (const auto& Entry : Policy.FieldAliases)
            if (!ReaderPrivate::SupportedAlias(Entry.first, Entry.second)) return false;
        for (const auto& Name : Policy.ExtraEventNames)
            if (!ReaderPrivate::Identifier(Name, 128)) return false;
        return true;
    }

    EReadError ReadEvent(std::string_view Line, const FPolicy& Policy, FEvent& Out, std::size_t& IgnoredFields)
    {
        Out = {};
        IgnoredFields = 0;
        if (Line.size() > MaxLineBytes) return EReadError::TooLong;
        if (!ReaderPrivate::ValidUtf8(Line)) return EReadError::InvalidUtf8;
        ReaderPrivate::FLineReader Reader(Line, Policy);
        const EReadError Result = Reader.Parse();
        if (Result == EReadError::None)
        {
            Out = std::move(Reader.Event);
            IgnoredFields = Reader.Ignored;
        }
        return Result;
    }
}
