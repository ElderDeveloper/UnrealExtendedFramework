// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "UObject/StrongObjectPtr.h"
#include "Window/ESQLWindow.h"

class UDataTable;

namespace ESQL::Window
{
	/** A path on one line. A long one keeps its end, and the tooltip has all of it. */
	FWidget PathText(const FString& Path, const FString& Class = TEXT("small"));
	/** The text of a cell for people: NULL as a sign, bytes as X'..', no row as words. */
	FCell CellShown(const TSharedPtr<FJsonObject>& Cell, const TCHAR* Missing = TEXT("No row"));
	/** Texts beside each other, such as before and after. Each entry is a title, its colour class and the text. */
	FWidget Panes(const TArray<TTuple<FString, FString, FString>>& Items);

	/** The review of a draft with every command around it: conflicts, publish, validate, build, export and import.
	 * The commands work from every tab. */
	class FChangesScreen final : public IScreen
	{
	public:
		using IScreen::IScreen;

		virtual void Opened() override;
		virtual void Reset() override;
		virtual FItems Tools() override;
		virtual FWidget Body() override;
		virtual FItems Foot() override;
		virtual FPanel Details() override;
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override;
		virtual void OnChange(const FString& Id, const FString& Value) override;

	private:
		// The review, ESQLScreenChanges.cpp
		static constexpr int32 PageRows = 250;
		TSharedPtr<FJsonObject> Review;
		/** The rows that were loaded so far, by the number of their page. */
		TMap<int32, FCells> Loaded;
		/** Pages that a visible card waits for. */
		TSet<int32> Wanted;
		FString Known;
		/** A conflict that nobody made, to try the choices. */
		TSharedPtr<FJsonObject> Example;

		bool Load();
		int32 Total(const TCHAR* Part) const;
		FCells Conflicts() const;
		TSharedPtr<FJsonObject> RowAt(int32 Index);
		FWidget ConflictCard(const FJsonObject& Item, const FString& Name) const;
		FWidget SchemaCard(const FJsonObject& Item) const;
		FWidget FileCard(const FJsonObject& Item) const;
		FWidget RowCard(int32 Index);
		void Resolve(const FString& Which, const FString& Side);
		void FinishExample(const FString& Side);
		void Edit(const FString& Path);
		void Revert(const FString& Id);

		// Publish, validate and build, ESQLScreenChangesPublish.cpp
		struct FFault
		{
			FString Check, Text;
			/** Where to look: a command of the window, or a row, or an asset. */
			FString Command, Table, Asset;
			FCells Key;
		};
		TArray<FFault> Faults;
		TSharedPtr<FJsonObject> Plan;
		bool bThenBuild = false;

		bool Ready();
		void ShowPublish(const FString& Error = {});
		void Publish();
		void Validate();
		FFault Locate(const FString& Check, const FString& Text, const FJsonObject* Candidate) const;
		void GoTo(int32 Fault);
		void Build(const FString& How);
		void BuildNow();
		FWidget CheckoutState() const;

		// Export and import, ESQLScreenChangesExchange.cpp
		FString ExportTable, ImportTable, ImportPath;
		TStrongObjectPtr<UDataTable> ImportAsset;
		TSharedPtr<FJsonObject> Import;
		TMap<FString, FString> ImportChoices;

		void ShowExport(const FString& Table);
		void ExportFile(const FString& What, const TCHAR* Ending, const FString& Filter);
		void ExportRows(const FString& Format);
		void ShowImport(const FString& Error = {});
		TSharedPtr<FJsonObject> ImportRequest(FString& Error) const;
		void Preview();
		void ImportNow();
		FWidget ImportConflict(const FJsonObject& Item, int32 Index) const;
	};
}
