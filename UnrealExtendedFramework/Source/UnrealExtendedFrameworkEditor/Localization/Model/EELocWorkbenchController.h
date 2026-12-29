// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#if WITH_EDITOR
#include "EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"

class FUICommandList;

/** Session decisions shared by the Slate views. No widget references or archive writes. */
class FEELocWorkbenchController
{
public:
	using FEntry = TSharedPtr<FEELocEntry>;
	void InstallSession(TSharedPtr<FEELocalizationSession> Next, TSharedPtr<FEELocReviewStore> Reviews,
		const FString& Target, const FString& PreferredCulture);
	bool IsDirty() const;
	bool Changed(const FEntry& Entry, const FString& Culture) const;
	bool CanEdit(const FEntry& Entry, const FString& Culture) const;
	FEntry Adjacent(const TArray<FEntry>& FilteredEntries, int32 Step, bool bPendingOnly) const;

	TSharedPtr<FUICommandList> Commands;
	TSharedPtr<FEELocalizationSession> Session = MakeShared<FEELocalizationSession>();
	TSharedPtr<FEELocReviewStore> ReviewStore = MakeShared<FEELocReviewStore>();
	FEntry SelectedEntry;
	FString SelectedTarget, SelectedCulture, CompareCulture;
	FString EditorText, NoteDraft;
	TMap<FString, TArray<FString>> History;
	uint64 EditRevision = 0;
};
#endif
