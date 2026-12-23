// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialViews.h"
#include "TrialViewsTrace.h"
#include "EAnimPlayback.h"
#include "EAnimRender.h"
#include "Misc/CoreDelegates.h"

#include "Assets/EFAssetLoading.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Crc.h"
#include "Motion/EAnimPages.h"
#include "PipelineStateCache.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "RHIGPUReadback.h"
#include "TextureResource.h"

namespace TrialViews
{
	constexpr int32 Width = 640, Height = 480;
	constexpr int64 Budget = 65536;

	static bool SubmitCull(UEAnimSurfaceComponent& Cell, int32 Frame, bool bRepeated)
	{
		TArray<FEAnimSurfaceFrame> Frames;
		for (int32 I = 0; I < 4; ++I)
		{
			auto& Sample = Frames.AddDefaulted_GetRef();
			Sample.InstanceId = I + 100;
			Sample.Base = TEXT("move");
			// Keep two actors outside the frustum even when their surface is
			// the representative. Four distinct poses force a cache miss mid-take.
			const bool bSamePhase = bRepeated && (Frame < 85 || Frame >= 135);
			Sample.BaseSeconds = (Frame + (bSamePhase ? 0 : I * 9)) / 60.0;
			// Keep the two fixtures outside *all* split and capture frusta. The second
			// camera can see far along Y, so place remote actors above and below the set.
			const double Z = I == 0 ? -100000.0 : I == 3 ? 100000.0 : 0.0;
			Sample.Placement.SetTranslation(FVector(0, I < 2 ? -80.0 : 80.0, Z));
			Sample.Placement.SetScale3D(FVector(.4));
		}
		FString Error;
		return Cell.SubmitBatch(Frames, !bRepeated, Error);
	}

	struct FImageCopy
	{
		TUniquePtr<FRHIGPUTextureReadback> Read;
		TArray64<FColor> Pixels;
		TAtomic<bool> bDone{false};
		int32 Frame = 0;
	};

	struct FHistory
	{
		uint64 Serial = 0;
		TMap<uint64, uint64> Revisions;
		TSet<uint64> Verified;
		TSet<uint64> VerifiedRevisions;
		TSet<uint64> CaptureFirst;
		TSet<uint64> MainEpochs;
		TSet<uint32> MainViews;
		int32 Base = 0, Shadow = 0, Depth = 0, Velocity = 0, Errors = 0, Resets = 0;
		int32 SharedEpochs = 0, CaptureDraws = 0, Gaps = 0;
		int32 MainCuts = 0, CaptureCuts = 0;
		int32 Indirect = 0, GPUScene = 0;
		int32 Cached = 0, MinVisible = MAX_int32, MaxVisible = 0;
		uint32 Surface = 0, Working = 0;

		int32 MissingStamps() const
		{
			TSet<uint64> Missing;
			// A reused packet has one dispatch. The trailing ticks drain new copies.
			for (const auto& Pair : Revisions)
				if (!VerifiedRevisions.Contains(Pair.Value)) Missing.Add(Pair.Value);
			return Missing.Num();
		}

