// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ToolMenuDelegates.h"

struct FToolMenuSection;

/** One submenu per editor plugin under the level editor's Extended Framework menu. */
class EXTENDEDFOUNDATIONEDITOR_API FEFEditorMenu
{
public:
	/** Register at startup with a stable plugin name. Build runs when the submenu opens. */
	static void Register(const void* Owner, FName Name, const FText& Label, const FText& Tooltip, FNewToolMenuDelegate Build);

	/** Call before releasing the plugin's commands or tab spawners. */
	static void Unregister(const void* Owner);

	/** Use the registered tab's icon, tooltip and title unless a shorter menu label is supplied. */
	static void AddTab(FToolMenuSection& Section, FName TabId, const FText& Label = FText::GetEmpty());
};
