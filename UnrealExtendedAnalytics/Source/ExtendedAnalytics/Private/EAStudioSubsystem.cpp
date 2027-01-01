// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioSubsystem.h"

#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "EFFoundationVersion.h"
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

    static bool IsActionKey(const FString& Key)
    {
        if (Key.Len() > 145) return false;
        FString Kind, Rest, Subject, Detail;
        if (!Key.Split(TEXT("/"), &Kind, &Rest)) return false;
        if (Kind.Equals(TEXT("attempt"), ESearchCase::CaseSensitive)) return IsLabel(Rest);
        return (Kind.Equals(TEXT("resource_source"), ESearchCase::CaseSensitive) ||
                Kind.Equals(TEXT("resource_sink"), ESearchCase::CaseSensitive) ||
                Kind.Equals(TEXT("design_event"), ESearchCase::CaseSensitive)) &&
            Rest.Split(TEXT("/"), &Subject, &Detail) && IsLabel(Subject) && IsLabel(Detail);
    }

    static int32 FindAction(const TArray<FEAStudioActionMapping>& Rules, const FString& Key)
    {
        return Rules.IndexOfByPredicate([&Key](const FEAStudioActionMapping& Rule)
        {
            return Rule.ActionKey.Equals(Key, ESearchCase::CaseSensitive);
        });
    }
}

void UEAStudioSubsystem::InitializeActionOwners()
{
    // Resolve against the actual subscriptions. Edits to settings cannot transfer ownership mid-attempt.
    const auto& Rules = GetDefault<UEAStudioSettings>()->ActionOwners;
    ActionOwners.Reset();
    bInvalidActionKeys = Rules.Num() > 128;
    for (const auto& Rule : Rules)
    {
        if (bInvalidActionKeys || !EAStudio::IsActionKey(Rule.ActionKey))
        {
            bInvalidActionKeys = true;
            break;
        }
        const int32 Existing = EAStudio::FindAction(ActionOwners, Rule.ActionKey);
        if (Existing != INDEX_NONE)
        {
            ActionOwners[Existing].Owner = EEAStudioActionOwner::Conflict;
            continue;
        }
        auto& Resolved = ActionOwners.Add_GetRef(Rule);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
        const int32 Matches = Stream.IsValid() && Stream->IsMessageForwarded(Rule.MessageChannel) ? 1 : 0;
#else
        // Earlier Foundation versions install separate listeners for overlapping roots.
        int32 Matches = 0;
        for (const FGameplayTag& Root : UEFAnalyticsSettings::Get()->ForwardedMessageChannels)
            if (Root.IsValid() && Rule.MessageChannel.MatchesTag(Root)) ++Matches;
#endif
        // A missing binding or a second producer must never fall back to a helper.
        const int32 Required = Rule.Owner == EEAStudioActionOwner::ForwardedMessage ? 1 : 0;
        if (Matches != Required) Resolved.Owner = EEAStudioActionOwner::Conflict;
    }

    bOwnershipWarning = bInvalidActionKeys;
    if (bInvalidActionKeys)
    {
        OwnershipSummary = TEXT("Action ownership warning: invalid key or over 128 entries. All helpers blocked.");
        return;
    }
    int32 Messages = 0, External = 0, Conflicts = 0;
    for (const auto& Rule : ActionOwners)
    {
        if (Rule.Owner == EEAStudioActionOwner::ForwardedMessage) ++Messages;
        else if (Rule.Owner == EEAStudioActionOwner::External) ++External;
        else if (Rule.Owner != EEAStudioActionOwner::Helper) ++Conflicts;
    }
    bOwnershipWarning = Conflicts > 0;
    OwnershipSummary = FString::Printf(TEXT("Action owners: Helper by default, ForwardedMessage=%d External=%d Conflict=%d."),
        Messages, External, Conflicts);
    if (bOwnershipWarning)
        OwnershipSummary += TEXT(" Warning: check duplicate actions, forwarded channels and competing owners. Conflicting helpers blocked.");
}

