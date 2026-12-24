// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Window/ESQLWindow.h"
#include "Window/ESQLWindowQuery.h"
#include "Window/ESQLWindowTree.h"

class IFileHandle;

/** Any SQLite file, opened in the place of the project. Tools/esql_file.py reads and writes it, and here is only what the user sees.
 * Every edit makes a new version of a private copy. The opened file changes when the user saves, and not before. */
namespace ESQL::Window
{
	/** Done gets the guest with an empty error, or the reason why the file cannot be opened. Dropping the guest cancels the reading. */
	TSharedRef<IGuest> OpenDatabase(FWindow& Window, const FString& Path, TFunction<void(const TSharedRef<IGuest>&, const FString& Error)> Done);

	namespace File
	{
		struct FColumn
		{
			FString Name, Declared, Affinity, Type, Hint, Default;
			/** The place in the primary key, from 1. */
			int32 Key = 0;
			/** 2 for a virtual and 3 for a stored generated column. */
			int32 Hidden = 0;
			bool bRequired = false, bDefault = false;
			/** What the shown page holds in a structured column. */
			int32 Containers = 0, Blank = 0, Broken = 0;
		};

		struct FPart { FString Name, Collation; bool bDesc = false; };
		struct FIndex { FString Name, Sql, Origin; bool bUnique = false, bPartial = false; TArray<FPart> Columns; };
		struct FLink { FString Target, From, To, Update, Delete; int32 Id = 0, Seq = 0; };
		struct FTrigger { FString Name, Sql; };

		/** A table or a view. */
		struct FRelation
		{
			FString Name, Sql, KeyProblem, Alias;
			bool bView = false, bStrict = false, bWithoutRowid = false;
			/** Below zero for a view. */
			int64 Count = -1;
			TArray<FColumn> Columns;
			TArray<FString> Keys;
			TArray<FIndex> Indexes;
			TArray<FLink> Links;
			TArray<FTrigger> Triggers;
			/** The result of Scan all rows. Below zero before that. */
			int64 Scanned = -1;
			int32 Paths = 0;

			const FColumn* Column(const FString& Id) const;
			TArray<FString> Structured() const;
			FString Rows() const { return LexToString(Count); }
		};

		struct FRow
		{
			/** Unset is NULL. A value that is too large or no text says so instead. */
			TArray<TOptional<FString>> Values;
			TArray<FString> Types;
			TSet<int32> Omitted;
			/** The short text of each valid JSON value. */
			TMap<int32, FString> Trees;
			/** Names the row in an edit. Null when nothing can. */
			TSharedPtr<FJsonObject> Identity;
		};

		/** What the user looks at. Undo returns to it. */
		struct FView
		{
			FString Table, Sort, Search;
			int32 Field = 0, Selected = 0;
			int64 Offset = 0;
			bool bAscending = true;
		};

		struct FVersion
		{
			int32 Id = 0;
			FString Label = TEXT("Original file");
			int64 Bytes = 0;
			FView View;
		};
	}

	class FFileGuest final : public IGuest
	{
	public:
		using FDone = TFunction<void(const TSharedRef<IGuest>&, const FString& Error)>;
		FFileGuest(FWindow& Window, const FString& InPath);
		virtual ~FFileGuest() override;
		void Open(FDone Done);

		// IGuest
		virtual FWidget Part(const FString& Name) override;
		virtual bool IsDirty() const override { return Now.Id != Saved && Now.Id != Copied; }
		virtual void Ended() override;
		virtual FItems Tools() override;
		virtual FWidget Body() override;
		virtual FItems Foot() override;
		virtual FPanel Details() override;
		virtual bool Act(const FString& Name, const FString& Id, const FString& Sub) override;
		virtual void OnInput(const FString& Id, const FString& Value) override;
		virtual void OnChange(const FString& Id, const FString& Value) override;
		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) override;
		virtual bool CanLeave(const FString& Command) override;
		virtual bool CanDismiss() override;
		virtual void OnFocus(const FString& Id) override;

	private:
		using FAnswer = TFunction<void(const FJsonObject&)>;
		struct FRowForm;
		struct FJsonPanel;
		struct FSchemaForm;
		class FQueries;

