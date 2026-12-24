// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"

#include "Studio/EAnimStudioNative.h"
#include "Studio/EAnimStudioEdit.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SEditableText.h"
#include "Studio/EAnimStudioMotion.h"
#include "Studio/EAnimStudioTools.h"
#include "Studio/EAnimStudioRecords.h"
#include "Widgets/Layout/SBorder.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Input/SButton.h"
#include "Rendering/DrawElements.h"
#include "Widgets/SLeafWidget.h"

namespace EAnimStudio
{
	// The camera also moves through native viewport navigation, so project
	// each world direction through the last rendered orientation.
	class SStudioAxes final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SStudioAxes) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&,TSharedRef<FEAnimPreview> Source)
		{
			Preview=Source;
			SetVisibility(EVisibility::HitTestInvisible);
			ForceVolatile(true);
		}
		FVector2D ComputeDesiredSize(float) const override { return FVector2D(64,64); }
		int32 OnPaint(const FPaintArgs&,const FGeometry& Geo,const FSlateRect&,FSlateWindowElementList& Out,
			int32 Base,const FWidgetStyle&,bool) const override
		{
			const FVector2f Origin(31,34);
			auto Axis=[&](FVector Direction,const TCHAR* Name,uint32 RGB)
			{
				const FVector Local=Preview->ViewRotation.UnrotateVector(Direction);
				const FVector2f D(float(Local.Y),float(-Local.Z));
				const float Length=Direction.Z>0 ? 21.f : 18.f;
				const FVector2f Offset=D*(Length/FMath::Max(.4f,D.Size()));
				const auto Tint=Ink(RGB);
				FSlateDrawElement::MakeLines(Out,Base,Geo.ToPaintGeometry(),TArray<FVector2f>{Origin,Origin+Offset},
					ESlateDrawEffect::None,Tint,true,1.6f);
				const FVector2f Text=Origin+Offset*1.25f-FVector2f(3,6);
				FSlateDrawElement::MakeText(Out,Base+1,Geo.ToPaintGeometry(FVector2f(10,12),FSlateLayoutTransform(Text)),
					FString(Name),Motion::NumberFont(10,false),ESlateDrawEffect::None,Tint);
			};
			Axis(FVector::ForwardVector,TEXT("X"),0xff8887);
			Axis(FVector::RightVector,TEXT("Y"),0x7fe4a7);
			Axis(FVector::UpVector,TEXT("Z"),0x7ebaff);
			return Base+1;
		}
	private:
		TSharedPtr<FEAnimPreview> Preview;
	};
}

TSharedRef<SWidget> EAnimStudio::SplitPreview(TSharedRef<FStudioContext> C,TSharedRef<SWidget> View,TSharedRef<SWidget> Panel)
{
	const FName Id=C->Screen;
	const float Share=C->Splits.FindRef(Id,C->DefaultPreviewShare);
	static const auto Divider = FSplitterStyle()
		.SetHandleNormalBrush(FSlateRoundedBoxBrush(Ink(0x0d0f12),0.f))
		.SetHandleHighlightBrush(FSlateRoundedBoxBrush(Ink(0x254642),0.f));
	return SNew(SSplitter).Style(&Divider).PhysicalSplitterHandleSize(3).HitDetectionSplitterHandleSize(7)
		+ SSplitter::Slot().Value(Share).MinSize(115)
			.OnSlotResized_Lambda([C,Id](float Size){ C->Splits.Add(Id,Size); })[View]
		+ SSplitter::Slot().Value(1-Share).MinSize(220)[Panel];
}

