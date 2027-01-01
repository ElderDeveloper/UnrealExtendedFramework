// Copyright Moon Punch Games. All Rights Reserved.
#include "EAStudioSubsystem.h"

#include "Analytics/EFAnalyticsSettings.h"
#include "Analytics/EFAnalyticsSubsystem.h"
#include "EAStudioSettings.h"
#include "EFFoundationVersion.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Recording/EAJournal.h"
#include "Status/EFServiceStatus.h"

#if EA_DESKTOP_JOURNAL
#include <memory>
#include <vector>

namespace EAStudio
{
    using FJob = std::shared_ptr<EARecording::FJournal>;
    using EPhase = EARecording::EPhase;

    // A single process writer serializes retention, erase requests and writes from multiple PIE worlds.
    class FWriter final : public FRunnable
    {
    public:
        bool Add(const FJob& Job)
        {
            if (!FPlatformProcess::SupportsMultithreading()) return false;
            if (!Thread) Thread = FRunnableThread::Create(this, TEXT("EAStudioJournal"));
            if (!Thread) return false;
            std::lock_guard Lock(Mutex);
            if (Closing || Jobs.size() >= 32) return false;
            Jobs.push_back(Job);
            Wake();
            return true;
        }

        void Wake() const { Event->Trigger(); }

        virtual uint32 Run() override
        {
            for (;;)
            {
                std::vector<FJob> Work;
                bool Drain = false;
                {
                    std::lock_guard Lock(Mutex);
                    std::erase_if(Jobs, [](const FJob& Job){ return !Job->Snapshot().Pending(); });
                    Drain = Closing;
                    Work = Jobs;
                }
                if (Drain && Work.empty()) break;
                bool More = false;
                for (const auto& Job : Work)
                {
                    TRACE_CPUPROFILER_EVENT_SCOPE(EAStudio_JournalPump);
                    if (Drain && Job->Snapshot().Phase == EPhase::Open) Job->Revoke();
                    Job->Pump();
                    More |= Job->Snapshot().Queued != 0;
                }
                if (!Drain && !More) Event->Wait(Work.empty() ? MAX_uint32 : 250u);
            }
            return 0;
        }

        ~FWriter() override
        {
            {
                std::lock_guard Lock(Mutex);
                Closing = true;
            }
            Wake();
            if (Thread)
            {
                Thread->WaitForCompletion();
                delete Thread;
            }
            FPlatformProcess::ReturnSynchEventToPool(Event);
        }
    private:
        std::mutex Mutex;
        std::vector<FJob> Jobs;
        bool Closing = false;
        FEvent* Event = FPlatformProcess::GetSynchEventFromPool(false);
        FRunnableThread* Thread = nullptr;
    };

    static TUniquePtr<FWriter> Writer;
    static void WakeWriter() { if (Writer) Writer->Wake(); }

    static std::string Ascii(const FString& Text, int32 Limit = 64)
    {
        if (Text.Len() > Limit) return {};
        std::string Result;
        for (TCHAR C : Text)
        {
            if (!C || static_cast<uint32>(C) > 127) return {};
            Result.push_back(static_cast<char>(C));
        }
        return Result;
    }

    static EARecording::FConfig BaseConfig(const FGuid& CaptureId)
    {
        EARecording::FConfig Result;
        const FString Root = FPaths::ConvertRelativePathToFull(
            FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealExtendedAnalytics")));
#if PLATFORM_WINDOWS
        Result.Root = *Root;
#else
        Result.Root = TCHAR_TO_UTF8(*Root);
#endif
        Result.Project = Ascii(GetDefault<UEAStudioSettings>()->ProjectId);
        Result.Capture = Ascii(CaptureId.ToString(EGuidFormats::DigitsWithHyphensLower));
        return Result;
    }

    static const TCHAR* PhaseName(EPhase Phase)
    {
        switch (Phase)
        {
            case EPhase::Open: return TEXT("Recording");
            case EPhase::Stopping: return TEXT("Stopping");
            case EPhase::Revoking: return TEXT("Erasing");
            case EPhase::Sealed: return TEXT("Sealed");
            case EPhase::Empty: return TEXT("Empty");
            case EPhase::Failed: return TEXT("Failed");
            case EPhase::Erased: return TEXT("Erased");
            case EPhase::EraseFailed: return TEXT("Erase failed");
        }
        return TEXT("Unavailable");
    }
}

class FEALocalSink final : public IEFAnalyticsSink
{
    using FJob = EAStudio::FJob;
    using EPhase = EARecording::EPhase;
public:
    FEALocalSink(UEAStudioSubsystem* InHost, UEFAnalyticsSubsystem* InStream)
        : Host(InHost), Stream(InStream) {}

