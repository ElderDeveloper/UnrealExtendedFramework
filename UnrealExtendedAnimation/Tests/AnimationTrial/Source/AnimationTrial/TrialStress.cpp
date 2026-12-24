// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialStress.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Serialization/ArchiveCountMem.h"

bool FTrialStress::Begin(UEAnimMotionBank& Source,UEAnimPart& Mesh,bool bCold,FString& Error)
{
	bPrimeViews = FParse::Param(FCommandLine::Get(), TEXT("TrialPrimeViews"));
	Program.Reset(NewObject<UEAnimMotionProgram>());
	Program->Bank = &Source;
	Part.Reset(&Mesh);
	if (!Program->PopulateFromBank() || !Survivors.Bind(Program.Get()).bSuccess ||
		!Cancelled.Bind(Program.Get()).bSuccess) return false;
	if (bCold)
	{
		// Only the page table is prefetched. The payloads are soft references.
		Manifest.Reset(LoadObject<UEAnimPageSet>(nullptr,TEXT("/Game/Trial/Pages.Pages")));
		if (!Manifest.IsValid() || !Manifest->Bank || !Manifest->Bank->Rig ||
			Manifest->Bank->Rig->Signature()!=Source.Rig->Signature()) return false;
		for (const auto& Take : Source.Takes)
		{
			const auto* Other = Manifest->Bank->FindTake(Take.Id);
			if (!Other || Other->DerivedKey != Take.DerivedKey)
			{
				Error = TEXT("The forced miss requires a matching resident fallback.");
				return false;
			}
		}
	}
	Trace = TEXT("frame,steps,admitted,interruptions,contacts,event_hash,revision,texture_bytes,paged,fallback,requested,uploading,resident,failed,read_groups,active_reads,ticket_conflicts,premature_reads\n");
	Passes = TEXT("frame,epoch,revision,view,shader,drawn,vertices,triangles,poses,indirect,working_bytes,surface_bytes,verified\n");
	return true;
}

bool FTrialStress::ReadyForTake(UEAnimSurfaceComponent& Surface)
{
	// A registered component can still be waiting for its proxy. Keep the
	// initial revision visible until the renderer has actually consumed it.
	if (!PreparationTicks++) PreparationStarted = FPlatformTime::Seconds();
	const double Elapsed = FPlatformTime::Seconds() - PreparationStarted;
	Collect(-1, Surface);
	// Warm pairs can start while the device is still changing clocks after
	// launch. Render the same fixed number of initial views on both runs.
	// No animation input advances and no trial frame is dropped.
	if (Surface.IsPSOPrecaching() || !Drawn.Contains(Surface.ReadSurfaceStats().Revision) ||
		(bPrimeViews && PreparationViews < 240))
	{
		if (Elapsed >= 60.)
		{
			UE_LOG(LogTemp,Error,TEXT("Initial view preparation timed out after %d views."), PreparationViews);
			FPlatformMisc::RequestExitWithStatus(false,1);
		}
		return false;
	}
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("Trial");
	IFileManager::Get().MakeDirectory(*Folder, true);
	const FString Record = FString::Printf(TEXT("preparation_ticks,preparation_ms,initial_views,primed\n%d,%.4f,%d,%d\n"),
		PreparationTicks, 1000. * Elapsed, PreparationViews, int32(bPrimeViews));
	if (!FFileHelper::SaveStringToFile(Record, *(Folder/TEXT("Preparation.csv"))))
	{
		FPlatformMisc::RequestExitWithStatus(false,1);
		return false;
	}
	return true;
}

