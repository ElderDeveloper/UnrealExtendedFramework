// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBTypes.h"

namespace EFBTypesPrivate
{
	class FSystemClock final : public IEFBClock
	{
	public:
		virtual double NowMonotonicSeconds() const override
		{
			return FPlatformTime::Seconds();
		}

		virtual FDateTime NowUtc() const override
		{
			return FDateTime::UtcNow();
		}
	};

	bool ParseTwoDigits(const FString& Str, int32 Offset, int32& OutValue)
	{
		if (Offset < 0 || Offset + 2 > Str.Len())
		{
			return false;
		}
		if (!FChar::IsDigit(Str[Offset]) || !FChar::IsDigit(Str[Offset + 1]))
		{
			return false;
		}
		OutValue = (Str[Offset] - TEXT('0')) * 10 + (Str[Offset + 1] - TEXT('0'));
		return true;
	}

	bool ParseFourDigits(const FString& Str, int32 Offset, int32& OutValue)
	{
		int32 High = 0;
		int32 Low = 0;
		if (!ParseTwoDigits(Str, Offset, High) || !ParseTwoDigits(Str, Offset + 2, Low))
		{
			return false;
		}
		OutValue = High * 100 + Low;
		return true;
	}

	int32 ParseMonthName(const FString& MonthStr)
	{
		static const TCHAR* const Months[12] = {
			TEXT("Jan"), TEXT("Feb"), TEXT("Mar"), TEXT("Apr"), TEXT("May"), TEXT("Jun"),
			TEXT("Jul"), TEXT("Aug"), TEXT("Sep"), TEXT("Oct"), TEXT("Nov"), TEXT("Dec")
		};
		for (int32 Index = 0; Index < 12; ++Index)
		{
			if (MonthStr.Equals(Months[Index], ESearchCase::IgnoreCase))
			{
				return Index + 1;
			}
		}
		return 0;
	}
}

FEFBTimestamp FEFBTimestamp::Now()
{
	return FromDateTime(FDateTime::UtcNow());
}

FEFBTimestamp FEFBTimestamp::FromDateTime(const FDateTime& UtcDateTime)
{
	static const FDateTime Epoch(1970, 1, 1);
	const int64 TicksSinceEpoch = UtcDateTime.GetTicks() - Epoch.GetTicks();
	constexpr int64 TicksPerSecond = ETimespan::TicksPerSecond; // 10,000,000 (100ns per tick)

	int64 Secs = TicksSinceEpoch / TicksPerSecond;
	int64 RemTicks = TicksSinceEpoch % TicksPerSecond;
	if (RemTicks < 0)
	{
		RemTicks += TicksPerSecond;
		--Secs;
	}

	FEFBTimestamp Result;
	Result.Seconds = Secs;
	Result.Nanoseconds = static_cast<int32>(RemTicks * 100);
	return Result;
}

FDateTime FEFBTimestamp::ToDateTime() const
{
	static const FDateTime Epoch(1970, 1, 1);
	static constexpr int64 MinUnixSeconds = -62135596800LL; // 0001-01-01T00:00:00Z
	static constexpr int64 MaxUnixSeconds = 253402300799LL; // 9999-12-31T23:59:59Z
	const int64 ClampedSecs = FMath::Clamp(Seconds, MinUnixSeconds, MaxUnixSeconds);
	const int32 ClampedNanos = FMath::Clamp(Nanoseconds, 0, 999999999);
	const int64 Ticks = Epoch.GetTicks() + (ClampedSecs * ETimespan::TicksPerSecond) + (static_cast<int64>(ClampedNanos) / 100);
	return FDateTime(Ticks);
}

FEFBTimestamp FEFBTimestamp::TruncatedToMicroseconds() const
{
	FEFBTimestamp Out = *this;
	Out.Nanoseconds = (FMath::Clamp(Out.Nanoseconds, 0, 999999999) / 1000) * 1000;
	return Out;
}

