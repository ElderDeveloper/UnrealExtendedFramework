// Copyright Moon Punch Games. All Rights Reserved.

#include "EEGlossaryValidation.h"

#if WITH_EDITOR

#include "EEGlossaryIndex.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Validation/EELocFormat.h"
#include "Localization/Validation/EELocAssetIndex.h"

namespace EELocGlossary
{
	static bool IsWord(TCHAR Ch)
	{
		// Scripts without spaces between words need to permit adjacent ideographs.
		if ((Ch >= 0x3040 && Ch <= 0x30ff) || (Ch >= 0x3400 && Ch <= 0x9fff)) { return false; }
		return FChar::IsAlnum(Ch) || Ch == TEXT('_');
	}

	// Exclude markup attributes, format arguments and plural keys while preserving character offsets.
	static FString VisibleText(const FString& Text)
	{
		FString Visible = Text;
		const EELocFormat::FPattern Pattern(Text);
		for (const EELocFormat::FSpan& Span : Pattern.Spans)
		{
			for (int32 Index = Span.Start; Index < Span.Start + Span.Length; ++Index)
			{
				Visible[Index] = TEXT(' ');
			}
		}
		return Visible;
	}

	static bool MatchesAt(const FString& Text, int32 Start, const FString& Term, const FString& Language, bool bVerbatim = false)
	{
		const int32 End = Start + Term.Len();
		if (Term.IsEmpty() || End > Text.Len() || (Start > 0 && IsWord(Text[Start - 1]) && IsWord(Term[0]))) { return false; }
		const TCHAR* First = *Text + Start;
		if (bVerbatim ? FCString::Strncmp(First, *Term, Term.Len()) : FCString::Strnicmp(First, *Term, Term.Len())) { return false; }
		if (End == Text.Len() || !IsWord(Text[End]) || !IsWord(Text[End - 1])) { return true; }
		if (bVerbatim) { return false; }

		// Conservative inflection support. Never treat an arbitrary prefix or substring as a term.
		int32 SuffixEnd = End;
		while (SuffixEnd < Text.Len() && IsWord(Text[SuffixEnd])) { ++SuffixEnd; }
		const FString Suffix = Text.Mid(End, SuffixEnd - End).ToLower();
		if (Language == TEXT("en")) { return Suffix == TEXT("s") || Suffix == TEXT("es"); }
		if (Language == TEXT("tr"))
		{
			static const TSet<FString> Endings = {
				TEXT("ı"), TEXT("i"), TEXT("u"), TEXT("ü"), TEXT("yı"), TEXT("yi"), TEXT("yu"), TEXT("yü"),
				TEXT("nı"), TEXT("ni"), TEXT("nu"), TEXT("nü"), TEXT("a"), TEXT("e"), TEXT("ya"), TEXT("ye"),
				TEXT("na"), TEXT("ne"), TEXT("da"), TEXT("de"), TEXT("dan"), TEXT("den"), TEXT("lar"), TEXT("ler")
			};
			return Endings.Contains(Suffix);
		}
		return false;
	}

	static int32 FindTerm(const FString& Text, const FString& Term, const FString& Language, bool bVerbatim = false)
	{
		if (!Term.IsEmpty())
		{
			for (int32 Index = 0; Index + Term.Len() <= Text.Len(); ++Index)
			{
				if (MatchesAt(Text, Index, Term, Language, bVerbatim)) { return Index; }
			}
		}
		return INDEX_NONE;
	}

	static FString BaseLanguage(const FString& Culture)
	{
		int32 Dash = 0;
		return Culture.FindChar(TEXT('-'), Dash) ? Culture.Left(Dash) : Culture;
	}

	static const FString* Approved(const FEFGlossaryTerm& Term, const FString& Culture)
	{
		const FString* Exact = Term.ApprovedTranslations.Find(Culture);
		return Exact ? Exact : Term.ApprovedTranslations.Find(BaseLanguage(Culture));
	}

	using FGlossaries = EELocValidation::TAssetIndex<UEFLocalizationGlossary, FEEGlossaryIndex>;
}

FEEGlossaryIndex::FEEGlossaryIndex(const UEFLocalizationGlossary& Glossary)
	: Target(Glossary.TargetName)
{
	for (const FEFGlossaryTerm& Term : Glossary.Terms)
	{
		if (!Term.Term.IsEmpty())
		{
			ByInitial.FindOrAdd(FChar::ToLower(Term.Term[0])).Add(Term);
		}
	}
}

