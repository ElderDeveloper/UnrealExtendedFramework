// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "PerfSentinelRuntimeMonitor.h"

#include "PerfSentinelSettings.h"
#include "PerfSentinelEventRecorder.h"
#include "PerfSentinelNetworkSampler.h"
#include "PerfSentinelTelemetry.h"
#include "PerfSentinelCollector.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "PerfSentinelStatHarvester.h"
#include "PerfSentinelTraceController.h"

#include "Async/Async.h"
#include "Components/ActorComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/Widget.h"
#include "ContentStreaming.h"
#include "DynamicRHI.h"
#include "GenericPlatform/GenericPlatformDriver.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "HighResScreenshot.h"
#include "Misc/CommandLine.h"
#include "PipelineStateCache.h"
#include "RenderTimer.h"
#include "RHIGlobals.h"
#include "RHIStats.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "ShaderCompiler.h"
#endif
#include "ProfilingDebugging/MiscTrace.h"
#include "UObject/UObjectGlobals.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Blueprint/UserWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Level.h"
#include "Engine/LevelStreaming.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/Event.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "CoreGlobals.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UnrealClient.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectIterator.h"

#include <atomic>

/** A sidecar's file, shared by the game-thread FPerfSentinelSidecarFile and the writes it has queued. */
struct FPerfSentinelSidecarStream
{
	FString Path;
	TUniquePtr<IFileHandle> Handle;
	bool bWriteFailed = false;
};

namespace PerfSentinelSidecar
{
/** Bytes a sidecar collects before the game thread hands them to the writer thread (about two seconds of frame rows). */
constexpr int32 BlockBytes = 64 * 1024;
/** Spare blocks kept for reuse, so steady appends allocate nothing. */
constexpr int32 MaxFreeBlocks = 8;

/** One queued unit of writer work: bytes or a JSON row for a stream, closing a stream, or a task. */
struct FItem
{
	TSharedPtr<FPerfSentinelSidecarStream, ESPMode::ThreadSafe> Stream;
	TArray<uint8> Bytes;
	TSharedPtr<FJsonObject> JsonLine;
	TUniqueFunction<void(FJsonObject&)> Finish;
	TUniqueFunction<void()> Task;
	bool bClose = false;
};

void WriteBytes(FPerfSentinelSidecarStream& Stream, const uint8* Data, int64 Length)
{
	if (!Stream.Handle || !Data || Length <= 0)
	{
		return;
	}
	if (!Stream.Handle->Write(Data, Length) && !Stream.bWriteFailed)
	{
		Stream.bWriteFailed = true;
		UE_LOG(LogPerfSentinel, Warning, TEXT("PerfSentinel: Writing %s failed; later rows of this file may be missing."), *Stream.Path);
	}
}

void WriteJsonLineNow(FPerfSentinelSidecarStream& Stream, const TSharedRef<FJsonObject>& Object, FString& Scratch)
{
	Scratch.Reset();
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> JsonWriter =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Scratch);
	FJsonSerializer::Serialize(Object, JsonWriter);
	Scratch.AppendChar(TEXT('\n'));
	const FTCHARToUTF8 Utf8Line(*Scratch, Scratch.Len());
	WriteBytes(Stream, reinterpret_cast<const uint8*>(Utf8Line.Get()), Utf8Line.Length());
}

void ProcessItem(FItem& Item, FString& Scratch)
{
	if (Item.Task)
	{
		Item.Task();
	}
	if (!Item.Stream)
	{
		return;
	}
	if (Item.Bytes.Num() > 0)
	{
		WriteBytes(*Item.Stream, Item.Bytes.GetData(), Item.Bytes.Num());
	}
	if (Item.JsonLine.IsValid())
	{
		if (Item.Finish)
		{
			Item.Finish(*Item.JsonLine);
		}
		WriteJsonLineNow(*Item.Stream, Item.JsonLine.ToSharedRef(), Scratch);
	}
	if (Item.bClose)
	{
		Item.Stream->Handle.Reset();
	}
}

/** The one thread that serializes sidecar rows and writes every sidecar file during a capture, in queue order. */
class FWriterThread final : public FRunnable
{
public:
	FWriterThread()
		: WorkEvent(FPlatformProcess::GetSynchEventFromPool(false))
	{
	}

	virtual ~FWriterThread() override
	{
		FPlatformProcess::ReturnSynchEventToPool(WorkEvent);
	}

	bool Launch()
	{
		Thread.Reset(FRunnableThread::Create(this, TEXT("PerfSentinelWriter"), 256 * 1024, TPri_BelowNormal));
		return Thread.IsValid();
	}

	/** Writes what is queued, joins the thread, then writes anything queued after the thread's last look. */
	void Shutdown()
	{
		bStopping.store(true);
		WorkEvent->Trigger();
		if (Thread)
		{
			Thread->WaitForCompletion();
			Thread.Reset();
		}
		ProcessQueued();
	}

	void Push(FItem&& Item)
	{
		{
			FScopeLock Lock(&Mutex);
			Queue.Add(MoveTemp(Item));
		}
		WorkEvent->Trigger();
	}

	void TakeBlock(TArray<uint8>& OutBlock)
	{
		{
			FScopeLock Lock(&Mutex);
			if (FreeBlocks.Num() > 0)
			{
				OutBlock = FreeBlocks.Pop(EAllowShrinking::No);
				return;
			}
		}
		OutBlock.Reserve(BlockBytes);
	}

	virtual uint32 Run() override
	{
		while (true)
		{
			if (!ProcessQueued())
			{
				if (bStopping.load())
				{
					break;
				}
				WorkEvent->Wait(100);
			}
		}
		return 0;
	}

private:
	/** Writes everything queued so far; false when nothing was queued. Runs on one thread at a time. */
	bool ProcessQueued()
	{
		{
			FScopeLock Lock(&Mutex);
			Swap(Queue, Working);
		}
		if (Working.Num() == 0)
		{
			return false;
		}
		{
			// Disk waits land here, on the writer thread, instead of in the game thread's frame.
			TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_WriteSidecars);
			for (FItem& Item : Working)
			{
				ProcessItem(Item, Scratch);
			}
		}
		{
			FScopeLock Lock(&Mutex);
			for (FItem& Item : Working)
			{
				if (Item.Bytes.Max() >= BlockBytes && FreeBlocks.Num() < MaxFreeBlocks)
				{
					Item.Bytes.Reset();
					FreeBlocks.Add(MoveTemp(Item.Bytes));
				}
			}
		}
		// Rows are released here, outside the lock the game thread queues under.
		Working.Reset();
		return true;
	}

	FCriticalSection Mutex;
	TArray<FItem> Queue;
	TArray<FItem> Working;
	TArray<TArray<uint8>> FreeBlocks;
	FString Scratch;
	FEvent* WorkEvent = nullptr;
	TUniquePtr<FRunnableThread> Thread;
	std::atomic<bool> bStopping { false };
};

/** Created and destroyed on the game thread; every sidecar call comes from the game thread. */
FWriterThread* GWriter = nullptr;
}

TUniquePtr<FPerfSentinelSidecarFile> FPerfSentinelSidecarFile::Open(const FString& InPath)
{
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	PlatformFile.CreateDirectoryTree(*FPaths::GetPath(InPath));
	// Readable while open, so a capture's rows can be followed live.
	IFileHandle* Handle = PlatformFile.OpenWrite(*InPath, false, true);
	if (!Handle)
	{
		return nullptr;
	}
	TUniquePtr<FPerfSentinelSidecarFile> File(new FPerfSentinelSidecarFile());
	File->Path = InPath;
	File->Stream = MakeShared<FPerfSentinelSidecarStream, ESPMode::ThreadSafe>();
	File->Stream->Path = InPath;
	File->Stream->Handle.Reset(Handle);
	return File;
}

FPerfSentinelSidecarFile::~FPerfSentinelSidecarFile()
{
	if (!Stream)
	{
		return;
	}
	HandOverBlock();
	if (PerfSentinelSidecar::GWriter)
	{
		PerfSentinelSidecar::FItem Item;
		Item.Stream = Stream;
		Item.bClose = true;
		PerfSentinelSidecar::GWriter->Push(MoveTemp(Item));
	}
	else
	{
		Stream->Handle.Reset();
	}
	Stream.Reset();
}

void FPerfSentinelSidecarFile::Append(const ANSICHAR* Data, int32 Length)
{
	if (!Stream || !Data || Length <= 0)
	{
		return;
	}
	if (!PerfSentinelSidecar::GWriter)
	{
		HandOverBlock();
		PerfSentinelSidecar::WriteBytes(*Stream, reinterpret_cast<const uint8*>(Data), Length);
		return;
	}
	if (Block.Num() > 0 && Block.Num() + Length > PerfSentinelSidecar::BlockBytes)
	{
		HandOverBlock();
	}
	if (Block.Max() == 0)
	{
		PerfSentinelSidecar::GWriter->TakeBlock(Block);
	}
	Block.Append(reinterpret_cast<const uint8*>(Data), Length);
}

void FPerfSentinelSidecarFile::AppendJsonLine(const TSharedRef<FJsonObject>& Object, TUniqueFunction<void(FJsonObject&)>&& Finish)
{
	if (!Stream)
	{
		return;
	}
	// Bytes appended before this row are handed over first, so the file keeps the order rows were added in.
	HandOverBlock();
	if (!PerfSentinelSidecar::GWriter)
	{
		if (Finish)
		{
			Finish(*Object);
		}
		FString Scratch;
		PerfSentinelSidecar::WriteJsonLineNow(*Stream, Object, Scratch);
		return;
	}
	PerfSentinelSidecar::FItem Item;
	Item.Stream = Stream;
	Item.JsonLine = Object;
	Item.Finish = MoveTemp(Finish);
	PerfSentinelSidecar::GWriter->Push(MoveTemp(Item));
}

void FPerfSentinelSidecarFile::Flush()
{
	HandOverBlock();
}

void FPerfSentinelSidecarFile::HandOverBlock()
{
	if (!Stream || Block.Num() == 0)
	{
		return;
	}
	if (!PerfSentinelSidecar::GWriter)
	{
		PerfSentinelSidecar::WriteBytes(*Stream, Block.GetData(), Block.Num());
		Block.Reset();
		return;
	}
	PerfSentinelSidecar::FItem Item;
	Item.Stream = Stream;
	Item.Bytes = MoveTemp(Block);
	PerfSentinelSidecar::GWriter->Push(MoveTemp(Item));
	// Empty with no storage: the next Append takes a recycled block from the writer.
	Block.Empty();
}

void FPerfSentinelSidecarFile::StartWriter()
{
	if (PerfSentinelSidecar::GWriter || !FPlatformProcess::SupportsMultithreading())
	{
		return;
	}
	PerfSentinelSidecar::FWriterThread* Writer = new PerfSentinelSidecar::FWriterThread();
	if (!Writer->Launch())
	{
		delete Writer;
		UE_LOG(LogPerfSentinel, Warning, TEXT("PerfSentinel: The sidecar writer thread did not start; sidecar files are written on the game thread."));
		return;
	}
	PerfSentinelSidecar::GWriter = Writer;
}

void FPerfSentinelSidecarFile::StopWriter()
{
	PerfSentinelSidecar::FWriterThread* Writer = PerfSentinelSidecar::GWriter;
	if (!Writer)
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_StopWriter);
	Writer->Shutdown();
	PerfSentinelSidecar::GWriter = nullptr;
	delete Writer;
}

void FPerfSentinelSidecarFile::WriteJsonFile(const FString& Path, const TSharedRef<FJsonObject>& Object)
{
	RunOnWriter([Path, Object]()
	{
		FString OutputString;
		TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&OutputString);
		FJsonSerializer::Serialize(Object, Writer);
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(Path));
		if (!FFileHelper::SaveStringToFile(OutputString, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogPerfSentinel, Warning, TEXT("PerfSentinel: Failed to write %s"), *Path);
		}
	});
}

void FPerfSentinelSidecarFile::RunOnWriter(TUniqueFunction<void()>&& Task)
{
	if (!Task)
	{
		return;
	}
	if (!PerfSentinelSidecar::GWriter)
	{
		Task();
		return;
	}
	PerfSentinelSidecar::FItem Item;
	Item.Task = MoveTemp(Task);
	PerfSentinelSidecar::GWriter->Push(MoveTemp(Item));
}

