// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimGPUCapture.h"
#include "GPUProfiler.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersionComparison.h"
#include "Misc/Parse.h"

#if !UE_BUILD_SHIPPING
// UE 5.8 made raw RHI event streams private. Aggregate GPU stats cannot supply
// the queue, paired timestamps and frame boundaries required by this trial.
#if UE_VERSION_OLDER_THAN(5, 8, 0)
#define EANIM_HAS_EVENT_SINK (RHI_NEW_GPU_PROFILER && WITH_RHI_BREADCRUMBS)
#else
#define EANIM_HAS_EVENT_SINK 0
#endif

#if EANIM_HAS_EVENT_SINK
namespace EAnimGPUCapture
{
	using FGPUEvent = UE::RHI::GPUProfiler::FEvent;
	using FGPUQueue = UE::RHI::GPUProfiler::FQueue;
	using FGPUStream = UE::RHI::GPUProfiler::FEventStream;

	struct FQueueState
	{
		TMap<const FRHIBreadcrumbNode*, uint64> Starts;
		TArray<FSample> Completed;
		uint64 WorkStart = 0;
		uint64 FirstWork = 0;
		uint64 LastWork = 0;
		bool bUnpairedWork = false;
	};

	// Static RHI breadcrumb names only. Avoid expanding per-light and per-material
	// labels. A slash is reserved by the town report's grouping key.
	static bool IncludeScope(const TCHAR* Name, bool bScene)
	{
		if (!Name || Name[FCString::Strcspn(Name, TEXT("\",/\r\n"))]) return false;
		if (FCString::Stristr(Name, TEXT("EAnim")) || FCString::Stristr(Name, TEXT("BasePass")) ||
			FCString::Stristr(Name, TEXT("ShadowDepth")) || FCString::Stristr(Name, TEXT("PrePass")) ||
			FCString::Stristr(Name, TEXT("Velocity")) || FCString::Stristr(Name, TEXT("InstanceCull"))) return true;
		if (!bScene) return false;
		static const TCHAR* const SceneScopes[] = {
			TEXT("Scene"), TEXT("SceneRendering"), TEXT("RenderViewFamily"), TEXT("DeferredShadingSceneRenderer"),
			TEXT("LightCompositionTasks_PreLighting"), TEXT("Lighting"), TEXT("Lights"), TEXT("RenderDeferredLighting"),
			TEXT("LightingAndTranslucency"), TEXT("ShadowProjection"), TEXT("Translucency"),
			TEXT("PostProcessing"), TEXT("PostProcess"), TEXT("TemporalSuperResolution"), TEXT("Tonemap")
		};
		for (const TCHAR* Scope : SceneScopes)
		{
			if (!FCString::Stricmp(Name, Scope)) return true;
		}
		return false;
	}

	// Public UE 5.6 profiler stream. Keep only matching scope pairs from the
	// same GPU queue and record their frame only after a real frame boundary.
	struct FCollector final : UE::RHI::GPUProfiler::FEventSink
	{
		FCriticalSection Lock;
		TAtomic<bool> bRecording{false};
		bool bOverflow = false;
		bool bScene = false;
		TArray<FSample> Samples;
		TMap<uint32,FQueueState> States;
		TMap<FString, bool> ScopeFilters;

		// A recording uses one filter mode. Cache both hits and misses by text
		// because breadcrumb addresses can be reused. Keep the original spelling
		// from each matched end event for the emitted sample.
		bool ShouldRecord(const TCHAR* Name)
		{
			if (!Name) return false;
			const FStringView View(Name);
			const uint32 Hash = GetTypeHash(View);
			if (const bool* Found = ScopeFilters.FindByHash(Hash, View)) return *Found;
			const bool bInclude = IncludeScope(Name, bScene);
			ScopeFilters.AddByHash(Hash, FString(View), bInclude);
			return bInclude;
		}

		virtual void InitializeQueues(TConstArrayView<FGPUQueue>) override {}

