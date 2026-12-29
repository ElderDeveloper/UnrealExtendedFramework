// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocalizationValidator.h"

#if WITH_EDITOR

#include "EELocFormat.h"
#include "EELocLayout.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Localization/Glossary/EEGlossaryValidation.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Misc/Crc.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

namespace
{
	void ValidateCell(const TArray<TSharedRef<IEELocValidationRule>>& Rules, const TSharedPtr<FEELocEntry>& Entry,
		const EELocFormat::FPattern& Source, const FString& Culture, const FString& Text, TArray<FEELocIssue>& Issues)
	{
		if (!Text.IsEmpty())
		{
			if (Text.TrimStartAndEnd().IsEmpty())
			{
				Issues.Add({Entry, Culture, TEXT("TranslationState"), EEELocIssueSeverity::Error, NSLOCTEXT("EELocFeedback", "Spaces", "Translation contains only whitespace.").ToString()});
			}

			const EELocFormat::FProblem Error = Source.Compare(EELocFormat::FPattern(Text));
			if (!Error.Message.IsEmpty())
			{
				FEELocIssue& Issue = Issues.Add_GetRef({Entry, Culture, Error.bRichText ? TEXT("RichTextTags") : TEXT("Placeholders"),
					EEELocIssueSeverity::Error, Error.Message});
				Issue.Start = Error.Start;
				Issue.Length = Error.Length;
				Issue.bSourceText = Error.bSource;
			}
		}

		for (const TSharedRef<IEELocValidationRule>& Rule : Rules)
		{
			Rule->ValidateTranslation(Entry, Culture, Entry->SourceText, Text, Issues);
		}
	}

	void StampIssues(TArray<FEELocIssue>& Issues, int32 First, const FString* Candidate = nullptr)
	{
		for (int32 Index = First; Index < Issues.Num(); ++Index)
		{
			FEELocIssue& Issue = Issues[Index];
			if (!Issue.Entry.IsValid()) { continue; }
			Issue.EntryIdentity = Issue.Entry->GetIdentity();
			Issue.SourceRevision = FCrc::StrCrc32(*Issue.Entry->SourceText);
			if (Candidate)
			{
				Issue.TranslationRevision = FCrc::StrCrc32(**Candidate);
			}
			else if (const FEELocTranslation* Translation = Issue.Entry->Translations.Find(Issue.Culture))
			{
				Issue.TranslationRevision = FCrc::StrCrc32(*Translation->Text);
			}
		}
	}

	class FEEWhitespaceRule final : public IEELocValidationRule
	{
	public:
		virtual FName GetRuleId() const override { return TEXT("Whitespace"); }

		virtual void ValidateTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
			const FString& SourceText, const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const override
		{
			if (TranslationText.IsEmpty())
			{
				return;
			}

			auto HasLeading = [](const FString& Text) { return Text.Len() > 0 && FChar::IsWhitespace(Text[0]); };
			auto HasTrailing = [](const FString& Text) { return Text.Len() > 0 && FChar::IsWhitespace(Text[Text.Len() - 1]); };

			if (HasLeading(TranslationText) != HasLeading(SourceText) || HasTrailing(TranslationText) != HasTrailing(SourceText))
			{
				OutIssues.Add({Entry, Culture, GetRuleId(), EEELocIssueSeverity::Warning,
					NSLOCTEXT("EELocFeedback", "Padding", "Leading/trailing whitespace differs from source.").ToString()});
			}

			int32 SourceBreaks = 0, TranslationBreaks = 0;
			for (const TCHAR Char : SourceText) { if (Char == TEXT('\n')) { ++SourceBreaks; } }
			for (const TCHAR Char : TranslationText) { if (Char == TEXT('\n')) { ++TranslationBreaks; } }
			if (SourceBreaks != TranslationBreaks)
			{
				OutIssues.Add({Entry, Culture, GetRuleId(), EEELocIssueSeverity::Warning,
					FString::Printf(TEXT("Line-break count differs from source (%d vs %d)."), TranslationBreaks, SourceBreaks)});
			}
		}
	};