namespace
{
/** Game-thread time one frame may spend on the world census before it continues next frame. */
constexpr double WorldCensusSliceSeconds = 0.0002;

/** The next time on a fixed grid after NowSeconds, so a periodic row keeps its phase even after a long frame. */
double AdvanceSchedule(double DueSeconds, double IntervalSeconds, double NowSeconds)
{
	const double Interval = FMath::Max(0.1, IntervalSeconds);
	const double Steps = FMath::FloorToDouble(FMath::Max(0.0, NowSeconds - DueSeconds) / Interval) + 1.0;
	return DueSeconds + Steps * Interval;
}

/** The levels TActorIterator visits by default (EActorIteratorFlags::OnlyActiveLevels), so counts match earlier captures. */
bool IsIteratedLevel(const ULevel* Level)
{
	const bool bVisibleOrAssociating = (Level->bIsVisible && !Level->bIsBeingRemoved) || Level->bIsAssociatingLevel || Level->bIsDisassociatingLevel;
	const FLevelCollection* const LevelCollection = Level->GetCachedLevelCollection();
	const FLevelCollection* const ActiveCollection = Level->OwningWorld ? Level->OwningWorld->GetActiveLevelCollection() : nullptr;
	const bool bInTickingCollection = !ActiveCollection || LevelCollection == ActiveCollection;
	const bool bStaticOrNoCollection = !LevelCollection || LevelCollection->GetType() == ELevelCollectionType::StaticLevels;
	return bVisibleOrAssociating && (bInTickingCollection || bStaticOrNoCollection);
}

/** Writes the TopN largest counts as [{class, count}] (runs on the writer thread). */
void SetTopClassesField(FJsonObject& Row, const TCHAR* FieldName, const TMap<FName, int32>& Counts, int32 TopN)
{
	TArray<TPair<FName, int32>> Sorted = Counts.Array();
	Sorted.Sort([](const TPair<FName, int32>& A, const TPair<FName, int32>& B) { return A.Value > B.Value; });
	TArray<TSharedPtr<FJsonValue>> Values;
	const int32 Num = FMath::Min(TopN, Sorted.Num());
	Values.Reserve(Num);
	for (int32 Index = 0; Index < Num; ++Index)
	{
		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("class"), Sorted[Index].Key.ToString());
		Entry->SetNumberField(TEXT("count"), Sorted[Index].Value);
		Values.Add(MakeShared<FJsonValueObject>(Entry));
	}
	Row.SetArrayField(FieldName, Values);
}

UWorld* GetPerfSentinelWorld()
{
	if (!GEngine)
	{
		return nullptr;
	}

	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (World && (World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Game))
		{
			return World;
		}
	}

	return GEngine->GetWorldContexts().Num() > 0 ? GEngine->GetWorldContexts()[0].World() : nullptr;
}

FString WorldTypeToString(EWorldType::Type WorldType)
{
	switch (WorldType)
	{
	case EWorldType::None:
		return TEXT("None");
	case EWorldType::Game:
		return TEXT("Game");
	case EWorldType::Editor:
		return TEXT("Editor");
	case EWorldType::PIE:
		return TEXT("PIE");
	case EWorldType::EditorPreview:
		return TEXT("EditorPreview");
	case EWorldType::GamePreview:
		return TEXT("GamePreview");
	case EWorldType::GameRPC:
		return TEXT("GameRPC");
	case EWorldType::Inactive:
		return TEXT("Inactive");
	default:
		return TEXT("Unknown");
	}
}

FString BuildConfigurationToString()
{
#if UE_BUILD_SHIPPING
	return TEXT("Shipping");
#elif UE_BUILD_TEST
	return TEXT("Test");
#elif UE_BUILD_DEBUG
	return TEXT("Debug");
#elif UE_BUILD_DEVELOPMENT
	return TEXT("Development");
#else
	return TEXT("Unknown");
#endif
}

void AddWorldCounterFields(const UWorld* World, const TSharedRef<FJsonObject>& Root)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_WorldCounters);
	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	if (Settings && Settings->CaptureProfile == EPerfSentinelCaptureProfile::LightweightBaseline)
	{
		Root->SetStringField(TEXT("world_inventory_status"), TEXT("disabled_by_profile"));
		if (World)
		{
			Root->SetNumberField(TEXT("streaming_levels_configured"), World->GetStreamingLevels().Num());
			Root->SetNumberField(TEXT("streaming_levels_loading"), World->GetNumStreamingLevelsBeingLoaded());
		}
		return;
	}
	int32 ActorCount = 0;
	int32 TickingActorCount = 0;
	int32 ComponentCount = 0;
	int32 TickingComponentCount = 0;
	int32 PrimitiveComponentCount = 0;
	int32 LoadedStreamingLevelCount = 0;
	int32 VisibleStreamingLevelCount = 0;

	if (World)
	{
		// Components are counted through their actors. Walking TObjectIterator<UActorComponent> visits every
		// UObject in the process and stalled the game thread for 10+ ms each second in editor captures.
		for (TActorIterator<AActor> It(const_cast<UWorld*>(World)); It; ++It)
		{
			++ActorCount;
			if (It->IsActorTickEnabled())
			{
				++TickingActorCount;
			}
			for (const UActorComponent* Component : It->GetComponents())
			{
				if (!Component)
				{
					continue;
				}
				++ComponentCount;
				if (Component->IsComponentTickEnabled())
				{
					++TickingComponentCount;
				}
				if (Component->IsA<UPrimitiveComponent>())
				{
					++PrimitiveComponentCount;
				}
			}
		}

		for (const ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
		{
			if (!StreamingLevel)
			{
				continue;
			}
			if (StreamingLevel->IsLevelLoaded())
			{
				++LoadedStreamingLevelCount;
			}
			if (StreamingLevel->IsLevelVisible())
			{
				++VisibleStreamingLevelCount;
			}
		}
	}

	// Live slots in the global object array: O(1), where counting with TObjectIterator walks every object.
	const int32 UObjectCount = GUObjectArray.GetObjectArrayNumMinusAvailable();

	Root->SetNumberField(TEXT("actor_count"), ActorCount);
	Root->SetNumberField(TEXT("ticking_actor_count"), TickingActorCount);
	Root->SetNumberField(TEXT("component_count"), ComponentCount);
	Root->SetNumberField(TEXT("ticking_component_count"), TickingComponentCount);
	Root->SetNumberField(TEXT("primitive_component_count"), PrimitiveComponentCount);
	Root->SetNumberField(TEXT("uobject_count"), UObjectCount);
	Root->SetStringField(TEXT("uobject_count_source"), TEXT("object_array_live_slots"));
	Root->SetNumberField(TEXT("loaded_streaming_level_count"), LoadedStreamingLevelCount);
	Root->SetNumberField(TEXT("visible_streaming_level_count"), VisibleStreamingLevelCount);
	Root->SetStringField(TEXT("world_inventory_status"), TEXT("observed"));
}

void AddMemoryFields(const TSharedRef<FJsonObject>& Root)
{
	const FPlatformMemoryStats MemoryStats = FPlatformMemory::GetStats();
	Root->SetNumberField(TEXT("memory_used_physical_bytes"), static_cast<double>(MemoryStats.UsedPhysical));
	Root->SetNumberField(TEXT("memory_peak_used_physical_bytes"), static_cast<double>(MemoryStats.PeakUsedPhysical));
	Root->SetNumberField(TEXT("memory_available_physical_bytes"), static_cast<double>(MemoryStats.AvailablePhysical));
	Root->SetNumberField(TEXT("memory_used_virtual_bytes"), static_cast<double>(MemoryStats.UsedVirtual));
	Root->SetNumberField(TEXT("memory_peak_used_virtual_bytes"), static_cast<double>(MemoryStats.PeakUsedVirtual));
}

/** CPU use, video memory, texture streaming budget and the queues that stall frames when they drain synchronously. */
void AddEngineLoadFields(const TSharedRef<FJsonObject>& Root)
{
	const FCPUTime CpuTime = FPlatformTime::GetCPUTime();
	// Process CPU over the engine's last update interval: relative to all logical cores, and to one core.
	Root->SetNumberField(TEXT("process_cpu_percent"), CpuTime.CPUTimePctRelative);
	Root->SetNumberField(TEXT("process_cpu_one_core_percent"), CpuTime.CPUTimePct);

	if (GDynamicRHI && !GUsingNullRHI)
	{
		FTextureMemoryStats TextureStats;
		RHIGetTextureMemoryStats(TextureStats);
		if (TextureStats.DedicatedVideoMemory > 0) { Root->SetNumberField(TEXT("gpu_dedicated_video_memory_bytes"), static_cast<double>(TextureStats.DedicatedVideoMemory)); }
		if (TextureStats.TotalGraphicsMemory > 0) { Root->SetNumberField(TEXT("gpu_total_graphics_memory_bytes"), static_cast<double>(TextureStats.TotalGraphicsMemory)); }
		Root->SetNumberField(TEXT("gpu_streaming_texture_bytes"), static_cast<double>(TextureStats.StreamingMemorySize));
		Root->SetNumberField(TEXT("gpu_nonstreaming_texture_bytes"), static_cast<double>(TextureStats.NonStreamingMemorySize));
		Root->SetNumberField(TEXT("gpu_texture_pool_bytes"), static_cast<double>(TextureStats.TexturePoolSize));
	}

	if (IStreamingManager::HasShutdown() == false)
	{
		const IRenderAssetStreamingManager& Streaming = IStreamingManager::Get().GetRenderAssetStreamingManager();
		// Positive over-budget means textures and meshes are held at lower mips than wanted (blur, and streaming churn).
		Root->SetNumberField(TEXT("streaming_pool_bytes"), static_cast<double>(Streaming.GetPoolSize()));
		Root->SetNumberField(TEXT("streaming_required_pool_bytes"), static_cast<double>(Streaming.GetRequiredPoolSize()));
		Root->SetNumberField(TEXT("streaming_max_ever_required_bytes"), static_cast<double>(Streaming.GetMaxEverRequired()));
		Root->SetNumberField(TEXT("streaming_over_budget_bytes"), static_cast<double>(Streaming.GetMemoryOverBudget()));
	}

	Root->SetNumberField(TEXT("async_packages_loading"), GetNumAsyncPackages());
	Root->SetNumberField(TEXT("pso_precache_requests_active"), static_cast<double>(PipelineStateCache::NumActivePrecacheRequests()));
#if WITH_EDITOR
	// Editor only: shaders and assets (textures, meshes) still compiling block a frame when something needs them now.
	Root->SetNumberField(TEXT("shader_jobs_remaining"), GShaderCompilingManager ? GShaderCompilingManager->GetNumRemainingJobs() : -1);
	Root->SetNumberField(TEXT("asset_compiles_remaining"), FAssetCompilingManager::Get().GetNumRemainingAssets());
#endif
}

/** Settings that change what frame times mean: caps, sync, resolution, upscaling and the costly renderer features. */
void AddCaptureSettingsFields(const TSharedRef<FJsonObject>& Root)
{
	TSharedRef<FJsonObject> Hardware = MakeShared<FJsonObject>();
	Hardware->SetNumberField(TEXT("physical_cores"), FPlatformMisc::NumberOfCores());
	Hardware->SetNumberField(TEXT("logical_cores"), FPlatformMisc::NumberOfCoresIncludingHyperthreads());
	Hardware->SetNumberField(TEXT("total_physical_memory_gb"), FPlatformMemory::GetConstants().TotalPhysicalGB);
	Hardware->SetStringField(TEXT("os_version"), FPlatformMisc::GetOSVersion());
	if (GDynamicRHI && !GUsingNullRHI)
	{
		const FGPUDriverInfo Driver = FPlatformMisc::GetGPUDriverInfo(GRHIAdapterName);
		if (Driver.IsValid())
		{
			Hardware->SetStringField(TEXT("gpu_driver_version"), Driver.UserDriverVersion);
			Hardware->SetStringField(TEXT("gpu_driver_internal_version"), Driver.InternalDriverVersion);
			Hardware->SetStringField(TEXT("gpu_driver_date"), Driver.DriverDate);
		}
		FTextureMemoryStats TextureStats;
		RHIGetTextureMemoryStats(TextureStats);
		if (TextureStats.DedicatedVideoMemory > 0) { Hardware->SetNumberField(TEXT("gpu_dedicated_video_memory_bytes"), static_cast<double>(TextureStats.DedicatedVideoMemory)); }
	}
	Root->SetObjectField(TEXT("hardware"), Hardware);

	TSharedRef<FJsonObject> Frame = MakeShared<FJsonObject>();
	if (GEngine)
	{
		Frame->SetBoolField(TEXT("smooth_frame_rate"), GEngine->bSmoothFrameRate);
		Frame->SetBoolField(TEXT("fixed_frame_rate"), GEngine->bUseFixedFrameRate);
		Frame->SetNumberField(TEXT("fixed_frame_rate_fps"), GEngine->FixedFrameRate);
		Frame->SetNumberField(TEXT("max_tick_rate_fps"), GEngine->GetMaxTickRate(0.0f, false));
	}
	Frame->SetBoolField(TEXT("fixed_time_step"), FApp::UseFixedTimeStep());
	Root->SetObjectField(TEXT("frame_pacing"), Frame);

	// Read by name so a missing variable (plugin not loaded, other engine version) is simply absent.
	static const TCHAR* const VariableNames[] = {
		TEXT("t.MaxFPS"), TEXT("r.VSync"), TEXT("r.VSyncEditor"), TEXT("t.IdleWhenNotForeground"),
		TEXT("r.ScreenPercentage"), TEXT("r.SecondaryScreenPercentage.GameViewport"), TEXT("r.DynamicRes.OperationMode"),
		TEXT("r.AntiAliasingMethod"), TEXT("r.TemporalAA.Upscaler"), TEXT("r.NGX.DLSS.Enable"), TEXT("r.Streamline.DLSSG.Enable"),
		TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("r.ReflectionMethod"), TEXT("r.Lumen.HardwareRayTracing"),
		TEXT("r.RayTracing"), TEXT("r.Shadow.Virtual.Enable"), TEXT("r.Nanite"), TEXT("r.VolumetricFog"),
		TEXT("r.MotionBlurQuality"), TEXT("r.Streaming.PoolSize"), TEXT("r.Streaming.LimitPoolSizeToVRAM"),
		TEXT("r.ShaderPipelineCache.Enabled"), TEXT("r.PSOPrecaching"),
		TEXT("sg.ResolutionQuality"), TEXT("sg.ViewDistanceQuality"), TEXT("sg.AntiAliasingQuality"), TEXT("sg.ShadowQuality"),
		TEXT("sg.GlobalIlluminationQuality"), TEXT("sg.ReflectionQuality"), TEXT("sg.PostProcessQuality"), TEXT("sg.TextureQuality"),
		TEXT("sg.EffectsQuality"), TEXT("sg.FoliageQuality"), TEXT("sg.ShadingQuality"), TEXT("sg.LandscapeQuality"),
		TEXT("gc.TimeBetweenPurgingPendingKillObjects"), TEXT("gc.IncrementalBeginDestroyEnabled"), TEXT("s.AsyncLoadingThreadEnabled"),
		TEXT("net.Iris.UseIrisReplication"), TEXT("net.MaxNetTickRate"), TEXT("net.UseAdaptiveNetUpdateFrequency"),
		TEXT("p.NetUsePackedMovementRPCs"), TEXT("net.AllowPIESeamlessTravel"),
	};
	TSharedRef<FJsonObject> Variables = MakeShared<FJsonObject>();
	for (const TCHAR* Name : VariableNames)
	{
		if (const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			Variables->SetStringField(Name, Variable->GetString());
		}
	}
	Root->SetObjectField(TEXT("console_variables"), Variables);
	Root->SetStringField(TEXT("command_line"), FString(FCommandLine::Get()).Left(2048));
	Root->SetBoolField(TEXT("is_editor"), GIsEditor);
}