bool FTrialStress::Before(int32 Frame,const TArray<FEAnimSurfaceFrame>& Batch,UEAnimSurfaceComponent& Surface,FString& Error)
{
	if (Surface.bTraceResidency)
	{
		if (!Frame) BeginStorage();
		InputBytes = Batch.GetAllocatedSize();
		for (const auto& Input : Batch)
			InputBytes += Input.Mask.GetAllocatedSize() + Input.ComponentPose.GetAllocatedSize() +
				Input.Garment.GetAllocatedSize() + Input.GarmentNormals.GetAllocatedSize();
	}
	if (!Frame)
	{
		TMap<double,int32> Index;
		Attacking.Init(false,Batch.Num());
		for (const auto& Sample : Batch)
		{
			const double Phase = Sample.BaseSeconds;
			int32& Slot = Index.FindOrAdd(Phase,INDEX_NONE);
			if (Slot==INDEX_NONE)
			{
				Slot = Phases.Add(MakeUnique<FClock>());
				auto& Clock = *Phases[Slot];
				Clock.Offset = Phase;
				if (!Clock.Player.Bind(Program.Get()).bSuccess || !Clock.Player.Start(Sample.Base)) return false;
				Clock.Player.Seek(Phase);
			}
			auto& Clock = *Phases[Slot];
			Clock.Members = HashCombineFast(Clock.Members,uint32(Sample.InstanceId));
			++Clock.Count;
		}
	}
	else for (auto& Ptr : Phases)
	{
		auto& Clock = *Ptr;
		Clock.Player.Advance(1./60.);
		auto Crossed = [&](int32 F) { return FMath::FloorToInt(Clock.Offset+F/60.-.5+1.e-9); };
		const int32 Expected = Crossed(Frame)-Crossed(Frame-1);
		if (Clock.Player.Events.Num()!=Expected) {Error=TEXT("Step count changed at a page or camera boundary."); return false;}
		if (Expected)
		{
			const auto& E = Clock.Player.Events[0];
			if (E.Id!=TEXT("step") || E.Kind!=EEAnimBoundary::Impulse) return false;
			Steps += Clock.Count;
			EventHash = HashCombineFast(EventHash,HashCombineFast(Clock.Members,uint32(Frame)));
		}
	}
	if (Frame==93)
	{
		for (const auto& S : Batch)
			if (!S.Overlay.IsNone()) {Attacking[S.InstanceId]=true; ++Admitted;}
		if (Admitted && (!Survivors.Start(TEXT("reach")) || !Cancelled.Start(TEXT("reach")))) return false;
	}
	if (Admitted && Frame>93 && Frame<=153)
	{
		if (Frame==120)
		{
			// Contact and hard cancellation tie. Withdraw the cancelled cohort before crossing its marker.
			if (!Cancelled.Start(TEXT("move"))) return false;
			for (const auto& S : Batch)
			{
				if (!Attacking[S.InstanceId]) continue;
				const bool bLost = S.Overlay.IsNone();
				Interruptions += int32(bLost);
				EventHash = HashCombineFast(EventHash,uint32(S.InstanceId*2+bLost));
			}
			if (FMath::Abs(2*Interruptions-Admitted)>1) return false;
		}
		if (Frame<120) Cancelled.Advance(1./60.);
		Survivors.Advance(1./60.);
		if (!Cancelled.Events.IsEmpty() || Survivors.Events.Num()!=int32(Frame==120)) return false;
		if (Frame==120)
		{
			if (Survivors.Events[0].Id!=TEXT("contact")) return false;
			Contacts = Admitted-Interruptions;
		}
	}
	// Rebind to the independently cooked manifest at the cut. Its world pool is still cold.
	if (Frame==120 && Manifest.IsValid() && !Surface.ConfigurePaged(Manifest.Get(),{Part.Get()},1<<20,Error)) return false;
	return true;
}

bool FTrialStress::After(int32 Frame,UEAnimSurfaceComponent& Surface,uint64 ControllerBytes)
{
	SelectorBytes = ControllerBytes;
	const auto S = Surface.ReadSurfaceStats();
	const auto P = Surface.ReadPageStats();
	if (P.Failed || P.TicketConflicts || P.PrematureReads)
	{
		UE_LOG(LogTemp,Error,TEXT("Unsafe page lifetime on frame %d. Failed %d conflicts %llu early reads %llu"),
			Frame,P.Failed,P.TicketConflicts,P.PrematureReads);
		return false;
	}
	if (Frame==120) bColdFallback=S.bFallback;
	if (Frame>120 && S.bPaged) bRestored=true;
	Trace += FString::Printf(TEXT("%d,%d,%d,%d,%d,%08X,%llu,%lld,%d,%d,%d,%d,%d,%d,%llu,%d,%llu,%llu\n"),
		Frame,Steps,Admitted,Interruptions,Contacts,EventHash,S.Revision,S.TextureBytes,S.bPaged,S.bFallback,
		P.Requested,P.Uploading,P.Resident,P.Failed,P.Reads,P.ActiveReads,P.TicketConflicts,P.PrematureReads);
	Collect(Frame,Surface);
	if (Surface.bTraceResidency) SampleStorage(Frame, Surface);
	return true;
}