FString FEFBTimestamp::ToRfc3339() const
{
	static const FDateTime Epoch(1970, 1, 1);
	static constexpr int64 MinUnixSeconds = -62135596800LL;
	static constexpr int64 MaxUnixSeconds = 253402300799LL;
	const int64 ClampedSecs = FMath::Clamp(Seconds, MinUnixSeconds, MaxUnixSeconds);
	const FDateTime WholeSecondUtc = FDateTime(Epoch.GetTicks() + ClampedSecs * ETimespan::TicksPerSecond);
	const FString Base = FString::Printf(TEXT("%04d-%02d-%02dT%02d:%02d:%02d"),
		WholeSecondUtc.GetYear(), WholeSecondUtc.GetMonth(), WholeSecondUtc.GetDay(),
		WholeSecondUtc.GetHour(), WholeSecondUtc.GetMinute(), WholeSecondUtc.GetSecond());

	const int32 ClampedNanos = FMath::Clamp(Nanoseconds, 0, 999999999);
	if (ClampedNanos == 0)
	{
		return Base + TEXT("Z");
	}
	if (ClampedNanos % 1000000 == 0)
	{
		return FString::Printf(TEXT("%s.%03dZ"), *Base, ClampedNanos / 1000000);
	}
	if (ClampedNanos % 1000 == 0)
	{
		return FString::Printf(TEXT("%s.%06dZ"), *Base, ClampedNanos / 1000);
	}
	return FString::Printf(TEXT("%s.%09dZ"), *Base, ClampedNanos);
}

bool FEFBTimestamp::FromRfc3339(const FString& Text, FEFBTimestamp& OutTimestamp)
{
	const FString Trimmed = Text.TrimStartAndEnd();
	// Minimum: YYYY-MM-DDTHH:MM:SSZ (20 chars)
	if (Trimmed.Len() < 20)
	{
		return false;
	}
	if (Trimmed[4] != TEXT('-') || Trimmed[7] != TEXT('-')
		|| (Trimmed[10] != TEXT('T') && Trimmed[10] != TEXT('t') && Trimmed[10] != TEXT(' '))
		|| Trimmed[13] != TEXT(':') || Trimmed[16] != TEXT(':'))
	{
		return false;
	}

	int32 Year = 0, Month = 0, Day = 0, Hour = 0, Minute = 0, Second = 0;
	if (!EFBTypesPrivate::ParseFourDigits(Trimmed, 0, Year)
		|| !EFBTypesPrivate::ParseTwoDigits(Trimmed, 5, Month)
		|| !EFBTypesPrivate::ParseTwoDigits(Trimmed, 8, Day)
		|| !EFBTypesPrivate::ParseTwoDigits(Trimmed, 11, Hour)
		|| !EFBTypesPrivate::ParseTwoDigits(Trimmed, 14, Minute)
		|| !EFBTypesPrivate::ParseTwoDigits(Trimmed, 17, Second))
	{
		return false;
	}

	if (!FDateTime::Validate(Year, Month, Day, Hour, Minute, Second, 0))
	{
		return false;
	}

	int32 Cursor = 19;
	int32 Nanos = 0;
	if (Cursor < Trimmed.Len() && Trimmed[Cursor] == TEXT('.'))
	{
		++Cursor;
		int32 DigitCount = 0;
		int32 Multiplier = 100000000;
		while (Cursor < Trimmed.Len() && FChar::IsDigit(Trimmed[Cursor]))
		{
			if (DigitCount < 9)
			{
				Nanos += (Trimmed[Cursor] - TEXT('0')) * Multiplier;
				Multiplier /= 10;
			}
			++DigitCount;
			++Cursor;
		}
		if (DigitCount == 0)
		{
			return false;
		}
	}

	int32 TzOffsetSeconds = 0;
	if (Cursor >= Trimmed.Len())
	{
		return false;
	}

	const TCHAR TzChar = Trimmed[Cursor];
	if (TzChar == TEXT('Z') || TzChar == TEXT('z'))
	{
		++Cursor;
		if (Cursor != Trimmed.Len())
		{
			return false;
		}
	}
	else if (TzChar == TEXT('+') || TzChar == TEXT('-'))
	{
		const int32 Sign = (TzChar == TEXT('+')) ? 1 : -1;
		++Cursor;
		int32 TzHour = 0, TzMin = 0;
		if (Cursor + 5 != Trimmed.Len() || Trimmed[Cursor + 2] != TEXT(':')
			|| !EFBTypesPrivate::ParseTwoDigits(Trimmed, Cursor, TzHour)
			|| !EFBTypesPrivate::ParseTwoDigits(Trimmed, Cursor + 3, TzMin)
			|| TzHour > 23 || TzMin > 59)
		{
			return false;
		}
		TzOffsetSeconds = Sign * (TzHour * 3600 + TzMin * 60);
	}
	else
	{
		return false;
	}

	static const FDateTime Epoch(1970, 1, 1);
	const FDateTime DateTime(Year, Month, Day, Hour, Minute, Second);
	const int64 TicksSinceEpoch = DateTime.GetTicks() - Epoch.GetTicks();
	OutTimestamp.Seconds = (TicksSinceEpoch / ETimespan::TicksPerSecond) - TzOffsetSeconds;
	OutTimestamp.Nanoseconds = Nanos;
	return true;
}