namespace EAnimStudio
{
	// Visit each input with a key that survives a rebuild: its kind, the label before it and a running number.
	static bool EachField(const TSharedRef<SWidget>& Widget,FString& Caption,TMap<FString,int32>& Seen,
		TFunctionRef<bool(const TSharedRef<SWidget>&,const FString&)> Visit)
	{
		if (!Widget->GetVisibility().IsVisible()) return false;
		const FString Type = Widget->GetTypeAsString();
		if (Type == TEXT("STextBlock"))
		{
			const FString Text = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
			if (!Text.IsEmpty()) Caption = Text;
			return false;
		}
		for (const TCHAR* Kind : {TEXT("SEditableText"),TEXT("SSpinBox"),TEXT("SSlider"),TEXT("SCheckBox"),TEXT("SButton")})
			if (Type.StartsWith(Kind))
			{
				const FString Key = Type + TEXT("|") + Caption;
				return Visit(Widget,Key + TEXT("|") + FString::FromInt(Seen.FindOrAdd(Key)++));
			}
		auto* Children = Widget->GetChildren();
		for (int32 I=0; Children && I<Children->Num(); ++I)
			if (EachField(Children->GetChildAt(I),Caption,Seen,Visit)) return true;
		return false;
	}

	static bool FindRow(const TSharedRef<SWidget>& Widget,TArray<TSharedRef<SScrollBox>>& Scrolls,TSharedPtr<SWidget>& Row)
	{
		if (Widget->GetTag() == "EAnim.SelectedRow") { Row = Widget; return true; }
		const bool bScroll = Widget->GetTypeAsString() == TEXT("SScrollBox");
		if (bScroll) Scrolls.Add(StaticCastSharedRef<SScrollBox>(Widget));
		auto* Children = Widget->GetChildren();
		for (int32 I=0; Children && I<Children->Num(); ++I)
			if (FindRow(Children->GetChildAt(I),Scrolls,Row)) return true;
		if (bScroll) Scrolls.Pop();
		return false;
	}
}

// Replacing a widget under a pressed button, an open menu or a half-typed value loses that input.
bool SEAnimStudio::HoldsInput()
{
	auto& Slate = FSlateApplication::Get();
	if (!Slate.GetPressedMouseButtons().IsEmpty() || Slate.AnyMenusVisible()) return true;
	if (bEntered) return false;
	const auto Focus = Canvas->HasFocusedDescendants() ? Slate.GetKeyboardFocusedWidget() : nullptr;
	const bool bText = Focus && Focus->GetTypeAsString() == TEXT("SEditableText");
	const FString Text = bText ? StaticCastSharedPtr<SEditableText>(Focus)->GetText().ToString() : FString();
	if (EditedField.Pin() != Focus) { EditedField = Focus; EditedText = Text; }
	return bText && Text != EditedText;
}

// Committing a field with Enter clears Slate's focus. Take it back so the shortcuts keep working.
void SEAnimStudio::KeepFocus()
{
	auto& Slate = FSlateApplication::Get();
	const auto Focus = Slate.GetKeyboardFocusedWidget();
	if (bHadFocus && !Focus && !Slate.AnyMenusVisible()) Slate.SetKeyboardFocus(SharedThis(this),EFocusCause::SetDirectly);
	bHadFocus = HasKeyboardFocus() || HasFocusedDescendants();
}

void SEAnimStudio::RevealSelection()
{
	TArray<TSharedRef<SScrollBox>> Scrolls;
	TSharedPtr<SWidget> Row;
	if (!EAnimStudio::FindRow(Canvas.ToSharedRef(),Scrolls,Row) || Scrolls.IsEmpty()) return;
	for (const auto& Scroll : Scrolls) Scroll->ScrollDescendantIntoView(Row,false);
	// Remember where this ended up, as only a scroll by hand is stored otherwise.
	RevealedRows = Scrolls[0];
	RevealFrames = 3;
}

