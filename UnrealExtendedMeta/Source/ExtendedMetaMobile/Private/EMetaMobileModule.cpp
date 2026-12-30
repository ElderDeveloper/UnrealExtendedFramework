// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaMobileNative.h"
#include "Modules/ModuleManager.h"

#if EMETA_MOBILE
#include "Async/Async.h"
#include "Misc/ScopeLock.h"
#include "IEMetaTestMediation.h"
#include "Features/IModularFeatures.h"

namespace EMetaMobile
{
    namespace
    {
        struct FCall
        {
            FGuid Request;
            FName Operation;
            bool bMeasurement = false;
            FEMetaDone Done;
        };
        // Never reuse native callback IDs after account or game-instance changes.
        int64 Serial = 0;
        FCriticalSection Guard;
        TSet<int64> Live;
        TMap<int64, FCall> Calls; // Game thread only.
        constexpr int32 MaxNativeCalls = 128;

        FEMetaReply Failure(const FString& Code)
        {
            FEMetaReply Reply;
            Reply.Result = FEFResult::Failure(TEXT("MetaMobile"), Code, TEXT("Mobile operation did not complete."));
            return Reply;
        }

        bool Take(int64 Ticket, FCall& Out)
        {
            if (!Calls.RemoveAndCopyValue(Ticket, Out)) return false;
            FScopeLock Lock(&Guard);
            Live.Remove(Ticket);
            return true;
        }

#if EMETA_ADS && !PLATFORM_ANDROID
        IEMetaTestMediation* Mediation()
        {
            const auto Services = IModularFeatures::Get().GetModularFeatureImplementations<IEMetaTestMediation>(IEMetaTestMediation::Feature());
            return Services.Num() == 1 ? Services[0] : nullptr;
        }
#endif
        bool IsAd(FName Op) { return Op == TEXT("Mobile.AdLoad") || Op == TEXT("Mobile.AdShow"); }
        bool IsEvent(FName Op) { return Op == TEXT("Mobile.Event") || Op == TEXT("Mobile.Purchase"); }

        bool IsSupported(FName Op)
        {
            if (EMETA_EVENTS && IsEvent(Op)) return true;
            if (EMETA_LOGIN && (Op == TEXT("Mobile.Login") || Op == TEXT("Mobile.Restore") || Op == TEXT("Mobile.Logout"))) return true;
            if (EMETA_SHARE && (Op == TEXT("Mobile.Share") || Op == TEXT("Mobile.SharePhoto"))) return true;
#if EMETA_ADS && PLATFORM_ANDROID
            if (IsAd(Op)) return true;
#elif EMETA_ADS
            if (IsAd(Op)) return Mediation() != nullptr;
#endif
            return false;
        }

        bool HasPhotoRequest()
        {
            for (const auto& Entry : Calls)
                if (Entry.Value.Operation == TEXT("Mobile.SharePhoto")) return true;
            return false;
        }

