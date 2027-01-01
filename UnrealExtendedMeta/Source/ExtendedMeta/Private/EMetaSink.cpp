// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaSink.h"
#include "EFFoundationVersion.h"
#include "Analytics/EFAnalyticsSettings.h"

FEMetaSink::FEMetaSink(UEFAnalyticsSubsystem& Source, TSharedRef<IEMetaBridge> InBridge, bool bInTrackingRequired)
    : Analytics(&Source), Bridge(InBridge), Session(Source.GetSessionId()), bTrackingRequired(bInTrackingRequired)
{
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
    Window.Open(Source.GetLastSequence());
#else
    const auto& Recent = Source.GetRecentEvents();
    Window.Open(Recent.IsEmpty() ? 0 : Recent.Last().Sequence);
#endif
}

bool FEMetaSink::Active() const
{
    return Window.Active && Analytics.IsValid() && Analytics->GetConsent() == EEFAnalyticsConsent::Granted
        && Analytics->IsCollecting()
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        && !Analytics->IsInvalidatingCapture()
#endif
        && (!bTrackingRequired || Bridge->TrackingPermitted())
        && !UEFAnalyticsSettings::Get()->DisabledSinks.Contains(GetSinkName());
}

bool FEMetaSink::Map(const FEFAnalyticsEvent& Event, FName& Operation, FEMetaArgs& Args)
{
    // Event attributes include global fields and forwarded message payloads. Never copy wholesale.
    auto Field = [&Event](const TCHAR* Key) { return Event.Attributes.FindRef(Key); };
    auto Safe = [](const FString& Value)
    {
        return Value.Len() <= 64 && Value.Len() == FCString::Strlen(*Value) && EMetaPolicy::Identifier(TCHAR_TO_UTF8(*Value));
    };
    using EEvent = EMetaPolicy::EEvent;
    if (Event.Name.Len() != FCString::Strlen(*Event.Name)) return false;
    const EEvent Type = EMetaPolicy::EventType(TCHAR_TO_UTF8(*Event.Name));
    if (Type == EEvent::Reject) return false;
    Operation = TEXT("Mobile.Event");
    const FString Key = Field(TEXT("event_id"));
    if (!Key.IsEmpty())
    {
        if (!Safe(Key)) return false;
        Args.Add(TEXT("EventId"), Key);
    }
    if (Type == EEvent::Tutorial)
    {
        const FString Tutorial = Field(TEXT("tutorial_id"));
        if (!Safe(Tutorial)) return false;
        Args.Add(TEXT("Name"), TEXT("fb_mobile_tutorial_completion"));
        Args.Add(TEXT("Success"), TEXT("1"));
        Args.Add(TEXT("ContentID"), Tutorial);
    }
    else if (Type == EEvent::Level || Type == EEvent::LevelEnd)
    {
        const FString Level = Field(TEXT("level"));
        if (!Safe(Level)) return false;
        Args.Add(TEXT("Level"), Level);
        if (Type == EEvent::LevelEnd)
        {
            const FString Difficulty = Field(TEXT("difficulty"));
            const FString Success = Field(TEXT("success"));
            if (!Safe(Difficulty) || Success.Len() != 1 || !(Success == TEXT("1") || Success == TEXT("0"))) return false;
            Args.Add(TEXT("Name"), TEXT("fb_mobile_level_end"));
            Args.Add(TEXT("Difficulty"), Difficulty);
            Args.Add(TEXT("Success"), Success);
        }
        else Args.Add(TEXT("Name"), TEXT("fb_mobile_level_achieved"));
    }
    else if (Type == EEvent::Registration)
    {
        const FString Method = Field(TEXT("method"));
        if (!Safe(Method) || (!Method.Equals(TEXT("email"), ESearchCase::CaseSensitive)
            && !Method.Equals(TEXT("social"), ESearchCase::CaseSensitive)
            && !Method.Equals(TEXT("guest"), ESearchCase::CaseSensitive))) return false;
        Args.Add(TEXT("Name"), TEXT("fb_mobile_complete_registration"));
        Args.Add(TEXT("RegistrationMethod"), Method);
    }
    else if (Type == EEvent::Subscription)
    {
        if (Key.IsEmpty()) return false;
        Args.Add(TEXT("Name"), TEXT("Subscribe"));
    }
    else if (Type == EEvent::Purchase)
    {
        const FString Amount = Field(TEXT("amount")), Currency = Field(TEXT("currency"));
        if (Key.IsEmpty() || Amount.Len() > 17 || Amount.Len() != FCString::Strlen(*Amount) || Currency.Len() != 3
            || !EMetaPolicy::Amount(TCHAR_TO_UTF8(*Amount)) || !EMetaPolicy::Currency(TCHAR_TO_UTF8(*Currency))) return false;
        Args.Add(TEXT("Amount"), Amount);
        Args.Add(TEXT("Currency"), Currency);
        Operation = TEXT("Mobile.Purchase");
    }
    else return false;
    if (Type == EEvent::Purchase || Type == EEvent::Subscription)
    {
        // Fail closed if an untrusted source floods the session. The backend owns durable idempotency.
        if (Purchases.Contains(Key) || Purchases.Num() >= 4096) return false;
        Purchases.Add(Key);
    }
    return true;
}

void FEMetaSink::SendEvents(const TArray<FEFAnalyticsEvent>& Events)
{
    for (const auto& Event : Events)
    {
        FName Operation;
        FEMetaArgs Args;
        if (!Active() || !Window.Accept(Event.SessionId == Session, Event.Sequence)
            || !Map(Event, Operation, Args) || !Bridge->Supports(Operation))
        {
            ++Dropped;
            continue;
        }
        ++Submitted;
        Bridge->Execute(FGuid::NewGuid(), Operation, Args, [](FEMetaReply){});
    }
}

void FEMetaSink::Flush(bool)
{
    if (Active()) Bridge->Flush();
}

void FEMetaSink::DiscardPending()
{
    if (!Window.Active) return;
    Window.Close();
    Purchases.Reset();
    Bridge->SetMeasurementAllowed(false, bTrackingRequired);
    Bridge->DiscardPending();
}

FString FEMetaSink::DescribeStatus() const
{
    return FString::Printf(TEXT("%lld submitted, %lld filtered"), Submitted, Dropped);
}
