// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocOperations.h"
#if WITH_EDITOR
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EELocGather.h"
#include "EELocExchange.h"
#include "HAL/FileManager.h"
#include "Localization/Model/EELocFileTransaction.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Review/EELocReviewStore.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace EELocPipeline
{
namespace Operations
{
struct FQueue
{
	bool bRunning = false;
	bool bScheduled = false;
	TArray<TFunction<void()>> Pending;
};

static TMap<FString, FQueue> Queues;

void Schedule(const FString& Target)
{
	auto* Queue = Queues.Find(Target);
	if (!Queue || Queue->bRunning || Queue->bScheduled)
		return;
	if (Queue->Pending.IsEmpty())
	{
		Queues.Remove(Target);
		return;
	}
	Queue->bScheduled = true;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
	    [Target](float)
	    {
		    auto& Current = Queues.FindChecked(Target);
		    Current.bScheduled = false;
		    if (!Current.bRunning)
		    {
			    auto Work = MoveTemp(Current.Pending[0]);
			    Current.Pending.RemoveAt(0);
			    Work();
			    Schedule(Target);
		    }
		    return false;
	    }));
}

// The catalog header itself is a msgid/msgstr pair with an empty source.
bool HasPOEntry(const FString& Text)
{
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines, false);
	bool bSource = false;
	bool bNonempty = false;
	for (auto& Line : Lines)
	{
		Line.TrimStartAndEndInline();
		if (Line.StartsWith(TEXT("msgid "), ESearchCase::CaseSensitive))
		{
			bSource = true;
			const auto Id = Line.Mid(6).TrimStart();
			bNonempty = Id.Len() > 2 && Id.StartsWith(TEXT("\"")) && Id.EndsWith(TEXT("\""));
		}
		else if (bSource && Line.StartsWith(TEXT("\"")) && Line.EndsWith(TEXT("\"")))
			bNonempty |= Line.Len() > 2;
		else if (Line.StartsWith(TEXT("msgstr "), ESearchCase::CaseSensitive) || Line.StartsWith(TEXT("msgstr["), ESearchCase::CaseSensitive))
		{
			if (bNonempty && Line.EndsWith(TEXT("\""))) return true;
			bSource = bNonempty = false;
		}
		else if (Line.IsEmpty()) bSource = bNonempty = false;
	}
	return false;
}

bool ValidField(const FString& Field)
{
	if (Field.IsEmpty())
		return false;
	for (const TCHAR C : Field)
		if (!FChar::IsAlnum(C) && C != TEXT('-') && C != TEXT('_'))
			return false;
	return true;
}
} // namespace Operations

FOperationScope::FOperationScope(const FString& InTarget) : Target(InTarget)
{
	check(IsInGameThread());
	auto& Queue = Operations::Queues.FindOrAdd(Target);
	bAcquired = !Queue.bRunning;
	Queue.bRunning = true;
}

FOperationScope::~FOperationScope()
{
	if (!bAcquired)
		return;
	Operations::Queues.FindChecked(Target).bRunning = false;
	Operations::Schedule(Target);
}

bool FOperationScope::DeferIfBusy(const FString& Target, TFunction<void()> Work)
{
	check(IsInGameThread());
	auto* Queue = Operations::Queues.Find(Target);
	if (!Queue || !Queue->bRunning)
		return false;
	Queue->Pending.Add(MoveTemp(Work));
	return true;
}

bool CheckRevisions(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, FString& Error)
{
	if (!EELocPersistence::Recover(Session.GetTargetDirectory(), Error, false))
		return false;
	auto Expected = Session.GetFileRevisions();
	Expected.Add(Reviews.GetFilePath(), Reviews.GetFileRevision());
	for (const auto& File : Expected)
	{
		FString Current;
		if (!EELocPersistence::Snapshot(File.Key, Current, Error) || Current != File.Value)
		{
			Error = TEXT("Target changed on disk. Reload before continuing: ") + File.Key;
			return false;
		}
	}
	return true;
}

bool VerifyDelivery(const FString& Target, const FString& Directory, const TArray<FString>& Cultures, bool bDevelopment,
                    TArray<FString>& Outputs, FString& Error)
{
	Outputs.Reset();
	if (Cultures.IsEmpty())
	{
		Error = TEXT("Select a target with a foreign culture.");
		return false;
	}
	TArray<FString> Verified;
	for (const auto& Culture : Cultures)
	{
		const FString File = Directory / Culture / (Target + (bDevelopment ? TEXT(".locres") : TEXT(".po")));
		FString PO;
		bool bHeader = false;
		if (IFileManager::Get().FileSize(*File) <= 0 ||
		    (!bDevelopment && (!FFileHelper::LoadFileToString(PO, *File) || !CheckPOLanguage(PO, Culture, bHeader) ||
		                       !Operations::HasPOEntry(PO))))
		{
			Error = TEXT("Expected a fresh, non-empty localization output: ") + File;
			return false;
		}
		Verified.Add(File);
	}
	Outputs = MoveTemp(Verified);
	return true;
}

