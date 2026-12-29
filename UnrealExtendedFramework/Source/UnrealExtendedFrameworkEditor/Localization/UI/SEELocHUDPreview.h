// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "Localization/Pseudo/EELocPseudo.h"
#include "Localization/Validation/EELocLayout.h"
#include "Widgets/SCompoundWidget.h"

class FSlateStyleSet;

/** A read-only HUD simulation. Both sizes use the same Slate text layout and preview settings. */
class SEELocHUDPreview : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEELocHUDPreview)
		: _SourceText(FString()), _TranslationText(FString()), _Culture(FString()), _Heading(FString())
		, _PseudoType(EEELocPseudoType::None)
	{}
		SLATE_ATTRIBUTE(FString, SourceText)
		SLATE_ATTRIBUTE(FString, TranslationText)
		SLATE_ATTRIBUTE(FString, Culture)
		SLATE_ATTRIBUTE(FString, Heading)
		SLATE_ATTRIBUTE(EEELocPseudoType, PseudoType)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SelectEntry(const FEELocEntry* Entry, const FString& Language, const FString& SourceLanguage);

private:
	enum class EMode : uint8 { Workbench, Translation, Source, Pseudo };
	enum class EDirection : uint8 { Automatic, LeftToRight, RightToLeft };

	TSharedRef<SWidget> MakeScene(bool bExpanded);
	TSharedRef<SWidget> MakeControls();
	TSharedRef<SWidget> MakeModeMenu();
	TSharedRef<SWidget> MakeProfileMenu();
	FText ProfileLabel() const;
	const FEFLocalizationLayoutProfile* Profile() const;
	void SelectProfile(int32 Index);
	float GetScale() const;
	FSlateFontInfo GetFont() const;
	void PreviewWidget();
	FReply Expand();
	FText GetModeLabel() const;
	FText GetSample() const;
	bool IsRTL() const;
	EEELocPseudoType GetPseudoType() const;

	TAttribute<FString> SourceText, TranslationText, Culture, Heading;
	TAttribute<EEELocPseudoType> PseudoType;
	TSharedPtr<FSlateStyleSet> SceneStyle;
	TArray<EELocLayout::FUsage> Usages;
	int32 UsageIndex = INDEX_NONE;
	FString NativeCulture;
	EMode Mode = EMode::Workbench;
	EDirection Direction = EDirection::Automatic;
	EEELocPseudoType LocalPseudo = EEELocPseudoType::None;
	int32 Count = 3;
	bool bNarrow = false;
	bool bWrap = true;
};

#endif // WITH_EDITOR
