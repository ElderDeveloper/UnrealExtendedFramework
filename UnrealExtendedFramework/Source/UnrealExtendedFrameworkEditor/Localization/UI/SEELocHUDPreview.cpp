// Copyright Moon Punch Games. All Rights Reserved.

#include "SEELocHUDPreview.h"

#if WITH_EDITOR

#include "EELocSlate.h"
#include "Blueprint/UserWidget.h"
#include "Brushes/SlateImageBrush.h"
#include "Components/TextBlock.h"
#include "Editor.h"
#include "Engine/World.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/Paths.h"
#include "Misc/MessageDialog.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#define LOCTEXT_NAMESPACE "EELocHUDPreview"

namespace EELocHUD
{
	constexpr float SceneWidth = 750.f;
	constexpr float SceneHeight = 350.f;
	constexpr float FullWidth = 435.f;
	constexpr float NarrowWidth = 255.f;

	// The renderer loads a registered image brush once. Keep the style alive for exactly as
	// long as a preview uses it, including during editor module reloads.
	class FSceneStyle final : public FSlateStyleSet
	{
	public:
		FSceneStyle() : FSlateStyleSet(TEXT("Extended.Localization.HUD"))
		{
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedFramework"));
			if (Plugin)
			{
				const FString File = Plugin->GetBaseDir() / TEXT("Resources/Localization/Watchtower.png");
				if (FPaths::FileExists(File))
				{
					Set(TEXT("Watchtower"), new FSlateImageBrush(File, FVector2D(SceneWidth, SceneHeight)));
				}
			}
			FSlateStyleRegistry::RegisterSlateStyle(*this);
		}

		virtual ~FSceneStyle() override
		{
			FSlateStyleRegistry::UnRegisterSlateStyle(*this);
		}
	};

	TSharedRef<FSlateStyleSet> GetSceneStyle()
	{
		static TWeakPtr<FSlateStyleSet> WeakStyle;
		TSharedPtr<FSlateStyleSet> Style = WeakStyle.Pin();
		if (!Style)
		{
			Style = MakeShared<FSceneStyle>();
			WeakStyle = Style;
		}
		return Style.ToSharedRef();
	}

	// Never pass translator-supplied text to printf. Only substitute the sample arguments
	// the inspector supplies. Leave unsupported FText expressions visible for review.
	FString Sample(FString Text, int32 Count, EEELocPseudoType Pseudo, const FString& Language = TEXT("en"),
		const FEFLocalizationLayoutProfile* Profile = nullptr)
	{
		Text = EELocPseudo::Transform(Text, Pseudo);
		if (Profile || Text.Contains(TEXT("}|")))
		{
			FEFLocalizationLayoutProfile Defaults;
			Defaults.TokenSamples.Add(TEXT("{Key}"), TEXT("[E]"));
			Defaults.TokenSamples.Add(TEXT("{Name}"), TEXT("Mira"));
			Defaults.TokenSamples.Add(TEXT("%d"), FString::FromInt(Count));
			FString Rendered, Reason;
			if (EELocLayout::BuildSample(Profile ? *Profile : Defaults, Language, Text, Count, Rendered, Reason))
				return Rendered;
			// Keep invalid or incomplete modifier syntax visible rather than faking a result.
			return Text;
		}
		const FString Number = FString::FromInt(Count);
		Text.ReplaceInline(TEXT("{Count}"), *Number, ESearchCase::CaseSensitive);
		Text.ReplaceInline(TEXT("{Key}"), TEXT("[E]"), ESearchCase::CaseSensitive);
		Text.ReplaceInline(TEXT("{Name}"), TEXT("Mira"), ESearchCase::CaseSensitive);
		Text.ReplaceInline(TEXT("<b>"), TEXT(""), ESearchCase::CaseSensitive);
		Text.ReplaceInline(TEXT("</>"), TEXT(""), ESearchCase::CaseSensitive);
		Text.ReplaceInline(TEXT("</b>"), TEXT(""), ESearchCase::CaseSensitive);
		for (int32 Index = 0; Index + 1 < Text.Len(); ++Index)
		{
			if (Text[Index] != TEXT('%')) continue;
			if (Text[Index + 1] == TEXT('%'))
			{
				Text.RemoveAt(Index, 1);
			}
			else if (Text[Index + 1] == TEXT('d'))
			{
				Text.RemoveAt(Index, 2);
				Text.InsertAt(Index, Number);
				Index += Number.Len() - 1;
			}
		}
		return Text;
	}
}

