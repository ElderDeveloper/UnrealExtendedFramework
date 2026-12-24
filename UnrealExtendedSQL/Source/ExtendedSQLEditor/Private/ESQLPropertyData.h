// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLProperties.h"
#include "ESQLRowRef.h"
#include "ESQLWorkbench.h"

struct FAssetData;
struct FESQLRowFilter;

namespace ESQL::Properties
{
	using FValues = TArray<TSharedPtr<FJsonValue>>;
	using FDocument = TSharedPtr<FJsonObject>;

	inline FString Read(const FJsonObject& Obj, const TCHAR* Field)
	{
		FString Str;
		Obj.TryGetStringField(Field, Str);
		return Str;
	}

	inline bool Exact(const FString& A, const FString& B)
	{
		return A.Equals(B, ESearchCase::CaseSensitive);
	}

	/** Text shown by a multi-line editor. Slate joins lines with CRLF on Windows, so keep the line ending that the cell
	 * already uses. A text that only differs in line endings was not edited. */
	FString EditedText(const FText& Edited, const FString& Original);

	/** FString hashes and compares without case. SQL identities do not. */
	struct FExactKeys : DefaultKeyFuncs<FString>
	{
		static bool Matches(const FString& A, const FString& B) { return Exact(A, B); }
		static uint32 GetKeyHash(const FString& Key) { return FCrc::StrCrc32(*Key); }
	};

	template<class T>
	struct FExactMap : TDefaultMapHashableKeyFuncs<FString, T, false>
	{
		static bool Matches(const FString& A, const FString& B) { return Exact(A, B); }
		static uint32 GetKeyHash(const FString& Key) { return FCrc::StrCrc32(*Key); }
	};

	struct FChoice
	{
		FString Value;
		FString Title;
		FValues Cells;
		bool bDraft = false;
	};

	struct FTable
	{
		FDocument Page;
		FDocument Metadata;
		TArray<FString> Columns;
		TArray<FString> Keys;

		explicit FTable(const FDocument& Data);
		FValues Project(const FValues& Row, const TArray<FString>& Fields) const;
		TArray<FChoice> Choices(const FString& Label = FString(), const TArray<FString>& Target = {},
			const FESQLRowFilter* Filter = nullptr) const;
		const FJsonObject* Descriptor(const FString& Column) const;
	};

	/** What a picker offers. Every picker with the same table and filter shows the same list, so they share one. */
	struct FOptions
	{
		TArray<FChoice> Choices;
		TArray<TSharedPtr<FString>> Labels;
		TArray<FESQLRowRef> Rows; // Of a row picker, in the order of its choices.

		explicit FOptions(TArray<FChoice> In);
	};

	struct FCatalog
	{
		FString Profile;
		TMultiMap<FString, FString> Links;
		TMap<FString, FTable> Tables;
		bool Load(const FESQLWorkbench& Bench, FString& Error);
		bool ReadPages(const FJsonObject& Reply, FString& Error);
		/** Rows of one table, or of all tables without a name. Kept while a picker shows them. */
		TSharedRef<const FOptions> RowOptions(const FString& Table, const FString& Label, const FESQLRowFilter& Filter);

	private:
		TMap<FString, TWeakPtr<const FOptions>, FDefaultSetAllocator, FExactMap<TWeakPtr<const FOptions>>> Offered;
	};

	FString Hex(const FString& Value);
	/** Size and time of every file below a folder. Reads each directory once instead of asking for every file. */
	FString FolderStamp(const FString& Root);
	FString RowKey(const FValues& Key);
	FString Token(const FESQLRowRef& Row);
	bool ReadReference(const FString& Serialized, FESQLRowRef& Ref);
	FString ExportReference(const FESQLRowRef& Ref);
	TSharedPtr<FCatalog> Lookup(const FString& Profile, FString& Error);
	const FTable* CurrentTable(const FESQLWorkbench& Bench, const FString& Table);
	void ForgetWorkbenches();
#if WITH_DEV_AUTOMATION_TESTS
	void WithIsolatedWorkbenches(TFunctionRef<void()> Body);
#endif
	extern FSimpleMulticastDelegate OnCatalogChanged;
	void OnMoved(const FAssetData& Data, const FString& OldPath);
	/** Bring the tracked drafts up to date with the asset moves reported so far. */
	void RepairMoves();
	/** Saved assets that name a row. The tool's row_references knows the rows and the places inside JSON values. */
	TArray<FString> FindReferences(const FESQLRowRef& Row);
	/** The names that an enum or tag column can hold. */
	TArray<FChoice> Names(const FJsonObject& Spec);
	/** Whether an asset or class column can hold this path. */
	bool HoldsPath(const FJsonObject& Spec, const FString& Path);
	/** Unreal's own picker for an asset or class column. Set gets no value for None. */
	TSharedRef<SWidget> PathPicker(const FJsonObject& Spec, const FString& Path, bool bOptional, TFunction<void(const TOptional<FString>&)> Set);
	void RegisterReferences();
	void UnregisterReferences();
	TSharedRef<SWidget> Picker(TArray<FChoice> Options, TFunction<TOptional<FString>()> GetValue,
		TFunction<void(const FChoice*)> SetValue, bool bOptional, TFunction<FString()> MissingTitle = {});
	TSharedRef<SWidget> Picker(TSharedRef<const FOptions> Options, TFunction<TOptional<FString>()> GetValue,
		TFunction<void(const FChoice*)> SetValue, bool bOptional, TFunction<FString()> MissingTitle = {});
}
