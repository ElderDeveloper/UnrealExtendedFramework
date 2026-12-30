// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "PerfSentinelTypes.h"

class FArchive;
class FJsonObject;
class FPerfSentinelEventRecorder;
class FPerfSentinelNetworkSampler;
class UPerfSentinelSettings;
struct FPerfSentinelSidecarStream;

/**
 * One append-only capture sidecar (an ndjson stream). Appends copy bytes into a memory block and finished JSON rows are handed
 * over whole; PerfSentinel's writer thread serializes the rows and does every disk write, in order, so the game thread never
 * waits on the disk (a buffered WriteFile on the game thread stalled frames for hundreds of milliseconds while the trace
 * wrote 25 MB/s). Without a running writer thread (outside a capture) the work happens on the calling thread. Game thread only.
 */
class FPerfSentinelSidecarFile
{
public:
	/** Creates (truncates) the file at Path. Null when it cannot be created. */
	static TUniquePtr<FPerfSentinelSidecarFile> Open(const FString& InPath);
	/** Hands over what is left and closes the file on the writer thread, after every row queued before. */
	~FPerfSentinelSidecarFile();

	void Append(const ANSICHAR* Data, int32 Length);
	/**
	 * Writes Object as one condensed JSON line. It is serialized later, on the writer thread, so the caller must not change it
	 * after this call. Finish, when set, runs on the writer thread just before serialization (for work that needs no UObject).
	 */
	void AppendJsonLine(const TSharedRef<FJsonObject>& Object, TUniqueFunction<void(FJsonObject&)>&& Finish = nullptr);
	/** Hands the bytes appended so far to the writer thread without waiting for them to reach the disk. */
	void Flush();
	const FString& GetPath() const { return Path; }

	/** Starts the writer thread for a capture. */
	static void StartWriter();
	/** Writes everything queued, closes the files and joins the writer thread. Blocks; call it once the trace has stopped. */
	static void StopWriter();
	/** Replaces the file at Path with Object as pretty JSON, on the writer thread. The caller must not change Object afterwards. */
	static void WriteJsonFile(const FString& Path, const TSharedRef<FJsonObject>& Object);
	/** Runs Task on the writer thread after everything queued before it, or now when no writer thread runs. */
	static void RunOnWriter(TUniqueFunction<void()>&& Task);

private:
	FPerfSentinelSidecarFile() = default;
	void HandOverBlock();

	FString Path;
	TSharedPtr<FPerfSentinelSidecarStream, ESPMode::ThreadSafe> Stream;
	TArray<uint8> Block;
};

/** Captures frame-time spike observations while a trace session is active. */
class UNREALEXTENDEDPERFSENTINEL_API FPerfSentinelRuntimeMonitor
{
public:
	FPerfSentinelRuntimeMonitor();
	~FPerfSentinelRuntimeMonitor();

	void Activate(const FString& InSessionBaseName, const FString& InSessionOutputDirectory);
	void Deactivate();

	bool IsActive() const { return bActive; }
	const FString& GetSpikeEventsPath() const { return SpikeEventsPath; }
	const FString& GetFrameSamplesPath() const { return FrameSamplesPath; }
	const FString& GetRuntimeContextPath() const { return RuntimeContextPath; }
	const FString& GetRuntimeCountersPath() const { return RuntimeCountersPath; }
	const FString& GetNetworkSamplesPath() const { return NetworkSamplesPath; }
	const FString& GetTelemetryEventsPath() const { return TelemetryEventsPath; }
	const FString& GetCollectorCatalogPath() const { return CollectorCatalogPath; }
	const FString& GetGameStatsPath() const { return GameStatsPath; }
	const TArray<FPerfSentinelSpikeSnapshot>& GetSpikeSnapshots() const { return SpikeSnapshots; }
	int32 GetSpikeCount() const { return SpikeSnapshots.Num(); }
	int32 GetSuppressedSpikeCount() const { return SuppressedSpikeCount; }
	int32 GetDroppedScreenshotCount() const { return DroppedScreenshotCount; }
	float GetWorstSuppressedFrameMs() const { return WorstSuppressedFrameMs; }

	bool CaptureManualSpike();

	/** Platform-time (FPlatformTime::Seconds) captured when the session was activated; used as the offline timebase anchor. */
	double GetCaptureStartPlatformSeconds() const { return CaptureStartPlatformSeconds; }

