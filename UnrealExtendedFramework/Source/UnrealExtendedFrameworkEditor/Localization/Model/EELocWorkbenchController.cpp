// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocWorkbenchController.h"

#if WITH_EDITOR
void FEELocWorkbenchController::InstallSession(TSharedPtr<FEELocalizationSession> Next, TSharedPtr<FEELocReviewStore> Reviews,
	const FString& Target, const FString& PreferredCulture)
{
	check(Next && Reviews);
	Session = MoveTemp(Next);
	ReviewStore = MoveTemp(Reviews);
	SelectedTarget = Target;
	const auto& Cultures = Session->GetForeignCultures();
	SelectedCulture = Cultures.Contains(PreferredCulture) ? PreferredCulture : (Cultures.IsEmpty() ? FString() : Cultures[0]);
	SelectedEntry.Reset();
	NoteDraft.Reset();
	EditorText.Reset();
	CompareCulture.Reset();
	History.Reset();
	++EditRevision;
}

bool FEELocWorkbenchController::CanEdit(const FEntry& Entry, const FString& Culture) const
{
	return Session->Contains(Entry) && Session->GetForeignCultures().Contains(Culture) && Entry->Translations.Contains(Culture) &&
	       !ReviewStore->IsLocked(*Entry, Culture);
}

bool FEELocWorkbenchController::Changed(const FEntry& Entry, const FString& Culture) const
{
	return Session->IsDirty(Entry, Culture) || ReviewStore->IsDirty(*Entry, Culture) || ReviewStore->HasPendingMapping(*Entry, Culture);
}

bool FEELocWorkbenchController::IsDirty() const
{
	return Session->HasUnsavedChanges() || ReviewStore->HasUnsavedChanges() || !NoteDraft.TrimStartAndEnd().IsEmpty() ||
	       (SelectedEntry && !EditorText.Equals(SelectedEntry->Translations.FindRef(SelectedCulture).Text, ESearchCase::CaseSensitive));
}

FEELocWorkbenchController::FEntry FEELocWorkbenchController::Adjacent(const TArray<FEntry>& FilteredEntries, int32 Step, bool bPendingOnly) const
{
	if (FilteredEntries.IsEmpty() || (Step != -1 && Step != 1)) return nullptr;
	const int32 Count = FilteredEntries.Num();
	int32 Start = FilteredEntries.IndexOfByKey(SelectedEntry);
	if (Start == INDEX_NONE && Step < 0)
		Start = 0;
	FEntry Next;
	for (int32 I = 1; I <= Count; ++I)
	{
		const auto& Row = FilteredEntries[(Start + 2 * Count + I * Step) % Count];
		if (Row == SelectedEntry)
			continue;
		if (!bPendingOnly || (CanEdit(Row, SelectedCulture) && !ReviewStore->Peek(*Row, SelectedCulture).IsApproved(*Row, SelectedCulture)))
		{
			Next = Row;
			break;
		}
	}
	return Next;
}
#endif