        bool BuildParameters(const FString& Op, const FEMetaArgs& Args, FEMetaArgs& Params)
        {
            if (Op == TEXT("Mobile.SharePhoto"))
            {
                // Reject oversized, whitespace-containing or URL-safe encodings before the JNI/Apple copy.
                const FString* Image = Args.Find(TEXT("ImageBase64"));
                constexpr int32 MaxBytes = 1024 * 1024;
                if (Args.Num() != 1 || !Image || Image->Len() < 4 || Image->Len() % 4 ||
                    Image->Len() > 4 * ((MaxBytes + 2) / 3)) return false;
                const int32 Padding = Image->EndsWith(TEXT("==")) ? 2 : (Image->EndsWith(TEXT("=")) ? 1 : 0);
                if (Image->Len() / 4 * 3 - Padding > MaxBytes) return false;
                for (int32 Index = 0; Index < Image->Len() - Padding; ++Index)
                {
                    const TCHAR C = (*Image)[Index];
                    if (!((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') ||
                          (C >= '0' && C <= '9') || C == '+' || C == '/')) return false;
                }
                return true;
            }
            if (Op == TEXT("Mobile.Share"))
            {
                const FString Url = Args.FindRef(TEXT("Url"));
                if (Args.Num() != 1 || Url.Len() != FCString::Strlen(*Url)) return false;
                for (TCHAR C : Url) if (C <= 0x20 || C == 0x7f) return false;
                return Url.StartsWith(TEXT("https://"), ESearchCase::CaseSensitive) && Url.Len() > 8 && Url.Len() <= 2048
                    && !Url.Contains(TEXT("@")) && !Url.Contains(TEXT("\\")) && !Url.Contains(TEXT("\n")) && !Url.Contains(TEXT("\r"));
            }
            if (Op == TEXT("Mobile.Login"))
            {
                for (const auto& Pair : Args)
                    if (Pair.Key != TEXT("Tracking") && Pair.Key != TEXT("RawNonce")) return false;
                const FString Mode = Args.FindRef(TEXT("Tracking"));
                if (const FString* Raw = Args.Find(TEXT("RawNonce")))
                {
                    if (!PLATFORM_IOS || Mode != TEXT("Limited") || Raw->Len() != 64) return false;
                    for (TCHAR C : *Raw)
                        if (!((C >= '0' && C <= '9') || (C >= 'a' && C <= 'f'))) return false;
                }
                return Mode.IsEmpty() || Mode == TEXT("Classic") || (PLATFORM_IOS && Mode == TEXT("Limited"));
            }
            if (Op == TEXT("Mobile.Logout") || Op == TEXT("Mobile.Restore")) return Args.IsEmpty();
            if (!IsEvent(*Op)) return true;
            if (Op == TEXT("Mobile.Event"))
            {
                const FString Name = Args.FindRef(TEXT("Name"));
                if (Name != TEXT("fb_mobile_complete_registration") && Name != TEXT("fb_mobile_tutorial_completion") &&
                    Name != TEXT("fb_mobile_level_end") && Name != TEXT("fb_mobile_level_achieved") && Name != TEXT("Subscribe")) return false;
                if (Name == TEXT("fb_mobile_level_end") && (Args.FindRef(TEXT("Level")).IsEmpty() || Args.FindRef(TEXT("Difficulty")).IsEmpty())) return false;
            }
            else
            {
                const FString Currency = Args.FindRef(TEXT("Currency"));
                double Amount = 0;
                if (Currency.Len() != 3 || Currency != Currency.ToUpper() || !LexTryParseString(Amount, *Args.FindRef(TEXT("Amount")))
                    || !FMath::IsFinite(Amount) || Amount <= 0) return false;
            }

            // Never serialize the Foundation attributes wholesale. The sink already validated the per-event contract.
            static const TPair<const TCHAR*, const TCHAR*> Names[] = {
                {TEXT("EventId"), TEXT("event_id")}, {TEXT("ContentID"), TEXT("fb_content_id")},
                {TEXT("RegistrationMethod"), TEXT("fb_registration_method")}, {TEXT("Level"), TEXT("fb_level")},
                {TEXT("Difficulty"), TEXT("difficulty")}, {TEXT("Success"), TEXT("fb_success")} };
            for (const auto& Pair : Names)
            {
                if (const FString* Value = Args.Find(Pair.Key))
                {
                    if (Value->IsEmpty() || Value->Len() > 128) return false;
                    Params.Add(Pair.Value, *Value);
                }
            }
            return true;
        }

        void Abort(int64 Ticket)
        {
            FCall Call;
            if (!Take(Ticket, Call)) return;
#if PLATFORM_ANDROID && EMETA_FACEBOOK
            if (!IsAd(Call.Operation)) CancelQueuedAndroid(Ticket);
#endif
#if EMETA_ADS && !PLATFORM_ANDROID
            if (IsAd(Call.Operation))
                if (IEMetaTestMediation* Ads = Mediation()) Ads->CancelTestAd(Call.Request);
#endif
            if (Call.Done) Call.Done(Failure(EFResultCodes::Cancelled));
        }

        class FBridge final : public IEMetaBridge
        {
            bool bStarted = false;
            bool bAllowed = false;
            bool bTrackingRequired = true;
            bool bInitializing = false;
            bool bInitializationFailed = false;
            FEMetaNotify Notify;
            static inline FBridge* Owner = nullptr;
        public:
            virtual ~FBridge() override { Stop(); }
            virtual void Start(UGameInstance*, FEMetaNotify InNotify) override
            {
                if (!Owner)
                {
                    Owner = this;
                    bStarted = true;
                    Notify = MoveTemp(InNotify);
#if EMETA_FACEBOOK
                    Attach();
#endif
                }
            }
            virtual bool IsReady() const override { return bStarted && !bInitializing && !bInitializationFailed; }
            virtual bool Supports(FName Op) const override { return IsSupported(Op); }

            virtual void Execute(FGuid Id, FName Op, const FEMetaArgs& Args, FEMetaDone Done) override
            {
                if (!IsSupported(Op)) { if (Done) Done(Failure(EFResultCodes::NotAvailable)); return; }
#if EMETA_ADS && PLATFORM_ANDROID
                if (Op == TEXT("Mobile.Logout")) ResetTestAds();
#endif
                Run(Id, Op, Args, MoveTemp(Done));
            }

            virtual void Cancel(FGuid Id) override
            {
                if (!bStarted) return;
                for (const auto& Pair : Calls)
                    if (Pair.Value.Request == Id) { Abort(Pair.Key); return; }
            }

            virtual void Stop() override
            {
                if (!bStarted) return;
                bStarted = bAllowed = bInitializing = bInitializationFailed = false;
                Notify = nullptr;
                TArray<int64> Pending;
                Calls.GetKeys(Pending);
                for (int64 Id : Pending) Abort(Id);
#if EMETA_FACEBOOK
                Detach();
#endif
#if EMETA_ADS && PLATFORM_ANDROID
                ResetTestAds();
#endif
                Owner = nullptr;
            }

            virtual bool TrackingPermitted() const override
            {
#if PLATFORM_IOS && EMETA_EVENTS
                return AppleTrackingPermitted();
#else
                return PLATFORM_ANDROID && EMETA_EVENTS;
#endif
            }
            virtual void SetMeasurementAllowed(bool Enabled, bool RequiresTracking) override
            {
                if (!bStarted || !EMETA_EVENTS) return;
                if (bAllowed == Enabled && (!Enabled || bTrackingRequired == RequiresTracking)) return;
                if (bAllowed && Enabled) DiscardPending(); // A change of tracking policy invalidates queued work.
                bTrackingRequired = RequiresTracking;
                bAllowed = Enabled;
                if (!Enabled)
                {
                    bInitializing = bInitializationFailed = false;
                    DiscardPending();
                    return;
                }
                bInitializing = true;
                Run(FGuid::NewGuid(), TEXT("Mobile.Start"), {}, [this](FEMetaReply Reply)
                {
                    bInitializing = false;
                    if (!bStarted || !bAllowed || Reply.Result.IsCancelled()) return;
                    bInitializationFailed = !Reply.Result.IsSuccess();
                    // A state notification may synchronously remove its own game instance.
                    FEMetaNotify Send = Notify;
                    if (Send) Send(bInitializationFailed ? TEXT("Mobile.Error") : TEXT("Mobile.Ready"), {});
                });
            }
            virtual void Flush() override
            {
                if (bAllowed) Run(FGuid::NewGuid(), TEXT("Mobile.Flush"), {}, {});
            }
            virtual void DiscardPending() override
            {
                if (!bStarted) return;
                TArray<int64> Pending;
                for (const auto& Pair : Calls) if (Pair.Value.bMeasurement) Pending.Add(Pair.Key);
                for (int64 Id : Pending) Abort(Id);
            }

        private:
            void Run(FGuid Id, FName Op, const FEMetaArgs& Args, FEMetaDone Done)
            {
                const bool bMeasure = IsEvent(Op) || Op == TEXT("Mobile.Flush") || Op == TEXT("Mobile.Start");
                FEMetaArgs Params;
                FString Error;
                if (!bStarted) Error = EFResultCodes::NotAvailable;
                else if (bMeasure && (!bAllowed || (bTrackingRequired && !TrackingPermitted())
                    || (bInitializationFailed && Op != TEXT("Mobile.Start")))) Error = TEXT("MeasurementDenied");
                else if (Calls.Num() >= MaxNativeCalls) Error = TEXT("Busy");
                else if (Op == TEXT("Mobile.SharePhoto") && HasPhotoRequest()) Error = TEXT("Busy");
                else if (!BuildParameters(Op.ToString(), Args, Params)) Error = EFResultCodes::InvalidArgument;
                if (!Error.IsEmpty()) { if (Done) Done(Failure(Error)); return; }

                const int64 Ticket = ++Serial;
                Calls.Add(Ticket, FCall{Id, Op, bMeasure, MoveTemp(Done)});
                { FScopeLock Lock(&Guard); Live.Add(Ticket); }
                if (IsAd(Op))
                {
#if EMETA_ADS
                    const FString Placement = Args.FindRef(TEXT("Placement"));
                    const FString Format = Args.FindRef(TEXT("Format"));
                    const bool bRewarded = Format == TEXT("Rewarded");
                    const bool bShow = Op == TEXT("Mobile.AdShow");
                    if (!Placement.IsEmpty() && Placement.Len() <= 128 &&
                        Args.FindRef(TEXT("TestOnly")) == TEXT("1") && (bRewarded || Format == TEXT("Interstitial")))
                    {
#if PLATFORM_ANDROID
                        if (!SubmitTestAd(Ticket, bShow, bRewarded, Placement)) Complete(Ticket, EFResultCodes::NotAvailable);
#else
                        IEMetaTestMediation* Adapter = Mediation();
                        if (!Adapter || !Adapter->CanUseTestInventory()) { Complete(Ticket, TEXT("TestInventoryUnavailable")); return; }
                        Adapter->RunTestAd(Id, bShow, bRewarded, Placement, [Ticket, bShow, bRewarded](bool Ok, bool Signal)
                        {
                            FCall Call;
                            if (!Take(Ticket, Call) || !Call.Done) return;
                            FEMetaReply Reply = Failure(TEXT("AdFailed"));
                            if (Ok)
                            {
                                Reply.Result = FEFResult::Success(TEXT("MetaMobile"));
                                if (bShow && bRewarded) Reply.Data.Add(TEXT("TestRewardSignal"), Signal ? TEXT("1") : TEXT("0"));
                            }
                            Call.Done(MoveTemp(Reply));
                        });
#endif
                        return;
                    }
#endif
                    Complete(Ticket, TEXT("TestInventoryUnavailable"));
                    return;
                }
#if EMETA_FACEBOOK
#if PLATFORM_IOS && EMETA_EVENTS
                if (bMeasure && bTrackingRequired)
                {
                    FEMetaArgs Checked = Args;
                    Checked.Add(TEXT("RequiresATT"), TEXT("1"));
                    if (!Submit(Ticket, Op.ToString(), Checked, Params)) Complete(Ticket, EFResultCodes::NotAvailable);
                    return;
                }
#endif
                if (Submit(Ticket, Op.ToString(), Args, Params)) return;
#endif
                Complete(Ticket, EFResultCodes::NotAvailable);
            }
        };
    }