/** Serialized and written on the writer thread during a capture; the caller must not change Object afterwards. */
void WriteJsonObjectToFile(const FString& Path, const TSharedRef<FJsonObject>& Object)
{
	FPerfSentinelSidecarFile::WriteJsonFile(Path, Object);
}

FString SlateVisibilityToString(ESlateVisibility Visibility)
{
	if (const UEnum* Enum = StaticEnum<ESlateVisibility>())
	{
		return Enum->GetNameStringByValue(static_cast<int64>(Visibility));
	}
	return FString::FromInt(static_cast<int32>(Visibility));
}
}

/**
 * Actor, component and (on the slower leak-snapshot cadence) UObject class counts, gathered a fraction of a millisecond per
 * frame. Walking every actor and component in one frame cost 1.4-3.8 ms each second (and the UObject class walk 5-16 ms every
 * thirty seconds) on the game thread. Counter rows report the last completed pass, at most about one interval old.
 */
struct FPerfSentinelRuntimeMonitor::FWorldCensus
{
	struct FCounts
	{
		int32 Actors = 0;
		int32 TickingActors = 0;
		int32 Components = 0;
		int32 TickingComponents = 0;
		int32 PrimitiveComponents = 0;
		TMap<FName, int32> ActorClasses;
		TMap<FName, int32> ComponentClasses;
		TMap<FName, int32> ObjectClasses;
		bool bClassBreakdown = false;
		double StartedSeconds = 0.0;
		double CompletedSeconds = 0.0;
		/** Game-thread time the pass took, summed over its frames, and its largest single-frame slice. */
		double WorkMs = 0.0;
		double MaxSliceMs = 0.0;
		int32 Frames = 0;

		void Restart(bool bWithClassBreakdown, double NowSeconds)
		{
			Actors = TickingActors = Components = TickingComponents = PrimitiveComponents = 0;
			ActorClasses.Reset();
			ComponentClasses.Reset();
			ObjectClasses.Reset();
			bClassBreakdown = bWithClassBreakdown;
			StartedSeconds = NowSeconds;
			CompletedSeconds = 0.0;
			WorkMs = 0.0;
			MaxSliceMs = 0.0;
			Frames = 0;
		}
	};

	enum class EPhase : uint8
	{
		Idle,
		Actors,
		Objects
	};

	FCounts Pending;
	FCounts Latest;
	bool bLatestValid = false;
	/** The latest pass's class breakdown is already in a counter row (or the pass had none). */
	bool bLatestBreakdownWritten = true;
	TWeakObjectPtr<UWorld> World;
	EPhase Phase = EPhase::Idle;
	int32 LevelIndex = 0;
	int32 ActorIndex = 0;
	int32 ObjectIndex = 0;
	double NextPassSeconds = 0.0;
	/** Passes dropped because the game world changed under them. */
	int32 AbandonedPasses = 0;
};

FPerfSentinelRuntimeMonitor::FPerfSentinelRuntimeMonitor()
{
	NetworkSampler = MakeUnique<FPerfSentinelNetworkSampler>();
	EventRecorder = MakeUnique<FPerfSentinelEventRecorder>();
	Census = MakeUnique<FWorldCensus>();
}

FString FPerfSentinelRuntimeMonitor::GetEventsPath() const
{
	return EventRecorder ? EventRecorder->GetPath() : FString();
}

int32 FPerfSentinelRuntimeMonitor::GetEventCount() const
{
	return EventRecorder ? EventRecorder->GetEventCount() : 0;
}

int32 FPerfSentinelRuntimeMonitor::GetDroppedEventCount() const
{
	return EventRecorder ? EventRecorder->GetDroppedEventCount() : 0;
}

FPerfSentinelRuntimeMonitor::~FPerfSentinelRuntimeMonitor()
{
	Deactivate();
}

void FPerfSentinelRuntimeMonitor::Activate(const FString& InSessionBaseName, const FString& InSessionOutputDirectory)
{
	Deactivate();

	SessionBaseName = FPaths::MakeValidFileName(InSessionBaseName);
	if (SessionBaseName.IsEmpty())
	{
		SessionBaseName = TEXT("PerfSentinel");
	}

	SpikeOutputDirectory = InSessionOutputDirectory;
	if (SpikeOutputDirectory.IsEmpty())
	{
		SpikeOutputDirectory = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PerfSentinel"), SessionBaseName);
	}
	SpikeOutputDirectory = FPaths::ConvertRelativePathToFull(SpikeOutputDirectory);
	FPaths::NormalizeDirectoryName(SpikeOutputDirectory);

	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	if (!PlatformFile.CreateDirectoryTree(*SpikeOutputDirectory))
	{
		UE_LOG(LogPerfSentinel, Warning, TEXT("RuntimeMonitor: Failed to create spike output directory: %s"), *SpikeOutputDirectory);
	}

	SpikesDirectory = FPaths::Combine(SpikeOutputDirectory, TEXT("spikes"));
	FPaths::NormalizeDirectoryName(SpikesDirectory);
	if (!PlatformFile.CreateDirectoryTree(*SpikesDirectory))
	{
		UE_LOG(LogPerfSentinel, Warning, TEXT("RuntimeMonitor: Failed to create spikes directory: %s"), *SpikesDirectory);
	}

	SpikeEventsPath = FPaths::Combine(SpikesDirectory, FString::Printf(TEXT("%s_spikes.ndjson"), *SessionBaseName));
	FrameSamplesPath = FPaths::Combine(SpikeOutputDirectory, FString::Printf(TEXT("%s_frames.ndjson"), *SessionBaseName));
	RuntimeContextPath = FPaths::Combine(SpikeOutputDirectory, TEXT("runtime_context.json"));
	RuntimeCountersPath = FPaths::Combine(SpikeOutputDirectory, FString::Printf(TEXT("%s_runtime_counters.ndjson"), *SessionBaseName));
	GameStatsPath = FPaths::Combine(SpikeOutputDirectory, TEXT("GameStats.json"));
	NetworkSamplesPath = FPaths::Combine(SpikeOutputDirectory, FString::Printf(TEXT("%s_network_samples.ndjson"), *SessionBaseName));
	TelemetryEventsPath = FPaths::Combine(SpikeOutputDirectory, FString::Printf(TEXT("%s_telemetry.ndjson"), *SessionBaseName));
	CollectorCatalogPath = FPaths::Combine(SpikeOutputDirectory, TEXT("collector_catalog.json"));
	FPaths::NormalizeFilename(NetworkSamplesPath);
	FPaths::NormalizeFilename(SpikeEventsPath);
	FPaths::NormalizeFilename(FrameSamplesPath);
	FPaths::NormalizeFilename(RuntimeContextPath);
	FPaths::NormalizeFilename(RuntimeCountersPath);
	FPaths::NormalizeFilename(GameStatsPath);

	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	// From here until Deactivate, sidecar rows are serialized and written on the writer thread.
	FPerfSentinelSidecarFile::StartWriter();
	FPerfSentinelCollectorRegistry::Get().InitializeBuiltins();
	FPerfSentinelCollectorRegistry::Get().ResetCapture();
	TelemetryWriter = FPerfSentinelSidecarFile::Open(TelemetryEventsPath);
	if (!TelemetryWriter) { UE_LOG(LogPerfSentinel, Warning, TEXT("RuntimeMonitor: Cannot open telemetry stream: %s"), *TelemetryEventsPath); }
	TelemetryCursor = 0;
	// Rows the history dropped before this capture are not this capture's loss: report only drops after activation.
	TelemetryDroppedAtStart = FPerfSentinelTelemetry::Get().GetUnreadDroppedRows();
	LastTelemetryDroppedRows = TelemetryDroppedAtStart;
	if (Settings && Settings->bCollectFrameSamples)
	{
		FrameSamplesWriter = FPerfSentinelSidecarFile::Open(FrameSamplesPath);
		if (!FrameSamplesWriter)
		{
			UE_LOG(LogPerfSentinel, Warning, TEXT("RuntimeMonitor: Failed to open frame sample stream: %s"), *FrameSamplesPath);
		}
	}
	if (Settings && Settings->bCollectRuntimeCounters)
	{
		RuntimeCountersWriter = FPerfSentinelSidecarFile::Open(RuntimeCountersPath);
		if (!RuntimeCountersWriter)
		{
			UE_LOG(LogPerfSentinel, Warning, TEXT("RuntimeMonitor: Failed to open runtime counter stream: %s"), *RuntimeCountersPath);
		}
	}

	if (Settings && Settings->bCollectNetworkSamples)
	{
		NetworkSamplesWriter = FPerfSentinelSidecarFile::Open(NetworkSamplesPath);
		if (!NetworkSamplesWriter) { UE_LOG(LogPerfSentinel, Warning, TEXT("RuntimeMonitor: Cannot open network sample stream: %s"), *NetworkSamplesPath); }
	}
	NetworkSampler->Reset();

	SpikeSnapshots.Reset();
	FrameSampleBuffer.Reset();
	PendingSpikeWindows.Reset();
	AggregatedScopes.Reset();
	PendingScreenshotPath.Reset();
	LastScreenshotTimeSeconds = -TNumericLimits<double>::Max();
	LastSpikeEventTimeSeconds = -TNumericLimits<double>::Max();
	SuppressedSpikeCount = 0;
	DroppedScreenshotCount = 0;
	WorstSuppressedFrameMs = 0.0f;
	CaptureStartPlatformSeconds = FPlatformTime::Seconds();
	// The first per-class snapshot walks every UObject. Start it two seconds in, not on the first frame, so it does not
	// pile onto the trace start-up frames (it is time-sliced across frames as well).
	LastLeakSnapshotTimeSeconds = CaptureStartPlatformSeconds - (Settings ? FMath::Max(0.5, static_cast<double>(Settings->LeakSnapshotIntervalSeconds)) : 30.0) + 2.0;
	// Counter rows at the interval's start, network samples a quarter and collector snapshots half an interval later.
	NextRuntimeCounterSeconds = CaptureStartPlatformSeconds;
	NextNetworkSampleSeconds = CaptureStartPlatformSeconds + 0.25 * (Settings ? FMath::Max(0.1, static_cast<double>(Settings->NetworkSampleIntervalSeconds)) : 1.0);
	NextCollectorSampleSeconds = CaptureStartPlatformSeconds + 0.5 * (Settings ? FMath::Max(0.1, static_cast<double>(Settings->CollectorIntervalSeconds)) : 1.0);
	LastFrameSamplesHandOverSeconds = CaptureStartPlatformSeconds;
	*Census = FWorldCensus();
	GarbageCollectionCount = 0;
	LastGarbageCollectPlatformSeconds = -1.0;
	FrameSamplesToSkip = 2;
	bUnfocused = false;
	UnfocusedStartSeconds = 0.0;
	UnfocusedTotalSeconds = 0.0;
	UnfocusedIntervalCount = 0;
	if (Settings && Settings->bRecordEngineEvents && EventRecorder)
	{
		FString EventsPath = FPaths::Combine(SpikeOutputDirectory, FString::Printf(TEXT("%s_events.ndjson"), *SessionBaseName));
		FPaths::NormalizeFilename(EventsPath);
		EventRecorder->Start(EventsPath, CaptureStartPlatformSeconds);
	}
	bActive = true;
	UpdateFocusState(CaptureStartPlatformSeconds);

	// Force the engine stats system to collect per-frame scope data so spike-frame cost can be attributed.
	bStatHarvestEnabled = Settings && Settings->bHarvestRuntimeStats && FPerfSentinelStatHarvester::IsAvailable();
	if (bStatHarvestEnabled)
	{
		FPerfSentinelStatHarvester::Enable();
	}

	PostGarbageCollectHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddRaw(this, &FPerfSentinelRuntimeMonitor::HandlePostGarbageCollect);

	// One whole pass now, in the frame that starts the capture (the analysis leaves that frame out), so the first counter row
	// already has world counts; later passes are time-sliced.
	if (Settings)
	{
		StepWorldCensus(*Settings, CaptureStartPlatformSeconds, true);
	}

	WriteRuntimeContext();
	WriteGameStats();
	TSharedRef<FJsonObject> Catalog = FPerfSentinelCollectorRegistry::Get().GetCatalog();
	Catalog->SetObjectField(TEXT("telemetry_history"), FPerfSentinelTelemetry::Get().GetCoverage());
	Catalog->SetStringField(TEXT("capture_profile"), Settings && Settings->CaptureProfile == EPerfSentinelCaptureProfile::LightweightBaseline ? TEXT("lightweight_baseline") : TEXT("configured_profile"));
	Catalog->SetBoolField(TEXT("detailed_collectors_enabled"), Settings && Settings->bEnableDetailedCollectors && Settings->CaptureProfile != EPerfSentinelCaptureProfile::LightweightBaseline);
	WriteJsonObjectToFile(CollectorCatalogPath, Catalog);
	FlushTelemetry(false);

	EndFrameHandle = FCoreDelegates::OnEndFrame.AddRaw(this, &FPerfSentinelRuntimeMonitor::HandleEndFrame);

	UE_LOG(LogPerfSentinel, Log, TEXT("RuntimeMonitor: Activated for session %s (stat harvest: %s)"),
		*SessionBaseName, bStatHarvestEnabled ? TEXT("on") : TEXT("off/unavailable"));
}

