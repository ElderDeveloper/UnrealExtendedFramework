// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBCookSecurityCheck.h"

#include "Dom/JsonObject.h"
#include "EFBLog.h"
#include "HAL/FileManager.h"
#include "Interfaces/ITargetPlatform.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Settings/EFDeveloperSettings.h"
#include "UObject/ICookInfo.h"
#include "UObject/UObjectIterator.h"

FDelegateHandle FEFBCookSecurityCheck::CookStartedHandle;

namespace EFBCookSecurityPrivate
{
	static bool LooksLikeGuid(const FString& Value)
	{
		const FString Trimmed = Value.TrimStartAndEnd().TrimQuotes();
		if (Trimmed.Len() != 36)
		{
			return false;
		}
		FGuid Parsed;
		return FGuid::ParseExact(Trimmed, EGuidFormats::DigitsWithHyphens, Parsed);
	}

	static bool ContainsPrivateKeyMarker(const FString& Text)
	{
		return Text.Contains(TEXT("-----BEGIN PRIVATE KEY-----"))
			|| Text.Contains(TEXT("-----BEGIN RSA PRIVATE KEY-----"))
			|| Text.Contains(TEXT("-----BEGIN EC PRIVATE KEY-----"))
			|| Text.Contains(TEXT("-----BEGIN ENCRYPTED PRIVATE KEY-----"))
			|| Text.Contains(TEXT("-----BEGIN OPENSSH PRIVATE KEY-----"));
	}

	static bool IsSkippedBinaryExtension(const FString& ExtLower)
	{
		static const TSet<FString> BinaryExts = {
			TEXT("uasset"), TEXT("umap"), TEXT("uexp"), TEXT("ubulk"), TEXT("uptnl"),
			TEXT("pak"), TEXT("utoc"), TEXT("ucas"),
			TEXT("png"), TEXT("jpg"), TEXT("jpeg"), TEXT("tga"), TEXT("bmp"), TEXT("dds"), TEXT("exr"), TEXT("hdr"), TEXT("ico"), TEXT("webp"),
			TEXT("wav"), TEXT("ogg"), TEXT("mp3"), TEXT("flac"), TEXT("mp4"), TEXT("webm"), TEXT("mov"), TEXT("avi"),
			TEXT("ttf"), TEXT("otf"), TEXT("woff"), TEXT("woff2"),
			TEXT("dll"), TEXT("exe"), TEXT("so"), TEXT("dylib"), TEXT("a"), TEXT("lib"), TEXT("pdb"), TEXT("obj"), TEXT("o"),
			TEXT("zip"), TEXT("gz"), TEXT("7z"), TEXT("tar"), TEXT("rar"), TEXT("fbx"), TEXT("glb"), TEXT("gltf"), TEXT("bin")
		};
		return BinaryExts.Contains(ExtLower);
	}

	static FString NormalizeDirForDedup(const FString& DirPath)
	{
		FString Norm = FPaths::ConvertRelativePathToFull(DirPath);
		FPaths::NormalizeFilename(Norm);
		FPaths::CollapseRelativeDirectories(Norm);
		if (!Norm.EndsWith(TEXT("/")))
		{
			Norm += TEXT("/");
		}
		return Norm;
	}

	static bool HasPackagingFailFlagInGameIni(const FString& GameIniPath)
	{
		FString IniContent;
		if (!FFileHelper::LoadFileToString(IniContent, *GameIniPath))
		{
			return false;
		}
		TArray<FString> Lines;
		IniContent.ParseIntoArrayLines(Lines);
		bool bInPackagingSection = false;
		for (const FString& RawLine : Lines)
		{
			const FString Line = RawLine.TrimStartAndEnd();
			if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#")))
			{
				continue;
			}
			if (Line.StartsWith(TEXT("[")))
			{
				bInPackagingSection = Line.Equals(TEXT("[/Script/UnrealEd.ProjectPackagingSettings]"), ESearchCase::IgnoreCase);
				continue;
			}
			if (!bInPackagingSection)
			{
				continue;
			}
			if (Line.StartsWith(TEXT("BuildConfiguration="), ESearchCase::IgnoreCase))
			{
				const FString Value = Line.Mid(19).TrimStartAndEnd();
				if (Value.Equals(TEXT("PPBC_Shipping"), ESearchCase::IgnoreCase)
					|| Value.Equals(TEXT("PPBC_Test"), ESearchCase::IgnoreCase))
				{
					return true;
				}
			}
			else if (Line.StartsWith(TEXT("ForDistribution="), ESearchCase::IgnoreCase))
			{
				const FString Value = Line.Mid(16).TrimStartAndEnd();
				if (Value.Equals(TEXT("True"), ESearchCase::IgnoreCase) || Value == TEXT("1"))
				{
					return true;
				}
			}
		}
		return false;
	}

