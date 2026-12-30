// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAudit.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/AssetManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonWriter.h"

namespace EFAssetAudit
{
	static void ParsePackages(const FString& Text, FSources& Sources, TSet<FName>* Candidates)
	{
		if (Text.IsEmpty()) return;
		TArray<FString> Tokens;
		Text.ParseIntoArray(Tokens, TEXT(","), false);
		for (FString& Path : Tokens)
		{
			Path.TrimStartAndEndInline();
			const FString Package = FPackageName::ObjectPathToPackageName(Path);
			if (!FPackageName::IsValidLongPackageName(Package, true) || FPackageName::IsScriptPackage(Package) ||
				(Path != Package && !FPackageName::IsValidObjectPath(Path)))
			{
				Sources.Gaps.AddUnique(TEXT("Invalid content path or unmounted package: ") + Path.Left(512));
				continue;
			}
			if (Candidates)
			{
				if (Candidates->Num() >= 50000)
				{
					Sources.Gaps.AddUnique(TEXT("Candidate limit reached (50000)."));
					break;
				}
				Candidates->Add(FName(*Package));
			}
			else Sources.Add(FName(*Package), TEXT("Explicit"));
		}
	}

	static void AddManagerRoots(UAssetManager& Manager, FSources& Sources)
	{
		TArray<FPrimaryAssetTypeInfo> Types;
		Manager.GetPrimaryAssetTypeInfoList(Types);
		if (Types.IsEmpty()) Sources.Gaps.Add(TEXT("Asset Manager has no registered primary types."));
		for (const auto& Type : Types)
		{
			TArray<FPrimaryAssetId> Ids;
			Manager.GetPrimaryAssetIdList(Type.PrimaryAssetType, Ids);
			for (const auto& Id : Ids)
			{
				if (Manager.GetPrimaryAssetRules(Id).CookRule != EPrimaryAssetCookRule::AlwaysCook) continue;
				const FSoftObjectPath Path = Manager.GetPrimaryAssetPath(Id);
				if (Path.IsNull()) Sources.Gaps.Add(TEXT("Unresolved AlwaysCook rule for ") + Id.ToString());
				else Sources.Add(FName(*Path.GetLongPackageName()), TEXT("Asset Manager AlwaysCook"));
			}
		}
	}

