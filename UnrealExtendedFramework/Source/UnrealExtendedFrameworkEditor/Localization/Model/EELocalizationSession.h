// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

class FLocTextHelper;
class FLocMetadataObject;
class FEELocReviewStore;

enum class EEELocEntryState : uint8
{
	Missing,
	Stale,
	Identical,
	Translated
};

struct FEELocTranslation
{
	FString Text;
	EEELocEntryState State = EEELocEntryState::Missing;
	FString StaleSourceText;
	bool bDirty = false;
};

/** The durable identity outlives this row. Session generation and membership only authorize live edits. */
struct UNREALEXTENDEDFRAMEWORKEDITOR_API FEELocEntry
{
	FString TargetName;
	FString TargetId;
	FString Namespace;
	FString Key;
	FString SourceText;
	FString SourceLocation;
	/** All distinct gather contexts for this exact manifest source, key and metadata. */
	TArray<FString> SourceLocations;
	void AddSourceLocation(const FString& Location);
	FString SourceType;
	TSharedPtr<FLocMetadataObject> KeyMetadata;
	TMap<FString, FEELocTranslation> Translations;

	FString GetIdentity() const;
	FString GetMetadataIdentity() const;
	static FString MakeIdentity(const FString& Target, const FString& Namespace, const FString& Key, const FString& Metadata);

private:
	friend class FEELocalizationSession;
	friend class FEELocReviewStore;
	friend class FEELocSearchBenchmark;
	FGuid Generation;
	FString CachedIdentity;
	mutable bool bReviewLoaded = false;
	mutable TSet<FString> LockedCultures;
};

/** The helper holds the last persisted archive. Pending changes live in rows until a verified save. */
class UNREALEXTENDEDFRAMEWORKEDITOR_API FEELocalizationSession
{
public:
	static void GetAvailableTargets(TArray<FString>& OutTargetNames);
	bool Open(const FString& TargetName, FString& OutError, bool bAllowRecovery = true);
	bool OpenFromDirectory(const FString& TargetName, const FString& TargetDirectory, FString& OutError, bool bAllowRecovery = true);
	void Close();

	bool IsOpen() const { return LocTextHelper.IsValid(); }
	const FString& GetTargetName() const { return TargetName; }
	const FString& GetTargetDirectory() const { return Directory; }
	const FString& GetTargetId() const { return TargetId; }
	const FString& GetNativeCulture() const { return NativeCulture; }
	const TArray<FString>& GetForeignCultures() const { return ForeignCultures; }
	const TArray<TSharedPtr<FEELocEntry>>& GetEntries() const { return Entries; }
	const TMap<FString, FString>& GetFileRevisions() const { return FileRevisions; }
	bool HasUnsavedChanges() const { return Originals.Num() != 0; }
	bool IsDirty(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture) const;
	FEELocTranslation GetSavedTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture) const;
	bool Contains(const TSharedPtr<FEELocEntry>& Entry) const;
	int32 CountState(const FString& Culture, EEELocEntryState State) const;

	bool SetTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, const FString& NewText, FString& OutError);
	/** Restore the complete pre-edit cell, including its original review and stale source. */
	bool RevertCell(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, FEELocReviewStore& Reviews);
	bool SaveChanges(FEELocReviewStore& Reviews, FString& OutError);

private:
	friend class FEELocReviewStore;
	friend class FEELocSearchBenchmark;
	friend struct FEELocPersistenceFixture;
	friend struct FEELocDraftSnapshot;
	friend class FEELocQualityParityTest;
#if WITH_DEV_AUTOMATION_TESTS
	int32 SimulatedFailureIndex = INDEX_NONE;
#endif
	bool LoadFiles(FString& OutError, bool bAllowRecovery = true);
	void RefreshEntryState(FEELocEntry& Entry, const FString& Culture);
	FString ArchivePath(const FString& Culture) const;

	TSharedPtr<FLocTextHelper> LocTextHelper;
	TArray<TSharedPtr<FEELocEntry>> Entries;
	TSet<const FEELocEntry*> Members;
	TMap<const FEELocEntry*, TMap<FString, FEELocTranslation>> Originals;
	TMap<FString, FString> FileRevisions;
	FGuid Generation;
	FString Directory;
	FString TargetName;
	FString TargetId;
	FString NativeCulture;
	TArray<FString> ForeignCultures;
};

#endif // WITH_EDITOR