	/** Time and number of stretches during which another application had focus. */
	double GetUnfocusedSeconds() const { return UnfocusedTotalSeconds; }
	int32 GetUnfocusedIntervalCount() const { return UnfocusedIntervalCount; }

	/** Discrete engine events (GC, level streaming, actor churn, failures, logins); empty when disabled. */
	FString GetEventsPath() const;
	int32 GetEventCount() const;
	int32 GetDroppedEventCount() const;

	/** Appends one condensed JSON object and a newline as UTF-8, serialized on the calling thread. */
	static void WriteJsonLine(FArchive* Writer, const TSharedRef<class FJsonObject>& Object);
	/** Appends one condensed JSON object and a newline, serialized and written on the writer thread. Shared by every ndjson sidecar. */
	static void WriteJsonLine(FPerfSentinelSidecarFile* Writer, const TSharedRef<class FJsonObject>& Object);

private:
	struct FWorldCensus;

	struct FFrameSample
	{
		FDateTime Timestamp = FDateTime::MinValue();
		double PlatformSeconds = 0.0;
		double AppSeconds = 0.0;
		int64 FrameNumber = 0;
		float FrameTimeMs = 0.0f;
		float GameThreadMs = -1.0f;
		float RenderThreadMs = -1.0f;
		float RhiThreadMs = -1.0f;
		float GpuMs = -1.0f;
		/** Time the engine slept this frame to hold a frame-rate limit (FApp::GetIdleTime), including background throttling. */
		float IdleMs = 0.0f;
		/** RHI draw calls and primitives of the last completed RHI frame (GPU 0). */
		int32 DrawCalls = -1;
		int32 PrimitivesDrawn = -1;
		bool bForeground = true;
	};

	/** Per-class CPU cost accumulated across spike frames from the engine stats system. */
	struct FAggregatedScope
	{
		double TotalInclusiveMs = 0.0;
		double MaxInclusiveMs = 0.0;
		double TotalExclusiveMs = 0.0;
		int64 CallCount = 0;
		int32 SpikeCount = 0;
	};

	struct FPendingSpikeWindow
	{
		int64 SpikeFrameNumber = 0;
		double StartSeconds = 0.0;
		double EndSeconds = 0.0;
		FString Path;
	};

	void HandleEndFrame();
	/** Marks focus changes in the trace (bookmarks and a region) so the analysis can leave unfocused frames out. */
	void UpdateFocusState(double NowSeconds);
	void BeginUnfocused(double NowSeconds);
	void EndUnfocused(double NowSeconds);
	void RecordFrameSample(const UPerfSentinelSettings& Settings);
	static void FillThreadTimings(FFrameSample& Sample);
	void AppendFrameSample(const FFrameSample& Sample);
	/** Formats one frame sample as a JSON line (newline included) into Out without touching the heap; 0 when it does not fit. */
	static int32 FormatFrameSampleLine(ANSICHAR* Out, int32 Capacity, const FFrameSample& Sample, int64 SpikeFrameNumber = -1);
	/** Advances the actor/component (and, on its slower cadence, UObject class) count by a small time slice per frame. */
	void StepWorldCensus(const UPerfSentinelSettings& Settings, double NowSeconds, bool bUnbounded = false);
	void AddWorldCensusFields(const UWorld* World, const TSharedRef<class FJsonObject>& Root, TUniqueFunction<void(FJsonObject&)>& OutFinish);
	void AppendRuntimeCounters(const FFrameSample& Sample);
	void AppendNetworkSample(const FFrameSample& Sample, const UPerfSentinelSettings& Settings);
	void FlushTelemetry(bool bFinal);
	bool CaptureSpike(float FrameTimeMs, bool bManual);
	void HarvestSpikeStats();
	bool RequestSpikeScreenshot(const FString& TargetPath, bool bAsync);
	void HandleScreenshotCaptured(int32 Width, int32 Height, const TArray<FColor>& Bitmap);
	void HandlePostGarbageCollect();
	bool AppendSpikeEvent(const FPerfSentinelSpikeSnapshot& Snapshot, float ThresholdMs, const FString& SpikeDirectory) const;
	void QueueSpikeWindow(const FFrameSample& SpikeSample, const UPerfSentinelSettings& Settings, const FString& SpikeDirectory);
	void FlushSpikeWindows(bool bForce);
	void WriteSpikeWindow(const FPendingSpikeWindow& Window) const;
	void PruneFrameSampleBuffer(double CurrentPlatformSeconds, float RetentionSeconds);
	void WriteRuntimeContext() const;
	void WriteGameStats() const;
	void WriteSpikeEventFile(const FPerfSentinelSpikeSnapshot& Snapshot, float ThresholdMs, const FString& SpikeDirectory) const;
	TSharedRef<FJsonObject> BuildSpikeEventObject(const FPerfSentinelSpikeSnapshot& Snapshot, float ThresholdMs) const;
	FString BuildSpikeDirectory(int32 SpikeIndex, int64 SpikeFrameNumber) const;
	FString BuildScreenshotPath(const FString& SpikeDirectory) const;
	FString BuildSpikeWindowPath(const FString& SpikeDirectory) const;
	FString MakeProjectSavedRelativePath(const FString& AbsolutePath) const;

