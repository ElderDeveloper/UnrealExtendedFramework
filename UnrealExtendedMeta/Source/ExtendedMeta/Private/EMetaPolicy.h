// Copyright Moon Punch Games. All Rights Reserved.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string_view>

// Keep the input policy executable in CI without an engine or a vendor binary.
namespace EMetaPolicy
{
    constexpr bool MayMeasure(bool Consent, bool AgePermits, bool RegionPermits,
                              bool RequiresTracking, bool TrackingPermitted)
    {
        return Consent && AgePermits && RegionPermits && (!RequiresTracking || TrackingPermitted);
    }

    constexpr bool Digit(char C) { return C >= '0' && C <= '9'; }

    constexpr bool Identifier(std::string_view Value, std::size_t Limit = 64)
    {
        if (Value.empty() || Value.size() > Limit) return false;
        for (char C : Value)
        {
            if (!(Digit(C) || (C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z')
                  || C == '-' || C == '_')) return false;
        }
        return true;
    }

    // Positive base-10 amount, no signs, locale separators, exponents or NaNs.
    constexpr bool Amount(std::string_view Value)
    {
        if (Value.empty() || Value.size() > 17 || !Digit(Value.front()) || !Digit(Value.back())) return false;
        std::size_t Before = 0, After = 0;
        bool Point = false, NonZero = false;
        for (char C : Value)
        {
            if (!Point && C == '.') { Point = true; continue; }
            if (!Digit(C)) return false;
            NonZero |= C != '0';
            if (Point) ++After; else ++Before;
        }
        return NonZero && Before <= 12 && After <= 4 && (Before == 1 || Value.front() != '0');
    }

    constexpr bool Currency(std::string_view Value)
    {
        if (Value.size() != 3) return false;
        for (char C : Value) if (C < 'A' || C > 'Z') return false;
        constexpr std::string_view Codes =
            "AED AFN ALL AMD ANG AOA ARS AUD AWG AZN BAM BBD BDT BGN BHD BIF BMD BND BOB BRL BSD BTN BWP BYN BZD "
            "CAD CDF CHF CLP CNY COP CRC CUP CVE CZK DJF DKK DOP DZD EGP ERN ETB EUR FJD FKP GBP GEL GHS GIP GMD "
            "GNF GTQ GYD HKD HNL HTG HUF IDR ILS INR IQD IRR ISK JMD JOD JPY KES KGS KHR KMF KPW KRW KWD KYD KZT "
            "LAK LBP LKR LRD LSL LYD MAD MDL MGA MKD MMK MNT MOP MRU MUR MVR MWK MXN MYR MZN NAD NGN NIO NOK NPR "
            "NZD OMR PAB PEN PGK PHP PKR PLN PYG QAR RON RSD RUB RWF SAR SBD SCR SDG SEK SGD SHP SLE SOS SRD SSP "
            "STN SYP SZL THB TJS TMT TND TOP TRY TTD TWD TZS UAH UGX USD UYU UZS VES VND VUV WST XAF XCD XCG XOF "
            "XPF YER ZAR ZMW ZWG";
        return Codes.find(Value) != std::string_view::npos;
    }

    enum class ECompletion { Current, Stale, TimedOut };

    // A callback can arrive after its deadline but before the next ticker iteration.
    constexpr ECompletion Completion(bool Stopping, bool SameAccount, double Deadline, double Now)
    {
        if (Stopping || !SameAccount) return ECompletion::Stale;
        return Now < Deadline ? ECompletion::Current : ECompletion::TimedOut;
    }

    enum class EEvent { Reject, Tutorial, Registration, Level, LevelEnd, Purchase, Subscription };

    constexpr EEvent EventType(std::string_view Name)
    {
        if (Name == "tutorial_completed") return EEvent::Tutorial;
        if (Name == "registration_completed") return EEvent::Registration;
        if (Name == "level_achieved") return EEvent::Level;
        if (Name == "level_end") return EEvent::LevelEnd;
        if (Name == "purchase_confirmed") return EEvent::Purchase;
        if (Name == "subscription_confirmed") return EEvent::Subscription;
        return EEvent::Reject;
    }

    struct FWindow
    {
        int64_t Cutoff = 0;
        int64_t Last = 0;
        bool Active = false;
        void Open(int64_t Recorded) { Cutoff = Last = Recorded; Active = true; }
        void Close() { Active = false; }
        bool Accept(bool SameSession, int64_t Sequence)
        {
            if (!Active || !SameSession || Sequence <= Cutoff || Sequence <= Last) return false;
            Last = Sequence;
            return true;
        }
    };
}
