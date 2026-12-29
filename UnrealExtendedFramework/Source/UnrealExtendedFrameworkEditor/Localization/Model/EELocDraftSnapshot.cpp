// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocDraftSnapshot.h"

#if WITH_EDITOR
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

FString FEELocDraftSnapshot::Folder(const FString& TargetId)
{
	const FString User = FPlatformProcess::UserName();
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Localization/Drafts") /
		(TEXT("User-") + FPaths::MakeValidFileName(User)) / (TEXT("Target-") + FPaths::MakeValidFileName(TargetId)));
}

bool FEELocDraftSnapshot::FCell::Conflicts(const FEELocTranslation& Live) const
{
	if (bEditState && !bEditText && !Base.Equals(Live.Text, ESearchCase::CaseSensitive)) return true;
	return bEditText && (Live.State == EEELocEntryState::Stale ||
		(!Base.Equals(Live.Text, ESearchCase::CaseSensitive) && !Text.Equals(Live.Text, ESearchCase::CaseSensitive)));
}

bool FEELocDraftSnapshot::Capture(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews,
	FEELocDraftSnapshot& Out, const TSharedPtr<FEELocEntry>& Active, const FString& Culture, const FString& Buffer, const FString& Note)
{
	if (!Session.IsOpen() || Session.Generation != Reviews.Generation) return false;
	Out = FEELocDraftSnapshot();
	Out.Target = Session.GetTargetId();
	Out.Utc = FDateTime::UtcNow().ToIso8601();

	// Cost tracks pending changes, including review-only cells, not all entries times all cultures.
	TMap<const FEELocEntry*, TSet<FString>> Dirty;
	for (const auto& Item : Reviews.Assignments)
		Dirty.FindOrAdd(Item.Value.Key).Add(Item.Value.Value);
	for (const auto& Item : Reviews.DirtyKeys)
		Dirty.FindOrAdd(Item.Value.Key).Add(Item.Value.Value);
	for (const auto& Pair : Session.Originals)
		for (const auto& Change : Pair.Value)
			Dirty.FindOrAdd(Pair.Key).Add(Change.Key);
	if (Active)
	{
		if (!Session.Contains(Active) || !Session.ForeignCultures.Contains(Culture)) return false;
		if (!Active->Translations.FindChecked(Culture).Text.Equals(Buffer, ESearchCase::CaseSensitive) || !Note.TrimStartAndEnd().IsEmpty())
			Dirty.FindOrAdd(Active.Get()).Add(Culture);
	}
	for (const auto& Pair : Dirty)
	{
		const auto& Entry = *Pair.Key;
		for (const auto& Language : Pair.Value)
		{
			const auto& Live = Entry.Translations.FindChecked(Language);
			const auto* ByCulture = Session.Originals.Find(&Entry);
			const auto* Saved = ByCulture ? ByCulture->Find(Language) : nullptr;
			const auto Old = Reviews.GetSavedRecord(Entry, Language);
			const auto Current = Reviews.GetRecord(Entry, Language);
			const bool bActive = Active.Get() == &Entry && Culture == Language;
			FCell& Cell = Out.Cells.AddDefaulted_GetRef();
			Cell.Identity = Entry.GetIdentity();
			Cell.Label = Entry.Namespace + TEXT(".") + Entry.Key;
			Cell.Culture = Language;
			Cell.Source = Entry.SourceText;
			Cell.Base = Saved ? Saved->Text : Live.Text;
			Cell.Text = bActive ? Buffer : Live.Text;
			const bool bTyping = !Cell.Text.Equals(Live.Text, ESearchCase::CaseSensitive);
			Cell.bMapping = Reviews.HasPendingMapping(Entry, Language);
			Cell.bEditText = Saved != nullptr || bTyping;
			Cell.State = bTyping ? EEELocReviewState::Draft : Current.State;
			Cell.bEditState = Cell.State != Old.State || Current.History != Old.History;
			if (Cell.State == EEELocReviewState::MachineDraft && !Current.History.IsEmpty())
				Cell.Provider = Current.History.Last().Provider;
			for (int32 Index = Old.Comments.Num(); Index < Current.Comments.Num(); ++Index)
				Cell.Comments.Add(Current.Comments[Index]);
			if (bActive && !Note.TrimStartAndEnd().IsEmpty())
				Cell.Comments.Add(FString::Printf(TEXT("%s · %s"), FPlatformProcess::UserName(), *Note));
		}
	}
	return true;
}