void SEELocHUDPreview::Construct(const FArguments& InArgs)
{
	SourceText = InArgs._SourceText;
	TranslationText = InArgs._TranslationText;
	Culture = InArgs._Culture;
	Heading = InArgs._Heading;
	PseudoType = InArgs._PseudoType;
	SceneStyle = EELocHUD::GetSceneStyle();

	// Keep a stable logical size for wrapping, independent of the inspector splitter and DPI.
	ChildSlot
	[
		SNew(SBox)
		.WidthOverride(280.f)
		.HeightOverride_Lambda([this]()
		{
			const float Width = GetCachedGeometry().GetLocalSize().X;
			return FOptionalSize((Width > 0.f ? Width : 350.f) * EELocHUD::SceneHeight / EELocHUD::SceneWidth);
		})
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
			[
				MakeScene(false)
			]
		]
	];
}

void SEELocHUDPreview::SelectEntry(const FEELocEntry* Entry, const FString& Language, const FString& SourceLanguage)
{
	NativeCulture = SourceLanguage;
	Usages.Reset();
	if (Entry) Usages = EELocLayout::FindUsages(*Entry, Language);
	SelectProfile(Usages.IsEmpty() ? INDEX_NONE : 0);
}

const FEFLocalizationLayoutProfile* SEELocHUDPreview::Profile() const
{
	return Usages.IsValidIndex(UsageIndex) ? Usages[UsageIndex].Get() : nullptr;
}

void SEELocHUDPreview::SelectProfile(int32 Index)
{
	UsageIndex = Index;
	bWrap = Profile() ? Profile()->bWrap : true;
	bNarrow = false;
}

float SEELocHUDPreview::GetScale() const
{
	const float Scale = Profile() ? Profile()->Scale : 1.f;
	return FMath::IsFinite(Scale) && Scale >= 0.01f ? Scale : 1.f;
}

FSlateFontInfo SEELocHUDPreview::GetFont() const
{
	const auto* Usage = Profile();
	return Usage && Usage->Font.FontObject && Usage->Font.Size > 0 ? Usage->Font : FCoreStyle::GetDefaultFontStyle("Bold", 19);
}

FText SEELocHUDPreview::ProfileLabel() const
{
	const auto* Usage = Profile();
	if (!Usage) return LOCTEXT("DefaultScene", "Reference HUD");
	return FText::FromString(Usage->WidgetPath.IsEmpty() ? Usage->Key : Usage->WidgetPath);
}

TSharedRef<SWidget> SEELocHUDPreview::MakeProfileMenu()
{
	FMenuBuilder Menu(true, nullptr);
	Menu.AddMenuEntry(LOCTEXT("DefaultScene", "Reference HUD"), FText::GetEmpty(), FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SEELocHUDPreview::SelectProfile, static_cast<int32>(INDEX_NONE))));
	for (int32 Index = 0; Index < Usages.Num(); ++Index)
	{
		const auto* Usage = Usages[Index].Get();
		if (!Usage) continue;
		const FString Name = Usage->WidgetPath.IsEmpty() ? Usage->Key : Usage->WidgetPath;
		const FString Label = FString::Printf(TEXT("%s    %d px    ×%.2f"), *Name, Usage->MaxWidthPixels, Usage->Scale);
		Menu.AddMenuEntry(FText::FromString(Label), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SEELocHUDPreview::SelectProfile, Index)));
	}
	return Menu.MakeWidget();
}

