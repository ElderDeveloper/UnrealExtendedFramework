// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBCrashlyticsSubsystem.h"

#include "EFBAppSubsystem.h"
#include "GenericPlatform/GenericPlatformCrashContext.h"
#include "Subsystems/EFSubsystems.h"

namespace EFBCrashlyticsPrivate
{
	FString TruncateUtf8Bytes(const FString& In, int32 MaxBytes)
	{
		if (In.IsEmpty() || MaxBytes <= 0)
		{
			return FString();
		}
		if (FTCHARToUTF8(*In).Length() <= MaxBytes)
		{
			return In;
		}
		FString Out;
		Out.Reserve(FMath::Min(In.Len(), MaxBytes));
		int32 BytesUsed = 0;
		const int32 Len = In.Len();
		for (int32 i = 0; i < Len; )
		{
			int32 Step = 1;
			uint32 CodePoint = static_cast<uint32>(In[i]);
			if (CodePoint >= 0xD800 && CodePoint <= 0xDBFF && (i + 1) < Len)
			{
				const uint32 Low = static_cast<uint32>(In[i + 1]);
				if (Low >= 0xDC00 && Low <= 0xDFFF)
				{
					CodePoint = 0x10000 + (((CodePoint - 0xD800) << 10) | (Low - 0xDC00));
					Step = 2;
				}
			}
			const int32 CharBytes = (CodePoint <= 0x7F) ? 1 : (CodePoint <= 0x7FF) ? 2 : (CodePoint <= 0xFFFF) ? 3 : 4;
			if (BytesUsed + CharBytes > MaxBytes)
			{
				break;
			}
			for (int32 k = 0; k < Step; ++k)
			{
				Out.AppendChar(In[i + k]);
			}
			BytesUsed += CharBytes;
			i += Step;
		}
		return Out;
	}
}

UEFBCrashlyticsSubsystem* UEFBCrashlyticsSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBCrashlyticsSubsystem>(WorldContextObject);
}

void UEFBCrashlyticsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
}

void UEFBCrashlyticsSubsystem::Deinitialize()
{
	RecordedCustomKeys.Reset();
	RecordedUserId.Reset();
	RecordedGameData.Reset();
	SessionLogs.Reset();
	TotalLogBytes = 0;
	RecordedExceptions = 0;
	Super::Deinitialize();
}

bool UEFBCrashlyticsSubsystem::IsCrashReportingAvailable() const
{
#if (PLATFORM_ANDROID || PLATFORM_IOS) && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_CRASHLYTICS
	return true;
#else
	return false;
#endif
}

void UEFBCrashlyticsSubsystem::Log(const FString& Message)
{
	if (!ensureMsgf(IsInGameThread(), TEXT("UEFBCrashlyticsSubsystem::Log must be called on the game thread.")))
	{
		return;
	}
	if (!bCollectionEnabled || Message.IsEmpty())
	{
		return;
	}

	const int32 Bytes = FTCHARToUTF8(*Message).Length();
	SessionLogs.Add(Message);
	TotalLogBytes += Bytes;
	while (TotalLogBytes > MaxLogBytes && SessionLogs.Num() > 0)
	{
		TotalLogBytes -= FTCHARToUTF8(*SessionLogs[0]).Length();
		SessionLogs.RemoveAt(0);
	}
}

void UEFBCrashlyticsSubsystem::SetCustomKey(const FString& Key, const FString& Value)
{
	if (!ensureMsgf(IsInGameThread(), TEXT("UEFBCrashlyticsSubsystem::SetCustomKey must be called on the game thread.")))
	{
		return;
	}
	if (!bCollectionEnabled || Key.IsEmpty())
	{
		return;
	}

	if (!RecordedCustomKeys.Contains(Key) && RecordedCustomKeys.Num() >= MaxCustomKeys)
	{
		return;
	}

	const FString Trimmed = EFBCrashlyticsPrivate::TruncateUtf8Bytes(Value, MaxCustomValueBytes);
	RecordedCustomKeys.Add(Key, Trimmed);
	RecordedGameData.Add(Key, Trimmed);

	// On desktop and Linux, mirror into Unreal's crash context so engine crash reports carry the same keys (§8.11).
	FGenericCrashContext::SetGameData(FString::Printf(TEXT("Firebase.%s"), *Key), Trimmed);
}

void UEFBCrashlyticsSubsystem::SetCustomKeyInt(const FString& Key, int64 Value)
{
	SetCustomKey(Key, LexToString(Value));
}

void UEFBCrashlyticsSubsystem::SetCustomKeyFloat(const FString& Key, double Value)
{
	SetCustomKey(Key, FString::SanitizeFloat(Value));
}

void UEFBCrashlyticsSubsystem::SetCustomKeyBool(const FString& Key, bool Value)
{
	SetCustomKey(Key, Value ? TEXT("true") : TEXT("false"));
}

void UEFBCrashlyticsSubsystem::SetUserId(const FString& UserId)
{
	if (!ensureMsgf(IsInGameThread(), TEXT("UEFBCrashlyticsSubsystem::SetUserId must be called on the game thread.")))
	{
		return;
	}
	if (!bCollectionEnabled)
	{
		return;
	}
	const FString Trimmed = EFBCrashlyticsPrivate::TruncateUtf8Bytes(UserId, MaxCustomValueBytes);
	// Stored separately from RecordedCustomKeys so SetUserId never fails or consumes one of the 64 custom-key slots.
	RecordedUserId = Trimmed;
	RecordedGameData.Add(TEXT("UserId"), Trimmed);
	FGenericCrashContext::SetGameData(TEXT("Firebase.UserId"), Trimmed);
}

void UEFBCrashlyticsSubsystem::RecordException(const FString& Name, const FString& Reason, const TArray<FString>& StackFrames)
{
	(void)Name;
	(void)Reason;
	(void)StackFrames;
	if (!ensureMsgf(IsInGameThread(), TEXT("UEFBCrashlyticsSubsystem::RecordException must be called on the game thread.")))
	{
		return;
	}
	if (!bCollectionEnabled)
	{
		return;
	}
	if (RecordedExceptions < MaxExceptionsPerSession)
	{
		++RecordedExceptions;
	}
}

void UEFBCrashlyticsSubsystem::SetCrashlyticsCollectionEnabled(bool bEnabled)
{
	bCollectionEnabled = bEnabled;
}

void UEFBCrashlyticsSubsystem::SendUnsentReports()
{
	// No-op on desktop; mobile native bridge sends unsent Crashlytics reports (§8.11).
}

void UEFBCrashlyticsSubsystem::DeleteUnsentReports()
{
	// No-op on desktop; mobile native bridge clears unsent Crashlytics reports (§8.11).
}
