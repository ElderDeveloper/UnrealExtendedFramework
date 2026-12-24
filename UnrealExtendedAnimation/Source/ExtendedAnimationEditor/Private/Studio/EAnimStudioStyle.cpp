// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioContext.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateImageBrush.h"
#include "Fonts/CompositeFont.h"
#include "Interfaces/IPluginManager.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SScrollBar.h"
#include "Widgets/Layout/SScrollBox.h"

namespace EAnimStudio
{
	FLinearColor Ink(uint32 RGB)
	{
		return FLinearColor::FromSRGBColor(FColor(RGB >> 16, RGB >> 8, RGB, 255));
	}

	FSlateFontInfo Font(float Size, bool bBold)
	{
#if PLATFORM_WINDOWS
		// Use the installed faces on Windows. Font sizes in Slate are points at 96 DPI.
		static const auto Face = [](const TCHAR* Filename) -> TSharedPtr<const FCompositeFont>
		{
			const FString Path = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts") / Filename;
			if (!FPaths::FileExists(Path)) return nullptr;
			return MakeShared<FCompositeFont>("Regular", Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		};
		static const auto Regular = Face(TEXT("segoeui.ttf"));
		static const auto SemiBold = Face(TEXT("seguisb.ttf"));
		if (const auto& Family = bBold ? SemiBold : Regular) return FSlateFontInfo(Family, Size * .75f, "Regular");
#endif
		return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::RoundToInt(Size * .75f));
	}

