// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"

#include "Studio/EAnimStudioNative.h"
#include "Studio/EAnimStudioAtlas.h"
#include "AssetRegistry/AssetData.h"
#include "AssetToolsModule.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "ContentBrowserModule.h"
#include "EAnimAssets.h"
#include "EAnimToolkit.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Styling/CoreStyle.h"
#include "UObject/Package.h"
#include "IAssetTools.h"
#include "IContentBrowserSingleton.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

namespace EAnimStudio::Dialogs
{
	struct FBrief
	{
		const TCHAR* Group;
		const TCHAR* Type;
		int32 Phase;
		const TCHAR* Help;
	};

	// Keep search terms and the exported guide together. Titles, order and bindings
	// come from the same route catalogue as the editor navigation.
	static const FBrief& Brief(FName Screen)
	{
		static const TMap<FName,FBrief> Items = {
			{"rig", {TEXT("Assets"), TEXT("Rig binding"), 3, TEXT("Select a joint to inspect its parent, rest pose and semantic role. Check required roles and mirror partners before reimporting.")}},
			{"bank", {TEXT("Assets"), TEXT("Motion bank"), 3, TEXT("Choose a take by ID. Inspect its source, sample count and baked pages. Drag the ruler to scrub the take and reimport after changing its source.")}},
			{"parts", {TEXT("Assets"), TEXT("Animation part"), 5, TEXT("Inspect part slots on a bank or open the part directly to edit its sections. Check rig compatibility and material assignments in the preview.")}},
			{"graph", {TEXT("Motion program"), TEXT("Motion program"), 9, TEXT("Drag a state to move it. Shift-drag between states to create a transition. You can also select a source, choose Transition, then select its destination. Drag the background to pan and press F to fit the graph.")}},
			{"rules", {TEXT("Motion program"), TEXT("Motion program"), 9, TEXT("Check each rule’s source, destination, trigger, guard and priority. The table and graph edit the same transitions. Trigger a rule during playback to inspect the result.")}},
			{"layers", {TEXT("Motion program"), TEXT("Motion program"), 6, TEXT("Select a layer to inspect its weight, mask, peer set and confidence input. Check the authored evaluation order before changing an override or additive layer.")}},
			{"mask", {TEXT("Motion program"), TEXT("Motion program"), 9, TEXT("Select a mask and joint to adjust its contribution. Check the rig’s mirror map before mirroring weights across a chain.")}},
			{"time", {TEXT("Motion program"), TEXT("Motion program"), 9, TEXT("Cue times are local to a state. The ruler displays world milliseconds. Drag a cue or window edge to update its source time in one undoable edit.")}},
			{"ik", {TEXT("Interactions"), TEXT("Motion program"), 10, TEXT("Choose a constraint to review its driver, target and warp interval. Compare requested and accepted motion and inspect the residual at the contact point.")}},
			{"scene", {TEXT("Interactions"), TEXT("Motion program"), 11, TEXT("Choose a role to inspect its socket, marker, variant and beat. Check that the required participants are available before transferring a claim.")}},
			{"net", {TEXT("Interactions"), TEXT("Motion program"), 11, TEXT("Run a network trial against the current program. Inspect the reconstructed state and event behavior when interpreting the result.")}},
			{"physics", {TEXT("Simulation"), TEXT("Motion program"), 12, TEXT("Inspect body assignments and constraint frames. Scrub the impact sequence to review the sweep and recovery. Switch it off for live impulses.")}},
			{"face", {TEXT("Simulation"), TEXT("Motion program"), 13, TEXT("Inspect the selected head and channel. Check its input, target and fallback handling. Evaluate the result at several points in the take.")}},
			{"cloth", {TEXT("Simulation"), TEXT("Motion program"), 14, TEXT("Select a garment to inspect its topology and pin drivers. Paint pins on a regular grid. Compare Solo cloth with moving drivers and scrub to check the wind response.")}},
			{"profile", {TEXT("Performance & QA"), TEXT("Quality profile"), 7, TEXT("Use a quality profile to set supported outputs and tolerances. Assign the profile to the program before measuring its workload.")}},
			{"crowd", {TEXT("Performance & QA"), TEXT("Quality profile"), 8, TEXT("Use a program with a linked quality profile. Run a workload and compare timings under the same quality requirements.")}},
			{"replay", {TEXT("Performance & QA"), TEXT("Motion program"), 9, TEXT("Start Play In Editor with a compatible program, pin a live instance and record its inputs. Replay the capture and inspect any differences before exporting a fixture.")}},
			{"render", {TEXT("Performance & QA"), TEXT("Motion bank"), 5, TEXT("Inspect the selected take’s page boundaries and samples. Use a live capture to review surface publication and renderer statistics.")}},
			{"valid", {TEXT("Performance & QA"), TEXT("Workspace"), 15, TEXT("Run validation after changing assets. Follow the reported source ID to correct an issue. A compile failure leaves the last valid preview available.")}},
			{"settings", {TEXT("Performance & QA"), TEXT("Project defaults"), 2, TEXT("Edit the shared Extended Animation defaults and save the project settings. Panel sizes and graph placement are stored separately for the current editor user.")}}
		};
		return Items.FindChecked(Screen);
	}

