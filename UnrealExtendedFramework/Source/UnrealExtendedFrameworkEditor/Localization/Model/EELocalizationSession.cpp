// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocalizationSession.h"

#if WITH_EDITOR

#include "EELocFileTransaction.h"
#include "Localization/Review/EELocReviewStore.h"
#include "HAL/FileManager.h"
#include "Internationalization/InternationalizationMetadata.h"
#include "Internationalization/InternationalizationManifest.h"
#include "Internationalization/InternationalizationArchive.h"
#include "LocalizationSettings.h"
#include "LocalizationTargetTypes.h"
#include "LocTextHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"

namespace EELocIdentity
{
	// Length-prefix each component so punctuation in an Unreal namespace/key never acts as a separator.
	FString Part(const FString& Text)
	{
		return FString::FromInt(Text.Len()) + TEXT(":") + Text;
	}

	FString Object(const TSharedPtr<FLocMetadataObject>& Metadata);
	FString Value(const TSharedPtr<FLocMetadataValue>& Item)
	{
		if (!Item) return TEXT("null");
		switch (Item->GetType())
		{
		case ELocMetadataType::Boolean: return Item->AsBool() ? TEXT("true") : TEXT("false");
		case ELocMetadataType::String: return TEXT("s") + Part(Item->AsString());
		case ELocMetadataType::Object: return Object(Item->AsObject());
		case ELocMetadataType::Array:
		{
			FString Result = TEXT("[");
			for (const auto& Child : Item->AsArray()) Result += Part(Value(Child));
			return Result + TEXT("]");
		}
		default: return TEXT("null");
		}
	}

	FString Object(const TSharedPtr<FLocMetadataObject>& Metadata)
	{
		if (!Metadata) return FString();
		TArray<FString> Keys;
		Metadata->Values.GetKeys(Keys);
		Keys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
		FString Result = TEXT("{");
		for (const FString& Key : Keys) Result += Part(Key) + Part(Value(Metadata->Values.FindChecked(Key)));
		return Result + TEXT("}");
	}
}

void FEELocEntry::AddSourceLocation(const FString& Location)
{
	if (Location.IsEmpty())
	{
		if (SourceType.IsEmpty()) SourceType = TEXT("Other");
		return;
	}
	if (!SourceLocations.ContainsByPredicate([&Location](const FString& Existing)
		{ return Existing.Equals(Location, ESearchCase::CaseSensitive); }))
		SourceLocations.Add(Location);
	if (!SourceLocation.IsEmpty()) return;
	SourceLocation = Location;
	if (Location.Contains(TEXT(" - line ")) || Location.Contains(TEXT(".cpp")) || Location.Contains(TEXT(".h(")) || Location.EndsWith(TEXT(".h")))
		SourceType = TEXT("C++");
	else
		SourceType = Location.StartsWith(TEXT("/")) ? TEXT("Asset") : TEXT("Other");
}

FString FEELocEntry::GetMetadataIdentity() const
{
	return EELocIdentity::Object(KeyMetadata);
}

