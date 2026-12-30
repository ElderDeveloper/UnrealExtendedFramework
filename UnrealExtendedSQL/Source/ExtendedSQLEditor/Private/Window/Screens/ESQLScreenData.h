// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPropertyData.h"
#include "Window/ESQLWindow.h"

/** The Data tab: the grid, the form of one row, new rows and pasted blocks.
 * ESQLScreenData.cpp has the page and its commands, ...Rows.cpp the loaded rows, ...Form.cpp the forms, ...Paste.cpp the blocks, ...Looks.cpp the values. */
namespace ESQL::Window
{
	using FExactText = TMap<FString, FString, FDefaultSetAllocator, Properties::FExactMap<FString>>;

	/** The rows of the open table or view. Blocks are loaded while the user scrolls, so a table may have any length. */
	class FDataRows
	{
	public:
		static constexpr int32 Block = 200;
		/** The requests that run beside the editor, for FWindow::Later. */
		static inline const FString SearchSlot = TEXT("grid search"), BlockSlot = TEXT("grid rows");

		/** What the user asked to see. */
		struct FAsk
		{
			FString Search, Column, Mode = TEXT("contains"), Sort;
			bool bDown = false;
			bool IsFiltered() const { return !Search.IsEmpty() || !Column.IsEmpty() || Mode != TEXT("contains"); }
		};

		FAsk Ask;
		/** What was loaded: the name and the revision of the project. */
		FString Table, Revision;
		/** Why nothing could be loaded. */
		FString Problem;
		bool bView = false;
		TArray<FString> Columns, Keys;
		int32 Total = 0, Matched = 0;
		/** The last reply, with the metadata of the table. */
		TSharedPtr<FJsonObject> Page;

		/** Forgets all blocks and loads the one with this key, or the first one. Returns the place of the key, or -1. */
		int32 Load(FWindow& W, const FString& Name, const FCells& Key);
		TSharedRef<FJsonObject> Request(const FCells& Key) const;
		int32 Accept(FWindow& W, const TSharedPtr<FJsonObject>& Reply);
		bool LoadBlock(FWindow& W, int32 Row);
		TSharedRef<FJsonObject> BlockRequest(int32 Row) const;
		/** Takes the page in a reply. A fresh one replaces everything before it. */
		void Take(const TSharedRef<FJsonObject>& Reply, bool bFresh);
		/** The members of a request that decide which rows come back. */
		void Fill(FJsonObject& Request) const;

		/** The cells of a row. Null while its block is not loaded. */
		const FCells* At(int32 Row) const;
		TSharedPtr<FJsonObject> Cell(int32 Row, const FString& Column) const;
		FCells Key(int32 Row) const;
		bool IsMarked(int32 Row) const { return Marked.Contains(Row); }
		bool HasNeighbour(int32 Row) const { return Blocks.Contains(Row / Block - 1) || Blocks.Contains(Row / Block + 1); }
		/** The label of the row that a value refers to. Null when the column shows its value. */
		const FString* Label(const FString& Column, const FString& Value) const;

	private:
		TMap<int32, FCells> Blocks;
		TSet<int32> Marked;
		TMap<FString, FExactText> Labels;
	};

	/** The values of one row while somebody edits them. The form lives longer than its widgets, so a redraw loses nothing. */
	class FRowForm
	{
	public:
		struct FField
		{
			FColumnInfo Column;
			/** The cell the form was opened with. Null in a new row. */
			TSharedPtr<FJsonObject> Old;
			/** What the field shows, and the storage type that it stands for. */
			FString Text, Kind;
			bool bNull = false;
			/** The value comes from an expression of the table unless somebody types one. */
			bool bComputed = false;
			/** The state at the start. */
			FString StartText, StartKind;
			bool bStartNull = false;

			bool IsChanged() const;
			bool IsNullable() const { return !Column.bRequired && !Column.bKey; }
			/** The column's type cannot say how the value is stored. */
			bool HasKind() const { return Column.Type == TEXT("ANY") || (Old && !Fits(Str(*Old, TEXT("type")))); }
			bool Fits(const FString& Storage) const;
			/** The declaration in columns/<table>.json: asset, class, enum, tag, localized, json, extension, or nothing. */
			FString Special() const;
			const FJsonObject* Spec() const;
		};

		FString Table;
		/** "record" for the selected row, "entry" for a new one. It is the first word of the names of the controls. */
		FString Mode;
		FCells Key;
		/** Why the row cannot be changed. */
		FString Locked;
		TArray<FField> Fields;

		void Open(const FTableInfo& Info, const FDataRows& Rows, const FCells& Cells, const FCells& NewKey);
		/** Takes the stored values again, and keeps what the user changed. */
		void Rebase(const FDataRows& Rows, const FCells& Cells);
		FField* Find(const FString& Column);
		void Start(FField& Field, const TSharedPtr<FJsonObject>& Cell);
		bool IsChanged() const;
		/** The typed cell. Null with a reason when the text does not fit the column. */
		TSharedPtr<FJsonObject> Value(const FField& Field, const FDataRows& Rows, FString& Error) const;
	};