void FTrialStress::Collect(int32 Frame,UEAnimSurfaceComponent& Surface)
{
	TArray<FEAnimPassTrace> Data;
	Surface.ReadPasses(Data, LastPass);
	for (const auto& V : Data)
	{
		if (V.Serial<=LastPass) continue;
		if (V.Serial!=LastPass+1) ++BadStamps;
		LastPass=V.Serial;
		if (V.Shader==TEXT("EAnimView"))
		{
			Drawn.Add(V.Revision);
			if (Frame < 0 && V.Revision == 1) ++PreparationViews;
		}
		if (V.Shader==TEXT("EAnimGPU"))
		{
			if (V.bVerified)
			{
				++Verified;
				Matched.Add(V.Revision);
				VerifiedRevision = FMath::Max(VerifiedRevision,V.Revision);
			}
			else ++BadStamps;
		}
		Passes += FString::Printf(TEXT("%d,%llu,%llu,%u,%s,%d,%u,%u,%d,%d,%u,%u,%d\n"),Frame,V.Epoch,V.Revision,
			V.ViewKey,*V.Shader.ToString(),V.Instances,V.Vertices,V.Triangles,V.Poses,V.bIndirect,V.WorkingBytes,V.SurfaceBytes,V.bVerified);
	}
}

void FTrialStress::Retire(int32 Frame,UEAnimSurfaceComponent& Surface,const FString& Folder)
{
	// Keep rendering after the measurement window. No more simulation or command input.
	Collect(Frame,Surface);
	FString Error;
	const bool bDone = Surface.DrainPageReads(Error);
	const auto S = Surface.ReadSurfaceStats();
	const auto P = Surface.ReadPageStats();
	if (Surface.bTraceResidency) SampleStorage(Frame, Surface);
	const bool bFinal = S.TextureBytes>0 || (Verified && VerifiedRevision==S.Revision && !Drawn.IsEmpty() && Drawn.Difference(Matched).IsEmpty());
	if (Frame<300 && Error.IsEmpty() && (!bDone || !bFinal || Frame<244)) return;
	const FString Record = FString::Printf(TEXT("retired,verified,bad_stamps,final_revision,verified_revision,reads,released,uploads,uploaded,discarded,reserved_bytes,conflicts,early_reads\n%d,%d,%d,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%lld,%llu,%llu\n"),
		bDone,Verified,BadStamps,S.Revision,VerifiedRevision,P.Reads,P.Released,P.Issued,P.Uploaded,P.Discarded,P.ReservedBytes,P.TicketConflicts,P.PrematureReads);
	const bool bSaved = FFileHelper::SaveStringToFile(Record,*(Folder/TEXT("Retirement.csv"))) && Save(Folder) &&
		(!Surface.bTraceResidency || SaveStorage(Folder,Surface));
	if (!bSaved || !bDone || !bFinal || BadStamps || !Error.IsEmpty() || P.Failed || P.ActiveReads ||
		P.TicketConflicts || P.PrematureReads || P.ReservedBytes || P.Reads!=P.Released || P.Issued!=P.Uploaded+P.Discarded)
	{
		UE_LOG(LogTemp,Error,TEXT("Incomplete stress trial %s %s"),*Record,*Error);
		FPlatformMisc::RequestExitWithStatus(false,1);
	}
	else FPlatformMisc::RequestExit(false);
}

void FTrialStress::BeginStorage()
{
	// Count each shared UObject once, including both simulation banks at a cold rebind.
	// FArchiveCountMem counts nested property allocations, including FEAnimPlane::Texels.
	TSet<UObject*> Assets;
	auto AddAsset = [&](UObject* Asset)
	{
		if (!Asset || Assets.Contains(Asset)) return;
		Assets.Add(Asset);
		AssetBytes += Asset->GetClass()->GetStructureSize() + FArchiveCountMem(Asset, true).GetMax();
	};
	AddAsset(Program.Get());
	AddAsset(Program->Bank);
	AddAsset(Program->Bank->Rig);
	AddAsset(Program->Quality);
	AddAsset(Part.Get());
	if (Manifest.IsValid())
	{
		AddAsset(Manifest.Get());
		AddAsset(Manifest->Bank);
		AddAsset(Manifest->Bank->Rig);
		// Charge even pages never requested, without resolving their soft references.
		for (const auto& Table : Manifest->Tables)
			for (const auto& Ref : Table.Value.Pages)
				AllPageBytes += sizeof(UEAnimMotionPage) + Table.Value.DerivedKey.GetAllocatedSize() + Ref.Bytes;
	}
	StorageTrace = TEXT("frame,assets,inputs,players,cache,stream,diagnostics,cpu,reserved,published,revision,proxy_peak,immutable_peak,history_peak,transient_peak,gpu_issued,packet_issued,upload_issued\n");
}