	static bool LooksLikeServiceAccountJson(const FString& Text)
	{
		if (!Text.Contains(TEXT("service_account")) || !Text.Contains(TEXT("private_key")))
		{
			return false;
		}
		TSharedPtr<FJsonObject> Obj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
		{
			return false;
		}
		FString TypeVal, PrivKey;
		return Obj->TryGetStringField(TEXT("type"), TypeVal)
			&& TypeVal.Equals(TEXT("service_account"), ESearchCase::IgnoreCase)
			&& Obj->TryGetStringField(TEXT("private_key"), PrivKey)
			&& !PrivKey.IsEmpty();
	}
}

void FEFBCookSecurityCheck::RegisterCookHook()
{
#if WITH_EDITOR
	if (!CookStartedHandle.IsValid())
	{
		CookStartedHandle = UE::Cook::FDelegates::CookStarted.AddStatic(&FEFBCookSecurityCheck::HandleCookStarted);
	}
#endif
}

void FEFBCookSecurityCheck::UnregisterCookHook()
{
#if WITH_EDITOR
	if (CookStartedHandle.IsValid())
	{
		UE::Cook::FDelegates::CookStarted.Remove(CookStartedHandle);
		CookStartedHandle.Reset();
	}
#endif
}

void FEFBCookSecurityCheck::HandleCookStarted(UE::Cook::ICookInfo& CookInfo)
{
#if WITH_EDITOR
	if (CookInfo.GetCookType() != UE::Cook::ECookType::ByTheBook)
	{
		return;
	}

	TArray<FString> PlatformNames;
	for (const ITargetPlatform* Platform : CookInfo.GetSessionPlatforms())
	{
		if (Platform)
		{
			PlatformNames.AddUnique(Platform->IniPlatformName());
		}
	}

	const FString ProjectDir = FPaths::ProjectDir();
	const TArray<FEFBCookSecurityFinding> Findings = ScanProject(ProjectDir, PlatformNames, /*bCheckLoadedEFSecrets=*/true);
	if (Findings.IsEmpty())
	{
		return;
	}

	const bool bFail = ShouldFailCook(ProjectDir, FCommandLine::Get(), PlatformNames);
	for (const FEFBCookSecurityFinding& Finding : Findings)
	{
		if (bFail)
		{
			UE_LOG(LogExtendedFirebase, Error,
				TEXT("[Firebase Cook Security Check FAILED] (%s) %s: %s"),
				*Finding.Category, *Finding.SourcePath, *Finding.Description);
		}
		else
		{
			UE_LOG(LogExtendedFirebase, Warning,
				TEXT("[Firebase Cook Security Check] (%s) %s: %s (would fail Shipping/Test cook or -FirebaseCookCheck=Fail)"),
				*Finding.Category, *Finding.SourcePath, *Finding.Description);
		}
	}
#endif
}

bool FEFBCookSecurityCheck::ShouldFailCook(const FString& ProjectDir, const FString& CommandLine, const TArray<FString>& TargetPlatformNames)
{
	FString Mode;
	if (FParse::Value(*CommandLine, TEXT("-FirebaseCookCheck="), Mode))
	{
		if (Mode.Equals(TEXT("Fail"), ESearchCase::IgnoreCase))
		{
			return true;
		}
		if (Mode.Equals(TEXT("Warn"), ESearchCase::IgnoreCase))
		{
			return false;
		}
	}

	// Inspect DefaultGame.ini + per-platform *Game.ini [/Script/UnrealEd.ProjectPackagingSettings] BuildConfiguration & ForDistribution (§13).
	if (EFBCookSecurityPrivate::HasPackagingFailFlagInGameIni(ProjectDir / TEXT("Config") / TEXT("DefaultGame.ini")))
	{
		return true;
	}

	for (const FString& PlatformName : TargetPlatformNames)
	{
		if (EFBCookSecurityPrivate::HasPackagingFailFlagInGameIni(ProjectDir / TEXT("Config") / PlatformName / (PlatformName + TEXT("Game.ini")))
			|| EFBCookSecurityPrivate::HasPackagingFailFlagInGameIni(ProjectDir / TEXT("Platforms") / PlatformName / TEXT("Config") / (PlatformName + TEXT("Game.ini"))))
		{
			return true;
		}
	}

	return false;
}