void FEEGlossaryIndex::ForEachMatch(const FString& SourceText, const FString& Namespace, const FString& TargetName,
	TFunctionRef<void(const FEFGlossaryTerm&, int32)> Visit) const
{
	if (!Target.IsEmpty() && !Target.Equals(TargetName, ESearchCase::CaseSensitive)) { return; }

	const FString Visible = EELocGlossary::VisibleText(SourceText);
	TSet<const FEFGlossaryTerm*> Seen;
	for (int32 Index = 0; Index < Visible.Len(); ++Index)
	{
		if (Index && EELocGlossary::IsWord(Visible[Index - 1]) && EELocGlossary::IsWord(Visible[Index])) { continue; }
		const auto* Bucket = ByInitial.Find(FChar::ToLower(Visible[Index]));
		if (!Bucket) { continue; }
		for (const FEFGlossaryTerm& Term : *Bucket)
		{
			if (Seen.Contains(&Term) || !EELocGlossary::MatchesAt(Visible, Index, Term.Term, TEXT("en"))) { continue; }
			if (!Term.FeatureTags.IsEmpty() && !Term.FeatureTags.ContainsByPredicate([&Namespace](FName Tag)
			{
				const FString Name = Tag.ToString();
				return Namespace.Equals(Name, ESearchCase::IgnoreCase) || Namespace.StartsWith(Name + TEXT("."));
			}))
			{
				continue;
			}
			Seen.Add(&Term);
			Visit(Term, Index);
		}
	}
}

void FEEGlossaryIndex::AppendNotes(const FString& SourceText, const FString& Culture, const FString& Namespace,
	const FString& TargetName, TArray<FString>& OutNotes) const
{
	ForEachMatch(SourceText, Namespace, TargetName, [&](const FEFGlossaryTerm& Term, int32)
	{
		FString Note = Term.Term;
		if (Term.bDoNotTranslate) { Note += TEXT(" (keep verbatim)"); }
		else if (const FString* Preferred = EELocGlossary::Approved(Term, Culture))
		{
			if (!Preferred->IsEmpty()) { Note += TEXT(" → ") + *Preferred; }
		}
		if (!Term.Definition.IsEmpty()) { Note += TEXT(" · ") + Term.Definition; }
		if (!Term.Notes.IsEmpty()) { Note += TEXT(" · ") + Term.Notes; }
		if (!Term.ForbiddenAlternatives.IsEmpty())
		{
			Note += TEXT(" · Avoid ") + FString::Join(Term.ForbiddenAlternatives, TEXT(", "));
		}
		OutNotes.AddUnique(MoveTemp(Note));
	});
}

void FEEGlossaryIndex::AppendTerms(const FEELocEntry& Entry, const FString& Culture, bool bAllTerms,
	TArray<FEEGlossaryItem>& OutTerms) const
{
	if (!Target.IsEmpty() && !Target.Equals(Entry.TargetName, ESearchCase::CaseSensitive)) return;
	const auto Collect = [&](const FEFGlossaryTerm& Term, int32)
	{
		FEEGlossaryItem& Item = OutTerms.AddDefaulted_GetRef();
		Item.Source = Term.Term;
		if (Term.bDoNotTranslate) Item.Preferred = Term.Term;
		else if (const auto* Preferred = EELocGlossary::Approved(Term, Culture)) Item.Preferred = *Preferred;
		TArray<FString> Parts;
		if (Term.bDoNotTranslate)
			Parts.Add(NSLOCTEXT("EELocGlossary", "Keep", "Keep verbatim").ToString());
		if (!Term.Definition.IsEmpty()) Parts.Add(Term.Definition);
		if (!Term.Notes.IsEmpty()) Parts.Add(Term.Notes);
		if (!Term.ForbiddenAlternatives.IsEmpty())
			Parts.Add(FText::Format(NSLOCTEXT("EELocGlossary", "Avoid", "Avoid {0}"),
				FText::FromString(FString::Join(Term.ForbiddenAlternatives, TEXT(", ")))).ToString());
		Item.Description = FString::Join(Parts, TEXT("  ·  "));
		TArray<FString> Scopes;
		for (FName Tag : Term.FeatureTags) Scopes.Add(Tag.ToString());
		Item.Scope = FString::Join(Scopes, TEXT(", "));
	};
	if (!bAllTerms)
	{
		ForEachMatch(Entry.SourceText, Entry.Namespace, Entry.TargetName, Collect);
		return;
	}
	for (const auto& Pair : ByInitial)
		for (const auto& Term : Pair.Value)
			Collect(Term, INDEX_NONE);
}