	class FDataScreen final : public IScreen
	{
	public:
		using IScreen::IScreen;

		virtual FItems Tools() override;
		virtual FWidget Body() override;
		virtual FItems Foot() override;
		virtual FPanel Details() override;
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override;
		virtual void OnInput(const FString& Id, const FString& Value) override;
		virtual void OnChange(const FString& Id, const FString& Value) override;
		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) override;
		virtual bool CanLeave(const FString& Command) override;
		virtual bool HasLocalEdits() const override { return IsPending(); }
		virtual void Opened() override;
		virtual void Reset() override;

	private:
		FDataRows Rows;
		/** The place of the selected row in the shown rows. */
		int32 Pick = 0;
		TSharedRef<FRowForm> Form = MakeShared<FRowForm>();
		TSharedPtr<FRowForm> Entry;
		/** What to do after the question about unsaved input. */
		TFunction<void()> Next;
		/** The column of the last click. A pasted block starts there. */
		FString CellColumn;
		/** The table whose grid was drawn last. Another one starts at the top. */
		FString Drawn;
		/** The row whose form was drawn last. Another one starts at the top too. */
		FString DrawnRow;
		bool bReveal = false, bTop = false;
		/** The table was opened, or its page was made anew. It starts at the first column. Else the user's place stays. */
		bool bLeft = false;
		/** The rows in the list of references, by "table:place". */
		TMap<FString, FCells> Links;
		/** The search and the order of the shown rows, while other ones are on their way. */
		FDataRows::FAsk Before;
		/** The block that is on its way. */
		int32 Coming = INDEX_NONE;

		// The page, ESQLScreenData.cpp
		const FTableInfo* Info() const { return W.Project.Table(W.Table); }
		const FViewInfo* View() const { return W.Project.View(W.Table); }
		FString Locked() const;
		/** Loads what changed: the table, the draft or the selected key. */
		void Sync();
		/** Asks for the rows again after a new search, filter or order. */
		void Reload(bool bFromTop);
		/** Asks beside the editor, so typing and scrolling go on. */
		void Search(double Delay);
		void Bring(int32 Index);
		void RedrawRows();
		void Choose(int32 Index);
		void PickRow(int32 Index, bool bEdit = false);
		void MoveTo(int32 Index);
		TArray<FString> AllColumns() const;
		TArray<FString> ShownColumns() const;
		FWidget CellOf(int32 Index, const FColumnInfo& Column);
		FWidget NumberOf(int32 Index) const;
		void ShowFilter();
		void ShowColumns();
		void SetColumns();
		void ShowSql();
		void ShowReferences();
		void ShowDelete();
		void Follow(const FString& Column);
		void ForgetFilter();
		void Ask(TFunction<void()> Then);
		bool IsPending() const;

		// The forms, ESQLScreenDataForm.cpp
		struct FParent { TArray<FOption> Options; int32 Total = 0; };
		TMap<FString, FParent> Parents;
		/** The title of the dialog with the new row. */
		FString Remember;
		FString ParentsRevision, PickColumn;
		TArray<Properties::FChoice> Picks;
		TMap<FString, FString> Notes;

		FRowForm* FormOf(const FString& Mode) const;
		/** The rows a reference column can name, with their labels. */
		const FParent& ParentOf(const FColumnInfo& Column);
		FWidget Property(const TSharedRef<FRowForm>& Owner, int32 Index);
		FWidget Editor(const TSharedRef<FRowForm>& Owner, int32 Index, TArray<FWidget>& Below);
		FPanel ViewDetails();
		FWidget Picture();
		/** Reads a control of a form. True when it belongs to one. */
		bool ReadField(const FString& Id, const FString& Value, bool bDone);
		void SetField(const FString& Mode, const FString& Column, const TOptional<FString>& Text);
		void RedrawForm(const FString& Mode);
		void OpenEntry(bool bDuplicate);
		void ShowEntry();
		/** A text or number that no row has yet. */
		FString FreeValue(const FColumnInfo& Column, const FString& From);
		bool ApplyRow();
		void Written(const FJsonObject& Reply);
		void AddRow();
		void RemoveRow();
		void ShowStale(const FString& Error);
		void ImportField(const FString& Column);
		void OpenPick(const FString& Mode, const FString& Column);
		void FindPicks();
		void TakePick(int32 Index);

		// A pasted block, ESQLScreenDataPaste.cpp
		TSharedPtr<FJsonObject> PasteReview;
		FString PasteText, PasteColumn;

		void OpenPaste(const FString& Text);
		void ShowPaste();
		TSharedPtr<FJsonObject> PasteRequest(FString& Error);
		void ReviewPaste();
		void ApplyPaste();
	};
}
