// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWindowKit.h"
#include "ESQLWindowProject.h"
#include "ESQLWindowQuery.h"
#include "ESQLWorkbench.h"
#include "Input/Events.h"

class SBox;
class UDataTable;
class UEdGraph;

/** The Extended SQL window: one project, nine screens and the frame around them. It works like the HTML editor's program:
 * a control sends a command, the command changes the state, and the changed parts are drawn again. */
namespace ESQL::Window
{
	class FWindow;
	class SWindowRoot;

	/** The right panel. An empty title draws no panel. */
	struct FPanel
	{
		FString Title;
		FItems Body;
		/** A bar that stays at the bottom, usually RowActions({...}). */
		FWidget Bottom = None();
	};

	/** One tab. Register it at the end of its file: static FScreenEntry Entry(TEXT("schema"), [](FWindow& W) { return MakeShared<FSchemaScreen>(W); }); */
	class IScreen
	{
	public:
		explicit IScreen(FWindow& In) : W(In) {}
		virtual ~IScreen() = default;

		/** The bar above the work area, the work area, the bar below it and the right panel. The window draws the bars. */
		virtual FItems Tools() { return {}; }
		virtual FWidget Body() = 0;
		virtual FItems Foot() { return {}; }
		virtual FPanel Details() { return {}; }