void FPerfSentinelRuntimeMonitor::Deactivate()
{
	if (EndFrameHandle.IsValid())
	{
		FCoreDelegates::OnEndFrame.Remove(EndFrameHandle);
		EndFrameHandle.Reset();
	}

	if (ScreenshotCapturedHandle.IsValid())
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotCapturedHandle);
		ScreenshotCapturedHandle.Reset();
		if (!GIsHighResScreenshot && FScreenshotRequest::IsScreenshotRequested()
			&& !PendingScreenshotPath.IsEmpty() && FScreenshotRequest::GetFilename() == PendingScreenshotPath)
		{
			FScreenshotRequest::Reset();
			++DroppedScreenshotCount;
		}
	}
	// A worker must not outlive the module or the capture report that refers to its output.
	ReapScreenshotWrites(true);

	if (PostGarbageCollectHandle.IsValid())
	{
		FCoreUObjectDelegates::GetPostGarbageCollect().Remove(PostGarbageCollectHandle);
		PostGarbageCollectHandle.Reset();
	}

	if (bStatHarvestEnabled)
	{
		FPerfSentinelStatHarvester::Disable();
		bStatHarvestEnabled = false;
	}

	if (bActive)
	{
		if (bUnfocused)
		{
			EndUnfocused(FPlatformTime::Seconds());
		}
		if (EventRecorder)
		{
			EventRecorder->Stop(FPlatformTime::Seconds());
		}
		FlushTelemetry(true);
		FlushSpikeWindows(true);
		WriteGameStats();
		UE_LOG(LogPerfSentinel, Log, TEXT("RuntimeMonitor: Deactivated with %d spike event(s)."), SpikeSnapshots.Num());
	}

	PendingScreenshotPath.Reset();
	FrameSamplesWriter.Reset();
	RuntimeCountersWriter.Reset();
	NetworkSamplesWriter.Reset();
	TelemetryWriter.Reset();
	NetworkSampler->Reset();
	// Every sidecar is complete on disk once this returns. The trace has already stopped, so the wait is outside the capture.
	FPerfSentinelSidecarFile::StopWriter();
	bActive = false;
}

bool FPerfSentinelRuntimeMonitor::CaptureManualSpike()
{
	if (!bActive)
	{
		UE_LOG(LogPerfSentinel, Warning, TEXT("CaptureManualSpike: Runtime monitor is not active."));
		return false;
	}

	return CaptureSpike(FApp::GetDeltaTime() * 1000.0f, true);
}

void FPerfSentinelRuntimeMonitor::HandleEndFrame()
{
	// Rendering may have consumed a request without broadcasting the bitmap (HDR, disabled delegate).
	if (ScreenshotCapturedHandle.IsValid() && !FScreenshotRequest::IsScreenshotRequested())
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotCapturedHandle);
		ScreenshotCapturedHandle.Reset();
		PendingScreenshotPath.Reset();
	}
	if (!bActive)
	{
		return;
	}

	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	if (!Settings)
	{
		return;
	}

	// UE 5.6 does not scope FCoreDelegates::OnEndFrame, so without this every PerfSentinel cost (and any wait inside it) showed
	// in the trace as unscoped time directly under FEngineLoop::Tick.
	TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_EndFrame);
	const float FrameTimeMs = FApp::GetDeltaTime() * 1000.0f;
	const double NowSeconds = FPlatformTime::Seconds();
	UpdateFocusState(NowSeconds);
	if (EventRecorder && EventRecorder->IsRecording())
	{
		EventRecorder->Tick(GetPerfSentinelWorld(), NowSeconds);
	}
	StepWorldCensus(*Settings, NowSeconds);
	if (FrameSamplesToSkip > 0)
	{
		--FrameSamplesToSkip;
	}
	else
	{
		RecordFrameSample(*Settings);
	}
	if (NowSeconds >= NextCollectorSampleSeconds)
	{
		// The due time, not the frame's time, keeps each collector's own cadence check on the same fixed grid.
		const double DueSeconds = NextCollectorSampleSeconds;
		FPerfSentinelTelemetry::Get().Record(FPerfSentinelCollectorRegistry::Get().Sample(DueSeconds, *Settings));
		NextCollectorSampleSeconds = AdvanceSchedule(DueSeconds, Settings->CollectorIntervalSeconds, NowSeconds);
	}
	FlushTelemetry(false);
	FlushSpikeWindows(false);

	// Collection comes first: spike handling only runs when asked for, and never while another
	// application has focus, where slow frames come from the OS and throttling rather than the game.
	if (Settings->bRecordSpikeEvents && !bUnfocused && FrameTimeMs >= Settings->ScreenshotSpikeThresholdMs)
	{
		CaptureSpike(FrameTimeMs, false);
	}
}

void FPerfSentinelRuntimeMonitor::UpdateFocusState(double NowSeconds)
{
	const bool bForeground = FPlatformApplicationMisc::IsThisApplicationForeground();
	if (!bForeground && !bUnfocused)
	{
		BeginUnfocused(NowSeconds);
	}
	else if (bForeground && bUnfocused)
	{
		EndUnfocused(NowSeconds);
	}
}

void FPerfSentinelRuntimeMonitor::BeginUnfocused(double NowSeconds)
{
	bUnfocused = true;
	UnfocusedStartSeconds = NowSeconds;
	++UnfocusedIntervalCount;
	TRACE_BOOKMARK(TEXT("PerfSentinel.Unfocused.Begin"));
	TRACE_BEGIN_REGION(TEXT("PerfSentinel Unfocused"));
	if (EventRecorder)
	{
		EventRecorder->RecordFocusChange(false, NowSeconds);
	}
	UE_LOG(LogPerfSentinel, Log, TEXT("RuntimeMonitor: Another application has focus; frames are marked unfocused until focus returns."));
}

void FPerfSentinelRuntimeMonitor::EndUnfocused(double NowSeconds)
{
	bUnfocused = false;
	UnfocusedTotalSeconds += FMath::Max(0.0, NowSeconds - UnfocusedStartSeconds);
	TRACE_END_REGION(TEXT("PerfSentinel Unfocused"));
	TRACE_BOOKMARK(TEXT("PerfSentinel.Unfocused.End"));
	if (EventRecorder)
	{
		EventRecorder->RecordFocusChange(true, NowSeconds);
	}
	UE_LOG(LogPerfSentinel, Log, TEXT("RuntimeMonitor: Focus returned after %.1f s."), NowSeconds - UnfocusedStartSeconds);
}

void FPerfSentinelRuntimeMonitor::RecordFrameSample(const UPerfSentinelSettings& Settings)
{
	FFrameSample Sample;
	Sample.Timestamp = FDateTime::UtcNow();
	Sample.PlatformSeconds = FPlatformTime::Seconds();
	Sample.AppSeconds = FApp::GetCurrentTime();
	Sample.FrameNumber = static_cast<int64>(GFrameCounter);
	Sample.FrameTimeMs = FApp::GetDeltaTime() * 1000.0f;
	Sample.IdleMs = static_cast<float>(FApp::GetIdleTime() * 1000.0);
	Sample.bForeground = !bUnfocused;
	Sample.DrawCalls = GNumDrawCallsRHI[0];
	Sample.PrimitivesDrawn = GNumPrimitivesDrawnRHI[0];
	FillThreadTimings(Sample);

	if (Settings.bCollectFrameSamples)
	{
		AppendFrameSample(Sample);
	}

	if (Settings.bWriteSpikeWindows)
	{
		FrameSampleBuffer.Add(Sample);
		// Trim about once a second rather than every frame: each trim shifts the whole buffer.
		const float RetentionSeconds = Settings.SpikeWindowPreSeconds + Settings.SpikeWindowPostSeconds + 1.0f;
		if (Sample.PlatformSeconds - FrameSampleBuffer[0].PlatformSeconds > FMath::Max(0.0f, RetentionSeconds) + 1.0)
		{
			PruneFrameSampleBuffer(Sample.PlatformSeconds, RetentionSeconds);
		}
	}

	if (Settings.bCollectNetworkSamples && NetworkSamplesWriter && Sample.PlatformSeconds >= NextNetworkSampleSeconds)
	{
		AppendNetworkSample(Sample, Settings);
		NextNetworkSampleSeconds = AdvanceSchedule(NextNetworkSampleSeconds, Settings.NetworkSampleIntervalSeconds, Sample.PlatformSeconds);
	}

	if (Settings.bCollectRuntimeCounters && Sample.PlatformSeconds >= NextRuntimeCounterSeconds)
	{
		AppendRuntimeCounters(Sample);
		NextRuntimeCounterSeconds = AdvanceSchedule(NextRuntimeCounterSeconds, Settings.RuntimeCounterIntervalSeconds, Sample.PlatformSeconds);
	}

	// Frame rows reach the writer thread at least once a second, so a crash loses at most about a second of them.
	if (FrameSamplesWriter && Sample.PlatformSeconds - LastFrameSamplesHandOverSeconds >= 1.0)
	{
		FrameSamplesWriter->Flush();
		LastFrameSamplesHandOverSeconds = Sample.PlatformSeconds;
	}
}

void FPerfSentinelRuntimeMonitor::FillThreadTimings(FFrameSample& Sample)
{
	// Same global counters that drive `stat unit`. Values are cycles; convert to ms.
	Sample.GameThreadMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	Sample.RenderThreadMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	Sample.RhiThreadMs = FPlatformTime::ToMilliseconds(GRHIThreadTime);
	Sample.GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
}

void FPerfSentinelRuntimeMonitor::AppendFrameSample(const FFrameSample& Sample)
{
	if (!FrameSamplesWriter)
	{
		return;
	}

	// One row a frame: formatted on the stack and copied into the sidecar's block, no JSON object and no heap allocation.
	ANSICHAR Line[768];
	const int32 Length = FormatFrameSampleLine(Line, UE_ARRAY_COUNT(Line), Sample);
	if (Length > 0)
	{
		FrameSamplesWriter->Append(Line, Length);
	}
}

int32 FPerfSentinelRuntimeMonitor::FormatFrameSampleLine(ANSICHAR* Out, int32 Capacity, const FFrameSample& Sample, int64 SpikeFrameNumber)
{
	if (!Out || Capacity <= 0)
	{
		return 0;
	}
	// JSON has no NaN or infinity; -1 is what the samples already use for "not measured".
	auto Finite = [](double Value) { return FMath::IsFinite(Value) ? Value : -1.0; };
	// Snprintf returns -1 when the text does not fit; keep -1 once any part failed.
	auto Advance = [](int32 Length, int32 Written) { return (Length < 0 || Written < 0) ? -1 : Length + Written; };

	int32 Year = 0;
	int32 Month = 0;
	int32 Day = 0;
	Sample.Timestamp.GetDate(Year, Month, Day);
	// Same fields and ISO-8601 timestamp as the JSON objects this replaced; numbers keep float/double round-trip precision.
	int32 Length = FCStringAnsi::Snprintf(Out, Capacity,
		"{\"timestamp\":\"%04d-%02d-%02dT%02d:%02d:%02d.%03dZ\",\"source\":\"runtime_monitor\",\"platform_seconds\":%.17g,\"app_seconds\":%.17g,"
		"\"frame_number\":%lld,\"frame_time_ms\":%.9g,\"delta_seconds\":%.9g,\"game_thread_ms\":%.9g,\"render_thread_ms\":%.9g,"
		"\"rhi_thread_ms\":%.9g,\"gpu_ms\":%.9g,\"idle_ms\":%.9g",
		Year, Month, Day, Sample.Timestamp.GetHour(), Sample.Timestamp.GetMinute(), Sample.Timestamp.GetSecond(), Sample.Timestamp.GetMillisecond(),
		Finite(Sample.PlatformSeconds), Finite(Sample.AppSeconds), static_cast<long long>(Sample.FrameNumber),
		Finite(Sample.FrameTimeMs), Finite(static_cast<double>(Sample.FrameTimeMs) / 1000.0), Finite(Sample.GameThreadMs),
		Finite(Sample.RenderThreadMs), Finite(Sample.RhiThreadMs), Finite(Sample.GpuMs), Finite(Sample.IdleMs));
	if (Length >= 0 && Sample.DrawCalls >= 0)
	{
		Length = Advance(Length, FCStringAnsi::Snprintf(Out + Length, Capacity - Length, ",\"draw_calls\":%d", Sample.DrawCalls));
	}
	if (Length >= 0 && Sample.PrimitivesDrawn >= 0)
	{
		Length = Advance(Length, FCStringAnsi::Snprintf(Out + Length, Capacity - Length, ",\"primitives\":%d", Sample.PrimitivesDrawn));
	}
	if (Length >= 0 && SpikeFrameNumber >= 0)
	{
		Length = Advance(Length, FCStringAnsi::Snprintf(Out + Length, Capacity - Length, ",\"spike_frame_number\":%lld", static_cast<long long>(SpikeFrameNumber)));
	}
	if (Length >= 0)
	{
		Length = Advance(Length, FCStringAnsi::Snprintf(Out + Length, Capacity - Length, ",\"app_foreground\":%s}\n", Sample.bForeground ? "true" : "false"));
	}
	return Length > 0 ? Length : 0;
}