		FESQLWorkbench Bench;
		FString FilePath, Title, SQLite, Encoding;
		TUniquePtr<IFileHandle> Lock;
		TArray<File::FRelation> Relations;
		/** Columns that a foreign key can refer to, as table and column. */
		TArray<TPair<FString, FString>> Targets;
		int32 Skipped = 0, UserVersion = 0, Application = 0;
		/** Views on something that is missing, with the reason. */
		TArray<FString> Broken;

		File::FVersion Now;
		TArray<File::FVersion> Back, Forward;
		/** The versions that the opened file and the last saved copy hold, and the last number used. */
		int32 Saved = 0, Copied = INDEX_NONE, LastId = 0;
		FString Backup;

		/** data schema query bp net pie */
		FString Tab = TEXT("data");
		bool bEnded = false;
		/** columns links indexes ddl */
		FString Mode = TEXT("columns");
		FString Filter, KindFilter = TEXT("all");
		int32 PageSize = 100;

		// The shown page
		TArray<File::FRow> Rows;
		int64 Count = 0;
		bool bReady = false;
		FString PageError;
		TSharedPtr<FRowForm> Form;
		/** The JSON value in the open inspector, to read only. */
		TSharedPtr<FJsonTree> CellTree;
		TSharedPtr<FSchemaForm> Schema;
		/** The query page on this file. It is made when the tab is opened for the first time. */
		TSharedPtr<FQueries> Queries;
		TSharedPtr<IScreen> QueryScreen;

		// Requests, ESQLFile.cpp
		TSharedRef<FJsonObject> Ask(std::initializer_list<FEntry> Entries) const;
		/** Sends a request that runs beside the editor. An error is shown where the user is. */
		void Send(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FAnswer Answer, TFunction<void(const FString&)> Failed = nullptr);
		void Read(const FJsonObject& Catalog);
		void LoadPage(const TSharedPtr<FJsonObject>& Focus = nullptr);
		void TakePage(const FJsonObject& Page);
		/** Request holds the edit: row, plan or sql. */
		void Edit(const FString& Label, const TSharedRef<FJsonObject>& Request, const FString& Table = {});
		void Restore(bool bRedo);
		void Install(const FJsonObject& Catalog, const File::FVersion& Version, const TSharedPtr<FJsonObject>& Focus, const FString& Message);
		void Save(const FString& Target, TFunction<void()> Then = nullptr);
		void Redraw();
		void Show(const FString& Table);

		const File::FRelation* Relation(const FString& Name) const;
		const File::FRelation& Table() const;
		const File::FRow* Picked() const { return bReady && Rows.IsValidIndex(Now.View.Selected) ? &Rows[Now.View.Selected] : nullptr; }
		FString RowName(const File::FRow& Row) const;
		bool IsQuery() const { return Tab == TEXT("query") && !Relations.IsEmpty(); }
		IScreen& QueryPage();
		void RefreshQueries();
		bool IsSchema() const { return Tab == TEXT("schema"); }
		bool CanEdit() const { return Picked() && Picked()->Identity; }

		// The frame, ESQLFile.cpp
		FWidget Toolbar();
		FWidget Explorer();
		FWidget Objects();
		void ShowInfo();
		void ShowClose();
		void ShowSaveAs();
		void ShowSql();
		void ShowCheck();

		// Data, ESQLFileData.cpp
		FItems DataTools();
		FWidget DataBody();
		FItems Pages();
		FPanel RowDetails();
		void ShowCell(int32 Index, int32 Column);
		void DrawCell(int32 Index, int32 Column, const FJsonObject& Value);

		// The row dialog, ESQLFileRow.cpp
		bool ActOnRow(const FString& Name, const FString& Id, const FString& Sub);
		void ShowRowForm(const FString& Action, const FString& Column);
		void DrawRowForm();
		void SaveRow();
		void DrawLookup();
		void OpenTree(int32 Field);
		void DrawTree();
		void ActOnTree(const FString& Name, const FString& Id);
		bool RowInput(const FString& Id, const FString& Value, bool bDone);

		// The schema tab, ESQLFileSchema.cpp
		FItems SchemaTools();
		FWidget SchemaBody();
		FItems SchemaFoot();
		FPanel ColumnDetails();
		bool ActOnSchema(const FString& Name, const FString& Id);
		void ShowSchemaForm(const FString& Kind, int32 Place);
		void DrawSchemaForm();
		void ReviewSchema();
		TSharedRef<FJsonObject> SchemaRequest() const;
		void PreviewColumn();
		bool SchemaInput(const FString& Id, const FString& Value, bool bDone);
	};
}
