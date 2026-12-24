// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowStyle.h"

#include "Brushes/SlateDynamicImageBrush.h"
#include "Brushes/SlateImageBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/CompositeFont.h"
#include "HAL/PlatformMisc.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateTypes.h"

namespace ESQL::Window::Style
{
namespace
{
	const TMap<FString, const TCHAR*>& Names()
	{
		static const TMap<FString, const TCHAR*> Map = {
			{TEXT("bg"), TEXT("#16181c")}, {TEXT("pane"), TEXT("#212429")}, {TEXT("bar"), TEXT("#282c32")}, {TEXT("edge"), TEXT("#101216")},
			{TEXT("line"), TEXT("#373b42")}, {TEXT("txt"), TEXT("#e3e6ea")}, {TEXT("sub"), TEXT("#a0a8b4")}, {TEXT("mute"), TEXT("#a0a8b4")},
			{TEXT("accent"), TEXT("#389bff")}, {TEXT("select"), TEXT("#1a466e")}, {TEXT("blue"), TEXT("#77bbff")}, {TEXT("green"), TEXT("#69d9aa")},
			{TEXT("gold"), TEXT("#ffc365")}, {TEXT("red"), TEXT("#ff8787")}, {TEXT("violet"), TEXT("#be9aee")}, {TEXT("white"), TEXT("#ffffff")},
			{TEXT("clear"), TEXT("#c6cdd7")}, {TEXT("link"), TEXT("#83c4ff")}};
		return Map;
	}

	FString FontFile(const TCHAR* Windows, const TCHAR* Engine)
	{
		static const FString Folder = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts");
		const FString File = Folder / Windows;
		return FPaths::FileExists(File) ? File : FPaths::EngineContentDir() / TEXT("Slate/Fonts") / Engine;
	}