void FPerfSentinelRuntimeMonitor::StepWorldCensus(const UPerfSentinelSettings& Settings, double NowSeconds, bool bUnbounded)
{
	if (!Census || !Settings.bCollectRuntimeCounters || Settings.CaptureProfile == EPerfSentinelCaptureProfile::LightweightBaseline)
	{
		return;
	}

	FWorldCensus& State = *Census;
	UWorld* World = GetPerfSentinelWorld();
	// Do not re-label the previous world's completed pass with the destination map.
	if (!World || State.World.Get() != World)
	{
		if (State.Phase != FWorldCensus::EPhase::Idle || !State.bLatestBreakdownWritten)
		{
			++State.AbandonedPasses;
		}
		State.bLatestValid = false;
		State.bLatestBreakdownWritten = true;
		State.Phase = FWorldCensus::EPhase::Idle;
		State.NextPassSeconds = NowSeconds;
		State.World = World;
	}
	if (State.Phase == FWorldCensus::EPhase::Idle)
	{
		// Allow the next counter row to consume a completed class census before another pass replaces it.
		if (!World || !State.bLatestBreakdownWritten || NowSeconds < State.NextPassSeconds)
		{
			return;
		}
		const double LeakIntervalSeconds = FMath::Max(0.5, static_cast<double>(Settings.LeakSnapshotIntervalSeconds));
		const bool bClassBreakdown = !bUnbounded && Settings.bCollectPerClassBreakdown && NowSeconds - LastLeakSnapshotTimeSeconds >= LeakIntervalSeconds;
		State.Pending.Restart(bClassBreakdown, NowSeconds);
		State.World = World;
		State.Phase = FWorldCensus::EPhase::Actors;
		State.LevelIndex = 0;
		State.ActorIndex = 0;
		State.ObjectIndex = 0;
		State.NextPassSeconds = NowSeconds + FMath::Max(0.1, static_cast<double>(Settings.RuntimeCounterIntervalSeconds));
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_WorldCensus);
	const double SliceStarted = FPlatformTime::Seconds();
	const double Deadline = bUnbounded ? TNumericLimits<double>::Max() : SliceStarted + WorldCensusSliceSeconds;
	FWorldCensus::FCounts& Counts = State.Pending;
	bool bOutOfTime = false;

	if (State.Phase == FWorldCensus::EPhase::Actors)
	{
		// Level actor arrays, read by index, so the walk can stop at the time budget and resume next frame. Components are
		// counted through their actors; a TObjectIterator<UActorComponent> walk visits every UObject in the process.
		const TArray<ULevel*>& Levels = World->GetLevels();
		while (!bOutOfTime && State.LevelIndex < Levels.Num())
		{
			const ULevel* Level = Levels[State.LevelIndex];
			if (!Level || !IsIteratedLevel(Level))
			{
				++State.LevelIndex;
				State.ActorIndex = 0;
				continue;
			}
			const bool bPersistentLevel = Level == World->PersistentLevel;
			while (State.ActorIndex < Level->Actors.Num())
			{
				const AActor* Actor = Level->Actors[State.ActorIndex++];
				// Like TActorIterator: live actors only, and only the persistent level's world settings.
				if (IsValid(Actor) && (bPersistentLevel || !Actor->IsA<AWorldSettings>()))
				{
					++Counts.Actors;
					Counts.TickingActors += Actor->IsActorTickEnabled() ? 1 : 0;
					if (Counts.bClassBreakdown)
					{
						++Counts.ActorClasses.FindOrAdd(Actor->GetClass()->GetFName());
					}
					for (const UActorComponent* Component : Actor->GetComponents())
					{
						if (!Component)
						{
							continue;
						}
						++Counts.Components;
						Counts.TickingComponents += Component->IsComponentTickEnabled() ? 1 : 0;
						Counts.PrimitiveComponents += Component->IsA<UPrimitiveComponent>() ? 1 : 0;
						if (Counts.bClassBreakdown)
						{
							++Counts.ComponentClasses.FindOrAdd(Component->GetClass()->GetFName());
						}
					}
				}
				if ((State.ActorIndex & 31) == 0 && FPlatformTime::Seconds() >= Deadline)
				{
					bOutOfTime = true;
					break;
				}
			}
			if (!bOutOfTime)
			{
				++State.LevelIndex;
				State.ActorIndex = 0;
			}
		}
		if (!bOutOfTime)
		{
			State.Phase = Counts.bClassBreakdown ? FWorldCensus::EPhase::Objects : FWorldCensus::EPhase::Idle;
		}
	}

	if (!bOutOfTime && State.Phase == FWorldCensus::EPhase::Objects)
	{
		// The global object array by index, with the exclusions TObjectIterator<UObject> applies. The array lock is held for
		// one slice only, never across frames.
		const EInternalObjectFlags ExcludedFlags = GetObjectIteratorDefaultInternalExclusionFlags(EInternalObjectFlags::None);
		GUObjectArray.LockInternalArray();
		const int32 NumObjects = GUObjectArray.GetObjectArrayNum();
		while (State.ObjectIndex < NumObjects)
		{
			FUObjectItem* Item = GUObjectArray.IndexToObject(State.ObjectIndex++);
			const UObject* Object = Item ? static_cast<const UObject*>(Item->GetObject()) : nullptr;
			if (Object && !Item->HasAnyFlags(ExcludedFlags) && !Object->HasAnyFlags(RF_ClassDefaultObject))
			{
				if (const UClass* Class = Object->GetClass())
				{
					++Counts.ObjectClasses.FindOrAdd(Class->GetFName());
				}
			}
			if ((State.ObjectIndex & 255) == 0 && FPlatformTime::Seconds() >= Deadline)
			{
				bOutOfTime = true;
				break;
			}
		}
		GUObjectArray.UnlockInternalArray();
		if (!bOutOfTime)
		{
			State.Phase = FWorldCensus::EPhase::Idle;
		}
	}

	const double SliceMs = (FPlatformTime::Seconds() - SliceStarted) * 1000.0;
	Counts.WorkMs += SliceMs;
	Counts.MaxSliceMs = FMath::Max(Counts.MaxSliceMs, SliceMs);
	++Counts.Frames;
	if (State.Phase == FWorldCensus::EPhase::Idle)
	{
		Counts.CompletedSeconds = FPlatformTime::Seconds();
		Swap(State.Latest, State.Pending);
		State.bLatestValid = true;
		State.bLatestBreakdownWritten = !State.Latest.bClassBreakdown;
	}
}

void FPerfSentinelRuntimeMonitor::AddWorldCensusFields(const UWorld* World, const TSharedRef<FJsonObject>& Root, TUniqueFunction<void(FJsonObject&)>& OutFinish)
{
	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	if (Settings && Settings->CaptureProfile == EPerfSentinelCaptureProfile::LightweightBaseline)
	{
		Root->SetStringField(TEXT("world_inventory_status"), TEXT("disabled_by_profile"));
		if (World)
		{
			Root->SetNumberField(TEXT("streaming_levels_configured"), World->GetStreamingLevels().Num());
			Root->SetNumberField(TEXT("streaming_levels_loading"), World->GetNumStreamingLevelsBeingLoaded());
		}
		return;
	}

	int32 LoadedStreamingLevelCount = 0;
	int32 VisibleStreamingLevelCount = 0;
	if (World)
	{
		for (const ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
		{
			if (StreamingLevel)
			{
				LoadedStreamingLevelCount += StreamingLevel->IsLevelLoaded() ? 1 : 0;
				VisibleStreamingLevelCount += StreamingLevel->IsLevelVisible() ? 1 : 0;
			}
		}
	}
	// Live slots in the global object array: O(1), where counting with TObjectIterator walks every object.
	Root->SetNumberField(TEXT("uobject_count"), GUObjectArray.GetObjectArrayNumMinusAvailable());
	Root->SetStringField(TEXT("uobject_count_source"), TEXT("object_array_live_slots"));
	Root->SetNumberField(TEXT("loaded_streaming_level_count"), LoadedStreamingLevelCount);
	Root->SetNumberField(TEXT("visible_streaming_level_count"), VisibleStreamingLevelCount);

	FWorldCensus& State = *Census;
	if (!World || !State.bLatestValid || State.World.Get() != World)
	{
		Root->SetStringField(TEXT("world_inventory_status"), TEXT("pending_first_pass"));
		return;
	}
	const FWorldCensus::FCounts& Latest = State.Latest;
	Root->SetNumberField(TEXT("actor_count"), Latest.Actors);
	Root->SetNumberField(TEXT("ticking_actor_count"), Latest.TickingActors);
	Root->SetNumberField(TEXT("component_count"), Latest.Components);
	Root->SetNumberField(TEXT("ticking_component_count"), Latest.TickingComponents);
	Root->SetNumberField(TEXT("primitive_component_count"), Latest.PrimitiveComponents);
	Root->SetStringField(TEXT("world_inventory_status"), TEXT("observed"));
	Root->SetStringField(TEXT("world_inventory_method"), TEXT("time_sliced_level_actor_walk"));
	Root->SetNumberField(TEXT("world_census_age_seconds"), FMath::Max(0.0, FPlatformTime::Seconds() - Latest.CompletedSeconds));
	Root->SetNumberField(TEXT("world_census_start_platform_seconds"), Latest.StartedSeconds);
	Root->SetNumberField(TEXT("world_census_end_platform_seconds"), Latest.CompletedSeconds);
	Root->SetNumberField(TEXT("world_census_ms"), Latest.WorkMs);
	Root->SetNumberField(TEXT("world_census_max_slice_ms"), Latest.MaxSliceMs);
	Root->SetNumberField(TEXT("world_census_frames"), Latest.Frames);
	Root->SetNumberField(TEXT("world_census_abandoned_passes"), State.AbandonedPasses);

	if (State.bLatestBreakdownWritten)
	{
		return;
	}
	State.bLatestBreakdownWritten = true;
	LastLeakSnapshotTimeSeconds = Latest.StartedSeconds;
	Root->SetBoolField(TEXT("has_class_breakdown"), true);
	// Streaming-level contents (names), to detect load/unload churn.
	if (World)
	{
		TArray<TSharedPtr<FJsonValue>> LoadedLevels;
		TArray<TSharedPtr<FJsonValue>> VisibleLevels;
		for (const ULevelStreaming* StreamingLevel : World->GetStreamingLevels())
		{
			if (!StreamingLevel)
			{
				continue;
			}
			const FString LevelName = StreamingLevel->GetWorldAssetPackageName();
			if (StreamingLevel->IsLevelLoaded())
			{
				LoadedLevels.Add(MakeShared<FJsonValueString>(LevelName));
			}
			if (StreamingLevel->IsLevelVisible())
			{
				VisibleLevels.Add(MakeShared<FJsonValueString>(LevelName));
			}
		}
		Root->SetArrayField(TEXT("loaded_streaming_levels"), LoadedLevels);
		Root->SetArrayField(TEXT("visible_streaming_levels"), VisibleLevels);
	}
	// Sorting and naming the classes needs no UObject, so it runs on the writer thread with the row.
	const int32 TopN = Settings ? FMath::Max(1, Settings->PerClassTopN) : 25;
	OutFinish = [TopN, ActorClasses = MoveTemp(State.Latest.ActorClasses), ComponentClasses = MoveTemp(State.Latest.ComponentClasses),
		ObjectClasses = MoveTemp(State.Latest.ObjectClasses)](FJsonObject& Row)
	{
		SetTopClassesField(Row, TEXT("actor_classes"), ActorClasses, TopN);
		SetTopClassesField(Row, TEXT("component_classes"), ComponentClasses, TopN);
		SetTopClassesField(Row, TEXT("uobject_classes"), ObjectClasses, TopN);
	};
}

void FPerfSentinelRuntimeMonitor::AppendRuntimeCounters(const FFrameSample& Sample)
{
	if (!RuntimeCountersWriter)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_RuntimeCounters);
	const double CollectorStarted = FPlatformTime::Seconds();
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("timestamp"), Sample.Timestamp.ToIso8601());
	Root->SetNumberField(TEXT("platform_seconds"), Sample.PlatformSeconds);
	Root->SetNumberField(TEXT("app_seconds"), Sample.AppSeconds);
	Root->SetNumberField(TEXT("frame_number"), static_cast<double>(Sample.FrameNumber));
	Root->SetNumberField(TEXT("frame_time_ms"), Sample.FrameTimeMs);
	Root->SetNumberField(TEXT("delta_seconds"), FApp::GetDeltaTime());
	Root->SetNumberField(TEXT("game_thread_ms"), Sample.GameThreadMs);
	Root->SetNumberField(TEXT("render_thread_ms"), Sample.RenderThreadMs);
	Root->SetNumberField(TEXT("rhi_thread_ms"), Sample.RhiThreadMs);
	Root->SetNumberField(TEXT("gpu_ms"), Sample.GpuMs);
	Root->SetBoolField(TEXT("app_foreground"), Sample.bForeground);

	// Garbage-collection tracking (cheap, every counter line) for leak analysis.
	Root->SetNumberField(TEXT("gc_count"), GarbageCollectionCount);
	Root->SetNumberField(TEXT("time_since_last_gc_seconds"),
		LastGarbageCollectPlatformSeconds >= 0.0 ? (Sample.PlatformSeconds - LastGarbageCollectPlatformSeconds) : -1.0);

	UWorld* World = GetPerfSentinelWorld();
	if (World)
	{
		Root->SetStringField(TEXT("map_name"), World->GetMapName());
		Root->SetStringField(TEXT("world_type"), WorldTypeToString(World->WorldType));
	}
	// World counts come from the time-sliced census; the per-class breakdown (on its slower cadence) rides on the first row
	// after its pass completes, sorted and named on the writer thread.
	TUniqueFunction<void(FJsonObject&)> FinishOnWriter;
	AddWorldCensusFields(World, Root, FinishOnWriter);
	AddMemoryFields(Root);
	AddEngineLoadFields(Root);
	if (World)
	{
		Root->SetNumberField(TEXT("streaming_levels_loading"), World->GetNumStreamingLevelsBeingLoaded());
	}

	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	Root->SetStringField(TEXT("per_class_breakdown_status"), Settings && Settings->CaptureProfile == EPerfSentinelCaptureProfile::LightweightBaseline ? TEXT("disabled_by_profile") : (Settings && Settings->bCollectPerClassBreakdown ? TEXT("scheduled") : TEXT("disabled_by_settings")));

	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		const FIntPoint ViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();
		Root->SetNumberField(TEXT("viewport_width"), ViewportSize.X);
		Root->SetNumberField(TEXT("viewport_height"), ViewportSize.Y);
	}

	// This row's own game-thread cost on its frame; the census slices are reported separately (world_census_*).
	Root->SetNumberField(TEXT("collector_overhead_ms"), (FPlatformTime::Seconds() - CollectorStarted) * 1000.0);
	RuntimeCountersWriter->AppendJsonLine(Root, MoveTemp(FinishOnWriter));
}