	/** Flag likely clipping using a reference font when Slate is available. */
	class FEETextExpansionRule final : public IEELocValidationRule
	{
	public:
		virtual FName GetRuleId() const override { return TEXT("UIExpansion"); }

		virtual void ValidateTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
			const FString& SourceText, const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const override
		{
			if (!Entry || TranslationText.IsEmpty() || FEELocValidator::Get().GetUIValidationHook()) { return; }
			const EELocLayout::FResult Result = EELocLayout::Measure(*Entry, Culture, TranslationText);
			if (Result.State != EELocLayout::EState::NoProfile)
			{
				if (Result.State != EELocLayout::EState::Fits)
				{
					OutIssues.Add({Entry, Culture, TEXT("UILayout"), EEELocIssueSeverity::Warning, Result.Message});
				}
				return;
			}
			if (SourceText.IsEmpty() || !IsInGameThread() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
			{
				return;
			}

			const TSharedRef<FSlateFontMeasure> FontMeasure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
			const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Regular", 10);
			const float SourceWidth = FontMeasure->Measure(SourceText, Font).X;
			const float TranslationWidth = FontMeasure->Measure(TranslationText, Font).X;
			if (SourceWidth > 1.0f && TranslationWidth > SourceWidth * 1.6f && TranslationWidth - SourceWidth > 40.0f)
			{
				OutIssues.Add({Entry, Culture, GetRuleId(), EEELocIssueSeverity::Warning,
					FString::Printf(TEXT("No layout profile. Reference font width %.0fpx vs source %.0fpx (%.0f%%). Check the widget."),
						TranslationWidth, SourceWidth, TranslationWidth / SourceWidth * 100.0f)});
			}
		}
	};

	class FEEStateRule final : public IEELocValidationRule
	{
	public:
		virtual FName GetRuleId() const override { return TEXT("TranslationState"); }

		virtual void ValidateSession(const FEELocalizationSession& Session, TArray<FEELocIssue>& OutIssues) const override
		{
			for (const TSharedPtr<FEELocEntry>& Entry : Session.GetEntries())
			{
				for (const TPair<FString, FEELocTranslation>& Pair : Entry->Translations)
				{
					ValidateState(Entry, Pair.Key, Pair.Value, OutIssues);
				}
			}
		}

		static void ValidateState(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
			const FEELocTranslation& Cell, TArray<FEELocIssue>& OutIssues)
		{
			switch (Cell.State)
			{
			case EEELocEntryState::Missing:
				OutIssues.Add({Entry, Culture, TEXT("TranslationState"), EEELocIssueSeverity::Warning, NSLOCTEXT("EELocFeedback", "Missing", "Missing translation.").ToString()});
				break;
			case EEELocEntryState::Stale:
				OutIssues.Add({Entry, Culture, TEXT("TranslationState"), EEELocIssueSeverity::Warning, NSLOCTEXT("EELocFeedback", "Old", "Stale: source changed since this was translated.").ToString()});
				break;
			case EEELocEntryState::Identical:
				OutIssues.Add({Entry, Culture, TEXT("TranslationState"), EEELocIssueSeverity::Warning, NSLOCTEXT("EELocFeedback", "Identical", "Translation is identical to the source text.").ToString()});
				break;
			default:
				break;
			}
		}
	};

	class FEEIdentityRule final : public IEELocValidationRule
	{
	public:
		virtual FName GetRuleId() const override { return TEXT("Identity"); }