void SEELocHUDPreview::PreviewWidget()
{
	const auto* Usage = Profile();
	if (!Usage || Usage->PreviewWidget.IsNull() || Usage->PreviewTextBlock.IsNone() || !GEditor) return;
	// Snapshot before class loading or modal events can invalidate a profile array.
	const auto WidgetRef = Usage->PreviewWidget;
	const FName TextBlockName = Usage->PreviewTextBlock;
	const FIntPoint Size = Usage->PreviewSize;
	const float Scale = GetScale();
	const FText Sample = GetSample();
	const FText Prompt = FText::Format(LOCTEXT("WidgetConfirm",
		"Create a temporary {0} in the editor world? Only preview trusted widgets. Their construction code can run."),
		FText::FromString(WidgetRef.ToSoftObjectPath().GetAssetName()));
	if (FMessageDialog::Open(EAppMsgType::YesNo, Prompt) != EAppReturnType::Yes) return;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	UClass* WidgetClass = WidgetRef.LoadSynchronous();
	if (!World || !WidgetClass || !WidgetClass->IsChildOf(UUserWidget::StaticClass()) ||
		WidgetClass->HasAnyClassFlags(CLASS_Abstract) || Size.X <= 0 || Size.Y <= 0)
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("WidgetUnavailable", "Check the widget class, preview dimensions and editor world."));
		return;
	}
	const TStrongObjectPtr<UUserWidget> Instance(CreateWidget<UUserWidget>(World, WidgetClass));
	UTextBlock* Label = Instance.IsValid() ? Cast<UTextBlock>(Instance->GetWidgetFromName(TextBlockName)) : nullptr;
	if (!Label)
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("WidgetLabelMissing", "The named TextBlock is missing in this widget."));
		return;
	}
	const TSharedRef<SWidget> Contents = Instance->TakeWidget();
	Label->SetText(Sample);
	const TSharedRef<SWindow> Dialog = SNew(SWindow)
		.Title(FText::FromName(TextBlockName)).ClientSize(FVector2D(960, 580))
		.SupportsMinimize(false)
		[
			SNew(SScaleBox).Stretch(EStretch::ScaleToFit)
			[
				SNew(SBox).WidthOverride(float(Size.X)).HeightOverride(float(Size.Y))
				.Visibility(EVisibility::HitTestInvisible).Clipping(EWidgetClipping::ClipToBoundsAlways)
				[
					SNew(SDPIScaler).DPIScale(Scale)[Contents]
				]
			]
		];
	FSlateApplication::Get().AddModalWindow(Dialog, AsShared());
}

EEELocPseudoType SEELocHUDPreview::GetPseudoType() const
{
	if (Mode == EMode::Workbench) return PseudoType.Get();
	return Mode == EMode::Pseudo ? LocalPseudo : EEELocPseudoType::None;
}

FText SEELocHUDPreview::GetModeLabel() const
{
	const EEELocPseudoType Pseudo = GetPseudoType();
	if (Pseudo != EEELocPseudoType::None) return EELocPseudo::TypeToLabel(Pseudo);
	if (Mode == EMode::Source) return LOCTEXT("Source", "Source");
	return TranslationText.Get().IsEmpty() ? LOCTEXT("Fallback", "Source fallback") : LOCTEXT("Translation", "Translation");
}

bool SEELocHUDPreview::IsRTL() const
{
	if (Direction != EDirection::Automatic) return Direction == EDirection::RightToLeft;
	const EEELocPseudoType Pseudo = GetPseudoType();
	if (Pseudo == EEELocPseudoType::RTLStress) return true;
	const bool bNative = Pseudo != EEELocPseudoType::None || Mode == EMode::Source || TranslationText.Get().IsEmpty();
	const FString Language = bNative ? NativeCulture : Culture.Get();
	if (Language.IsEmpty()) return false;
	const FCulturePtr Selected = FInternationalization::Get().GetCulture(Language);
	return Selected && Selected->IsRightToLeft();
}

FText SEELocHUDPreview::GetSample() const
{
	const EEELocPseudoType Pseudo = GetPseudoType();
	FString Text = (Mode == EMode::Source || Pseudo != EEELocPseudoType::None) ? FString() : TranslationText.Get();
	if (Text.IsEmpty()) Text = SourceText.Get();
	if (Text.IsEmpty()) return FText::GetEmpty();
	const bool bNative = Mode == EMode::Source || Pseudo != EEELocPseudoType::None || TranslationText.Get().IsEmpty();
	Text = EELocHUD::Sample(MoveTemp(Text), Count, Pseudo, bNative ? NativeCulture : Culture.Get(), Profile());
	// Establish the base direction per paragraph. Keep mixed-direction text and numbers intact.
	const TCHAR* Mark = IsRTL() ? TEXT("\u200F") : TEXT("\u200E");
	Text.ReplaceInline(TEXT("\n"), *(FString(TEXT("\n")) + Mark), ESearchCase::CaseSensitive);
	return FText::AsCultureInvariant(FString(Mark) + Text);
}

