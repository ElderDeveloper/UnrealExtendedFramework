// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenDataLooks.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetThumbnail.h"
#include "Brushes/SlateImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/FileHelper.h"
#include "Rendering/DrawElements.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window::Looks
{
namespace
{
	const TCHAR* Plain = TEXT("#88cafb");

	FColor Hex(const FString& Text) { return FColor::FromHex(Text); }
	FString Text(FColor Color) { return FString::Printf(TEXT("#%02x%02x%02x"), Color.R, Color.G, Color.B); }

	/** The HTML mixes screen colours, not light. */
	FString Mix(const FString& From, const TCHAR* To, float Share)
	{
		const FColor A = Hex(From), B = Hex(To);
		const auto Part = [Share](uint8 X, uint8 Y) { return uint8(FMath::RoundToInt(X * (1 - Share) + Y * Share)); };
		return Text(FColor(Part(A.R, B.R), Part(A.G, B.G), Part(A.B, B.B)));
	}

	/** Four colours of a landscape. A hint gives one, so any other tone is mixed from its own colour. */
	TArray<FString> Landscape(const FString& Tone)
	{
		static const TMap<FString, TArray<FString>> Known = {
			{TEXT("#ffb978"), {TEXT("#864756"), TEXT("#db674d"), TEXT("#ffd681"), TEXT("#402d4b")}}, {TEXT("#88dcff"), {TEXT("#17417a"), TEXT("#2f98c5"), TEXT("#b7f6fd"), TEXT("#214775")}},
			{TEXT("#cba4ff"), {TEXT("#302e70"), TEXT("#7453ad"), TEXT("#f3bfff"), TEXT("#372950")}}, {TEXT("#ff938a"), {TEXT("#722449"), TEXT("#cc4546"), TEXT("#ffb463"), TEXT("#4c2738")}}};
		if (const auto* Found = Known.Find(Tone)) return *Found;
		return {Mix(Tone, TEXT("#1b1030"), .6f), Mix(Tone, TEXT("#a03050"), .4f), Mix(Tone, TEXT("#ffffff"), .5f), Mix(Tone, TEXT("#101428"), .75f)};
	}

	/** Slate reads vector pictures from files. Each tone is written once, below Saved. */
	const FSlateBrush* Art(const FString& Tone)
	{
		static TMap<FString, TUniquePtr<FSlateBrush>> Brushes;
		auto& Brush = Brushes.FindOrAdd(Tone);
		if (Brush) return Brush.Get();
		const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedSQL/Art") / Tone.Mid(1) + TEXT(".svg"));
		FString Picture;
		if (Plugin && FFileHelper::LoadFileToString(Picture, *(Plugin->GetBaseDir() / TEXT("Resources/Art/landscape.svg"))))
		{
			const auto Colors = Landscape(Tone);
			for (int32 I = 0; I < 4; ++I) Picture.ReplaceInline(*FString::Printf(TEXT("{%c}"), 'a' + I), *Colors[I]);
			FFileHelper::SaveStringToFile(Picture, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
		Brush = MakeUnique<FSlateVectorImageBrush>(File, FVector2f(340, 167));
		return Brush.Get();
	}

	/** .medal: a dark box with a breath of its colour. */
	class SMedal final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMedal) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FString& InIcon, const FString& Color, float InSize)
		{
			Icon = Style::Icon(Style::HasIcon(InIcon) ? InIcon : FString(TEXT("table")), FVector2f(19, 19));
			Tint = Style::Color(Color);
			Size = InSize;
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Size, Size); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Widget, bool) const override
		{
			const float Opacity = Widget.GetColorAndOpacityTint().A;
			const FVector4f Corners(6, 6, 6, 6);
			const auto Whole = Geometry.ToPaintGeometry();
			Style::Paint(Out, Layer++, Whole, Style::Box(Style::Color(TEXT("#202630")), FLinearColor::Transparent, Corners), FLinearColor(1, 1, 1, Opacity));
			TArray<FSlateGradientStop> Stops = {{FVector2D::ZeroVector, Tint.CopyWithNewOpacity(.196f * Opacity)}, {FVector2D(Size, Size), Tint.CopyWithNewOpacity(.04f * Opacity)}};
			FSlateDrawElement::MakeGradient(Out, Layer++, Whole, Stops, Orient_Horizontal, ESlateDrawEffect::None, Corners);
			Style::Paint(Out, Layer++, Whole, Style::Box(FLinearColor::Transparent, Style::Color(TEXT("#ffffff1f")), Corners), FLinearColor(1, 1, 1, Opacity));
			const float Edge = (Size - 19) / 2;
			Style::Paint(Out, Layer, Geometry.ToPaintGeometry(FVector2f(19, 19), FSlateLayoutTransform(FVector2f(Edge, Edge))), Icon, Tint.CopyWithNewOpacity(Opacity));
			return Layer;
		}

	private:
		const FSlateBrush* Icon = nullptr;
		FLinearColor Tint;
		float Size = 29;
	};

	/** The picture at a few widths only, scaled in between. Slate draws a vector picture anew for each size and empties its whole
	 * cache when it is full. While a panel is dragged all icons would turn white for a moment. */
	class SSteady final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SSteady) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const FWidget& Content) { ChildSlot[Content]; }
		virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const override
		{
			const FVector2f Size = Geometry.GetLocalSize();
			const float Wide = FMath::Max(32.f, FMath::CeilToFloat(Size.X / 32) * 32);
			const FVector2f Drawn(Wide, FMath::RoundToFloat(Wide * 167 / 340));
			const FSlateRenderTransform Fit(FScale2f(Size.X / Drawn.X, Size.Y / Drawn.Y));
			Out.AddWidget(FArrangedWidget(ChildSlot.GetWidget(), Geometry.MakeChild(Drawn, FSlateLayoutTransform(), Fit, FVector2f::ZeroVector)));
		}
	};

	/** Keeps the picture's shape at any width. */
	class SPicture final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPicture) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const FWidget& Content) { ChildSlot[Content]; }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(200, FMath::RoundToFloat(Width * 167 / 340)); }
		virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Out) const override
		{
			// The height follows the width of the last frame, as a wrapped text does.
			if (const float Now = Geometry.GetLocalSize().X; FMath::Abs(Now - Width) > .5f)
			{
				Width = Now;
				const_cast<SPicture*>(this)->Invalidate(EInvalidateWidgetReason::Layout);
			}
			SCompoundWidget::OnArrangeChildren(Geometry, Out);
		}

	private:
		mutable float Width = 288;
	};

	FWidget Framed(const FWidget& Picture, const FItems& Legend)
	{
		FFlex Words;
		Words.Gap = 10;
		Words.Pad = FMargin(11, 0, 11, 10);
		FFlex Frame;
		Frame.bColumn = true;
		Frame.Align = EAlign::Stretch;
		Frame.Pad = FMargin(1);
		Frame.Back = Style::Box(TEXT("#15171a"), TEXT("#ffffff1a"), 6);
		return Pad(FMargin(13, 14), Flex({StaticCastSharedRef<SWidget>(SNew(SPicture, SNew(SOverlay)
			+ SOverlay::Slot()[Picture]
			+ SOverlay::Slot().VAlign(VAlign_Bottom)[Flex(Legend, Words)]))}, Frame));
	}
}

