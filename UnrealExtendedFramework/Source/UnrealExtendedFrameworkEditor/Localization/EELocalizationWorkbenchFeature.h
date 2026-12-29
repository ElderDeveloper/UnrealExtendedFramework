// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class FSpawnTabArgs;
class SDockTab;

/**
 * Extended Localization Workbench editor feature.
 *
 * Registers the workbench nomad tab for the Framework submenu.
 * Provides localization discovery, context, authoring, validation, and pipeline orchestration
 * on top of the standard Unreal localization pipeline.
 */
class FEELocalizationWorkbenchFeature
{
public:
	static const FName TabId;

	void Register();
	void Unregister();

private:
	TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs& Args);

	bool bRegistered = false;
};

#endif // WITH_EDITOR