FString FEELocEntry::MakeIdentity(const FString& Target, const FString& InNamespace,
	const FString& InKey, const FString& Metadata)
{
	// FString map lookup normally folds case. Hex keeps case-sensitive Unreal keys distinct.
	using EELocIdentity::Part;
	const FString Identity = Part(Target) + Part(InNamespace) + Part(InKey) + Part(Metadata);
	const FTCHARToUTF8 Bytes(*Identity);
	return BytesToHex(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
}

FString FEELocEntry::GetIdentity() const
{
	if (!CachedIdentity.IsEmpty()) return CachedIdentity;
	return MakeIdentity(TargetId.IsEmpty() ? TargetName : TargetId, Namespace, Key, GetMetadataIdentity());
}

void FEELocalizationSession::GetAvailableTargets(TArray<FString>& OutTargetNames)
{
	if (const ULocalizationTargetSet* GameTargetSet = ULocalizationSettings::GetGameTargetSet())
	{
		for (const TObjectPtr<ULocalizationTarget>& Target : GameTargetSet->TargetObjects)
		{
			if (Target)
			{
				OutTargetNames.Add(Target->Settings.Name);
			}
		}
	}
}

bool FEELocalizationSession::Open(const FString& InTargetName, FString& OutError, bool bAllowRecovery)
{
	return OpenFromDirectory(InTargetName, FPaths::ProjectContentDir() / TEXT("Localization") / InTargetName, OutError, bAllowRecovery);
}

bool FEELocalizationSession::OpenFromDirectory(const FString& InTargetName, const FString& TargetDirectory, FString& OutError, bool bAllowRecovery)
{
	// Resolve the target's cultures from the Localization Dashboard configuration.
	const ULocalizationTargetSet* GameTargetSet = ULocalizationSettings::GetGameTargetSet();
	const ULocalizationTarget* FoundTarget = nullptr;
	if (GameTargetSet)
	{
		for (const TObjectPtr<ULocalizationTarget>& Target : GameTargetSet->TargetObjects)
		{
			if (Target && Target->Settings.Name == InTargetName)
			{
				FoundTarget = Target;
				break;
			}
		}
	}

	if (!FoundTarget)
	{
		OutError = FString::Printf(TEXT("Localization target '%s' not found in the game target set."), *InTargetName);
		return false;
	}

	const FLocalizationTargetSettings& Settings = FoundTarget->Settings;
	if (!Settings.SupportedCulturesStatistics.IsValidIndex(Settings.NativeCultureIndex))
	{
		OutError = FString::Printf(TEXT("Target '%s' has no valid native culture."), *InTargetName);
		return false;
	}

	FEELocalizationSession Candidate;
	Candidate.TargetName = InTargetName;
	Candidate.TargetId = Settings.Guid.IsValid() ? Settings.Guid.ToString() : InTargetName;
	Candidate.Directory = FPaths::ConvertRelativePathToFull(TargetDirectory);
	FPaths::NormalizeDirectoryName(Candidate.Directory);
	Candidate.NativeCulture = Settings.SupportedCulturesStatistics[Settings.NativeCultureIndex].CultureName;
	for (int32 Index = 0; Index < Settings.SupportedCulturesStatistics.Num(); ++Index)
	{
		if (Index != Settings.NativeCultureIndex)
			Candidate.ForeignCultures.AddUnique(Settings.SupportedCulturesStatistics[Index].CultureName);
	}
	if (!Candidate.LoadFiles(OutError, bAllowRecovery)) return false;
	*this = MoveTemp(Candidate);
	return true;
}

FString FEELocalizationSession::ArchivePath(const FString& Culture) const
{
	return Directory / Culture / (TargetName + TEXT(".archive"));
}

bool FEELocalizationSession::LoadFiles(FString& OutError, bool bAllowRecovery)
{
	auto IsName = [](const FString& Name)
	{
		return !Name.IsEmpty() && Name != TEXT(".") && Name != TEXT("..") &&
			!Name.Contains(TEXT("/")) && !Name.Contains(TEXT("\\")) && !Name.Contains(TEXT(":"));
	};
	if (!IsName(TargetName) || !IsName(NativeCulture) ||
		ForeignCultures.ContainsByPredicate([&](const FString& Name)
			{ return !IsName(Name) || Name.Equals(NativeCulture, ESearchCase::IgnoreCase); }))
	{
		OutError = TEXT("Invalid localization target or language identifier.");
		return false;
	}
	if (!EELocPersistence::Recover(Directory, OutError, bAllowRecovery)) return false;
	FileRevisions.Add(Directory / (TargetName + TEXT(".manifest")));
	FileRevisions.Add(ArchivePath(NativeCulture));
	for (const FString& Culture : ForeignCultures) FileRevisions.Add(ArchivePath(Culture));
	for (auto& File : FileRevisions)
	{
		if (!EELocPersistence::Snapshot(File.Key, File.Value, OutError)) return false;
	}

	LocTextHelper = MakeShared<FLocTextHelper>(Directory, TargetName + TEXT(".manifest"),
		TargetName + TEXT(".archive"), NativeCulture, ForeignCultures, nullptr, ELocTextPlatformSplitMode::None);
	FText LoadError;
	if (!LocTextHelper->LoadAll(ELocTextHelperLoadFlags::Load, &LoadError))
	{
		OutError = FString::Printf(TEXT("Failed to load '%s': %s"), *TargetName, *LoadError.ToString());
		return false;
	}
	Generation = FGuid::NewGuid();
	// Contexts with the same archive identity share one editable cell. Keep their individual
	// usage locations, but never conflate different source texts or key metadata.
	TArray<FString> AllCultures = ForeignCultures;

	LocTextHelper->EnumerateSourceTexts([this, &AllCultures](TSharedRef<FManifestEntry> ManifestEntry) -> bool
	{
		TMap<FString, TSharedPtr<FEELocEntry>> ByIdentity;
		for (const FManifestContext& Context : ManifestEntry->Contexts)
		{
			TSharedPtr<FEELocEntry> Entry = MakeShared<FEELocEntry>();
			Entry->TargetName = TargetName;
			Entry->TargetId = TargetId;
			Entry->Generation = Generation;
			Entry->Namespace = ManifestEntry->Namespace.GetString();
			Entry->Key = Context.Key.GetString();
			Entry->SourceText = ManifestEntry->Source.Text;
			Entry->KeyMetadata = Context.KeyMetadataObj;
			Entry->CachedIdentity = Entry->GetIdentity();
			if (const auto* Previous = ByIdentity.Find(Entry->CachedIdentity))
			{
				(*Previous)->AddSourceLocation(Context.SourceLocation);
				continue;
			}
			ByIdentity.Add(Entry->CachedIdentity, Entry);
			Entry->AddSourceLocation(Context.SourceLocation);

			for (const FString& Culture : AllCultures)
			{
				RefreshEntryState(*Entry, Culture);
			}

			Members.Add(Entry.Get());
			Entries.Add(MoveTemp(Entry));
		}
		return true;
	}, /*bCheckDependencies*/ true);

	return true;
}

void FEELocalizationSession::Close()
{
	*this = FEELocalizationSession();
}

bool FEELocalizationSession::Contains(const TSharedPtr<FEELocEntry>& Entry) const
{
	return Entry && Entry->Generation == Generation && Members.Contains(Entry.Get());
}

bool FEELocalizationSession::IsDirty(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture) const
{
	const auto* Original = Originals.Find(Entry.Get());
	return Original && Original->Contains(Culture);
}

FEELocTranslation FEELocalizationSession::GetSavedTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture) const
{
	if (!Contains(Entry)) return {};
	if (const auto* ByCulture = Originals.Find(Entry.Get()))
		if (const FEELocTranslation* Saved = ByCulture->Find(Culture)) return *Saved;
	return Entry->Translations.FindRef(Culture);
}

