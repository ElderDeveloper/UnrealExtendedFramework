// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Core/EFBAdminCredentials.h"

#include "Crypto/EFBJwt.h"
#include "Credentials/EFCredentialStore.h"
#include "Dom/JsonObject.h"
#include "EFBLog.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBAdminCredentialsPrivate
{
	FString NormalizeAbsPath(const FString& Path)
	{
		FString Full = FPaths::ConvertRelativePathToFull(Path);
		FPaths::NormalizeFilename(Full);
		FPaths::CollapseRelativeDirectories(Full);
		if (!Full.EndsWith(TEXT("/")))
		{
			Full += TEXT("/");
		}
		return Full;
	}

	bool IsUnderDirectory(const FString& FilePath, const FString& DirPath)
	{
		if (FilePath.IsEmpty() || DirPath.IsEmpty())
		{
			return false;
		}
		FString FullFile = FPaths::ConvertRelativePathToFull(FilePath);
		FPaths::NormalizeFilename(FullFile);
		FPaths::CollapseRelativeDirectories(FullFile);

		const FString NormDir = NormalizeAbsPath(DirPath);
#if PLATFORM_WINDOWS
		return FullFile.StartsWith(NormDir, ESearchCase::IgnoreCase);
#else
		return FullFile.StartsWith(NormDir, ESearchCase::CaseSensitive);
#endif
	}

	bool IsRunningAsServerOrHeadlessTool()
	{
#if UE_SERVER
		return true;
#else
		return IsRunningDedicatedServer() || IsRunningCommandlet();
#endif
	}
}

bool EFBAdminCredentials::IsHostAllowed(const UGameInstance* GameInstance, FString& OutDeniedReason)
{
	if (!EFBJwt::IsAdminCompiledIn())
	{
		OutDeniedReason = TEXT("ExtendedFirebaseAdmin is compiled out of Test/Shipping Game and Client targets.");
		return false;
	}

#if UE_SERVER
	return true;
#else
	if (IsRunningDedicatedServer() || IsRunningCommandlet())
	{
		return true;
	}

	if (GameInstance != nullptr)
	{
		if (GameInstance->IsDedicatedServerInstance())
		{
			return true;
		}

		// Never allow listen servers or game clients outside PIE opt-in (§9.1).
		if (const UWorld* World = GameInstance->GetWorld())
		{
			const ENetMode NetMode = World->GetNetMode();
			if (NetMode == NM_DedicatedServer)
			{
				return true;
			}
			if (NetMode == NM_ListenServer)
			{
				OutDeniedReason = TEXT("ExtendedFirebaseAdmin is not permitted on listen servers or P2P hosts.");
				return false;
			}
		}

#if WITH_EDITOR
		if (GIsEditor)
		{
			const UEFBAdminSettings* Settings = UEFBAdminSettings::Get();
			if (Settings && Settings->bAllowAdminInPIEClients)
			{
				return true;
			}
			// Non-PIE editor or standalone game instance check:
			if (const UWorld* World = GameInstance->GetWorld())
			{
				if (World->WorldType == EWorldType::PIE || World->WorldType == EWorldType::Game)
				{
					OutDeniedReason = TEXT("Admin subsystems are disabled on PIE clients unless UEFBAdminSettings::bAllowAdminInPIEClients is enabled.");
					return false;
				}
			}
			return true;
		}
#endif

#if defined(EFB_ALLOW_ADMIN_IN_SHIPPING) && EFB_ALLOW_ADMIN_IN_SHIPPING
		return true;
#else
		OutDeniedReason = TEXT("ExtendedFirebaseAdmin is only allowed on dedicated servers, editor, or commandlets.");
		return false;
#endif
	}

#if WITH_EDITOR
	if (GIsEditor)
	{
		return true;
	}
#endif

#if defined(EFB_ALLOW_ADMIN_IN_SHIPPING) && EFB_ALLOW_ADMIN_IN_SHIPPING
	return true;
#else
	if (EFBLog::IsDevFeaturesAllowed())
	{
		return true;
	}
	OutDeniedReason = TEXT("ExtendedFirebaseAdmin is only allowed on dedicated servers, editor, commandlets, or builds with EFB_ALLOW_ADMIN_IN_SHIPPING=1.");
	return false;
#endif
#endif
}

