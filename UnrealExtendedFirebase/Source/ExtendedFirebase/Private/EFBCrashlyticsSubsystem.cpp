// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBCrashlyticsSubsystem.h"

#include "Core/EFBCrashlyticsBridge.h"
#include "EFBAppSubsystem.h"
#include "EFBLog.h"
#include "GenericPlatform/GenericPlatformCrashContext.h"
#include "Subsystems/EFSubsystems.h"

#if (PLATFORM_ANDROID || PLATFORM_IOS) && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_CRASHLYTICS
TSharedPtr<IEFBCrashlyticsBridge> EFBCreateMobileCrashlyticsBridge();
#endif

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
	if (auto* App = GetAppSubsystem())
	{
		SignOutHandle = App->OnBeforeSignOut.AddUObject(this, &UEFBCrashlyticsSubsystem::HandleSignOut);
		App->OnAppReady.AddWeakLambda(this, [this]()
		{
			if (CollectionOverride.IsSet() && !Bridge) GetBridge();
		});
	}
}

void UEFBCrashlyticsSubsystem::Deinitialize()
{
	if (auto* App = GetAppSubsystem())
	{
		App->OnAppReady.RemoveAll(this);
		App->OnBeforeSignOut.Remove(SignOutHandle);
	}
	ClearContext();
	Bridge.Reset();
	CollectionOverride.Reset();
	Super::Deinitialize();
}

TSharedPtr<IEFBCrashlyticsBridge> UEFBCrashlyticsSubsystem::GetBridge() const
{
	if (!IsInGameThread() || !ServiceCore || !ServiceCore->IsAlive()) return nullptr;
#if (PLATFORM_ANDROID || PLATFORM_IOS) && WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_CRASHLYTICS
	if (!Bridge)
	{
		const auto* App = GetAppSubsystem();
		if (!App || !App->IsReady() || App->GetActiveBackend() != EEFBActiveBackend::Native || App->GetAppName() != TEXT("[DEFAULT]"))
		{
			return nullptr;
		}
		auto Candidate = EFBCreateMobileCrashlyticsBridge();
		if (!Candidate || !Candidate->IsAvailable()) return nullptr;
		Bridge = MoveTemp(Candidate);
		if (CollectionOverride.IsSet()) Bridge->SetCollectionEnabled(CollectionOverride.GetValue());
	}
#endif
	return Bridge;
}

#if WITH_DEV_AUTOMATION_TESTS
void UEFBCrashlyticsSubsystem::SetBridgeForTesting(TSharedPtr<IEFBCrashlyticsBridge> InBridge)
{
	ClearContext();
	Bridge = MoveTemp(InBridge);
	CollectionOverride.Reset();
}
#endif

bool UEFBCrashlyticsSubsystem::IsCrashReportingAvailable() const
{
	auto Native = GetBridge();
	return Native && Native->IsAvailable();
}

bool UEFBCrashlyticsSubsystem::IsCrashlyticsCollectionEnabled() const
{
	if (!IsInGameThread() || !ServiceCore || !ServiceCore->IsAlive()) return false;
	if (auto Native = GetBridge())
	{
		return CollectionOverride.IsSet() ? CollectionOverride.GetValue() : Native->IsCollectionEnabled();
	}
#if PLATFORM_ANDROID || PLATFORM_IOS
	return false;
#else
	return CollectionOverride.Get(true);
#endif
}

void UEFBCrashlyticsSubsystem::Log(const FString& Message)
{
	if (Message.IsEmpty() || !IsCrashlyticsCollectionEnabled()) return;
	if (auto Native = GetBridge())
	{
		// The SDK keeps the rolling 64 KiB log. Avoid retaining another copy of user data here.
		Native->Log(EFBCrashlyticsPrivate::TruncateUtf8Bytes(EFBLog::SanitizeForLog(Message), MaxLogBytes));
	}
}

