// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLReleaseReview.h"

#include "Containers/Ticker.h"
#include "ESQLArchivePlan.h"
#include "ESQLPropertyData.h"
#include "HAL/FileManager.h"
#include "Hash/Blake3.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogESQLReleases, Log, All);

namespace ESQL::ReleaseReview
{
	static FString Absolute(const FString& File)
	{
		return File.IsEmpty() ? FString() : FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), File);
	}

	// Preserve token boundaries and SQL quoting. The release checksum still covers exact frozen inputs.
	static FString Shape(const FString& Sql)
	{
		const int32 Num = Sql.Len();
		if (Num != FCString::Strlen(*Sql)) return {};
		auto At = [&](int32 I) -> TCHAR { return I < Num ? Sql[I] : 0; };
		auto Word = [](TCHAR C) { return FChar::IsAlnum(C) || C == '_' || C == '$' || C >= 128; };
		FString Tokens;
		for (int32 I = 0; I < Num;)
		{
			const int32 Start = I;
			const TCHAR C = Sql[I++];
			if (FChar::IsWhitespace(C)) continue;
			if (C == '-' && At(I) == '-')
			{
				while (I < Num && Sql[I] != '\n') ++I;
				continue;
			}
			if (C == '/' && At(I) == '*')
			{
				++I;
				while (I < Num && !(Sql[I] == '*' && At(I + 1) == '/')) ++I;
				if (I >= Num) return {};
				I += 2;
				continue;
			}
			if (C == '\'' || C == '"' || C == '[' || C == '\x60')
			{
				const TCHAR Close = C == '[' ? ']' : C;
				for (;;)
				{
					if (I >= Num) return {};
					if (Sql[I++] != Close) continue;
					if (C == '[' || At(I) != Close) break;
					++I;
				}
			}
			else if (Word(C))
			{
				while (I < Num && Word(Sql[I])) ++I;
			}
			Tokens += FString::FromInt(I - Start) + TEXT(":") + Sql.Mid(Start, I - Start);
		}
		if (Tokens.IsEmpty()) return {};
		const FTCHARToUTF8 Utf8(*Tokens);
		return LexToString(FBlake3::HashBuffer(Utf8.Get(), Utf8.Length()));
	}

	static void Coverage(const FESQLWorldPlan& Plan, FESQLReleaseReview& Review)
	{
		TMap<FString, FString> Targets;
		for (const auto& Release : Plan.Releases)
			for (const auto& Rule : Release.Renames)
				Targets.Add(Rule.CatalogTable + TEXT(".") + Rule.OldId, Rule.NewId);
		TSet<FString> Matched;
		for (const auto* Results : {&Review.Worlds, &Review.Players})
			for (const auto& Check : *Results)
			{
				if (!Check.bPassed) continue;
				for (const auto& Hit : Check.Upgrade.AppliedRenames)
				{
					// A single match can exercise several rules folded together by the runtime.
					FString Key = Hit.CatalogTable + TEXT(".") + Hit.OldId;
					while (const auto* Target = Targets.Find(Key))
					{
						Matched.Add(Key);
						if (Target->Equals(Hit.NewId)) break;
						Key = Hit.CatalogTable + TEXT(".") + *Target;
					}
				}
			}
		for (const auto& Release : Plan.Releases)
		{
			for (const auto& Rule : Release.Renames)
			{
				const FString Name = Rule.CatalogTable + TEXT(".") + Rule.OldId;
				if (!Matched.Contains(Name))
					Review.Uncovered.Add(FString::Printf(TEXT("No successful archive exercised v%d rename or removal for %s."),
						Release.Version, *Name));
			}
			const bool bUsed = Review.Worlds.ContainsByPredicate([&](const FESQLSaveCheck& Check)
			{
				return Check.bPassed && Check.Upgrade.SourceVersion > 0 && Check.Upgrade.SourceVersion < Release.Version;
			});
			if (!bUsed && !Release.Migration.IsEmpty())
				Review.Uncovered.Add(FString::Printf(TEXT("No successful archived world crosses the v%d migration."), Release.Version));
			for (const auto& Rule : Release.CopyRules)
			{
				const bool bHit = Review.Worlds.ContainsByPredicate([&](const FESQLSaveCheck& Check)
				{
					return Check.bPassed && Check.Upgrade.SourceVersion < Release.Version &&
						Check.Upgrade.Copies.ContainsByPredicate([&](const FESQLCopyReport& Copy)
						{
							return Copy.Version == Release.Version && Copy.Table.Equals(Rule.Table);
						});
				});
				if (!bHit) Review.Uncovered.Add(FString::Printf(TEXT("No successful archived world exercised v%d copy rule for %s."),
					Release.Version, *Rule.Table));
			}
		}
	}

	// Poll metadata only. No open handles are retained and no evidence is written to the archive.
	static FTSTicker::FDelegateHandle Handle;
	static TArray<FString> LastInputs;

	static FString Stamp(const FESQLReleaseSuite& Suite)
	{
		FString Config;
		FESQLReleaseSuite::StaticStruct()->ExportText(Config, &Suite, nullptr, nullptr, PPF_None, nullptr);
		TArray<FString> Paths;
		Paths.Add(Absolute(Suite.PlanFile));
		if (!Suite.SchemaFile.IsEmpty()) Paths.Add(Absolute(Suite.SchemaFile));
		FESQLWorldPlan Plan;
		if (!Suite.PlanFile.IsEmpty() && Archive::ReadPlan(Paths[0], Plan, true) && !Plan.CatalogPath.IsEmpty())
			Paths.Add(Plan.CatalogPath);
		for (const FString& Path : Paths)
		{
			if (Path.IsEmpty()) continue;
			const FFileStatData Stat = IFileManager::Get().GetStatData(*Path);
			Config += FString::Printf(TEXT("\n%s|%lld|%lld"), *Path, Stat.FileSize, Stat.ModificationTime.GetTicks());
		}
		if (!Suite.ArchiveDirectory.IsEmpty()) Config += TEXT("\n") + Properties::FolderStamp(Absolute(Suite.ArchiveDirectory));
		return Config;
	}

	static bool Poll(float)
	{
		const auto& Suites = GetDefault<UESQLReleaseSettings>()->Suites;
		LastInputs.SetNum(Suites.Num());
		for (int32 I = 0; I < Suites.Num(); ++I)
		{
			const auto& Suite = Suites[I];
			const FString Input = Stamp(Suite);
			if (LastInputs[I].Equals(Input)) continue;
			LastInputs[I] = Input;
			FESQLReleaseReview Review;
			FString Error;
			const bool bOK = UESQLReleaseLibrary::CheckSQLReleaseSuite(Suite, Review, Error);
			if (!bOK)
			{
				UE_LOG(LogESQLReleases, Error, TEXT("%s failed. %s"), *Suite.PlanFile, *Error);
				for (const auto* Results : {&Review.Worlds, &Review.Players})
					for (const auto& Check : *Results)
						if (!Check.bPassed) UE_LOG(LogESQLReleases, Error, TEXT("%s failed. %s"), *Check.File, *Check.Error);
			}
			else UE_LOG(LogESQLReleases, Display, TEXT("%s passed (%d worlds, %d player files)."),
				*Suite.PlanFile, Review.Worlds.Num(), Review.Players.Num());
			if (Review.Proposal.bChanged)
				UE_LOG(LogESQLReleases, Warning, TEXT("Schema changed. Review the proposed v%d plan for %s with Check SQL Release Suite before publishing."),
					Review.Proposal.ProposedPlan.Releases.Num(), *Suite.PlanFile);
			for (const FString& Note : Review.Uncovered) UE_LOG(LogESQLReleases, Warning, TEXT("%s"), *Note);
		}
		return true;
	}
}