bool EFBAdminCredentials::IsPathInsideProjectContentOrConfig(const FString& FilePath)
{
	if (FilePath.IsEmpty())
	{
		return false;
	}
	return EFBAdminCredentialsPrivate::IsUnderDirectory(FilePath, FPaths::ProjectContentDir())
		|| EFBAdminCredentialsPrivate::IsUnderDirectory(FilePath, FPaths::ProjectConfigDir());
}

bool EFBAdminCredentials::ParseServiceAccountJson(const FString& JsonText, FEFBServiceAccountInfo& OutInfo, FEFBError& OutError)
{
	OutInfo = FEFBServiceAccountInfo();

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Service account JSON could not be parsed."), true);
		return false;
	}

	FString CredType;
	Root->TryGetStringField(TEXT("type"), CredType);
	if (CredType.Equals(TEXT("authorized_user"), ESearchCase::IgnoreCase)
		|| CredType.Equals(TEXT("external_account"), ESearchCase::IgnoreCase))
	{
		OutError = FEFBError::NotAvailable(EEFBService::Admin,
			FString::Printf(TEXT("Credential type '%s' is not supported in version 1; provide a service_account JSON key or use metadata server."), *CredType),
			true);
		return false;
	}

	if (!CredType.IsEmpty() && !CredType.Equals(TEXT("service_account"), ESearchCase::IgnoreCase))
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin,
			FString::Printf(TEXT("Unsupported credential JSON type '%s' (expected 'service_account')."), *CredType), true);
		return false;
	}

	Root->TryGetStringField(TEXT("project_id"), OutInfo.ProjectId);
	Root->TryGetStringField(TEXT("client_email"), OutInfo.ClientEmail);
	Root->TryGetStringField(TEXT("private_key_id"), OutInfo.PrivateKeyId);
	Root->TryGetStringField(TEXT("private_key"), OutInfo.PrivateKeyPem);
	FString TokenUri;
	if (Root->TryGetStringField(TEXT("token_uri"), TokenUri) && !TokenUri.IsEmpty())
	{
		OutInfo.TokenUri = TokenUri;
	}

	// Unescape literal \n if stored escaped in an environment variable
	OutInfo.PrivateKeyPem.ReplaceInline(TEXT("\\n"), TEXT("\n"));

	if (OutInfo.ClientEmail.IsEmpty() || OutInfo.PrivateKeyPem.IsEmpty())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Service account JSON is missing client_email or private_key."), true);
		return false;
	}

	OutError = FEFBError::Ok(EEFBService::Admin, true);
	return true;
}

bool EFBAdminCredentials::LoadServiceAccountFile(const FString& FilePath, FEFBServiceAccountInfo& OutInfo, FEFBError& OutError)
{
	OutInfo = FEFBServiceAccountInfo();

	if (FilePath.IsEmpty())
	{
		OutError = FEFBError::InvalidArgument(EEFBService::Admin, TEXT("Service account file path is empty."), true);
		return false;
	}

	if (IsPathInsideProjectContentOrConfig(FilePath))
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::PermissionDenied,
			TEXT("Refusing to load service account credentials from inside the project's Content/ or Config/ directory."),
			false, 0, TEXT("PERMISSION_DENIED"), TEXT("KEY_IN_PROJECT_DIR"), true);
		return false;
	}

	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
	{
		OutError = FEFBError::Make(EEFBService::Admin, EFBResultCodes::NotFound,
			TEXT("Service account key file could not be read."), false, 0, TEXT("NOT_FOUND"), TEXT("KEY_FILE_NOT_FOUND"), true);
		return false;
	}

	return ParseServiceAccountJson(JsonText, OutInfo, OutError);
}