void FPerfSentinelRuntimeMonitor::AppendNetworkSample(const FFrameSample& Sample, const UPerfSentinelSettings& Settings)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_NetworkSample);
	const double CollectorStarted = FPlatformTime::Seconds();
	TSharedRef<FJsonObject> Root = NetworkSampler->Sample(Sample.PlatformSeconds, Settings);
	Root->SetStringField(TEXT("timestamp"), Sample.Timestamp.ToIso8601());
	Root->SetNumberField(TEXT("platform_seconds"), Sample.PlatformSeconds);
	Root->SetNumberField(TEXT("capture_elapsed_seconds"), Sample.PlatformSeconds - CaptureStartPlatformSeconds);
	Root->SetNumberField(TEXT("frame_number"), static_cast<double>(Sample.FrameNumber));
	Root->SetNumberField(TEXT("frame_time_ms"), Sample.FrameTimeMs);
	Root->SetNumberField(TEXT("game_thread_ms"), Sample.GameThreadMs);
	Root->SetNumberField(TEXT("collector_overhead_ms"), (FPlatformTime::Seconds() - CollectorStarted) * 1000.0);
	WriteJsonLine(NetworkSamplesWriter.Get(), Root);
}

void FPerfSentinelRuntimeMonitor::FlushTelemetry(bool bFinal)
{
	if (!TelemetryWriter) { return; }
	TRACE_CPUPROFILER_EVENT_SCOPE(PerfSentinel_TelemetryFlush);
	const double Started = FPlatformTime::Seconds();
	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	const int32 MaxRows = Settings ? FMath::Clamp(Settings->MaxCollectorRows, 1, 4096) : 256;
	bool bLimited = false;
	for (int32 Batch = 0; Batch < (bFinal ? 64 : 1); ++Batch)
	{
		TArray<TSharedPtr<FJsonObject>> Rows;
		uint64 DroppedRows = 0;
		FPerfSentinelTelemetry::Get().ReadSince(TelemetryCursor, MaxRows, Rows, DroppedRows);
		for (const TSharedPtr<FJsonObject>& Row : Rows)
		{
			if (!Row.IsValid()) { continue; }
			Row->SetNumberField(TEXT("capture_elapsed_seconds"), Row->GetNumberField(TEXT("platform_seconds")) - CaptureStartPlatformSeconds);
			WriteJsonLine(TelemetryWriter.Get(), Row.ToSharedRef());
		}
		if (DroppedRows != LastTelemetryDroppedRows)
		{
			TSharedRef<FJsonObject> Coverage = MakeShared<FJsonObject>();
			Coverage->SetStringField(TEXT("event_type"), TEXT("coverage"));
			Coverage->SetStringField(TEXT("source"), TEXT("telemetry_history"));
			Coverage->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
			Coverage->SetStringField(TEXT("timebase"), TEXT("process_platform_seconds"));
			Coverage->SetNumberField(TEXT("platform_seconds"), FPlatformTime::Seconds());
			Coverage->SetNumberField(TEXT("capture_elapsed_seconds"), FPlatformTime::Seconds() - CaptureStartPlatformSeconds);
			Coverage->SetNumberField(TEXT("dropped_or_expired_rows"), static_cast<double>(DroppedRows - FMath::Min(DroppedRows, TelemetryDroppedAtStart)));
			Coverage->SetStringField(TEXT("dropped_semantics"), TEXT("telemetry rows evicted unread since capture start"));
			Coverage->SetStringField(TEXT("interpretation"), TEXT("history_retention_or_capacity_not_network_packet_loss"));
			WriteJsonLine(TelemetryWriter.Get(), Coverage);
			LastTelemetryDroppedRows = DroppedRows;
		}
		if (Rows.Num() < MaxRows) { break; }
		if (bFinal && FPlatformTime::Seconds() - Started >= 0.05) { bLimited = true; break; }
	}
	if (bFinal)
	{
		// The batch/time cap can leave queued rows. Surface this instead of claiming the final flush was complete.
		uint64 PeekCursor = TelemetryCursor;
		uint64 PeekDroppedRows = 0;
		TArray<TSharedPtr<FJsonObject>> PendingRows;
		FPerfSentinelTelemetry::Get().ReadSince(PeekCursor, 1, PendingRows, PeekDroppedRows);
		bLimited |= PendingRows.Num() > 0;
		TSharedRef<FJsonObject> Catalog = FPerfSentinelCollectorRegistry::Get().GetCatalog();
		Catalog->SetObjectField(TEXT("telemetry_history"), FPerfSentinelTelemetry::Get().GetCoverage());
		Catalog->SetBoolField(TEXT("final_flush_limited"), bLimited);
		Catalog->SetBoolField(TEXT("detailed_collectors_enabled"), Settings && Settings->bEnableDetailedCollectors && Settings->CaptureProfile != EPerfSentinelCaptureProfile::LightweightBaseline);
		Catalog->SetStringField(TEXT("capture_profile"), Settings && Settings->CaptureProfile == EPerfSentinelCaptureProfile::LightweightBaseline ? TEXT("lightweight_baseline") : TEXT("configured_profile"));
		Catalog->SetNumberField(TEXT("final_flush_elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
		WriteJsonObjectToFile(CollectorCatalogPath, Catalog);
	}
}

bool FPerfSentinelRuntimeMonitor::CaptureSpike(float FrameTimeMs, bool bManual)
{
	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	if (!Settings)
	{
		UE_LOG(LogPerfSentinel, Warning, TEXT("CaptureSpike: PerfSentinel settings are unavailable."));
		return false;
	}

	const double NowSeconds = FPlatformTime::Seconds();
	if (!bManual)
	{
		const bool bAtArtifactLimit = SpikeSnapshots.Num() >= FMath::Max(1, Settings->MaxSpikeEvents);
		const bool bInsideCluster = (NowSeconds - LastSpikeEventTimeSeconds) < FMath::Max(0.0, static_cast<double>(Settings->SpikeEventCooldownSeconds));
		if (bAtArtifactLimit || bInsideCluster)
		{
			++SuppressedSpikeCount;
			WorstSuppressedFrameMs = FMath::Max(WorstSuppressedFrameMs, FrameTimeMs);
			return false;
		}
	}
	LastSpikeEventTimeSeconds = NowSeconds;
	const bool bCooldownElapsed = (NowSeconds - LastScreenshotTimeSeconds) >= Settings->ScreenshotCooldownSeconds;
	const int32 SpikeIndex = SpikeSnapshots.Num() + 1;
	const int64 SpikeFrameNumber = static_cast<int64>(GFrameCounter);
	// The directory is created by whatever writes into it first (writer thread, screenshot task or the engine's screenshot save).
	const FString SpikeDirectory = BuildSpikeDirectory(SpikeIndex, SpikeFrameNumber);

	// Drop a trace bookmark so the offline analyzer can align this spike to true trace time.
	TRACE_BOOKMARK(TEXT("PerfSentinelSpike_%d_Frame_%lld"), SpikeIndex, SpikeFrameNumber);

	// Attribute this spike frame's CPU cost to per-class scopes via the engine stats system.
	HarvestSpikeStats();

	FString ScreenshotPath;
	if (Settings->bCaptureScreenshotOnSpike && (bManual || bCooldownElapsed))
	{
		const FString RequestedPath = BuildScreenshotPath(SpikeDirectory);
		if (RequestSpikeScreenshot(RequestedPath, Settings->bAsyncScreenshotCompression))
		{
			ScreenshotPath = RequestedPath;
			LastScreenshotTimeSeconds = NowSeconds;
		}
		else
		{
			++DroppedScreenshotCount;
		}
	}

	FPerfSentinelSpikeSnapshot Snapshot;
	Snapshot.Timestamp = FDateTime::UtcNow();
	Snapshot.FrameNumber = SpikeFrameNumber;
	Snapshot.PlatformSeconds = NowSeconds;
	Snapshot.FrameTimeMs = FrameTimeMs;
	Snapshot.GameThreadTimeMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	Snapshot.RenderThreadTimeMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	Snapshot.RhiThreadTimeMs = FPlatformTime::ToMilliseconds(GRHIThreadTime);
	Snapshot.GpuTimeMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
	Snapshot.ScreenshotPath = MakeProjectSavedRelativePath(ScreenshotPath);

	if (!AppendSpikeEvent(Snapshot, Settings->ScreenshotSpikeThresholdMs, SpikeDirectory))
	{
		return false;
	}

	SpikeSnapshots.Add(Snapshot);

	FFrameSample SpikeSample;
	SpikeSample.Timestamp = Snapshot.Timestamp;
	SpikeSample.PlatformSeconds = NowSeconds;
	SpikeSample.AppSeconds = FApp::GetCurrentTime();
	SpikeSample.FrameNumber = Snapshot.FrameNumber;
	SpikeSample.FrameTimeMs = Snapshot.FrameTimeMs;
	QueueSpikeWindow(SpikeSample, *Settings, SpikeDirectory);

	UE_LOG(
		LogPerfSentinel,
		Log,
		TEXT("RuntimeMonitor: %s spike captured. Frame %.2f ms, screenshot: %s"),
		bManual ? TEXT("Manual") : TEXT("Frame-time"),
		FrameTimeMs,
		Snapshot.ScreenshotPath.IsEmpty() ? TEXT("<none>") : *Snapshot.ScreenshotPath);

	return true;
}

void FPerfSentinelRuntimeMonitor::HarvestSpikeStats()
{
	if (!bStatHarvestEnabled)
	{
		return;
	}

	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	const int32 TopN = Settings ? FMath::Max(1, Settings->RuntimeStatTopN) : 40;

	TArray<FPerfSentinelStatSample> Samples;
	if (!FPerfSentinelStatHarvester::HarvestTopScopes(TopN, Samples))
	{
		return;
	}

	for (const FPerfSentinelStatSample& Sample : Samples)
	{
		FAggregatedScope& Scope = AggregatedScopes.FindOrAdd(Sample.ScopeName);
		Scope.TotalInclusiveMs += Sample.InclusiveMs;
		Scope.MaxInclusiveMs = FMath::Max(Scope.MaxInclusiveMs, Sample.InclusiveMs);
		Scope.TotalExclusiveMs += Sample.ExclusiveMs;
		Scope.CallCount += Sample.CallCount;
		++Scope.SpikeCount;
	}
}

void FPerfSentinelRuntimeMonitor::ReapScreenshotWrites(bool bWait)
{
	for (int32 Index = ScreenshotWrites.Num() - 1; Index >= 0; --Index)
	{
		TFuture<bool>& Write = ScreenshotWrites[Index];
		if (!bWait && !Write.IsReady()) { continue; }
		if (!Write.Get()) { ++DroppedScreenshotCount; }
		ScreenshotWrites.RemoveAtSwap(Index, 1, EAllowShrinking::No);
	}
}

bool FPerfSentinelRuntimeMonitor::RequestSpikeScreenshot(const FString& TargetPath, bool bAsync)
{
	ReapScreenshotWrites(false);
	if (TargetPath.IsEmpty() || !FApp::CanEverRender() || !GEngine || !GEngine->GameViewport || !GEngine->GameViewport->Viewport
		|| FScreenshotRequest::IsScreenshotRequested() || GIsHighResScreenshot || ScreenshotCapturedHandle.IsValid())
	{
		return false;
	}

	if (!bAsync)
	{
		// Synchronous engine path (writes the PNG on the game thread). Used when async is disabled.
		FScreenshotRequest::RequestScreenshot(TargetPath, false, false);
		return true;
	}

	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	const int32 MaxInFlight = Settings ? FMath::Max(1, Settings->MaxInFlightScreenshots) : 4;
	if (ScreenshotWrites.Num() >= MaxInFlight)
	{
		UE_LOG(LogPerfSentinel, Verbose, TEXT("RequestSpikeScreenshot: Dropping screenshot, %d already in flight."), ScreenshotWrites.Num());
		return false;
	}

	// Binding this global delegate suppresses the engine's normal save. Bind only for our own request.
	ScreenshotCapturedHandle = UGameViewportClient::OnScreenshotCaptured().AddRaw(this, &FPerfSentinelRuntimeMonitor::HandleScreenshotCaptured);
	PendingScreenshotPath = TargetPath;
	FScreenshotRequest::RequestScreenshot(TargetPath, false, false);
	return true;
}

void FPerfSentinelRuntimeMonitor::HandleScreenshotCaptured(int32 Width, int32 Height, const TArray<FColor>& Bitmap)
{
	UGameViewportClient::OnScreenshotCaptured().Remove(ScreenshotCapturedHandle);
	ScreenshotCapturedHandle.Reset();
	if (PendingScreenshotPath.IsEmpty() || FScreenshotRequest::GetFilename() != PendingScreenshotPath
		|| Width <= 0 || Height <= 0 || int64(Width) * int64(Height) != Bitmap.Num())
	{
		PendingScreenshotPath.Reset();
		++DroppedScreenshotCount;
		return;
	}

	const FString TargetPath = MoveTemp(PendingScreenshotPath);

	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	const int32 MaxDimension = Settings ? FMath::Max(0, Settings->ScreenshotMaxDimension) : 0;

	// Copy the bitmap; the source reference is only valid for the duration of this broadcast.
	TArray<FColor> BitmapCopy = Bitmap;

	ScreenshotWrites.Add(Async(EAsyncExecution::ThreadPool, [BitmapCopy = MoveTemp(BitmapCopy), Width, Height, TargetPath, MaxDimension]() mutable
	{
		int32 OutWidth = Width;
		int32 OutHeight = Height;
		TArray<FColor>* PixelsPtr = &BitmapCopy;

		TArray<FColor> Resized;
		const int32 LongestEdge = FMath::Max(Width, Height);
		if (MaxDimension > 0 && LongestEdge > MaxDimension)
		{
			const float Scale = static_cast<float>(MaxDimension) / static_cast<float>(LongestEdge);
			OutWidth = FMath::Max(1, FMath::RoundToInt(Width * Scale));
			OutHeight = FMath::Max(1, FMath::RoundToInt(Height * Scale));
			Resized.SetNumUninitialized(OutWidth * OutHeight);
			FImageUtils::ImageResize(Width, Height, BitmapCopy, OutWidth, OutHeight, Resized, false, true);
			PixelsPtr = &Resized;
		}

		TArray64<uint8> PngData;
		FImageUtils::PNGCompressImageArray(OutWidth, OutHeight, TArrayView64<const FColor>(PixelsPtr->GetData(), PixelsPtr->Num()), PngData);

		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(TargetPath));
		if (PngData.IsEmpty() || !FFileHelper::SaveArrayToFile(PngData, *TargetPath))
		{
			UE_LOG(LogPerfSentinel, Warning, TEXT("PerfSentinel: Failed to write async spike screenshot: %s"), *TargetPath);
			return false;
		}
		return true;
	}));
}

void FPerfSentinelRuntimeMonitor::HandlePostGarbageCollect()
{
	++GarbageCollectionCount;
	LastGarbageCollectPlatformSeconds = FPlatformTime::Seconds();
}

bool FPerfSentinelRuntimeMonitor::AppendSpikeEvent(const FPerfSentinelSpikeSnapshot& Snapshot, float ThresholdMs, const FString& SpikeDirectory) const
{
	if (SpikeEventsPath.IsEmpty())
	{
		UE_LOG(LogPerfSentinel, Warning, TEXT("AppendSpikeEvent: Spike events path is empty."));
		return false;
	}

	const TSharedRef<FJsonObject> Root = BuildSpikeEventObject(Snapshot, ThresholdMs);
	Root->SetStringField(TEXT("spike_directory"), MakeProjectSavedRelativePath(SpikeDirectory));

	// Serialized and appended on the writer thread; a failed append is logged there.
	FPerfSentinelSidecarFile::RunOnWriter([Path = SpikeEventsPath, Root]()
	{
		FString Line;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
		FJsonSerializer::Serialize(Root, Writer);
		Line.AppendChar(TEXT('\n'));
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(Path));
		if (!FFileHelper::SaveStringToFile(Line, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append))
		{
			UE_LOG(LogPerfSentinel, Error, TEXT("AppendSpikeEvent: Failed to append spike event: %s"), *Path);
		}
	});

	WriteSpikeEventFile(Snapshot, ThresholdMs, SpikeDirectory);
	return true;
}

