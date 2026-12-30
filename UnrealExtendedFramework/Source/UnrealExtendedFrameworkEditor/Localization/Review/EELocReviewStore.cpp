// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocReviewStore.h"

#if WITH_EDITOR

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Model/EELocFileTransaction.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString FEELocReviewStore::ReviewStateToString(const EEELocReviewState State)
{
	switch (State)
	{
	case EEELocReviewState::Draft: return TEXT("Draft");
	case EEELocReviewState::MachineDraft: return TEXT("MachineDraft");
	case EEELocReviewState::HumanReviewed: return TEXT("HumanReviewed");
	case EEELocReviewState::Locked: return TEXT("Locked");
	case EEELocReviewState::NeedsContext: return TEXT("NeedsContext");
	case EEELocReviewState::NeedsNativeRewrite: return TEXT("NeedsNativeRewrite");
	default: return TEXT("None");
	}
}

EEELocReviewState FEELocReviewStore::ReviewStateFromString(const FString& Text)
{
	if (Text == TEXT("Draft")) { return EEELocReviewState::Draft; }
	if (Text == TEXT("MachineDraft")) { return EEELocReviewState::MachineDraft; }
	if (Text == TEXT("HumanReviewed")) { return EEELocReviewState::HumanReviewed; }
	if (Text == TEXT("Locked")) { return EEELocReviewState::Locked; }
	if (Text == TEXT("NeedsContext")) { return EEELocReviewState::NeedsContext; }
	if (Text == TEXT("NeedsNativeRewrite")) { return EEELocReviewState::NeedsNativeRewrite; }
	return EEELocReviewState::None;
}

namespace EELocReview
{
	bool ReadRecord(const TSharedPtr<FJsonObject>& Object, FEELocReviewRecord& Record)
	{
		FString State;
		if (!Object || !Object->TryGetStringField(TEXT("state"), State)) return false;
		Record.State = FEELocReviewStore::ReviewStateFromString(State);
		if (!State.Equals(FEELocReviewStore::ReviewStateToString(Record.State), ESearchCase::CaseSensitive)) return false;
		auto OptionalString = [&Object](const TCHAR* Name, FString& Value)
		{
			return !Object->HasField(Name) || (Object->HasTypedField<EJson::String>(Name) && Object->TryGetStringField(Name, Value));
		};
		if (!OptionalString(TEXT("reviewer"), Record.Reviewer) ||
			!OptionalString(TEXT("sourceAtReview"), Record.SourceTextAtReview) ||
			!OptionalString(TEXT("translationAtReview"), Record.TranslationTextAtReview)) return false;
		if (Object->HasField(TEXT("reviewedBeforeLock")) &&
			!Object->TryGetBoolField(TEXT("reviewedBeforeLock"), Record.bReviewedBeforeLock)) return false;
		if (Object->HasField(TEXT("comments")))
		{
			const TArray<TSharedPtr<FJsonValue>>* Comments = nullptr;
			if (!Object->TryGetArrayField(TEXT("comments"), Comments)) return false;
			for (const auto& Comment : *Comments)
			{
				if (!Comment || Comment->Type != EJson::String) return false;
				Record.Comments.Add(Comment->AsString());
			}
		}
		if (Object->HasField(TEXT("history")))
		{
			const TArray<TSharedPtr<FJsonValue>>* Events = nullptr;
			if (!Object->TryGetArrayField(TEXT("history"), Events)) return false;
			for (const auto& Value : *Events)
			{
				if (!Value || Value->Type != EJson::Object) return false;
				const auto Item = Value->AsObject();
				auto& Event = Record.History.AddDefaulted_GetRef();
				if (!Item || !Item->TryGetStringField(TEXT("utc"), Event.Utc) ||
					!Item->TryGetStringField(TEXT("action"), Event.Action) || !Item->TryGetStringField(TEXT("actor"), Event.Actor) ||
					!Item->TryGetStringField(TEXT("state"), Event.State) || !Item->TryGetStringField(TEXT("source"), Event.Source) ||
					!Item->TryGetStringField(TEXT("text"), Event.Text) || !Item->TryGetStringField(TEXT("provider"), Event.Provider)) return false;
			}
		}
		return true;
	}