		virtual void ValidateSession(const FEELocalizationSession& Session, TArray<FEELocIssue>& OutIssues) const override
		{
			TMap<FString, TSharedPtr<FEELocEntry>> SeenIdentities;
			for (const TSharedPtr<FEELocEntry>& Entry : Session.GetEntries())
			{
				if (Entry->Key.TrimStartAndEnd().IsEmpty())
				{
					OutIssues.Add({Entry, FString(), GetRuleId(), EEELocIssueSeverity::Error, NSLOCTEXT("EELocFeedback", "NoKey", "Empty key.").ToString()});
				}

				const FString Identity = Entry->GetIdentity();
				if (const TSharedPtr<FEELocEntry>* Existing = SeenIdentities.Find(Identity))
				{
					if (!(*Existing)->SourceText.Equals(Entry->SourceText, ESearchCase::CaseSensitive))
					{
						OutIssues.Add({Entry, FString(), GetRuleId(), EEELocIssueSeverity::Error,
							NSLOCTEXT("EELocFeedback", "Conflict", "Identity conflict: same namespace, key and metadata with different source text.").ToString()});
					}
				}
				else
				{
					SeenIdentities.Add(Identity, Entry);
				}
			}
		}
	};
}

FEELocValidator::FEELocValidator()
{
	Rules.Add(MakeShared<FEEStateRule>());
	Rules.Add(MakeShared<FEEIdentityRule>());
	Rules.Add(MakeShared<FEEGlossaryValidationRule>());
	Rules.Add(MakeShared<FEEWhitespaceRule>());
	Rules.Add(MakeShared<FEETextExpansionRule>());
}

FEELocValidator& FEELocValidator::Get()
{
	static FEELocValidator Instance;
	return Instance;
}

void FEELocValidator::RegisterRule(const TSharedRef<IEELocValidationRule>& Rule)
{
	Rules.AddUnique(Rule);
}

void FEELocValidator::UnregisterRule(const TSharedRef<IEELocValidationRule>& Rule)
{
	Rules.Remove(Rule);
}

TArray<FString> FEELocValidator::ProtectedTokens(const FString& SourceText)
{
	const EELocFormat::FPattern Pattern(SourceText);
	TArray<FString> Tokens;
	for (const EELocFormat::FSpan& Span : Pattern.Spans)
	{
		if (Span.bExpose)
		{
			Tokens.Add(SourceText.Mid(Span.Start, Span.Length));
		}
	}
	return Tokens;
}

bool FEELocValidator::ValidateCandidate(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
	const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const
{
	OutIssues.Reset();
	if (!Entry.IsValid() || Culture.IsEmpty() || TranslationText.IsEmpty())
	{
		OutIssues.Add({Entry, Culture, TEXT("TranslationState"), EEELocIssueSeverity::Error,
			NSLOCTEXT("EELocFeedback", "Required", "A translation, entry and target culture are required.").ToString()});
	}
	else
	{
		ValidateCell(Rules, Entry, EELocFormat::FPattern(Entry->SourceText), Culture, TranslationText, OutIssues);
	}
	StampIssues(OutIssues, 0, &TranslationText);
	return !OutIssues.ContainsByPredicate([](const FEELocIssue& Issue) { return Issue.Severity == EEELocIssueSeverity::Error; });
}

void FEELocValidator::ValidateStoredCell(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, TArray<FEELocIssue>& OutIssues) const
{
	OutIssues.Reset();
	const auto* Cell = Entry ? Entry->Translations.Find(Culture) : nullptr;
	if (!Cell) return;
	FEEStateRule::ValidateState(Entry, Culture, *Cell, OutIssues);
	ValidateCell(Rules, Entry, EELocFormat::FPattern(Entry->SourceText), Culture, Cell->Text, OutIssues);
	if (UIHook.IsValid()) UIHook->ValidateEntry(Entry, Culture, OutIssues);
	StampIssues(OutIssues, 0);
}

void FEELocValidator::ValidateAll(const FEELocalizationSession& Session, TArray<FEELocIssue>& OutIssues) const
{
	const int32 FirstIssue = OutIssues.Num();
	for (const TSharedRef<IEELocValidationRule>& Rule : Rules)
	{
		Rule->ValidateSession(Session, OutIssues);
	}

	for (const TSharedPtr<FEELocEntry>& Entry : Session.GetEntries())
	{
		const EELocFormat::FPattern Source(Entry->SourceText);
		for (const TPair<FString, FEELocTranslation>& Pair : Entry->Translations)
		{
			ValidateCell(Rules, Entry, Source, Pair.Key, Pair.Value.Text, OutIssues);
			if (UIHook.IsValid())
			{
				UIHook->ValidateEntry(Entry, Pair.Key, OutIssues);
			}
		}
	}
	StampIssues(OutIssues, FirstIssue);
}

#endif // WITH_EDITOR