FString As(const FColumnInfo& Column) { return Column.Display ? Str(*Column.Display, TEXT("as")) : FString(); }
FString With(const FColumnInfo& Column) { return Column.Display ? Str(*Column.Display, TEXT("with")) : FString(); }

const FColumnInfo* Find(const FTableInfo& Table, const TCHAR* Look)
{
	return Table.Columns.FindByPredicate([Look](const FColumnInfo& Item) { return As(Item) == Look; });
}

FString Accent(const FColumnInfo* Column, const FString& Value)
{
	const auto Colors = Column && Column->Display ? Member(*Column->Display, TEXT("colors")) : nullptr;
	const FString Color = Colors ? Str(*Colors, *Value).ToLower() : FString();
	return Color.Len() == 7 ? Color : FString(Plain);
}

FWidget Medal(const FString& Icon, const FString& Color, float Size) { return SNew(SMedal, Icon, Color, Size); }

FWidget Badge(const FString& Words, const FString& Color)
{
	FFlex Shape;
	Shape.Gap = 6;
	Shape.Pad = FMargin(7, 2);
	Shape.Ink = Style::Color(Color);
	Shape.Back = Style::Box(*(Color + TEXT("16")), TEXT("#0000"), 4);
	return Flex({Dot(*Color, 6), Clip(Window::Text(Words, TEXT("small")))}, Shape);
}

FWidget Tick(bool bOn)
{
	FFlex Shape;
	Shape.Justify = EJustify::Center;
	Shape.Min = Shape.Max = FVector2f(15, 15);
	Shape.Back = bOn ? Style::Box(TEXT("#2477bc"), TEXT("#3396ef"), 3) : Style::Box(TEXT("#15191d"), TEXT("#606772"), 3);
	return Alt(bOn ? Flex({Ic(TEXT("ticked"), TEXT("white"), 12)}, Shape) : Flex({}, Shape), bOn ? TEXT("True") : TEXT("False"));
}

FWidget Poster(const FString& Color, const FItems& Legend) { return Framed(SNew(SSteady, SNew(SImage).Image(Art(Color))), Legend); }

FWidget Preview(const FString& Asset, const FItems& Legend)
{
	const FAssetData Data = IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(Asset));
	const auto Picture = MakeShared<FAssetThumbnail>(Data, 256, 256, UThumbnailManager::Get().GetSharedThumbnailPool());
	return Framed(SNew(SScaleBox).Stretch(EStretch::ScaleToFill).Clipping(EWidgetClipping::ClipToBounds)[SNew(SBox).WidthOverride(256).HeightOverride(256)[Picture->MakeThumbnailWidget()]], Legend);
}

FString Summary(const FJsonObject& Cell)
{
	if (IsNull(Cell)) return TEXT("NULL");
	const FString Raw = Str(Cell, TEXT("value"));
	const auto Count = [](int32 Number, const TCHAR* Word) { return FString::Printf(TEXT("%d %s%s"), Number, Word, Number == 1 ? TEXT("") : TEXT("s")); };
	// The parser wants a list or an object at the root, and a value can be a plain number.
	TSharedPtr<FJsonValue> List;
	if (!EFJson::ParseValue(TEXT("[") + Raw + TEXT("]"), List) || !List || List->AsArray().Num() != 1) return TEXT("Invalid value");
	const auto Value = List->AsArray()[0];
	if (Value->Type == EJson::Array) return Count(Value->AsArray().Num(), TEXT("item"));
	if (Value->Type == EJson::Object) return Count(Value->AsObject()->Values.Num(), TEXT("key"));
	return Raw.TrimStartAndEnd().Left(48);
}
}