bool FEELocDraftSnapshot::Save(const FString& File) const
{
	if (Cells.IsEmpty() || Target.IsEmpty()) return false;
	auto Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("format"), TEXT("UEF-Draft-1"));
	Root->SetStringField(TEXT("target"), Target);
	Root->SetStringField(TEXT("utc"), Utc);
	TArray<TSharedPtr<FJsonValue>> Items;
	for (const auto& Cell : Cells)
	{
		auto Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("id"), Cell.Identity);
		Item->SetStringField(TEXT("culture"), Cell.Culture);
		Item->SetStringField(TEXT("key"), Cell.Label);
		Item->SetStringField(TEXT("source"), Cell.Source);
		Item->SetStringField(TEXT("base"), Cell.Base);
		Item->SetStringField(TEXT("text"), Cell.Text);
		Item->SetStringField(TEXT("state"), FEELocReviewStore::ReviewStateToString(Cell.State));
		Item->SetStringField(TEXT("provider"), Cell.Provider);
		Item->SetBoolField(TEXT("mapping"), Cell.bMapping);
		Item->SetBoolField(TEXT("editText"), Cell.bEditText);
		Item->SetBoolField(TEXT("editState"), Cell.bEditState);
		TArray<TSharedPtr<FJsonValue>> Notes;
		for (const FString& Note : Cell.Comments) Notes.Add(MakeShared<FJsonValueString>(Note));
		Item->SetArrayField(TEXT("notes"), Notes);
		Items.Add(MakeShared<FJsonValueObject>(Item));
	}
	Root->SetArrayField(TEXT("cells"), Items);
	FString Json, Verify;
	auto& Files = IFileManager::Get();
	const FString Temp = File + TEXT(".tmp");
	if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Json)) ||
		!Files.MakeDirectory(*FPaths::GetPath(File), true) ||
		!FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
		!FFileHelper::LoadFileToString(Verify, *Temp) || !Verify.Equals(Json, ESearchCase::CaseSensitive)) return false;
	return Files.Move(*File, *Temp, true);
}

bool FEELocDraftSnapshot::Load(const FString& File, const FString& ExpectedTarget)
{
	FString Json, Format;
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
	FEELocDraftSnapshot Next;
	if (!FFileHelper::LoadFileToString(Json, *File) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root ||
		!Root->TryGetStringField(TEXT("format"), Format) || Format != TEXT("UEF-Draft-1") ||
		!Root->TryGetStringField(TEXT("target"), Next.Target) || !Next.Target.Equals(ExpectedTarget, ESearchCase::CaseSensitive) ||
		!Root->TryGetStringField(TEXT("utc"), Next.Utc) ||
		!Root->TryGetArrayField(TEXT("cells"), Items) || Items->IsEmpty()) return false;
	TSet<FString> Seen;
	for (const auto& Value : *Items)
	{
		if (!Value || Value->Type != EJson::Object) return false;
		auto Item = Value->AsObject();
		FCell& Cell = Next.Cells.AddDefaulted_GetRef();
		FString State;
		if (!Item || !Item->TryGetStringField(TEXT("id"), Cell.Identity) ||
			!Item->TryGetStringField(TEXT("culture"), Cell.Culture) ||
			!Item->TryGetStringField(TEXT("key"), Cell.Label) ||
			!Item->TryGetStringField(TEXT("source"), Cell.Source) ||
			!Item->TryGetStringField(TEXT("base"), Cell.Base) ||
			!Item->TryGetStringField(TEXT("text"), Cell.Text) ||
			!Item->TryGetStringField(TEXT("state"), State) ||
			!Item->TryGetStringField(TEXT("provider"), Cell.Provider) ||
			!Item->TryGetBoolField(TEXT("mapping"), Cell.bMapping) ||
			!Item->TryGetBoolField(TEXT("editText"), Cell.bEditText) ||
			!Item->TryGetBoolField(TEXT("editState"), Cell.bEditState) ||
			!Item->TryGetStringArrayField(TEXT("notes"), Cell.Comments)) return false;
		Cell.State = FEELocReviewStore::ReviewStateFromString(State);
		const auto Id = Cell.Identity + TEXT("@") + Cell.Culture;
		if (Cell.Identity.IsEmpty() || Cell.Culture.IsEmpty() || Seen.Contains(Id) ||
			!State.Equals(FEELocReviewStore::ReviewStateToString(Cell.State), ESearchCase::CaseSensitive)) return false;
		Seen.Add(Id);
	}
	*this = MoveTemp(Next);
	return true;
}
#endif
