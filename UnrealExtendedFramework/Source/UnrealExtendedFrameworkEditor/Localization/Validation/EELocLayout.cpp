// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocLayout.h"

#if WITH_EDITOR

#include "EELocAssetIndex.h"
#include "EELocFormat.h"
#include "EELocalizationValidator.h"
#include "EFLocalizationLayoutProfiles.h"
#include "Containers/StringConv.h"
#include "Fonts/FontCache.h"
#include "Framework/Application/SlateApplication.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Rendering/SlateRenderer.h"
#include "UObject/SoftObjectPtr.h"
#include "Widgets/Text/STextBlock.h"

namespace EELocLayout
{
	static const TCHAR* Category(const FCulturePtr& Rules, int32 Count, bool bOrdinal)
	{
		switch (Rules->GetPluralForm(static_cast<double>(Count), bOrdinal ? ETextPluralType::Ordinal : ETextPluralType::Cardinal))
		{
		case ETextPluralForm::Zero: return TEXT("zero");
		case ETextPluralForm::One: return TEXT("one");
		case ETextPluralForm::Two: return TEXT("two");
		case ETextPluralForm::Few: return TEXT("few");
		case ETextPluralForm::Many: return TEXT("many");
		default: return TEXT("other");
		}
	}

	/** Follow the parser's selected branch without changing the editor's global culture. */
	static bool Render(const EELocFormat::FPattern& Pattern, int32 Index, const FEFLocalizationLayoutProfile& Profile,
		const FCulturePtr& Rules, const FString& Text, int32 Count, FString& Out, FString& Reason)
	{
		const EELocFormat::FExpression& Expression = Pattern.Expressions[Index];
		if (!Expression.Tags.IsEmpty())
		{
			Reason = TEXT("Rich text requires a project widget hook.");
			return false;
		}
		int32 Cursor = Expression.Start;
		for (const EELocFormat::FSpan& Span : Pattern.Spans)
		{
			if (Span.Start < Cursor) { continue; }
			if (Span.Start >= Expression.End) { break; }
			Out += Text.Mid(Cursor, Span.Start - Cursor);
			Cursor = Span.Start + Span.Length;
			if (!Span.bExpose) { continue; }

			const FString Token = Text.Mid(Span.Start, Span.Length);
			const auto* Argument = Expression.Arguments.FindByPredicate([&](const EELocFormat::FToken& Item)
			{
				return Item.Start == Span.Start && !Item.Branches.IsEmpty();
			});
			if (Argument)
			{
				if (!Token.Equals(TEXT("{Count}"), ESearchCase::CaseSensitive) || !Argument->Branches.Contains(TEXT("other")))
				{
					Reason = TEXT("Only {Count} plural and ordinal modifiers have layout samples.");
					return false;
				}
				const int32* Branch = Argument->Branches.Find(Category(Rules, Count, Argument->Value.EndsWith(TEXT("|ordinal("))));
				if (!Branch) { Branch = Argument->Branches.Find(TEXT("other")); }
				if (!Render(Pattern, *Branch, Profile, Rules, Text, Count, Out, Reason)) { return false; }
				Cursor = Argument->ModifierEnd;
			}
			else if (Token.Equals(TEXT("{Count}"), ESearchCase::CaseSensitive))
			{
				Out += FText::AsNumber(Count, nullptr, Rules).ToString();
			}
			else if (Token == TEXT("%%") || Token == TEXT("{{") || Token == TEXT("}}")
				|| Token[0] == TEXT('`') || Token[0] == TEXT('\\'))
			{
				Out.AppendChar(Token[1]);
			}
			else
			{
				// Do not execute a printf format string supplied by the translated archive.
				const FString* Value = Profile.TokenSamples.Find(Token);
				if (!Value || Value->IsEmpty())
				{
					Reason = FString::Printf(TEXT("Provide a display sample for %s."), *Token);
					return false;
				}
				Out += *Value;
			}
		}
		Out += Text.Mid(Cursor, Expression.End - Cursor);
		return true;
	}

	bool BuildSample(const FEFLocalizationLayoutProfile& Profile, const FString& Culture, const FString& Text,
		int32 Count, FString& OutSample, FString& OutReason)
	{
		OutSample.Reset();
		OutReason.Reset();
		const EELocFormat::FPattern Pattern(Text);
		const FCulturePtr Rules = FInternationalization::Get().GetCulture(Culture);
		if (!Rules || Text.IsEmpty() || !Pattern.Error.Message.IsEmpty())
		{
			OutReason = !Rules ? TEXT("Culture unavailable.") : TEXT("Missing or invalid text.");
			return false;
		}
		if (Render(Pattern, 0, Profile, Rules, Text, Count, OutSample, OutReason)) return true;
		OutSample.Reset();
		return false;
	}

