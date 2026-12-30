// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

EXTENDEDDISCORD_API DECLARE_LOG_CATEGORY_EXTERN(LogExtendedDiscord, Log, All);

class FExtendedDiscordModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