		void Read(UEAnimSurfaceComponent& Component, const TCHAR* Label, FString& CSV)
		{
			TArray<FEAnimPassTrace> Samples;
			Component.ReadPasses(Samples);
			for (const auto& S : Samples)
			{
				if (S.Serial <= Serial) continue;
				if (S.Serial != ++Serial) { ++Errors; Serial = S.Serial; }
				CSV += FString::Printf(TEXT("%s,%llu,%llu,%llu,%llu,%llu,%u,%s,%d,%d,%d,%d,%d,%d,%u,%d,%u,%u,%u,%d,%d\n"),
					Label, Serial, S.Epoch, S.PreviousEpoch, S.Revision, S.PreviousRevision, S.ViewKey, *S.Shader.ToString(),
					S.bCapture, S.bCameraCut, S.bReadsPrevious, S.bVerified, S.Instances, S.Poses, S.Triangles,
					S.UploadBytes, S.SurfaceBytes, S.WorkingBytes, S.Vertices, S.bIndirect, S.bGPUScene);
				if (S.bIndirect) ++Indirect;
				if (S.bGPUScene) ++GPUScene;
				if (const uint64* Prior = Revisions.Find(S.Epoch))
				{
					if (*Prior != S.Revision) ++Errors;
				}
				else Revisions.Add(S.Epoch, S.Revision);
				if (S.Shader == TEXT("EAnimGPU"))
				{
					if (S.bVerified)
					{
						Verified.Add(S.Epoch);
						VerifiedRevisions.Add(S.Revision);
					}
					else ++Errors;
					continue;
				}
				if (S.Shader == TEXT("EAnimView"))
				{
					if (S.bCameraCut)
					{
						if (S.bCapture) ++CaptureCuts;
						else ++MainCuts;
					}
					if (S.bCapture)
					{
						if (!MainEpochs.Contains(S.Epoch)) CaptureFirst.Add(S.Epoch);
					}
					else
					{
						if (!MainEpochs.Contains(S.Epoch) && CaptureFirst.Contains(S.Epoch)) ++SharedEpochs;
						MainEpochs.Add(S.Epoch);
					}
					continue;
				}
				if (S.bCapture) ++CaptureDraws;
				if (S.bCameraCut && S.PreviousRevision != S.Revision) ++Errors;
				if (S.SurfaceBytes) ++Cached;
				Surface = FMath::Max(Surface, S.SurfaceBytes);
				Working = FMath::Max(Working, S.WorkingBytes);
				if (S.Shader == TEXT("EAnimBasePass"))
				{
					++Base;
					MinVisible = FMath::Min(MinVisible, S.Instances);
					MaxVisible = FMath::Max(MaxVisible, S.Instances);
					if (!S.bCapture && S.ViewKey) MainViews.Add(S.ViewKey);
				}
				if (S.Shader == TEXT("EAnimDepth")) ++Depth;
				if (S.Shader == TEXT("EAnimShadow") || S.Shader == TEXT("EAnimVirtualShadow") || S.Shader == TEXT("EAnimPointShadow")) ++Shadow;
				if (S.bReadsPrevious)
				{
					++Velocity;
					if (S.Epoch == S.PreviousEpoch) ++Resets;
					if (S.bCapture && S.Epoch > S.PreviousEpoch + 1) ++Gaps;
					if (S.PreviousEpoch > S.Epoch || S.PreviousRevision > S.Revision) ++Errors;
				}
			}
		}
	};
}

struct FTrialViewsState
{
	int32 Frame = 0, Cold = 0, Hot = 0, Images = 0, Errors = 0;
	bool bSwap = false, bInvalidRefused = false, bReady = false;
	int32 StartupTicks = 0;
	TrialViews::FHistory Body, Shadow, Cull;
	bool bCache = false, bCull = false, bRepeated = false;
	bool bStage = false;
	bool bIndirect = false, bDrained = false, bGPUScene = false;
	FEAnimPlayback Clock;
	int32 Contacts = 0;
	FDelegateHandle SyncHandle;
	TSharedRef<TAtomic<int32>, ESPMode::ThreadSafe> SyncCount = MakeShared<TAtomic<int32>, ESPMode::ThreadSafe>(0);
	FString AuditCSV = TEXT("frame,draining,retired,bodyPending,casterPending,cellPending,ticketConflicts,prematureReads,syncTrialPackages,mainPSOPending,casterPSOPending,globalPSORequests,contacts\n");
	double Started = FPlatformTime::Seconds();
	TSharedPtr<FStreamableHandle> Load;
	TSoftObjectPtr<UEAnimPageSet> Manifest = TSoftObjectPtr<UEAnimPageSet>(FSoftObjectPath(TEXT("/Game/Trial/Pages.Pages")));
	TSoftObjectPtr<UEAnimPart> Mesh = TSoftObjectPtr<UEAnimPart>(FSoftObjectPath(TEXT("/Game/Trial/Part.Part")));
	TSet<FSoftObjectPath> SeenAssets;
	FString AssetsCSV = TEXT("firstSeenFrame,elapsedMs,take,page,asset,bytes,crc32,validated\n");
	FString PageCSV = TEXT("frame,elapsedMs,deltaMs,manifestReady,requested,loaded,uploading,resident,retiring,failed,reservedBytes,uploadsIssued,uploadFencesPassed,discarded,readGroups,readGroupsRetired,activeReads,psoEnabled,activePSOPrecompiles,peakProcessBytes\n");
	TArray<TSharedPtr<TrialViews::FImageCopy>> Pending;
	FString Folder = FPaths::ProjectSavedDir() / TEXT("Trial/Views");
	FString CSV = TEXT("surface,serial,epoch,previousEpoch,revision,previousRevision,viewKey,shader,capture,cut,readsPrevious,gpuVerified,instances,poses,triangles,uploadBytes,surfaceBytes,workingBytes,vertices,indirect,gpuScene\n");
	FString ImagesCSV = TEXT("frame,crc32\n");
	FString Packets = TEXT("frame,revision,pages,usingPages,fallback,teleport,swap,invalidRefused\n");