	static FString SourceLabel(UObject* Root, FName Screen)
	{
		const auto& Info = Brief(Screen);
		UObject* Linked = NativeAsset(Root, Screen);
		return FString::Printf(TEXT("%s · P%02d"), Linked ? *Linked->GetName() : Info.Type, Info.Phase);
	}

	static TSharedRef<SWidget> Paragraph(const FString& Text)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(13)).ColorAndOpacity(Ink(0xc3ccd7))
			.AutoWrapText(true).LineHeightPercentage(1.28f);
	}

	static TSharedRef<SWidget> Tile(const FString& Text, uint32 Background)
	{
		return Box(Background, SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[Label(Text, 11)], FMargin(5));
	}
}

void SEAnimStudio::Popup(const FString& Caption, TSharedRef<SWidget> Widget, float PopupWidth)
{
	using namespace EAnimStudio;
	const bool bGuide = Caption == TEXT("Slate guide");
	const bool bPicker = Caption == TEXT("Animation assets");
	auto& Slate = FSlateApplication::Get();
	if (OverlayPanel->GetVisibility() == EVisibility::Collapsed)
	{
		LastFocus = Slate.GetKeyboardFocusedWidget();
		EAnimEditor::CommitFocusedField();
		if (LastFocus.Get() == this) LastFocus.Reset();
	}
	if (C->Preview->bPlaying) { C->Preview->bPlaying = false; C->Status = TEXT("Paused"); bRedraw = true; }
	const TWeakPtr<SEAnimStudio> Weak = SharedThis(this);
	const auto Dismiss = [Weak]{ if (auto Studio = Weak.Pin()) Studio->ClosePopup(); };
	static const FSlateRoundedBoxBrush DialogBrush(Ink(0x21242a), 9.f, Ink(0x474d58), 1.f);
	static const FSlateRoundedBoxBrush SideBrush(Ink(0x21242a), 0.f, Ink(0x474d58), 1.f);
	const auto CaptionBar = Box(0x25282f, SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(11,0,7,0)
		[Icon(bGuide ? "guide" : bPicker ? "folder" : "grid", 0x53dec1)]
		+ SHorizontalBox::Slot().VAlign(VAlign_Center)[Label(Caption, 14, 0xe2e5e9, true)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,9,0)
		[Button(TEXT(""), Dismiss, false, TEXT("Close · Esc"), "close")]);
	OverlayPanel->SetContent(
		SNew(SOverlay)
		+ SOverlay::Slot()
		[SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).Padding(0)
			.BorderBackgroundColor(FLinearColor(.002f,.003f,.004f,.59f))
			.OnMouseButtonDown_Lambda([Dismiss](const FGeometry&,const FPointerEvent&){ Dismiss(); return FReply::Handled(); })]
		+ SOverlay::Slot().HAlign(bGuide ? HAlign_Right : HAlign_Center).VAlign(bGuide ? VAlign_Fill : VAlign_Center)
		[SNew(SBox).WidthOverride_Lambda([this,PopupWidth]{return FOptionalSize(FMath::Min(PopupWidth, Width*.94f));})
			.MaxDesiredHeight_Lambda([this,bGuide]{return FOptionalSize(Height*(bGuide ? 1.f : .90f));})
			[SNew(SBorder).BorderImage(bGuide ? &SideBrush : &DialogBrush).Padding(1)
				[SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(40)[CaptionBar]]
					+ SVerticalBox::Slot().Padding(16)[SNew(SScrollBox)
						+ SScrollBox::Slot()[Widget]]]]]);
	Canvas->SetEnabled(false);
	OverlayPanel->SetVisibility(EVisibility::Visible);
	Slate.SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly);
}

