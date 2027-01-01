// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLReport.h"

#include "ESQLConnection.h"
#include "ESQLFileLayer.h"
#include "ESQLPIE.h"
#include "ESQLStorageInternal.h"
#include "ESQLSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonWriter.h"

namespace ESQL
{
	constexpr int32 HistoryLimit = 200;

	void FDiagnostics::Record(const FESQLResult& Result, const FString* RegisteredName, int64 Revision)
	{
		Steps += Result.Steps;
		if (Result.IsSuccess()) return;
		if (Result.Status == EESQLStatus::TimedOut || Result.Status == EESQLStatus::TooLarge ||
			Result.Status == EESQLStatus::TooManyRows) ++LimitHits;
		// Only IDs from validated contracts are eligible. Never log an unknown name, SQL, message or bindings.
		FFailure Entry{RegisteredName ? *RegisteredName : FString(), Result.ToEFResult().Code, Result.SQLiteCode, Revision};
		if (Recent.Num() < HistoryLimit) Recent.Add(MoveTemp(Entry));
		else Recent[Failures % HistoryLimit] = MoveTemp(Entry);
		++Failures;
	}

	FESQLResult FReport::Save(const FConnection& Source, int64 Revision)
	{
#if !ESQL_WITH_LINUX_VFS
		IFileManager& Files = IFileManager::Get();
#endif
		const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ESQLReports") /
			FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const FString WorldPath = Folder / TEXT("world.db");
		const FString Manifest = Folder / TEXT("report.json");
#if ESQL_WITH_LINUX_VFS
		const FTCHARToUTF8 Name(*Folder);
		LinuxFiles::FDescriptor ReportFolder(LinuxFiles::Directory(Name.Get(), false));
		if (ReportFolder.Get() >= 0 || errno != ENOENT)
			return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot reserve support report."));
		ReportFolder.Reset(LinuxFiles::Directory(Name.Get(), true));
		if (ReportFolder.Get() < 0)
			return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot create support report."));
		bool bWroteWorld = false;
		ON_SCOPE_EXIT { if (bWroteWorld && Directory.IsEmpty()) FileLayer::Remove(WorldPath); };
#else
		if (Files.DirectoryExists(*Folder) || !Files.MakeDirectory(*Folder, true))
			return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot create support report."));
		ON_SCOPE_EXIT
		{
			if (Directory.IsEmpty())
			{
				Files.Delete(*Manifest);
				if (bIncludeWorld) Files.Delete(*WorldPath);
				Files.DeleteDirectory(*Folder, false, false);
			}
		};
#endif
		FString WorldHash;
		if (bIncludeWorld)
		{
			auto Result = Source.CopyTo(WorldPath);
			if (!Result.IsSuccess()) return Result;
#if ESQL_WITH_LINUX_VFS
			bWroteWorld = true;
#endif
			Result = Slots::Inspect(WorldPath, nullptr);
			if (!Result.IsSuccess()) return Result;
			WorldHash = Slots::Digest(WorldPath);
			if (WorldHash.IsEmpty()) return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot check world copy."));
		}

		FString Json;
		const auto Writer = TJsonWriterFactory<>::Create(&Json);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("format"), 1);
		Writer->WriteValue(TEXT("catalog_fingerprint"), Source.CatalogFingerprint());
		Writer->WriteValue(TEXT("world_included"), bIncludeWorld);
		Writer->WriteValue(TEXT("world_fingerprint"), WorldHash);
		Writer->WriteValue(TEXT("writer_revision"), LexToString(Revision));
		Writer->WriteValue(TEXT("published_revision"), LexToString(PublishedRevision));
		Writer->WriteValue(TEXT("pending"), Pending);
		Writer->WriteValue(TEXT("reads"), Counters.Reads);
		Writer->WriteValue(TEXT("writes"), Counters.Writes);
		Writer->WriteValue(TEXT("copies"), Counters.Copies);
		Writer->WriteValue(TEXT("flushes"), Counters.Flushes);
		Writer->WriteValue(TEXT("steps"), Counters.Steps);
		Writer->WriteValue(TEXT("limit_hits"), Counters.LimitHits);
		Writer->WriteValue(TEXT("failures"), Counters.Failures);
		Writer->WriteArrayStart(TEXT("errors"));
		for (int64 Index = Counters.Failures - Counters.Recent.Num(); Index < Counters.Failures; ++Index)
		{
			const auto& Item = Counters.Recent[Index % HistoryLimit];
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("statement"), Item.Statement);
			Writer->WriteValue(TEXT("code"), Item.Code);
			Writer->WriteValue(TEXT("sqlite_code"), Item.SQLiteCode);
			Writer->WriteValue(TEXT("revision"), LexToString(Item.Revision));
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
#if ESQL_WITH_LINUX_VFS
		if (!Writer->Close()) return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot encode support report."));
		const auto Published = Slots::WriteText(Manifest, Json);
		if (Published == LinuxFiles::EPublish::Unknown)
		{
			bWroteWorld = false; // The manifest may already refer to the world copy.
			return FESQLResult::Error(EESQLStatus::OutcomeUnknown, TEXT("Check support report publication."));
		}
		if (Published == LinuxFiles::EPublish::Failed)
#else
		if (!Writer->Close() || !FFileHelper::SaveStringToFile(Json, *Manifest, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&Files, FILEWRITE_NoReplaceExisting))
#endif
			return FESQLResult::Error(EESQLStatus::StorageFailed, TEXT("Cannot write support report."));
		Directory = Folder;
		return {};
	}