	void Copy(UTextureRenderTarget2D* Target)
	{
		auto Job = MakeShared<TrialViews::FImageCopy>();
		Job->Frame = Frame;
		Pending.Add(Job);
		FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
		ENQUEUE_RENDER_COMMAND(TrialCaptureCopy)([Job, Resource](FRHICommandListImmediate& Cmd)
		{
			FRDGBuilder Graph(Cmd);
			Job->Read = MakeUnique<FRHIGPUTextureReadback>(TEXT("Trial.Capture"));
			auto* Texture = RegisterExternalTexture(Graph, Resource->GetRenderTargetTexture(), TEXT("Trial.Capture"));
			AddEnqueueCopyPass(Graph, Job->Read.Get(), Texture);
			Graph.Execute();
		});
	}

	void Poll()
	{
		using namespace TrialViews;
		for (int32 I = Pending.Num() - 1; I >= 0; --I)
		{
			const auto Job = Pending[I];
			if (Job->bDone.Load())
			{
				TArray64<uint8> PNG;
				if (Job->Pixels.Num() == Width * Height)
				{
					ImagesCSV += FString::Printf(TEXT("%d,%08X\n"), Job->Frame,
						FCrc::MemCrc32(Job->Pixels.GetData(), Width * Height * sizeof(FColor)));
					FImageUtils::PNGCompressImageArray(Width, Height, Job->Pixels, PNG);
				}
				const FString Path = Folder / FString::Printf(TEXT("Capture-%03d.png"), Job->Frame);
				if (PNG.Num() && FFileHelper::SaveArrayToFile(PNG, *Path)) ++Images;
				else ++Errors;
				Pending.RemoveAtSwap(I);
				continue;
			}
			ENQUEUE_RENDER_COMMAND(TrialCapturePoll)([Job](FRHICommandListImmediate&)
			{
				if (!Job->Read || !Job->Read->IsReady()) return;
				int32 Pitch = 0;
				const auto* Data = static_cast<const FColor*>(Job->Read->Lock(Pitch));
				if (Data && Pitch >= Width)
				{
					Job->Pixels.Reserve(Width * Height);
					for (int32 Y = 0; Y < Height; ++Y) Job->Pixels.Append(Data + Pitch * Y, Width);
					for (FColor& Pixel : Job->Pixels) Pixel.A = 255;
				}
				Job->Read->Unlock();
				Job->Read.Reset();
				Job->bDone.Store(true);
			});
		}
	}