TSet<FString> FEFBCookSecurityCheck::CollectEFSecretPropertyNamesLower()
{
	TSet<FString> Names;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		UClass* Cls = *It;
		if (!Cls || Cls->HasAnyClassFlags(CLASS_Abstract) || !Cls->IsChildOf(UEFDeveloperSettings::StaticClass()))
		{
			continue;
		}
		for (TFieldIterator<FProperty> PropIt(Cls); PropIt; ++PropIt)
		{
			const FProperty* Prop = *PropIt;
#if WITH_EDITOR
			if (Prop && Prop->HasMetaData(TEXT("EFSecret")))
			{
				Names.Add(Prop->GetName().ToLower());
			}
#endif
		}
	}
	return Names;
}

void FEFBCookSecurityCheck::CollectStagedDirectoriesFromIni(const FString& IniFilePath, const FString& ProjectDir, TArray<FString>& OutDirs)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *IniFilePath))
	{
		return;
	}

	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines);
	for (const FString& RawLine : Lines)
	{
		const FString Line = RawLine.TrimStartAndEnd();
		// Skip comments and removal lines (-DirectoriesToAlwaysStage...)
		if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("-")))
		{
			continue;
		}
		if (Line.Contains(TEXT("DirectoriesToAlwaysStageAsNonUFS"), ESearchCase::IgnoreCase)
			|| Line.Contains(TEXT("DirectoriesToAlwaysStageAsUFS"), ESearchCase::IgnoreCase))
		{
			const int32 PathIdx = Line.Find(TEXT("Path="), ESearchCase::IgnoreCase);
			if (PathIdx != INDEX_NONE)
			{
				FString Sub = Line.Mid(PathIdx + 5).TrimStartAndEnd();
				int32 CloseParen = INDEX_NONE;
				if (Sub.FindChar(TEXT(')'), CloseParen))
				{
					Sub = Sub.Left(CloseParen);
				}
				Sub = Sub.TrimStartAndEnd().TrimQuotes();
				if (!Sub.IsEmpty())
				{
					const FString Candidate = FPaths::IsRelative(Sub) ? (ProjectDir / TEXT("Content") / Sub) : Sub;
					const FString CandidateFromRoot = FPaths::IsRelative(Sub) ? (ProjectDir / Sub) : Sub;
					if (IFileManager::Get().DirectoryExists(*Candidate))
					{
						OutDirs.AddUnique(FPaths::ConvertRelativePathToFull(Candidate));
					}
					else if (IFileManager::Get().DirectoryExists(*CandidateFromRoot))
					{
						OutDirs.AddUnique(FPaths::ConvertRelativePathToFull(CandidateFromRoot));
					}
				}
			}
		}
	}
}

void FEFBCookSecurityCheck::ScanDirectoryForSecretFiles(const FString& DirPath, TArray<FEFBCookSecurityFinding>& OutFindings)
{
	IFileManager& FM = IFileManager::Get();
	if (!FM.DirectoryExists(*DirPath))
	{
		return;
	}

	TArray<FString> Files;
	FM.FindFilesRecursive(Files, *DirPath, TEXT("*.*"), true, false);
	for (const FString& FilePath : Files)
	{
		const FString Ext = FPaths::GetExtension(FilePath).ToLower();
		if (EFBCookSecurityPrivate::IsSkippedBinaryExtension(Ext))
		{
			continue;
		}
		if (FM.FileSize(*FilePath) > 2 * 1024 * 1024)
		{
			continue; // Skip huge non-key files
		}

		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *FilePath))
		{
			continue;
		}

		if (EFBCookSecurityPrivate::LooksLikeServiceAccountJson(Text))
		{
			OutFindings.Add({
				TEXT("ServiceAccountKey"),
				FilePath,
				TEXT("Firebase service-account JSON containing a private_key was found in a staged/packaged directory. Remove it from the project and use environment variables or FEFCredentialStore.")
			});
		}
		else if (EFBCookSecurityPrivate::ContainsPrivateKeyMarker(Text))
		{
			OutFindings.Add({
				TEXT("PrivateKeyFile"),
				FilePath,
				TEXT("PEM private key block found inside a staged/packaged directory.")
			});
		}
	}
}

