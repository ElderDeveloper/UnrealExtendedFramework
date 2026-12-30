// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindow.h"

#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "Engine/DataTable.h"
#include "ESQLWindowGrid.h"
#include "ESQLWindowStyle.h"
#include "ESQLProperties.h"
#include "ESQLPropertyData.h"
#include "ESQLWindowPress.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformProcess.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "Input/DragAndDrop.h"
#include "Input/HittestGrid.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SOverlay.h"

namespace ESQL::Window
{
namespace
{
	const TCHAR* MemorySection = TEXT("ExtendedSQL.Window");

	/** Actions that leave the project as it is. Everything else makes the overview old. */
	bool OnlyReads(const FString& Action)
	{
		static const TSet<FString> Names = {TEXT("overview"), TEXT("page"), TEXT("row_references"), TEXT("changes"), TEXT("validate"), TEXT("schema_info"),
			TEXT("schema_preview"), TEXT("properties"), TEXT("published_properties"), TEXT("path_review"), TEXT("relationships"), TEXT("profile_table"),
			TEXT("suggest_columns"), TEXT("file_read"), TEXT("contract_text"), TEXT("query_info"), TEXT("query_run"), TEXT("query_preview"), TEXT("query_cost"), TEXT("visual_info"), TEXT("visual_compile"), TEXT("json_tree"),
			TEXT("preview"), TEXT("status"), TEXT("export"), TEXT("export_file"), TEXT("migration_run"), TEXT("import_preview"), TEXT("release_info"), TEXT("policy_data")};
		return Names.Contains(Action);
	}

	/** Commands that take the user away from what the current screen shows. */
	bool Leaves(const FString& Name)
	{
		static const TSet<FString> Names = {TEXT("newProject"), TEXT("openProject"), TEXT("openDb"), TEXT("openFile"), TEXT("open"), TEXT("tab"), TEXT("undo"),
			TEXT("redo"), TEXT("discard"), TEXT("recover"), TEXT("validate"), TEXT("build"), TEXT("export"), TEXT("importData"), TEXT("save"), TEXT("toResearch"),
			TEXT("browseData"), TEXT("density"), TEXT("tableMenu"), TEXT("editTable"), TEXT("newTable"), TEXT("newColumn"), TEXT("rulesFor"), TEXT("visualFor"),
			TEXT("schemaFor"), TEXT("rowSchema"), TEXT("checkLinks"), TEXT("simulate"), TEXT("profileTable"), TEXT("tablePanel"), TEXT("handoff"), TEXT("sync"), TEXT("close")};
		return Names.Contains(Name);
	}

	/** Commands that close an open dialog before they do their work. */
	bool Closes(const FString& Name)
	{
		static const TSet<FString> Names = {TEXT("menu"), TEXT("workspace"), TEXT("new"), TEXT("duplicate"), TEXT("delete"), TEXT("refs"), TEXT("ddl"), TEXT("filter"),
			TEXT("about"), TEXT("keys"), TEXT("export"), TEXT("importData"), TEXT("newProject"), TEXT("openProject"), TEXT("openDb"), TEXT("openFile"), TEXT("discard"), TEXT("recover"),
			TEXT("newColumn"), TEXT("validate"), TEXT("build"), TEXT("toResearch"), TEXT("tab"), TEXT("left"), TEXT("right"), TEXT("undo"), TEXT("redo"),
			TEXT("density"), TEXT("save"), TEXT("browseData"), TEXT("open"), TEXT("sync"), TEXT("browse"), TEXT("schemaFor"), TEXT("visualFor"), TEXT("rulesFor"),
			TEXT("checkLinks"), TEXT("simulate"), TEXT("profileTable"), TEXT("tablePanel"), TEXT("handoff"), TEXT("dismiss")};
		return Names.Contains(Name);
	}

	/** Draws a soft shadow under its content. */
	class SShade final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SShade) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const FWidget& Content) { ChildSlot[Content]; }

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const override
		{
			const FVector2f Size = Geometry.GetLocalSize();
			Style::Paint(Out, Layer, Geometry.ToPaintGeometry(Size + FVector2f(48, 48), FSlateLayoutTransform(FVector2f(-24, -14))), Style::Shadow(), FLinearColor(1, 1, 1, .7f));
			return SCompoundWidget::OnPaint(Args, Geometry, Cull, Out, Layer + 1, Widget, bEnabled);
		}
	};

	/** The gap beside a side panel. Dragging it changes the panel's width. */
	class SGrip final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGrip) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, TFunction<float()> InGet, TFunction<void(float)> InSet, float InSign)
		{
			Get = MoveTemp(InGet);
			Set = MoveTemp(InSet);
			Sign = InSign;
			SetCursor(EMouseCursor::ResizeLeftRight);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(3, 3); }

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			From = Event.GetScreenSpacePosition().X;
			Width = Get();
			return FReply::Handled().CaptureMouse(AsShared());
		}

		virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
		{
			if (!HasMouseCapture()) return FReply::Unhandled();
			// 0 stands for the usual width, so a drag past the edge of the window stops before it.
			Set(FMath::Max(1.f, Width + Sign * (Event.GetScreenSpacePosition().X - From) / Geometry.Scale));
			return FReply::Handled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override
		{
			return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
		}

		/** Back to the usual width. */
		virtual FReply OnMouseButtonDoubleClick(const FGeometry&, const FPointerEvent&) override { Set(0); return FReply::Handled(); }

	private:
		TFunction<float()> Get;
		TFunction<void(float)> Set;
		float Sign = 1, From = 0, Width = 0;
	};
}