    FName GetSinkName() const override { return TEXT("LocalAnalytics"); }
    // Keep IsReady true even when closed. Foundation must never build a private waiting list for us.
    void DiscardPending() override
    {
        if (Host.IsValid()) Host->EndInstrumentation();
        else Revoke();
    }

    void Flush(bool bShuttingDown) override
    {
        if (bShuttingDown) Stop();
        EAStudio::WakeWriter();
    }

    void SendEvents(const TArray<FEFAnalyticsEvent>& Events) override
    {
        if (!Active) return;
        TRACE_CPUPROFILER_EVENT_SCOPE(EAStudio_EnqueueBatch);
        if (!Authorized()) { DiscardPending(); return; }
        for (const auto& Event : Events)
        {
            if (Event.Sequence <= Active->Policy.Cutoff) continue;
            if (!Event.SessionId.Equals(Session, ESearchCase::CaseSensitive) ||
                Event.UserId.Len() != Expected.Len() ||
                !Event.UserId.Equals(Expected, ESearchCase::CaseSensitive))
            {
                DiscardPending();
                return;
            }
        }
        for (const auto& Event : Events)
        {
            if (Event.Sequence <= Active->Policy.Cutoff) continue;
            EARecording::FRow Row{Event.Sequence, EAStudio::Ascii(Event.TimestampUtc.ToIso8601()),
                EAStudio::Ascii(Event.Name, 128), {}};
            // FString lookup can fold case. Match actual keys exactly, like the versioned reader.
            if (Event.Attributes.Num() > 128) Row.Name.clear();
            else for (const auto& Pair : Event.Attributes)
            {
                const auto Key = EAStudio::Ascii(Pair.Key, 16);
                for (const auto* Column : EARecording::Columns)
                {
                    if (Key != Column) continue;
                    Row.Fields.emplace(Column, EAStudio::Ascii(Pair.Value));
                    break;
                }
            }
            Active->Enqueue(Row);
        }
        EAStudio::WakeWriter();
    }

    bool Owned() const
    {
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        return Stream.IsValid() && Stream->HasSink(GetSinkName(), this);
#else
        if (Stream.IsValid())
            for (const auto& Sink : Stream->GetSinks())
                if (&Sink.Get() == this) return true;
        return false;
#endif
    }

    bool Registered() const
    {
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        return Stream.IsValid() && Stream->HasSink(GetSinkName());
#else
        if (Stream.IsValid())
            for (const auto& Sink : Stream->GetSinks())
                if (Sink->GetSinkName() == GetSinkName()) return true;
        return false;
#endif
    }

    bool CanAttach() const
    {
        return Host.IsValid() && Stream.IsValid() && GetDefault<UEAStudioSettings>()->bEnableLocalRecording &&
            !UEFAnalyticsSettings::Get()->DisabledSinks.Contains(GetSinkName());
    }

    bool Enabled() const
    {
        return CanAttach() && Stream->IsCollecting() && Stream->GetConsent() == EEFAnalyticsConsent::Granted;
    }

    bool Authorized() const
    {
        if (!Active || !Owned() || !Enabled() || !Session.Equals(Stream->GetSessionId(), ESearchCase::CaseSensitive))
            return false;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        if (Stream->IsInvalidatingCapture() || !Stream->MatchesUserId(Expected)) return false;
#endif
        const auto& C = Active->Policy;
        const auto* S = GetDefault<UEAStudioSettings>();
        if (C.Project != EAStudio::Ascii(S->ProjectId) || C.Build != EAStudio::Ascii(S->BuildLabel) ||
            C.Environment != EAStudio::Ascii(S->EnvironmentLabel) ||
            C.ExtraNames.size() != static_cast<std::size_t>(S->ExtraRecordedEventNames.Num())) return false;
        std::set<std::string> Allowed;
        for (const auto& Name : S->ExtraRecordedEventNames)
            Allowed.insert(EAStudio::Ascii(Name, 128));
        return Allowed == C.ExtraNames;
    }

