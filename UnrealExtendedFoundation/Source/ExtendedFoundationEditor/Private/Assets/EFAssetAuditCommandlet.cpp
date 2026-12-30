// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAuditCommandlet.h"
#include "EFAssetAudit.h"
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
	EFAssetAudit::FOptions Options;
	FParse::Value(*Params, TEXT("Roots="), Options.Roots, false);
	FParse::Value(*Params, TEXT("Candidates="), Options.Candidates, false);
	FParse::Value(*Params, TEXT("Gaps="), Options.Gaps, false);
	FParse::Value(*Params, TEXT("MaxDepth="), Options.MaxDepth);
	FParse::Value(*Params, TEXT("MaxPackages="), Options.MaxPackages);
	Options.bManager = FParse::Param(*Params, TEXT("Manager"));
	Options.bProviders = FParse::Param(*Params, TEXT("Providers"));
	if ((Options.Roots.IsEmpty() && !Options.bManager && !Options.bProviders) ||
		Options.MaxDepth < 0 || Options.MaxDepth > 32 || Options.MaxPackages < 1 || Options.MaxPackages > 50000)
	{
		UE_LOG(LogEFAssetAudit, Error, TEXT("Supply -Roots=, -Manager or -Providers. Depth 0..32, packages 1..50000."));
		return 2;
	}

	FString File;
	if (!FParse::Value(*Params, TEXT("Report="), File)) File = FPaths::ProjectSavedDir() / TEXT("AssetAudit.json");
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().SearchAllAssets(true);
	const auto Report = EFAssetAudit::Scan(Options);
	if (!Report.Save(File))
	{
		UE_LOG(LogEFAssetAudit, Error, TEXT("Cannot write JSON report to %s"), *File);
		return 2;
	}
	UE_LOG(LogEFAssetAudit, Display, TEXT("%d packages visited, %d rows, %d coverage gaps. %s"),
		Report.Visited, Report.Rows.Num(), Report.Gaps.Num(), *File);
	return FParse::Param(*Params, TEXT("RequireComplete")) && !Report.Gaps.IsEmpty() ? 1 : 0;
}