	void RecordEvent(FEELocReviewRecord& Record, const FString& Action, const FString& Source, const FString& Text,
		const FString& Provider = FString())
	{
		auto& Event = Record.History.AddDefaulted_GetRef();
		Event.Utc = FDateTime::UtcNow().ToIso8601();
		Event.Action = Action;
		Event.Actor = FPlatformProcess::UserName();
		Event.State = FEELocReviewStore::ReviewStateToString(Record.State);
		Event.Source = Source;
		Event.Text = Text;
		Event.Provider = Provider;
	}

	TSharedRef<FJsonObject> WriteRecord(const FEELocReviewRecord& Record)
	{
		const auto Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("state"), FEELocReviewStore::ReviewStateToString(Record.State));
		Object->SetStringField(TEXT("reviewer"), Record.Reviewer);
		Object->SetStringField(TEXT("sourceAtReview"), Record.SourceTextAtReview);
		Object->SetStringField(TEXT("translationAtReview"), Record.TranslationTextAtReview);
		if (Record.bReviewedBeforeLock) Object->SetBoolField(TEXT("reviewedBeforeLock"), true);
		TArray<TSharedPtr<FJsonValue>> Comments;
		for (const FString& Comment : Record.Comments) Comments.Add(MakeShared<FJsonValueString>(Comment));
		Object->SetArrayField(TEXT("comments"), Comments);
		if (!Record.History.IsEmpty())
		{
			TArray<TSharedPtr<FJsonValue>> Events;
			for (const auto& Event : Record.History)
			{
				const auto Item = MakeShared<FJsonObject>();
				Item->SetStringField(TEXT("utc"), Event.Utc);
				Item->SetStringField(TEXT("action"), Event.Action);
				Item->SetStringField(TEXT("actor"), Event.Actor);
				Item->SetStringField(TEXT("state"), Event.State);
				Item->SetStringField(TEXT("source"), Event.Source);
				Item->SetStringField(TEXT("text"), Event.Text);
				Item->SetStringField(TEXT("provider"), Event.Provider);
				Events.Add(MakeShared<FJsonValueObject>(Item));
			}
			Object->SetArrayField(TEXT("history"), Events);
		}
		return Object;
	}
}

bool FEELocReviewRecord::IsCurrent(const FEELocEntry& Entry, const FString& Culture) const
{
	const auto* Translation = Entry.Translations.Find(Culture);
	return Translation && !Translation->Text.IsEmpty() && Translation->State != EEELocEntryState::Stale &&
		Entry.SourceText.Equals(SourceTextAtReview, ESearchCase::CaseSensitive) &&
		Translation->Text.Equals(TranslationTextAtReview, ESearchCase::CaseSensitive);
}

bool FEELocReviewRecord::IsApproved(const FEELocEntry& Entry, const FString& Culture) const
{
	return (State == EEELocReviewState::HumanReviewed || (State == EEELocReviewState::Locked && bReviewedBeforeLock)) &&
		IsCurrent(Entry, Culture);
}

bool FEELocReviewRecord::operator==(const FEELocReviewRecord& Other) const
{
	if (History != Other.History || State != Other.State || bReviewedBeforeLock != Other.bReviewedBeforeLock ||
		!Reviewer.Equals(Other.Reviewer, ESearchCase::CaseSensitive) ||
		!SourceTextAtReview.Equals(Other.SourceTextAtReview, ESearchCase::CaseSensitive) ||
		!TranslationTextAtReview.Equals(Other.TranslationTextAtReview, ESearchCase::CaseSensitive) ||
		Comments.Num() != Other.Comments.Num()) return false;
	for (int32 Index = 0; Index < Comments.Num(); ++Index)
		if (!Comments[Index].Equals(Other.Comments[Index], ESearchCase::CaseSensitive)) return false;
	return true;
}

FString FEELocReviewStore::Cell(const FEELocEntry& Entry, const FString& Culture)
{
	return Entry.GetIdentity() + TEXT("@") + Culture;
}

bool FEELocReviewStore::Accepts(const FEELocEntry& Entry, const FString& Culture) const
{
	return Generation.IsValid() && Generation == Entry.Generation && Members.Contains(&Entry) && Entry.Translations.Contains(Culture);
}