void FEELocalizationSession::RefreshEntryState(FEELocEntry& Entry, const FString& Culture)
{
	FEELocTranslation Translation;

	const TSharedPtr<FArchiveEntry> ArchiveEntry = LocTextHelper->FindTranslation(
		Culture, FLocKey(Entry.Namespace), FLocKey(Entry.Key), Entry.KeyMetadata);

	if (!ArchiveEntry.IsValid() || ArchiveEntry->Translation.Text.IsEmpty())
	{
		Translation.State = EEELocEntryState::Missing;
	}
	else
	{
		Translation.Text = ArchiveEntry->Translation.Text;
		if (!ArchiveEntry->Source.Text.Equals(Entry.SourceText, ESearchCase::CaseSensitive))
		{
			Translation.State = EEELocEntryState::Stale;
			Translation.StaleSourceText = ArchiveEntry->Source.Text;
		}
		else if (Translation.Text.Equals(Entry.SourceText, ESearchCase::CaseSensitive))
		{
			Translation.State = EEELocEntryState::Identical;
		}
		else
		{
			Translation.State = EEELocEntryState::Translated;
		}
	}

	Entry.Translations.Add(Culture, MoveTemp(Translation));
}

int32 FEELocalizationSession::CountState(const FString& Culture, const EEELocEntryState State) const
{
	int32 Count = 0;
	for (const TSharedPtr<FEELocEntry>& Entry : Entries)
	{
		if (const FEELocTranslation* Translation = Entry->Translations.Find(Culture))
		{
			if (Translation->State == State)
			{
				++Count;
			}
		}
	}
	return Count;
}

