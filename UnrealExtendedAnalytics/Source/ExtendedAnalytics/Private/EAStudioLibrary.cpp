// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioLibrary.h"
#include "Subsystems/EFSubsystems.h"

namespace EAStudio
{
    static UEAStudioSubsystem* Get(const UObject* Context)
    {
        return IsInGameThread() ? EF::GetGameInstanceSubsystem<UEAStudioSubsystem>(Context) : nullptr;
    }
}

bool UEAStudioLibrary::BeginInstrumentation(const UObject* WorldContextObject)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->BeginInstrumentation();
}

void UEAStudioLibrary::EndInstrumentation(const UObject* WorldContextObject)
{
    if (auto* Studio = EAStudio::Get(WorldContextObject)) Studio->EndInstrumentation();
}

FEAStudioAttempt UEAStudioLibrary::StartAttempt(const UObject* WorldContextObject, const FString& Level)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio ? Studio->StartAttempt(Level) : FEAStudioAttempt{};
}

bool UEAStudioLibrary::IsAttemptActive(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->IsAttemptActive(Attempt);
}

bool UEAStudioLibrary::CompleteAttempt(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt, int32 Score)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->CompleteAttempt(Attempt, Score);
}

bool UEAStudioLibrary::FailAttempt(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt, const FString& Reason, int32 Score)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->FailAttempt(Attempt, Reason, Score);
}

bool UEAStudioLibrary::AbandonAttempt(const UObject* WorldContextObject, const FEAStudioAttempt& Attempt)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->AbandonAttempt(Attempt);
}

bool UEAStudioLibrary::RecordResourceSource(const UObject* WorldContextObject, const FString& Currency, int64 Amount, const FString& Reason)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->RecordResourceSource(Currency, Amount, Reason);
}

bool UEAStudioLibrary::RecordResourceSink(const UObject* WorldContextObject, const FString& Currency, int64 Amount, const FString& Reason)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->RecordResourceSink(Currency, Amount, Reason);
}

bool UEAStudioLibrary::RecordDesignEvent(const UObject* WorldContextObject, const FString& Category, const FString& Action, int64 Value, const FString& Unit)
{
    auto* Studio = EAStudio::Get(WorldContextObject);
    return Studio && Studio->RecordDesignEvent(Category, Action, Value, Unit);
}