/** The widget of the whole window. It passes the keyboard, the width and the time to FWindow. */
class SWindowRoot final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SWindowRoot) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const TSharedRef<FWindow>& InWindow)
	{
		Window = InWindow;
		AddMetadata(MakeShared<FHosted>(TWeakPtr<IHost>(InWindow)));
		SetCanTick(true);
		ChildSlot
		[
			SNew(SBorder).BorderImage(Style::Box(TEXT("edge"))).Padding(0).ForegroundColor(Style::Color(TEXT("txt")))
			[
				SNew(SOverlay)
				+ SOverlay::Slot()[SAssignNew(Page, SBox)]
				+ SOverlay::Slot()[SAssignNew(Dialog, SBox).Visibility(EVisibility::Collapsed)]
				+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0, 0, 0, 45)[SAssignNew(Note, SBox).Visibility(EVisibility::Collapsed)]
				+ SOverlay::Slot()[SAssignNew(Wait, SBox).Visibility(EVisibility::Collapsed)]
			]
		];
	}

	virtual ~SWindowRoot() override
	{
		// Widgets can outlive the window for a moment. Their calls must not reach a half destroyed one.
		Page->SetContent(None());
		Dialog->SetContent(None());
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual const FSlateBrush* GetFocusBrush() const override { return Style::None(); }

	virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Event) override
	{
		if (Event.GetKey() == EKeys::Tab || Event.GetKey() == EKeys::Up || Event.GetKey() == EKeys::Down || Event.GetKey() == EKeys::Left || Event.GetKey() == EKeys::Right) ShowFocus(true);
		return Window->HandleKey(Event) ? FReply::Handled() : FReply::Unhandled();
	}

	virtual FReply OnPreviewMouseButtonDown(const FGeometry&, const FPointerEvent&) override
	{
		ShowFocus(false);
		return FReply::Unhandled();
	}

	/** A click on an empty place gives the window the keyboard, so its shortcuts work. */
	virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override
	{
		return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
	}

	virtual void OnFocusChanging(const FWeakWidgetPath&, const FWidgetPath& New, const FFocusEvent&) override
	{
		if (Window->bDrawing) return;
		Window->bIntoView = true;
		for (int32 I = New.Widgets.Num() - 1; I >= 0; --I)
			if (const auto Control = New.Widgets[I].Widget->GetMetaData<FControl>(); Control && !Control->Id.IsEmpty()) { Window->NoteFocus(Control->Id); return; }
	}

	virtual FReply OnDragOver(const FGeometry&, const FDragDropEvent& Event) override
	{
		const auto Files = Event.GetOperationAs<FExternalDragOperation>();
		return Files && Files->HasFiles() && !Window->HasModal() && !Window->IsBusy() ? FReply::Handled() : FReply::Unhandled();
	}

	virtual FReply OnDrop(const FGeometry&, const FDragDropEvent& Event) override
	{
		const auto Files = Event.GetOperationAs<FExternalDragOperation>();
		if (!Files || !Files->HasFiles() || Window->HasModal() || Window->IsBusy()) return FReply::Unhandled();
		Window->Dropped(Files->GetFiles());
		return FReply::Handled();
	}

	virtual void Tick(const FGeometry& Geometry, double Time, float) override
	{
		const FVector2f Now = Geometry.GetLocalSize();
		const bool bNew = !Size.Equals(Now, .5f);
		Size = Now;
		Window->Height = Now.Y;
		if (bNew && Now.X > 0 && Style::FMetrics::Range(Now.X) != Window->Range) { Window->bKeepInput = Window->Range != INDEX_NONE; Window->Layout(); Window->bKeepInput = false; }
		Window->Step(Time);
	}

	/** Keeps the window ticking until the last background request has its answer. */
	void Wake()
	{
		if (bAwake) return;
		bAwake = true;
		RegisterActiveTimer(0, FWidgetActiveTimerDelegate::CreateLambda([this](double, float)
		{
			bAwake = Window->IsWaiting();
			return bAwake ? EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
		}));
	}

	bool bAwake = false;

	/** A wrapped text learns its height only when it is drawn, and the boxes around it a frame later. After a redraw the
	 * first frames are drawn into nothing, so the page does not jump. */
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
		int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const override
	{
		if (Window->bUnsettled && Out.GetPaintWindow())
		{
			Window->bUnsettled = false;
			FHittestGrid Grid;
			Grid.SetHittestArea(Cull.GetTopLeft2f(), Cull.GetSize2f());
			const TSharedRef<SWindow> Surface = StaticCastSharedRef<SWindow>(Out.GetPaintWindow()->AsShared());
			for (int32 I = 0; I < 3; ++I)
			{
				Grid.Clear();
				FSlateWindowElementList Nothing(Surface);
				SCompoundWidget::OnPaint(FPaintArgs(nullptr, Grid, Args.GetWindowToDesktopTransform(), Args.GetCurrentTime(), 0), Geometry, Cull, Nothing, 0, Widget, bEnabled);
				const_cast<SWindowRoot*>(this)->SlatePrepass(Geometry.Scale);
			}
		}
		return SCompoundWidget::OnPaint(Args, Geometry, Cull, Out, Layer, Widget, bEnabled);
	}

	TSharedPtr<FWindow> Window;
	TSharedPtr<SBox> Page, Dialog, Note, Wait;
	TSharedPtr<SFlex> Main;
	FVector2f Size = FVector2f::ZeroVector;
};

TMap<FString, FScreenEntry::FMake>& FScreenEntry::All()
{
	static TMap<FString, FMake> Entries;
	return Entries;
}

FOutside FOutside::Real()
{
	const auto Handle = [] { return FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr); };
	FOutside Out;
	Out.PickFolder = [Handle](const FString& Title, const FString& Start, FString& Path)
	{
		auto* Desktop = FDesktopPlatformModule::Get();
		return Desktop && Desktop->OpenDirectoryDialog(Handle(), Title, Start, Path);
	};
	Out.PickFile = [Handle](const FString& Title, const FString& Start, const FString& Filter, FString& Path)
	{
		auto* Desktop = FDesktopPlatformModule::Get();
		TArray<FString> Files;
		if (!Desktop || !Desktop->OpenFileDialog(Handle(), Title, Start, FString(), Filter, 0, Files) || Files.IsEmpty()) return false;
		Path = FPaths::ConvertRelativePathToFull(Files[0]);
		return true;
	};
	Out.SaveFile = [Handle](const FString& Title, const FString& Start, const FString& Name, const FString& Filter, FString& Path)
	{
		auto* Desktop = FDesktopPlatformModule::Get();
		TArray<FString> Files;
		if (!Desktop || !Desktop->SaveFileDialog(Handle(), Title, Start, Name, Filter, 0, Files) || Files.IsEmpty()) return false;
		Path = FPaths::ConvertRelativePathToFull(Files[0]);
		return true;
	};
	Out.Launch = [](const FString& Target) { return FPlatformProcess::LaunchFileInDefaultExternalApplication(*Target); };
	Out.Explore = [](const FString& Folder) { FPlatformProcess::ExploreFolder(*Folder); };
	Out.PickTable = []() -> UDataTable*
	{
		FOpenAssetDialogConfig Config;
		Config.AssetClassNames.Add(UDataTable::StaticClass()->GetClassPathName());
		const auto Assets = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().CreateModalOpenAssetDialog(Config);
		return Assets.IsEmpty() ? nullptr : Cast<UDataTable>(Assets[0].GetAsset());
	};
	Out.SaveTable = [](const FString& Name, FString& ObjectPath)
	{
		FSaveAssetDialogConfig Config;
		Config.DefaultPath = TEXT("/Game/Editor");
		Config.DefaultAssetName = Name;
		Config.AssetClassNames.Add(UDataTable::StaticClass()->GetClassPathName());
		ObjectPath = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().CreateModalSaveAssetDialog(Config);
		return !ObjectPath.IsEmpty();
	};
	Out.Clipboard = [] { FString Text; FPlatformApplicationMisc::ClipboardPaste(Text); return Text; };
	Out.Copy = [](const FString& Text) { FPlatformApplicationMisc::ClipboardCopy(*Text); };
	return Out;
}

