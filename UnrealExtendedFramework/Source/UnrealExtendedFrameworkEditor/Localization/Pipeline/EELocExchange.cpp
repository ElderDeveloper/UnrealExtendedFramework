// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocExchange.h"
#if WITH_EDITOR
#include "EELocGather.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Localization/Model/EELocFileTransaction.h"
#include "Localization/Validation/EELocalizationValidator.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

EELocPipeline::EMerge EELocPipeline::MergeDecision(const FString* Base, const FString& Local, const FString& Incoming, bool bProtected)
{
	if (Local.Equals(Incoming, ESearchCase::CaseSensitive) || (Base && Base->Equals(Incoming, ESearchCase::CaseSensitive)))
		return EMerge::Unchanged;
	if (bProtected || Incoming.TrimStartAndEnd().IsEmpty())
		return EMerge::Protected;
	return Base && Base->Equals(Local, ESearchCase::CaseSensitive) ? EMerge::Draft : EMerge::Conflict;
}

bool EELocPipeline::WriteBaseline(const FEELocalizationSession& Session, FString& OutPath, FString& Error)
{
	auto Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("target"), Session.GetTargetId());
	auto Entries = MakeShared<FJsonObject>();
	for (const auto& Entry : Session.GetEntries())
	{
		const auto Id = Entry->GetIdentity();
		if (Entries->HasField(Id))
		{
			Error = TEXT("Cannot export ambiguous identities.");
			return false;
		}
		auto Cell = MakeShared<FJsonObject>();
		Cell->SetStringField(TEXT("source"), Entry->SourceText);
		for (const auto& Pair : Entry->Translations)
			Cell->SetStringField(Pair.Key, Pair.Value.Text);
		Entries->SetObjectField(Id, Cell);
	}
	Root->SetObjectField(TEXT("entries"), Entries);
	FString Data;
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("Localization/Exports");
	OutPath = Directory / (Session.GetTargetName() + TEXT("-") + FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT("-") +
	                       FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8) + TEXT(".json"));
	if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Data)) || !IFileManager::Get().MakeDirectory(*Directory, true) ||
	    !FFileHelper::SaveStringToFile(Data, *OutPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Error = TEXT("PO export completed, but its comparison snapshot could not be saved.");
		return false;
	}
	return true;
}