    // Shared by the grant path and Extended.Status. No file operations, identifiers or implicit grant.
    FEFResult CheckSetup(EARecording::FConfig& C) const
    {
        const auto Source = GetSinkName();
        const auto* S = GetDefault<UEAStudioSettings>();
        if (!Host.IsValid() || !Stream.IsValid()) return FEFResult::NotAvailable(Source, TEXT("Foundation analytics"));
        if (!S->bEnableLocalRecording)
            return FEFResult::Failure(Source, TEXT("RecordingDisabled"), TEXT("Local recording is disabled in Analytics Studio."));
        if (UEFAnalyticsSettings::Get()->DisabledSinks.Contains(Source))
            return FEFResult::Failure(Source, TEXT("SinkDisabled"), TEXT("LocalAnalytics is disabled in Foundation."));
        if (!Owned())
        {
            if (Registered()) return FEFResult::Failure(Source, TEXT("SinkConflict"), TEXT("Another sink owns LocalAnalytics."));
            return FEFResult::Failure(Source, TEXT("SinkPending"), TEXT("Wait for the recording sink to attach."), true);
        }
        if (S->ExtraRecordedEventNames.Num() > 128 || S->MaxHistoryMiB < 2 || S->MaxHistoryMiB > 4096 ||
            S->SegmentKiB < 64 || S->SegmentKiB > 16384 || S->MaxQueueKiB < 16 || S->MaxQueueKiB > 65536)
            return FEFResult::InvalidArgument(Source, TEXT("Check recording storage limits and the event name budget."));
        C.Project = EAStudio::Ascii(S->ProjectId);
        C.Build = EAStudio::Ascii(S->BuildLabel);
        C.Environment = EAStudio::Ascii(S->EnvironmentLabel);
        C.Platform = EAStudio::Ascii(FPlatformProperties::IniPlatformName());
        C.HistoryBytes = static_cast<std::size_t>(S->MaxHistoryMiB) << 20;
        C.SegmentBytes = static_cast<std::size_t>(S->SegmentKiB) << 10;
        C.QueueBytes = static_cast<std::size_t>(S->MaxQueueKiB) << 10;
        C.QueueCount = static_cast<std::size_t>(S->MaxQueuedEvents);
        C.EventBytes = static_cast<std::size_t>(S->MaxEventBytes);
        C.RetentionDays = S->RetentionDays;
        for (const auto& Name : S->ExtraRecordedEventNames)
            if (!C.ExtraNames.emplace(EAStudio::Ascii(Name, 128)).second)
                return FEFResult::InvalidArgument(Source, TEXT("Remove duplicate approved recording names."));
        if (!C.ValidSettings())
            return FEFResult::InvalidArgument(Source, TEXT("Check the project slug, labels, approved events and recording limits."));
        if (!UEFAnalyticsSettings::Get()->bEnabled)
            return FEFResult::Failure(Source, TEXT("CollectionDisabled"), TEXT("Foundation analytics collection is disabled."));
        if (!Enabled())
            return FEFResult::Failure(Source, TEXT("ConsentRequired"), TEXT("Recording requires granted Foundation consent."));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        if (Stream->IsInvalidatingCapture())
            return FEFResult::Failure(Source, TEXT("AccountTransition"), TEXT("Wait for the current permission change to finish."));
#endif
        return FEFResult::Success(Source);
    }

    FEFResult Start(const FString& ExpectedUser, FGuid& OutId)
    {
        const auto Source = GetSinkName();
        if (Active) return FEFResult::Failure(Source, TEXT("AlreadyRecording"), TEXT("An active recording already exists."));
        if (ExpectedUser.Len() > 1024 || FCString::Strlen(*ExpectedUser) != ExpectedUser.Len())
            return FEFResult::InvalidArgument(Source, TEXT("Invalid expected account ID."));
        const FGuid Id = FGuid::NewGuid();
        auto C = EAStudio::BaseConfig(Id);
        const auto Setup = CheckSetup(C);
        if (!Setup.IsSuccess()) return Setup;
        C.Session = EAStudio::Ascii(Stream->GetSessionId());
        C.StartedUtc = EAStudio::Ascii(FDateTime::UtcNow().ToIso8601());
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 15)
        if (!Stream->MatchesUserId(ExpectedUser))
            return FEFResult::Failure(Source, TEXT("AccountMismatch"), TEXT("The host grant does not match the Foundation account."));
        C.Cutoff = Stream->GetLastSequence();
#else
        // Older Foundation copies expose only the sequence on the latest debug row.
        const auto& Recent = Stream->GetRecentEvents();
        C.Cutoff = Recent.IsEmpty() ? 0 : Recent.Last().Sequence;
#endif
        if (!C.Valid()) return FEFResult::InvalidArgument(Source, TEXT("Check the saved folder and session metadata."));
        auto Job = std::make_shared<EARecording::FJournal>(std::move(C));
        if (!Submit(Job, Id))
            return FEFResult::Failure(Source, TEXT("WriterUnavailable"), TEXT("The journal writer is unavailable or at capacity."), true);
        Active = Job;
        Expected = ExpectedUser;
        Session = Stream->GetSessionId();
        OutId = Id;
        return Setup;
    }

