// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

class FESQLWorkbench;
class SWidget;

/** One project-owned version supplies the field codec, importer, inspector and rule together.
 * A cell is the workbench's lossless {type, value} pair of strings. Implementations are
 * synchronous, side-effect free and game-thread only. Never retain arguments or unload
 * a module from a callback. The workbench owns the draft and all database access. */
class EXTENDEDSQLEDITOR_API IESQLEditorExtension
{
public:
	virtual ~IESQLEditorExtension() = default;
	virtual FString Format(const FJsonObject& Cell) const = 0;
	virtual bool Parse(const FString& Text, FJsonObject& OutCell, FString& OutError) const = 0;
	virtual bool Import(const FString& Text, FJsonObject& OutCell, FString& OutError) const = 0;
	virtual FString Inspect(const FJsonObject& Cell) const = 0;
	virtual bool Validate(const FJsonObject& Cell, FString& OutError) const = 0;
};

class EXTENDEDSQLEDITOR_API FESQLExtensions final
{
public:
	/** Keep the returned token and unregister it before the project's module unloads. */
	static FGuid Register(const FString& Profile, const FString& Id, int32 Version,
		TSharedRef<IESQLEditorExtension> Provider, FString& OutError);
	static bool Unregister(FGuid Token);

	/** Page replies resolve exact declarations. Trial and merge replies validate every affected field. */
	static bool NeedsPreflight(const FString& Action);
	static bool CheckCandidate(const FJsonObject& Result, FString& OutError);

	/** The text of a cell and what the extension says about it. False when no module registered this field. */
	static bool ShowCell(const FJsonObject& Page, const FString& Table, const FString& Column, const FJsonObject& Cell,
		FString& OutText, FString& OutNote);
	/** Decode and check project input without storing it. */
	static bool ReadText(const FJsonObject& Page, const FString& Table, const FString& Column, const FString& Text, bool bImport,
		FJsonObject& OutCell, FString& OutError);

	/** Decode project input, then use the same optimistic edit as the ordinary grid. */
	static bool ApplyText(const FESQLWorkbench& Workbench, const FJsonObject& Page, const FString& Table,
		const FString& Column, const TArray<TSharedPtr<FJsonValue>>& Key, const FJsonObject& Cell,
		const FString& Text, bool bImport, FString& OutError);

	/** Ordinary fields return null. No project-owned code is retained by the widget. */
	static TSharedPtr<SWidget> MakeEditor(const FESQLWorkbench& Workbench, const FJsonObject& Page,
		const FString& Table, const FString& Column, const TArray<TSharedPtr<FJsonValue>>& Key,
		const FJsonObject& Cell, TFunction<void()> OnApplied, TFunction<void(bool)> OnDirty);
};