	FReport Scan(const FOptions& Options)
	{
		check(IsInGameThread());
		FSources Sources;
		TSet<FName> Candidates;
		ParsePackages(Options.Roots, Sources, nullptr);
		ParsePackages(Options.Candidates, Sources, &Candidates);
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		if (Registry.IsLoadingAssets()) Sources.Gaps.Add(TEXT("Registry discovery is still running. Repeat after indexing."));
		auto* Manager = UAssetManager::GetIfInitialized();
		if (Options.bManager)
		{
			if (Manager) AddManagerRoots(*Manager, Sources);
			else Sources.Gaps.Add(TEXT("Asset Manager unavailable."));
		}
		else Sources.Notes.Add(TEXT("AlwaysCook primary asset roots were not requested."));
		if (Options.bProviders)
		{
			if (!OnGatherSources().IsBound()) Sources.Gaps.Add(TEXT("Requested external sources but no providers are registered."));
			else OnGatherSources().Broadcast(Sources);
		}
		else Sources.Notes.Add(TEXT("External roots, including SQL catalogs, were not requested."));
		Sources.Notes.Add(TEXT("Saved editor metadata only. Platform overrides, unmounted DLC, runtime paths and final cook output are not verified."));
		Sources.Notes.Add(FString::Printf(TEXT("Scan bounds: depth %d, packages %d."),
			FMath::Clamp(Options.MaxDepth, 0, 32), FMath::Clamp(Options.MaxPackages, 1, 50000)));

		auto Metadata = [&Registry](FName Package, TArray<FAssetData>& Data)
		{
			Registry.GetAssetsByPackageName(Package, Data, true);
			return !Data.IsEmpty();
		};
		for (FName Candidate : Candidates)
		{
			TArray<FAssetData> Data;
			if (!Metadata(Candidate, Data)) Sources.Gaps.Add(TEXT("Candidate absent from registry: ") + Candidate.ToString());
		}

		bool bUnresolvedManager = false;
		auto Expand = [&](FName Package, TArray<FLink>& Out)
		{
			using namespace UE::AssetRegistry;
			TArray<FAssetData> Data;
			const bool bKnown = Metadata(Package, Data);
			auto Query = [&](const FAssetIdentifier& From, EDependencyCategory Category, EDependencyQuery Filter, const TCHAR* Kind)
			{
				TArray<FAssetIdentifier> Targets;
				Registry.GetDependencies(From, Targets, Category, FDependencyQuery(Filter));
				for (const FAssetIdentifier& Target : Targets)
				{
					FName Name = Target.PackageName;
					if (Name.IsNone() && Target.GetPrimaryAssetId().IsValid() && Manager)
					{
						const FSoftObjectPath Path = Manager->GetPrimaryAssetPath(Target.GetPrimaryAssetId());
						if (!Path.IsNull()) Name = FName(*Path.GetLongPackageName());
					}
					if (Name.IsNone()) bUnresolvedManager = true;
					else if (!FPackageName::IsScriptPackage(Name.ToString())) Out.Add(FLink{Name, FString(Kind)});
				}
			};
			const FAssetIdentifier From(Package);
			Query(From, EDependencyCategory::Package, EDependencyQuery::Hard, TEXT("Hard"));
			Query(From, EDependencyCategory::Package, EDependencyQuery::Soft, TEXT("Soft"));
			Query(From, EDependencyCategory::Manage, EDependencyQuery::NoRequirements, TEXT("Manage"));
			// Management edges can originate at a primary ID, not just a package node.
			if (Manager)
			{
				for (const auto& Asset : Data)
				{
					const auto Id = Manager->GetPrimaryAssetIdForPath(Asset.GetSoftObjectPath());
					if (Id.IsValid()) Query(FAssetIdentifier(Id), EDependencyCategory::Manage, EDependencyQuery::NoRequirements, TEXT("Manage"));
				}
			}
			return bKnown;
		};
		if (!Manager) Sources.Gaps.AddUnique(TEXT("Primary asset management links may be incomplete."));
		auto Report = Traverse(Options, Sources, Candidates.Array(), Expand);
		if (bUnresolvedManager)
		{
			Report.Gaps.Add(TEXT("Some management targets have no known package."));
			for (auto& Row : Report.Rows) if (Row.Chain.IsEmpty()) Row.Status = TEXT("Coverage incomplete");
		}
		return Report;
	}

	bool FReport::Save(const FString& File) const
	{
		const FString Path = FPaths::ConvertRelativePathToFull(File);
		if (!FPaths::GetExtension(Path).Equals(TEXT("json"), ESearchCase::IgnoreCase) ||
			!EFJson::IsFileAccessAllowed(Path, true, TEXT("AssetAudit"))) return false;
		FString Json;
		auto W = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
		W->WriteObjectStart();
		W->WriteValue(TEXT("schema"), TEXT("Extended.AssetAudit.1"));
		W->WriteValue(TEXT("visitedPackages"), Visited);
		W->WriteArrayStart(TEXT("gaps"));
		for (const auto& Gap : Gaps) W->WriteValue(Gap);
		W->WriteArrayEnd();
		W->WriteArrayStart(TEXT("notes"));
		for (const auto& Note : Notes) W->WriteValue(Note);
		W->WriteArrayEnd();
		W->WriteArrayStart(TEXT("packages"));
		for (const auto& Row : Rows)
		{
			W->WriteObjectStart();
			W->WriteValue(TEXT("package"), Row.Package);
			W->WriteValue(TEXT("status"), Row.Status);
			W->WriteValue(TEXT("source"), Row.Source);
			W->WriteValue(TEXT("chain"), Row.Chain);
			W->WriteObjectEnd();
			if (Json.Len() > 64 * 1024 * 1024) return false;
		}
		W->WriteArrayEnd();
		W->WriteObjectEnd();
		W->Close();
		return FTCHARToUTF8(*Json).Length() <= 64 * 1024 * 1024 &&
			FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
}
