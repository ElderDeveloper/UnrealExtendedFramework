// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioSubsystem.h"

#include "Analytics/EFAnalyticsSubsystem.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"

namespace EAStudio
{
    constexpr int32 MaxOpenAttempts = 128;
    constexpr int64 MaxMeasurement = 1000000000000LL;

    static bool IsLabel(const FString& Label)
    {
        if (Label.IsEmpty() || Label.Len() > 64 || Label.EndsWith(TEXT(".")) || Label.Contains(TEXT(".."))) return false;
        for (const TCHAR C : Label)
        {
            if (!((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') ||
                (C >= '0' && C <= '9') || C == '_' || C == '-' || C == '.')) return false;
        }
        return true;
    }
}

void UEAStudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Collection.InitializeDependency<UEFAnalyticsSubsystem>();
    Stream = GetGameInstance()->GetSubsystem<UEFAnalyticsSubsystem>();
    if (Stream.IsValid()) Stream->OnConsentChanged.AddDynamic(this, &UEAStudioSubsystem::OnConsentChanged);
    InitializeRecording();
}

void UEAStudioSubsystem::Deinitialize()
{
    Scope.Invalidate();
    Attempts.Reset();
    DeinitializeRecording();
    if (Stream.IsValid()) Stream->OnConsentChanged.RemoveDynamic(this, &UEAStudioSubsystem::OnConsentChanged);
    Stream.Reset();
    Super::Deinitialize();
}

void UEAStudioSubsystem::OnConsentChanged(EEFAnalyticsConsent Consent)
{
    if (Consent != EEFAnalyticsConsent::Granted) EndInstrumentation();
}

bool UEAStudioSubsystem::CanSubmit() const
{
    return Stream.IsValid() && Stream->IsCollecting() && Stream->GetConsent() == EEFAnalyticsConsent::Granted;
}

bool UEAStudioSubsystem::BeginInstrumentation()
{
    if (!IsInGameThread() || bForwarding) return false;
    Scope.Invalidate();
    Attempts.Reset();
    if (!CanSubmit()) return false;
    Scope = FGuid::NewGuid();
    return Scope.IsValid();
}

void UEAStudioSubsystem::EndInstrumentation()
{
    if (!IsInGameThread()) return;
    Scope.Invalidate();
    Attempts.Reset();
    RevokeLocalRecording();
}

bool UEAStudioSubsystem::RequireScope()
{
    if (!IsInGameThread() || bForwarding || !Scope.IsValid()) return false;
    if (CanSubmit()) return true;
    EndInstrumentation();
    return false;
}

void UEAStudioSubsystem::Submit(const TCHAR* Name, const TMap<FString, FString>& Fields)
{
    // Foundation can synchronously call listeners. They can revoke, but cannot recursively emit.
    TGuardValue<bool> Forwarding(bForwarding, true);
    Stream->RecordEvent(Name, Fields);
}

FEAStudioAttempt UEAStudioSubsystem::StartAttempt(const FString& Level)
{
    if (!RequireScope() || !EAStudio::IsLabel(Level) || Attempts.Num() >= EAStudio::MaxOpenAttempts) return {};
    FEAStudioAttempt Attempt;
    Attempt.Scope = Scope;
    Attempt.Key = FGuid::NewGuid();
    Attempts.Add(Attempt.Key, FOpenAttempt{Level, FPlatformTime::Seconds()});
    Submit(TEXT("level_started"), {{TEXT("level"), Level}, {TEXT("attempt_id"), Attempt.Key.ToString(EGuidFormats::Digits)}});
    return IsAttemptActive(Attempt) ? Attempt : FEAStudioAttempt{};
}

bool UEAStudioSubsystem::IsAttemptActive(const FEAStudioAttempt& Attempt) const
{
    return IsInGameThread() && Scope.IsValid() && Attempt.Scope == Scope && Attempts.Contains(Attempt.Key) && CanSubmit();
}

bool UEAStudioSubsystem::AbandonAttempt(const FEAStudioAttempt& Attempt)
{
    return RequireScope() && Attempt.Scope == Scope && Attempts.Remove(Attempt.Key) != 0;
}

bool UEAStudioSubsystem::CompleteAttempt(const FEAStudioAttempt& Attempt, int32 Score)
{
    return Finish(Attempt, Score, nullptr);
}

bool UEAStudioSubsystem::FailAttempt(const FEAStudioAttempt& Attempt, const FString& Reason, int32 Score)
{
    return Finish(Attempt, Score, &Reason);
}

bool UEAStudioSubsystem::Finish(const FEAStudioAttempt& Attempt, int32 Score, const FString* FailureReason)
{
    if (!RequireScope() || Attempt.Scope != Scope || (FailureReason && !EAStudio::IsLabel(*FailureReason))) return false;
    FOpenAttempt State;
    if (!Attempts.RemoveAndCopyValue(Attempt.Key, State)) return false;
    const int64 ElapsedMs = FMath::RoundToInt64(FMath::Max(0.0, FPlatformTime::Seconds() - State.Started) * 1000.0);
    TMap<FString, FString> Fields = {{TEXT("level"), State.Level}, {TEXT("attempt_id"), Attempt.Key.ToString(EGuidFormats::Digits)},
        {TEXT("duration_ms"), LexToString(ElapsedMs)}, {TEXT("score"), LexToString(Score)}};
    if (FailureReason) Fields.Add(TEXT("reason"), *FailureReason);
    Submit(FailureReason ? TEXT("level_failed") : TEXT("level_completed"), Fields);
    return true;
}

bool UEAStudioSubsystem::RecordResourceSource(const FString& Currency, int64 Amount, const FString& Reason)
{
    return Resource(TEXT("resource_source"), Currency, Amount, Reason);
}

bool UEAStudioSubsystem::RecordResourceSink(const FString& Currency, int64 Amount, const FString& Reason)
{
    return Resource(TEXT("resource_sink"), Currency, Amount, Reason);
}

bool UEAStudioSubsystem::Resource(const TCHAR* Name, const FString& Currency, int64 Amount, const FString& Reason)
{
    if (!RequireScope() || Amount <= 0 || Amount > EAStudio::MaxMeasurement ||
        !EAStudio::IsLabel(Currency) || !EAStudio::IsLabel(Reason)) return false;
    Submit(Name, {{TEXT("currency"), Currency}, {TEXT("amount"), LexToString(Amount)},
        {TEXT("scale"), TEXT("0")}, {TEXT("reason"), Reason}});
    return true;
}

bool UEAStudioSubsystem::RecordDesignEvent(const FString& Category, const FString& Action, int64 Value, const FString& Unit)
{
    if (!RequireScope() || Value < -EAStudio::MaxMeasurement || Value > EAStudio::MaxMeasurement ||
        !EAStudio::IsLabel(Category) || !EAStudio::IsLabel(Action) || !EAStudio::IsLabel(Unit)) return false;
    Submit(TEXT("design_event"), {{TEXT("category"), Category}, {TEXT("action"), Action},
        {TEXT("value"), LexToString(Value)}, {TEXT("unit"), Unit}});
    return true;
}