TSharedRef<SWidget> SEELocHUDPreview::MakeScene(bool bExpanded)
{
	using namespace EELocHUD;
	const FSlateBrush* Artwork = SceneStyle->GetOptionalBrush(TEXT("Watchtower"), nullptr, nullptr);
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const auto Height = [this, Measure]()
	{
		const int32 Lines = Profile() ? FMath::Clamp(Profile()->MaxLines, 1, 100) : 2;
		return Lines * float(Measure->GetMaxCharacterHeight(GetFont())) + 2.f;
	};
	const auto Width = [this]()
	{
		const float Pixels = Profile() ? FMath::Max(1, Profile()->MaxWidthPixels) : FullWidth;
		return (bNarrow ? FMath::Min(Pixels, NarrowWidth) : Pixels) / GetScale();
	};

	const TSharedRef<STextBlock> SampleText = SNew(STextBlock)
		.Font(this, &SEELocHUDPreview::GetFont)
		.ColorAndOpacity(FLinearColor::White)
		.ShadowOffset(FVector2D(1, 2))
		.ShadowColorAndOpacity(FLinearColor(0, 0, 0, .92f))
		.Text(this, &SEELocHUDPreview::GetSample)
		.Justification_Lambda([this]() { return IsRTL() ? ETextJustify::Right : ETextJustify::Left; })
		.WrapTextAt_Lambda([this, Width]() { return bWrap ? Width() : 0.f; })
		.WrappingPolicy(ETextWrappingPolicy::DefaultWrapping);

	// Compare the actual shaped, wrapped Slate block with the clipping box. A character-count
	// approximation misses hard breaks, wide glyphs, mixed scripts and single long words.
	const auto Clips = [SampleText, Width, Height]()
	{
		const FVector2D Desired = SampleText->GetDesiredSize();
		return Desired.X > Width() + 2.f || Desired.Y > Height() + 1.f;
	};

	const TSharedRef<SOverlay> Scene = SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SImage)
			.Image(Artwork ? Artwork : FAppStyle::GetBrush("WhiteBrush"))
			.ColorAndOpacity(Artwork ? FLinearColor(.82f, .85f, .94f) : EELocSlate::CanvasColor)
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(40.f, 30.f, 0.f, 0.f)
		[
			SNew(SBox).WidthOverride_Lambda([this, Width]() { return FOptionalSize(Width() * GetScale()); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
					.ColorAndOpacity(EELocSlate::Color(255, 213, 139))
					.ShadowOffset(FVector2D(1, 1)).ShadowColorAndOpacity(FLinearColor::Black)
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					.Text_Lambda([this]()
					{
						const FString Label = Heading.Get();
						return FText::Format(LOCTEXT("Title", "\u25C7  {0}"),
							Label.IsEmpty() ? LOCTEXT("Objective", "OBJECTIVE") : FText::AsCultureInvariant(Label.ToUpper()));
					})
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SDPIScaler).DPIScale(this, &SEELocHUDPreview::GetScale)
					[
						SNew(SBox).HeightOverride_Lambda([Height]() { return FOptionalSize(Height()); })
						.VAlign(VAlign_Top).Clipping(EWidgetClipping::ClipToBoundsAlways)
						[
							SampleText
						]
					]
				]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(19.f, 15.f)
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
			.ColorAndOpacity_Lambda([Clips]() { return FSlateColor(Clips() ? EELocSlate::Warning : EELocSlate::Muted); })
			.Text_Lambda([this, Clips, SampleText]()
			{
				const FString Text = SampleText->GetText().ToString();
				if (Text.IsEmpty()) return LOCTEXT("Empty", "HUD preview");
				const bool bRaw = Text.Contains(TEXT("{")) || Text.Contains(TEXT("%s")) || Text.Contains(TEXT("<"));
				const FText Status = Clips() ? LOCTEXT("Overflow", "Clipped") :
					bRaw ? LOCTEXT("Raw", "Unexpanded tokens") : LOCTEXT("Preview", "HUD preview");
				return FText::Format(LOCTEXT("SceneLabel", "{0}  \u00B7  {1}"), Status, GetModeLabel());
			})
		];

	if (!bExpanded)
	{
		Scene->AddSlot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(14.f)
		[
			SNew(SButton)
			.ToolTipText(LOCTEXT("ExpandTip", "Enlarge the HUD and change layout, direction and sample values."))
			.ButtonColorAndOpacity(EELocSlate::PanelColor)
			.ContentPadding(FMargin(14.f, 7.f))
			.OnClicked(this, &SEELocHUDPreview::Expand)
			[
				SNew(STextBlock).Text(LOCTEXT("Expand", "Expand"))
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 13))
			]
		];
	}

	return SNew(SBox)
		.WidthOverride_Lambda([this, Width]() { return FOptionalSize(FMath::Max(SceneWidth, Width() * GetScale() + 80.f)); })
		.HeightOverride_Lambda([this, Height]() { return FOptionalSize(FMath::Max(SceneHeight, Height() * GetScale() + 140.f)); })
		.Clipping(EWidgetClipping::ClipToBoundsAlways)[Scene];
}

