// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#if WITH_EDITOR
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"

/** Local, untrusted recovery data. Never grants approvals, unlocks or direct write access to project files. */
struct FEELocDraftSnapshot
{
	struct FCell
	{
		FString Identity, Culture, Label, Source, Base, Text, Provider;
		TArray<FString> Comments;
		EEELocReviewState State = EEELocReviewState::None;
		bool bMapping = false;
		bool bEditText = false;
		bool bEditState = false;

		bool Conflicts(const FEELocTranslation& Live) const;
	};
	FString Target, Utc;
	TArray<FCell> Cells;

	static FString Folder(const FString& TargetId);
	static bool Capture(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, FEELocDraftSnapshot& Out,
		const TSharedPtr<FEELocEntry>& Active = nullptr, const FString& Culture = FString(),
		const FString& Buffer = FString(), const FString& Note = FString());
	bool Save(const FString& File) const;
	bool Load(const FString& File, const FString& ExpectedTarget);
};
#endif