TSharedRef<SWidget> MakeWindow(const FOptions& Options)
{
	const auto Window = MakeShared<FWindow>(Options);
	const auto Root = SNew(SWindowRoot, Window);
	Window->Root = Root;
	Window->Start();
	return Root;
}

TSharedPtr<FWindow> WindowOf(const TSharedRef<SWidget>& Widget)
{
	return Widget->GetType() == TEXT("SWindowRoot") ? StaticCastSharedRef<SWindowRoot>(Widget)->Window : nullptr;
}

bool CanClose(const TSharedRef<SWidget>& Widget)
{
	const auto Window = WindowOf(Widget);
	if (!Window || !Window->IsOpen()) return true;
	if (Window->GetGuest()) return Window->GetGuest()->CanLeave(TEXT("close"));
	// Queries keep their unsaved changes while another tab is open.
	const auto Queries = Window->Screen(TEXT("query"));
	return Window->Screen()->CanLeave(TEXT("close")) && (Queries == Window->Screen() || Queries->CanLeave(TEXT("close")));
}

FWindow::FWindow(const FOptions& InOptions) : Queries(*this), Outside(InOptions.Outside), Options(InOptions)
{
	for (const auto& Entry : FScreenEntry::All()) Screens.Add(Entry.Key, Entry.Value(*this));
}

FWindow::~FWindow() { SaveMemory(); }

void FWindow::Start()
{
	LoadMemory();
	bLeftOff = Recall(TEXT("left off")) == TEXT("true");
	bRightOff = Recall(TEXT("right off")) == TEXT("true");
	const FString Last = Recall(TEXT("project"));
	OnWorkbenchPublished().AddSP(AsShared(), &FWindow::Published);
	if (Options.bRemember) FSlateApplication::Get().OnApplicationActivationStateChanged().AddSP(AsShared(), &FWindow::Activated);
	Bench = Options.Bench ? Options.Bench.GetValue() : !Last.IsEmpty() && FPaths::FileExists(Last / TEXT("profile.json")) ? FESQLWorkbench::ForSource(Last) : FESQLWorkbench();
	OpenProject(Bench.GetSourceDirectory());
	Redraw();
}

void FWindow::OpenProject(const FString& Folder, TFunction<void()> Then)
{
	Busy(TEXT("Opening ") + FPaths::GetCleanFilename(Folder), [this, Folder, Then = MoveTemp(Then)]
	{
		LoadProject(Folder);
		if (Then && IsOpen()) Then();
	});
}

void FWindow::LoadProject(const FString& Folder)
{
	Publication = EPublication::None;
	Guest.Reset();
	if (!FPaths::IsSamePath(Folder, Bench.GetSourceDirectory())) Bench = FESQLWorkbench::ForSource(Folder);
	Project = FProject();
	Table.Reset();
	SchemaTable.Reset();
	Column.Reset();
	Query.Reset();
	Queries.Reset();
	Laters.Reset();
	PolicyTable.Reset();
	TreeSearch.Reset();
	Key.Reset();
	Tab = TEXT("data");
	Newest.Reset();
	bStale = false;
	Refused.Reset();
	FString Error;
	if (!FPaths::FileExists(Bench.GetSourceDirectory() / TEXT("profile.json"))) Error = TEXT("Open a SQL project to start.");
	else bStale = true;
	for (const auto& Item : Screens) Item.Value->Reset();
	Remember(TEXT("problem"), Error, false);
	if (bStale && Refresh())
	{
		if (IsOpen()) Screen()->Opened();
		Remember(TEXT("project"), Bench.GetSourceDirectory());
		TArray<FString> Recent;
		Recall(TEXT("recent")).ParseIntoArray(Recent, TEXT("|"));
		Recent.RemoveAll([this](const FString& Path) { return FPaths::IsSamePath(Path, Bench.GetSourceDirectory()); });
		Recent.Insert(Bench.GetSourceDirectory(), 0);
		Recent.SetNum(FMath::Min(Recent.Num(), 9));
		Remember(TEXT("recent"), FString::Join(Recent, TEXT("|")));
	}
	CloseModal();
	Redraw();
}

TSharedPtr<FJsonObject> FWindow::Call(const FString& Action, const TSharedPtr<FJsonObject>& Request, FString* OutError)
{
	FString Error;
	TSharedPtr<FJsonObject> Reply;
	const auto Data = Request ? MakeShared<FJsonObject>(*Request) : MakeShared<FJsonObject>();
	const bool bEdit = !OnlyReads(Action);
	if (bEdit) Data->SetObjectField(TEXT("overview"), OverviewRequest()); // Together they cost little more than one of them.
	// Our edits already supply their own overview, including a merge during Refresh().
	bool bDone;
	{
		TGuardValue<bool> Guard(bCallingWorkbench, true);
		bDone = Bench.Run(Action, Data, Reply, Error);
	}
	if (bEdit)
	{
		bStale = true;
		Newest = bDone && Reply ? Member(*Reply, TEXT("overview")) : nullptr;
	}
	// Pickers in the rest of the editor follow the draft.
	if (bDone && Reply && Reply->HasField(TEXT("rows")) && Reply->HasField(TEXT("columns"))) TrackWorkbench(Bench, *Reply);
	if (OutError) *OutError = Error;
	else if (!bDone) Fail(Error);
	return bDone ? Reply : nullptr;
}

TSharedRef<FJsonObject> FWindow::OverviewRequest()
{
	return Json({{TEXT("content"), FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir())}});
}

bool FWindow::Refresh()
{
	const auto Known = bStale ? MoveTemp(Newest) : nullptr;
	Newest.Reset();
	bStale = false;
	FString Error;
	const auto Reply = Known ? Known : Call(TEXT("overview"), OverviewRequest(), &Error);
	if (!Reply)
	{
		// The page keeps what it knows. A project that never opened shows the reason instead.
		if (IsOpen()) Fail(Error);
		else Remember(TEXT("problem"), Error, false);
		return false;
	}
	if (TakeChanges(*Reply)) return Refresh();
	if (!Known) Publication = EPublication::None;
	if (Options.bRemember) Stamp = Properties::FolderStamp(Bench.GetSourceDirectory());
	const FString OldProblem = Project.Problem;
	Project = FProject::Read(Reply.ToSharedRef());
	if (!Refused.IsEmpty() && Refused == Project.Revision) Project.Problem = Recall(TEXT("merge problem"));
	if (Project.bPending) Remember(TEXT("problem"), TEXT("A publication of this project was interrupted. Recover it to go on."), false);
	else if (!Project.Problem.IsEmpty() && Project.Problem != OldProblem) Fail(Project.Problem);
	const FString First = Project.Tables.IsEmpty() ? FString() : Project.Tables[0].Name;
	if (Table.IsEmpty()) Table = Recall(TEXT("table ") + Project.Profile);
	if (!Project.Table(Table) && !Project.View(Table)) { Table = First; Key.Reset(); }
	if (!Project.Table(SchemaTable)) { SchemaTable = Table; Column.Reset(); }
	if (const auto* Shown = Project.Table(SchemaTable); Shown && !Shown->Column(Column)) Column = Shown->Columns.IsEmpty() ? FString() : Shown->Columns[0].Name;
	if (!Project.Query(Query) && !Queries.Has(Query))
	{
		const auto* Graph = Project.Queries.FindByPredicate([](const FQueryInfo& Item) { return Item.bVisual; });
		Query = Graph ? Graph->Id : Project.Queries.IsEmpty() ? FString() : Project.Queries[0].Id;
	}
	if (!Project.Table(PolicyTable))
	{
		// Rules are for the world. A catalog table has nothing to decide.
		const auto* World = Project.Tables.FindByPredicate([](const FTableInfo& Item) { return Item.bWorld; });
		PolicyTable = World ? World->Name : First;
	}
	return true;
}