FEFBCredential FEFBCredential::MakeCustomToken(const FString& InCustomToken, const FString& InFingerprint)
{
	FEFBCredential Cred;
	Cred.Kind = EEFBCredentialKind::CustomToken;
	Cred.Token = InCustomToken;
	Cred.AccountFingerprint = InFingerprint;
	return Cred;
}

FEFBCredential FEFBCredential::MakeEmailPassword(const FString& InEmail, const FString& InPassword, const FString& InFingerprint)
{
	FEFBCredential Cred;
	Cred.Kind = EEFBCredentialKind::EmailPassword;
	Cred.ProviderId = TEXT("password");
	Cred.Email = InEmail;
	Cred.Password = InPassword;
	Cred.AccountFingerprint = InFingerprint;
	return Cred;
}

FEFBCredential FEFBCredential::MakeIdpToken(const FString& InProviderId, const FString& InIdToken, const FString& InAccessToken, const FString& InRawNonce, const FString& InFingerprint)
{
	FEFBCredential Cred;
	Cred.Kind = EEFBCredentialKind::IdpToken;
	Cred.ProviderId = InProviderId;
	Cred.Token = InIdToken;
	Cred.AccessToken = InAccessToken;
	Cred.RawNonce = InRawNonce;
	Cred.AccountFingerprint = InFingerprint;
	return Cred;
}

FEFBCredential FEFBCredential::MakePlayGamesAuthCode(const FString& InServerAuthCode, const FString& InFingerprint)
{
	FEFBCredential Cred;
	Cred.Kind = EEFBCredentialKind::PlayGamesAuthCode;
	Cred.ProviderId = TEXT("playgames.google.com");
	Cred.Token = InServerAuthCode;
	Cred.AccountFingerprint = InFingerprint;
	return Cred;
}

FEFBServerClock::FEFBServerClock(TSharedPtr<IEFBClock> InClock)
	: Clock(InClock.IsValid() ? InClock.ToSharedRef() : GetDefaultClock())
{
}

double FEFBServerClock::NowMonotonicSeconds() const
{
	return Clock->NowMonotonicSeconds();
}

FDateTime FEFBServerClock::NowLocalUtc() const
{
	return Clock->NowUtc();
}

FDateTime FEFBServerClock::NowServerUtc() const
{
	return Clock->NowUtc() + FTimespan::FromSeconds(OffsetSeconds.load(std::memory_order_acquire));
}

int64 FEFBServerClock::NowServerUnixSeconds() const
{
	return FEFBTimestamp::FromDateTime(NowServerUtc()).Seconds;
}

bool FEFBServerClock::UpdateFromHttpDateHeader(const FString& DateHeader)
{
	FDateTime ServerUtc;
	if (!ParseHttpDate(DateHeader, ServerUtc))
	{
		return false;
	}
	const FDateTime LocalUtc = Clock->NowUtc();
	OffsetSeconds.store((ServerUtc - LocalUtc).GetTotalSeconds(), std::memory_order_release);
	bHasEstimate.store(true, std::memory_order_release);
	return true;
}

void FEFBServerClock::UpdateOffsetMilliseconds(int64 InOffsetMs)
{
	OffsetSeconds.store(static_cast<double>(InOffsetMs) / 1000.0, std::memory_order_release);
	bHasEstimate.store(true, std::memory_order_release);
}

