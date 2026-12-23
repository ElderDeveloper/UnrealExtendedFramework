// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UEAnimRigBinding;
class UEAnimMotionBank;
class UEAnimPart;

/** Stages imports before modifying assets. The editor owns the encompassing transaction. */
struct EXTENDEDANIMATIONEDITOR_API FEAnimImporter
{
	static bool Reimport(UEAnimRigBinding& Rig, FString& Error);
	static bool Reimport(UEAnimMotionBank& Bank, FString& Error);
	static bool Reimport(UEAnimPart& Part, FString& Error);
#if WITH_DEV_AUTOMATION_TESTS
	/** Transient, single-take comparison only. The caller must report omitted terminal tracks and verify native parity. */
	static bool ProjectTrialTake(UEAnimMotionBank& Bank, TArray<FName>& Omitted, FString& Error);
#endif
	static bool ExportPages(UEAnimMotionBank& Bank, FString& Message);
	static void Publish(UObject* Asset);
};