void FEFBCookSecurityCheck::ScanIniFileForSecrets(const FString& IniFilePath, const TSet<FString>& EFSecretPropertyNamesLower, TArray<FEFBCookSecurityFinding>& OutFindings)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *IniFilePath))
	{
		return;
	}

	if (EFBCookSecurityPrivate::ContainsPrivateKeyMarker(Text))
	{
		OutFindings.Add({
			TEXT("IniPrivateKey"),
			IniFilePath,
			TEXT("PEM private key marker found inside a staged ini file.")
		});
	}

	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines);
	for (int32 LineIdx = 0; LineIdx < Lines.Num(); ++LineIdx)
	{
		const FString Line = Lines[LineIdx].TrimStartAndEnd();
		if (Line.IsEmpty() || Line.StartsWith(TEXT(";")) || Line.StartsWith(TEXT("#")) || Line.StartsWith(TEXT("[")) || Line.StartsWith(TEXT("-")))
		{
			continue;
		}

		FString Key, Value;
		if (!Line.Split(TEXT("="), &Key, &Value))
		{
			continue;
		}
		Key.TrimStartAndEndInline();
		if (Key.StartsWith(TEXT("+")) || Key.StartsWith(TEXT(".")))
		{
			Key.RightChopInline(1);
			Key.TrimStartAndEndInline();
		}
		Value.TrimStartAndEndInline();
		Value = Value.TrimQuotes();
		if (Value.IsEmpty())
		{
			continue;
		}

		const FString LowerKey = Key.ToLower();
		if (LowerKey.Contains(TEXT("ga4apisecret")) || LowerKey.Contains(TEXT("api_secret")) || LowerKey.Contains(TEXT("measurementsecret")))
		{
			OutFindings.Add({
				TEXT("IniGa4Secret"),
				FString::Printf(TEXT("%s:%d"), *IniFilePath, LineIdx + 1),
				FString::Printf(TEXT("GA4 API secret key '%s' found in staged ini file."), *Key)
			});
		}
		else if ((LowerKey.Contains(TEXT("debugtoken")) || LowerKey.Contains(TEXT("appcheckdebug")))
			&& (EFBCookSecurityPrivate::LooksLikeGuid(Value) || Value.Len() >= 16))
		{
			OutFindings.Add({
				TEXT("IniDebugToken"),
				FString::Printf(TEXT("%s:%d"), *IniFilePath, LineIdx + 1),
				FString::Printf(TEXT("App Check debug token key '%s' found in staged ini file."), *Key)
			});
		}
		else if (LowerKey.Contains(TEXT("private_key")) || LowerKey.Contains(TEXT("serviceaccountjson")))
		{
			OutFindings.Add({
				TEXT("IniServiceAccount"),
				FString::Printf(TEXT("%s:%d"), *IniFilePath, LineIdx + 1),
				FString::Printf(TEXT("Service-account credential key '%s' found in staged ini file."), *Key)
			});
		}
		else if (EFSecretPropertyNamesLower.Contains(LowerKey))
		{
			OutFindings.Add({
				TEXT("IniEFSecret"),
				FString::Printf(TEXT("%s:%d"), *IniFilePath, LineIdx + 1),
				FString::Printf(TEXT("EFSecret-tagged property '%s' has a non-empty value in a staged ini file."), *Key)
			});
		}
	}
}