bool FEELocReviewStore::Load(const FEELocalizationSession& Session, FString& OutError)
{
	if (!Session.IsOpen())
	{
		OutError = TEXT("Open a localization target before loading reviews.");
		return false;
	}
	FEELocReviewStore Candidate;
	Candidate.FilePath = Session.Directory / (Session.TargetName + TEXT(".review.json"));
	Candidate.Generation = Session.Generation;
	Candidate.Members = Session.Members;
	Candidate.TargetId = Session.TargetId;
	if (!EELocPersistence::Snapshot(Candidate.FilePath, Candidate.Revision, OutError)) return false;
	if (IFileManager::Get().FileExists(*Candidate.FilePath) && !Candidate.Read(Session, Candidate.FilePath, OutError)) return false;

	// Install locks only after the whole sidecar has been parsed. Swapping sessions keeps these rows intact.
	*this = MoveTemp(Candidate);
	for (const auto& Entry : Session.GetEntries())
	{
		Entry->LockedCultures.Reset();
		Entry->bReviewLoaded = true;
		if (Records.IsEmpty() && Ambiguous.IsEmpty()) continue;
		for (const FString& Culture : Session.GetForeignCultures())
		{
			const FString Id = Cell(*Entry, Culture);
			const auto* Row = Records.Find(Id);
			if (Ambiguous.Contains(Id) || (Row && Row->Record.State == EEELocReviewState::Locked))
				Entry->LockedCultures.Add(Culture);
		}
	}
	return true;
}

bool FEELocReviewStore::Read(const FEELocalizationSession& Session, const FString& Path, FString& OutError)
{
	using namespace EELocReview;
	auto Invalid = [&]()
	{
		OutError = TEXT("Invalid or incompatible localization review file. Original preserved at ") + Path;
		return false;
	};
	FString Json;
	TSharedPtr<FJsonObject> Root;
	if (!FFileHelper::LoadFileToString(Json, *Path) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root) return Invalid();

	double Schema = 1; // Original sidecars omitted the schema field.
	if (Root->HasField(TEXT("schemaVersion")) && (!Root->HasTypedField<EJson::Number>(TEXT("schemaVersion")) ||
		!Root->TryGetNumberField(TEXT("schemaVersion"), Schema) || (Schema != 1 && Schema != 2))) return Invalid();
	if (Schema == 2)
	{
		FString Target;
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		if (!Root->TryGetStringField(TEXT("targetId"), Target) || !Target.Equals(TargetId, ESearchCase::CaseSensitive) ||
			!Root->TryGetArrayField(TEXT("entries"), Rows)) return Invalid();

		for (const auto& Value : *Rows)
		{
			if (!Value || Value->Type != EJson::Object) return Invalid();
			const auto Object = Value->AsObject();
			FRow Row;
			if (!ReadRecord(Object, Row.Record) || !Object->TryGetStringField(TEXT("namespace"), Row.Namespace) ||
				!Object->TryGetStringField(TEXT("key"), Row.Key) || !Object->TryGetStringField(TEXT("metadata"), Row.Metadata) ||
				!Object->TryGetStringField(TEXT("culture"), Row.Culture) || Row.Culture.IsEmpty()) return Invalid();
			const FString Id = FEELocEntry::MakeIdentity(TargetId, Row.Namespace, Row.Key, Row.Metadata) + TEXT("@") + Row.Culture;
			if (Records.Contains(Id)) return Invalid();
			Records.Add(Id, MoveTemp(Row));
		}
	}
	else
	{
		bNeedsMigration = true;
	}

	// Never split a v1 key at punctuation. Recreate it from each candidate and require a unique match.
	const TCHAR* LegacyName = bNeedsMigration ? TEXT("entries") : TEXT("unresolved");
	if (bNeedsMigration || Root->HasField(LegacyName))
	{
		const TSharedPtr<FJsonObject>* Legacy = nullptr;
		if (!Root->TryGetObjectField(LegacyName, Legacy)) return Invalid();
		for (const auto& Pair : (*Legacy)->Values)
		{
			FEELocReviewRecord Record;
			if (!Pair.Value || Pair.Value->Type != EJson::Object || !ReadRecord(Pair.Value->AsObject(), Record)) return Invalid();
			Unresolved.Add(FString(Pair.Key.Len(), *Pair.Key), MoveTemp(Record));
		}
	}
	if (!Unresolved.IsEmpty())
	{
		TMap<FString, TMap<FString, FRow>> Matches;
		for (const auto& Entry : Session.GetEntries())
		{
			for (const FString& Culture : Session.GetForeignCultures())
			{
				const FString Legacy = Entry->Namespace + TEXT(",") + Entry->Key + TEXT("@") + Culture;
				if (const auto* Record = Unresolved.Find(Legacy))
					Matches.FindOrAdd(Legacy).Add(Cell(*Entry, Culture),
						FRow{Entry->Namespace, Entry->Key, Entry->GetMetadataIdentity(), Culture, *Record});
			}
		}
		int32 Conflicts = 0;
		for (auto& Match : Matches)
		{
			const auto First = Match.Value.CreateConstIterator();
			if (Match.Value.Num() == 1 && !Records.Contains(First.Key()))
			{
				Records.Add(First.Key(), First.Value());
				Unresolved.Remove(Match.Key);
				bNeedsMigration = true;
			}
			else
			{
				++Conflicts;
				for (const auto& Row : Match.Value) Ambiguous.Add(Row.Key);
			}
		}
		if (Unresolved.Num() > 0)
		{
			MigrationNotice = FString::Printf(TEXT("Review migration retained %d ambiguous and %d unmatched records in 'unresolved'. Ambiguous cells are read-only."),
				Conflicts, Unresolved.Num() - Conflicts);
		}
	}
	return true;
}