bool UESQLReleaseLibrary::ProposeSQLRelease(const FESQLWorldPlan& Plan, const FString& Schema,
	FESQLReleaseProposal& Proposal, FString& Error)
{
	Proposal = {};
	Error.Reset();
	if (Plan.ProfileId.IsEmpty() || Plan.Releases.Num() >= 9999)
	{
		Error = TEXT("Provide a profile and fewer than 9999 prior releases.");
		return false;
	}
	Proposal.Fingerprint = ESQL::ReleaseReview::Shape(Schema);
	if (!Plan.Releases.IsEmpty()) Proposal.PreviousFingerprint = ESQL::ReleaseReview::Shape(Plan.Releases.Last().Schema);
	if (Proposal.Fingerprint.IsEmpty() || (!Plan.Releases.IsEmpty() && Proposal.PreviousFingerprint.IsEmpty()))
	{
		Error = TEXT("Missing or unterminated SQL schema.");
		return false;
	}
	Proposal.ProposedPlan = Plan;
	Proposal.bChanged = !Proposal.Fingerprint.Equals(Proposal.PreviousFingerprint);
	if (Proposal.bChanged)
	{
		FESQLRelease Next = Plan.Releases.IsEmpty() ? FESQLRelease{} : Plan.Releases.Last();
		Next.Version = Plan.Releases.Num() + 1;
		Next.Schema = Schema;
		Next.MigrationName = FString::Printf(TEXT("%04d_schema.sql"), Next.Version);
		Next.Migration.Reset();
		Next.CopyRules.Reset();
		Next.Renames.Reset();
		Next.ExpectedChecksum = FESQLWorld::Checksum(Next);
		Proposal.ProposedPlan.Releases.Add(MoveTemp(Next));
	}
	FESQLUpgradeReport Fresh;
	return UESQLPersistenceLibrary::PreviewSQLUpgrade(Proposal.ProposedPlan, {}, Fresh, Error);
}

