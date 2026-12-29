// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#if WITH_EDITOR
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

class FEELocWorkbenchCommands final : public TCommands<FEELocWorkbenchCommands>
{
public:
	FEELocWorkbenchCommands()
		: TCommands(TEXT("UEFLocalizationWorkbench"), NSLOCTEXT("EELocCommands", "CommandGroup", "Localization Workbench"),
			NAME_None, FAppStyle::GetAppStyleSetName()) {}
	void RegisterCommands() override;
	TSharedPtr<FUICommandInfo> Save, Search, Validate, Help, Previous, Next, Back;
};
#endif