bool FEELocReviewStore::Write(const FEELocalizationSession& Session, const FString& Path, FString& OutError) const
{
	const auto Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("schemaVersion"), 2);
	Root->SetStringField(TEXT("targetId"), TargetId);
	TArray<FString> Keys;
	Records.GetKeys(Keys);
	Keys.Sort();
	TArray<TSharedPtr<FJsonValue>> Rows;
	for (const FString& Key : Keys)
	{
		const FRow& Row = Records.FindChecked(Key);
		auto Object = EELocReview::WriteRecord(Row.Record);
		Object->SetStringField(TEXT("namespace"), Row.Namespace);
		Object->SetStringField(TEXT("key"), Row.Key);
		Object->SetStringField(TEXT("metadata"), Row.Metadata);
		Object->SetStringField(TEXT("culture"), Row.Culture);
		Rows.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(TEXT("entries"), Rows);
	if (!Unresolved.IsEmpty())
	{
		auto Legacy = MakeShared<FJsonObject>();
		Keys.Reset();
		Unresolved.GetKeys(Keys);
		Keys.Sort();
		for (const FString& Key : Keys) Legacy->SetObjectField(Key, EELocReview::WriteRecord(Unresolved.FindChecked(Key)));
		Root->SetObjectField(TEXT("unresolved"), Legacy);
	}

	FString Json;
	if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json)) ||
		!FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = TEXT("Cannot stage review data at ") + Path;
		return false;
	}
	FEELocReviewStore Verify;
	Verify.TargetId = TargetId;
	if (!Verify.Read(Session, Path, OutError)) return false;
	if (Verify.Records.Num() != Records.Num() || !Verify.Unresolved.OrderIndependentCompareEqual(Unresolved))
	{
		OutError = TEXT("Review file changed during verification.");
		return false;
	}
	for (const auto& Row : Records)
	{
		const auto* Loaded = Verify.Records.Find(Row.Key);
		if (!Loaded || !(Loaded->Record == Row.Value.Record))
		{
			OutError = TEXT("A review record did not round-trip correctly.");
			return false;
		}
	}
	return true;
}

void FEELocReviewStore::MarkSaved()
{
	bNeedsMigration = false;
	Originals.Reset();
	BeforeAutomaticDraft.Reset();
	DirtyKeys.Reset();
	Assignments.Reset();
}

bool FEELocReviewStore::IsDirty(const FEELocEntry& Entry, const FString& Culture) const
{
	return !DirtyKeys.IsEmpty() && Accepts(Entry, Culture) && DirtyKeys.Contains(Cell(Entry, Culture));
}

FEELocReviewRecord FEELocReviewStore::GetRecord(const FEELocEntry& Entry, const FString& Culture) const
{
	return Peek(Entry, Culture);
}