void SEAnimStudio::RenderScreen()
{
	using namespace EAnimStudio;
	bRedraw = false;
	// The next field can already have the keyboard when an edit rebuilds the screen.
	// A button keeps it only when Tab put it there. After a click, Space should play and not press again.
	FString Field;
	const auto Focused = FSlateApplication::Get().GetKeyboardFocusedWidget();
	const auto Cause = Focused ? Focused->HasUserFocus(FSlateApplication::Get().GetUserIndexForKeyboard()) : TOptional<EFocusCause>();
	const bool bTabbed = Cause.IsSet() && Cause.GetValue() == EFocusCause::Navigation;
	if (!bEntered && Canvas->HasFocusedDescendants())
	{
		FString Caption;
		TMap<FString,int32> Seen;
		EachField(Canvas.ToSharedRef(),Caption,Seen,[&Field,bTabbed](const auto& Widget,const FString& Key)
		{
			if (!Widget->HasKeyboardFocus() && !Widget->HasFocusedDescendants()) return false;
			if (bTabbed || !Key.StartsWith(TEXT("SButton"))) Field = Key;
			return true;
		});
	}
	const float Scroll = Rail ? Rail->GetScrollOffset() : 0;
	const bool Small = Height <= 765;
	const float NavWidth = Width < 1180 ? 50 : Width <= 1350 ? 174 : Width >= 1600 ? 218 : 193;
	auto Main = SNew(SHorizontalBox);
	if (Width > 820)
	{
		Main->AddSlot().AutoWidth().Padding(0,0,3,0)[SNew(SBox).Tag("EAnimStudio.Navigation").WidthOverride(NavWidth)[Navigation()]];
		Rail->SetScrollOffset(Scroll);
	}
	// CSS calculates the percentage before deducting the separator.
	// Slate allocates proportions from the remaining usable space.
	C->DetailsWidth = Width <= 970 ? 220 : Width < 1180 ? 241 : Width <= 1350 ? 254 : Width >= 1600 ? 315 : 282;
	const float Available = Width-(Width>820 ? NavWidth+3 : 0)-(Width>=575 ? C->DetailsWidth+3 : 0);
	const float Fraction = Width>=1600 ? .36f : Width<=970 ? .33f : .34f;
	C->DefaultPreviewShare = Available>6 ? Fraction*Available/(Available-3) : Fraction;
	Main->AddSlot().FillWidth(1)[Body()];
	Canvas->SetContent(Box(0x0d0f12,SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Tag("EAnimStudio.Header").HeightOverride(Small?39:47)[Header()]]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,1)[SNew(SBox).Tag("EAnimStudio.Toolbar").HeightOverride(Small?38:43)[Toolbar()]]
		+ SVerticalBox::Slot().FillHeight(1)[Main]
		+ SVerticalBox::Slot().AutoHeight().Padding(0,1,0,0)[SNew(SBox).Tag("EAnimStudio.Footer").HeightOverride(Small?24:26)[Footer()]]));
	if (bReveal) RevealSelection();
	if (!Field.IsEmpty() || bNameNext)
	{
		Canvas->SlatePrepass(FSlateApplication::Get().GetApplicationScale());
		FString Caption;
		TMap<FString,int32> Seen;
		EachField(Canvas.ToSharedRef(),Caption,Seen,[this,&Caption,&Field,bTabbed](const auto& Widget,const FString& Key)
		{
			const bool bName = bNameNext && Key.StartsWith(TEXT("SEditableText")) &&
				(Caption == TEXT("Name") || Caption == TEXT("Slot ID") || Caption == TEXT("Rule ID"));
			if (bNameNext ? !bName : Key != Field) return false;
			FSlateApplication::Get().SetKeyboardFocus(Widget,bTabbed && !bNameNext ? EFocusCause::Navigation : EFocusCause::SetDirectly);
			return true;
		});
	}
	bReveal = bNameNext = bEntered = false;
}

TSharedRef<SWidget> SEAnimStudio::Body()
{
	using namespace EAnimStudio;
	const FName Id = C->Screen;
	C->TimelineHeight = Height <= 420 ? 0 : Height <= 765 ? 180 : FMath::Clamp(Height*.26f,207.f,284.f);
	if (Id == "profile") return Profile();
	if ((!bSolo && Id == "net") || Id == "crowd" || Id == "replay" || Id == "render" || Id == "valid" || Id == "settings") return Tools(C);
	const bool WithTimeline = Id != "rig" && Id != "parts";
	auto Work = SNew(SVerticalBox).Tag("EAnimStudio.Workspace");
	if (bSolo) Work->AddSlot().FillHeight(1)[PreviewPanel()];
	else
	{
		auto Panel = Id == "graph" ? Graph(C) : Records(C);
		if (Id == "rules" || Width < 730) Work->AddSlot().FillHeight(1)[Panel];
		else Work->AddSlot().FillHeight(1)[SplitPreview(C,PreviewPanel(),Panel)];
	}
	if (WithTimeline && Height > 420)
		Work->AddSlot().AutoHeight().Padding(0,3,0,0)[SNew(SBox).Tag("EAnimStudio.Timeline").HeightOverride(C->TimelineHeight)[Timeline(C)]];
	auto Workspace = SNew(SHorizontalBox) + SHorizontalBox::Slot().FillWidth(1)[Work];
	if (Id == "net" && bSolo) return Work;
	if (Width >= 575) Workspace->AddSlot().AutoWidth().Padding(3,0,0,0)[SNew(SBox).Tag("EAnimStudio.Details").WidthOverride(C->DetailsWidth)[Inspector()]];
	return Workspace;
}