void SEAnimStudio::ClosePopup()
{
	if (!OverlayPanel || OverlayPanel->GetVisibility() == EVisibility::Collapsed) return;
	OverlayPanel->SetVisibility(EVisibility::Collapsed);
	OverlayPanel->SetContent(SNullWidget::NullWidget);
	Canvas->SetEnabled(true);
	auto& Slate = FSlateApplication::Get();
	if (!LastFocus || !Slate.SetKeyboardFocus(LastFocus, EFocusCause::SetDirectly))
		Slate.SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly);
	LastFocus.Reset();
}

bool SEAnimStudio::ApplyDefaultProfile(UEAnimMotionProgram& Program,const UEAnimSettings& Settings)
{
	if (Program.Quality || Settings.DefaultQualityProfile.IsNull()) return true;
	auto* Profile=Settings.DefaultQualityProfile.LoadSynchronous();
	if (!IsValid(Profile) || !Profile->Validate().bSuccess) return false;
	Program.Quality=Profile;
	return true;
}

void SEAnimStudio::Create(UClass* FactoryClass, EStarter Starter)
{
	if (!FactoryClass || !FactoryClass->IsChildOf(UEAnimFactory::StaticClass()) || FactoryClass->HasAnyClassFlags(CLASS_Abstract)) return;
	if (Starter != EStarter::Blank && FactoryClass != UEAnimMotionProgramFactory::StaticClass()) return;
	TStrongObjectPtr<UEAnimFactory> Factory(NewObject<UEAnimFactory>(GetTransientPackage(), FactoryClass));
	Factory->bEditAfterNew = false;
	auto& Tools = FAssetToolsModule::GetModule().Get();
	UObject* Asset = Tools.CreateAssetWithDialog(Factory->GetSupportedClass(), Factory.Get(), TEXT("ExtendedAnimationStudio"));
	if (!IsValid(Asset)) return; // User cancelled the save dialog.
	FString Message;
	TArray<TWeakObjectPtr<UPackage>> NewPackages;
	if (Starter != EStarter::Blank)
	{
		auto* Program = CastChecked<UEAnimMotionProgram>(Asset);
		const bool bInstalled = Starter == EStarter::Atlas ? EAnimStudio::CreateAtlas(*Program, Message, &NewPackages)
			: EAnimEditor::InstallExample(*Program, true, Message);
		if (!bInstalled && Message.IsEmpty())
			Message = TEXT("The program was created but the character template could not be installed.");
	}
	if (auto* NewProgram=Cast<UEAnimMotionProgram>(Asset))
	{
		if (Message.IsEmpty() && !ApplyDefaultProfile(*NewProgram,*GetDefault<UEAnimSettings>()))
			Message=TEXT("The default quality profile could not be loaded or validated. Choose another in Project settings.");
	}
	Open(Asset);
	C->CreatedPackages = MoveTemp(NewPackages);
	if (!Message.IsEmpty()) C->Status = Message;
}