const FEELocReviewRecord& FEELocReviewStore::Peek(const FEELocEntry& Entry, const FString& Culture) const
{
	static const FEELocReviewRecord Empty;
	if (!Records.IsEmpty() && Accepts(Entry, Culture))
		if (const FRow* Row = Records.Find(Cell(Entry, Culture))) return Row->Record;
	return Empty;
}

FEELocReviewRecord FEELocReviewStore::GetSavedRecord(const FEELocEntry& Entry, const FString& Culture) const
{
	if (Accepts(Entry, Culture))
		if (const auto* Original = Originals.Find(Cell(Entry, Culture))) return *Original;
	return GetRecord(Entry, Culture);
}

bool FEELocReviewStore::IsLocked(const FEELocEntry& Entry, const FString& Culture) const
{
	return Accepts(Entry, Culture) && Entry.LockedCultures.Contains(Culture);
}

void FEELocReviewStore::Update(const FEELocEntry& Entry, const FString& Culture, FEELocReviewRecord Record)
{
	const FString Id = Cell(Entry, Culture);
	if (!Originals.Contains(Id)) Originals.Add(Id, GetRecord(Entry, Culture));
	if (Originals.FindChecked(Id) == Record)
	{
		Originals.Remove(Id);
		DirtyKeys.Remove(Id);
	}
	else DirtyKeys.Add(Id, TPair<const FEELocEntry*, FString>(&Entry, Culture));

	if (Record.State == EEELocReviewState::Locked) Entry.LockedCultures.Add(Culture);
	else Entry.LockedCultures.Remove(Culture);

	if (Record == FEELocReviewRecord()) Records.Remove(Id);
	else Records.Add(Id, FRow{Entry.Namespace, Entry.Key, Entry.GetMetadataIdentity(), Culture, MoveTemp(Record)});
}

bool FEELocReviewStore::SetState(const FEELocEntry& Entry, const FString& Culture, EEELocReviewState State,
	const FString& Reviewer, const FString& SourceTextAtReview, const FString& Provider, const FString* PreviousText)
{
	if (!Accepts(Entry, Culture) || IsLocked(Entry, Culture) ||
		!SourceTextAtReview.Equals(Entry.SourceText, ESearchCase::CaseSensitive)) return false;
	const FEELocTranslation& Translation = Entry.Translations.FindChecked(Culture);
	if (State == EEELocReviewState::HumanReviewed &&
		(Translation.Text.TrimStartAndEnd().IsEmpty() || Translation.State == EEELocEntryState::Stale)) return false;

	FEELocReviewRecord Record = GetRecord(Entry, Culture);
	const FString Id = Cell(Entry, Culture);
	// Editing demotes an approval. Undoing the edit restores that decision, retaining any new notes.
	if (Reviewer.IsEmpty() && (State == EEELocReviewState::Draft || State == EEELocReviewState::MachineDraft ||
		State == EEELocReviewState::None))
	{
		if (!Translation.bDirty)
		{
			FEELocReviewRecord Previous;
			if (BeforeAutomaticDraft.RemoveAndCopyValue(Id, Previous))
			{
				Previous.Comments = MoveTemp(Record.Comments);
				Update(Entry, Culture, MoveTemp(Previous));
				return true;
			}
		}
		else if (!BeforeAutomaticDraft.Contains(Id)) BeforeAutomaticDraft.Add(Id, Record);
	}
	else BeforeAutomaticDraft.Remove(Id);
	// Include the prior snapshot when first editing a pre-history record. Never infer a legacy approval.
	if (Record.History.IsEmpty() && (PreviousText || Record.State != EEELocReviewState::None))
	{
		const bool bRecorded = !Record.SourceTextAtReview.IsEmpty();
		EELocReview::RecordEvent(Record, TEXT("Baseline"), bRecorded ? Record.SourceTextAtReview : Entry.SourceText,
			bRecorded ? Record.TranslationTextAtReview : PreviousText ? *PreviousText : Translation.Text);
		Record.History.Last().Actor = Record.Reviewer;
	}
	Record.bReviewedBeforeLock = State == EEELocReviewState::Locked && Record.State == EEELocReviewState::HumanReviewed &&
		Record.IsCurrent(Entry, Culture);
	if (!Record.bReviewedBeforeLock)
	{
		Record.Reviewer = State == EEELocReviewState::None ? FString() : Reviewer;
		Record.SourceTextAtReview = State == EEELocReviewState::None ? FString() : Entry.SourceText;
		Record.TranslationTextAtReview = State == EEELocReviewState::None ? FString() : Translation.Text;
	}
	Record.State = State;
	EELocReview::RecordEvent(Record, PreviousText ? TEXT("Edit") : TEXT("Review"), Entry.SourceText, Translation.Text, Provider);
	Update(Entry, Culture, MoveTemp(Record));
	return true;
}