    bool IsLive(int64 Ticket)
    {
        FScopeLock Lock(&Guard);
        return Live.Contains(Ticket);
    }

    void Complete(int64 Ticket, FString Error, FString AccessToken, FString AuthenticationToken, FString RawNonce, bool bTestReward)
    {
        if (!IsLive(Ticket)) return;
        AsyncTask(ENamedThreads::GameThread, [Ticket, Error = MoveTemp(Error), AccessToken = MoveTemp(AccessToken),
            AuthenticationToken = MoveTemp(AuthenticationToken), RawNonce = MoveTemp(RawNonce), bTestReward]() mutable
        {
            FCall Call;
            if (!Take(Ticket, Call) || !Call.Done) return;
            if (!Error.IsEmpty()) { Call.Done(Failure(Error)); return; }
            FEMetaReply Reply;
            Reply.Result = FEFResult::Success(TEXT("MetaMobile"));
            if (Call.Operation == TEXT("Mobile.Login") || Call.Operation == TEXT("Mobile.Restore"))
            {
                if (AccessToken.IsEmpty() == AuthenticationToken.IsEmpty()) { Call.Done(Failure(TEXT("InvalidCredential"))); return; }
                Reply.Data.Add(TEXT("TokenType"), AccessToken.IsEmpty() ? TEXT("AuthenticationToken") : TEXT("AccessToken"));
                Reply.Data.Add(TEXT("Token"), AccessToken.IsEmpty() ? MoveTemp(AuthenticationToken) : MoveTemp(AccessToken));
                if (!RawNonce.IsEmpty()) Reply.Data.Add(TEXT("RawNonce"), MoveTemp(RawNonce));
            }
            if (Call.Operation == TEXT("Mobile.AdShow")) Reply.Data.Add(TEXT("TestRewardSignal"), bTestReward ? TEXT("1") : TEXT("0"));
            if (Call.Operation == TEXT("Mobile.Share") || Call.Operation == TEXT("Mobile.SharePhoto")) Reply.Data.Add(TEXT("Outcome"), TEXT("DialogCompleted"));
            Call.Done(MoveTemp(Reply)); // Never broadcast or log credentials.
        });
    }
}
#endif

class FExtendedMetaMobileModule final : public IModuleInterface
{
    bool bRegistered = false;
public:
    virtual void StartupModule() override
    {
#if EMETA_MOBILE
        bRegistered = EMeta::Register(TEXT("Mobile"), []() -> TSharedPtr<IEMetaBridge> { return MakeShared<EMetaMobile::FBridge>(); });
#endif
    }
    virtual void ShutdownModule() override
    {
        if (bRegistered) EMeta::Unregister(TEXT("Mobile"));
    }
};
IMPLEMENT_MODULE(FExtendedMetaMobileModule, ExtendedMetaMobile)