void FTrialStress::SampleStorage(int32 Frame,const UEAnimSurfaceComponent& Surface)
{
	const auto R = Surface.ReadStorageStats();
	const auto P = Surface.ReadPageStats();
	uint64 Players = SelectorBytes + Phases.GetAllocatedSize() + Attacking.GetAllocatedSize() +
		sizeof(Survivors) + Survivors.GetAllocatedSize() + sizeof(Cancelled) + Cancelled.GetAllocatedSize();
	for (const auto& Phase : Phases)
		Players += sizeof(FClock) + Phase->Player.GetAllocatedSize();

	// Report diagnostics separately. The profiling CSV strings are harness output.
	const uint64 CPU = Players + InputBytes + R.CacheBytes + R.StreamBytes + R.TraceBytes;
	PeakCPU = FMath::Max(PeakCPU, CPU);
	PeakReserved = FMath::Max(PeakReserved, uint64(P.ReservedBytes));
	++StorageSamples;
	StorageTrace += FString::Printf(TEXT("%d,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%lld,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n"),
		Frame,AssetBytes,InputBytes,Players,R.CacheBytes,R.StreamBytes,R.TraceBytes,CPU,P.ReservedBytes,R.Published,R.Revision,
		R.PeakProxyBytes,R.PeakImmutableBytes,R.PeakRetainedBytes,R.PeakTransientBytes,R.IssuedGPUBytes,R.IssuedPacketBytes,R.IssuedUploadBytes);
}

bool FTrialStress::SaveStorage(const FString& Folder,const UEAnimSurfaceComponent& Surface) const
{
	const auto R = Surface.ReadStorageStats();
	const auto P = Surface.ReadPageStats();
	const uint64 Pool = Manifest.IsValid() ? 1ull << 20 : 0;
	constexpr uint64 Limit = 512ull << 20;
	// Sum independently recorded high-water marks, never subtract process working sets.
	const uint64 PeakParts = AssetBytes + PeakCPU + PeakReserved + R.PeakProxyBytes + R.PeakImmutableBytes +
		R.PeakRetainedBytes + R.PeakTransientBytes;
	// Conservative payload budget: keep both sides of a rebind, the entire streaming
	// reservation and every issued packet, solve, atlas, upload and staging copy for
	// the full shot. Include 64 KiB padding per graph-local input, atlas and readback
	// and per issued page. Retained history is already a subset of issued buffers.
	// Excludes shared engine/driver heaps, shader code, targets and test output.
	const uint64 Padding = (4 * R.Published + P.Issued) * 65536ull;
	const uint64 Charge = AssetBytes + AllPageBytes + Pool + 2 * (PeakCPU + R.PeakProxyBytes) +
		R.IssuedGPUBytes + R.IssuedPacketBytes + 2 * R.IssuedUploadBytes + Padding;
	const bool bPass = !R.bUnsupported && AssetBytes && PeakCPU && R.PeakProxyBytes && R.PeakImmutableBytes &&
		R.PeakRetainedBytes && R.PeakTransientBytes && R.IssuedPacketBytes && R.IssuedUploadBytes &&
		StorageSamples >= 241 && R.Published == 241 && R.Published == uint64(Verified) &&
		R.Revision == VerifiedRevision && PeakReserved <= Pool &&
		(!Manifest.IsValid() || (PeakReserved && AllPageBytes && P.Issued && P.Reads)) &&
		PeakParts <= Charge && Charge <= Limit;
	const FString Summary = FString::Printf(TEXT("pass,samples,published,revision,assets,page_assets,pool,peak_reserved,peak_cpu,peak_proxy,peak_immutable,peak_history,peak_transient,gpu_issued,packet_issued,upload_issued,padding,peak_parts,charged,limit\n%d,%d,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu\n"),
		bPass,StorageSamples,R.Published,R.Revision,AssetBytes,AllPageBytes,Pool,PeakReserved,PeakCPU,R.PeakProxyBytes,
		R.PeakImmutableBytes,R.PeakRetainedBytes,R.PeakTransientBytes,R.IssuedGPUBytes,R.IssuedPacketBytes,
		R.IssuedUploadBytes,Padding,PeakParts,Charge,Limit);
	return FFileHelper::SaveStringToFile(StorageTrace,*(Folder/TEXT("Residency.csv"))) &&
		FFileHelper::SaveStringToFile(Summary,*(Folder/TEXT("ResidencySummary.csv"))) && bPass;
}

bool FTrialStress::Save(const FString& Folder) const
{
	return FFileHelper::SaveStringToFile(Trace,*(Folder/TEXT("Stress.csv"))) &&
		FFileHelper::SaveStringToFile(Passes,*(Folder/TEXT("CrowdPasses.csv"))) && Steps>0 && Contacts+Interruptions==Admitted &&
		(!Manifest.IsValid() || (bColdFallback && bRestored));
}