void SEAnimStudio::Pick()
{
	using namespace EAnimStudio;
	const TWeakPtr<SEAnimStudio> Weak = SharedThis(this);
	const auto Chosen = MakeShared<FAssetData>();
	const auto Activate = [Weak](const FAssetData& Data)
	{
		if (auto Studio = Weak.Pin(); Studio && Data.IsValid())
		{
			if (UObject* Object = Data.GetAsset()) Studio->Open(Object);
		}
	};
	FAssetPickerConfig Config;
	Config.SelectionMode = ESelectionMode::Single;
	Config.InitialAssetViewType = EAssetViewType::List;
	Config.bFocusSearchBoxWhenOpened = true;
	Config.bAllowNullSelection = false;
	Config.bAutohideSearchBar = false;
	Config.bShowBottomToolbar = true;
	Config.SaveSettingsName = TEXT("ExtendedAnimationStudioPicker");
	// Page sets and streaming pages are bank data. Only offer editable roots.
	Config.Filter.ClassPaths = {
		UEAnimRigBinding::StaticClass()->GetClassPathName(), UEAnimMotionBank::StaticClass()->GetClassPathName(),
		UEAnimMotionProgram::StaticClass()->GetClassPathName(), UEAnimPart::StaticClass()->GetClassPathName(),
		UEAnimQualityProfile::StaticClass()->GetClassPathName()
	};
	Config.OnAssetSelected.BindLambda([Chosen](const FAssetData& Data){ *Chosen = Data; });
	Config.OnAssetDoubleClicked.BindLambda(Activate);
	Config.OnAssetEnterPressed.BindLambda([Activate](const TArray<FAssetData>& Assets){ if (!Assets.IsEmpty()) Activate(Assets[0]); });
	auto Picker = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().CreateAssetPicker(Config);

	const auto Choices = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,5));
	const auto Add = [&](const TCHAR* Title, UClass* Factory, FName Glyph, EStarter Starter = EStarter::Blank)
	{
		Choices->AddSlot()[Button(Title, [Weak,Factory,Starter]
		{
			if (auto Studio = Weak.Pin()) Studio->Create(Factory, Starter);
		}, Starter == EStarter::Atlas, Starter != EStarter::Blank ? TEXT("Create a new program with a linked rig, bank and part") : FString(TEXT("Create ")) + Title, Glyph)];
	};
	Add(TEXT("Atlas template"), UEAnimMotionProgramFactory::StaticClass(), "plus", EStarter::Atlas);
	Add(TEXT("Character template"), UEAnimMotionProgramFactory::StaticClass(), "plus", EStarter::Character);
	Add(TEXT("Motion program"), UEAnimMotionProgramFactory::StaticClass(), "graph");
	Add(TEXT("Rig binding"), UEAnimRigBindingFactory::StaticClass(), "rig");
	Add(TEXT("Motion bank"), UEAnimMotionBankFactory::StaticClass(), "bank");
	Add(TEXT("Animation part"), UEAnimPartFactory::StaticClass(), "parts");
	Add(TEXT("Quality profile"), UEAnimQualityProfileFactory::StaticClass(), "profile");

	UObject* Target = C->Asset ? C->Asset : C->Root;
	const auto BodyContent = SNew(SVerticalBox);
	if (IsValid(Target))
	{
		BodyContent->AddSlot().AutoHeight().Padding(0,0,0,12)
		[Box(0x1b1e23, SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().VAlign(VAlign_Center).Padding(6,0)
			[Label(Target->GetName() + (Target->GetOutermost()->IsDirty() ? TEXT(" *") : TEXT("")), 13, 0x53dec1, true)]
			+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Save As…"), [Weak]
			{
				if (auto Studio = Weak.Pin()) { Studio->ClosePopup(); Studio->Save(true); }
			}, false, TEXT("Save a copy of the current asset"), "save")]
			+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Restore…"), [Weak]
			{
				if (auto Studio = Weak.Pin()) { Studio->ClosePopup(); Studio->Restore(); }
			}, false, TEXT("Restore the last saved or opened version"), "undo")], FMargin(4))];
	}
	BodyContent->AddSlot().AutoHeight().Padding(0,0,0,6)[Label(TEXT("CREATE"), 10.5f, 0x8792a2, true)];
	BodyContent->AddSlot().AutoHeight()[Choices];
	BodyContent->AddSlot().AutoHeight().Padding(0,15,0,6)[Label(TEXT("PROJECT ASSETS"), 10.5f, 0x8792a2, true)];
	BodyContent->AddSlot().AutoHeight()
	[SNew(SBox).HeightOverride_Lambda([this]{return FOptionalSize(FMath::Clamp(Height*.9f-305.f, 180.f, 390.f));})[Picker]];
	BodyContent->AddSlot().AutoHeight().Padding(0,12,0,0)
	[SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().VAlign(VAlign_Center)
		[SNew(STextBlock).Font(EAnimStudio::Font(12)).ColorAndOpacity(Ink(0xa6afbd)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.Text_Lambda([Chosen]{return FText::FromString(Chosen->IsValid() ? Chosen->PackageName.ToString() : TEXT("Double-click an asset to open it."));})]
		+ SHorizontalBox::Slot().AutoWidth()
		[SNew(SBox).IsEnabled_Lambda([Chosen]{return Chosen->IsValid();})[Button(TEXT("Open"), [Chosen,Activate]{ Activate(*Chosen); }, true, TEXT("Open selected asset"), "folder")]]];
	Popup(TEXT("Animation assets"), BodyContent, 680);
}