bool EELocPipeline::PreviewPO(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, const FString& Culture, const FString& PO,
                              const FString& SnapshotPath, TArray<FProposal>& OutProposals, FString& OutReport)
{
	OutProposals.Reset();
	const auto& Target = Session.GetTargetName();
	const auto Safe = [](const FString& Field)
	{
		if (Field.IsEmpty())
			return false;
		for (TCHAR C : Field)
			if (!FChar::IsAlnum(C) && C != TEXT('_') && C != TEXT('-'))
				return false;
		return true;
	};
	if (!Safe(Target) || !Safe(Culture) || !Safe(Session.GetNativeCulture()) || !Session.GetForeignCultures().Contains(Culture))
	{
		OutReport = TEXT("Invalid target or culture for PO preview.");
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedPtr<FJsonObject>* Entries = nullptr;
	FString Json, Id;
	if (!FFileHelper::LoadFileToString(Json, *SnapshotPath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) ||
	    !Root || !Root->TryGetStringField(TEXT("target"), Id) || Id != Session.GetTargetId() ||
	    !Root->TryGetObjectField(TEXT("entries"), Entries) || !Entries || !Entries->IsValid())
	{
		OutReport = TEXT("Select the matching export snapshot for this target. No changes made.");
		return false;
	}
	const FString Dir =
	    FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Localization") / FGuid::NewGuid().ToString(EGuidFormats::Digits));
	auto& Files = IFileManager::Get();
	if (Dir.Contains(TEXT("\n")) || Dir.Contains(TEXT("\r")) || Dir.Contains(TEXT(";")) || !Files.MakeDirectory(*Dir, true))
	{
		OutReport = TEXT("Cannot prepare a safe PO working directory.");
		return false;
	}
	ON_SCOPE_EXIT
	{
		Files.DeleteDirectory(*Dir, false, true);
	};
	for (const auto& File : Session.GetFileRevisions())
	{
		FString Relative = File.Key;
		if (!Relative.RemoveFromStart(Session.GetTargetDirectory() + TEXT("/")) || Relative.Contains(TEXT("..")))
		{
			OutReport = TEXT("Unexpected archive location.");
			return false;
		}
		const FString Dest = Dir / Relative;
		Files.MakeDirectory(*FPaths::GetPath(Dest), true);
		FString Revision;
		if (Files.Copy(*Dest, *File.Key) != COPY_OK || !EELocPersistence::Snapshot(Dest, Revision, OutReport) || Revision != File.Value)
		{
			OutReport = TEXT("Archive changed or could not be copied. Reload before importing.");
			return false;
		}
	}
	const FString Config = Dir / TEXT("Import.ini");
	const FString Data = FString::Printf(
	    TEXT("[CommonSettings]\nSourcePath=%s\nDestinationPath=%s\nNativeCulture=%s\nCulturesToGenerate=%s\n")
	        TEXT("ManifestName=%s.manifest\nArchiveName=%s.archive\nPortableObjectName=%s.po\n")
	            TEXT("[GatherTextStep0]\nCommandletClass=InternationalizationExport\nbImportLoc=true\nbUseCultureDirectory=true\n"),
	    *Dir, *Dir, *Session.GetNativeCulture(), *Culture, *Target, *Target, *Target);
	if (Files.Copy(*(Dir / Culture / (Target + TEXT(".po"))), *PO) != COPY_OK ||
	    !FFileHelper::SaveStringToFile(Data, *Config, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutReport = TEXT("Could not stage the PO file for comparison.");
		return false;
	}
	// The engine importer accepts a filename remapped to any culture. Check the PO's own
	// language header before running it, and require an explicit review when the header is absent.
	FString Contents;
	if (!FFileHelper::LoadFileToString(Contents, *(Dir / Culture / (Target + TEXT(".po")))))
	{
		OutReport = TEXT("Cannot read the incoming PO file.");
		return false;
	}
	const FString Prefix = TEXT("\"Language:");
	const int32 Header = Contents.Find(Prefix, ESearchCase::IgnoreCase);
	const bool bHasLanguage = Header != INDEX_NONE && Header < 16384;
	if (bHasLanguage)
	{
		const int32 Start = Header + Prefix.Len();
		const int32 End = Contents.Find(TEXT("\\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start);
		const FString Code = End > Start ? Contents.Mid(Start, End - Start).TrimStartAndEnd().Replace(TEXT("_"), TEXT("-")) : FString();
		if (!Code.Equals(Culture.Replace(TEXT("_"), TEXT("-")), ESearchCase::IgnoreCase))
		{
			OutReport = TEXT("PO language does not match the active culture. Select the matching language first.");
			return false;
		}
	}
	Contents.Empty();
	if (!RunIsolatedCommandlet(Config, OutReport))
		return false;
	FEELocalizationSession Incoming;
	if (!Incoming.OpenFromDirectory(Target, Dir, OutReport))
		return false;
	TMap<FString, FString> Values;
	for (const auto& Entry : Incoming.GetEntries())
	{
		const auto Identity = Entry->GetIdentity();
		if (Values.Contains(Identity))
		{
			OutReport = TEXT("Duplicate incoming identity.");
			return false;
		}
		Values.Add(Identity, Entry->Translations.FindRef(Culture).Text);
	}
	FString Details;
	if (!bHasLanguage) Details = TEXT("No PO language header. Check that this delivery is for ") + Culture + TEXT(".\n\n");
	int32 Excluded = 0;
	for (const auto& Entry : Session.GetEntries())
	{
		const FString Identity = Entry->GetIdentity();
		const auto* Text = Values.Find(Identity);
		if (!Text)
		{
			OutReport = TEXT("Incomplete import. The working copy is missing an entry.");
			return false;
		}
		const auto& Local = Entry->Translations.FindChecked(Culture);
		const TSharedPtr<FJsonObject>* Record = nullptr;
		FString Source, Base;
		const bool bKnown = (*Entries)->TryGetObjectField(Identity, Record) && Record && Record->IsValid() &&
		                    (*Record)->TryGetStringField(TEXT("source"), Source) &&
		                    Source.Equals(Entry->SourceText, ESearchCase::CaseSensitive) && (*Record)->TryGetStringField(Culture, Base);
		const auto Decision =
		    MergeDecision(bKnown ? &Base : nullptr, Local.Text, *Text,
			              Reviews.IsLocked(*Entry, Culture) || Local.State == EEELocEntryState::Stale || Session.IsDirty(Entry, Culture));
		if (Decision == EMerge::Unchanged)
			continue;
		const auto Key = Entry->Namespace + TEXT(".") + Entry->Key;
		TArray<FEELocIssue> Errors;
		if (Decision == EMerge::Draft && FEELocValidator::Get().ValidateCandidate(Entry, Culture, *Text, Errors))
		{
			OutProposals.Add({Entry, Local.Text, *Text});
			Details += Key + TEXT("\n−  ") + Local.Text + TEXT("\n+  ") + *Text + TEXT("\n\n");
		}
		else
		{
			++Excluded;
			if (Decision == EMerge::Conflict)
			{
				Details += TEXT("Conflict · ") + Key + TEXT("\nExport: ") + (bKnown ? Base : FString(TEXT("unknown/source changed"))) +
				           TEXT("\nLocal: ") + Local.Text + TEXT("\nIncoming: ") + *Text + TEXT("\n\n");
			}
			else
				Details += TEXT("Skipped · ") + Key + TEXT(" · protected, empty or invalid\n");
		}
	}
	OutReport = FString::Printf(TEXT("%s · %d draft changes · %d excluded\n\n"), *Culture, OutProposals.Num(), Excluded) + Details;
	return true;
}
#endif