bool FEELocalizationSession::SetTranslation(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, const FString& NewText, FString& OutError)
{
	if (!Contains(Entry) || !Entry->bReviewLoaded || Culture.Equals(NativeCulture, ESearchCase::IgnoreCase) ||
		!ForeignCultures.ContainsByPredicate([&Culture](const FString& Configured)
			{ return Configured.Equals(Culture, ESearchCase::CaseSensitive); }) || !Entry->Translations.Contains(Culture))
	{
		OutError = TEXT("The entry or language does not belong to the active target.");
		return false;
	}
	if (Entry->LockedCultures.Contains(Culture))
	{
		OutError = TEXT("This translation is locked. Unlock it explicitly before editing.");
		return false;
	}

	FEELocTranslation& Translation = Entry->Translations.FindChecked(Culture);
	if (Translation.Text.Equals(NewText, ESearchCase::CaseSensitive) && Translation.State != EEELocEntryState::Stale)
		return true;

	auto& ByCulture = Originals.FindOrAdd(Entry.Get());
	if (!ByCulture.Contains(Culture)) ByCulture.Add(Culture, Translation);
	const FEELocTranslation& Original = ByCulture.FindChecked(Culture);
	if (Original.Text.Equals(NewText, ESearchCase::CaseSensitive) &&
		!Translation.Text.Equals(NewText, ESearchCase::CaseSensitive))
	{
		Translation = Original;
		ByCulture.Remove(Culture);
		if (ByCulture.IsEmpty()) Originals.Remove(Entry.Get());
		return true;
	}
	Translation.bDirty = true;
	Translation.Text = NewText;
	Translation.StaleSourceText.Reset();
	Translation.State = NewText.IsEmpty() ? EEELocEntryState::Missing :
		(NewText.Equals(Entry->SourceText, ESearchCase::CaseSensitive) ? EEELocEntryState::Identical : EEELocEntryState::Translated);
	return true;
}

bool FEELocalizationSession::RevertCell(const TSharedPtr<FEELocEntry>& Entry, const FString& Culture, FEELocReviewStore& Reviews)
{
	if (!Contains(Entry) || !Reviews.Accepts(*Entry, Culture) || Reviews.IsLocked(*Entry, Culture)) return false;
	const bool bReviewChanged = Reviews.IsDirty(*Entry, Culture);
	if (!bReviewChanged && !IsDirty(Entry, Culture)) return false;
	if (auto* Values = Originals.Find(Entry.Get()))
	{
		if (const auto* Saved = Values->Find(Culture))
		{
			Entry->Translations.FindChecked(Culture) = *Saved;
			Values->Remove(Culture);
			if (Values->IsEmpty()) Originals.Remove(Entry.Get());
		}
	}
	Reviews.BeforeAutomaticDraft.Remove(Reviews.Cell(*Entry, Culture));
	if (bReviewChanged) Reviews.Update(*Entry, Culture, Reviews.GetSavedRecord(*Entry, Culture));
	return true;
}