    void Stop()
    {
        if (!Active) return;
        if (!Authorized()) { DiscardPending(); return; }
        Active->Stop(EAStudio::Ascii(FDateTime::UtcNow().ToIso8601()));
        ResetGrant();
    }

    void Revoke()
    {
        for (const auto& Pending : Jobs) Pending->Revoke();
        ResetGrant();
    }

    bool Erase(const FGuid& Id)
    {
        Tick(); // Collect earlier terminal results before retrying failed deletions.
        auto C = EAStudio::BaseConfig(Id);
        if (!C.Valid(true)) return false;
        for (const auto& Job : Jobs)
        {
            if (Job->Policy.Project != C.Project || Job->Policy.Capture != C.Capture) continue;
            // Test and revoke atomically. A seal that won the race needs a separate erase job.
            if (Job->Revoke())
            {
                if (Job == Active) ResetGrant();
                EAStudio::WakeWriter();
                return true;
            }
            C.Session = Job->Policy.Session;
        }
        if (!Submit(std::make_shared<EARecording::FJournal>(std::move(C), true), Id)) return false;
        FailedErasures.Remove(Id);
        return true;
    }

    void Tick()
    {
        if (Active && !Authorized()) DiscardPending();
        if (Active && !Active->Snapshot().Pending()) ResetGrant();
        for (int32 I = Jobs.Num() - 1; I >= 0; --I)
        {
            const auto Snapshot = Jobs[I]->Snapshot();
            if (Snapshot.Pending()) continue;
            if (Snapshot.Phase == EPhase::EraseFailed)
            {
                FGuid Id;
                if (FGuid::Parse(UTF8_TO_TCHAR(Jobs[I]->Policy.Capture.c_str()), Id)) FailedErasures.AddUnique(Id);
            }
            Jobs.RemoveAtSwap(I);
        }
    }

    void Detach()
    {
        if (Owned()) Stream->RemoveSink(GetSinkName());
    }

    FEARecordingStatus Status() const
    {
        FEARecordingStatus Result;
        if (Latest)
        {
            const auto Current = (Active ? Active : Latest)->Snapshot();
            if (Active) FGuid::Parse(UTF8_TO_TCHAR(Active->Policy.Capture.c_str()), Result.CaptureId);
            else Result.CaptureId = LatestId;
            Result.Phase = EAStudio::PhaseName(Current.Phase);
            Result.Error = UTF8_TO_TCHAR(Current.Error);
            Result.Recorded = Current.Recorded;
            Result.Dropped = Current.Dropped;
            Result.Queued = static_cast<int32>(Current.Queued);
            Result.LastFlushUnix = Current.LastFlushUnix;
        }
        Result.FailedErasures = FailedErasures;
        for (const auto& Job : Jobs)
        {
            const auto Phase = Job->Snapshot().Phase;
            if (Phase == EPhase::Revoking) ++Result.PendingErasures;
            if (Phase == EPhase::EraseFailed)
            {
                FGuid Id;
                if (FGuid::Parse(UTF8_TO_TCHAR(Job->Policy.Capture.c_str()), Id)) Result.FailedErasures.AddUnique(Id);
            }
        }
        return Result;
    }

    FString DescribeStatus() const override
    {
        const auto S = Status();
        return FString::Printf(TEXT("%s, %lld written, %d queued, %lld dropped, last flush (Unix) %lld, %d erasing, %d erase failures. %s"),
            *S.Phase, S.Recorded, S.Queued, S.Dropped, S.LastFlushUnix, S.PendingErasures, S.FailedErasures.Num(), *S.Error);
    }

private:
    bool Submit(const FJob& Job, const FGuid& Id)
    {
        if (Jobs.Num() >= 32) return false;
        if (!EAStudio::Writer) EAStudio::Writer = MakeUnique<EAStudio::FWriter>();
        if (!EAStudio::Writer->Add(Job)) return false;
        Jobs.Add(Job);
        Latest = Job;
        LatestId = Id;
        return true;
    }