TSharedRef<SWidget> SEAnimStudio::PreviewPanel()
{
	using namespace EAnimStudio;
	auto P = C->Preview;
	if (!Viewport) Viewport = EAnimEditor::MakeViewport(P);
	// The prototype marks an active view option without turning it into a primary action.
	const auto Toggle = [](const FString& Text,TFunction<void()> Action,bool bOn,const FString& Tip,FName Glyph = NAME_None) -> TSharedRef<SWidget>
	{
		if (!bOn) return Button(Text,MoveTemp(Action),false,Tip,Glyph);
		auto Row = SNew(SHorizontalBox);
		if (!Glyph.IsNone()) Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Icon(Glyph,0x53dec1)];
		if (!Text.IsEmpty()) Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(Glyph.IsNone()?0:7,0,0,0)[Label(Text,12.f,0x53dec1)];
		return SNew(SBox).MinDesiredHeight(28)[SNew(SButton).ButtonStyle(ButtonStyle(2)).ContentPadding(FMargin(Text.IsEmpty()?6:9,2))
			.VAlign(VAlign_Center).HAlign(HAlign_Center).ToolTipText(FText::FromString(Tip))
			.OnClicked_Lambda([Action=MoveTemp(Action)]{ Action(); return FReply::Handled(); })[Row]];
	};
	auto Actions = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth()[Toggle(TEXT(""),[P,this](){ P->bShowBones = !P->bShowBones; ++P->Serial; bRedraw = true; },P->bShowBones,
			P->bInspectBodies ? TEXT("Skeleton, collision bodies and pivots   B") : TEXT("Skeleton   B"),"bone")]
		+ SHorizontalBox::Slot().AutoWidth()[Toggle(TEXT(""),[this](){ bSolo = !bSolo; bRedraw = true; },bSolo,bSolo ? TEXT("Restore the workspace   F") : TEXT("Expand preview   F"),"fit")];
	if (C->Screen=="physics" && P->Program && !P->Program->Bodies.IsEmpty() && !P->Pinned.IsSet())
	{
		Actions->InsertSlot(0).AutoWidth()[Toggle(TEXT("Impact sequence"),[Context=C]()
		{
			Context->Preview->EndFall();
			Context->bSequence = !Context->bSequence;
			Context->UpdateImpact();
		},P->HasImpactSequence(),TEXT("Scrub a measured Chaos impact from the rest pose, or turn it off to work with program poses."))];
	}
	if ((C->Screen=="rig" || C->Screen=="parts") && P->Bank)
	{
		Actions->InsertSlot(0).AutoWidth()[Toggle(TEXT("Bind pose"), [P,this]()
		{
			if (P->Pinned.IsSet()) return;
			P->bPlaying=false;
			P->bBindPose=!P->bBindPose;
			P->Evaluate();
			++P->CameraRequest;
			bRedraw=true;
		},P->bBindPose,TEXT("Switch between the reference pose and the current frame"))];
	}
	if (C->Screen=="cloth" && P->Program && !P->ActiveGarment.IsNone() && !P->Pinned.IsSet())
	{
		Actions->InsertSlot(0).AutoWidth()[Toggle(TEXT("Solo cloth"),[P,this]()
		{
			P->bSoloCloth=!P->bSoloCloth;
			const bool bResume=P->bPlaying;
			P->Scrub(P->Seconds);
			P->bPlaying=bResume;
			++P->CameraRequest;
			bRedraw=true;
		},P->bSoloCloth,TEXT("Use a stationary rig or the full program to drive the garment."))];
	}
	if (C->Screen=="face" && P->Program && P->Player.GetFace() && !P->Pinned.IsSet())
	{
		Actions->InsertSlot(0).AutoWidth()[Toggle(TEXT("Solo face"),[P,this]()
		{
			P->bSoloFace=!P->bSoloFace;
			bRedraw=true;
			P->Evaluate();
			++P->CameraRequest;
		},P->bSoloFace,TEXT("Apply the current face channels to the reference pose or show full motion"))];
	}
	if (C->Screen=="mask" && P->Bank)
	{
		Actions->InsertSlot(0).AutoWidth()[Toggle(TEXT("Weights"),[P,this]()
		{
			P->bShadeMask=!P->bShadeMask;
			++P->Serial;
			bRedraw=true;
		},P->bShadeMask,TEXT("Show skin-weighted joint contributions on the animated mesh"),"mask")];
	}
	auto Camera = [P](float Offset)
	{
		P->CameraYaw = Offset == 0 ? -148 : P->CameraYaw + Offset;
		++P->CameraRequest;
	};
	static const FSlateRoundedBoxBrush Badge(FLinearColor::FromSRGBColor(FColor(20,25,30,217)),4.f,
		FLinearColor(1.f,1.f,1.f,.102f),1.f);
	static const FSlateRoundedBoxBrush Light(FLinearColor::White,3.f);
	auto Orbit=[Camera](FName Glyph,const TCHAR* Tip,float Offset) -> TSharedRef<SWidget>
	{
		return SNew(SBox).WidthOverride(28).HeightOverride(22)[SNew(SButton).ButtonStyle(ButtonStyle(0))
			.HAlign(HAlign_Center).VAlign(VAlign_Center).ContentPadding(0)
			.ToolTipText(FText::FromString(Tip))
			.OnClicked_Lambda([Camera,Offset](){ Camera(Offset); return FReply::Handled(); })
			[Icon(Glyph,0xcad0da,16)]];
	};
	const UEAnimPart* Part = C->Part;
	if (!Part && C->Bank && !C->Bank->Parts.IsEmpty()) Part=C->Bank->Parts[0].Part.Get();
	const FString RigName = P->bShowRoles && P->Participants.Num() == 2 ? TEXT("Two roles") :
		C->Rig ? C->Rig->GetName() : TEXT("No rig");
	auto Stage = SNew(SOverlay).Tag("EAnimStudio.Viewport")
		+ SOverlay::Slot()[Viewport.ToSharedRef()]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom)[SNew(SStudioAxes,P)]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(9,10)
		[SNew(SBorder).BorderImage(&Badge).Padding(FMargin(9,5))
			[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)
				[SNew(SBox).WidthOverride(6).HeightOverride(6)[SNew(SBorder).Padding(0).BorderImage(&Light)
					.BorderBackgroundColor(Ink(C->bValid ? 0x53dec1 : 0xffbe66))]]
			+ SHorizontalBox::Slot().AutoWidth()
				[Label(RigName + (Part ? FString::Printf(TEXT("  /  LOD %d"),Part->LOD) : FString()),11,0xd8dfe7)]]]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(10,0,10,11)
		[SNew(SBorder).BorderImage(&Badge).Padding(FMargin(9,5))[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Orbit("undo",TEXT("Rotate left"),-20)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(5,0)[Orbit("redo",TEXT("Rotate right"),20)]
			+ SHorizontalBox::Slot().AutoWidth()[Orbit("fit",TEXT("Reset view"),0)]]];
	if (!P->Rig)
		Stage->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)[Button(TEXT("Open asset"),C->Pick,true,TEXT("Choose a program, bank or rig"),"folder")];
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[PanelTitle("eye",TEXT("Preview"),Actions)]
		+ SVerticalBox::Slot().FillHeight(1)[Stage];
}