bool FEELocReviewStore::Unlock(const FEELocEntry& Entry, const FString& Culture)
{
	if (!Accepts(Entry, Culture) || Ambiguous.Contains(Cell(Entry, Culture))) return false;
	FEELocReviewRecord Record = GetRecord(Entry, Culture);
	if (Record.State != EEELocReviewState::Locked) return false;
	if (Record.bReviewedBeforeLock && Record.IsCurrent(Entry, Culture)) Record.State = EEELocReviewState::HumanReviewed;
	else
	{
		Record.State = Entry.Translations.FindChecked(Culture).Text.IsEmpty() ? EEELocReviewState::None : EEELocReviewState::Draft;
		Record.Reviewer.Reset();
		Record.SourceTextAtReview.Reset();
		Record.TranslationTextAtReview.Reset();
	}
	Record.bReviewedBeforeLock = false;
	EELocReview::RecordEvent(Record, TEXT("Unlock"), Entry.SourceText, Entry.Translations.FindChecked(Culture).Text);
	Update(Entry, Culture, MoveTemp(Record));
	return true;
}

bool FEELocReviewStore::IsAmbiguous(const FEELocEntry& Entry, const FString& Culture) const
{
	return Accepts(Entry, Culture) && Ambiguous.Contains(Cell(Entry, Culture));
}

bool FEELocReviewStore::ResolveLegacy(const FEELocalizationSession& Session, const FEELocEntry& Chosen, const FString& Culture)
{
	if (Session.Generation != Generation || !IsAmbiguous(Chosen, Culture) || Records.Contains(Cell(Chosen, Culture))) return false;
	const FString Name = Chosen.Namespace + TEXT(",") + Chosen.Key + TEXT("@") + Culture;
	FEELocReviewRecord Record;
	if (!Unresolved.RemoveAndCopyValue(Name, Record)) return false;
	for (const auto& Candidate : Session.GetEntries())
	{
		for (const FString& Language : Session.GetForeignCultures())
		{
			if (Candidate->Namespace + TEXT(",") + Candidate->Key + TEXT("@") + Language != Name) continue;
			const FString Id = Cell(*Candidate, Language);
			Ambiguous.Remove(Id);
			const auto* Existing = Records.Find(Id);
			if (!Existing || Existing->Record.State != EEELocReviewState::Locked)
				Candidate->LockedCultures.Remove(Language);
		}
	}
	EELocReview::RecordEvent(Record, TEXT("Assign legacy review"), Chosen.SourceText, Chosen.Translations.FindChecked(Culture).Text);
	// This decision belongs to the pending migration. Reloading before Save cancels the mapping.
	Assignments.Add(Cell(Chosen, Culture), TPair<const FEELocEntry*, FString>(&Chosen, Culture));
	Records.Add(Cell(Chosen, Culture), FRow{Chosen.Namespace, Chosen.Key, Chosen.GetMetadataIdentity(), Culture, MoveTemp(Record)});
	if (GetRecord(Chosen, Culture).State == EEELocReviewState::Locked) Chosen.LockedCultures.Add(Culture);
	bNeedsMigration = true;
	MigrationNotice = FString::Printf(TEXT("Legacy mapping staged. %d unresolved reviews remain."), Unresolved.Num());
	return true;
}

bool FEELocReviewStore::AddComment(const FEELocEntry& Entry, const FString& Culture, const FString& Comment)
{
	if (!Accepts(Entry, Culture) || IsLocked(Entry, Culture) || Comment.TrimStartAndEnd().IsEmpty()) return false;
	FEELocReviewRecord Record = GetRecord(Entry, Culture);
	Record.Comments.Add(Comment);
	Update(Entry, Culture, MoveTemp(Record));
	return true;
}

#endif // WITH_EDITOR
