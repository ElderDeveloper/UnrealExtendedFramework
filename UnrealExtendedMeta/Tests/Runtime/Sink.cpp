// Copyright Moon Punch Games. All Rights Reserved.
// Standalone test fixture. These stand-ins are never part of an Unreal module.
#include "EMetaSink.cpp"
#include "Async/EFPendingCalls.h"
struct Fake : IEMetaBridge
{
    bool Tracking = true;
    int Sent = 0, Purged = 0;
    FEMetaArgs Last;
    FName Op;
    FEMetaSink *Interrupt = nullptr;
    void Start(UGameInstance *, FEMetaNotify) override
    {
    }
    bool Supports(FName) const override
    {
        return true;
    }
    bool IsReady() const override
    {
        return true;
    }
    void Execute(FGuid, FName Operation, const FEMetaArgs &Args, FEMetaDone Done) override
    {
        ++Sent;
        Last = Args;
        Op = Operation;
        Done({});
        if (Interrupt)
            Interrupt->DiscardPending();
    }
    void Cancel(FGuid) override
    {
    }
    void Stop() override
    {
    }
    bool TrackingPermitted() const override
    {
        return Tracking;
    }
    void DiscardPending() override
    {
        ++Purged;
    }
};
int main()
{
    auto fake = std::make_shared<Fake>();
    UEFAnalyticsSubsystem Analytics;
    FEFAnalyticsEvent E;
    E.SessionId = "s";
    E.Sequence = 7;
    E.UserId = "private";
    E.Name = "tutorial_completed";
    E.Attributes = {{"private", "private"}, {"tutorial_id", "intro"}};
    Analytics.Recent.push_back(E);
    FEMetaSink sink(Analytics, fake, true);
    sink.SendEvents({E});
    assert(!fake->Sent);
    auto send = [&] {
        ++E.Sequence;
        sink.SendEvents({E});
    };
    E.SessionId = "old";
    send();
    E.SessionId = "s";
    send();
    assert(fake->Sent == 1 && fake->Last.size() == 3 && !fake->Last.count("private"));
    assert(fake->Last.at("Name") == "fb_mobile_tutorial_completion");
    E.Name = "purchase_confirmed";
    E.Attributes = {{"event_id", "server_1"}, {"currency", "USD"}, {"amount", "3.99"}};
    send();
    send();
    assert(fake->Sent == 2 && fake->Op == "Mobile.Purchase");
    E.Name = "registration_completed";
    E.Attributes = {{"method", "EMAIL"}};
    send();
    E.Attributes["method"] = "email";
    send();
    assert(fake->Sent == 3);
    E.Name = "level_end";
    E.Attributes = {{"level", "A"}, {"success", "1"}, {"difficulty", "easy"}};
    send();
    assert(fake->Sent == 4 && fake->Last.at("Name") == "fb_mobile_level_end");
    E.Name = "level_achieved";
    send();
    assert(fake->Sent == 5);
    E.Name = "subscription_confirmed";
    E.Attributes = {{"event_id", "s_100"}};
    send();
    send();
    assert(fake->Sent == 6);
    E.Name = "level_achieved";
    E.Attributes = {{"level", "good"}};
    Analytics.Consent = EEFAnalyticsConsent::Unknown;
    send();
    Analytics.Consent = EEFAnalyticsConsent::Denied;
    send();
    Analytics.Consent = EEFAnalyticsConsent::Granted;
    fake->Tracking = false;
    send();
    fake->Tracking = true;
    Analytics.Collecting = false;
    send();
    Analytics.Collecting = true;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
    Analytics.Invalidating = true;
    send();
    Analytics.Invalidating = false;
#endif
    UEFAnalyticsSettings::Get()->DisabledSinks.Add("MetaAppEvents");
    send();
    UEFAnalyticsSettings::Get()->DisabledSinks.Reset();
    assert(fake->Sent == 6);
    fake->Interrupt = &sink;
    auto E2 = E;
    ++E.Sequence;
    E2.Sequence = E.Sequence + 1;
    sink.SendEvents({E, E2});
    assert(fake->Sent == 7 && fake->Purged == 1);
    sink.DiscardPending();
    assert(fake->Purged == 1);
    TEFPendingCalls<FEMetaReply> pending;
    int n = 0;
    int64 id = 0;
    id = pending.Add([&](FEMetaReply) {
        ++n;
        assert(!pending.Complete(id, FEMetaReply{}));
    });
    assert(pending.Complete(id, FEMetaReply{}));
    assert(!pending.Complete(id, FEMetaReply{}));
    assert(n == 1 && pending.Num() == 0);
}