bool FEELocalizationSession::SaveChanges(FEELocReviewStore& Reviews, FString& OutError)
{
	if (!IsOpen() || Reviews.Generation != Generation)
	{
		OutError = TEXT("The review file does not belong to the active session.");
		return false;
	}
	if (!HasUnsavedChanges() && !Reviews.HasUnsavedChanges()) return true;

	const FString Work = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Localization/Stage") / FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Work, true))
	{
		OutError = TEXT("Cannot create a staging directory at ") + Work;
		return false;
	}
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Work, false, true); };

	TMap<FString, FString> Staged, NextRevisions;
	TMap<FString, FString> Expected = FileRevisions;
	Expected.Add(Reviews.FilePath, Reviews.Revision);

	// Apply only pending cells to a fresh helper. A failed write cannot consume the user's edits.
	if (HasUnsavedChanges())
	{
		FLocTextHelper Writer(Directory, TargetName + TEXT(".manifest"), TargetName + TEXT(".archive"),
			NativeCulture, ForeignCultures, nullptr, ELocTextPlatformSplitMode::None);
		FText Error;
		if (!Writer.LoadAll(ELocTextHelperLoadFlags::Load, &Error))
		{
			OutError = Error.ToString();
			return false;
		}
		TSet<FString> ChangedCultures;
		for (const auto& Row : Originals)
		{
			const FEELocEntry& Entry = *Row.Key;
			for (const auto& Cell : Row.Value)
			{
				const FLocKey Namespace(Entry.Namespace), Key(Entry.Key);
				const FLocItem Source(Entry.SourceText), Translation(Entry.Translations.FindChecked(Cell.Key).Text);
				if (!Writer.UpdateTranslation(Cell.Key, Namespace, Key, Entry.KeyMetadata, Source, Translation) &&
					!Writer.AddTranslation(Cell.Key, Namespace, Key, Entry.KeyMetadata, Source, Translation, false))
				{
					OutError = FString::Printf(TEXT("Cannot stage %s, %s (%s)."), *Entry.Namespace, *Entry.Key, *Cell.Key);
					return false;
				}
				ChangedCultures.Add(Cell.Key);
			}
		}

		FLocTextHelper Verify(Directory, TargetName + TEXT(".manifest"), TargetName + TEXT(".archive"),
			NativeCulture, ForeignCultures, nullptr, ELocTextPlatformSplitMode::None);
		if (!Verify.LoadManifest(ELocTextHelperLoadFlags::Load, &Error))
		{
			OutError = Error.ToString();
			return false;
		}
		for (const FString& Culture : ChangedCultures)
		{
			const FString Copy = Work / (Culture + TEXT(".archive"));
			if (!Writer.SaveArchive(Culture, Copy, &Error) || !Verify.LoadArchive(Culture, Copy, ELocTextHelperLoadFlags::Load, &Error))
			{
				OutError = Error.ToString();
				return false;
			}
			Staged.Add(ArchivePath(Culture), Copy);
		}
		for (const auto& Row : Originals)
		{
			const FEELocEntry& Entry = *Row.Key;
			for (const auto& Cell : Row.Value)
			{
				const auto Loaded = Verify.FindTranslation(Cell.Key, FLocKey(Entry.Namespace), FLocKey(Entry.Key), Entry.KeyMetadata);
				if (!Loaded || !Loaded->Translation.Text.Equals(Entry.Translations.FindChecked(Cell.Key).Text, ESearchCase::CaseSensitive)
					|| !Loaded->Source.Text.Equals(Entry.SourceText, ESearchCase::CaseSensitive))
				{
					OutError = TEXT("Archive verification failed for ") + Entry.Key;
					return false;
				}
			}
		}
	}
	if (Reviews.HasUnsavedChanges())
	{
		const FString Copy = Work / TEXT("review.json");
		if (!Reviews.Write(*this, Copy, OutError)) return false;
		Staged.Add(Reviews.FilePath, Copy);
	}
	for (const auto& File : Staged)
	{
		if (!EELocPersistence::Snapshot(File.Value, NextRevisions.Add(File.Key), OutError)) return false;
	}
#if WITH_DEV_AUTOMATION_TESTS
	if (SimulatedFailureIndex != INDEX_NONE)
	{
		return EELocPersistence::CommitWithFailure(Directory, Staged, Expected, SimulatedFailureIndex, OutError);
	}
#endif
	if (!EELocPersistence::Commit(Directory, Staged, Expected, OutError)) return false;

	for (const auto& Next : NextRevisions)
	{
		if (Next.Key == Reviews.FilePath) Reviews.Revision = Next.Value;
		else FileRevisions.Add(Next.Key, Next.Value);
	}
	Reviews.MarkSaved();
	for (auto& Entry : Entries)
	{
		if (const auto* Changes = Originals.Find(Entry.Get()))
			for (const auto& Cell : *Changes) Entry->Translations.FindChecked(Cell.Key).bDirty = false;
	}
	Originals.Reset();
	return true;
}

#endif // WITH_EDITOR