	bool BuildSamples(const FEFLocalizationLayoutProfile& Profile, const FString& Culture, const FString& Text,
		TArray<FString>& OutSamples, FString& OutReason)
	{
		OutSamples.Reset();
		OutReason.Reset();
		const EELocFormat::FPattern Pattern(Text);
		if (Text.IsEmpty() || !Pattern.Error.Message.IsEmpty())
		{
			OutReason = TEXT("Missing or invalid text.");
			return false;
		}
		const FCulturePtr Rules = FInternationalization::Get().GetCulture(Culture);
		if (!Rules)
		{
			OutReason = TEXT("Culture unavailable.");
			return false;
		}
		const bool bCount = Text.Contains(TEXT("{Count}"), ESearchCase::CaseSensitive);
		if (bCount && Profile.CountSamples.IsEmpty())
		{
			OutReason = TEXT("Provide at least one Count sample.");
			return false;
		}
		const int32 NumSamples = bCount ? Profile.CountSamples.Num() : 1;
		for (int32 Index = 0; Index < NumSamples; ++Index)
		{
			FString Sample;
			const int32 Count = bCount ? Profile.CountSamples[Index] : 0;
			if (!Render(Pattern, 0, Profile, Rules, Text, Count, Sample, OutReason))
			{
				OutSamples.Reset();
				return false;
			}
			OutSamples.Add(MoveTemp(Sample));
		}
		return true;
	}

	struct FProfileIndex
	{
		// Font objects must stay reachable through reflected asset properties, never an untracked copy.
		TSoftObjectPtr<UEFLocalizationLayoutProfiles> Asset;
		FString Target;
		TMap<FString, TArray<int32>> ByKey;

		explicit FProfileIndex(UEFLocalizationLayoutProfiles& Profiles)
			: Asset(&Profiles), Target(Profiles.TargetName)
		{
			for (int32 Index = 0; Index < Profiles.Profiles.Num(); ++Index)
			{
				ByKey.FindOrAdd(Profiles.Profiles[Index].Key).Add(Index);
			}
		}
	};

	static TArray<FUsage> CollectUsages(const FEELocEntry& Entry, const FString& Culture, bool& bUnavailable)
	{
		TArray<FUsage> Result;
		if (!IsInGameThread()) return Result;
		using FProfiles = EELocValidation::TAssetIndex<UEFLocalizationLayoutProfiles, FProfileIndex>;
		for (const auto& Pair : FProfiles::Get())
		{
			const FProfileIndex& Index = Pair.Value;
			if (!Index.Target.IsEmpty() && !Index.Target.Equals(Entry.TargetName, ESearchCase::CaseSensitive)) continue;
			const TArray<int32>* Matches = Index.ByKey.Find(Entry.Key);
			if (!Matches) continue;
			UEFLocalizationLayoutProfiles* Asset = Index.Asset.LoadSynchronous();
			if (!Asset)
			{
				bUnavailable = true;
				continue;
			}
			for (int32 Position : *Matches)
			{
				if (!Asset->Profiles.IsValidIndex(Position)) continue;
				const FEFLocalizationLayoutProfile& Profile = Asset->Profiles[Position];
				if (!Profile.Namespace.Equals(Entry.Namespace, ESearchCase::CaseSensitive)
					|| !Profile.Key.Equals(Entry.Key, ESearchCase::CaseSensitive)
					|| (!Profile.Culture.IsEmpty() && Profile.Culture != Culture)) continue;
				FUsage& Match = Result.AddDefaulted_GetRef();
				Match.Asset.Reset(Asset);
				Match.Index = Position;
			}
		}
		return Result;
	}

	TArray<FUsage> FindUsages(const FEELocEntry& Entry, const FString& Culture)
	{
		bool bUnavailable = false;
		auto Matches = CollectUsages(Entry, Culture, bUnavailable);
		Matches.StableSort([](const FUsage& A, const FUsage& B)
		{
			if (A.Asset.Get() == B.Asset.Get()) return A.Index < B.Index;
			return A.Asset->GetPathName() < B.Asset->GetPathName();
		});
		return Matches;
	}

	int32 PreferredLength(const FEELocEntry& Entry, const FString& Culture)
	{
		int32 Limit = 0;
		for (const FUsage& Usage : FindUsages(Entry, Culture))
		{
			const int32 Value = Usage.Get()->PreferredLength;
			if (Value > 0 && (!Limit || Value < Limit)) Limit = Value;
		}
		return Limit;
	}

	FString ProviderContext(const FEELocEntry& Entry, const FString& Culture)
	{
		FString Hint;
		for (const FUsage& Usage : FindUsages(Entry, Culture))
		{
			const FString Value = Usage.Get()->ApprovedProviderContext.TrimStartAndEnd();
			if (Value.IsEmpty()) continue;
			if (Value.Len() > 256 || (!Hint.IsEmpty() && !Hint.Equals(Value, ESearchCase::CaseSensitive))) return FString();
			Hint = Value;
		}
		// Never truncate or concatenate ambiguous instructions sent to an external provider.
		return Hint;
	}

