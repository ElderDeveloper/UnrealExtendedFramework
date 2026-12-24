// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UWorld;

bool RunTrialTrace(const FString& Folder,UWorld* World);
void StartTrialGPUTimings();
bool SaveTrialGPUTimings(const FString& Folder);
