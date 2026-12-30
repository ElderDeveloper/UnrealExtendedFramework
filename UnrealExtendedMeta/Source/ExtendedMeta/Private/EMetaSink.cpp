// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaSink.h"
#include "Analytics/EFAnalyticsSettings.h"

FEMetaSink::FEMetaSink(UEFAnalyticsSubsystem& Source, TSharedRef<IEMetaBridge> InBridge, bool bInTrackingRequired)
    : Analytics(&Source), Bridge(InBridge), Session(Source.GetSessionId()), bTrackingRequired(bInTrackingRequired)
{
    const auto& Recent = Source.GetRecentEvents();
    Window.Open(Recent.IsEmpty() ? 0 : Recent.Last().Sequence);
}

bool FEMetaSink::Active() const
{
    return Window.Active && Analytics.IsValid() && Analytics->GetConsent() == EEFAnalyticsConsent::Granted
        && Analytics->IsCollecting()
        && (!bTrackingRequired || Bridge->TrackingPermitted())
        && !UEFAnalyticsSettings::Get()->DisabledSinks.Contains(GetSinkName());
}

bool FEMetaSink::Map(const FEFAnalyticsEvent& Event, FName& Operation, FEMetaArgs& Args)
{
    // Event attributes include global fields and forwarded message payloads. Never copy wholesale.
    auto Field = [&Event](const TCHAR* Key) { return Event.Attributes.FindRef(Key); };
    auto Safe = [](const FString& Value)
    {
        return Value.Len() == FCString::Strlen(*Value) && EMetaPolicy::Identifier(TCHAR_TO_UTF8(*Value));
    };
    Operation = TEXT("Mobile.Event");
    const FString Key = Field(TEXT("event_id"));
    if (!Key.IsEmpty())
    {
        if (!Safe(Key)) return false;
        Args.Add(TEXT("EventId"), Key);
    }
    if (Event.Name.Equals(TEXT("tutorial_completed"), ESearchCase::CaseSensitive))
    {
        const FString Tutorial = Field(TEXT("tutorial_id"));
        if (!Safe(Tutorial)) return false;
        Args.Add(TEXT("Name"), TEXT("fb_mobile_tutorial_completion"));
        Args.Add(TEXT("Success"), TEXT("1"));
        Args.Add(TEXT("ContentID"), Tutorial);
    }
    else if (Event.Name == TEXT("level_achieved") || Event.Name == TEXT("level_end"))
    {
        const FString Level = Field(TEXT("level"));
        if (!Safe(Level)) return false;
        Args.Add(TEXT("Level"), Level);
        if (Event.Name == TEXT("level_end"))
        {
            const FString Difficulty = Field(TEXT("difficulty"));
            const FString Success = Field(TEXT("success"));
            if (!Safe(Difficulty) || !(Success == TEXT("1") || Success == TEXT("0"))) return false;
            Args.Add(TEXT("Name"), TEXT("fb_mobile_level_end"));
            Args.Add(TEXT("Difficulty"), Difficulty);
            Args.Add(TEXT("Success"), Success);
        }
        else Args.Add(TEXT("Name"), TEXT("fb_mobile_level_achieved"));
    }
    else if (Event.Name == TEXT("registration_completed"))
    {
        const FString Method = Field(TEXT("method"));
        if (Method != TEXT("email") && Method != TEXT("social") && Method != TEXT("guest")) return false;
        Args.Add(TEXT("Name"), TEXT("fb_mobile_complete_registration"));
        Args.Add(TEXT("RegistrationMethod"), Method);
    }
    else if (Event.Name == TEXT("subscription_confirmed"))
    {
        if (Key.IsEmpty()) return false;
        Args.Add(TEXT("Name"), TEXT("Subscribe"));
    }
    else if (Event.Name == TEXT("purchase_confirmed"))
    {
        const FString Amount = Field(TEXT("amount")), Currency = Field(TEXT("currency"));
        if (Key.IsEmpty() || Amount.Len() != FCString::Strlen(*Amount) || Currency.Len() != 3
            || !EMetaPolicy::Amount(TCHAR_TO_UTF8(*Amount)) || !EMetaPolicy::Currency(TCHAR_TO_UTF8(*Currency))) return false;
        Args.Add(TEXT("Amount"), Amount);
        Args.Add(TEXT("Currency"), Currency);
        Operation = TEXT("Mobile.Purchase");
    }
    else return false;
    if (Operation == TEXT("Mobile.Purchase") || Event.Name == TEXT("subscription_confirmed"))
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