void FWindow::Host(const TSharedPtr<IGuest>& NewGuest)
{
	CloseModal();
	if (Guest) Guest->Ended();
	Guest = NewGuest;
	Focused[0].Reset();
	Layout();
}

void FWindow::Dropped(const TArray<FString>& Files)
{
	if (Files.Num() != 1) { Tell(TEXT("Drop a single, self-contained SQLite file.")); return; }
	NextFile = FPaths::ConvertRelativePathToFull(Files[0]);
	Dispatch(TEXT("openFile:next"));
}

TSharedRef<IScreen> FWindow::Screen() const
{
	if (Guest) return Guest.ToSharedRef();
	return Screens.FindChecked(Screens.Contains(Tab) ? Tab : FString(TEXT("data"))).ToSharedRef();
}

/** Somebody else changed the files or the working database. Puts the draft on top of that, so the window always shows both. */
bool FWindow::TakeChanges(const FJsonObject& Overview)
{
	const FString Revision = Str(Overview, TEXT("revision"));
	if (!Flag(Overview, TEXT("behind")) || Revision == Refused) return false;
	FString Error;
	const bool bDraft = Flag(Overview, TEXT("draft"));
	const auto Reply = Call(TEXT("merge"), nullptr, &Error);
	bStale = false;
	if (!Reply)
	{
		Refused = Revision;
		Remember(TEXT("merge problem"), TEXT("The project changed on disk, and the draft does not fit it. ") + Error, false);
		return false;
	}
	Refused.Reset();
	const int32 Files = Items(*Reply, TEXT("incoming")).Num(), Open = Int(*Reply, TEXT("conflicts"));
	Remember(TEXT("merge notes"), FString::Join(Strings(*Reply, TEXT("notes")), TEXT("\n")), false);
	const FString What = Files ? Plural(Files, TEXT("file")) + TEXT(" changed on disk.") : FString(TEXT("Another program changed the working database."));
	if (Open) Tell(What + TEXT(" Choose a version for ") + Plural(Open, TEXT("conflict")) + TEXT(" in Changes."));
	else if (IsOpen()) Tell(What + (bDraft ? TEXT(" The draft has taken them in.") : TEXT(" They are loaded.")));
	return true;
}

void FWindow::Reload()
{
	Refused.Reset();
	Refresh();
	Redraw();
}

void FWindow::Published(const FWorkbenchPublication& Event)
{
	if (bCallingWorkbench || !FPaths::IsSamePath(Event.Source, Bench.GetSourceDirectory())
		|| !FPaths::IsSamePath(Event.Work, Bench.GetWorkDirectory())) return;
	Newest.Reset(); // A cached overview predates the publication.
	if (Publication == EPublication::None) Publication = EPublication::Queued;
	if (const auto Pinned = Root.Pin()) Pinned->Wake();
}

/** The user comes back from another program, which can have changed the files. */
void FWindow::Activated(bool bActive)
{
	if (Publication != EPublication::None) return; // Step respects open dialogs and edits.
	if (!bActive || !IsOpen() || IsBusy() || Stamp.IsEmpty() || Properties::FolderStamp(Bench.GetSourceDirectory()) == Stamp) return;
	bStale = true;
	if (!Guest) Redraw(); // The project behind an opened file is read when it comes back.
}

void FWindow::Dispatch(const FString& Command)
{
	if (IsBusy()) return;
	const auto Self = AsShared(); // A command can close the tab.
	FString Name = Command, Id, Sub;
	if (Command.Split(TEXT(":"), &Name, &Id)) { FString Rest = Id; Rest.Split(TEXT(":"), &Id, &Sub); }
	if (!Guest && IsOpen() && Leaves(Name) && !Screen()->CanLeave(Command)) return;
	if (Name == TEXT("dismiss") && bModal && IsOpen() && !Listener()->CanDismiss()) return;
	if (Closes(Name)) CloseModal();
	if (Name == TEXT("dismiss")) return;
	if (Guest)
	{
		if (!Ask(Guest.ToSharedRef(), Name, Id, Sub)) ActForGuest(Name, Id, Sub);
		return;
	}
	const auto Current = Screen();
	if (IsOpen() && Ask(Current, Name, Id, Sub)) return;
	if (Act(Name, Id, Sub)) return;
	if (!IsOpen()) return;
	for (const auto& Item : Screens)
		if (Item.Value != Current && Ask(Item.Value.ToSharedRef(), Name, Id, Sub)) return;
	Tell(FString::Printf(TEXT("No screen answers to %s yet."), *Command));
}

bool FWindow::Ask(const TSharedRef<IScreen>& Target, const FString& Name, const FString& Id, const FString& Sub)
{
	TGuardValue<TWeakPtr<IScreen>> Guard(Acting, Target);
	return Target->Act(Name, Id, Sub);
}

TSharedRef<IScreen> FWindow::Listener() const
{
	const auto Owner = bModal ? Asker.Pin() : nullptr;
	return Owner ? Owner.ToSharedRef() : Screen();
}

void FWindow::Go(const FString& NewTab)
{
	if (NewTab == TEXT("schema") && Tab == TEXT("data") && Project.Table(Table))
	{
		SchemaTable = Table;
		Column = Project.Table(Table)->Columns.IsEmpty() ? FString() : Project.Table(Table)->Columns[0].Name;
	}
	const bool bSame = Tab == NewTab;
	Tab = NewTab;
	const bool bOver = bOverLeft || bOverRight;
	bOverLeft = bOverRight = false;
	if (!bSame) Screen()->Opened();
	if (bOver) Layout();
	else Redraw();
}

void FWindow::CloseSides()
{
	if (!bOverLeft && !bOverRight) return;
	bOverLeft = bOverRight = false;
	Layout();
}

void FWindow::OpenTable(const FString& Name, const FCells& NewKey)
{
	Table = Name;
	Remember(TEXT("table ") + Project.Profile, Name);
	Key = NewKey;
	Tab = TEXT("data");
	Screen()->Opened();
	Go(TEXT("data"));
}