void FPerfSentinelRuntimeMonitor::QueueSpikeWindow(const FFrameSample& SpikeSample, const UPerfSentinelSettings& Settings, const FString& SpikeDirectory)
{
	if (!Settings.bWriteSpikeWindows)
	{
		return;
	}

	FPendingSpikeWindow Window;
	Window.SpikeFrameNumber = SpikeSample.FrameNumber;
	Window.StartSeconds = SpikeSample.PlatformSeconds - FMath::Max(0.0f, Settings.SpikeWindowPreSeconds);
	Window.EndSeconds = SpikeSample.PlatformSeconds + FMath::Max(0.0f, Settings.SpikeWindowPostSeconds);
	Window.Path = BuildSpikeWindowPath(SpikeDirectory);
	PendingSpikeWindows.Add(MoveTemp(Window));
}

void FPerfSentinelRuntimeMonitor::FlushSpikeWindows(bool bForce)
{
	if (PendingSpikeWindows.Num() == 0)
	{
		return;
	}

	const double NowSeconds = FPlatformTime::Seconds();
	for (int32 Index = PendingSpikeWindows.Num() - 1; Index >= 0; --Index)
	{
		const FPendingSpikeWindow& Window = PendingSpikeWindows[Index];
		if (bForce || NowSeconds >= Window.EndSeconds)
		{
			WriteSpikeWindow(Window);
			PendingSpikeWindows.RemoveAtSwap(Index);
		}
	}
}

void FPerfSentinelRuntimeMonitor::WriteSpikeWindow(const FPendingSpikeWindow& Window) const
{
	// Copy the window's samples (plain data); formatting and the file write happen on the writer thread.
	TArray<FFrameSample> Samples;
	for (const FFrameSample& Sample : FrameSampleBuffer)
	{
		if (Sample.PlatformSeconds >= Window.StartSeconds && Sample.PlatformSeconds <= Window.EndSeconds)
		{
			Samples.Add(Sample);
		}
	}

	FPerfSentinelSidecarFile::RunOnWriter([Path = Window.Path, SpikeFrameNumber = Window.SpikeFrameNumber, Samples = MoveTemp(Samples)]()
	{
		TArray<uint8> Output;
		Output.Reserve(Samples.Num() * 448);
		ANSICHAR Line[768];
		for (const FFrameSample& Sample : Samples)
		{
			const int32 Length = FormatFrameSampleLine(Line, UE_ARRAY_COUNT(Line), Sample, SpikeFrameNumber);
			if (Length > 0)
			{
				Output.Append(reinterpret_cast<const uint8*>(Line), Length);
			}
		}
		FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(Path));
		if (!FFileHelper::SaveArrayToFile(Output, *Path))
		{
			UE_LOG(LogPerfSentinel, Warning, TEXT("RuntimeMonitor: Failed to write spike window: %s"), *Path);
		}
	});
}

void FPerfSentinelRuntimeMonitor::PruneFrameSampleBuffer(double CurrentPlatformSeconds, float RetentionSeconds)
{
	const double OldestSeconds = CurrentPlatformSeconds - FMath::Max(0.0f, RetentionSeconds);
	int32 RemoveCount = 0;
	while (RemoveCount < FrameSampleBuffer.Num() && FrameSampleBuffer[RemoveCount].PlatformSeconds < OldestSeconds)
	{
		++RemoveCount;
	}

	if (RemoveCount > 0)
	{
		FrameSampleBuffer.RemoveAt(0, RemoveCount, EAllowShrinking::No);
	}
}

void FPerfSentinelRuntimeMonitor::WriteRuntimeContext() const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("captured_at"), FDateTime::UtcNow().ToIso8601());
	Root->SetStringField(TEXT("session"), SessionBaseName);
	Root->SetStringField(TEXT("project"), FApp::GetProjectName());
	Root->SetStringField(TEXT("build_configuration"), BuildConfigurationToString());
	Root->SetStringField(TEXT("platform"), FPlatformProperties::PlatformName());
	Root->SetStringField(TEXT("cpu_brand"), FPlatformMisc::GetCPUBrand());
	Root->SetStringField(TEXT("gpu_brand"), GDynamicRHI && !GUsingNullRHI ? GRHIAdapterName : FString());
	Root->SetStringField(TEXT("rhi"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT(""));
	Root->SetNumberField(TEXT("frame_number"), static_cast<double>(GFrameCounter));

	UWorld* World = GetPerfSentinelWorld();
	if (World)
	{
		Root->SetStringField(TEXT("map_name"), World->GetMapName());
		Root->SetStringField(TEXT("world_type"), WorldTypeToString(World->WorldType));
	}

	if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport)
	{
		const FIntPoint ViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();
		Root->SetNumberField(TEXT("viewport_width"), ViewportSize.X);
		Root->SetNumberField(TEXT("viewport_height"), ViewportSize.Y);
	}
	else
	{
		Root->SetNumberField(TEXT("system_resolution_width"), GSystemResolution.ResX);
		Root->SetNumberField(TEXT("system_resolution_height"), GSystemResolution.ResY);
	}

	if (World)
	{
		Root->SetStringField(TEXT("net_mode"), World->GetNetMode() == NM_Client ? TEXT("client")
			: (World->GetNetMode() == NM_ListenServer ? TEXT("listen_server") : (World->GetNetMode() == NM_DedicatedServer ? TEXT("dedicated_server") : TEXT("standalone"))));
	}
	AddWorldCounterFields(World, Root);
	AddMemoryFields(Root);
	AddCaptureSettingsFields(Root);
	WriteJsonObjectToFile(RuntimeContextPath, Root);
}