TSharedRef<SWidget> SEELocHUDPreview::MakeModeMenu()
{
	FMenuBuilder Menu(true, nullptr);
	const auto Add = [this, &Menu](FText Label, EMode Selection, EEELocPseudoType Pseudo = EEELocPseudoType::None)
	{
		Menu.AddMenuEntry(Label, FText::GetEmpty(), FSlateIcon(), FUIAction(
			FExecuteAction::CreateSPLambda(this, [this, Selection, Pseudo]() { Mode = Selection; LocalPseudo = Pseudo; }),
			FCanExecuteAction(), FIsActionChecked::CreateSPLambda(this, [this, Selection, Pseudo]()
			{
				return Mode == Selection && LocalPseudo == Pseudo;
			})), NAME_None, EUserInterfaceActionType::RadioButton);
	};
	Add(LOCTEXT("Follow", "Follow workbench"), EMode::Workbench);
	Add(LOCTEXT("Translation", "Translation"), EMode::Translation);
	Add(LOCTEXT("Source", "Source"), EMode::Source);
	Menu.AddMenuSeparator();
	for (const EEELocPseudoType Type : EELocPseudo::AllTypes)
	{
		if (Type != EEELocPseudoType::None) Add(EELocPseudo::TypeToLabel(Type), EMode::Pseudo, Type);
	}
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SEELocHUDPreview::MakeControls()
{
	const TSharedRef<SHorizontalBox> Controls = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
		[
			SNew(SComboButton).OnGetMenuContent(this, &SEELocHUDPreview::MakeModeMenu)
			.ButtonContent()[SNew(STextBlock).Text(this, &SEELocHUDPreview::GetModeLabel)]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10, 0)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([this]() { return bNarrow ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bNarrow = State == ECheckBoxState::Checked; })
			[SNew(STextBlock).Text(LOCTEXT("Narrow", "Narrow"))]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 10, 0)
		[
			SNew(SCheckBox)
			.IsChecked_Lambda([this]() { return bWrap ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { bWrap = State == ECheckBoxState::Checked; })
			[SNew(STextBlock).Text(LOCTEXT("Wrap", "Wrap"))]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SButton)
			.ToolTipText(LOCTEXT("DirectionTip", "Cycle automatic, left-to-right and right-to-left text."))
			.Text_Lambda([this]()
			{
				if (Direction == EDirection::Automatic) return LOCTEXT("AutoDirection", "Auto");
				return Direction == EDirection::RightToLeft ? LOCTEXT("RTL", "RTL") : LOCTEXT("LTR", "LTR");
			})
			.OnClicked_Lambda([this]()
			{
				Direction = Direction == EDirection::Automatic ? EDirection::LeftToRight :
					Direction == EDirection::LeftToRight ? EDirection::RightToLeft : EDirection::Automatic;
				return FReply::Handled();
			})
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(14, 0, 6, 0)
		[
			EELocSlate::Caption(LOCTEXT("Count", "Count"))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(85.f)
			[
				SNew(SSpinBox<int32>).MinValue(0).MaxValue(999999).Delta(1)
				.Value_Lambda([this]() { return Count; })
				.OnValueChanged_Lambda([this](int32 Value) { Count = Value; })
			]
		];
	for (const int32 Value : { 0, 1, 12, 99999 })
	{
		Controls->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(3, 0, 0, 0)
		[
			SNew(SButton).Text(FText::AsCultureInvariant(FString::FromInt(Value)))
			.OnClicked_Lambda([this, Value]() { Count = Value; return FReply::Handled(); })
		];
	}
	return Controls;
}

FReply SEELocHUDPreview::Expand()
{
	const TSharedRef<SWindow> Dialog = SNew(SWindow)
		.Title(LOCTEXT("Window", "HUD preview"))
		.SizingRule(ESizingRule::Autosized).SupportsMaximize(false).SupportsMinimize(false);
	const TWeakPtr<SWindow> Window = Dialog;
	Dialog->SetContent(EELocSlate::Surface(EELocSlate::PanelColor, FMargin(14),
		SNew(SBox).WidthOverride(EELocHUD::SceneWidth)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).HeightOverride(EELocHUD::SceneHeight)[SNew(SScaleBox).Stretch(EStretch::ScaleToFit)[MakeScene(true)]]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 8, 0, 0)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SNew(SComboButton).OnGetMenuContent(this, &SEELocHUDPreview::MakeProfileMenu)
					.IsEnabled(!Usages.IsEmpty())
					.ButtonContent()[SNew(STextBlock).Text(this, &SEELocHUDPreview::ProfileLabel)]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text(LOCTEXT("Widget", "Preview UMG…"))
					.IsEnabled_Lambda([this]()
					{
						return Profile() && !Profile()->PreviewWidget.IsNull() && !Profile()->PreviewTextBlock.IsNone();
					})
					.OnClicked_Lambda([this]() { PreviewWidget(); return FReply::Handled(); })
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 12)[MakeControls()]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[
					SNew(STextBlock).ColorAndOpacity(EELocSlate::Muted).AutoWrapText(true)
					.Text_Lambda([this]()
					{
						if (const auto* Usage = Profile())
						{
							if (!Usage->Font.FontObject || Usage->Font.Size <= 0)
								return LOCTEXT("ReferenceFont", "No profile font set. Preview uses the reference font.");
							if (uint32 Code = EELocLayout::MissingGlyph(Usage->Font, GetSample().ToString()))
								return FText::FromString(FString::Printf(TEXT("Missing glyph U+%04X"), Code));
							return FText::Format(LOCTEXT("ProfileMetrics", "{0} px   /   Scale ×{1}   /   {2} lines   /   Verify in game"),
								FText::AsNumber(bNarrow ? FMath::Min(int32(EELocHUD::NarrowWidth), Usage->MaxWidthPixels) : Usage->MaxWidthPixels),
								FText::AsNumber(GetScale()), FText::AsNumber(Usage->MaxLines));
						}
						return FText::Format(LOCTEXT("Reference", "Reference HUD   /   {0} Slate units   /   Bold 19   /   2 lines   /   Verify in game"),
							FText::AsNumber(bNarrow ? int32(EELocHUD::NarrowWidth) : int32(EELocHUD::FullWidth)));
					})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					EELocSlate::Action(LOCTEXT("Close", "Done"), [Window]()
					{
						if (const TSharedPtr<SWindow> Pinned = Window.Pin()) Pinned->RequestDestroyWindow();
					}, true)
				]
			]
		]));
	FSlateApplication::Get().AddModalWindow(Dialog, AsShared());
	return FReply::Handled();
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocHUDSampleTest, "ExtendedFramework.Localization.HUDSamples",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocHUDSampleTest::RunTest(const FString& Parameters)
{
	using EType = EEELocPseudoType;
	using EELocHUD::Sample;
	TestEqual(TEXT("Samples never interpret arbitrary printf input"),
		Sample(TEXT("%d / %%d / %s / %n"), 12, EType::None), FString(TEXT("12 / %d / %s / %n")));
	TestEqual(TEXT("Sample zero and named controls"),
		Sample(TEXT("<b>{Name}</> {Count} {Key}"), 0, EType::None), FString(TEXT("Mira 0 [E]")));
	TestTrue(TEXT("Pseudo rendering preserves argument values"),
		Sample(TEXT("Collect {Count}"), 99999, EType::ExpandedLatin).Contains(TEXT("99999")));
	const FString Plural = TEXT("{Count}|plural(one=apple,other=apples)");
	TestEqual(TEXT("English one"), Sample(Plural, 1, EType::None), FString(TEXT("apple")));
	TestEqual(TEXT("English other"), Sample(Plural, 12, EType::None), FString(TEXT("apples")));
	TestEqual(TEXT("Arabic two"), Sample(TEXT("{Count}|plural(two=pair,other=many)"), 2, EType::None, TEXT("ar")), FString(TEXT("pair")));
	FEFLocalizationLayoutProfile Layout;
	Layout.TokenSamples.Add(TEXT("{Key}"), TEXT("Left Shift"));
	TestEqual(TEXT("Use project samples in the live HUD"),
		Sample(TEXT("{Key}"), 12, EType::None, TEXT("en"), &Layout), FString(TEXT("Left Shift")));
	const FString Broken = TEXT("{Count}|plural(one=apple");
	TestEqual(TEXT("Malformed patterns stay visible"), Sample(Broken, 1, EType::None), Broken);
	return true;
}

#endif

#undef LOCTEXT_NAMESPACE

#endif // WITH_EDITOR