void FWindow::Later(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FDone Done, double Delay, bool bWhileHeld, const FESQLWorkbench* On)
{
	Laters.Add(Slot, {Action, Request, MoveTemp(Done), nullptr, Delay, 0, bWhileHeld, On ? *On : TOptional<FESQLWorkbench>()});
	// The editor stops drawing while nobody touches it. The answer must not wait for the next mouse move.
	if (const auto Pinned = Root.Pin()) Pinned->Wake();
}

void FWindow::Busy(const FString& Label, TFunction<void()> InWork)
{
	Work = MoveTemp(InWork);
	Worker = Acting; // A dialog that the work opens belongs to the same screen.
	BusyFrames = 0;
	Wait(Label);
}

void FWindow::Wait(const FString& Label)
{
	BusyLabel = Label;
	const auto Pinned = Root.Pin();
	if (!Pinned) return;
	if (Label.IsEmpty()) { Pinned->Wait->SetVisibility(EVisibility::Collapsed); return; }
	FFlex Shape;
	Shape.Pad = FMargin(16);
	Shape.Gap = 9;
	Shape.Back = Style::Box(TEXT("#193c62"), TEXT("#418fd6"), 5);
	Pinned->Wait->SetContent(SNew(SBorder).BorderImage(Style::Box(TEXT("#16181c80"))).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[Flex({Ic(TEXT("gear"), TEXT("blue")), Text(Label)}, Shape)]);
	Pinned->Wait->SetVisibility(EVisibility::Visible);
}

void FWindow::Step(double Time)
{
	const auto Pinned = Root.Pin();
	if (!Toast.IsEmpty())
	{
		if (ToastEnd == 0) ToastEnd = Time + 4;
		if (Time > ToastEnd) { Toast.Reset(); Pinned->Note->SetVisibility(EVisibility::Collapsed); }
	}
	if (!Postponed.IsEmpty() && !FSlateApplication::Get().HasAnyMouseCaptor())
		for (const FString& Name : TArray<FString>(MoveTemp(Postponed))) RedrawPart(Name);
	if (bRefocus) Refocus();
	if (!NewFocus.IsEmpty() && IsOpen())
	{
		const FString Id = MoveTemp(NewFocus);
		NewFocus.Reset();
		Listener()->OnFocus(Id);
	}
	// An answer redraws parts of the page. Between press and release that would replace the button and swallow the click.
	TArray<FString> Slots;
	const bool bHeld = FSlateApplication::Get().HasAnyMouseCaptor();
	for (const auto& Item : Laters) if (!bHeld || Item.Value.bWhileHeld) Slots.Add(Item.Key);
	for (const FString& Slot : Slots)
	{
		FLater* Item = Laters.Find(Slot);
		if (!Item) continue; // The answer before this one dropped it.
		if (!Item->Call)
		{
			if (Item->Due == 0) Item->Due = Time + Item->Delay;
			if (Time < Item->Due) continue;
			Item->Call = Item->On.Get(Bench).Start(Item->Action, Item->Request.ToSharedRef());
		}
		if (!Item->Call->Poll()) continue;
		const FLater Ready = MoveTemp(*Item);
		Laters.Remove(Slot);
		Ready.Done(Ready.Call->Error.IsEmpty() ? Ready.Call->Result : nullptr, Ready.Call->Error);
	}
	// The label is on the screen before the work starts.
	if (Work && ++BusyFrames > 2)
	{
		const auto Now = MoveTemp(Work);
		Work = nullptr;
		BusyLabel.Reset();
		Pinned->Wait->SetVisibility(EVisibility::Collapsed);
		TGuardValue<TWeakPtr<IScreen>> Guard(Acting, Worker);
		Now();
	}
	// Deliver after any outstanding page reads. An open file or dialog keeps its own
	// controls, and an edited row keeps its original cells for the stale-write check.
	if (Publication != EPublication::None && !Guest && !bHeld && !bModal && !IsBusy() && !IsWaiting() && !bCallingWorkbench)
	{
		if (Screen()->HasLocalEdits() || ((Tab == TEXT("query") || Tab == TEXT("bp")) && !Queries.Pending().IsEmpty()))
		{
			if (Publication == EPublication::Queued)
			{
				Publication = EPublication::WaitingForEdits;
				RedrawPart(TEXT("status"));
			}
		}
		else
		{
			Publication = EPublication::None;
			Newest.Reset();
			TGuardValue<bool> KeepInput(bKeepInput, true);
			Reload();
		}
	}
	if (bIntoView && !bRefocus && !bUnsettled && Postponed.IsEmpty()) ShowFocused();
}

/** Scrolls to the control that got the keyboard. The scroll box itself would do that a moment too early,
 * for a control that a redraw is about to replace. After a redraw it waits until the layout has settled: a new scroll box
 * measures from the top until it has been drawn, and would lose the place that the page had. */
void FWindow::ShowFocused()
{
	bIntoView = false;
	const auto Pinned = Root.Pin();
	const auto Now = FSlateApplication::Get().GetKeyboardFocusedWidget();
	TArray<TSharedPtr<SScrollBox>> Boxes;
	TSharedPtr<SWidget> At = Now;
	for (; At && At != Pinned; At = At->GetParentWidget())
		if (At->GetType() == TEXT("SScrollBox")) Boxes.Add(StaticCastSharedPtr<SScrollBox>(At));
	if (!At) return; // It belongs to another part of the editor.
	for (const auto& Box : Boxes) if (Box->GetOrientation() == Orient_Vertical) Box->ScrollDescendantIntoView(Now, false, EDescendantScrollDestination::IntoView);
}

