// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetReport.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryState.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#if __has_include("UObject/PackageId.h")
#include "UObject/PackageId.h"
#else
#include "IO/PackageId.h"
#endif

namespace EFAssetAudit::CookRecords
{
	constexpr int64 MaxBytes = 64 * 1024 * 1024;

	// Same identifier alphabet as ef_asset_cook._read_manifest for inventory v2.
	static bool ValidIdentity(const FString& Value)
	{
		if (Value.IsEmpty() || Value.Len() > 160 || !FChar::IsAlnum(Value[0])) return false;
		for (const TCHAR Ch : Value)
		{
			if (!Ch || static_cast<uint32>(Ch) > 127 || (!FChar::IsAlnum(Ch) && !FCString::Strchr(TEXT("._+ /:-"), Ch))) return false;
		}
		return true;
	}

	// DLC mounts need not be present in the editor reading this cook.
	static bool ValidPackage(const FString& Package)
	{
		if (!Package.StartsWith(TEXT("/")) || Package.Len() > 1024) return false;
		bool bSeparator = false;
		for (const TCHAR Ch : Package)
		{
			if (Ch == '/')
			{
				if (bSeparator) return false;
				bSeparator = true;
			}
			else
			{
				if (!FChar::IsAlnum(Ch) && Ch != '_' && Ch != '-') return false;
				bSeparator = false;
			}
		}
		return !bSeparator;
	}

	struct FRecord
	{
		FName Package;
		uint64 Id;
		int64 Bytes;
	};

	// Use the registry's package index. Asset rows alone omit packages without a top-level asset.
	template <typename TState, typename FVisitor>
	static void VisitPackages(const TState& State, FVisitor Visit)
	{
		auto Continue = [&Visit](FName Name, const FAssetPackageData& Data)
		{
			Visit(Name, Data);
			return true;
		};
		if constexpr (requires { State.EnumerateAllPackages(Continue); })
		{
			State.EnumerateAllPackages(Continue);
		}
		else
		{
			for (const auto& Pair : State.GetAssetPackageDataList())
				if (Pair.Value) Visit(Pair.Key, *Pair.Value);
		}
	}
}