bool FEFBServerClock::ParseHttpDate(const FString& DateHeader, FDateTime& OutUtc)
{
	// IMF-fixdate: "Wed, 21 Oct 2015 07:28:00 GMT"
	FString Work = DateHeader.TrimStartAndEnd();
	int32 CommaIdx = INDEX_NONE;
	if (Work.FindChar(TEXT(','), CommaIdx))
	{
		Work.RightChopInline(CommaIdx + 1);
		Work.TrimStartInline();
	}

	TArray<FString> Parts;
	Work.ParseIntoArrayWS(Parts);
	if (Parts.Num() != 5)
	{
		return false;
	}

	if (!Parts[4].Equals(TEXT("GMT"), ESearchCase::IgnoreCase) && !Parts[4].Equals(TEXT("UTC"), ESearchCase::IgnoreCase))
	{
		return false;
	}

	auto ParseStrictUnsignedInt = [](const FString& Str, int32 MinLen, int32 MaxLen, int32& OutVal) -> bool
	{
		if (Str.Len() < MinLen || Str.Len() > MaxLen)
		{
			return false;
		}
		int32 Val = 0;
		for (const TCHAR Ch : Str)
		{
			if (!FChar::IsDigit(Ch))
			{
				return false;
			}
			Val = Val * 10 + (Ch - TEXT('0'));
		}
		OutVal = Val;
		return true;
	};

	int32 Day = 0, Year = 0;
	const int32 Month = EFBTypesPrivate::ParseMonthName(Parts[1]);
	if (Month == 0
		|| !ParseStrictUnsignedInt(Parts[0], 1, 2, Day)
		|| !ParseStrictUnsignedInt(Parts[2], 4, 4, Year))
	{
		return false;
	}

	TArray<FString> TimeParts;
	Parts[3].ParseIntoArray(TimeParts, TEXT(":"), false);
	if (TimeParts.Num() != 3)
	{
		return false;
	}

	int32 Hour = 0, Minute = 0, Second = 0;
	if (!ParseStrictUnsignedInt(TimeParts[0], 2, 2, Hour)
		|| !ParseStrictUnsignedInt(TimeParts[1], 2, 2, Minute)
		|| !ParseStrictUnsignedInt(TimeParts[2], 2, 2, Second))
	{
		return false;
	}
	if (!FDateTime::Validate(Year, Month, Day, Hour, Minute, Second, 0))
	{
		return false;
	}

	OutUtc = FDateTime(Year, Month, Day, Hour, Minute, Second);
	return true;
}

TSharedRef<IEFBClock> FEFBServerClock::GetDefaultClock()
{
	static TSharedRef<IEFBClock> DefaultClock = MakeShared<EFBTypesPrivate::FSystemClock>();
	return DefaultClock;
}

const TCHAR* EFBTypes::ServiceToString(EEFBService Service)
{
	switch (Service)
	{
	case EEFBService::App:           return TEXT("App");
	case EEFBService::Auth:          return TEXT("Auth");
	case EEFBService::Firestore:     return TEXT("Firestore");
	case EEFBService::Database:      return TEXT("Database");
	case EEFBService::Storage:       return TEXT("Storage");
	case EEFBService::Functions:     return TEXT("Functions");
	case EEFBService::RemoteConfig:  return TEXT("RemoteConfig");
	case EEFBService::AppCheck:      return TEXT("AppCheck");
	case EEFBService::Analytics:     return TEXT("Analytics");
	case EEFBService::Messaging:     return TEXT("Messaging");
	case EEFBService::Installations: return TEXT("Installations");
	case EEFBService::Crashlytics:   return TEXT("Crashlytics");
	case EEFBService::Admin:         return TEXT("Admin");
	default:                         return TEXT("Unknown");
	}
}

const TCHAR* EFBTypes::ActiveBackendToString(EEFBActiveBackend Backend)
{
	switch (Backend)
	{
	case EEFBActiveBackend::Native: return TEXT("Native");
	case EEFBActiveBackend::Rest:   return TEXT("Rest");
	case EEFBActiveBackend::Fake:   return TEXT("Fake");
	default:                        return TEXT("None");
	}
}

const TCHAR* EFBTypes::BackendModeToString(EEFBBackendMode Mode)
{
	switch (Mode)
	{
	case EEFBBackendMode::Native: return TEXT("Native");
	case EEFBBackendMode::Rest:   return TEXT("Rest");
	default:                      return TEXT("Auto");
	}
}