void FWindow::Tell(const FString& Words)
{
	Toast = Words;
	ToastEnd = 0;
	const auto Pinned = Root.Pin();
	if (!Pinned) return;
	FFlex Shape;
	Shape.Pad = FMargin(18, 12);
	Shape.Back = Style::Box(TEXT("#263849"), TEXT("#456584"), 6);
	Shape.Max = FVector2f(FMath::Max(200.f, Pinned->Size.X * .9f), 1e6f);
	Pinned->Note->SetContent(SNew(SShade, Flex({Clip(P(Words))}, Shape)));
	Pinned->Note->SetVisibility(Words.IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
}

void FWindow::Fail(const FString& Error)
{
	if (!bModal) { Tell(Error); return; }
	ModalError = Error;
	RedrawPart(TEXT("message"));
}

void FWindow::Modal(const FString& Title, const FItems& Body, const FString& Class)
{
	const auto Pinned = Root.Pin();
	if (!Pinned) return;
	const bool bAgain = bModal && ModalTitle == Title;
	if (!bAgain)
	{
		Focused[1].Reset();
		Asker = Acting;
	}
	bModal = true;
	ModalTitle = Title;
	ModalError.Reset();
	const FVector2f Room(FMath::Max(320.f, Pinned->Size.X), FMath::Max(240.f, Pinned->Size.Y));
	const bool bDesigner = Style::Has(Class, TEXT("designer"));
	const float Width = bDesigner ? FMath::Min(960.f, Room.X * .96f) : Style::Has(Class, TEXT("wide")) ? FMath::Min(760.f, Room.X * .95f) : FMath::Min(470.f, Room.X * .94f);
	Replace(Pinned->Dialog.ToSharedRef(), [&]() -> FWidget
	{
		FFlex Head;
		Head.Pad = FMargin(13, 5);
		Head.Min = FVector2f(0, 39);
		Head.Back = Style::Box(Style::Color(TEXT("bar")), FLinearColor::Transparent, FVector4f(7, 7, 0, 0));
		FFlex Article;
		Article.bColumn = true;
		Article.Align = EAlign::Stretch;
		Article.Gap = 13;
		Article.Pad = FMargin(16);
		FFlex Frame;
		Frame.bColumn = true;
		Frame.Align = EAlign::Stretch;
		Frame.Gap = 0;
		Frame.Pad = FMargin(1);
		Frame.Back = Style::Box(TEXT("#24272e"), TEXT("#535862"), 8);
		FFlex Under;
		Under.Back = Style::Box(TEXT("edge"));
		Under.Min = FVector2f(0, 1);
		const FWidget Message = Live(TEXT("message"), [this]() -> FWidget
		{
			if (ModalError.IsEmpty()) return None();
			FFlex Red;
			Red.bColumn = true;
			Red.Align = EAlign::Stretch;
			Red.Pad = FMargin(10, 8);
			Red.Ink = Style::Color(TEXT("#ffaf9e"));
			Red.Back = Style::Box(TEXT("#462925"), TEXT("#0000"), 4);
			return Window::Pad(FMargin(16, 0, 16, 16), Flex({P(ModalError)}, Red));
		});
		const FWidget Panel = Flex({
			Flex({Grow(Text(Title, TEXT("h3"))), Btn(TEXT("dismiss"), {}, TEXT("close"), TEXT("clear"), TEXT("Close"))}, Head),
			Flex({}, Under),
			SNew(SBox).MaxDesiredHeight(Room.Y * (bDesigner ? .84f : .74f))[Scroll(TEXT("dialog ") + Title, Flex(Body, Article))],
			Message}, Frame);
		// The designer grows and shrinks at its lower end. A button must not move away between press and release.
		return SNew(SBorder).BorderImage(Style::Box(TEXT("#0a0b0db0"))).HAlign(HAlign_Center).VAlign(bDesigner ? VAlign_Top : VAlign_Center)
			.Padding(0, bDesigner ? FMath::RoundToFloat(Room.Y * .07f) : 0, 0, 0)
			[SNew(SBox).WidthOverride(Width)[Area(TEXT("modal"), SNew(SShade, Panel))]];
	});
	Pinned->Dialog->SetVisibility(EVisibility::Visible);
	if (!bAgain)
	{
		// The first field takes the keyboard, or the button that closes the dialog.
		Focused[1] = {TEXT("dismiss")};
		Walk(Pinned->Dialog.ToSharedRef(), [this](const FWidget& Widget)
		{
			const auto Control = Widget->GetMetaData<FControl>();
			if (Control && Focused[1].Num() == 1 && !Control->IsDisabled() && (Control->Kind == TEXT("input") || Control->Kind == TEXT("text"))) Focused[1].Insert(Control->Id, 0);
			return true;
		});
	}
	bRefocus = true;
}

FVector2f FWindow::Room() const
{
	const auto Pinned = Root.Pin();
	return Pinned ? Pinned->Size : FVector2f::ZeroVector;
}

void FWindow::CloseModal()
{
	if (!bModal) return;
	bModal = false;
	ModalError.Reset();
	ModalTitle.Reset();
	const auto Pinned = Root.Pin();
	if (!Pinned) return;
	Pinned->Dialog->SetVisibility(EVisibility::Collapsed);
	Pinned->Dialog->SetContent(None());
	bRefocus = true;
}

FWidget FWindow::Live(const FString& Name, TFunction<FWidget()> Make)
{
	const TSharedRef<SBox> Box = SNew(SBox)[Make()];
	Lives.Add(Name, {Box, MoveTemp(Make)});
	return Box;
}

void FWindow::RedrawPart(const FString& Name)
{
	if (bPressed) { Postponed.AddUnique(Name); return; }
	if (bStale && !Guest && IsOpen()) Refresh();
	const FLive Live = Lives.FindRef(Name);
	const auto Box = Live.Box.Pin();
	if (Box && Live.Make) Replace(Box.ToSharedRef(), Live.Make);
}

/** Draws a part again. What the user sees stays: open sections, scroll positions, the keyboard and the text being typed. */
void FWindow::Replace(const TSharedRef<SBox>& Box, TFunctionRef<FWidget()> Make)
{
	struct FTyped { FString Text, Initial; };
	TMap<FString, FTyped> Typed;
	const auto Active = FocusedControl();
	if (Active && Active->Caret) Caret = {Active->Id, Active->Caret()};
	Walk(Box, [&](const FWidget& Widget)
	{
		// A fold is remembered when the user makes it. Else the first screen with a section of this name would decide for all others.
		if (const auto Kept = Widget->GetMetaData<FKept>(); Kept && !Kept->bStored) Memory.Add(Kept->Key, Kept->Save());
		const auto Control = Widget->GetMetaData<FControl>();
		if (Control && Control->Get && !Control->Id.IsEmpty() && (bKeepInput || (Control == Active && Control->Kind != TEXT("select"))) && Control->Get() != Control->Initial)
			Typed.Add(Control->Id, {Control->Get(), Control->Initial});
		return true;
	});
	{
		TGuardValue<bool> Guard(bDrawing, true);
		Box->SetContent(Make());
	}
	Walk(Box, [&](const FWidget& Widget)
	{
		if (const auto Kept = Widget->GetMetaData<FKept>())
			if (const FString* Old = Memory.Find(Kept->Key)) Kept->Load(*Old);
		const auto Control = Widget->GetMetaData<FControl>();
		if (!Control || Typed.IsEmpty() || !Control->Set) return true;
		// A new value from the data wins over an old text.
		if (const FTyped* Old = Typed.Find(Control->Id); Old && Old->Initial.Equals(Control->Initial, ESearchCase::CaseSensitive)) Control->Set(Old->Text);
		return true;
	});
	bRefocus = bUnsettled = true;
}

void FWindow::Redraw()
{
	if (bStale && !Guest) Refresh();
	if (Range == INDEX_NONE) return; // The first frame knows the width.
	for (const TCHAR* Name : {TEXT("title"), TEXT("toolbar"), TEXT("tabs"), TEXT("explorer"), TEXT("work"), TEXT("details"), TEXT("status")}) RedrawPart(Name);
}

void FWindow::Layout()
{
	const auto Pinned = Root.Pin();
	if (!Pinned || Pinned->Size.X <= 0) return;
	if (bStale && !Guest) Refresh();
	Range = Style::FMetrics::Range(Pinned->Size.X);
	Style::SetMetrics(Style::FMetrics::For(Pinned->Size.X));
	const bool bNarrow = Style::Below(945), bTiny = Style::Below(745);
	const auto Width = [this](const TCHAR* Side) { return FCString::Atof(*Recall(FString(Side) + TEXT(" width"))); };
	const float Left = Width(TEXT("left")) > 0 ? Width(TEXT("left")) : Style::Metrics().Left, Right = Width(TEXT("right")) > 0 ? Width(TEXT("right")) : Style::Metrics().Right;
	Replace(Pinned->Page.ToSharedRef(), [&]() -> FWidget
	{
		const auto Panel = [](const FWidget& Content)
		{
			return SNew(SBorder).BorderImage(Style::Box(TEXT("pane"))).Padding(0)[Content];
		};
		FFlex Shape;
		Shape.Gap = 0;
		Shape.Align = EAlign::Stretch;
		FItems Columns;
		const auto Drag = [this](const TCHAR* Side, float Default, float Sign) -> FItem
		{
			const FString Name = Side;
			const auto Grip = SNew(SGrip, [this, Name, Default] { const float Now = FCString::Atof(*Recall(Name + TEXT(" width"))); return Now > 0 ? Now : Default; },
				[this, Name, Default](float Wanted)
				{
					const int32 New = FMath::RoundToInt(Wanted > 0 ? FMath::Clamp(Wanted, 140.f, 700.f) : Default);
					Remember(Name + TEXT(" width"), Wanted > 0 ? LexToString(New) : FString());
					if (const auto Shown = Root.Pin(); Shown && Shown->Main) Shown->Main->SetBasis(Name == TEXT("left") ? 0 : Shown->Main->GetChildren()->Num() - 1, New);
				}, Sign);
			Mark(Grip, TEXT("grip:") + Name, TEXT("grip"));
			return Fixed(Grip, 3);
		};
		if (!bNarrow && !bLeftOff)
		{
			Columns.Add(Fixed(Panel(Area(TEXT("explorer"), Live(TEXT("explorer"), [this] { return Explorer(); }))), Left));
			Columns.Add(Drag(TEXT("left"), Style::Metrics().Left, 1));
		}
		Columns.Add(Grow(SNew(SBorder).BorderImage(Style::Box(TEXT("#1c1f24"))).Padding(0)[Area(TEXT("work"), Live(TEXT("work"), [this] { return WorkArea(); }))]));
		if (!bTiny && !bRightOff)
		{
			Columns.Add(Drag(TEXT("right"), Style::Metrics().Right, -1));
			Columns.Add(Fixed(Panel(Area(TEXT("details"), Live(TEXT("details"), [this] { return DetailsPanel(); }))), Right));
		}
		const auto Middle = SNew(SOverlay) + SOverlay::Slot()[SAssignNew(Pinned->Main, SFlex, Columns, Shape)];
		if (bNarrow && bOverLeft)
			Middle->AddSlot().HAlign(HAlign_Left)[SNew(SBox).WidthOverride(235)[SNew(SShade, Panel(Area(TEXT("explorer"), Live(TEXT("explorer"), [this] { return Explorer(); }))))]];
		if (bTiny && bOverRight)
			Middle->AddSlot().HAlign(HAlign_Right)[SNew(SBox).WidthOverride(FMath::Min(320.f, Pinned->Size.X * .88f))[SNew(SShade, Panel(Area(TEXT("details"), Live(TEXT("details"), [this] { return DetailsPanel(); }))))]];
		return Col({Area(TEXT("title"), Live(TEXT("title"), [this] { return Title(); })), Area(TEXT("toolbar"), Live(TEXT("toolbar"), [this] { return Toolbar(); })),
			Area(TEXT("tabs"), Live(TEXT("tabs"), [this] { return Tabs(); })), Grow(StaticCastSharedRef<SWidget>(Middle)),
			Area(TEXT("status"), Live(TEXT("status"), [this] { return StatusBar(); }))}, 0);
	});
}

void FWindow::ShowSide(const FString& Side, bool bShow)
{
	const bool bLeft = Side == TEXT("left");
	const bool bSmall = Style::Below(bLeft ? 945 : 745);
	if (bSmall ? (bLeft ? bOverLeft : bOverRight) == bShow : (bLeft ? bLeftOff : bRightOff) != bShow) return; // It is as wanted.
	(bLeft ? bOverRight : bOverLeft) = false;
	if (bSmall) (bLeft ? bOverLeft : bOverRight) = bShow;
	else
	{
		(bLeft ? bLeftOff : bRightOff) = !bShow;
		Remember(Side + TEXT(" off"), bShow ? TEXT("false") : TEXT("true"));
	}
	TGuardValue<bool> Guard(bKeepInput, true);
	Layout();
}

TSharedPtr<FControl> FWindow::Find(const FString& Id) const
{
	const auto Pinned = Root.Pin();
	if (!Pinned) return nullptr;
	return FindControl(bModal ? Pinned->Dialog.ToSharedRef() : Pinned->Page.ToSharedRef(), Id);
}

FString FWindow::Value(const FString& Id) const
{
	const auto Control = Find(Id);
	return Control && Control->Get ? Control->Get() : FString();
}

bool FWindow::Checked(const FString& Id) const { return Value(Id) == TEXT("true"); }

void FWindow::SetValue(const FString& Id, const FString& Words)
{
	if (const auto Control = Find(Id); Control && Control->Set) Control->Set(Words);
}

void FWindow::SetDisabled(const FString& Id, bool bDisabled)
{
	const auto Control = Find(Id);
	if (const auto Widget = Control ? Control->Widget.Pin() : nullptr) Widget->SetEnabled(!bDisabled);
}

void FWindow::Focus(const FString& Id)
{
	NoteFocus(Id);
	bRefocus = bMoveFocus = true;
	Refocus();
}

void FWindow::ShowGridRow(const FString& Id, int32 Row)
{
	if (const auto Pinned = Root.Pin()) ShowRow(Pinned->Page.ToSharedRef(), Id, Row);
}

TArray<FString> FWindow::Ids(const FString& Prefix) const
{
	TArray<FString> Result;
	const auto Pinned = Root.Pin();
	if (!Pinned) return Result;
	Walk(bModal ? Pinned->Dialog.ToSharedRef() : Pinned->Page.ToSharedRef(), [&](const FWidget& Widget)
	{
		if (!Widget->GetVisibility().IsVisible()) return false;
		if (const auto Control = Widget->GetMetaData<FControl>(); Control && Control->Id.StartsWith(Prefix, ESearchCase::CaseSensitive)) Result.Add(Control->Id);
		return true;
	});
	return Result;
}

TSharedPtr<FControl> FWindow::FocusedControl() const
{
	for (TSharedPtr<SWidget> At = FSlateApplication::Get().GetKeyboardFocusedWidget(); At; At = At->GetParentWidget())
		if (const auto Control = At->GetMetaData<FControl>()) return Control;
	return nullptr;
}

void FWindow::NoteFocus(const FString& Id)
{
	auto& List = Focused[bModal];
	List.Remove(Id);
	List.Insert(Id, 0);
	if (List.Num() > 4) List.SetNum(4);
	NewFocus = Id;
}

/** A redraw replaces the control with the keyboard. Its successor has the same name.
 * When that one is disabled, as Apply is after its work, the control used before it takes the keyboard. */
void FWindow::Refocus()
{
	bRefocus = false;
	const auto Pinned = Root.Pin();
	if (!Pinned) return;
	const auto Now = FSlateApplication::Get().GetKeyboardFocusedWidget();
	const bool bMove = bMoveFocus;
	bool bOurs = Now == Pinned || bMove; // A screen moves the keyboard away from the control that has it.
	bMoveFocus = false;
	// A control that a redraw has made again gets the keyboard back, and the page stays where it is.
	const bool bShow = bIntoView || bMove;
	ON_SCOPE_EXIT { bIntoView = bShow; };
	if (Now && !bOurs)
	{
		// Another part of the editor keeps the keyboard. A control of the page that is still there keeps it too.
		// One that a redraw has dropped has no window any more.
		for (TSharedPtr<SWidget> At = Now; At; At = At->GetParentWidget())
		{
			if (At == Pinned->Dialog && bModal) return;
			if (At == Pinned->Page && !bModal) return;
			if (At == Pinned) { bOurs = true; break; }
			if (At->Advanced_IsWindow()) return;
		}
	}
	else if (!Now && Focused[0].IsEmpty() && Focused[1].IsEmpty()) return;
	for (const FString& Id : TArray<FString>(Focused[bModal]))
	{
		const auto Control = Find(Id);
		const auto Widget = Control && !Control->IsDisabled() ? Control->Focus.Pin() : nullptr;
		if (!Widget || !FSlateApplication::Get().SetKeyboardFocus(Widget, EFocusCause::SetDirectly)) continue;
		if (Control->SetCaret && Caret.Key == Id) Control->SetCaret(Caret.Value);
		Caret.Key.Reset();
		return;
	}
	FSlateApplication::Get().SetKeyboardFocus(Pinned, EFocusCause::SetDirectly);
}

void FWindow::OnInput(const FString& Id, const FString& Value)
{
	if (bDrawing || IsBusy()) return;
	if (Id == TEXT("#treeFind") && !Guest)
	{
		TreeSearch = Value;
		RedrawPart(TEXT("tree"));
		return;
	}
	if (IsOpen()) Listener()->OnInput(Id, Value);
}

void FWindow::OnChange(const FString& Id, const FString& Value)
{
	if (bDrawing || IsBusy() || !IsOpen()) return;
	const auto Self = AsShared();
	// A press on a button takes the keyboard from a text, which reports its change now. A redraw between press and release
	// would replace the button and swallow the click, so it waits for the release.
	const auto Control = FocusedControl();
	TGuardValue<bool> Guard(bPressed, FSlateApplication::Get().HasAnyMouseCaptor() && (!Control || Control->Id != Id));
	if (Id == TEXT("bind:profileGroup")) { Busy(TEXT("Profiling ") + Table, [this] { ShowProfile(); }); return; }
	Listener()->OnChange(Id, Value);
}

void FWindow::OnKept(const FKept& Kept)
{
	Remember(Kept.Key, Kept.Save(), Kept.bStored);
}

bool FWindow::HandleKey(const FKeyEvent& Event)
{
	const FKey Pressed = Event.GetKey();
	const bool bCtrl = Event.IsControlDown() || Event.IsCommandDown();
	const auto Control = FocusedControl();
	const bool bEditing = Control && (Control->Kind == TEXT("input") || Control->Kind == TEXT("text") || Control->Kind == TEXT("select"));
	if (IsBusy()) return true;
	if (bModal)
	{
		if (Pressed == EKeys::Escape && !FSlateApplication::Get().AnyMenusVisible()) { Dispatch(TEXT("dismiss")); return true; }
		if (IsOpen() && Listener()->OnKey(Event, Control ? Control->Id : FString())) return true;
		return bCtrl && (Pressed == EKeys::S || Pressed == EKeys::O); // The level editor must not save behind the dialog.
	}
	if (Pressed == EKeys::Escape && (bOverLeft || bOverRight)) { CloseSides(); return true; }
	if (bCtrl && Pressed == EKeys::O) { Dispatch(TEXT("openFile")); return true; }
	if (bCtrl && Pressed == EKeys::S)
	{
		if (Control && Control->Commit) Control->Commit();
		Dispatch(TEXT("save"));
		return true;
	}
	if (IsOpen() && Screen()->OnKey(Event, Control ? Control->Id : FString())) return true;
	if (bEditing || !bCtrl) return false;
	if (Pressed == EKeys::Z) { Dispatch(Event.IsShiftDown() ? TEXT("redo") : TEXT("undo")); return true; }
	if (Pressed == EKeys::Y) { Dispatch(TEXT("redo")); return true; }
	return false;
}

FString FWindow::Recall(const FString& Name, const FString& Default) const
{
	const FString* Found = Memory.Find(Name);
	return Found ? *Found : Default;
}

void FWindow::Remember(const FString& Name, const FString& Words, bool bStored)
{
	Memory.Add(Name, Words);
	if (bStored) Stored.Add(Name);
}

TMap<FString, FString> FWindow::Kept() const
{
	TMap<FString, FString> Result;
	for (const FString& Name : Stored) Result.Add(Name, Recall(Name));
	return Result;
}

void FWindow::LoadMemory()
{
	for (const auto& Item : Options.Memory) Remember(Item.Key, Item.Value);
	FString Text;
	FEFJsonObject Saved;
	if (!Options.bRemember || !GConfig->GetString(MemorySection, TEXT("Memory"), Text, GEditorPerProjectIni) || !UEFJsonLibrary::ParseJsonObject(Text, Saved) || !Saved.IsValid()) return;
	for (const auto& Item : Saved.Object->Values)
	{
		FString Words;
		if (Item.Value->TryGetString(Words)) Remember(FString(Item.Key), Words);
	}
}

void FWindow::SaveMemory() const
{
	if (!Options.bRemember || !GConfig) return;
	const auto Saved = MakeShared<FJsonObject>();
	for (const auto& Item : Kept()) Saved->SetStringField(Item.Key, Item.Value);
	GConfig->SetString(MemorySection, TEXT("Memory"), *UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Saved)), GEditorPerProjectIni);
	GConfig->Flush(false, GEditorPerProjectIni);
}

FString ShortPath(const FString& Path)
{
	FString Result = FPaths::ConvertRelativePathToFull(Path);
	const FString Home = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	if (Result.StartsWith(Home)) Result.RightChopInline(Home.Len());
	return Result;
}
}