	uint32 MissingGlyph(const FSlateFontInfo& Font, const FString& Text)
	{
		const TSharedRef<FSlateFontCache> Cache = FSlateApplication::Get().GetRenderer()->GetFontCache();
		const auto Utf32 = StringCast<UTF32CHAR>(*Text, Text.Len());
		TSet<uint32> Checked;
		for (int32 Index = 0; Index < Utf32.Length(); ++Index)
		{
			const uint32 Code = Utf32.Get()[Index];
			// Line breaks, bidi controls, joiners and variation selectors do not have standalone glyphs.
			if (Code <= 0x20 || Code == 0x061C || Code == 0xFEFF || (Code >= 0x200B && Code <= 0x200F)
				|| (Code >= 0x2028 && Code <= 0x202E) || (Code >= 0x2060 && Code <= 0x206F)
				|| (Code >= 0xFE00 && Code <= 0xFE0F) || (Code >= 0xE0100 && Code <= 0xE01EF)
				|| Checked.Contains(Code)) continue;
			Checked.Add(Code);
			float Scale = 1.f;
			const FFontData& Face = Cache->GetFontDataForCodepoint(Font, Code, Scale);
			if (!Cache->CanLoadCodepoint(Face, Code, Font.FontFallback)) return Code;
		}
		return 0;
	}

	static FResult MeasureProfile(const FEFLocalizationLayoutProfile& Profile, const FString& Culture, const FString& Text)
	{
		const FString Usage = Profile.WidgetPath.IsEmpty() ? Profile.Key : Profile.WidgetPath;
		const FString Unavailable = Usage + TEXT(" · Not measured. ");
		if (!Profile.Font.FontObject || Profile.Font.Size <= 0 || Profile.MaxWidthPixels <= 0
			|| !FMath::IsFinite(Profile.Scale) || Profile.Scale < 0.01f || Profile.MaxLines < 1 || Profile.MaxLines > 100)
		{
			return {EState::NotMeasured, Unavailable + TEXT("Set a font, size, width, scale and line budget.")};
		}
		if (!FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer() || IsRunningCommandlet())
		{
			return {EState::NotMeasured, Unavailable + TEXT("A live Slate renderer is required.")};
		}
		TArray<FString> Samples;
		FString Reason;
		if (!BuildSamples(Profile, Culture, Text, Samples, Reason))
		{
			return {EState::NotMeasured, Unavailable + Reason};
		}

		// Slate shapes, wraps and measures. The reference block supplies the height of N unwrapped lines.
		const auto DesiredPixels = [&Profile](const FString& Value, bool bWrap)
		{
			const TSharedRef<STextBlock> Block = SNew(STextBlock)
				.Font(Profile.Font)
				.Text(FText::AsCultureInvariant(Value))
				.WrapTextAt(bWrap ? Profile.MaxWidthPixels / Profile.Scale : 0.f);
			Block->SlatePrepass(Profile.Scale);
			return FVector2D(Block->GetDesiredSize()) * Profile.Scale;
		};
		FString Reference = TEXT("M");
		for (int32 Line = 1; Line < Profile.MaxLines; ++Line) { Reference += TEXT("\nM"); }
		const double MaxHeight = DesiredPixels(Reference, false).Y;
		if (MaxHeight <= 0.0)
		{
			return {EState::NotMeasured, Unavailable + TEXT("Slate returned no line metrics.")};
		}
		for (const FString& Sample : Samples)
		{
			if (const uint32 Code = MissingGlyph(Profile.Font, Sample))
			{
				return {EState::NotMeasured, Unavailable + FString::Printf(TEXT("Missing glyph U+%04X."), Code)};
			}
			const FVector2D Size = DesiredPixels(Sample, Profile.bWrap);
			if (Size.Y <= 0.0 || Size.ContainsNaN())
			{
				return {EState::NotMeasured, Unavailable + TEXT("No text metrics for a sample.")};
			}
			if (Size.X > Profile.MaxWidthPixels + 0.5 || Size.Y > MaxHeight + 0.5)
			{
				return {EState::Overflow, FString::Printf(TEXT("%s · %.0f × %.0f px exceeds %d × %.0f px (%d lines)."),
					*Usage, Size.X, Size.Y, Profile.MaxWidthPixels, MaxHeight, Profile.MaxLines)};
			}
		}
		return {EState::Fits, Usage + TEXT(" · All samples fit.")};
	}

	FResult Measure(const FEELocEntry& Entry, const FString& Culture, const FString& Text)
	{
		if (!IsInGameThread()) { return {EState::NotMeasured, TEXT("Not measured. Game thread required.")}; }
		if (FEELocValidator::Get().GetUIValidationHook())
		{
			return {EState::NotMeasured, TEXT("Widget checks are handled by the project validation hook.")};
		}

		FResult Result{EState::NoProfile, TEXT("Not measured. No matching layout profile.")};
		bool bUnavailable = false;
		for (const FUsage& Match : CollectUsages(Entry, Culture, bUnavailable))
		{
			FResult Usage = MeasureProfile(*Match.Get(), Culture, Text);
			if (Usage.State == EState::Overflow) return Usage;
			if (Result.State != EState::NotMeasured) Result = MoveTemp(Usage);
		}
		if (bUnavailable) return {EState::NotMeasured, TEXT("Not measured. Could not load the layout profile asset.")};
		return Result;
	}
}

#endif // WITH_EDITOR
