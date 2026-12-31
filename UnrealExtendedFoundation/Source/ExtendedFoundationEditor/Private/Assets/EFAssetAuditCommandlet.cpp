// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAuditCommandlet.h"
#include "EFAssetAudit.h"
#include "EFAssetReport.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/Paths.h"

DEFINE_LOG_CATEGORY_STATIC(LogEFAssetAudit, Log, All);

UEFAssetAuditCommandlet::UEFAssetAuditCommandlet(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	IsEditor = true;
	IsClient = IsServer = false;
	LogToConsole = true;
}

int32 UEFAssetAuditCommandlet::Main(const FString& Params)
{
	FString Registry;
	if (FParse::Value(*Params, TEXT("-CookRegistry="), Registry))
	{
		FString Profile, Destination, Error;
		const FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		if (!FParse::Value(*Params, TEXT("-Profile="), Profile) ||
			!FParse::Value(*Params, TEXT("-CookRecords="), Destination) ||
			!EFAssetAudit::ExportCookRecords(FPaths::ConvertRelativePathToFull(Project, Registry),
				FPaths::ConvertRelativePathToFull(Project, Profile), FPaths::ConvertRelativePathToFull(Project, Destination), Error))
		{
			UE_LOG(LogEFAssetAudit, Error, TEXT("Cook export requires -CookRegistry=, -Profile= and -CookRecords=. %s"), *Error);
			return 2;
		}
		return 0;
	}
	EFAssetAudit::FOptions Options;
	FParse::Value(*Params, TEXT("Roots="), Options.Roots, false);
	FParse::Value(*Params, TEXT("Candidates="), Options.Candidates, false);
	FParse::Value(*Params, TEXT("Gaps="), Options.Gaps, false);
	FParse::Value(*Params, TEXT("MaxDepth="), Options.MaxDepth);
	FParse::Value(*Params, TEXT("MaxPackages="), Options.MaxPackages);
	Options.bManager = FParse::Param(*Params, TEXT("Manager"));
	Options.bProviders = FParse::Param(*Params, TEXT("Providers"));
	FParse::Value(*Params, TEXT("MaxEdges="), Options.MaxEdges);
	FParse::Value(*Params, TEXT("-BuildId="), Options.BuildId);
	const bool bUnified = FParse::Param(*Params, TEXT("Unified"));
	if ((!bUnified && Options.Roots.IsEmpty() && !Options.bManager && !Options.bProviders) ||
		Options.MaxDepth < 0 || Options.MaxDepth > 32 || Options.MaxPackages < 1 || Options.MaxPackages > 50000 ||
		Options.MaxEdges < 1 || Options.MaxEdges > 500000)
	{
		UE_LOG(LogEFAssetAudit, Error, TEXT("Supply -Roots=, -Manager or -Providers. Depth 0..32, packages 1..50000, edges 1..500000."));
		return 2;
	}

	FString File;
	if (!FParse::Value(*Params, TEXT("-Report="), File)) File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / (bUnified ? TEXT("Assets/Report.json") : TEXT("AssetAudit.json")));
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().SearchAllAssets(true);
	if (bUnified)
	{
		EFAssetAudit::FReportInputs Inputs;
		Inputs.ScanOptions = Options;
		Inputs.bRequireComplete = FParse::Param(*Params, TEXT("RequireComplete"));
		Inputs.bFailOnPolicy = FParse::Param(*Params, TEXT("FailOnPolicy"));
		FParse::Value(*Params, TEXT("-Profile="), Inputs.Profile);
		FParse::Value(*Params, TEXT("-BuildInventory="), Inputs.Inventory);
		FParse::Value(*Params, TEXT("-BaselineInventory="), Inputs.Baseline);
		FParse::Value(*Params, TEXT("-Graph="), Inputs.Graph);
		FParse::Value(*Params, TEXT("-AssetTrace="), Inputs.Trace);
		FParse::Value(*Params, TEXT("-Html="), Inputs.Html);
		EFAssetAudit::FReportJob Job;
		FString Error;
		const int32 Code = Job.Prepare(Inputs, File, Error) ? Job.Execute(Error) : 2;
		if (Code == 2 || !Job.Save(File))
		{
			UE_LOG(LogEFAssetAudit, Error, TEXT("Cannot generate or write %s. %s"), *File, *Error);
			return 2;
		}
		UE_LOG(LogEFAssetAudit, Display, TEXT("Foundation asset report %s (exit %d)"), *File, Code);
		return Code;
	}
	if (FParse::Param(*Params, TEXT("GraphSnapshot")))
		File = FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), File);
	const auto Report = EFAssetAudit::Scan(Options);
	if (!Report.Save(File, FParse::Param(*Params, TEXT("GraphSnapshot"))))
	{
		UE_LOG(LogEFAssetAudit, Error, TEXT("Cannot write JSON report to %s"), *File);
		return 2;
	}
	UE_LOG(LogEFAssetAudit, Display, TEXT("%d packages visited, %d rows, %d coverage gaps. %s"),
		Report.Visited, Report.Rows.Num(), Report.Gaps.Num(), *File);
	return FParse::Param(*Params, TEXT("RequireComplete")) && !Report.Gaps.IsEmpty() ? 1 : 0;
}