bool BuildDelivery(const FEELocalizationSession& Session, const FEELocReviewStore& Reviews, bool bDevelopment, FString& Directory,
                   TArray<FString>& Outputs, FString& Error)
{
	const auto& Target = Session.GetTargetName();
	const auto& Native = Session.GetNativeCulture();
	const auto& Cultures = Session.GetForeignCultures();
	const FString Source = Session.GetTargetDirectory();
	auto& Files = IFileManager::Get();
	Directory =
	    FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Localization") / (bDevelopment ? TEXT("Preview") : TEXT("Exports")) /
		                                  FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString Paths = Source + Directory;
	if (!Session.IsOpen() || Session.HasUnsavedChanges() || Reviews.HasUnsavedChanges() || Cultures.IsEmpty() ||
	    !Operations::ValidField(Target) || !Operations::ValidField(Native) ||
	    Cultures.ContainsByPredicate([](const FString& C) { return !Operations::ValidField(C); }) || Paths.Contains(TEXT("\n")) ||
	    Paths.Contains(TEXT("\r")) || Paths.Contains(TEXT(";")) || Paths.Contains(TEXT("\"")) || Files.DirectoryExists(*Directory) ||
	    !Files.MakeDirectory(*Directory, true))
	{
		Error = TEXT("Cannot prepare a safe localization delivery for this target.");
		return false;
	}
	if (!CheckRevisions(Session, Reviews, Error))
		return false;
	const FString Config = Directory / TEXT("Delivery.ini");
	FString Data =
	    FString::Printf(TEXT("[CommonSettings]\nSourcePath=%s\nDestinationPath=%s\nNativeCulture=%s\n")
		                    TEXT("ManifestName=%s.manifest\nArchiveName=%s.archive\nResourceName=%s.locres\nPortableObjectName=%s.po\n"),
		                *Source, *Directory, *Native, *Target, *Target, *Target, *Target);
	for (const auto& Culture : Cultures)
		Data += TEXT("CulturesToGenerate=") + Culture + TEXT("\n");
	Data += TEXT("[GatherTextStep0]\n");
	Data += bDevelopment ? TEXT("CommandletClass=GenerateTextLocalizationResource\n")
	                     : TEXT("CommandletClass=InternationalizationExport\nbExportLoc=true\nbUseCultureDirectory=true\n");
	if (!FFileHelper::SaveStringToFile(Data, *Config, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		Error = TEXT("Cannot write isolated delivery configuration.");
		return false;
	}
	return RunIsolatedCommandlet(Config, Error) && CheckRevisions(Session, Reviews, Error) &&
	       VerifyDelivery(Target, Directory, Cultures, bDevelopment, Outputs, Error);
}

FString RecordOperation(const FString& Target, FName Action, const TArray<FString>& Cultures, const TArray<FString>& Outputs, bool bSuccess,
                        const FString& Statistics)
{
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("Localization/Reports");
	const FString Log = Directory / (FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json"));
	auto Record = MakeShared<FJsonObject>();
	Record->SetStringField(TEXT("utc"), FDateTime::UtcNow().ToIso8601());
	Record->SetStringField(TEXT("operation"), Action.ToString());
	Record->SetStringField(TEXT("target"), Target);
	Record->SetBoolField(TEXT("success"), bSuccess);
	Record->SetStringField(TEXT("statistics"), Statistics);
	Record->SetStringField(TEXT("log"), Log);
	auto Strings = [](const TArray<FString>& Values)
	{
		TArray<TSharedPtr<FJsonValue>> Result;
		for (const auto& S : Values)
			Result.Add(MakeShared<FJsonValueString>(S));
		return Result;
	};
	Record->SetArrayField(TEXT("cultures"), Strings(Cultures));
	Record->SetArrayField(TEXT("files"), Strings(Outputs));
	FString Text;
	if (IFileManager::Get().MakeDirectory(*Directory, true) && FJsonSerializer::Serialize(Record, TJsonWriterFactory<>::Create(&Text)) &&
	    FFileHelper::SaveStringToFile(Text, *Log, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		return Log;
	return {};
}
} // namespace EELocPipeline
#endif