TArray<FEEGlossaryItem> FEEGlossaryValidationRule::GetTerms(const FEELocEntry& Entry, const FString& Culture, bool bAllTerms)
{
	TArray<FEEGlossaryItem> Items;
	if (!IsInGameThread()) return Items;
	for (const auto& Pair : EELocGlossary::FGlossaries::Get())
		Pair.Value.AppendTerms(Entry, Culture, bAllTerms, Items);
	Items.Sort([](const FEEGlossaryItem& A, const FEEGlossaryItem& B)
	{
		const int32 Order = A.Source.Compare(B.Source);
		return Order ? Order < 0 : A.Preferred < B.Preferred;
	});
	return Items;
}

void FEEGlossaryIndex::Validate(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, const FString& SourceText,
	const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const
{
	if (!Entry.IsValid() || TranslationText.IsEmpty()) { return; }
	TOptional<FString> Visible;
	ForEachMatch(SourceText, Entry->Namespace, Entry->TargetName, [&](const FEFGlossaryTerm& Term, int32 SourceStart)
	{
		if (!Visible.IsSet()) { Visible = EELocGlossary::VisibleText(TranslationText); }
		const FString Language = EELocGlossary::BaseLanguage(Culture);
		for (const FString& Forbidden : Term.ForbiddenAlternatives)
		{
			const int32 Start = EELocGlossary::FindTerm(Visible.GetValue(), Forbidden, Language);
			if (Start != INDEX_NONE)
			{
				FEELocIssue& Issue = OutIssues.Add_GetRef({Entry, Culture, TEXT("Glossary"), EEELocIssueSeverity::Error,
					FString::Printf(TEXT("Forbidden term '%s' used for '%s'."), *Forbidden, *Term.Term)});
				Issue.Start = Start;
				Issue.Length = Forbidden.Len();
			}
		}

		const FString* Preferred = Term.bDoNotTranslate ? &Term.Term : EELocGlossary::Approved(Term, Culture);
		if (Preferred && !Preferred->IsEmpty()
			&& EELocGlossary::FindTerm(Visible.GetValue(), *Preferred, Language, Term.bDoNotTranslate) == INDEX_NONE)
		{
			FEELocIssue& Issue = OutIssues.Add_GetRef({Entry, Culture, TEXT("Glossary"), EEELocIssueSeverity::Warning,
				Term.bDoNotTranslate ? FString::Printf(TEXT("Keep '%s' verbatim."), *Term.Term)
					: FString::Printf(TEXT("Preferred translation of '%s' is '%s'."), *Term.Term, **Preferred)});
			Issue.bSourceText = true;
			Issue.Start = SourceStart;
			Issue.Length = Term.Term.Len();
		}
	});
}

TArray<FString> FEEGlossaryValidationRule::GetNotes(const FString& SourceText, const FString& Culture,
	const FString& Namespace, const FString& TargetName)
{
	TArray<FString> Notes;
	if (IsInGameThread() && !SourceText.IsEmpty())
	{
		for (const auto& Pair : EELocGlossary::FGlossaries::Get())
		{
			Pair.Value.AppendNotes(SourceText, Culture, Namespace, TargetName, Notes);
		}
		Notes.Sort();
	}
	return Notes;
}

void FEEGlossaryValidationRule::ValidateTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture,
	const FString& SourceText, const FString& TranslationText, TArray<FEELocIssue>& OutIssues) const
{
	if (TranslationText.IsEmpty()) { return; }
	if (!IsInGameThread())
	{
		OutIssues.Add({Entry, Culture, GetRuleId(), EEELocIssueSeverity::Error, TEXT("Project glossary validation requires the game thread.")});
		return;
	}
	for (const auto& Pair : EELocGlossary::FGlossaries::Get())
	{
		Pair.Value.Validate(Entry, Culture, SourceText, TranslationText, OutIssues);
	}
}

#endif // WITH_EDITOR