void SEAnimStudio::ScreensMenu()
{
	using namespace EAnimStudio;
	using namespace EAnimStudio::Dialogs;
	const TWeakPtr<SEAnimStudio> Weak = SharedThis(this);
	const auto First = MakeShared<FName>();
	const auto Rows = SNew(SScrollBox);
	const auto Filter = [Weak,Rows,First](const FText& Input)
	{
		const auto Studio = Weak.Pin();
		if (!Studio) return;
		Rows->ClearChildren();
		Rows->ScrollToStart();
		*First = NAME_None;
		TArray<FString> Terms;
		Input.ToString().ParseIntoArrayWS(Terms);
		FString PreviousGroup;
		for (const FName Screen : Screens())
		{
			const FBrief& Info = Brief(Screen);
			const FString Name = Title(Screen).ToString();
			const FString Detail = SourceLabel(Studio->C->Root, Screen);
			const FString Keywords = Name + TEXT(" ") + Detail + TEXT(" ") + Info.Type + TEXT(" ") + Info.Group + TEXT(" ") + Screen.ToString();
			if (Terms.ContainsByPredicate([&](const FString& Term){ return !Keywords.Contains(Term); })) continue;
			if (First->IsNone()) *First = Screen;
			if (PreviousGroup != Info.Group)
			{
				PreviousGroup = Info.Group;
				Rows->AddSlot().Padding(0,16,0,6)[Label(PreviousGroup.ToUpper(), 10.5f, 0x8792a2, true)];
			}
			const bool bActive = Studio->C->Screen == Screen;
			const uint32 Color = bActive ? 0x53dec1 : 0xcad0da;
			Rows->AddSlot()
			[SNew(SButton).ButtonStyle(EAnimStudio::ButtonStyle(bActive ? 2 : 0)).ContentPadding(FMargin(8,7))
				.OnClicked_Lambda([Weak,Screen]
				{
					if (auto Active = Weak.Pin()) Active->Navigate(Screen);
					return FReply::Handled();
				})
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon(Screen, Color)]
					+ SHorizontalBox::Slot().FillWidth(1.15f).VAlign(VAlign_Center)[Label(Name, 12.5f, Color)]
					+ SHorizontalBox::Slot().VAlign(VAlign_Center).HAlign(HAlign_Right)[Label(Detail, 11.5f, 0xa6afbd)]]];
		}
		if (First->IsNone()) Rows->AddSlot().Padding(0,15)[Label(TEXT("No matching screen."), 13, 0xc3ccd7)];
	};
	Filter(FText::GetEmpty());
	const auto Search = SNew(SSearchBox)
		.HintText(FText::FromString(TEXT("Find a screen, asset or phase…")))
		.OnTextChanged_Lambda(Filter)
		.OnTextCommitted_Lambda([Weak,First](const FText&, ETextCommit::Type Method)
		{
			if (Method == ETextCommit::OnEnter && !First->IsNone())
				if (auto Active = Weak.Pin()) Active->Navigate(*First);
		});
	Popup(TEXT("Editor screens"), SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Search]
		+ SVerticalBox::Slot().AutoHeight()
		[SNew(SBox).MaxDesiredHeight_Lambda([this]{return FOptionalSize(FMath::Max(110.f,Height*.9f-110));})[Rows]], 500);
	FSlateApplication::Get().SetKeyboardFocus(Search, EFocusCause::SetDirectly);
}


int32 SEAnimStudio::GuidePhase() const
{
	return EAnimStudio::Dialogs::Brief(C->Screen).Phase;
}

