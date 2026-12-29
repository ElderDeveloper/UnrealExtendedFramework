// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class FEELocalizationSession;
struct FEELocEntry;

enum class EEELocIssueSeverity : uint8
{
	Warning,
	Error
};

/** One validation finding. */
struct FEELocIssue
{
	TSharedPtr<FEELocEntry> Entry;
	/** Culture the issue applies to (empty = source/identity issue). */
	FString Culture;
	FName RuleId;
	EEELocIssueSeverity Severity = EEELocIssueSeverity::Warning;
	FString Message;

	/** Snapshot for discarding stale results after editing or reloading. Ranges are in TCHARs. */
	FString EntryIdentity = FString();
	uint32 SourceRevision = 0;
	uint32 TranslationRevision = 0;
	int32 Start = INDEX_NONE;
	int32 Length = 0;
	bool bSourceText = false;
};

/** A validation rule; runs per entry/culture or session-wide. */
class IEELocValidationRule
{
public:
	virtual ~IEELocValidationRule() = default;
	virtual FName GetRuleId() const = 0;

	/** Per-translation validation (called for every entry × foreign culture). */
	virtual void ValidateTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
		const FString& SourceText, const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const {}

	/** Session-wide validation (identity conflicts, duplicates, ...). */
	virtual void ValidateSession(const FEELocalizationSession& Session, TArray<FEELocIssue>& OutIssues) const {}
};

/** Optional project hook for validation against specific widget layouts and fonts. */
class IEELocalizationUIValidationHook
{
public:
	virtual ~IEELocalizationUIValidationHook() = default;
	virtual void ValidateEntry(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, TArray<FEELocIssue>& OutIssues) = 0;
};

/**
 * LW-4 validation engine: runs registered rules over an open localization session.
 * Built-in rules cover translation integrity (missing/stale/identical, placeholder and
 * rich-text-tag mismatches, whitespace and line-break policy), text expansion and identity conflicts.
 * Additional rules and the optional UI hook register through this class.
 */
class UNREALEXTENDEDFRAMEWORKEDITOR_API FEELocValidator
{
public:
	static FEELocValidator& Get();

	void RegisterRule(const TSharedRef<IEELocValidationRule>& Rule);
	void UnregisterRule(const TSharedRef<IEELocValidationRule>& Rule);

	void SetUIValidationHook(const TSharedPtr<IEELocalizationUIValidationHook>& Hook) { UIHook = Hook; }
	TSharedPtr<IEELocalizationUIValidationHook> GetUIValidationHook() const { return UIHook; }

	/** Runs every rule over the whole session. */
	void ValidateAll(const FEELocalizationSession& Session, TArray<FEELocIssue>& OutIssues) const;

	/** Refresh the stored state and translation findings for one changed cell after full validation. */
	void ValidateStoredCell(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, TArray<FEELocIssue>& OutIssues) const;

	/** Tokens in source order, including duplicates. Plural branch names are language-dependent. */
	static TArray<FString> ProtectedTokens(const FString& SourceText);

	/** Validates a proposed translation without staging it. Resets OutIssues. Warnings do not block approval. */
	bool ValidateCandidate(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
		const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const;

private:
	FEELocValidator();

	TArray<TSharedRef<IEELocValidationRule>> Rules;
	TSharedPtr<IEELocalizationUIValidationHook> UIHook;
};

#endif // WITH_EDITOR