TArray<FEFBCookSecurityFinding> FEFBCookSecurityCheck::ScanProject(
	const FString& ProjectDir,
	const TArray<FString>& TargetPlatformNames,
	bool bCheckLoadedEFSecrets)
{
	TArray<FEFBCookSecurityFinding> Findings;
	if (ProjectDir.IsEmpty())
	{
		return Findings;
	}

	const FString ConfigDir = ProjectDir / TEXT("Config");
	const FString PlatformsDir = ProjectDir / TEXT("Platforms");
	const FString ContentDir = ProjectDir / TEXT("Content");

	TArray<FString> DirsToScan;
	DirsToScan.AddUnique(FPaths::ConvertRelativePathToFull(ContentDir));
	DirsToScan.AddUnique(FPaths::ConvertRelativePathToFull(ConfigDir));

	// Scan Default*.ini and every target platform's Config/<Platform>/*.ini AND Platforms/<Platform>/Config/*.ini (§13)
	TArray<FString> IniFilesToScan;
	auto AddInisInDir = [&IniFilesToScan](const FString& Dir)
	{
		if (!IFileManager::Get().DirectoryExists(*Dir)) return;
		TArray<FString> FoundInis;
		IFileManager::Get().FindFiles(FoundInis, *(Dir / TEXT("*.ini")), true, false);
		for (const FString& File : FoundInis)
		{
			IniFilesToScan.AddUnique(Dir / File);
		}
	};

	AddInisInDir(ConfigDir);

	TArray<FString> Platforms = TargetPlatformNames;
	if (Platforms.IsEmpty())
	{
		TArray<FString> SubDirs;
		IFileManager::Get().FindFiles(SubDirs, *(ConfigDir / TEXT("*")), false, true);
		for (const FString& D : SubDirs) Platforms.AddUnique(D);
		if (IFileManager::Get().DirectoryExists(*PlatformsDir))
		{
			TArray<FString> PlatSubDirs;
			IFileManager::Get().FindFiles(PlatSubDirs, *(PlatformsDir / TEXT("*")), false, true);
			for (const FString& D : PlatSubDirs) Platforms.AddUnique(D);
		}
	}

	for (const FString& PlatformName : Platforms)
	{
		AddInisInDir(ConfigDir / PlatformName);
		AddInisInDir(PlatformsDir / PlatformName / TEXT("Config"));
	}

	const TSet<FString> EFSecretNames = CollectEFSecretPropertyNamesLower();
	for (const FString& IniFile : IniFilesToScan)
	{
		ScanIniFileForSecrets(IniFile, EFSecretNames, Findings);
		CollectStagedDirectoriesFromIni(IniFile, ProjectDir, DirsToScan);
	}

	// Deduplicate nested directories so a subfolder under Content/ or Config/ isn't scanned twice.
	TArray<FString> NormalizedDirs;
	for (const FString& Dir : DirsToScan)
	{
		NormalizedDirs.AddUnique(EFBCookSecurityPrivate::NormalizeDirForDedup(Dir));
	}
	NormalizedDirs.Sort([](const FString& A, const FString& B) { return A.Len() < B.Len(); });

	TArray<FString> TopLevelDirs;
	for (const FString& Candidate : NormalizedDirs)
	{
		bool bCoveredByParent = false;
		for (const FString& Parent : TopLevelDirs)
		{
#if PLATFORM_WINDOWS
			if (Candidate.StartsWith(Parent, ESearchCase::IgnoreCase))
#else
			if (Candidate.StartsWith(Parent, ESearchCase::CaseSensitive))
#endif
			{
				bCoveredByParent = true;
				break;
			}
		}
		if (!bCoveredByParent)
		{
			TopLevelDirs.Add(Candidate);
		}
	}

	for (const FString& Dir : TopLevelDirs)
	{
		ScanDirectoryForSecretFiles(Dir, Findings);
	}

	// Scan all loaded UEFDeveloperSettings subclasses via FindShippedSecrets() (§13)
	if (bCheckLoadedEFSecrets)
	{
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* Cls = *It;
			if (!Cls || Cls->HasAnyClassFlags(CLASS_Abstract) || !Cls->IsChildOf(UEFDeveloperSettings::StaticClass()))
			{
				continue;
			}
			const UEFDeveloperSettings* CDO = Cast<UEFDeveloperSettings>(Cls->GetDefaultObject());
			if (!CDO)
			{
				continue;
			}
			const TArray<FString> Secrets = CDO->FindShippedSecrets();
			for (const FString& PropName : Secrets)
			{
				Findings.Add({
					TEXT("EFSecret"),
					FString::Printf(TEXT("%s.%s"), *Cls->GetName(), *PropName),
					TEXT("Developer settings property marked EFSecret holds a value saved into Default*.ini.")
				});
			}
		}
	}

	return Findings;
}
