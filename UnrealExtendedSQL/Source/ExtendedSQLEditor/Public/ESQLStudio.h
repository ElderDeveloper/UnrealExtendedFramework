// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EditorUtilityWidget.h"
#include "ESQLDesign.h"
#include "Settings/EFDeveloperSettings.h"
#include "ESQLStudio.generated.h"

class FESQLWorkbench;

/** A project can supply a native or Editor Utility Widget subclass. Read the context in Construct. */
UCLASS(Abstract, Blueprintable)
class EXTENDEDSQLEDITOR_API UESQLTablePanel : public UEditorUtilityWidget
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Panel")
	TObjectPtr<UESQLDesignSnapshot> Snapshot;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Panel")
	FString SQLTable;

	/** INDEX_NONE for a table-wide panel. Otherwise the index in the complete immutable snapshot. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Panel")
	int32 SelectedRow = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Panel")
	FString SelectedColumn;

	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Panel")
	TArray<FString> SQLColumns;

	/** Submit a lossless typed edit to the ordinary undoable draft. Success closes the panel. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Panel")
	bool SaveSQLCell(int32 RowIndex, const FString& Column, const FString& CellType, const FString& CellValue, FString& Error);

	bool OpenSQLPanel(const FESQLWorkbench& Bench, const FString& Table, const FString& Column,
		const FString& Key, TFunction<void()> Refresh, FString& Error);

private:
	FString SourceDirectory;
	FString WorkDirectory;
	FString Revision;
	TFunction<void()> OnSaved;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLPanelBinding
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Panel")
	FString Profile;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Panel")
	FString Table;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Panel")
	TSoftClassPtr<UESQLTablePanel> TablePanel;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Panel")
	TSoftClassPtr<UESQLTablePanel> RowPanel;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLColumnRule
{
	GENERATED_BODY()

	/** Case-sensitive glob. First match wins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rule")
	FString Pattern;

	/** asset, class, enum, localized, tag, json or ignore. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rule")
	FString Kind;

	/** Optional class path, required enum path, tag root or localization namespace. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rule")
	FString Bound;
};

UCLASS(config=Editor, defaultconfig, meta=(DisplayName="Extended SQL Workbench"))
class EXTENDEDSQLEDITOR_API UESQLStudioSettings final : public UEFDeveloperSettings
{
	GENERATED_BODY()
public:
	UPROPERTY(config, EditAnywhere, Category="Columns")
	TArray<FESQLColumnRule> Rules;

	UPROPERTY(config, EditAnywhere, Category="Columns")
	bool bUseDefaultRules = true;

	UPROPERTY(config, EditAnywhere, Category="Panels")
	TArray<FESQLPanelBinding> Panels;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLColumnSuggestion
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Suggestion")
	FString Column;

	UPROPERTY(BlueprintReadOnly, Category="Suggestion")
	FString Pattern;

	UPROPERTY(BlueprintReadOnly, Category="Suggestion")
	FString DescriptorJson;
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLEDITOR_API FESQLColumnStats
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	FString Column;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	int32 Count = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	int32 Nulls = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	int32 Distinct = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	bool bNumeric = false;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	double Minimum = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	double Maximum = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	double Mean = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	double Median = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	TArray<int32> Histogram;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	int32 OutlierCount = 0;

	UPROPERTY(BlueprintReadOnly, Category="Profile")
	TArray<FString> OutlierKeys;
};

UCLASS()
class EXTENDEDSQLEDITOR_API UESQLStudioLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Analyze the entire draft. The JSON report includes the retained baseline and optional grouped statistics. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Workbench")
	static bool ProfileSQLTable(const FString& SourceDirectory, const FString& WorkDirectory, const FString& Table,
		const FString& GroupBy, int32 Bins, TArray<FESQLColumnStats>& Columns, FString& ReportJson, FString& Error);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Workbench")
	static bool SuggestSQLColumns(const FString& SourceDirectory, const FString& WorkDirectory, const FString& Table,
		TArray<FESQLColumnSuggestion>& Suggestions, FString& Review, FString& Error);

	/** Reject stale reviews and write the selected suggestions into the ordinary draft. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Workbench")
	static bool ApplySQLSuggestions(const FString& SourceDirectory, const FString& WorkDirectory, const FString& Table,
		const FString& Review, const TArray<FString>& Selected, FString& Error);

	/** Temporarily override a profile/table binding for this editor session. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Workbench")
	static bool RegisterSQLPanels(const FESQLPanelBinding& Binding, FString& Error);

	UFUNCTION(BlueprintCallable, Category="Extended SQL|Workbench")
	static bool UnregisterSQLPanels(const FString& Profile, const FString& Table);
};