	void Finish()
	{
		FCoreDelegates::OnSyncLoadPackage.Remove(SyncHandle);
		SaveTrialGPUTimings(Folder);
		const int32 Failures = Body.Errors + Shadow.Errors + Cull.Errors + Errors +
			Body.MissingStamps() + Shadow.MissingStamps() + Cull.MissingStamps();
		// GPU Scene consumes the full unculled table. Only the engine knows the
		// post-compaction count. The paired image checks exercise its visible slots.
		const int32 ExpectedSubmitted = bGPUScene ? 4 : 2;
		const bool bPass = Failures == 0 && bDrained && Contacts == 1 && (!bIndirect || Cull.Indirect > 0) &&
			(!bGPUScene || Cull.GPUScene > 0) &&
			Images == 4 && Body.Base && Body.Velocity && Body.MainViews.Num() >= 2 &&
			Body.CaptureDraws && Body.SharedEpochs && Body.MainCuts && Body.CaptureCuts &&
			Shadow.Shadow && !Shadow.Base && Body.Verified.Num() > 100 &&
			Shadow.Verified.Num() > 100 && Cold && Hot && bSwap && bInvalidRefused &&
			(!bCache || (Body.Cached && Shadow.Cached)) &&
			(!bCull || (Cull.Base > 0 && Cull.MinVisible == ExpectedSubmitted && Cull.MaxVisible == ExpectedSubmitted));
		const FString Summary = FString::Printf(TEXT("passed,errors,images,mainViews,captureFirstEpochs,captureDraws,base,depthOnly,velocityBindings,shadowOnlyBindings,unexpectedCasterBase,historyResets,captureGaps,bodyGpuVerified,casterGpuVerified,fallbackFrames,pagedFrames,headSwap,invalidRefused,cachedBindings,peakBodySurfaceBytes,peakBodyWorkingBytes,cullMinVisible,cullMaxVisible,mainCuts,captureCuts\n%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%u,%u,%d,%d,%d,%d\n"),
			bPass, Failures, Images, Body.MainViews.Num(), Body.SharedEpochs, Body.CaptureDraws, Body.Base, Body.Depth,
			Body.Velocity, Shadow.Shadow, Shadow.Base, Body.Resets, Body.Gaps, Body.Verified.Num(), Shadow.Verified.Num(),
			Cold, Hot, bSwap, bInvalidRefused, Body.Cached, Body.Surface, Body.Working, bCull ? Cull.MinVisible : 0,
			bCull ? Cull.MaxVisible : 0, Body.MainCuts, Body.CaptureCuts);
		if (!FFileHelper::SaveStringToFile(CSV, *(Folder / TEXT("Passes.csv"))) ||
			!FFileHelper::SaveStringToFile(AuditCSV, *(Folder / TEXT("Audit.csv"))) ||
			!FFileHelper::SaveStringToFile(PageCSV, *(Folder / TEXT("PageLifetime.csv"))) ||
			!FFileHelper::SaveStringToFile(AssetsCSV, *(Folder / TEXT("Assets.csv"))) ||
			!FFileHelper::SaveStringToFile(ImagesCSV, *(Folder / TEXT("Images.csv"))) ||
			!FFileHelper::SaveStringToFile(Packets, *(Folder / TEXT("Packets.csv"))) ||
			!FFileHelper::SaveStringToFile(Summary, *(Folder / TEXT("Views.csv"))))
			UE_LOG(LogTemp, Error, TEXT("AnimationTrial failed to write view reports"));
		UE_LOG(LogTemp, Display, TEXT("AnimationTrial views %s"), *Summary);
	}
};

ATrialViews::ATrialViews()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("EarlyCapture"));
	SetRootComponent(Capture);
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->FOVAngle = 54.f;
}