bool EFAssetAudit::ExportCookRecords(const FString& Registry, const FString& Profile, const FString& Destination, FString& Error)
{
	using namespace CookRecords;
	check(IsInGameThread());
	Error = TEXT("Invalid cook registry, profile or output path. Verify project file access.");
	if (!Registry.EndsWith(TEXT(".bin")) || !Profile.EndsWith(TEXT(".json")) || !Destination.EndsWith(TEXT(".json")) ||
		FPaths::IsSamePath(Destination, Registry) || FPaths::IsSamePath(Destination, Profile) ||
		!AllowedPath(Registry, false) || !AllowedPath(Profile, false) || !AllowedPath(Destination, true)) return false;

	FString Text;
	TSharedPtr<FJsonObject> Target;
	const int64 ProfileSize = IFileManager::Get().FileSize(*Profile);
	double Version = 0;
	if (ProfileSize <= 0 || ProfileSize > MaxBytes || !FFileHelper::LoadFileToString(Text, *Profile) ||
		!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Target) || !Target ||
		!Target->HasTypedField<EJson::Number>(TEXT("version")) ||
		!Target->TryGetNumberField(TEXT("version"), Version) || Version != 1)
	{
		Error = TEXT("Expected a version 1 target profile.");
		return false;
	}

	FString Json;
	auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
	Writer->WriteObjectStart();
	for (const TCHAR* FieldName : { TEXT("buildId"), TEXT("platform"), TEXT("configuration"), TEXT("packaging"),
		TEXT("compression"), TEXT("distribution"), TEXT("engine"), TEXT("method") })
	{
		FString Value;
		if (!Target->HasTypedField<EJson::String>(FieldName) || !Target->TryGetStringField(FieldName, Value) || !ValidIdentity(Value))
		{
			Error = FString::Printf(TEXT("Missing or invalid cook profile field %s."), FieldName);
			return false;
		}
		Writer->WriteValue(FieldName, Value);
	}
	FString Revision;
	if (Target->TryGetStringField(TEXT("revision"), Revision)) Writer->WriteValue(TEXT("revision"), Revision);

	// Load a private state from this cook only. Never merge it with the live editor registry.
	FAssetRegistryState State;
	FAssetRegistryLoadOptions Options;
	Options.bLoadDependencies = false;
	Options.bLoadPackageData = true;
	TUniquePtr<FArchive> Input(IFileManager::Get().CreateFileReader(*Registry));
	if (!Input || Input->TotalSize() <= 0 || !State.Load(*Input, Options) || Input->IsError() || !Input->Close())
	{
		Error = TEXT("Cannot read the cooked DevelopmentAssetRegistry.bin with this engine version.");
		return false;
	}
	Input.Reset();

	TArray<FRecord> Records;
	TSet<uint64> Ids;
	int32 UnknownSizes = 0, InvalidPackages = 0;
	int64 MinimumSize = 0;
	bool bCollision = false;
	VisitPackages(State, [&](FName Name, const FAssetPackageData& Data)
	{
		if (MinimumSize > MaxBytes || bCollision) return;
		const FString Package = Name.ToString();
		if (FPackageName::IsScriptPackage(Package)) return;
		if (!ValidPackage(Package))
		{
			++InvalidPackages;
			return;
		}
		const uint64 Id = FPackageId::FromName(Name).Value();
		if (Ids.Contains(Id))
		{
			bCollision = true;
			return;
		}
		Ids.Add(Id);
		Records.Add({ Name, Id, Data.DiskSize });
		MinimumSize += Package.Len() + 32;
		if (Data.DiskSize < 0) ++UnknownSizes;
	});
	if (Records.IsEmpty() || bCollision || MinimumSize > MaxBytes)
	{
		Error = TEXT("Cook registry has no package data, contains conflicting IDs or exceeds the 64 MiB output limit.");
		return false;
	}
	Records.Sort([](const FRecord& A, const FRecord& B) { return A.Package.LexicalLess(B.Package); });
	Writer->WriteArrayStart(TEXT("gaps"));
	if (InvalidPackages) Writer->WriteValue(FString::Printf(TEXT("%d unsupported package names omitted"), InvalidPackages));
	if (UnknownSizes) Writer->WriteValue(FString::Printf(TEXT("%d packages have no measured cooked size"), UnknownSizes));
	Writer->WriteArrayEnd();
	Writer->WriteArrayStart(TEXT("packages"));
	for (const auto& Record : Records)
	{
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("package"), Record.Package.ToString());
		// IDs are unsigned 64-bit values. Keep them lossless for IoStore CSV joins.
		Writer->WriteValue(TEXT("id"), LexToString(Record.Id));
		if (Record.Bytes < 0) Writer->WriteNull(TEXT("bytes"));
		else Writer->WriteValue(TEXT("bytes"), Record.Bytes);
		Writer->WriteObjectEnd();
		if (Json.Len() > MaxBytes) break;
	}
	Writer->WriteArrayEnd();
	Writer->WriteObjectEnd();
	if (!Writer->Close() || Json.Len() > MaxBytes || FTCHARToUTF8(*Json).Length() > MaxBytes)
	{
		Error = TEXT("Cook records exceed the 64 MiB output limit.");
		return false;
	}

	const FString Staged = Destination + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".json");
	if (!AllowedPath(Staged, true)) return false;
	if (!FFileHelper::SaveStringToFile(Json, *Staged, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
		!IFileManager::Get().Move(*Destination, *Staged, true))
	{
		IFileManager::Get().Delete(*Staged);
		Error = TEXT("Failed to publish cook records.");
		return false;
	}
	Error.Reset();
	return true;
}