	TSharedRef<FStandaloneCompositeFont> MakeFont(bool bMono)
	{
		const auto Result = MakeShared<FStandaloneCompositeFont>();
		const auto Add = [&Result](const TCHAR* Name, const TCHAR* Windows, const TCHAR* Engine)
		{
			Result->DefaultTypeface.Fonts.Emplace(Name, FontFile(Windows, Engine), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		};
		if (bMono)
		{
			Add(TEXT("Regular"), TEXT("consola.ttf"), TEXT("DroidSansMono.ttf"));
			Add(TEXT("Semibold"), TEXT("consolab.ttf"), TEXT("DroidSansMono.ttf"));
			Add(TEXT("Bold"), TEXT("consolab.ttf"), TEXT("DroidSansMono.ttf"));
			Add(TEXT("Italic"), TEXT("consolai.ttf"), TEXT("DroidSansMono.ttf"));
		}
		else
		{
			Add(TEXT("Regular"), TEXT("segoeui.ttf"), TEXT("Roboto-Regular.ttf"));
			Add(TEXT("Semibold"), TEXT("seguisb.ttf"), TEXT("Roboto-Bold.ttf"));
			Add(TEXT("Bold"), TEXT("segoeuib.ttf"), TEXT("Roboto-Bold.ttf"));
			Add(TEXT("Italic"), TEXT("segoeuii.ttf"), TEXT("Roboto-Italic.ttf"));
		}
		// Data can hold any language.
		Result->FallbackTypeface.Typeface.Fonts.Emplace(TEXT("Regular"), FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf"),
			EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		// Emoji, in the ranges that the engine's own editor font has.
		FCompositeSubFont& Emoji = Result->SubTypefaces.AddDefaulted_GetRef();
		Emoji.Typeface.Fonts.Emplace(TEXT("Regular"), FPaths::EngineContentDir() / TEXT("Editor/Slate/Fonts/NotoColorEmoji.ttf"), EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		for (const auto& [First, Last] : {TPair<int32, int32>(0x2600, 0x27BF), TPair<int32, int32>(0x2B00, 0x2BFF), TPair<int32, int32>(0x1F100, 0x1F1FF), TPair<int32, int32>(0x1F300, 0x1F64F),
			TPair<int32, int32>(0x1F680, 0x1F6FF), TPair<int32, int32>(0x1F900, 0x1F9FF)}) Emoji.CharacterRanges.Add(FInt32Range(First, Last + 1));
		return Result;
	}

	FString Folder()
	{
		static const FString Path = []
		{
			const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
			return Plugin ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Resources/Icons")) : FString();
		}();
		return Path;
	}

	/** A PNG file as a nine-part box or, without a margin, as a tile. */
	TSharedRef<FSlateDynamicImageBrush> Picture(const TCHAR* Name, FVector2f Size, TOptional<FMargin> Margin)
	{
		const auto Result = MakeShared<FSlateDynamicImageBrush>(FName(*(Folder() / Name)), Size, FLinearColor::White, Margin ? ESlateBrushTileType::NoTile : ESlateBrushTileType::Both);
		if (Margin)
		{
			Result->DrawAs = ESlateBrushDrawType::Box;
			Result->Margin = Margin.GetValue();
		}
		return Result;
	}

	FMetrics Current;
	constexpr float Breaks[] = {480, 580, 745, 870, 945, 1100, 1200, 1320, 1629};
}

FLinearColor Color(const TCHAR* Text) { return Color(FString(Text)); }

FLinearColor Color(const FString& Text)
{
	if (const auto* Named = Names().Find(Text)) return Color(FString(*Named));
	FString Hex = Text.StartsWith(TEXT("#")) ? Text.Mid(1) : Text;
	if (Hex.Len() == 3 || Hex.Len() == 4)
	{
		FString Wide;
		for (const TCHAR Digit : Hex) { Wide.AppendChar(Digit); Wide.AppendChar(Digit); }
		Hex = Wide;
	}
	return FLinearColor(FColor::FromHex(Hex));
}

FSlateFontInfo Font(float Pixels, int32 Weight, bool bMono, bool bItalic)
{
	static const TSharedRef<FStandaloneCompositeFont> Fonts[] = {MakeFont(false), MakeFont(true)};
	// A browser takes the next heavier face for a weight that the family does not have.
	const FName Face = bItalic ? TEXT("Italic") : Weight > 600 ? TEXT("Bold") : Weight > 500 ? TEXT("Semibold") : TEXT("Regular");
	return FSlateFontInfo(Fonts[bMono], Pixels * .75f, Face); // Slate counts points, 72 to 96 pixels.
}

/** In CSS the background goes on below the border. The shader puts the border in the place of the background, and at a corner
 * it even forgets that the border is transparent. So the border gets the color that the two have together. */
static FLinearColor Over(const FLinearColor& Edge, const FLinearColor& Fill)
{
	const float Alpha = Edge.A + Fill.A * (1 - Edge.A);
	if (Edge.A <= 0 || Edge.A >= 1 || Fill.A <= 0) return Edge;
	const FColor A = Edge.ToFColor(true), B = Fill.ToFColor(true);
	const auto Mix = [&](uint8 Top, uint8 Below) { return static_cast<uint8>(FMath::RoundToInt((Top * Edge.A + Below * Fill.A * (1 - Edge.A)) / Alpha)); };
	return FLinearColor(FColor(Mix(A.R, B.R), Mix(A.G, B.G), Mix(A.B, B.B), static_cast<uint8>(FMath::RoundToInt(Alpha * 255))));
}

const FSlateBrush* Box(const FLinearColor& Fill, const FLinearColor& Line, FVector4f Radius, float EdgeWidth)
{
	const FLinearColor Edge = Over(Line, Fill);
	using FKey = TTuple<FColor, FColor, FVector4f, float>;
	static TMap<uint32, TArray<TPair<FKey, TUniquePtr<FSlateBrush>>>> Cache;
	const FKey Key(Fill.ToFColor(true), Edge.ToFColor(true), Radius, EdgeWidth);
	const uint32 Hash = FCrc::MemCrc32(&Radius, sizeof(Radius), HashCombine(HashCombine(GetTypeHash(Key.Get<0>()), GetTypeHash(Key.Get<1>())), GetTypeHash(EdgeWidth)));
	auto& Same = Cache.FindOrAdd(Hash);
	for (const auto& Item : Same) if (Item.Key == Key) return Item.Value.Get();
	TUniquePtr<FSlateBrush> Brush = Edge.A > 0
		? MakeUnique<FSlateRoundedBoxBrush>(Fill, FVector4(Radius), Edge, EdgeWidth)
		: MakeUnique<FSlateRoundedBoxBrush>(Fill, FVector4(Radius));
	return Same.Emplace_GetRef(Key, MoveTemp(Brush)).Value.Get();
}

const FSlateBrush* Box(const TCHAR* Fill, const TCHAR* Edge, float Radius)
{
	return Box(Color(Fill), Color(Edge), FVector4f(Radius, Radius, Radius, Radius));
}

const FSlateBrush* Icon(const FString& Name, FVector2f Size)
{
	static TMap<FString, TUniquePtr<FSlateBrush>> Cache;
	auto& Brush = Cache.FindOrAdd(FString::Printf(TEXT("%s %g %g"), *Name, Size.X, Size.Y));
	if (!Brush) Brush = MakeUnique<FSlateVectorImageBrush>(Folder() / Name + TEXT(".svg"), Size);
	return Brush.Get();
}

bool HasIcon(const FString& Name) { return FPaths::FileExists(Folder() / Name + TEXT(".svg")); }

const FSlateBrush* Shadow()
{
	static const auto Brush = Picture(TEXT("shadow.png"), FVector2f(64, 64), FMargin(31.f / 64));
	return &Brush.Get();
}

const FSlateBrush* Dots()
{
	static const auto Brush = Picture(TEXT("dots.png"), FVector2f(18, 18), {});
	return &Brush.Get();
}

const FSlateBrush* None()
{
	static const FSlateNoResource Brush;
	return &Brush;
}

const FSlateBrush* ScrollTrack(bool bDown)
{
	static const auto Down = Picture(TEXT("scroll-down.png"), FVector2f(10, 26), FMargin(0, 12.f / 26)), Across = Picture(TEXT("scroll-across.png"), FVector2f(26, 10), FMargin(12.f / 26, 0));
	return bDown ? &Down.Get() : &Across.Get();
}

const FScrollBarStyle& ScrollBar()
{
	static const FSlateBrush Thumb = *Box(TEXT("#505660"), TEXT("#0000"), 3), Hover = *Box(TEXT("#6b727e"), TEXT("#0000"), 3);
	static const FScrollBarStyle Result = FScrollBarStyle().SetHorizontalBackgroundImage(*None()).SetVerticalBackgroundImage(*None())
		.SetVerticalTopSlotImage(*None()).SetVerticalBottomSlotImage(*None()).SetHorizontalTopSlotImage(*None()).SetHorizontalBottomSlotImage(*None())
		.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Hover).SetDraggedThumbImage(Hover).SetThickness(6);
	return Result;
}

void Paint(FSlateWindowElementList& Out, int32 Layer, const FPaintGeometry& Where, const FSlateBrush* Brush, const FLinearColor& Tint)
{
	FSlateDrawElement::MakeBox(Out, Layer, Where, Brush, ESlateDrawEffect::None, Brush->TintColor.GetSpecifiedColor() * Tint);
}

bool Has(const FString& Class, const TCHAR* Word)
{
	const int32 Length = FCString::Strlen(Word);
	for (int32 At = Class.Find(Word, ESearchCase::CaseSensitive); At != INDEX_NONE; At = Class.Find(Word, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
		if ((At == 0 || Class[At - 1] == ' ') && (At + Length == Class.Len() || Class[At + Length] == ' ')) return true;
	return false;
}

int32 FMetrics::Range(float Width)
{
	int32 Result = 0;
	for (const float Break : Breaks) Result += Width > Break;
	return Result;
}

FMetrics FMetrics::For(float Width)
{
	FMetrics M;
	M.Width = Width;
	if (Width >= 1630)
	{
		M.Left = 260; M.Right = 355; M.Row = 46; M.GridFont = 14;
	}
	if (Width <= 1320)
	{
		M.Left = 195; M.Right = 282; M.Row = 39; M.CellPad = 9; M.Tab = FMargin(12, 7); M.FindWidth = 145; M.LabelShare = .31f;
	}
	if (Width <= 1100)
	{
		M.Left = 175; M.Right = 260; M.CellPad = 8; M.Tab = FMargin(9, 7); M.TreePad = 15; M.Tools = FMargin(7); M.FindWidth = 120; M.Fields = FMargin(9, 11);
	}
	if (Width <= 945) M.FindWidth = 136;
	return M;
}

const FMetrics& Metrics() { return Current; }
void SetMetrics(const FMetrics& Value) { Current = Value; }
bool Below(float Width) { return Current.Width <= Width; }
}