bool EFBAdminCredentials::Resolve(
	const UEFBAdminSettings* Settings,
	const FString& ProjectIdHint,
	const FEFBEmulatorConfig& EmulatorConfig,
	FEFBServiceAccountInfo& OutInfo,
	FEFBError& OutError)
{
	OutInfo = FEFBServiceAccountInfo();
	const EEFBAdminCredentialSource Requested = Settings ? Settings->CredentialSource : EEFBAdminCredentialSource::Auto;
	const FString EffectiveProjectId = (Settings && !Settings->ProjectIdOverride.IsEmpty()) ? Settings->ProjectIdOverride : ProjectIdHint;

	auto ApplyOverrides = [&]()
	{
		if (Settings && !Settings->ProjectIdOverride.IsEmpty())
		{
			OutInfo.ProjectId = Settings->ProjectIdOverride;
		}
		else if (OutInfo.ProjectId.IsEmpty())
		{
			OutInfo.ProjectId = EffectiveProjectId;
		}
		if (OutInfo.ClientEmail.IsEmpty() && Settings && !Settings->ServiceAccountEmail.IsEmpty())
		{
			OutInfo.ClientEmail = Settings->ServiceAccountEmail;
		}
	};

	auto TryCommandLinePath = [&]() -> bool
	{
		FString CmdPath;
		if (FParse::Value(FCommandLine::Get(), TEXT("-FirebaseServiceAccountPath="), CmdPath) && !CmdPath.IsEmpty())
		{
			CmdPath.TrimQuotesInline();
			if (LoadServiceAccountFile(CmdPath, OutInfo, OutError))
			{
				OutInfo.ResolvedSource = EEFBAdminCredentialSource::CommandLine;
				ApplyOverrides();
				return true;
			}
			return false;
		}
		return false;
	};

	auto TryEnvJson = [&]() -> bool
	{
		const FString EnvJson = FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_SERVICE_ACCOUNT_JSON"));
		if (!EnvJson.IsEmpty())
		{
			if (ParseServiceAccountJson(EnvJson, OutInfo, OutError))
			{
				OutInfo.ResolvedSource = EEFBAdminCredentialSource::EnvironmentJson;
				ApplyOverrides();
				return true;
			}
			return false;
		}
		return false;
	};

	auto TryEnvPath = [&]() -> bool
	{
		const FString EnvPath = FPlatformMisc::GetEnvironmentVariable(TEXT("GOOGLE_APPLICATION_CREDENTIALS"));
		if (!EnvPath.IsEmpty())
		{
			if (LoadServiceAccountFile(EnvPath, OutInfo, OutError))
			{
				OutInfo.ResolvedSource = EEFBAdminCredentialSource::EnvironmentFile;
				ApplyOverrides();
				return true;
			}
			return false;
		}
		return false;
	};

	auto TryCredentialStore = [&]() -> bool
	{
#if WITH_EDITOR
		const bool bCanUseStore = GIsEditor || IsRunningCommandlet();
#else
		const bool bCanUseStore = IsRunningCommandlet();
#endif
		if (!bCanUseStore || EffectiveProjectId.IsEmpty())
		{
			return false;
		}
		FString StoredJson;
		if (FEFCredentialStore::Load(CredentialStoreService, EffectiveProjectId, StoredJson) && !StoredJson.IsEmpty())
		{
			if (ParseServiceAccountJson(StoredJson, OutInfo, OutError))
			{
				OutInfo.ResolvedSource = EEFBAdminCredentialSource::CredentialStore;
				ApplyOverrides();
				return true;
			}
		}
		return false;
	};

	auto TryMetadata = [&]() -> bool
	{
		if (Requested == EEFBAdminCredentialSource::MetadataServer || EFBAdminCredentialsPrivate::IsRunningAsServerOrHeadlessTool())
		{
			OutInfo = FEFBServiceAccountInfo();
			OutInfo.ResolvedSource = EEFBAdminCredentialSource::MetadataServer;
			OutInfo.bKeyless = true;
			ApplyOverrides();
			OutError = FEFBError::Ok(EEFBService::Admin, true);
			return true;
		}
		return false;
	};

	auto TryEmulator = [&]() -> bool
	{
		if (EmulatorConfig.bEnabled && EFBLog::IsDevFeaturesAllowed())
		{
			OutInfo = FEFBServiceAccountInfo();
			OutInfo.ResolvedSource = EEFBAdminCredentialSource::Emulator;
			OutInfo.bEmulator = true;
			ApplyOverrides();
			OutError = FEFBError::Ok(EEFBService::Admin, true);
			return true;
		}
		return false;
	};

	if (Requested != EEFBAdminCredentialSource::Auto)
	{
		bool bOk = false;
		switch (Requested)
		{
		case EEFBAdminCredentialSource::CommandLine: bOk = TryCommandLinePath(); break;
		case EEFBAdminCredentialSource::EnvironmentJson: bOk = TryEnvJson(); break;
		case EEFBAdminCredentialSource::EnvironmentFile: bOk = TryEnvPath(); break;
		case EEFBAdminCredentialSource::MetadataServer:  bOk = TryMetadata(); break;
		case EEFBAdminCredentialSource::CredentialStore: bOk = TryCredentialStore(); break;
		case EEFBAdminCredentialSource::Emulator:        bOk = TryEmulator(); break;
		default: break;
		}
		if (!bOk && OutError.IsOk())
		{
			OutError = FEFBError::NotConfigured(EEFBService::Admin, TEXT("Requested Admin credential source is not available."), true);
		}
		return bOk;
	}

	// Auto resolution in exact §9.2 priority order:
	// 1. -FirebaseServiceAccountPath
	{
		FString CmdPath;
		if (FParse::Value(FCommandLine::Get(), TEXT("-FirebaseServiceAccountPath="), CmdPath) && !CmdPath.IsEmpty())
		{
			return TryCommandLinePath();
		}
	}
	// 2. FIREBASE_SERVICE_ACCOUNT_JSON
	if (!FPlatformMisc::GetEnvironmentVariable(TEXT("FIREBASE_SERVICE_ACCOUNT_JSON")).IsEmpty())
	{
		return TryEnvJson();
	}
	// 3. GOOGLE_APPLICATION_CREDENTIALS
	if (!FPlatformMisc::GetEnvironmentVariable(TEXT("GOOGLE_APPLICATION_CREDENTIALS")).IsEmpty())
	{
		return TryEnvPath();
	}
	// 4. Dedicated server metadata server (or commandlet credential store before metadata, §9.2)
	const bool bIsDedicatedServerHost =
#if UE_SERVER
		true;
#else
		IsRunningDedicatedServer();
#endif
	if (bIsDedicatedServerHost && !EmulatorConfig.bEnabled)
	{
		return TryMetadata();
	}
	// 5. Credential store (editor/commandlet tools)
	if (TryCredentialStore())
	{
		return true;
	}
	// 5b. Metadata server fallback for headless commandlets on Google Cloud
	if (IsRunningCommandlet() && !EmulatorConfig.bEnabled)
	{
		return TryMetadata();
	}
	// 6. Emulators (dev builds)
	if (TryEmulator())
	{
		return true;
	}

	OutError = FEFBError::NotConfigured(EEFBService::Admin,
		TEXT("No Admin credentials found. Set -FirebaseServiceAccountPath, FIREBASE_SERVICE_ACCOUNT_JSON, GOOGLE_APPLICATION_CREDENTIALS, Credential Store, or enable emulators."),
		true);
	return false;
}
