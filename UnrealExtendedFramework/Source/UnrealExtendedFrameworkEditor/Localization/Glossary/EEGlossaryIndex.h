// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "EFLocalizationGlossary.h"
#include "EEGlossaryValidation.h"
#include "Localization/Validation/EELocalizationValidator.h"

/** Value snapshot of one glossary. No asset access when querying a snapshot. */
class FEEGlossaryIndex
{
public:
	explicit FEEGlossaryIndex(const UEFLocalizationGlossary& Glossary);
	void AppendNotes(const FString& SourceText, const FString& Culture, const FString& Namespace,
		const FString& TargetName, TArray<FString>& OutNotes) const;
	void AppendTerms(const FEELocEntry& Entry, const FString& Culture, bool bAllTerms, TArray<FEEGlossaryItem>& OutTerms) const;
	void Validate(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, const FString& SourceText,
		const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const;

private:
	void ForEachMatch(const FString& SourceText, const FString& Namespace, const FString& TargetName,
		TFunctionRef<void(const FEFGlossaryTerm&, int32)> Visit) const;

	FString Target;
	TMap<TCHAR, TArray<FEFGlossaryTerm>> ByInitial;
};

#endif // WITH_EDITOR