void SEAnimStudio::Checklist()
{
	using namespace EAnimStudio;
	using namespace EAnimStudio::Dialogs;
	const auto& Info = Brief(C->Screen);
	const FString Phase = FString::Printf(TEXT("P%02d"), Info.Phase);
	const auto Rows = SNew(SVerticalBox);
	Rows->AddSlot().AutoHeight()[Label(Title(C->Screen).ToString(), 17, 0xe2e5e9, true)];
	Rows->AddSlot().AutoHeight().Padding(0,8,0,14)[Paragraph(Info.Help)];
	const auto Check = [&](bool bOK, const FString& Description)
	{
		const uint32 Color = bOK ? 0x53dec1 : 0xffbe66;
		Rows->AddSlot().AutoHeight().Padding(0,1)
			[Box(0x1b1e23,SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Icon(bOK?"check":"info",Color)]
				+ SHorizontalBox::Slot().FillWidth(1)[Paragraph(Description)],FMargin(10,7))];
	};
	const bool bLinked = SupportsScreen(C->Root,C->Screen);
	Check(bLinked, bLinked ? SourceLabel(C->Root,C->Screen) : FString(TEXT("Open a compatible asset for ")) + Info.Type);
	if (C->Root && C->Screen!="settings")
	{
		Check(C->bValid,C->Root->GetName() + (C->bValid ? TEXT(" compiled successfully") : TEXT(" needs review")));
		bool bUnsaved = false;
		for (const auto& Item : Documents)
		{
			const UPackage* Package = Item.Key->GetOutermost();
			bUnsaved |= Package == GetTransientPackage() || Package->IsDirty() || Package->HasAnyPackageFlags(PKG_NewlyCreated);
		}
		Check(!bUnsaved,bUnsaved ? TEXT("Review unsaved changes in the document") : TEXT("No unsaved changes in the document"));
	}
	const auto Actions = SNew(SWrapBox).UseAllottedSize(true);
	if (!bLinked) Actions->AddSlot()[Button(TEXT("Open asset"),[this]{ClosePopup(); Pick();},true,TEXT("Choose a compatible asset"),"folder")];
	Actions->AddSlot()[Button(TEXT("Validation"),[this]{ClosePopup(); Navigate("valid");},bLinked,TEXT("Review asset checks"),"valid")];
	Actions->AddSlot()[Button(TEXT("Slate guide"),[this]{ClosePopup(); Guide();},false,TEXT("Review authoring shortcuts"),"guide")];
	// The optional development plan lives outside the plugin. The native checklist
	// and asset checks are also available in projects without the plan.
	FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Documents/ExtendedAnimationImplementationPlan.html"));
	if (FPaths::FileExists(Path))
	{
		FPaths::NormalizeFilename(Path);
		Path.ReplaceInline(TEXT("%"),TEXT("%25"));
		Path.ReplaceInline(TEXT("#"),TEXT("%23"));
		Path.ReplaceInline(TEXT(" "),TEXT("%20"));
		const FString Link = (Path.StartsWith(TEXT("/")) ? TEXT("file://") : TEXT("file:///")) + Path + TEXT("#") + Phase;
		Actions->AddSlot()[Button(Phase + TEXT(" plan"),[Link]{FPlatformProcess::LaunchURL(*Link,nullptr,nullptr);},false,TEXT("Open the project plan in your browser"),"right")];
	}
	Rows->AddSlot().AutoHeight().Padding(0,16,0,0)[Actions];
	Popup(Phase + TEXT(" · Checklist"),Rows,510.f);
}

