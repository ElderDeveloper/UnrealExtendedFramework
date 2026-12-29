// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class FEELocalizationSession;
struct FEELocEntry;

enum class EEELocReviewState : uint8
{
	None,
	Draft,
	MachineDraft,
	HumanReviewed,
	Locked,
	NeedsContext,
	NeedsNativeRewrite
};

struct UNREALEXTENDEDFRAMEWORKEDITOR_API FEELocReviewRecord
{
	EEELocReviewState State = EEELocReviewState::None;
	FString Reviewer;
	FString SourceTextAtReview;
	FString TranslationTextAtReview;
	TArray<FString> Comments;

	bool IsCurrent(const FEELocEntry& Entry, const FString& Culture) const;
	bool IsApproved(const FEELocEntry& Entry, const FString& Culture) const;
	bool operator==(const FEELocReviewRecord& Other) const;

	/** Locking is not an approval. Only restore a previously valid review on explicit unlock. */
	bool bReviewedBeforeLock = false;
};

/** Schema 2 records keep namespace, key, canonical metadata and culture separate. */
class UNREALEXTENDEDFRAMEWORKEDITOR_API FEELocReviewStore
{
public:
	static FString ReviewStateToString(EEELocReviewState State);
	static EEELocReviewState ReviewStateFromString(const FString& Text);

	bool Load(const FEELocalizationSession& Session, FString& OutError);
	bool HasUnsavedChanges() const { return bNeedsMigration || DirtyKeys.Num() != 0; }
	bool IsDirty(const FEELocEntry& Entry, const FString& Culture) const;
	const FString& GetMigrationNotice() const { return MigrationNotice; }
	const FString& GetFileRevision() const { return Revision; }
	const FString& GetFilePath() const { return FilePath; }

	FEELocReviewRecord GetSavedRecord(const FEELocEntry& Entry, const FString& Culture) const;
	FEELocReviewRecord GetRecord(const FEELocEntry& Entry, const FString& Culture) const;
	bool IsLocked(const FEELocEntry& Entry, const FString& Culture) const;
	bool SetState(const FEELocEntry& Entry, const FString& Culture, EEELocReviewState State,
		const FString& Reviewer, const FString& SourceTextAtReview);
	bool Unlock(const FEELocEntry& Entry, const FString& Culture);
	bool AddComment(const FEELocEntry& Entry, const FString& Culture, const FString& Comment);

private:
	friend class FEELocalizationSession;
	struct FRow
	{
		FString Namespace, Key, Metadata, Culture;
		FEELocReviewRecord Record;
	};

	static FString Cell(const FEELocEntry& Entry, const FString& Culture);
	bool Accepts(const FEELocEntry& Entry, const FString& Culture) const;
	void Update(const FEELocEntry& Entry, const FString& Culture, FEELocReviewRecord Record);
	bool Read(const FEELocalizationSession& Session, const FString& Path, FString& OutError);
	bool Write(const FEELocalizationSession& Session, const FString& Path, FString& OutError) const;
	void MarkSaved();

	FGuid Generation;
	TSet<const FEELocEntry*> Members;
	FString TargetId;
	FString FilePath;
	FString Revision;
	FString MigrationNotice;
	TMap<FString, FRow> Records;
	TMap<FString, FEELocReviewRecord> Originals;
	TMap<FString, FEELocReviewRecord> BeforeAutomaticDraft;
	TSet<FString> DirtyKeys;
	TMap<FString, FEELocReviewRecord> Unresolved;
	TSet<FString> Ambiguous;
	bool bNeedsMigration = false;
};

#endif // WITH_EDITOR
