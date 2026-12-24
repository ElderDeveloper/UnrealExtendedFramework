// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimRender.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "EAnimPose.h"
#include "Misc/AutomationTest.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIGPUReadback.h"

namespace EAnimRender
{
	// The production path never reads back pose data. Tests poll a fence across engine ticks.
	struct FComparison
	{
		TUniquePtr<FRHIGPUBufferReadback> Readback;
		TArray<FVector4f> Rows;
		TAtomic<bool> bDone{false};
	};

	class FCheckPose final : public IAutomationLatentCommand
	{
	public:
		FCheckPose(FAutomationTestBase& InTest, TSharedRef<FComparison> InState, TArray<FTransform>&& InExpected)
			: Test(InTest), State(InState), Expected(MoveTemp(InExpected)) {}

		FCheckPose(FAutomationTestBase& InTest, TSharedRef<FComparison> InState, TArray<FVector4f>&& InSurface)
			: Test(InTest), State(InState), Surface(MoveTemp(InSurface)) {}

		virtual bool Update() override
		{
			if (!State->bDone.Load())
			{
				if (GetCurrentRunTime() > 30)
				{
					Test.AddError(TEXT("Timed out waiting for EAnim palette on GPU."));
					return true;
				}
				ENQUEUE_RENDER_COMMAND(EAnimReadbackPoll)([Result = State](FRHICommandListImmediate&)
				{
					if (!Result->Readback || !Result->Readback->IsReady()) return;
					const uint32 Bytes = Result->Rows.Num() * sizeof(FVector4f);
					const void* Source = Result->Readback->Lock(Bytes);
					if (Source) FMemory::Memcpy(Result->Rows.GetData(), Source, Bytes);
					Result->Readback->Unlock();
					Result->Readback.Reset();
					Result->bDone.Store(true);
				});
				return false;
			}
			if (!Surface.IsEmpty())
			{
				float PeakPosition = 0, PeakDirection = 0;
				for (int32 I = 0; I < Surface.Num(); ++I)
				{
					const FVector4f& Actual = State->Rows[I];
					if (Actual.ContainsNaN() || Actual.W != Surface[I].W)
					{
						Test.AddError(FString::Printf(TEXT("Invalid cached vertex, sign or GPU stamp at row %d"), I));
						return true;
					}
					const float Error = FVector3f(Actual - Surface[I]).Size();
					float& Peak = I % 3 == 0 ? PeakPosition : PeakDirection;
					Peak = FMath::Max(Peak, Error);
				}
				Test.AddInfo(FString::Printf(TEXT("%d finished GPU vertices, peak %.7f cm, basis error %.7f."),
					Surface.Num() / 3, PeakPosition, PeakDirection));
				Test.TestTrue(TEXT("Cached position error under 0.01 cm"), PeakPosition < 0.01f);
				Test.TestTrue(TEXT("Cached directions agree with CPU"), PeakDirection < 0.0002f);
				return true;
			}
			double MaxDistance = 0, MaxDegrees = 0;
			for (int32 I = 0; I < Expected.Num(); ++I)
			{
				const FVector4f& R = State->Rows[I * 3];
				const FQuat Rotation(R.X, R.Y, R.Z, R.W);
				const FVector Position(FVector3f(State->Rows[I * 3 + 1]));
				const FVector Scale(FVector3f(State->Rows[I * 3 + 2]));
				if (!Rotation.IsNormalized() || Position.ContainsNaN() || !Scale.Equals(Expected[I].GetScale3D(), 0.0002))
				{
					Test.AddError(FString::Printf(TEXT("Invalid GPU transform or scale at sample joint %d."), I));
					return true;
				}
				MaxDistance = FMath::Max(MaxDistance, FVector::Distance(Position, Expected[I].GetTranslation()));
				MaxDegrees = FMath::Max(MaxDegrees, FMath::RadiansToDegrees(Rotation.GetNormalized().AngularDistance(Expected[I].GetRotation())));
			}
			Test.AddInfo(FString::Printf(TEXT("Compared %d GPU joints. Peak %.6f cm, %.6f degrees."), Expected.Num(), MaxDistance, MaxDegrees));
			Test.TestTrue(TEXT("Peak translation under 0.01 cm"), MaxDistance < 0.01);
			Test.TestTrue(TEXT("Peak rotation under 0.01 degrees"), MaxDegrees < 0.01);
			return true;
		}