	FDelegateHandle EndFrameHandle;
	bool bActive = false;
	FString SessionBaseName;
	FString SpikeOutputDirectory;
	FString SpikesDirectory;
	FString SpikeEventsPath;
	FString FrameSamplesPath;
	FString RuntimeContextPath;
	FString RuntimeCountersPath;
	FString NetworkSamplesPath;
	FString TelemetryEventsPath;
	FString CollectorCatalogPath;
	FString GameStatsPath;
	TArray<FPerfSentinelSpikeSnapshot> SpikeSnapshots;
	TArray<FFrameSample> FrameSampleBuffer;
	TArray<FPendingSpikeWindow> PendingSpikeWindows;
	TUniquePtr<FPerfSentinelSidecarFile> FrameSamplesWriter;
	TUniquePtr<FPerfSentinelSidecarFile> RuntimeCountersWriter;
	TUniquePtr<FPerfSentinelSidecarFile> NetworkSamplesWriter;
	TUniquePtr<FPerfSentinelSidecarFile> TelemetryWriter;
	uint64 TelemetryCursor = 0;
	uint64 LastTelemetryDroppedRows = 0;
	uint64 TelemetryDroppedAtStart = 0;
	TUniquePtr<FPerfSentinelNetworkSampler> NetworkSampler;
	TUniquePtr<FPerfSentinelEventRecorder> EventRecorder;
	TUniquePtr<FWorldCensus> Census;
	/**
	 * The once-per-interval rows run on a fixed grid with their own phase (counters at 0, network a quarter, collectors half an
	 * interval later), so they never pile onto one frame.
	 */
	double NextRuntimeCounterSeconds = 0.0;
	double NextNetworkSampleSeconds = 0.0;
	double NextCollectorSampleSeconds = 0.0;
	double LastFrameSamplesHandOverSeconds = 0.0;
	double LastScreenshotTimeSeconds = -TNumericLimits<double>::Max();
	double LastSpikeEventTimeSeconds = -TNumericLimits<double>::Max();
	int32 SuppressedSpikeCount = 0;
	int32 DroppedScreenshotCount = 0;
	float WorstSuppressedFrameMs = 0.0f;
	double LastLeakSnapshotTimeSeconds = -TNumericLimits<double>::Max();
	double CaptureStartPlatformSeconds = 0.0;

	/**
	 * End-of-frame samples to skip after activation. A sample reports the previous frame's delta time, so the first two
	 * report the frame before the capture and the frame that started it (which the trace analysis leaves out too).
	 */
	int32 FrameSamplesToSkip = 0;
	bool bUnfocused = false;
	double UnfocusedStartSeconds = 0.0;
	double UnfocusedTotalSeconds = 0.0;
	int32 UnfocusedIntervalCount = 0;

	/** Aggregated per-class CPU cost harvested across spike frames (key = scope short name). */
	TMap<FString, FAggregatedScope> AggregatedScopes;
	bool bStatHarvestEnabled = false;

	/** One engine readback at a time. Encoding retains its slot until the file is written. */
	void ReapScreenshotWrites(bool bWait);
	FString PendingScreenshotPath;
	TArray<TFuture<bool>> ScreenshotWrites;
	FDelegateHandle ScreenshotCapturedHandle;

	/** Garbage-collection tracking for leak analysis. */
	FDelegateHandle PostGarbageCollectHandle;
	int32 GarbageCollectionCount = 0;
	double LastGarbageCollectPlatformSeconds = -1.0;
};
