// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "Localization/Validation/EELocalizationValidator.h"

/**
 * LW-5 glossary rule: for every glossary asset in the project, checks that source terms keep
 * their approved (or untranslated) form in translations and that forbidden alternatives never
 * appear. Registered by the validator, including during headless validation.
 */
class FEEGlossaryValidationRule final : public IEELocValidationRule
{
public:
	virtual FName GetRuleId() const override { return TEXT("Glossary"); }

	/** Local translator hints. Contains project notes, so do not forward without explicit consent. */
	static TArray<FString> GetNotes(const FString& SourceText, const FString& Culture,
		const FString& Namespace = FString(), const FString& TargetName = FString());

	virtual void ValidateTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
		const FString& SourceText, const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const override;
};

#endif // WITH_EDITOR
