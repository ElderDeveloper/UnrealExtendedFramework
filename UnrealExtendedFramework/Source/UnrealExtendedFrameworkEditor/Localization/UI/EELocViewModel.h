// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#if WITH_EDITOR
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"
#include "Localization/Validation/EELocalizationValidator.h"

namespace EELocView
{
	/** A derived queue keeps the on-disk review states stable, including old approvals invalidated by Gather. */
	inline bool NeedsReview(const FEELocEntry& Entry, const FString& Culture, const FEELocReviewRecord& Review)
	{
		const auto* Cell = Entry.Translations.Find(Culture);
		return Cell && !Cell->Text.TrimStartAndEnd().IsEmpty() && !Review.IsApproved(Entry, Culture);
	}

	inline bool IsCultureVisible(const FEELocIssue& Issue, const FString& Culture)
	{
		return Issue.Culture.IsEmpty() || Issue.Culture == Culture;
	}

	/** Do not trust external validation rule offsets. FText/Slate indices count TCHARs. */
	inline FString Highlight(const FEELocIssue& Issue, const FString& Text)
	{
		return Issue.Start >= 0 && Issue.Length > 0 && Issue.Start <= Text.Len() - Issue.Length
			? Text.Mid(Issue.Start, Issue.Length) : FString();
	}

	/** UI undo covers only the current, unlocked text buffer. Session undo uses review history. */
	struct FTextHistory
	{
		TArray<FString> Previous;
		TArray<FString> Next;
		void Reset()
		{
			Previous.Reset();
			Next.Reset();
		}
		void Remember(const FString& Text)
		{
			Next.Reset();
			Previous.Add(Text);
			if (Previous.Num() > 100)
				Previous.RemoveAt(0);
		}
		bool Restore(bool bRedo, const FString& Current, FString& Result)
		{
			auto& From = bRedo ? Next : Previous;
			if (From.IsEmpty())
				return false;
			(bRedo ? Previous : Next).Add(Current);
			Result = From.Pop();
			return true;
		}
	};
}
#endif
