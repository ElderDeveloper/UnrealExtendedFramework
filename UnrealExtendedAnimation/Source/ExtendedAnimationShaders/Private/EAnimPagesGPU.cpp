// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimPagesGPU.h"
#include "EAnimPose.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"

namespace EAnimRender
{
	struct FGPUPage
	{
		TRefCountPtr<FRDGPooledBuffer> Data;
		FGPUFenceRHIRef Fence;
		TAtomic<bool> bSubmitted{false};
	};

	struct FGPUPageGroup
	{
		TArray<FPageRef> Pages;
		FGPUFenceRHIRef LastCopy;
	};

	static bool Passed(const FGPUFenceRHIRef& Fence)
	{
		return Fence->NumPendingWriteCommands.GetValue() == 0 && Fence->Poll();
	}

	FPageRef StagePage(TSharedPtr<const TArray<FFloat16Color>> Pixels)
	{
		auto Page = MakeShared<FGPUPage>();
		ENQUEUE_RENDER_COMMAND(EAnimPageUpload)([Page, Pixels](FRHICommandListImmediate& RHICmdList)
		{
			FRDGBuilder Graph(RHICmdList);
			FRDGBufferRef Data = CreateStructuredBuffer(Graph, TEXT("EAnim.ResidentPage"), *Pixels, ERDGInitialDataFlags::NoCopy);
			Page->Data = ConvertToExternalAccessBuffer(Graph, Data, ERHIAccess::CopySrc);
			Graph.Execute();
			Page->Fence = RHICreateGPUFence(TEXT("EAnim.PageUploaded"));
			RHICmdList.WriteGPUFence(Page->Fence);
			Page->bSubmitted.Store(true);
		});
		return Page;
	}

	bool Uploaded(const FPageRef& Page)
	{
		return Page && Page->bSubmitted.Load() && Passed(Page->Fence);
	}

	FGroupRef GroupPages(TArray<FPageRef>&& Pages)
	{
		auto Group = MakeShared<FGPUPageGroup>();
		Group->Pages = MoveTemp(Pages);
		return Group;
	}

	int32 PageSize(const FPageRef& Page)
	{
		return Page->Data->GetSize() / sizeof(FFloat16Color);
	}

	bool FinishedReading(const FGroupRef& Group)
	{
		// The game thread waits for the proxy, the graph and queued commands to release
		// their references before inspecting the last copy fence. A dropped frame has none.
		return Group.IsUnique() && (!Group->LastCopy || Passed(Group->LastCopy));
	}

	FRDGBufferRef AssembleAtlas(FRDGBuilder& Graph, const FGroupRef& Group)
	{
		uint32 Bytes = 0;
		for (const auto& Page : Group->Pages) Bytes += Page->Data->GetSize();
		FRDGBufferRef Atlas = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(
			sizeof(FFloat16Color), Bytes / sizeof(FFloat16Color)), TEXT("EAnim.ActiveKeys"));
		uint32 Offset = 0;
		for (const auto& Page : Group->Pages)
		{
			const uint32 Count = Page->Data->GetSize();
			AddCopyBufferPass(Graph, Atlas, Offset, Graph.RegisterExternalBuffer(Page->Data), 0, Count);
			Offset += Count;
		}
		// Only the transient atlas is read by the solve. Resident pages are no longer
		// needed after their copies retire, even if a view keeps the resulting pose.
		Group->LastCopy = RHICreateGPUFence(TEXT("EAnim.PageReads"));
		Graph.AddPass(RDG_EVENT_NAME("EAnim.PageReads"), ERDGPassFlags::None, [Group, Fence = Group->LastCopy](FRHICommandList& RHICmdList)
		{
			RHICmdList.WriteGPUFence(Fence);
		});
		return Atlas;
	}
}
