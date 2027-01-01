// Copyright Moon Punch Games. All Rights Reserved.
// Standalone test fixture. These stand-ins are never part of an Unreal module.
#include "EMetaSink.cpp"
#include "Async/EFPendingCalls.h"
#include <cmath>
#include <algorithm>
#define check assert
bool IsInGameThread()
{
    return true;
}
using uint64 = uint64_t;
#include "CatalogFixture.h"
#include "TraceFixture.h"
struct FPlatformTime
{
    static inline double clock = 0;
    static double Seconds()
    {
        return clock;
    }
};
struct FMath
{
    static bool IsFinite(float v)
    {
        return std::isfinite(v);
    }
    static float Clamp(float v, float a, float b)
    {
        return std::clamp(v, a, b);
    }
};
struct UEMetaSettings
{
    float RequestTimeoutSeconds = 10;
};
template <class T> T *GetDefault()
{
    static T d;
    return &d;
}
template <class T> struct TGuardValue
{
    T &x;
    T old;
    TGuardValue(T &arg, T v) : x(arg), old(x)
    {
        x = v;
    }
    ~TGuardValue()
    {
        x = old;
    }
};
FEFResult FEFResult::Cancelled(FName)
{
    FEFResult R;
    R.Code = "Cancelled";
    return R;
}
FEFResult FEFResult::TimedOut(FName, float)
{
    FEFResult R;
    R.Code = "TimedOut";
    return R;
}
FEFResult FEFResult::NotAvailable(FName, const FString &)
{
    FEFResult R;
    R.Code = "NotAvailable";
    return R;
}
FEFResult FEFResult::InvalidArgument(FName, const FString &)
{
    FEFResult R;
    R.Code = "InvalidArgument";
    return R;
}
struct UEMetaSubsystem : UObject
{
    UGameInstance Game;
    UGameInstance* GetGameInstance() { return &Game; }
    void StartCatalogWrite(FGuid, FName, const FEMetaArgs&, float);
    void Dispatch(FGuid, FName, const FEMetaArgs&);
    struct FRequest
    {
        int64 Id;
        double Deadline;
        uint64 Generation;
        float TimeoutSeconds;
        TFunction<void()> CancelLoad;
    };
    struct Map : TArray<TPair<FGuid, FRequest>>
    {
        void Add(FGuid id, FRequest v)
        {
            push_back({id, v});
        }
        bool Contains(FGuid id)
        {
            return Find(id) != nullptr;
        }
        FRequest *Find(FGuid id)
        {
            for (auto &p : *this)
                if (id == p.Key)
                    return &p.Value;
            return nullptr;
        }
        bool RemoveAndCopyValue(FGuid id, FRequest &v)
        {
            for (auto i = begin(); i != end(); ++i)
                if (id == i->Key)
                {
                    v = i->Value;
                    erase(i);
                    return true;
                }
            return false;
        }
        void GetKeys(TArray<FGuid> &ids)
        {
            for (auto &p : *this)
                ids.push_back(p.Key);
        }
    } Requests;
    FGuid IdentityRequest;
    TSharedPtr<IEMetaBridge> Bridge;
    bool bStopping = false, bChangingAccount = false, bPermission = false, Sink = false;
    FName LastReadiness;
    uint64 Generation = 0;
    TEFPendingCalls<FEMetaReply> Pending;
    FGuid Execute(FName, const FEMetaArgs &, FEMetaDone);
    void Complete(FGuid, FEMetaReply);
    bool CancelRequest(FGuid);
    void Abort(FGuid, const FEFResult &);
    void InvalidateAccount();
    bool Tick(float);
    bool IsMeasurementActive() const
    {
        return false;
    }
    void StopMeasurement()
    {
    }
    void SetMeasurementAllowed(bool)
    {
    }
};
#include "Requests.inl"
#include "EMetaCatalog.cpp"
struct Fake : IEMetaBridge
{
    std::map<FGuid, FEMetaDone> Replies;
    std::map<FGuid, FEMetaArgs> Sent;
    bool Ready = true;
    void Start(UGameInstance *, FEMetaNotify) override
    {
    }
    bool Supports(FName) const override
    {
        return true;
    }
    bool IsReady() const override { return Ready; }
    void Execute(FGuid id, FName Operation, const FEMetaArgs &Args, FEMetaDone Done) override
    {
        Sent[id] = Args;
        if (Operation == "inline")
        {
            Done({});
            Done({});
            return;
        }
        Replies[id] = Done;
    }
    void Cancel(FGuid id) override
    {
        Replies.at(id)({});
    }
    void Stop() override
    {
    }
};
#include "CatalogChecks.inl"
int main()
{
    TestCatalog();
#if !UE_BUILD_SHIPPING
    TestTraces();
#endif
    FPlatformTime::clock = 0;
    UEMetaSubsystem meta;
    auto fake = std::make_shared<Fake>();
    meta.Bridge = fake;
    std::vector<FString> results;
    auto save = [&](FEMetaReply r) { results.push_back(r.Result.Code); };
    meta.Execute("inline", {}, save);
    assert(results.size() == 1);
    auto a = meta.Execute("quest", {}, save);
    auto b = meta.Execute("quest", {}, save);
    FPlatformTime::clock = 10;
    fake->Replies[b]({});
    fake->Replies[b]({});
    meta.Tick(0);
    fake->Replies[a]({});
    assert(results.size() == 3 && results[1] == "TimedOut" && results[2] == "TimedOut");
    auto c = meta.Execute("Mobile.Login", {}, save);
    auto d = meta.Execute("Mobile.Login", {}, save);
    assert(!d.IsValid() && results.back() == "NotAvailable");
    auto e = meta.Execute("Mobile.Logout", {}, save);
    assert(results.back() == "Cancelled");
    fake->Replies[c]({});
    assert(results.size() == 5);
    fake->Replies[e]({});
    assert(results.size() == 6 && !meta.IdentityRequest.IsValid());
    for (auto name : {"Mobile.Start", "Mobile.Flush", "Mobile.Event", "Mobile.Purchase"})
        assert(!meta.Execute(name, {}, save).IsValid() && results.back() == "NotAvailable");
    meta.Execute("quest", {}, save);
    meta.Execute("quest", {}, save);
    meta.InvalidateAccount();
    assert(results.size() == 12 && results.back() == "Cancelled" && meta.Requests.empty() &&
           !meta.Pending.Num());
    auto again = meta.Execute("quest", {}, save);
    assert(meta.CancelRequest(again));
    assert(!meta.CancelRequest(again));
    fake->Replies[again]({});
    assert(results.size() == 13 && results.back() == "Cancelled");
    auto stale = meta.Execute("quest", {}, save);
    meta.bStopping = true;
    fake->Replies[stale]({});
    assert(results.size() == 14 && results.back() == "Cancelled");
    assert(!meta.Execute("quest", {}, save).IsValid());
    assert(results.size() == 15 && results.back() == "NotAvailable");
}