#if !UE_BUILD_SHIPPING || ALLOW_CONSOLE_IN_SHIPPING
	static FAutoConsoleCommandWithWorldArgsAndOutputDevice ReportCommand(
		TEXT("ESQL.Report"), TEXT("ESQL.Report <profile> [IncludeWorld]  The optional world contains private data."),
		FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
			[](const TArray<FString>& Args, UWorld* World, FOutputDevice& Output)
			{
				const bool bWithWorld = Args.Num() == 2 && Args[1].Equals(TEXT("IncludeWorld"));
				UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
				auto* Owner = Instance ? Instance->GetSubsystem<UESQLSubsystem>() : nullptr;
				const auto Session = Owner && (bWithWorld || Args.Num() == 1) ? Owner->FindSession(Args[0]) : nullptr;
				if (!Session || !Session->Report({}, bWithWorld, EESQLReportSource::Console))
				{
					Output.Log(TEXT("Support report refused."));
					return;
				}
				Output.Log(TEXT("Support report queued under Saved/ESQLReports. Check for a completed report.json."));
			}));
#endif
}

#if WITH_EDITOR
FESQLResult FESQLInspection::OpenReport(const FString& Directory, const FString& ArchivedCatalog, TSharedPtr<FESQLInspection>& Out)
{
	check(IsInGameThread());
	if (Directory.IsEmpty() || FPaths::IsRelative(Directory) || Directory.Len() != FCString::Strlen(*Directory) ||
		(!ArchivedCatalog.IsEmpty() && (FPaths::IsRelative(ArchivedCatalog) || ArchivedCatalog.Len() != FCString::Strlen(*ArchivedCatalog))))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Use absolute report and catalog paths."));
	if (!ESQL::FileLayer::Register())
		return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQL reports require native file storage."));

	// The manifest never supplies paths, statements, bind values or resource budgets.
	TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*(Directory / TEXT("report.json")), FILEREAD_Silent));
	FString Json, CatalogHash, WorldHash, Revision;
	FEFJsonObject Parsed;
	bool bIncluded = false;
	double Format = 0;
	int64 Number = 0;
	if (!File || File->TotalSize() < 1 || File->TotalSize() > 128 * 1024 || !FFileHelper::LoadFileToString(Json, *File) ||
		!UEFJsonLibrary::ParseJsonObject(Json, Parsed) || !Parsed.IsValid() ||
		!Parsed.Object->TryGetNumberField(TEXT("format"), Format) || Format != 1 ||
		!Parsed.Object->TryGetBoolField(TEXT("world_included"), bIncluded) ||
		!Parsed.Object->TryGetStringField(TEXT("catalog_fingerprint"), CatalogHash) ||
		!Parsed.Object->TryGetStringField(TEXT("world_fingerprint"), WorldHash) ||
		!Parsed.Object->TryGetStringField(TEXT("writer_revision"), Revision) ||
		!LexTryParseString(Number, *Revision) || Number < 0 || !LexToString(Number).Equals(Revision))
		return FESQLResult::Error(EESQLStatus::Damaged, TEXT("Missing or invalid report manifest."));
	if (!bIncluded)
		return FESQLResult::Error(EESQLStatus::AccessDenied, TEXT("This report contains diagnostics only."));
	if (CatalogHash.IsEmpty() != ArchivedCatalog.IsEmpty() || (!CatalogHash.IsEmpty() && CatalogHash.Len() != 32) ||
		WorldHash.Len() != 32)
		return FESQLResult::Error(EESQLStatus::SchemaMismatch, TEXT("Select the matching archived catalog if the report used one."));
	auto View = MakeShared<FESQLInspection>();
	auto Result = View->Copy->OpenReportImages(Directory / TEXT("world.db"), WorldHash, ArchivedCatalog, CatalogHash, View->Limits);
	if (!Result.IsSuccess()) return Result;
	View->Info.Source = TEXT("Report · ") + FPaths::GetCleanFilename(Directory);
	View->Info.Catalog = CatalogHash;
	View->Info.Revision = Number;
	Out = MoveTemp(View);
	return {};
}
#endif
