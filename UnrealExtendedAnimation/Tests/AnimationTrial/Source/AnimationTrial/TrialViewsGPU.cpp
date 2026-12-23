// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialViewsTrace.h"
#include "EAnimGPUCapture.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"

void StartTrialGPUTimings()
{
#if !UE_BUILD_SHIPPING
	EAnimGPUCapture::Start();
#endif
}

bool SaveTrialGPUTimings(const FString& Folder)
{
#if !UE_BUILD_SHIPPING
	TArray<EAnimGPUCapture::FSample> Samples;
	if (!EAnimGPUCapture::Stop(Samples)) return false;
	FString CSV(TEXT("rhiFrame,queue,scope,startCycles,endCycles,inclusiveUs\n"));
	for (const auto& S : Samples)
	{
		const FString Escaped = S.Name.Replace(TEXT("\""), TEXT("\"\""));
		CSV += FString::Printf(TEXT("%u,%u,\"%s\",%llu,%llu,%.4f\n"), S.Frame, S.Queue,
			*Escaped, S.Begin, S.End, FPlatformTime::ToSeconds64(S.End - S.Begin) * 1.e6);
	}
	IFileManager::Get().MakeDirectory(*Folder, true);
	return FFileHelper::SaveStringToFile(CSV, *(Folder / TEXT("GPUScopes.csv"))) && !Samples.IsEmpty();
#else
	return false;
#endif
}
