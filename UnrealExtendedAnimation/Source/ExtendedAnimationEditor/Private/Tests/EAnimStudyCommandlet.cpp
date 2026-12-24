// Copyright Moon Punch Games. All Rights Reserved.

#include "Tests/EAnimStudyCommandlet.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "AssetCompilingManager.h"
#include "Containers/Ticker.h"
#include "RenderingThread.h"
#include "RHICommandList.h"

DEFINE_LOG_CATEGORY_STATIC(LogEAnimStudy,Log,All);

int32 UEAnimStudyCommandlet::Main(const FString& Params)
{
#if WITH_DEV_AUTOMATION_TESTS
	FString MeshList;
	TArray<FString> Meshes;
	FParse::Value(FCommandLine::Get(),TEXT("ExtendedAnimationMeshes="),MeshList,false);
	MeshList.ParseIntoArray(Meshes,TEXT(","),true);
	const bool bChecks = FParse::Param(FCommandLine::Get(),TEXT("ExtendedAnimationChecks"));
	const bool bStudy = FParse::Param(FCommandLine::Get(),TEXT("ExtendedAnimationStudy"));
	const bool bImages = FParse::Param(FCommandLine::Get(),TEXT("ExtendedAnimationImages"));
	if (bImages && (!bStudy || GUsingNullRHI || !GDynamicRHI || !FParse::Param(FCommandLine::Get(),TEXT("AllowCommandletRendering"))))
	{
		UE_LOG(LogEAnimStudy,Error,TEXT("Image studies require -ExtendedAnimationStudy -AllowCommandletRendering with an active renderer."));
		return 2;
	}
	if (bChecks ? (bStudy || !Meshes.IsEmpty()) : (Meshes.IsEmpty() || (bStudy && Meshes.Num()!=4)))
	{
		UE_LOG(LogEAnimStudy,Error,TEXT("Pass -ExtendedAnimationChecks alone or supply a comma-separated -ExtendedAnimationMeshes list and a source sequence. The study requires four meshes."));
		return 2;
	}
	auto& Framework = FAutomationTestFramework::Get();
	if (Framework.GetCurrentTest() || (!bChecks && !Framework.ContainsTest(TEXT("FEAnimConsumerTrial"))) ||
		(bStudy && !Framework.ContainsTest(TEXT("FEAnimConsumerStudy"))))
	{
		UE_LOG(LogEAnimStudy,Error,TEXT("Tests are unavailable or another automation run is active."));
		return 2;
	}
	int32 Failures = 0;
	auto Run = [&](const FString& Test, const FString& Parameter, const FString& Display)
	{
		const FString FullName = bChecks ? Display : TEXT("UnrealExtendedAnimation.Trial.")+Display;
		Framework.StartTestByName(Parameter.IsEmpty() ? Test : Test+TEXT(" ")+Parameter,0,FullName);
		if (!Framework.GetCurrentTest())
		{
			UE_LOG(LogEAnimStudy,Error,TEXT("Failed to start %s"),*FullName);
			++Failures;
			return;
		}
		// The commandlet has no viewport tick. Complete asynchronous uploads and readbacks
		// only for renderer tests, with the same finite timeout as the automation queue.
		const double Deadline = FPlatformTime::Seconds()+35.;
		while (!Framework.ExecuteLatentCommands())
		{
			if (!bChecks || GUsingNullRHI || !GDynamicRHI || FPlatformTime::Seconds() >= Deadline)
			{
				Framework.GetCurrentTest()->AddError(TEXT("Test left pending latent work in the commandlet."));
				Framework.DequeueAllCommands();
				break;
			}
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FTSTicker::GetCoreTicker().Tick(.001f);
			ENQUEUE_RENDER_COMMAND(EAnimStudySubmit)([](FRHICommandListImmediate& Cmd)
			{
				Cmd.ImmediateFlush(EImmediateFlushType::FlushRHIThread, ERHISubmitFlags::SubmitToGPU);
			});
			FlushRenderingCommands();
			FPlatformProcess::Sleep(.001f);
		}
		FAutomationTestExecutionInfo Info;
		const bool bPassed = Framework.StopTest(Info) && Info.bSuccessful && Info.GetErrorTotal()==0;
		for (const auto& Entry : Info.GetEntries())
		{
			if (Entry.Event.Type == EAutomationEventType::Error)
			{
				UE_LOG(LogEAnimStudy,Error,TEXT("%s"),*Entry.Event.Message);
			}
			else if (Entry.Event.Type == EAutomationEventType::Warning)
			{
				UE_LOG(LogEAnimStudy,Warning,TEXT("%s"),*Entry.Event.Message);
			}
			else
			{
				UE_LOG(LogEAnimStudy,Display,TEXT("%s"),*Entry.Event.Message);
			}
		}
		UE_LOG(LogEAnimStudy,Display,TEXT("EAnimStudy result={%s} path=%s"),bPassed ? TEXT("Success") : TEXT("Fail"),*FullName);
		if (!bPassed) ++Failures;
	};
	if (bChecks)
	{
		TArray<FAutomationTestInfo> Tests;
		Framework.SetRequestedTestFilter(EAutomationTestFlags::EngineFilter);
		Framework.GetValidTestNames(Tests);
		const bool bRender = !GUsingNullRHI && GDynamicRHI && FParse::Param(FCommandLine::Get(),TEXT("AllowCommandletRendering"));
		TSet<FString> Executed;
		int32 Count = 0;
		for (const auto& Entry : Tests)
		{
			const FString& Path = Entry.GetFullTestPath();
			if (!Path.StartsWith(TEXT("UnrealExtendedAnimation.")) || Path.StartsWith(TEXT("UnrealExtendedAnimation.Trial.")) ||
				!EnumHasAnyFlags(Entry.GetTestFlags(),EAutomationTestFlags::CommandletContext) ||
				(!bRender && EnumHasAnyFlags(Entry.GetTestFlags(),EAutomationTestFlags::NonNullRHI))) continue;
			Run(Entry.GetTestName(),Entry.GetTestParameter(),Path);
			Executed.Add(Entry.GetTestName());
			++Count;
		}
		// UE 5.6 can omit NonNullRHI tests from discovery in a rendering commandlet.
		// Require the named readbacks when an actual renderer is active.
		if (bRender)
		{
			auto Require = [&](const TCHAR* Name,const TCHAR* Label)
			{
				if (Executed.Contains(Name)) return;
				if (!Framework.ContainsTest(Name))
				{
					UE_LOG(LogEAnimStudy,Error,TEXT("Missing renderer check %s"),Name);
					++Failures;
					return;
				}
				Run(Name,FString(),FString(TEXT("UnrealExtendedAnimation.Render."))+Label);
				++Count;
			};
			Require(TEXT("FEAnimAutoFabricTest"),TEXT("ComponentGarment"));
			Require(TEXT("FEAnimPagedParityTest"),TEXT("PagedParity"));
			Require(TEXT("FEAnimSurfaceParityTest"),TEXT("PaletteParity"));
			Require(TEXT("FEAnimFinishedTest"),TEXT("SurfaceCacheParity"));
			Require(TEXT("FEAnimFabricParityTest"),TEXT("GarmentSurfaceParity"));
			// Imported skeletal fixtures can still have outstanding material requests at shutdown.
			FAssetCompilingManager::Get().FinishAllCompilation();
			FlushRenderingCommands();
		}
		else if (FParse::Param(FCommandLine::Get(),TEXT("AllowCommandletRendering")))
		{
			UE_LOG(LogEAnimStudy,Error,TEXT("Rendering requested without an active RHI."));
			return 2;
		}
		UE_LOG(LogEAnimStudy,Display,TEXT("Plugin checks: %d executed, %d failed."),Count,Failures);
		return Count==0 ? 2 : (Failures ? 1 : 0);
	}
	for (const auto& Path : Meshes)
		Run(TEXT("FEAnimConsumerTrial"),Path,TEXT("Consumer.")+FPaths::GetBaseFilename(Path));
	if (bStudy)
		for (const TCHAR* Name : {TEXT("GuardAndHandoff"),TEXT("CustomerLine"),TEXT("PoseCosts")})
			Run(TEXT("FEAnimConsumerStudy"),Name,FString(TEXT("Study."))+Name);
	if (bImages)
	{
		FAssetCompilingManager::Get().FinishAllCompilation();
		FlushRenderingCommands();
	}
	return Failures ? 1 : 0;
#else
	UE_LOG(LogEAnimStudy,Error,TEXT("This editor does not include development automation tests."));
	return 2;
#endif
}