EEAStudioActionOwner UEAStudioSubsystem::GetActionOwner(const FString& ActionKey) const
{
    if (!IsInGameThread() || bInvalidActionKeys || !EAStudio::IsActionKey(ActionKey)) return EEAStudioActionOwner::Conflict;
    const int32 Index = EAStudio::FindAction(ActionOwners, ActionKey);
    return Index == INDEX_NONE ? EEAStudioActionOwner::Helper : ActionOwners[Index].Owner;
}

bool UEAStudioSubsystem::OwnsAction(const TCHAR* Kind, const FString& Subject, const FString* Detail) const
{
    if (bInvalidActionKeys) return false;
    if (ActionOwners.IsEmpty()) return true;
    FString Key = FString(Kind) + TEXT("/") + Subject;
    if (Detail) Key += TEXT("/") + *Detail;
    const int32 Index = EAStudio::FindAction(ActionOwners, Key);
    return Index == INDEX_NONE || ActionOwners[Index].Owner == EEAStudioActionOwner::Helper;
}

void UEAStudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Collection.InitializeDependency<UEFAnalyticsSubsystem>();
    Stream = GetGameInstance()->GetSubsystem<UEFAnalyticsSubsystem>();
    if (Stream.IsValid())
    {
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        CaptureInvalidatedHandle = Stream->OnCaptureInvalidated.AddUObject(this, &UEAStudioSubsystem::EndInstrumentation);
#else
        Stream->OnConsentChanged.AddDynamic(this, &UEAStudioSubsystem::OnConsentChanged);
#endif
    }
    InitializeActionOwners();
    InitializeRecording();
}

void UEAStudioSubsystem::Deinitialize()
{
    Scope.Invalidate();
    Attempts.Reset();
    DeinitializeRecording();
    if (Stream.IsValid())
    {
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        Stream->OnCaptureInvalidated.Remove(CaptureInvalidatedHandle);
        CaptureInvalidatedHandle.Reset();
#else
        Stream->OnConsentChanged.RemoveDynamic(this, &UEAStudioSubsystem::OnConsentChanged);
#endif
    }
    Stream.Reset();
    Super::Deinitialize();
}

void UEAStudioSubsystem::OnConsentChanged(EEFAnalyticsConsent Consent)
{
    if (Consent != EEFAnalyticsConsent::Granted) EndInstrumentation();
}

bool UEAStudioSubsystem::CanSubmit() const
{
    if (!Stream.IsValid() || !Stream->IsCollecting() || Stream->GetConsent() != EEFAnalyticsConsent::Granted) return false;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
    // Do not let another listener submit or re-grant before our own callback has run.
    if (Stream->IsInvalidatingCapture()) return false;
#endif
    return true;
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
    if (!RequireScope() || !EAStudio::IsLabel(Level) || Attempts.Num() >= EAStudio::MaxOpenAttempts ||
        !OwnsAction(TEXT("attempt"), Level)) return {};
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
        !EAStudio::IsLabel(Currency) || !EAStudio::IsLabel(Reason) || !OwnsAction(Name, Currency, &Reason)) return false;
    Submit(Name, {{TEXT("currency"), Currency}, {TEXT("amount"), LexToString(Amount)},
        {TEXT("scale"), TEXT("0")}, {TEXT("reason"), Reason}});
    return true;
}

bool UEAStudioSubsystem::RecordDesignEvent(const FString& Category, const FString& Action, int64 Value, const FString& Unit)
{
    if (!RequireScope() || Value < -EAStudio::MaxMeasurement || Value > EAStudio::MaxMeasurement ||
        !EAStudio::IsLabel(Category) || !EAStudio::IsLabel(Action) || !EAStudio::IsLabel(Unit) ||
        !OwnsAction(TEXT("design_event"), Category, &Action)) return false;
    Submit(TEXT("design_event"), {{TEXT("category"), Category}, {TEXT("action"), Action},
        {TEXT("value"), LexToString(Value)}, {TEXT("unit"), Unit}});
    return true;
}
