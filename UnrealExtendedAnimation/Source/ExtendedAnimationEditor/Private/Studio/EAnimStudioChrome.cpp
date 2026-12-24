// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"

#include "Studio/EAnimStudioNative.h"
#include "Studio/EAnimStudioEdit.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"

namespace EAnimStudio
{
	static TSharedRef<SWidget> Separator()
	{
		return SNew(SBox).WidthOverride(1).HeightOverride(19)[Box(0x3d4148,SNullWidget::NullWidget)];
	}

	static void Pack(const TSharedRef<SHorizontalBox>& Bar,TSharedRef<SWidget> Item,float Side = 0)
	{
		Bar->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(Side,0)[Item];
	}

	static TSharedRef<SWidget> Command(TSharedRef<SWidget> Content,TFunction<void()> Action,const FString& Tip,int32 Style = 0)
	{
		return SNew(SBox).HeightOverride(Style==3 ? 29 : 28)[SNew(SButton).ButtonStyle(ButtonStyle(Style))
			.ContentPadding(FMargin(9,0)).VAlign(VAlign_Center).ToolTipText(FText::FromString(Tip))
			.OnClicked_Lambda([Action=MoveTemp(Action)](){ Action(); return FReply::Handled(); })[Content]];
	}
}

TSharedRef<SWidget> SEAnimStudio::Header()
{
	using namespace EAnimStudio;
	auto Bar = SNew(SHorizontalBox);
	Pack(Bar,Icon("brand",0x59e0c5,27));
	if (Width > 970)
	{
		auto Brand=Font(16,true);
		Brand.LetterSpacing=-22;
		Bar->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(10,0,-7,1)
			[SNew(STextBlock).RenderTransformPivot(FVector2D::ZeroVector)
				.RenderTransform(FSlateRenderTransform(FScale2f(.954f,1.f))).Text(FText::FromString(TEXT("Extended Animation"))).Font(Brand).ColorAndOpacity(Ink(0xf9fafb))];
	}
	if (Width > 640) Pack(Bar,Separator(),20);
	auto Path = SNew(SHorizontalBox);
	Pack(Path,Icon("folder",0xe2e5e9));
	Path->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(7,0)
	[
		SNew(STextBlock).Font(Font(12.f)).ColorAndOpacity(Ink(0xd1d7e0)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
		.Text_Lambda([this]()
		{
			if (C->Screen=="settings") return FText::FromString(TEXT("Project defaults"));
			if (!C->Root) return FText::FromString(TEXT("Open or create an asset"));
			const FString AssetName=C->Root->GetName();
			const auto* Package=C->Root->GetOutermost();
			const bool bDraft=Package==GetTransientPackage() || Package->IsDirty() || Package->HasAnyPackageFlags(PKG_NewlyCreated);
			FString Text=AssetName;
			if (Width>1040)
			{
				FString Library=AssetName;
				if (C->Program) Library.RemoveFromStart(TEXT("MP_"));
				if (Width>=1180 && Library!=AssetName) Text=Library + TEXT(" / ") + AssetName;
				Text=(bDraft?TEXT("Draft · "):TEXT("Asset · ")) + Text;
			}
			if (Width>=1180 && C->Asset && C->Asset!=C->Root) Text+=TEXT(" / ") + C->Asset->GetName();
			for (const auto& Item : Documents)
				if (Item.Key->GetOutermost()->IsDirty()) { Text += TEXT(" *"); break; }
			return FText::FromString(Text);
		})
	];
	Pack(Path,Icon("down",0xa6afbd,12));
	Bar->AddSlot().FillWidth(1).HAlign(HAlign_Left).VAlign(VAlign_Center)
		[Command(SNew(SBox).MaxDesiredWidth(FMath::Min(Width*.35f,C->Asset && C->Root != C->Asset ? 380.f : 260.f))[Path],C->Pick,TEXT("Open, create or manage assets   Ctrl O"))];
	auto Menu = SNew(SHorizontalBox);
	Pack(Menu,Icon("grid",0xc3ccd7));
	Pack(Menu,Label(TEXT("Screens"),12.5f,0xe2e5e9),7);
	if (Width > 820) Pack(Menu,Box(0x464b53,Box(0x191b1f,Label(TEXT("Ctrl K"),11,0xb4bdca),FMargin(5,1)),FMargin(1)));
	Pack(Bar,Command(Menu,[this](){ ScreensMenu(); },TEXT("Browse all 20 screens")),7);
	auto Notes = SNew(SHorizontalBox);
	Pack(Notes,Icon("guide",0xe2e5e9));
	if (Width > 600) Notes->AddSlot().AutoWidth().Padding(7,0,0,0)[Label(TEXT("Slate guide"),12.5f,0xe2e5e9)];
	Pack(Bar,Command(Notes,[this](){ Guide(); },TEXT("Authoring guide and shortcuts"),3));
	return Box(0x191b1f,Bar,FMargin(Width>970?15:9,0));
}

TSharedRef<SWidget> SEAnimStudio::Toolbar()
{
	using namespace EAnimStudio;
	auto Bar = SNew(SHorizontalBox);
	const bool Wide = Width > 970;
	Pack(Bar,Button(Wide?TEXT("Save"):TEXT(""),[this](){ Save(); },false,TEXT("Save asset changes   Ctrl S"),"save"));
	auto Undo = Button(TEXT(""),[](){ if (GEditor) GEditor->UndoTransaction(); },false,TEXT("Undo   Ctrl Z"),"undo");
	auto Redo = Button(TEXT(""),[](){ if (GEditor) GEditor->RedoTransaction(); },false,TEXT("Redo   Ctrl Y"),"redo");
	Undo->SetEnabled(TAttribute<bool>::CreateLambda([](){ return GEditor && GEditor->Trans && GEditor->Trans->CanUndo(); }));
	Redo->SetEnabled(TAttribute<bool>::CreateLambda([](){ return GEditor && GEditor->Trans && GEditor->Trans->CanRedo(); }));
	Pack(Bar,Undo,3);
	Pack(Bar,Redo,2);
	Pack(Bar,Separator(),9);
	Pack(Bar,Button(Width>600?TEXT("Compile"):TEXT(""),[this](){ CompileDocument(); },
		false,TEXT("Validate and compile a preview   Ctrl Enter"),C->bValid?"check":"bolt"));
	Pack(Bar,Button(Wide?TEXT("Diff"):TEXT(""),[this](){ Diff(); },false,TEXT("Compare with the last save or open"),"compare"),3);
	if (Wide)
	{
		Pack(Bar,Separator(),9);
		Pack(Bar,Button(TEXT("Validation"),[this](){ Navigate("valid"); },false,TEXT("Check animation assets"),"valid"));
	}
	Bar->AddSlot().FillWidth(1)[SNullWidget::NullWidget];
	if (Width > 1179) Pack(Bar,Label(TEXT("Preview rig"),12,0xa6afbd),5);
	if (Width > 640)
	{
		auto Rig = SNew(SHorizontalBox);
		Pack(Rig,Icon("rig",0xe2e5e9));
		Pack(Rig,SNew(SBox).MaxDesiredWidth(130)[Label(C->Rig?C->Rig->GetName():TEXT("Select rig"),12.5f,0xe2e5e9)],7);
		Pack(Rig,Icon("down",0xa6afbd,12));
		Pack(Bar,Command(Rig,[this]()
		{
			if (!C->Rig) { Pick(); return; }
			auto Options = SNew(SVerticalBox);
			auto Add = [Options](TSharedRef<SWidget> W){ Options->AddSlot().AutoHeight().Padding(2)[W]; };
			Add(Button(TEXT("Edit rig binding"),[this](){ Navigate("rig"); },false,TEXT(""),"rig"));
			Add(Button(TEXT("Parts & materials"),[this](){ Navigate("parts"); },false,TEXT(""),"parts"));
			Add(Button(C->Preview->bCameraLighting ? TEXT("Use standard material lighting") : TEXT("Use camera lighting"),[this]()
			{
				C->Preview->bCameraLighting=!C->Preview->bCameraLighting;
				++C->Preview->Serial;
				ClosePopup();
			},false,TEXT("Camera lighting follows compatible armor. Pinned actors, finish edits and unsupported views keep standard lighting."),"eye"));
			Add(Button(TEXT("Choose another asset"),C->Pick,false,TEXT(""),"folder"));
			Add(Button(TEXT("Pin next compatible PIE instance"),[this](){ ClosePopup(); C->Preview->PinNext(); C->Status = C->Preview->Status; bRedraw = true; },false,TEXT(""),"replay"));
			if (C->Preview->Pinned.IsSet()) Add(Button(TEXT("Return to local preview"),[this](){ ClosePopup(); Refresh(); }));
			Popup(C->Rig->GetName(),Options,320);
		},TEXT("Preview rig, equipment and PIE instances"),3));
		Pack(Bar,Separator(),10);
	}
	const auto Id = C->Screen;
	if (Width>640 && (Id=="graph" || Id=="rules" || Id=="time" || Id=="scene" || Id=="net" || Id=="replay" || Id=="layers" || Id=="mask"))
		Pack(Bar,Button(Width>1179?TEXT("Capture"):TEXT(""),[this]
		{
			C->Record();
			// The result appears on the replay screen.
			if (C->Capture) Navigate("replay");
		},false,TEXT("Record a compatible PIE actor or capture the compiled local preview"),"replay"),2);
	// Seeking and stepping also stop playback, so follow the clock and not the last press.
	for (const bool bPause : {false,true})
	{
		const auto PlayButton = Button(bPause?TEXT("Pause"):TEXT("Play"),C->Play,true,TEXT("Play or pause   Space"),bPause?"pause":"play");
		PlayButton->SetEnabled(CanPlay(Id));
		PlayButton->SetVisibility(TAttribute<EVisibility>::CreateLambda([Doc=C,bPause]
			{ return Doc->Preview->bPlaying == bPause ? EVisibility::Visible : EVisibility::Collapsed; }));
		Pack(Bar,PlayButton);
	}
	return Box(0x22252a,Bar,FMargin(Width>1350?13:8,0));
}

TSharedRef<SWidget> SEAnimStudio::Navigation()
{
	using namespace EAnimStudio;
	const bool Compact = Width < 1180;
	const float RowHeight = Height <= 740 ? 23 : Height <= 820 ? 24 : Height <= 840 ? 27 : Height <= 970 ? (Width>=1600 ? 33.f : 29.5f) : (Width>=1600 ? 34.f : 31.f);
	const float CapHeight = Height <= 740 ? 24.7f : Height <= 820 ? 26.7f : Height <= 840 ? 29.7f : Height <= 970 ? 31.7f : 35.7f;
	const TCHAR* Titles[] = {TEXT("ASSETS"),TEXT("MOTION PROGRAM"),TEXT("INTERACTIONS"),TEXT("SIMULATION"),TEXT("PERFORMANCE & QA")};
	int32 Group = 0;
	Rail = SNew(SScrollBox).ScrollBarThickness(FVector2D(3,3)).ScrollBarVisibility(EVisibility::Collapsed);
	for (FName Id : Screens())
	{
		if (Id=="rig" || Id=="graph" || Id=="ik" || Id=="physics" || Id=="profile")
		{
			if (Compact) Rail->AddSlot().Padding(0,5,0,6)[SNew(SBox).HeightOverride(1)[Box(0x343940,SNullWidget::NullWidget)]];
			else
			{
				FSlateFontInfo Caps = Font(10.5f,true);
				Caps.LetterSpacing = 105;
				Rail->AddSlot()[SNew(SBox).HeightOverride(CapHeight).VAlign(VAlign_Bottom).Padding(9,0,0,6)
					[SNew(STextBlock).RenderTransformPivot(FVector2D::ZeroVector).RenderTransform(FSlateRenderTransform(FScale2f(1.12f,1.f))).Text(FText::FromString(Titles[Group])).Font(Caps).ColorAndOpacity(Ink(0x8792a2))]];
			}
			++Group;
		}
		const bool Current = Id == C->Screen;
		const FText Caption = Title(Id);
		auto Row = SNew(SHorizontalBox);
		Pack(Row,Icon(Id=="rules" ? FName("parts") : Id,Current?0x53dec1:0xa6afbd));
		if (!Compact) Row->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(Width<=1350?8:11,0,0,1)
			[SNew(STextBlock).Font(Font(12.f,Current)).ColorAndOpacity(Ink(Current?0x53dec1:0xcad0da))
				.RenderTransformPivot(FVector2D::ZeroVector).RenderTransform(FSlateRenderTransform(FScale2f(1.045f,1.f))).Text(Caption)];
		Rail->AddSlot()[SNew(SBox).HeightOverride(RowHeight)
			[SNew(SButton).ButtonStyle(ButtonStyle(Current?2:0)).VAlign(VAlign_Center).HAlign(Compact?HAlign_Center:HAlign_Fill)
			.ContentPadding(FMargin(Compact?0:Width<=1350?8:11,0,1,0)).ToolTipText(Caption)
			.OnClicked_Lambda([this,Id](){ Navigate(Id); return FReply::Handled(); })[Row]]];
	}
	return Box(0x1c1f24,Rail.ToSharedRef(),FMargin(Compact?5:9,0));
}

TSharedRef<SWidget> SEAnimStudio::Footer()
{
	using namespace EAnimStudio;
	auto Bar = SNew(SHorizontalBox);
	const uint32 Color = C->bValid ? 0x53dec1 : 0xffbe66;
	auto Validation=SNew(SHorizontalBox);
	Pack(Validation,Icon(C->bValid?"check":"info",Color),4);
	Pack(Validation,Label(C->bValid?TEXT("Ready"):C->Root?TEXT("Review"):TEXT("No asset"),11.5f,Color),4);
	Pack(Bar,SNew(SButton).ButtonStyle(ButtonStyle(0)).ContentPadding(0)
		.ToolTipText(FText::FromString(TEXT("Open validation")))
		.OnClicked_Lambda([this]{Navigate("valid");return FReply::Handled();})[Validation]);
	Pack(Bar,Separator(),20);
	if (Width > 820 && (C->Root || C->Screen=="settings")) Pack(Bar,Label((C->Screen=="settings" ? FString(TEXT("Project defaults")) : C->Root->GetName())+TEXT("   /   "),11.5f,0xa6afbd));
	Pack(Bar,Label(Title(C->Screen).ToString(),11.5f,0xa6afbd));
	Bar->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(20,0)[SNew(STextBlock)
		.Text_Lambda([Doc=C](){ return FText::FromString(Doc->bValid && Doc->Status==TEXT("Compiled") ? FString() : Doc->Status); })
		.ToolTipText_Lambda([Doc=C](){ return FText::FromString(Doc->Status); })
		.Font(Font(11.5f)).OverflowPolicy(ETextOverflowPolicy::Ellipsis).ColorAndOpacity(Ink(0xa6afbd))];
	if (Width > 970)
	{
		const bool bPinned=C->Preview->Pinned.IsSet();
		Pack(Bar,Label(TEXT("●"),12,bPinned?0x53dec1:0xffbe66),3);
		Pack(Bar,Label(bPinned?TEXT("Live · PIE"):TEXT("Slate · Local playback"),11.5f,0xa6afbd));
		Pack(Bar,Separator(),20);
		Pack(Bar,Command(Label(FString::Printf(TEXT("P%02d · Checklist   ›"),GuidePhase()),11.5f,0xa6afbd),[this](){ Checklist(); },TEXT("Review this screen's checklist")));
	}
	return Box(0x1c1f24,Bar,FMargin(12,0));
}
