// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FESQLWorkbench;
class FJsonObject;
class FJsonValue;
class SWidget;

namespace ESQL
{
	EXTENDEDSQLEDITOR_API void RegisterProperties();
	EXTENDEDSQLEDITOR_API void UnregisterProperties();

	/** Register a successfully opened local workbench for pickers and asset moves. */
	EXTENDEDSQLEDITOR_API void TrackWorkbench(const FESQLWorkbench& Workbench, const FJsonObject& Page);

	/** Null means the inspector should fall back to a regular cell editor. */
	EXTENDEDSQLEDITOR_API TSharedPtr<SWidget> MakePropertyEditor(const FESQLWorkbench& Workbench,
		const FString& Table, const FString& Column, const TArray<TSharedPtr<FJsonValue>>& Key,
		const FJsonObject& Cell, TFunction<void()> Reload);

	EXTENDEDSQLEDITOR_API TSharedRef<SWidget> MakeReferenceBrowser(const FESQLWorkbench& Workbench,
		const FString& Table, const TArray<TSharedPtr<FJsonValue>>& Key);

	/** Check typed columns without loading assets. InspectText sees text outside asset and class columns. */
	EXTENDEDSQLEDITOR_API bool ValidateProperties(const FESQLWorkbench& Workbench, FString& Error,
		TSet<FName>* CookPackages = nullptr, const FJsonObject* Preview = nullptr,
		TFunction<void(const FString& Column, const FString& Text)> InspectText = {});
}