void ATrialViews::Start(AActor* Driver, UEAnimSurfaceComponent* Surface, UEAnimMotionBank* Source, UEAnimPart* Body)
{
	AddTickPrerequisiteActor(Driver);
	Trial = MakeShared<FTrialViewsState>();
	StartTrialGPUTimings();
	Trial->SyncHandle = FCoreDelegates::OnSyncLoadPackage.AddLambda([Count = Trial->SyncCount](const FString& Package)
	{
		if (Package.StartsWith(TEXT("/Game/Trial/"))) ++*Count;
	});
	auto* Program = NewObject<UEAnimMotionProgram>(this);
	Program->Bank = Source;
	if (!Program->PopulateFromBank() || !Trial->Clock.Bind(Program).bSuccess || !Trial->Clock.Start(TEXT("reach")))
		++Trial->Errors;
	Trial->bCache = FParse::Param(FCommandLine::Get(), TEXT("SurfaceCache"));
	Trial->bIndirect = FParse::Param(FCommandLine::Get(), TEXT("TrialIndirect"));
	Trial->bGPUScene = FParse::Param(FCommandLine::Get(), TEXT("TrialGPUScene"));
	Trial->bCull = Trial->bGPUScene || Trial->bIndirect || FParse::Param(FCommandLine::Get(), TEXT("TrialCull"));
	Trial->bStage = FParse::Param(FCommandLine::Get(), TEXT("StagePages"));
	if (Trial->bCache) Trial->Folder += TEXT("Cache");
	if (Trial->bCull) Trial->Folder += TEXT("Cull");
	if (Trial->bIndirect) Trial->Folder += TEXT("Indirect");
	if (Trial->bGPUScene) Trial->Folder += TEXT("GPUScene");
#if !UE_BUILD_SHIPPING
	Trial->bRepeated = Trial->bGPUScene && FParse::Param(FCommandLine::Get(), TEXT("TrialRepeatedViews"));
	if (Trial->bRepeated) Trial->Folder += TEXT("Repeated");
#endif
	if (Trial->bStage) Trial->Folder += TEXT("Staged");
	if (FParse::Param(FCommandLine::Get(), TEXT("WarmTrial"))) Trial->Folder += TEXT("Warm");
	IFileManager::Get().MakeDirectory(*Trial->Folder, true);
	Main = Surface;
	Bank = Source;
	Part = Body;
	Main->bTracePasses = true;
	Main->SurfaceCacheBudgetBytes = Trial->bCache ? 64LL * 1024 * 1024 : 0;
	Main->MarkRenderStateDirty();
	const auto Factory = [this](FName, int32)
	{
		auto* Asset = NewObject<UEAnimMotionPage>();
		Payload.Add(Asset);
		return Asset;
	};
	FString Error;
	if (Trial->bStage)
	{
		Trial->Load = EFAssets::Preload({Trial->Manifest.ToSoftObjectPath(), Trial->Mesh.ToSoftObjectPath()});
	}
	else
	{
		Pages = NewObject<UEAnimPageSet>(this);
		if (!Pages->Build(Bank, Factory, Error) || !Main->ConfigurePaged(Pages, {Part}, TrialViews::Budget, Error))
		{
			UE_LOG(LogTemp, Error, TEXT("TrialViews paging failed. %s"), *Error);
			++Trial->Errors;
		}
	}

	auto* Hidden = GetWorld()->SpawnActor<AActor>();
	Caster = NewObject<UEAnimSurfaceComponent>(Hidden);
	Hidden->SetRootComponent(Caster);
	Caster->bTracePasses = true;
	Caster->SurfaceCacheBudgetBytes = Main->SurfaceCacheBudgetBytes;
	Caster->SetCastHiddenShadow(true);
	Caster->SetRenderInMainPass(false);
	Caster->SetRenderInDepthPass(false);
	Caster->SetHiddenInGame(true);
	Caster->RegisterComponent();
	Caster->SetWorldLocation(FVector(-55, -125, 0));
	if (!Caster->Configure(Bank, {Part}, Error)) ++Trial->Errors;
	if (Trial->bCull)
	{
		auto* CellOwner = GetWorld()->SpawnActor<AActor>();
		CullCell = NewObject<UEAnimSurfaceComponent>(CellOwner);
		CellOwner->SetRootComponent(CullCell);
		CullCell->bTracePasses = true;
		CullCell->SetCastShadow(false);
		CullCell->bCullPerView = true;
		CullCell->bIndirect = Trial->bIndirect;
		CullCell->bGPUScene = Trial->bGPUScene;
		CullCell->SurfaceCacheBudgetBytes = Main->SurfaceCacheBudgetBytes;
		if (Trial->bCache && Trial->bRepeated)
		{
			const int32 Vertices = Part->Vertices.Num();
			CullCell->SurfaceCacheBudgetBytes = int64(sizeof(EAnimRender::FVertex)) * Vertices + EAnimRender::SurfaceBytes(Vertices, 3);
		}
		CullCell->RegisterComponent();
		if (!CullCell->Configure(Bank, {Part}, Error) || !TrialViews::SubmitCull(*CullCell, 0, Trial->bRepeated)) ++Trial->Errors;
	}

	auto* Target = NewObject<UTextureRenderTarget2D>(this);
	Target->InitCustomFormat(TrialViews::Width, TrialViews::Height, PF_B8G8R8A8, false);
	Capture->TextureTarget = Target;
	const FVector Look(0, 0, 76);
	const FVector Eye(225, 170, 155);
	SetActorLocationAndRotation(Eye, (Look - Eye).Rotation());

	if (auto* Second = UGameplayStatics::CreatePlayer(this, -1, true))
	{
		const FVector SecondEye(270, -265, 152);
		auto* SecondCamera = GetWorld()->SpawnActor<ACameraActor>(SecondEye, (Look - SecondEye).Rotation());
		SecondCamera->GetCameraComponent()->bConstrainAspectRatio = false;
		Second->bAutoManageActiveCameraTarget = false;
		Second->SetViewTarget(SecondCamera);
	}
	else ++Trial->Errors;
}