void UEFBCrashlyticsSubsystem::SetCustomKey(const FString& Key, const FString& Value)
{
	if (Key.IsEmpty() || !IsCrashlyticsCollectionEnabled()) return;
	const FString SafeKey = EFBCrashlyticsPrivate::TruncateUtf8Bytes(EFBLog::SanitizeForLog(Key), MaxCustomValueBytes);
	if (SafeKey.IsEmpty() || (!RecordedCustomKeys.Contains(SafeKey) && RecordedCustomKeys.Num() >= MaxCustomKeys)) return;
	const FString Trimmed = EFBCrashlyticsPrivate::TruncateUtf8Bytes(EFBLog::SanitizeForLog(Value), MaxCustomValueBytes);
	RecordedCustomKeys.Add(SafeKey);
	if (auto Native = GetBridge())
	{
		Native->SetCustomKey(SafeKey, Trimmed);
	}
	else
	{
		RecordedGameData.Add(SafeKey, Trimmed);
		FGenericCrashContext::SetGameData(TEXT("Firebase.") + SafeKey, Trimmed);
	}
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
	if (!IsCrashlyticsCollectionEnabled()) return;
	const FString Trimmed = EFBCrashlyticsPrivate::TruncateUtf8Bytes(EFBLog::SanitizeForLog(UserId), MaxCustomValueBytes);
	if (auto Native = GetBridge())
	{
		Native->SetUserId(Trimmed);
		bHasNativeUserId = !Trimmed.IsEmpty();
	}
	else
	{
		RecordedUserId = Trimmed;
		RecordedGameData.Add(TEXT("UserId"), Trimmed);
		FGenericCrashContext::SetGameData(TEXT("Firebase.UserId"), Trimmed);
	}
}

void UEFBCrashlyticsSubsystem::RecordException(const FString& Name, const FString& Reason, const TArray<FString>& StackFrames)
{
	if (Name.IsEmpty() || !IsCrashlyticsCollectionEnabled()) return;
	if (auto Native = GetBridge())
	{
		auto Clean = [](const FString& Text)
		{
			return EFBCrashlyticsPrivate::TruncateUtf8Bytes(EFBLog::SanitizeForLog(Text), MaxCustomValueBytes);
		};
		TArray<FString> Frames;
		int32 RemainingBytes = MaxLogBytes;
		for (const FString& Frame : StackFrames)
		{
			if (Frames.Num() == 256 || RemainingBytes <= 0) break;
			FString Trimmed = EFBCrashlyticsPrivate::TruncateUtf8Bytes(Clean(Frame), RemainingBytes);
			if (Trimmed.IsEmpty()) continue;
			RemainingBytes -= FTCHARToUTF8(*Trimmed).Length();
			Frames.Add(MoveTemp(Trimmed));
		}
		// The mobile SDK retains the most recent eight non-fatals, so forward newer events too.
		Native->RecordException(Clean(Name), Clean(Reason), Frames);
	}
}

void UEFBCrashlyticsSubsystem::HandleSignOut(bool)
{
	ClearContext();
}

void UEFBCrashlyticsSubsystem::ClearContext()
{
	if (Bridge)
	{
		if (bHasNativeUserId) Bridge->SetUserId(FString());
		for (const auto& Key : RecordedCustomKeys) Bridge->SetCustomKey(Key, FString());
	}
	for (const auto& Pair : RecordedGameData) FGenericCrashContext::SetGameData(TEXT("Firebase.") + Pair.Key, FString());
	RecordedCustomKeys.Reset();
	RecordedUserId.Reset();
	bHasNativeUserId = false;
	RecordedGameData.Reset();
}

void UEFBCrashlyticsSubsystem::SetCrashlyticsCollectionEnabled(bool bEnabled)
{
	if (!IsInGameThread() || !ServiceCore || !ServiceCore->IsAlive()) return;
	if (!bEnabled) ClearContext();
	// Store the latest choice before lazy initialization can apply a pending override.
	CollectionOverride = bEnabled;
	if (Bridge)
	{
		Bridge->SetCollectionEnabled(bEnabled);
	}
	else
	{
		GetBridge();
	}
}

bool UEFBCrashlyticsSubsystem::DidCrashOnPreviousExecution() const
{
	auto Native = GetBridge();
	return Native && Native->DidCrashOnPreviousExecution();
}

void UEFBCrashlyticsSubsystem::SendUnsentReports()
{
	if (auto Native = GetBridge()) Native->SendUnsentReports();
}

void UEFBCrashlyticsSubsystem::DeleteUnsentReports()
{
	if (auto Native = GetBridge()) Native->DeleteUnsentReports();
}