bool UESQLReleaseLibrary::CheckSQLReleaseSuite(const FESQLReleaseSuite& Suite, FESQLReleaseReview& Review, FString& Error)
{
	using namespace ESQL::ReleaseReview;
	Review = {};
	Error.Reset();
	FESQLWorldPlan Plan;
	if (Suite.PlanFile.IsEmpty() || Suite.ArchiveDirectory.IsEmpty() ||
		!ESQL::Archive::ReadPlan(Absolute(Suite.PlanFile), Plan, true))
	{
		Error = TEXT("Provide a valid release plan JSON file and an archive directory.");
		return false;
	}
	FString Schema = Plan.Releases.Last().Schema;
	if (!Suite.SchemaFile.IsEmpty() && !FFileHelper::LoadFileToString(Schema, *Absolute(Suite.SchemaFile)))
	{
		Error = TEXT("Cannot read the current schema.");
		return false;
	}
	if (!ProposeSQLRelease(Plan, Schema, Review.Proposal, Error)) return false;
	const auto& Proposed = Review.Proposal.ProposedPlan;
	const FString Root = Absolute(Suite.ArchiveDirectory);
	bool bOK = UESQLPersistenceLibrary::CheckSQLSaveArchive(Proposed, Root, Review.Worlds, Error, Suite.Extension);
	if (!Suite.bRequirePairs && Suite.PlayerId.IsEmpty() && Suite.PlayerTables.IsEmpty())
	{
		Coverage(Proposed, Review);
		return bOK;
	}
	if (Suite.PlayerId.IsEmpty() || Suite.PlayerTables.IsEmpty() || Suite.Extension.Equals(TEXT("player"), ESearchCase::IgnoreCase))
	{
		Error = TEXT("Profile checks require a player ID, player table declarations and a different world extension.");
		return false;
	}
	TArray<FString> Profiles;
	IFileManager::Get().FindFilesRecursive(Profiles, *Root, TEXT("*.player"), true, false);
	if (Suite.bRequirePairs)
		for (const auto& Check : Review.Worlds) Profiles.AddUnique(Check.File + TEXT(".player"));
	Profiles.Sort();
	for (const FString& File : Profiles)
	{
		auto& Check = Review.Players.AddDefaulted_GetRef();
		Check.File = File;
		const FString World = File.LeftChop(7); // Strip the .player suffix, preserving the world extension.
		const auto* Source = Review.Worlds.FindByPredicate([&](const FESQLSaveCheck& Save)
		{
			return FPaths::IsSamePath(Save.File, World);
		});
		if (!FPaths::FileExists(File) || (Suite.bRequirePairs && !Source))
			Check.Error = TEXT("Missing required world or player file.");
		else
		{
			int64 Rows = 0;
			Check.bPassed = UESQLPersistenceLibrary::PreviewSQLPlayerImport(Proposed, Source ? Source->File : FString(),
				File, Suite.PlayerId, Suite.PlayerTables, Rows, Check.Upgrade, Check.Error, true);
		}
		if (!Check.bPassed)
		{
			bOK = false;
			if (!Error.IsEmpty()) Error += TEXT(" ");
			Error += File + TEXT(" - ") + Check.Error;
		}
	}
	Coverage(Proposed, Review);
	return bOK;
}

void UESQLReleaseLibrary::BeginMonitoring()
{
	EndMonitoring();
	const auto* Settings = GetDefault<UESQLReleaseSettings>();
	if (Settings->Suites.IsEmpty()) return;
	ESQL::ReleaseReview::Poll(0);
	if (Settings->PollSeconds > 0)
		ESQL::ReleaseReview::Handle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateStatic(&ESQL::ReleaseReview::Poll), float(Settings->PollSeconds));
}

void UESQLReleaseLibrary::EndMonitoring()
{
	FTSTicker::GetCoreTicker().RemoveTicker(ESQL::ReleaseReview::Handle);
	ESQL::ReleaseReview::Handle.Reset();
	ESQL::ReleaseReview::LastInputs.Reset();
}