    void ResetGrant()
    {
        Active.reset();
        Expected.Empty();
        Session.Empty();
        EAStudio::WakeWriter();
    }

    TWeakObjectPtr<UEAStudioSubsystem> Host;
    TWeakObjectPtr<UEFAnalyticsSubsystem> Stream;
    FString Expected, Session;
    FGuid LatestId;
    FJob Active, Latest;
    TArray<FJob> Jobs;
    TArray<FGuid> FailedErasures;
};
#endif

void UEAStudioSubsystem::InitializeRecording()
{
#if EA_DESKTOP_JOURNAL
    LocalSink = MakeShared<FEALocalSink>(this, Stream.Get());
    TickRecording(0.0f);
    TWeakObjectPtr<UEAStudioSubsystem> WeakThis(this);
    RecordingStatusHandle = FEFServiceStatusRegistry::Register(TEXT("AnalyticsStudio"), [WeakThis]
    {
        FEFServiceStatus Out;
        if (const auto* Self = WeakThis.Get(); Self && Self->LocalSink)
        {
            const auto S = Self->LocalSink->Status();
            if (!S.Error.IsEmpty() || S.FailedErasures.Num()) Out.State = EEFServiceState::Error;
            else if (S.Dropped || S.PendingErasures || Self->bOwnershipWarning) Out.State = EEFServiceState::Degraded;
            EARecording::FConfig Config;
            const auto Setup = Self->LocalSink->CheckSetup(Config);
            if (Out.State == EEFServiceState::Unavailable)
            {
                if (Setup.HasCode(EFResultCodes::InvalidArgument) || Setup.HasCode(TEXT("SinkConflict")))
                    Out.State = EEFServiceState::NotConfigured;
                else if (Setup.HasCode(TEXT("SinkPending"))) Out.State = EEFServiceState::Starting;
                else if (Setup.IsSuccess() && !Self->bRecordingSuspended) Out.State = EEFServiceState::Ready;
            }
            Out.Summary = Self->LocalSink->DescribeStatus();
            if (Self->bRecordingSuspended) Out.Details.Add(TEXT("Recording"), TEXT("Suspended until foreground."));
            else if (!Setup.IsSuccess()) Out.Details.Add(TEXT("Recording"), Setup.ToString());
            Out.Details.Add(TEXT("Destinations"), Self->GetDestinationSummary());
        }
        return Out;
    });
    RecordingTicker = FTSTicker::GetCoreTicker().AddTicker(
        FTickerDelegate::CreateUObject(this, &UEAStudioSubsystem::TickRecording), 0.1f);
    BackgroundHandle = FCoreDelegates::ApplicationWillEnterBackgroundDelegate.AddUObject(
        this, &UEAStudioSubsystem::HandleRecordingBackground);
    ForegroundHandle = FCoreDelegates::ApplicationHasEnteredForegroundDelegate.AddUObject(
        this, &UEAStudioSubsystem::HandleRecordingForeground);
#endif
}

void UEAStudioSubsystem::HandleRecordingBackground()
{
    if (!IsInGameThread()) return;
    bRecordingSuspended = true;
    // Seal delivered rows on the worker. Never wait for storage or flush other Foundation sinks.
    StopLocalRecording();
}

void UEAStudioSubsystem::HandleRecordingForeground()
{
    if (!IsInGameThread()) return;
    // Foregrounding never renews the host grant.
    bRecordingSuspended = false;
}

bool UEAStudioSubsystem::TickRecording(float)
{
#if EA_DESKTOP_JOURNAL
    // Structural mutation is restricted to initialization, the game ticker and teardown.
    // Foundation iterates Sinks directly in Flush and SetConsent. A host may grant or revoke
    // permission from another sink callback. Such calls can only change the existing gate.
    if (!LocalSink || !Stream.IsValid()) return true;
    LocalSink->Tick();
    if (!LocalSink->CanAttach())
    {
        LocalSink->Detach();
        return true;
    }
    if (!LocalSink->Registered()) Stream->AddSink(LocalSink.ToSharedRef());
#endif
    return true;
}