bool ATrialViews::ReadyForTake()
{
	// Stage the scene before starting either clock. Report the loading interval
	// separately and keep the game thread running during pipeline preparation.
	if (!Trial || !Main || !Caster) return false;
	auto& T = *Trial;
	if (T.bReady) return true;
	++T.StartupTicks;
	const double Millis = (FPlatformTime::Seconds() - T.Started) * 1000.;
	// Start staged comparisons with the same resident pose. Advance streaming
	// at time zero while the engine keeps rendering. Later crossings still
	// exercise the fallback, including the part change and the camera cut.
	if (T.bStage && !Pages && T.Load && T.Load->HasLoadCompleted())
	{
		auto* Loaded = EFAssets::TryResolve(T.Manifest);
		auto* LoadedPart = EFAssets::TryResolve(T.Mesh);
		FString LoadError;
		if (Loaded && LoadedPart && Loaded->Validate(LoadError) &&
			Main->ConfigurePaged(Loaded, {LoadedPart}, TrialViews::Budget, LoadError))
		{
			Pages = Loaded;
			Part = LoadedPart;
			Bank = Loaded->Bank;
			Main->PlayExample(0.0);
		}
		else
		{
			++T.Errors;
			FPlatformMisc::RequestExitWithStatus(false, 1);
			UE_LOG(LogTemp, Error, TEXT("TrialViews asynchronous manifest or part failed. %s"), *LoadError);
		}
		T.Load.Reset();
	}
	if (T.bStage && Pages && !Main->ReadSurfaceStats().bPaged) Main->PlayExample(0.0);
	const bool bInitialPagesReady = Pages && Main->ReadSurfaceStats().bPaged;
	if ((T.bStage && !bInitialPagesReady) || T.StartupTicks<3 || Main->IsPSOPrecaching() || Caster->IsPSOPrecaching() ||
		(CullCell && CullCell->IsPSOPrecaching()))
	{
		if (Millis>60000.)
		{
			UE_LOG(LogTemp,Error,TEXT("Trial scene pipeline preparation timed out."));
			FPlatformMisc::RequestExitWithStatus(false,1);
		}
		return false;
	}
	const FString Startup = FString::Printf(TEXT("preparation_ticks,preparation_ms,initial_pages_ready\n%d,%.4f,%d\n"),T.StartupTicks,Millis, int32(bInitialPagesReady));
	if (!FFileHelper::SaveStringToFile(Startup,*(T.Folder / TEXT("Preparation.csv")))) ++T.Errors;
	T.bReady = true;
	return true;
}