void FPerfSentinelRuntimeMonitor::WriteGameStats() const
{
	const UPerfSentinelSettings* Settings = UPerfSentinelSettings::Get();
	if (!Settings || !Settings->bWriteGameStats)
	{
		return;
	}

	UWorld* World = GetPerfSentinelWorld();
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("captured_at"), FDateTime::UtcNow().ToIso8601());
	Root->SetStringField(TEXT("session"), SessionBaseName);
	if (World)
	{
		Root->SetStringField(TEXT("map_name"), World->GetMapName());
		Root->SetStringField(TEXT("world_type"), WorldTypeToString(World->WorldType));
	}

	// Cost provenance for this file. Runtime stats are filled at Deactivate once spikes were harvested.
	const bool bHarvestAvailable = bStatHarvestEnabled && AggregatedScopes.Num() > 0;
	Root->SetStringField(TEXT("cost_source"), bHarvestAvailable
		? TEXT("runtime_stats")
		: (bStatHarvestEnabled ? TEXT("inventory_only") : TEXT("stats_unavailable")));

	// Heuristic: only blueprint-style classes are matched against harvested scope names to avoid
	// false positives from generic native class names ("Actor", "StaticMeshActor", ...).
	auto LooksLikeBlueprint = [](const FString& ClassName)
	{
		return ClassName.EndsWith(TEXT("_C"))
			|| ClassName.StartsWith(TEXT("BP_"))
			|| ClassName.StartsWith(TEXT("WBP_"))
			|| ClassName.StartsWith(TEXT("UI_"))
			|| ClassName.Contains(TEXT("Widget"));
	};

	auto ApplyCost = [this, bHarvestAvailable, &LooksLikeBlueprint](const TSharedRef<FJsonObject>& Object, const FString& ClassShortName)
	{
		double TotalMs = 0.0;
		double MaxMs = 0.0;
		int32 SpikeCount = 0;
		bool bMatched = false;

		if (bHarvestAvailable && LooksLikeBlueprint(ClassShortName))
		{
			FString Base = ClassShortName;
			Base.RemoveFromEnd(TEXT("_C"));
			if (Base.Len() >= 3)
			{
				for (const TPair<FString, FAggregatedScope>& Pair : AggregatedScopes)
				{
					if (Pair.Key.Contains(Base, ESearchCase::IgnoreCase))
					{
						TotalMs += Pair.Value.TotalInclusiveMs;
						MaxMs = FMath::Max(MaxMs, Pair.Value.MaxInclusiveMs);
						SpikeCount = FMath::Max(SpikeCount, Pair.Value.SpikeCount);
						bMatched = true;
					}
				}
			}
		}

		TArray<TSharedPtr<FJsonValue>> Evidence;
		if (bMatched)
		{
			const bool bSuspicion = MaxMs >= 1.0 || TotalMs >= 5.0 || SpikeCount >= 3;
			Object->SetNumberField(TEXT("total_time_ms"), TotalMs);
			Object->SetNumberField(TEXT("max_spike_time_ms"), MaxMs);
			Object->SetNumberField(TEXT("spike_count"), SpikeCount);
			Object->SetBoolField(TEXT("suspicion"), bSuspicion);
			Object->SetStringField(TEXT("cost_status"), TEXT("measured_runtime_stats"));
			if (bSuspicion)
			{
				if (MaxMs >= 1.0) { Evidence.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("max_spike_time_ms=%.3f"), MaxMs))); }
				if (TotalMs >= 5.0) { Evidence.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("total_time_ms=%.3f"), TotalMs))); }
				if (SpikeCount >= 3) { Evidence.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("spike_count=%d"), SpikeCount))); }
			}
		}
		else
		{
			Object->SetNumberField(TEXT("total_time_ms"), -1.0);
			Object->SetNumberField(TEXT("max_spike_time_ms"), -1.0);
			Object->SetNumberField(TEXT("spike_count"), 0);
			Object->SetBoolField(TEXT("suspicion"), false);
			Object->SetStringField(TEXT("cost_status"), bStatHarvestEnabled ? TEXT("inventory_only") : TEXT("stats_unavailable"));
		}
		Object->SetArrayField(TEXT("suspicion_evidence"), Evidence);
	};

	TArray<TSharedPtr<FJsonValue>> ActorValues;
	if (Settings->bWriteFullObjectInventory && Settings->CaptureProfile != EPerfSentinelCaptureProfile::LightweightBaseline && World)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			const AActor* Actor = *It;
			if (!IsValid(Actor))
			{
				continue;
			}

			TSharedRef<FJsonObject> ActorObject = MakeShared<FJsonObject>();
			ActorObject->SetStringField(TEXT("name"), Actor->GetName());
#if WITH_EDITOR
			ActorObject->SetStringField(TEXT("label"), Actor->GetActorLabel());
#endif
			ActorObject->SetStringField(TEXT("path"), Actor->GetPathName());
			ActorObject->SetStringField(TEXT("class"), Actor->GetClass() ? Actor->GetClass()->GetPathName() : FString());
			ActorObject->SetStringField(TEXT("level"), Actor->GetLevel() ? Actor->GetLevel()->GetPathName() : FString());
			ActorObject->SetBoolField(TEXT("tick_enabled"), Actor->IsActorTickEnabled());
			ActorObject->SetBoolField(TEXT("hidden"), Actor->IsHidden());
			if (const AActor* Owner = Actor->GetOwner())
			{
				ActorObject->SetStringField(TEXT("owner"), Owner->GetPathName());
			}
			if (const AActor* AttachParent = Actor->GetAttachParentActor())
			{
				ActorObject->SetStringField(TEXT("attach_parent"), AttachParent->GetPathName());
			}

			const FVector Location = Actor->GetActorLocation();
			TSharedRef<FJsonObject> LocationObject = MakeShared<FJsonObject>();
			LocationObject->SetNumberField(TEXT("x"), Location.X);
			LocationObject->SetNumberField(TEXT("y"), Location.Y);
			LocationObject->SetNumberField(TEXT("z"), Location.Z);
			ActorObject->SetObjectField(TEXT("location"), LocationObject);
			ActorObject->SetNumberField(TEXT("component_count"), Actor->GetComponents().Num());
			ApplyCost(ActorObject, Actor->GetClass() ? Actor->GetClass()->GetName() : FString());

			ActorValues.Add(MakeShared<FJsonValueObject>(ActorObject));
		}
	}

	TArray<TSharedPtr<FJsonValue>> WidgetValues;
	if (Settings->bWriteFullObjectInventory && Settings->CaptureProfile != EPerfSentinelCaptureProfile::LightweightBaseline)
	{
		for (TObjectIterator<UUserWidget> It; It; ++It)
		{
			const UUserWidget* Widget = *It;
			if (!IsValid(Widget))
			{
				continue;
			}

			UWorld* WidgetWorld = Widget->GetWorld();
			if (World && WidgetWorld && WidgetWorld != World)
			{
				continue;
			}

			TSharedRef<FJsonObject> WidgetObject = MakeShared<FJsonObject>();
			WidgetObject->SetStringField(TEXT("name"), Widget->GetName());
			WidgetObject->SetStringField(TEXT("path"), Widget->GetPathName());
			WidgetObject->SetStringField(TEXT("class"), Widget->GetClass() ? Widget->GetClass()->GetPathName() : FString());
			WidgetObject->SetStringField(TEXT("visibility"), SlateVisibilityToString(Widget->GetVisibility()));
			WidgetObject->SetBoolField(TEXT("is_visible"), Widget->IsVisible());
			WidgetObject->SetBoolField(TEXT("is_in_viewport"), Widget->IsInViewport());
			if (const APlayerController* OwningPlayer = Widget->GetOwningPlayer())
			{
				WidgetObject->SetStringField(TEXT("owning_player"), OwningPlayer->GetPathName());
			}
			if (WidgetWorld)
			{
				WidgetObject->SetStringField(TEXT("world"), WidgetWorld->GetPathName());
			}
			ApplyCost(WidgetObject, Widget->GetClass() ? Widget->GetClass()->GetName() : FString());

			WidgetValues.Add(MakeShared<FJsonValueObject>(WidgetObject));
		}
	}

	// Raw harvested per-scope cost, sorted by total inclusive time, regardless of actor matching.
	TArray<TPair<FString, FAggregatedScope>> SortedScopes = AggregatedScopes.Array();
	SortedScopes.Sort([](const TPair<FString, FAggregatedScope>& A, const TPair<FString, FAggregatedScope>& B)
	{
		return A.Value.TotalInclusiveMs > B.Value.TotalInclusiveMs;
	});

	TArray<TSharedPtr<FJsonValue>> ScopeValues;
	for (const TPair<FString, FAggregatedScope>& Pair : SortedScopes)
	{
		TSharedRef<FJsonObject> ScopeObject = MakeShared<FJsonObject>();
		ScopeObject->SetStringField(TEXT("scope"), Pair.Key);
		ScopeObject->SetNumberField(TEXT("total_time_ms"), Pair.Value.TotalInclusiveMs);
		ScopeObject->SetNumberField(TEXT("max_spike_time_ms"), Pair.Value.MaxInclusiveMs);
		ScopeObject->SetNumberField(TEXT("exclusive_time_ms"), Pair.Value.TotalExclusiveMs);
		ScopeObject->SetNumberField(TEXT("call_count"), static_cast<double>(Pair.Value.CallCount));
		ScopeObject->SetNumberField(TEXT("spike_count"), Pair.Value.SpikeCount);
		ScopeValues.Add(MakeShared<FJsonValueObject>(ScopeObject));
	}

	Root->SetNumberField(TEXT("actor_count"), ActorValues.Num());
	Root->SetArrayField(TEXT("actors"), ActorValues);
	Root->SetNumberField(TEXT("widget_count"), WidgetValues.Num());
	Root->SetArrayField(TEXT("widgets"), WidgetValues);
	Root->SetNumberField(TEXT("runtime_stat_count"), ScopeValues.Num());
	Root->SetArrayField(TEXT("runtime_stats"), ScopeValues);
	Root->SetNumberField(TEXT("suppressed_spike_count"), SuppressedSpikeCount);
	Root->SetNumberField(TEXT("worst_suppressed_frame_ms"), WorstSuppressedFrameMs);
	Root->SetBoolField(TEXT("full_object_inventory_collected"), Settings->bWriteFullObjectInventory && Settings->CaptureProfile != EPerfSentinelCaptureProfile::LightweightBaseline);
	Root->SetStringField(TEXT("full_object_inventory_status"), Settings->CaptureProfile == EPerfSentinelCaptureProfile::LightweightBaseline ? TEXT("disabled_by_profile") : (Settings->bWriteFullObjectInventory ? TEXT("collected") : TEXT("disabled_by_settings")));
	WriteJsonObjectToFile(GameStatsPath, Root);
}

void FPerfSentinelRuntimeMonitor::WriteSpikeEventFile(const FPerfSentinelSpikeSnapshot& Snapshot, float ThresholdMs, const FString& SpikeDirectory) const
{
	FString EventPath = FPaths::Combine(SpikeDirectory, TEXT("event.json"));
	EventPath = FPaths::ConvertRelativePathToFull(EventPath);
	FPaths::NormalizeFilename(EventPath);
	WriteJsonObjectToFile(EventPath, BuildSpikeEventObject(Snapshot, ThresholdMs));
}

TSharedRef<FJsonObject> FPerfSentinelRuntimeMonitor::BuildSpikeEventObject(const FPerfSentinelSpikeSnapshot& Snapshot, float ThresholdMs) const
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("timestamp"), Snapshot.Timestamp.ToIso8601());
	Root->SetNumberField(TEXT("frame_number"), static_cast<double>(Snapshot.FrameNumber));
	Root->SetNumberField(TEXT("platform_seconds"), Snapshot.PlatformSeconds);
	Root->SetNumberField(TEXT("frame_time_ms"), Snapshot.FrameTimeMs);
	Root->SetNumberField(TEXT("threshold_ms"), ThresholdMs);
	Root->SetNumberField(TEXT("game_thread_ms"), Snapshot.GameThreadTimeMs);
	Root->SetNumberField(TEXT("render_thread_ms"), Snapshot.RenderThreadTimeMs);
	Root->SetNumberField(TEXT("rhi_thread_ms"), Snapshot.RhiThreadTimeMs);
	Root->SetNumberField(TEXT("gpu_ms"), Snapshot.GpuTimeMs);
	if (!Snapshot.ScreenshotPath.IsEmpty())
	{
		Root->SetStringField(TEXT("screenshot"), Snapshot.ScreenshotPath);
		Root->SetStringField(TEXT("screenshot_status"), TEXT("requested_verify_file"));
	}
	return Root;
}

void FPerfSentinelRuntimeMonitor::WriteJsonLine(FArchive* Writer, const TSharedRef<FJsonObject>& Object)
{
	if (!Writer)
	{
		return;
	}

	FString Line;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> JsonWriter =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
	FJsonSerializer::Serialize(Object, JsonWriter);
	Line.AppendChar(TEXT('\n'));

	FTCHARToUTF8 Utf8Line(*Line);
	Writer->Serialize(const_cast<ANSICHAR*>(Utf8Line.Get()), Utf8Line.Length());
}

void FPerfSentinelRuntimeMonitor::WriteJsonLine(FPerfSentinelSidecarFile* Writer, const TSharedRef<FJsonObject>& Object)
{
	if (Writer)
	{
		Writer->AppendJsonLine(Object);
	}
}

FString FPerfSentinelRuntimeMonitor::BuildSpikeDirectory(int32 SpikeIndex, int64 SpikeFrameNumber) const
{
	FString SpikeDirectory = FPaths::Combine(
		SpikesDirectory,
		FString::Printf(TEXT("spike_%04d_frame_%lld"), SpikeIndex, SpikeFrameNumber));
	SpikeDirectory = FPaths::ConvertRelativePathToFull(SpikeDirectory);
	FPaths::NormalizeDirectoryName(SpikeDirectory);
	return SpikeDirectory;
}

FString FPerfSentinelRuntimeMonitor::BuildScreenshotPath(const FString& SpikeDirectory) const
{
	FString ScreenshotPath = FPaths::Combine(SpikeDirectory, TEXT("screenshot.png"));
	ScreenshotPath = FPaths::ConvertRelativePathToFull(ScreenshotPath);
	FPaths::NormalizeFilename(ScreenshotPath);
	return ScreenshotPath;
}

FString FPerfSentinelRuntimeMonitor::BuildSpikeWindowPath(const FString& SpikeDirectory) const
{
	FString SpikeWindowPath = FPaths::Combine(SpikeDirectory, TEXT("window.ndjson"));
	SpikeWindowPath = FPaths::ConvertRelativePathToFull(SpikeWindowPath);
	FPaths::NormalizeFilename(SpikeWindowPath);
	return SpikeWindowPath;
}

FString FPerfSentinelRuntimeMonitor::MakeProjectSavedRelativePath(const FString& AbsolutePath) const
{
	if (AbsolutePath.IsEmpty())
	{
		return FString();
	}

	FString RelativePath = AbsolutePath;
	FString SavedDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	FPaths::NormalizeFilename(RelativePath);
	FPaths::NormalizeDirectoryName(SavedDir);
	FPaths::MakePathRelativeTo(RelativePath, *SavedDir);
	FPaths::NormalizeFilename(RelativePath);
	return RelativePath;
}