void SEAnimStudio::Guide()
{
	using namespace EAnimStudio;
	using namespace EAnimStudio::Dialogs;
	const auto Screen = C->Screen;
	const auto& Info = Brief(Screen);
	const auto Name = Title(Screen).ToString();
	const auto Rows = SNew(SVerticalBox);
	const auto Heading = [&](const FString& Text)
	{
		Rows->AddSlot().AutoHeight().Padding(0,16,0,6)[Label(Text,10.5f,0x8792a2,true)];
	};
	const auto Result = SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Ink(0x53dec1)).AutoWrapText(true);
	const auto Export = [Result]
	{
		FString Document(TEXT("# Extended Animation\n\nOpen Window → Extended Animation. Ctrl K finds a screen and Ctrl O opens the asset picker.\n"));
		for (const FName Id : Screens())
		{
			const auto& Item = Brief(Id);
			Document += FString::Printf(TEXT("\n## %s\n\n%s · %s · P%02d\n\n%s\n"), *Title(Id).ToString(), Item.Group, Item.Type, Item.Phase, Item.Help);
		}
		const FString Directory = FPaths::ProjectSavedDir() / TEXT("ExtendedAnimation");
		const FString Path = Directory / (TEXT("StudioGuide-") + FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT(".md"));
		const bool bSaved = IFileManager::Get().MakeDirectory(*Directory, true)
			&& FFileHelper::SaveStringToFile(Document, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Result->SetText(FText::FromString(bSaved ? TEXT("Saved ") + FPaths::ConvertRelativePathToFull(Path) : FString(TEXT("Could not save the guide."))));
	};
	Rows->AddSlot().AutoHeight()[Label(TEXT("SLATE REFERENCE  ·  ") + SourceLabel(C->Root, Screen),10.5f,0x8792a2,true)];
	Rows->AddSlot().AutoHeight().Padding(0,5,0,8)[Label(Name,18,0xe2e5e9,true)];
	Rows->AddSlot().AutoHeight()[Paragraph(Info.Help)];
	Rows->AddSlot().AutoHeight().Padding(0,12,0,0)
	[SNew(SWrapBox).UseAllottedSize(true)
		+ SWrapBox::Slot()[Button(TEXT("Export all 20 Slate briefs"), Export, false, TEXT("Save a Markdown guide to Saved/ExtendedAnimation"), "download")]
		+ SWrapBox::Slot()[Button(TEXT("Browse screens"), [this]{ ScreensMenu(); }, false, TEXT("Browse all screens"), "grid")]];
	Rows->AddSlot().AutoHeight().Padding(0,0,0,14)[Result];
	Rows->AddSlot().AutoHeight()
	[Box(0x1b1e23, SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,12)[Label(TEXT("SDockTab · SEAnimStudio"), 12.5f, 0x53dec1, true)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,0,0,3)[Tile(TEXT("Commands"), 0x373e49)]
		+ SVerticalBox::Slot().AutoHeight()
		[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(.20f)[Tile(TEXT("Screens"), 0x303640)]
			+ SHorizontalBox::Slot().FillWidth(.56f).Padding(3,0)
			[SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(73)[Tile(Name, 0x2c4d49)]]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)[Tile(TEXT("Shared time lanes"), 0x39364b)]]
			+ SHorizontalBox::Slot().FillWidth(.24f)[Tile(TEXT("Details"), 0x303640)]] , FMargin(10))];
	Heading(TEXT("WIDGET MAP"));
	const auto MapRow = [&](const TCHAR* Key, const TCHAR* Value)
	{
		Rows->AddSlot().AutoHeight().Padding(0,0,0,1)
			[Box(0x1b1e23, SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(.32f)[Label(Key, 12, 0xa6afbd)]
				+ SHorizontalBox::Slot().FillWidth(.68f)[Label(Value, 12)], FMargin(9,7))];
	};
	MapRow(TEXT("Host"), TEXT("FGlobalTabmanager · SDockTab"));
	MapRow(TEXT("Selection"), TEXT("FStudioContext · stable record IDs"));
	if (Screen == "graph") MapRow(TEXT("Graph"), TEXT("SStateBoard · FEAnimRule"));
	MapRow(TEXT("Time"), TEXT("STrackBoard · FEAnimPreview"));
	MapRow(TEXT("Edits"), TEXT("FScopedTransaction · FEditorUndoClient"));
	Heading(TEXT("AUTHORING SHORTCUTS"));
	Rows->AddSlot().AutoHeight()[Paragraph(TEXT("Ctrl K finds a screen. Ctrl O opens the asset picker. Ctrl D duplicates a selection. Delete removes a record. Ctrl Z and Ctrl Y undo and redo. Ctrl S saves changes. Ctrl Shift S saves a copy."))];
	Rows->AddSlot().AutoHeight().Padding(0,10,0,0)[Paragraph(TEXT("Ctrl Enter recompiles the active document. Space plays or pauses. Home returns to the start and End seeks to the last frame. Esc closes this guide."))];
	Heading(TEXT("DATA AND EDIT BOUNDARIES"));
	Rows->AddSlot().AutoHeight()[Paragraph(TEXT("The inspector edits the selected Unreal asset. A program can reference a rig, motion bank and quality profile. Save reviews changed packages. Restore returns the active asset to its last saved or opened version."))];
	Heading(TEXT("LIVE PREVIEW"));
	Rows->AddSlot().AutoHeight()[Paragraph(TEXT("Pin a compatible Play In Editor instance to inspect its live playback. The pinned clock is read-only. Return to local playback to scrub or edit timeline markers."))];
	Heading(TEXT("REFERENCES"));
	const auto Reference = [&](const TCHAR* File, const TCHAR* Caption)
	{
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Documents") / File);
		if (FPaths::FileExists(Path))
			Rows->AddSlot().AutoHeight().HAlign(HAlign_Left)[Button(Caption, [Path]{ FPlatformProcess::LaunchFileInDefaultExternalApplication(*Path); }, false, Path, "right")];
	};
	Reference(TEXT("NpcAnimationStateMachine.html"), TEXT("Screen map and shared editing rules"));
	Reference(TEXT("ExtendedAnimationImplementationPlan.html"), TEXT("Extended Animation implementation plan"));
	Popup(TEXT("Slate guide"), Rows, 530);
}