		/** "col:mission:title" arrives as ("col", "mission", "title"). True when the command is this screen's, also while another tab is open. */
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) { return false; }
		/** The browser's input event: every keystroke. */
		virtual void OnInput(const FString& Id, const FString& Value) {}
		/** The browser's change event: Enter, focus lost, a choice, a tick. */
		virtual void OnChange(const FString& Id, const FString& Value) {}
		/** A key while this tab is open, before a text field sees it. Id is the control with the keyboard. True when it was used. */
		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) { return false; }
		/** Asked before a command that leaves this tab's unsaved input behind. Return false after opening your own question,
		 * and send the command again when it is answered. For "save", apply the input and return whether that worked. */
		virtual bool CanLeave(const FString& Command) { return true; }
		/** A publication from another editor must wait for this screen's unsaved fields. */
		virtual bool HasLocalEdits() const { return false; }
		/** Asked before Cancel, Escape or the cross closes a dialog that this screen opened. Return false to keep it open. */
		virtual bool CanDismiss() { return true; }
		/** A control of this screen or its dialog has got the keyboard. Called in the next frame, so a redraw is safe. */
		virtual void OnFocus(const FString& Id) {}
		/** The tab was opened, or the project changed. */
		virtual void Opened() {}
		/** Another project was opened. Forget everything about the old one. */
		virtual void Reset() {}

	protected:
		FWindow& W;
	};

	/** Something that is open in the place of the project. It draws the whole page and gets every command and key, while the
	 * project waits unchanged behind it. The parts of a screen are its work area and its right panel. */
	class IGuest : public IScreen, public TSharedFromThis<IGuest>
	{
	public:
		using IScreen::IScreen;
		/** title toolbar tabs explorer status */
		virtual FWidget Part(const FString& Name) = 0;
		/** It holds changes that are saved nowhere. CanLeave is asked only before the tab of the editor closes. */
		virtual bool IsDirty() const = 0;
		/** Another guest or the project takes its place. */
		virtual void Ended() {}
	};

	struct FScreenEntry
	{
		using FMake = TFunction<TSharedRef<IScreen>(FWindow&)>;
		FScreenEntry(const TCHAR* Tab, FMake Make) { All().Add(Tab, MoveTemp(Make)); }
		static TMap<FString, FMake>& All();
	};

	/** Everything outside the window. A test answers in place of the user. */
	struct FOutside
	{
		TFunction<bool(const FString& Title, const FString& Start, FString& Path)> PickFolder;
		TFunction<bool(const FString& Title, const FString& Start, const FString& Filter, FString& Path)> PickFile;
		TFunction<bool(const FString& Title, const FString& Start, const FString& Name, const FString& Filter, FString& Path)> SaveFile;
		/** Opens a file or an address in its program. */
		TFunction<bool(const FString& Target)> Launch;
		TFunction<void(const FString& Folder)> Explore;
		/** Null when the user cancelled. */
		TFunction<UDataTable*()> PickTable;
		/** The path of a new asset, for example /Game/Editor/DT_mission. */
		TFunction<bool(const FString& Name, FString& ObjectPath)> SaveTable;
		/** The text on the clipboard. */
		TFunction<FString()> Clipboard;
		/** Puts a text on the clipboard. */
		TFunction<void(const FString& Text)> Copy;
		/** The graphs of the Blueprints that are open in Unreal, and a node brought to the front. Unset asks Unreal. */
		TFunction<TArray<UEdGraph*>()> OpenGraphs;
		TFunction<void(const UObject& Node)> ShowNode;
		static FOutside Real();
	};

	struct FOptions
	{
		/** Unset opens the project of the last session. */
		TOptional<FESQLWorkbench> Bench;
		/** Keep open sections, sizes and the last project in the user's editor settings. */
		bool bRemember = false;
		/** What an earlier window remembered. A test opens a project again with it. */
		TMap<FString, FString> Memory;
		FOutside Outside = FOutside::Real();
	};

	/** The widget owns its window. Without options it is the SQL Workbench under Extended Framework > SQL. */
	TSharedRef<SWidget> MakeWindow(const FOptions& Options);
	TSharedPtr<FWindow> WindowOf(const TSharedRef<SWidget>& Widget);
	/** Asks the open screen about unsaved input before the tab closes. */
	bool CanClose(const TSharedRef<SWidget>& Widget);

	class FWindow final : public IHost, public TSharedFromThis<FWindow>
	{
	public:
		explicit FWindow(const FOptions& InOptions);
		virtual ~FWindow() override;

		// The state that all screens share.
		FESQLWorkbench Bench;
		/** The last overview. Redraw() loads it again after an action that can change it. */
		FProject Project;
		/** data json schema query bp net sync migration pie */
		FString Tab = TEXT("data");
		/** The open table or view, and the key of its selected row. */
		FString Table;
		FCells Key;
		FString SchemaTable, Column;
		FString Query;
		/** The open queries with their unsaved changes and test values. */
		FOpenQueries Queries;
		FString PolicyTable;
		FOutside Outside;

		// Commands
		virtual void Dispatch(const FString& Command) override;
		/** Opens a tab without asking for unsaved input. */
		void Go(const FString& NewTab);
		void OpenTable(const FString& Name, const FCells& NewKey = {});
		/** Opens a project after the window has said so. The first time a large one takes seconds. Then is called when it is open. */
		void OpenProject(const FString& Folder, TFunction<void()> Then = nullptr);
		bool IsOpen() const { return Guest || (Project.Json.IsValid() && !Project.bPending); }
		/** Shows a guest, or with null the project again. */
		void Host(const TSharedPtr<IGuest>& NewGuest);
		const TSharedPtr<IGuest>& GetGuest() const { return Guest; }
		/** A file was dropped on the window. */
		void Dropped(const TArray<FString>& Files);

		// Data. Every action of ALIGN.md, section 4.
		/** Null after an error, which is shown unless OutError takes it. */
		TSharedPtr<FJsonObject> Call(const FString& Action, const TSharedPtr<FJsonObject>& Request = nullptr, FString* OutError = nullptr);
		/** Loads the overview again. Redraw() does it by itself when it is needed. */
		bool Refresh();
		/** Refresh and Redraw, for a change that did not come from an action of this window. */
		void Reload();
		/** For work of more than a moment: shows the label, then does the work, then takes the label away. */
		void Busy(const FString& Label, TFunction<void()> Work);
		bool IsBusy() const { return !BusyLabel.IsEmpty(); }
		/** Shows the label and takes no input until this is called again with an empty text. For a request that runs beside the editor. */
		void Wait(const FString& Label);
		/** The height of the window. The CSS unit vh is a hundredth of it. */
		float Height = 960;

		/** Runs a read action beside the editor and calls Done with the reply, or with null and the reason. A slot holds one request:
		 * a newer one cancels the older one. Delay is for a user who is still typing. The answer waits while a mouse button is held,
		 * unless Done redraws nothing that somebody could hold. */
		using FDone = TFunction<void(const TSharedPtr<FJsonObject>& Reply, const FString& Error)>;
		void Later(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FDone Done, double Delay = 0, bool bWhileHeld = false,
			const FESQLWorkbench* On = nullptr);
		/** Cancels the request in a slot. Its Done is not called. */
		void Drop(const FString& Slot) { Laters.Remove(Slot); }
		/** A request runs in this slot, or in any. */
		bool IsWaiting(const FString& Slot = {}) const { return Slot.IsEmpty() ? !Laters.IsEmpty() : Laters.Contains(Slot); }

		// Drawing
		void Redraw();
		/** title toolbar tabs explorer tree tools body foot details status, or a name from Live. */
		void RedrawPart(const FString& Name);
		/** A part of a page that can be drawn again alone, for example the rows under a search field. */
		FWidget Live(const FString& Name, TFunction<FWidget()> Make);
		/** Shows or hides a side panel, "left" or "right". */
		void ShowSide(const FString& Side, bool bShow);
		/** Closes a side that lies over the page of a narrow window. */
		void CloseSides();

		// Dialogs and messages. Class is empty, "wide" or "designer".
		void Modal(const FString& Title, const FItems& Body, const FString& Class = {});
		void CloseModal();
		bool HasModal() const { return bModal; }
		/** The size of the window, for a dialog that divides its height. */
		FVector2f Room() const;
		/** In an open dialog the red line at its end, else a message at the bottom. */
		void Fail(const FString& Error);
		void Tell(const FString& Text);
		/** The visible message, for tests. */
		const FString& Message() const { return ModalError.IsEmpty() ? Toast : ModalError; }

		// Controls by name, as document.getElementById. The open dialog hides the page.
		TSharedPtr<FControl> Find(const FString& Id) const;
		FString Value(const FString& Id) const;
		bool Checked(const FString& Id) const;
		void SetValue(const FString& Id, const FString& Text);
		void SetDisabled(const FString& Id, bool bDisabled);
		void Focus(const FString& Id);
		/** The names of all shown controls that start with this, "show:". */
		TArray<FString> Ids(const FString& Prefix) const;

		// The bars of the frame, for a guest. Icon is the sign beside the title.
		FWidget TitleBar(const FItems& Items, const FWidget& Sign) const;
		FWidget ToolBar(const FItems& Items) const;
		/** The tabs with these names. */
		FWidget TabBar(const TArray<FString>& Ids, const FString& Active) const;
		/** The buttons for the side panels stand at its ends. */
		FWidget StatusLine(const FItems& Items, const FString& Place) const;
		FWidget ExplorerPanel(const FWidget& Search, const FWidget& Add, const FWidget& Objects, const FItems& Base) const;
		/** The dialog for a new project from the database in "new database". */
		void ShowNewProject();
		/** Scrolls a row of a table on the page into view. */
		void ShowGridRow(const FString& Id, int32 Row);

		// Small things a screen remembers for the user, until the editor closes or, with bStored, longer.
		FString Recall(const FString& Name, const FString& Default = {}) const;
		void Remember(const FString& Name, const FString& Text, bool bStored = true);
		/** Everything that the next session finds again. */
		TMap<FString, FString> Kept() const;

		TSharedRef<IScreen> Screen() const;
		TSharedPtr<IScreen> Screen(const FString& Id) const { return Screens.FindRef(Id); }

		// IHost
		virtual void OnInput(const FString& Id, const FString& Value) override;
		virtual void OnChange(const FString& Id, const FString& Value) override;
		virtual void OnKept(const FKept& Kept) override;

	private:
		friend class SWindowRoot;
		friend TSharedRef<SWidget> MakeWindow(const FOptions&);

		struct FLive
		{
			TWeakPtr<SBox> Box;
			TFunction<FWidget()> Make;
		};

		struct FLater
		{
			FString Action;
			TSharedPtr<FJsonObject> Request;
			FDone Done;
			TSharedPtr<FESQLCall> Call;
			double Delay = 0, Due = 0;
			bool bWhileHeld = false;
			TOptional<FESQLWorkbench> On;
		};

		void LoadProject(const FString& Folder);
		void ShowFocused();

		FOptions Options;
		TWeakPtr<SWindowRoot> Root;
		TMap<FString, FLater> Laters;
		TMap<FString, TSharedPtr<IScreen>> Screens;
		TSharedPtr<IGuest> Guest;
		/** The file that is being opened, and the one that waits for an answer. */
		TSharedPtr<IGuest> Arriving;
		FString NextFile;
		void OpenFile(const FString& Path, bool bSure);
		TMap<FString, FLive> Lives;
		TMap<FString, FString> Memory;
		TSet<FString> Stored;
		/** The last controls with the keyboard, on the page and in the dialog. */
		TArray<FString> Focused[2];
		/** Parts that are drawn again when the mouse button is released. */
		TArray<FString> Postponed;
		TPair<FString, FTextSelection> Caret;
		/** The screen whose command runs, and the one that opened the dialog. A dialog can belong to a screen of another tab. */
		TWeakPtr<IScreen> Acting, Asker, Worker;
		FString NewFocus;
		FString Toast, ModalError, ModalTitle, BusyLabel, TreeSearch;
		TFunction<void()> Work;
		/** The result under the simulation's form. */
		TFunction<FWidget()> Outcome;
		/** The overview that came with the last edit, until the next redraw takes it. */
		TSharedPtr<FJsonObject> Newest;
		double ToastEnd = 0;
		int32 BusyFrames = 0, Range = INDEX_NONE;
		/** How many changes the last undo or redo moved. */
		int32 StepSize = 0;
		/** The state of the project that a merge has refused, and the files as they were at the last overview. */
		FString Refused, Stamp;
		/** Coalesce changes from other windows. Never read back from a publication callback. */
		enum class EPublication { None, Queued, WaitingForEdits };
		EPublication Publication = EPublication::None;
		bool bCallingWorkbench = false;
		bool bModal = false, bStale = true, bDrawing = false, bRefocus = false, bUnsettled = false, bMoveFocus = false, bPressed = false, bKeepInput = false, bIntoView = false;
		/** Hidden by the user, and opened over the page in a narrow window. */
		bool bLeftOff = false, bRightOff = false, bOverLeft = false, bOverRight = false;

		static TSharedRef<FJsonObject> OverviewRequest();
		void Start();
		bool TakeChanges(const FJsonObject& Overview);
		void Activated(bool bActive);
		void Published(const FWorkbenchPublication& Event);
		/** Builds the page for the current width. */
		void Layout();
		void Replace(const TSharedRef<SBox>& Box, TFunctionRef<FWidget()> Make);
		void Refocus();
		bool HandleKey(const FKeyEvent& Event);
		TSharedPtr<FControl> FocusedControl() const;
		bool Ask(const TSharedRef<IScreen>& Target, const FString& Name, const FString& Id, const FString& Sub);
		/** The screen that the user's input is for. */
		TSharedRef<IScreen> Listener() const;
		void NoteFocus(const FString& Id);
		void Step(double Time);
		void LoadMemory();
		void SaveMemory() const;

		// The frame, ESQLWindowFrame.cpp
		FWidget Title();
		FWidget Toolbar();
		FWidget Tabs();
		FWidget Explorer();
		FWidget Tree();
		FWidget StatusBar();
		FWidget WorkArea();
		FWidget DetailsPanel();
		FWidget NoProject();

		// Commands of the frame and its dialogs, ESQLWindowDialogs.cpp
		bool Act(const FString& Name, const FString& Id, const FString& Sub);
		bool ActForGuest(const FString& Name, const FString& Id, const FString& Sub);
		void Menu(const FString& Name);
		FString WhyNot(const FString& Id) const;
		void OpenObject(const FString& Id);
		void TableMenu(const FString& Name);
		void ShowWorkspace();
		void CreateProject(bool bSure);
		void ShowHandoff();
		void ShowRelationships();
		void ShowSimulation();
		void RunSimulation();
		void ShowProfile();
		void ShowPanel(const FString& Kind);
		void ShowAbout();
		void ShowKeys();
		bool SaveDraft();
		void OpenResearch(const FString& Part);
		TArray<TPair<FString, FString>> KnownProjects() const;
	};

	/** Files of the Unreal project that a text calls by their short name. */
	FString ShortPath(const FString& Path);
}