void UEAStudioSubsystem::DeinitializeRecording()
{
#if EA_DESKTOP_JOURNAL
    FCoreDelegates::ApplicationWillEnterBackgroundDelegate.Remove(BackgroundHandle);
    FCoreDelegates::ApplicationHasEnteredForegroundDelegate.Remove(ForegroundHandle);
    if (RecordingTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(RecordingTicker);
    FEFServiceStatusRegistry::Unregister(RecordingStatusHandle);
    if (LocalSink)
    {
        LocalSink->Stop();
        LocalSink->Detach();
        LocalSink.Reset();
    }
#endif
}

FGuid UEAStudioSubsystem::StartLocalRecording(const FString& ExpectedUserId)
{
    FGuid Id;
    TryStartLocalRecording(ExpectedUserId, Id);
    return Id;
}

FEFResult UEAStudioSubsystem::TryStartLocalRecording(const FString& ExpectedUserId, FGuid& OutCaptureId)
{
    OutCaptureId.Invalidate();
#if EA_DESKTOP_JOURNAL
    if (!IsInGameThread() || !LocalSink)
        return FEFResult::NotAvailable(TEXT("LocalAnalytics"), TEXT("The game-thread recorder"));
    if (bRecordingSuspended)
        return FEFResult::Failure(TEXT("LocalAnalytics"), TEXT("Suspended"), TEXT("Recording is suspended until foreground."));
    return LocalSink->Start(ExpectedUserId, OutCaptureId);
#else
    return FEFResult::NotAvailable(TEXT("LocalAnalytics"), TEXT("Recording on this platform"));
#endif
}

void UEAStudioSubsystem::StopLocalRecording()
{
#if EA_DESKTOP_JOURNAL
    if (IsInGameThread() && LocalSink) LocalSink->Stop();
#endif
}

void UEAStudioSubsystem::RevokeLocalRecording()
{
#if EA_DESKTOP_JOURNAL
    if (IsInGameThread() && LocalSink) LocalSink->Revoke();
#endif
}

bool UEAStudioSubsystem::EraseLocalCapture(FGuid CaptureId)
{
#if EA_DESKTOP_JOURNAL
    return IsInGameThread() && LocalSink && LocalSink->Erase(CaptureId);
#else
    return false;
#endif
}

FEARecordingStatus UEAStudioSubsystem::GetRecordingStatus() const
{
#if EA_DESKTOP_JOURNAL
    if (IsInGameThread() && LocalSink) return LocalSink->Status();
#endif
    return {};
}

FString UEAStudioSubsystem::GetDestinationSummary() const
{
    if (!IsInGameThread() || !Stream.IsValid()) return TEXT("Foundation unavailable");
    FString Names;
    int32 Other = 0, Unknown = 0;
    const TCHAR* Local = TEXT("inactive");
    for (const auto& Sink : Stream->GetSinks())
    {
        const auto Name = Sink->GetSinkName();
#if EA_DESKTOP_JOURNAL
        if (LocalSink && &Sink.Get() == LocalSink.Get()) { Local = TEXT("attached"); continue; }
#endif
        ++Other;
        if (Name == TEXT("LocalAnalytics")) Local = TEXT("name collision");
        // Never print untrusted third-party names or configuration values to status logs.
        if (Name == TEXT("File") || Name == TEXT("Http") || Name == TEXT("Log") ||
            Name == TEXT("PlayFab") || Name == TEXT("Meta") || Name == TEXT("MetaAppEvents") || Name == TEXT("Firebase"))
            Names += TEXT(" ") + Name.ToString();
        else ++Unknown;
    }
    const auto* S = UEFAnalyticsSettings::Get();
    FString ActiveRoots;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
    ActiveRoots = FString::Printf(TEXT("Active forwarding roots=%d. "), Stream->GetForwardedMessageRootCount());
#endif
    return FString::Printf(TEXT("LocalAnalytics %s. Foundation other sinks %d%s (%d unknown). Configured File=%d Http=%d Log=%d forwarded channels=%d. %s")
        TEXT("Review independent copies, SDK collection and duplicate forwarding before authorizing. External SDK state unknown."),
        Local, Other, *Names, Unknown, S->bFileSink ? 1 : 0, S->HttpEndpoint.IsEmpty() ? 0 : 1,
        S->bLogSink ? 1 : 0, S->ForwardedMessageChannels.Num(), *ActiveRoots) + TEXT(" ") + OwnershipSummary;
}

namespace EAStudio
{
    void ShutdownRecording()
    {
#if EA_DESKTOP_JOURNAL
        Writer.Reset();
#endif
    }
}