	TSharedRef<STextBlock> Label(const FString& Text, float Size, uint32 RGB, bool bBold)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size, bBold)).ColorAndOpacity(Ink(RGB))
			.OverflowPolicy(ETextOverflowPolicy::Ellipsis);
	}

	const FSlateBrush* GlyphBrush(FName Name)
	{
		static const FString Path = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedAnimation"))->GetBaseDir() / TEXT("Resources/Studio/Icons");
		static TMap<FName,TSharedPtr<FSlateVectorImageBrush>> Cache;
		if (Name == "rules") Name = "table";
		auto& Brush = Cache.FindOrAdd(Name);
		if (!Brush)
		{
			FString File = Path / (Name.ToString() + TEXT(".svg"));
			if (!FPaths::FileExists(File)) File = Path / TEXT("parts.svg");
			Brush = MakeShared<FSlateVectorImageBrush>(File, FVector2D(16));
		}
		return Brush.Get();
	}

	TSharedRef<SWidget> Icon(FName Name, uint32 RGB, float Size)
	{
		return SNew(SBox).WidthOverride(Size).HeightOverride(Size)[SNew(SImage).Image(GlyphBrush(Name)).ColorAndOpacity(Ink(RGB))];
	}

	TSharedRef<SWidget> Box(uint32 RGB, TSharedRef<SWidget> Child, FMargin Padding)
	{
		return SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush")).Padding(Padding).BorderBackgroundColor(Ink(RGB))[Child];
	}

	// Keep the content width stable as foldouts open. The thin overlay thumb
	// leaves the full field grid available on both short and tall docks.
	TSharedRef<SWidget> ScrollPanel(TSharedRef<SWidget> Body, float Offset, TFunction<void(float)> Save, TWeakPtr<SScrollBox>* OutScroll)
	{
		static const FScrollBarStyle Style = []
		{
			FScrollBarStyle S;
			const FSlateRoundedBoxBrush Clear(FLinearColor::Transparent,0.f);
			S.SetVerticalBackgroundImage(Clear).SetVerticalTopSlotImage(Clear).SetVerticalBottomSlotImage(Clear)
				.SetNormalThumbImage(FSlateRoundedBoxBrush(Ink(0x41464e),3.f,FVector2f(6.f)))
				.SetHoveredThumbImage(FSlateRoundedBoxBrush(Ink(0x606975),3.f,FVector2f(6.f)))
				.SetDraggedThumbImage(FSlateRoundedBoxBrush(Ink(0x8792a2),3.f,FVector2f(6.f)));
			return S;
		}();
		auto Bar = SNew(SScrollBar).Style(&Style).Orientation(Orient_Vertical)
			.Thickness(FVector2D(6,6)).Padding(FMargin(0)).HideWhenNotInUse(true);
		auto Scroller = SNew(SScrollBox).ExternalScrollbar(Bar)
			.OnUserScrolled_Lambda([Save=MoveTemp(Save)](float Value){ if (Save) Save(Value); })
			+ SScrollBox::Slot()[Body];
		if (Offset>0) Scroller->SetScrollOffset(Offset);
		if (OutScroll) *OutScroll = Scroller;
		auto Panel = SNew(SOverlay);
		Panel->AddSlot()[Scroller];
		Panel->AddSlot().HAlign(HAlign_Right).Padding(0,2,1,2)
			[SNew(SBox).Visibility_Lambda([Weak=TWeakPtr<SOverlay>(Panel),Thumb=TWeakPtr<SScrollBar>(Bar)]
			{
				const auto Area=Weak.Pin();
				const auto Handle=Thumb.Pin();
				return (Area && Area->IsHovered()) || (Handle && Handle->HasMouseCapture())
					? EVisibility::Visible : EVisibility::Hidden;
			})[Bar]];
		return Panel;
	}

	TSharedRef<SWidget> ScrollPanel(TSharedRef<SWidget> Body, TSharedRef<FStudioContext> C, const TCHAR* Panel)
	{
		const FName Key(*(C->Screen.ToString() + TEXT(".") + Panel));
		return ScrollPanel(Body,C->InspectorScroll.FindRef(Key),[C,Key](float Offset){ C->InspectorScroll.Add(Key,Offset); });
	}

	const FButtonStyle* ButtonStyle(int32 Variant)
	{
		static const auto Make = [](FLinearColor Base, FLinearColor Hover, FLinearColor Border)
		{
			return FButtonStyle()
				.SetNormal(FSlateRoundedBoxBrush(Base,4.f,Border,1.f))
				.SetHovered(FSlateRoundedBoxBrush(Hover,4.f,Border,1.f))
				.SetPressed(FSlateRoundedBoxBrush(Hover*.8f,4.f,Border,1.f))
				.SetNormalPadding(0).SetPressedPadding(0);
		};
		static const FButtonStyle Styles[] = {
			Make(FLinearColor::Transparent,Ink(0x343940),FLinearColor::Transparent),
			Make(Ink(0x53dec1),Ink(0x78ebd1),FLinearColor::Transparent),
			Make(Ink(0x213d3b),Ink(0x254642),Ink(0x356059)),
			Make(Ink(0x2d3138),Ink(0x383d45),Ink(0x49505b))
		};
		return &Styles[Variant];
	}

	TSharedRef<SWidget> Button(const FString& Text, TFunction<void()> Action, bool bPrimary, const FString& Tip, FName Glyph)
	{
		auto Row = SNew(SHorizontalBox);
		const uint32 Color = bPrimary ? 0x112b28 : 0xcad0da;
		if (!Glyph.IsNone()) Row->AddSlot().AutoWidth().VAlign(VAlign_Center)
			[Icon(Glyph,bPrimary ? Color : Glyph == "check" ? 0x53dec1 : Glyph == "remove" ? 0xf78c90 : Color)];
		if (!Text.IsEmpty()) Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(Glyph.IsNone()?0:7,0,0,0)[Label(Text,12.f,Color,bPrimary)];
		return SNew(SBox).MinDesiredHeight(bPrimary ? 29 : 28)[SNew(SButton).ButtonStyle(ButtonStyle(bPrimary?1:0))
			.ContentPadding(FMargin(Text.IsEmpty()?6:9,2)).VAlign(VAlign_Center).HAlign(HAlign_Center)
			.ToolTipText(FText::FromString(Tip.IsEmpty()?Text:Tip))
			.OnClicked_Lambda([Action=MoveTemp(Action)](){ if (Action) Action(); return FReply::Handled(); })[Row]];
	}

	TSharedRef<SWidget> PanelTitle(FName Glyph, const FString& Text, TSharedPtr<SWidget> Actions)
	{
		auto Row = SNew(SHorizontalBox);
		if (!Glyph.IsNone()) Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon(Glyph)];
		Row->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Label(Text,12.5f,0xe2e5e9,true)];
		if (Actions) Row->AddSlot().AutoWidth().VAlign(VAlign_Center)[Actions.ToSharedRef()];
		return SNew(SBox).HeightOverride(40)[Box(0x101216,Box(0x25282f,Row,FMargin(11,0,11,0)),FMargin(0,0,0,1))];
	}
}