	private:
		FAutomationTestBase& Test;
		TSharedRef<FComparison> State;
		TArray<FTransform> Expected;
		TArray<FVector4f> Surface;
	};

	void EnqueueSurfaceCheck(FAutomationTestBase& Test, FMesh&& Mesh, FFrame&& Frame, TArray<FVector4f>&& Expected)
	{
		const int32 Surfaces = AssignSurfaceRows(Frame, Mesh.Vertices.Num(), MAX_int64, 0);
		if (!Test.TestEqual(TEXT("All finished vertex rows expected"), Surfaces * Mesh.Vertices.Num() * 3, Expected.Num())) return;
		const auto State = MakeShared<FComparison>();
		State->Rows.SetNumZeroed(Expected.Num());
		ENQUEUE_RENDER_COMMAND(EAnimFinishedRead)([State, Surfaces, Data = MoveTemp(Mesh), Inputs = MoveTemp(Frame)]
			(FRHICommandListImmediate& RHICmdList) mutable
		{
			State->Readback = MakeUnique<FRHIGPUBufferReadback>(TEXT("EAnim.SurfaceParity"));
			FRDGBuilder Graph(RHICmdList);
			const int32 Count = Data.Vertices.Num();
			const auto Geometry = CreateStructuredBuffer(Graph, TEXT("EAnim.TestGeometry"), sizeof(FVector4f),
				Count * 8u, Data.Vertices.GetData(), Count * sizeof(FVertex));
			const auto Rest = CreateStructuredBuffer(Graph, TEXT("EAnim.TestRest"), MoveTemp(Data.Rest));
			const auto Keys = CreateStructuredBuffer(Graph, TEXT("EAnim.TestKeys"), MoveTemp(Data.Keys));
			const auto Binds = CreateStructuredBuffer(Graph, TEXT("EAnim.TestBinds"), MoveTemp(Data.InverseBinds));
			const auto Actors = CreateStructuredBuffer(Graph, TEXT("EAnim.TestActors"), MoveTemp(Inputs.Instances));
			const auto Palette = Solve(Graph, Rest, Keys, Inputs, Inputs.JointCount, 17);
			const auto Out = FinishSurface(Graph, Geometry, Binds, Palette, Actors, Count, Surfaces);
			AddEnqueueCopyPass(Graph, State->Readback.Get(), Out, State->Rows.Num() * sizeof(FVector4f));
			Graph.Execute();
		});
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckPose>(Test, State, MoveTemp(Expected)));
	}

	void EnqueuePoseCheck(FAutomationTestBase& Test, FMesh&& Mesh, FFrame&& Frame, TArray<FTransform>&& Expected)
	{
		const auto State = MakeShared<FComparison>();
		State->Rows.SetNumZeroed(Expected.Num() * 3);
		ENQUEUE_RENDER_COMMAND(EAnimReadbackStart)([State, Rest = MoveTemp(Mesh.Rest), Keys = MoveTemp(Mesh.Keys),
			Inputs = MoveTemp(Frame)](FRHICommandListImmediate& RHICmdList) mutable
		{
			State->Readback = MakeUnique<FRHIGPUBufferReadback>(TEXT("EAnim.PaletteParity"));
			FRDGBuilder Graph(RHICmdList);
			FRDGBufferRef ActiveKeys = Inputs.Pages ? AssembleAtlas(Graph, Inputs.Pages) :
				CreateStructuredBuffer(Graph, TEXT("EAnim.TestKeys"), MoveTemp(Keys));
			FRDGBufferRef Out = Solve(Graph, CreateStructuredBuffer(Graph, TEXT("EAnim.TestRest"), MoveTemp(Rest)),
				ActiveKeys, Inputs, Inputs.JointCount, 1);
			AddEnqueueCopyPass(Graph, State->Readback.Get(), Out, State->Rows.Num() * sizeof(FVector4f));
			Graph.Execute();
		});
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckPose>(Test, State, MoveTemp(Expected)));
	}
}
#endif