void ATrialViews::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Trial || !Trial->bReady || !Main || !Caster) return;
	auto& T = *Trial;
	const bool bDraining = T.Frame >= 230;
	if (T.Frame > 0 && T.Frame <= 60 && T.Clock.GetProgram())
	{
		T.Clock.Advance(T.Frame / 60.0 - T.Clock.Time());
		for (const auto& Event : T.Clock.Events)
		{
			if (Event.Id != TEXT("contact")) continue;
			++T.Contacts;
			if (T.Frame != 27) ++T.Errors;
		}
	}
	const double Millis = (FPlatformTime::Seconds() - T.Started) * 1000.0;
	if (Pages)
	{
		for (const auto& Pair : Pages->Tables)
		{
			for (const auto& Ref : Pair.Value.Pages)
			{
				const auto& Path = Ref.Asset.ToSoftObjectPath();
				if (T.SeenAssets.Contains(Path)) continue;
				if (const auto* Page = EFAssets::TryResolve(Ref.Asset))
				{
					FString Validation;
					const bool bValid = Page->Validate(Validation) && Page->PayloadCRC == Ref.CRC;
					if (!bValid) ++T.Errors;
					T.SeenAssets.Add(Path);
					T.AssetsCSV += FString::Printf(TEXT("%d,%.3f,%s,%d,%s,%d,%08X,%d\n"),
						T.Frame, Millis, *Pair.Key.ToString(), Page->PageIndex, *Path.ToString(), Ref.Bytes, Ref.CRC, bValid);
				}
			}
		}
	}
	T.Body.Read(*Main, TEXT("body"), T.CSV);
	T.Shadow.Read(*Caster, TEXT("caster"), T.CSV);
	if (CullCell)
	{
		T.Cull.Read(*CullCell, TEXT("cell"), T.CSV);
		if (!bDraining && !TrialViews::SubmitCull(*CullCell, T.Frame, T.bRepeated)) ++T.Errors;
	}
	T.Poll();
	if (!bDraining) Caster->PlayExample(T.Frame / 60. + 0.35);
	if (Pages && (T.Frame == 71 || T.Frame == 72))
	{
		FString Error;
		auto* Head = DuplicateObject<UEAnimPart>(Part, this);
		if (T.Frame == 71)
		{
			Head->RigSignature ^= 1u;
			const auto Revision = Main->ReadSurfaceStats().Revision;
			T.bInvalidRefused = !Main->ConfigurePaged(Pages, {Head}, TrialViews::Budget, Error) &&
				Main->ReadSurfaceStats().Revision == Revision;
		}
		else
		{
			for (auto& V : Head->Vertices)
				if (V.Position.Z > 140 && V.Joints.X == 1) V.Position.Y *= 1.35f;
			T.bSwap = Main->ConfigurePaged(Pages, {Head}, TrialViews::Budget, Error);
		}
	}
	if (bDraining)
	{
		FString DrainError;
		T.bDrained = Main->DrainPageReads(DrainError);
		if (!DrainError.IsEmpty()) ++T.Errors;
	}
	const auto Stats = Main->ReadSurfaceStats();
	const auto S = Main->ReadPageStats();
	if (S.Failed || S.TicketConflicts || S.PrematureReads || S.ReservedBytes > TrialViews::Budget || S.Released + S.ActiveReads != S.Reads ||
		(Stats.bPaged && S.Resident == 0)) ++T.Errors;
	T.PageCSV += FString::Printf(TEXT("%d,%.3f,%.3f,%d,%d,%d,%d,%d,%d,%d,%lld,%llu,%llu,%llu,%llu,%llu,%d,%d,%d,%llu\n"),
		T.Frame, Millis, DeltaSeconds * 1000.0, Pages != nullptr, S.Requested, S.Loaded, S.Uploading, S.Resident,
		S.Retiring, S.Failed, S.ReservedBytes, S.Issued, S.Uploaded, S.Discarded, S.Reads, S.Released, S.ActiveReads,
		PipelineStateCache::IsPSOPrecachingEnabled(), PipelineStateCache::GetNumActivePipelinePrecompileTasks(),
		uint64(FPlatformMemory::GetStats().PeakUsedPhysical));
	T.AuditCSV += FString::Printf(TEXT("%d,%d,%d,%d,%d,%d,%llu,%llu,%d,%d,%d,%u,%d\n"), T.Frame, bDraining, T.bDrained,
		T.Body.MissingStamps(), T.Shadow.MissingStamps(), T.Cull.MissingStamps(), S.TicketConflicts, S.PrematureReads,
		T.SyncCount->Load(), Main->IsPSOPrecaching(), Caster->IsPSOPrecaching(), PipelineStateCache::NumActivePrecacheRequests(), T.Contacts);
	if (bDraining)
	{
		if (++T.Frame == 239)
		{
			if (T.bStage && (!Pages || T.SeenAssets.Num() != 8 || !S.Uploaded || !S.Released || S.ReservedBytes ||
				S.ActiveReads || S.Issued != S.Uploaded + S.Discarded || S.Reads != S.Released)) ++T.Errors;
			T.Finish();
			SetActorTickEnabled(false);
		}
		return;
	}
	if (Stats.bFallback) ++T.Cold;
	if (Stats.bPaged) ++T.Hot;
	T.Packets += FString::Printf(TEXT("%d,%llu,%d,%d,%d,%llu,%d,%d\n"), T.Frame, Stats.Revision,
		Main->ResidentPageCount(), Stats.bPaged, Stats.bFallback, Main->GetTeleportSerial(), T.bSwap, T.bInvalidRefused);

	const bool bSave = T.Frame == 27 || T.Frame == 73 || T.Frame == 121 || T.Frame == 181;
	if (T.Frame == 120)
	{
		// The camera component notification alone does not set the rendering view's cut flag.
		if (auto* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
			PC->PlayerCameraManager->SetGameCameraCutThisFrame();
	}
	if (T.Frame % 5 == 0 || bSave)
	{
		Capture->bCameraCutThisFrame = T.Frame == 120;
		Capture->CaptureScene();
		if (bSave) T.Copy(Capture->TextureTarget);
	}
	++T.Frame;
}