		virtual void ProcessStreams(TConstArrayView<TSharedRef<FGPUStream>> Streams) override
		{
			if (!bRecording.Load()) return;
			FScopeLock Guard(&Lock);
			if (!bRecording.Load()) return;
			for (const auto& Stream : Streams)
			{
				const uint32 Queue = Stream->Queue.Value;
				auto& State = States.FindOrAdd(Queue);
				FIterator It(Stream);
				while (const auto* Event = It.Pop())
				{
					switch (Event->GetType())
					{
					case FGPUEvent::EType::BeginWork:
					{
						if (!bScene) break;
						const auto& Work = Event->Value.Get<FGPUEvent::FBeginWork>();
						if (State.WorkStart || !Work.GPUTimestampTOP || Work.GPUTimestampTOP < State.LastWork)
							State.bUnpairedWork = true;
						State.WorkStart = Work.GPUTimestampTOP;
						break;
					}
					case FGPUEvent::EType::EndWork:
					{
						if (!bScene) break;
						const auto& Work = Event->Value.Get<FGPUEvent::FEndWork>();
						if (!State.WorkStart || Work.GPUTimestampBOP < State.WorkStart)
							State.bUnpairedWork = true;
						else
						{
							if (!State.FirstWork) State.FirstWork = State.WorkStart;
							State.LastWork = Work.GPUTimestampBOP;
						}
						State.WorkStart = 0;
						break;
					}
					case FGPUEvent::EType::BeginBreadcrumb:
					{
						const auto& B = Event->Value.Get<FGPUEvent::FBeginBreadcrumb>();
						if (B.Breadcrumb && B.GPUTimestampTOP) State.Starts.Add(B.Breadcrumb, B.GPUTimestampTOP);
						break;
					}
					case FGPUEvent::EType::EndBreadcrumb:
					{
						const auto& E = Event->Value.Get<FGPUEvent::FEndBreadcrumb>();
						uint64 Begin;
						if (!State.Starts.RemoveAndCopyValue(E.Breadcrumb, Begin) || E.GPUTimestampBOP < Begin) break;
						const TCHAR* Name = E.Breadcrumb->GetTCHARNoFormat();
						if (ShouldRecord(Name))
						{
							auto& S = State.Completed.AddDefaulted_GetRef();
							S.Queue = Queue;
							S.Name = Name;
							S.Begin = Begin;
							S.End = E.GPUTimestampBOP;
						}
						break;
					}
					case FGPUEvent::EType::FrameBoundary:
					{
						const auto& Boundary = Event->Value.Get<FGPUEvent::FFrameBoundary>();
						// Per-queue envelope includes gaps between submissions. Omit
						// incomplete frames and never add this to nested scope times.
						if (bScene && !State.bUnpairedWork && !State.WorkStart && State.FirstWork && State.LastWork > State.FirstWork)
						{
							auto& Span = State.Completed.AddDefaulted_GetRef();
							Span.Queue = Queue;
							Span.Name = TEXT("QueueWorkSpan");
							Span.Begin = State.FirstWork;
							Span.End = State.LastWork;
						}
						State.FirstWork = State.LastWork = State.WorkStart = 0;
						State.bUnpairedWork = false;
						for (auto& S : State.Completed)
						{
							S.Frame = Boundary.FrameNumber;
							S.Submitted = Boundary.CPUTimestamp;
						}
						if (Samples.Num() + State.Completed.Num() <= 1000000) Samples.Append(MoveTemp(State.Completed));
						else bOverflow = true;
						State.Completed.Reset();
						break;
					}
					default: break;
					}
				}
			}
		}
	};
	static FCollector Collector;
}
#endif

void EAnimGPUCapture::Start()
{
#if EANIM_HAS_EVENT_SINK
	FScopeLock Guard(&Collector.Lock);
	Collector.States.Reset();
	Collector.ScopeFilters.Reset();
	Collector.Samples.Reset();
	Collector.bOverflow = false;
	Collector.bScene = FParse::Param(FCommandLine::Get(), TEXT("TrialGPUTimings")) ||
		FParse::Param(FCommandLine::Get(), TEXT("TrialSceneGPUTimings"));
	Collector.bRecording.Store(true);
#else
	UE_LOG(LogTemp, Warning, TEXT("EAnim GPU timing capture requires the public RHI event sink and breadcrumbs. This engine build does not expose them."));
#endif
}

bool EAnimGPUCapture::Stop(TArray<FSample>& Samples)
{
#if EANIM_HAS_EVENT_SINK
	Collector.bRecording.Store(false);
	FScopeLock Guard(&Collector.Lock);
	Samples = MoveTemp(Collector.Samples);
	Collector.States.Reset();
	Collector.ScopeFilters.Empty();
	return !Collector.bOverflow && !Samples.IsEmpty();
#else
	Samples.Reset();
	return false;
#endif
}
#undef EANIM_HAS_EVENT_SINK
#endif
