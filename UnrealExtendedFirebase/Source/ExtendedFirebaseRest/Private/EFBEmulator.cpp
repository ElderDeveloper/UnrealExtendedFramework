// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBEmulator.h"

#include "EFBLog.h"
#include "EFBSettings.h"
#include "HAL/PlatformMisc.h"

namespace EFBEmulatorPrivate
{
	bool ParseHostPort(const FString& Raw, FString& OutHost, int32& OutPort)
	{
		FString Work = Raw.TrimStartAndEnd();
		if (Work.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase))
		{
			Work.RightChopInline(7);
		}
		else if (Work.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
		{
			Work.RightChopInline(8);
		}
		int32 SlashIdx = INDEX_NONE;
		if (Work.FindChar(TEXT('/'), SlashIdx))
		{
			Work.LeftInline(SlashIdx);
		}

		int32 ColonIdx = INDEX_NONE;
		if (Work.StartsWith(TEXT("[")))
		{
			// Bracketed IPv6 literal: "[::1]:9099"
			int32 CloseBracket = INDEX_NONE;
			if (!Work.FindChar(TEXT(']'), CloseBracket) || CloseBracket <= 1)
			{
				return false;
			}
			if (CloseBracket + 1 >= Work.Len() || Work[CloseBracket + 1] != TEXT(':'))
			{
				return false;
			}
			ColonIdx = CloseBracket + 1;
		}
		else
		{
			if (!Work.FindLastChar(TEXT(':'), ColonIdx) || ColonIdx <= 0)
			{
				return false;
			}
		}

		const FString HostPart = Work.Left(ColonIdx);
		const FString PortStr = Work.Mid(ColonIdx + 1);
		int32 PortPart = 0;
		if (HostPart.IsEmpty() || PortStr.IsEmpty() || !LexTryParseString(PortPart, *PortStr) || PortPart <= 0 || PortPart > 65535)
		{
			return false;
		}
		OutHost = HostPart;
		OutPort = PortPart;
		return true;
	}

	void ApplyEnvOverride(const TCHAR* EnvName, FString& InOutHost, int32& InOutPort)
	{
		const FString Val = FPlatformMisc::GetEnvironmentVariable(EnvName);
		if (!Val.IsEmpty())
		{
			ParseHostPort(Val, InOutHost, InOutPort);
		}
	}

	bool HasQueryParam(const FString& Url, const TCHAR* ParamName)
	{
		const FString Needle1 = FString::Printf(TEXT("?%s="), ParamName);
		const FString Needle2 = FString::Printf(TEXT("&%s="), ParamName);
		return Url.Contains(Needle1, ESearchCase::IgnoreCase) || Url.Contains(Needle2, ESearchCase::IgnoreCase);
	}

	FString ExtractRtdbNamespaceFromHost(const FString& HostOnly, const FString& ProjectId)
	{
		static const TCHAR* const Suffixes[] = { TEXT(".firebaseio.com"), TEXT(".firebasedatabase.app") };
		for (const TCHAR* Suffix : Suffixes)
		{
			if (HostOnly.EndsWith(Suffix, ESearchCase::IgnoreCase))
			{
				FString Sub = HostOnly.Left(HostOnly.Len() - FCString::Strlen(Suffix));
				// Regional RTDB URLs look like "<instance>.europe-west1.firebasedatabase.app"
				int32 DotIdx = INDEX_NONE;
				if (Sub.FindChar(TEXT('.'), DotIdx) && DotIdx > 0)
				{
					Sub.LeftInline(DotIdx);
				}
				if (!Sub.IsEmpty())
				{
					return Sub;
				}
			}
		}
		return ProjectId.IsEmpty() ? FString() : (ProjectId + TEXT("-default-rtdb"));
	}
}

FEFBEmulatorConfig FEFBEmulatorConfig::FromSettingsAndEnvironment()
{
	FEFBEmulatorConfig Config;
#if EFB_ALLOW_DEV_FEATURES
	const UEFBSettings* Settings = UEFBSettings::Get();
	if (!Settings || !Settings->IsEmulatorModeActive())
	{
		return Config;
	}

	Config.bEnabled = true;
	Config.Host = Settings->EmulatorHost.IsEmpty() ? TEXT("127.0.0.1") : Settings->EmulatorHost;
	Config.AuthPort = Settings->AuthEmulatorPort;
	Config.FirestorePort = Settings->FirestoreEmulatorPort;
	Config.DatabasePort = Settings->DatabaseEmulatorPort;
	Config.StoragePort = Settings->StorageEmulatorPort;
	Config.FunctionsPort = Settings->FunctionsEmulatorPort;

	Config.AuthHost = Config.Host;
	Config.FirestoreHost = Config.Host;
	Config.DatabaseHost = Config.Host;
	Config.StorageHost = Config.Host;
	Config.FunctionsHost = Config.Host;

	EFBEmulatorPrivate::ApplyEnvOverride(TEXT("FIREBASE_AUTH_EMULATOR_HOST"), Config.AuthHost, Config.AuthPort);
	EFBEmulatorPrivate::ApplyEnvOverride(TEXT("FIRESTORE_EMULATOR_HOST"), Config.FirestoreHost, Config.FirestorePort);
	EFBEmulatorPrivate::ApplyEnvOverride(TEXT("FIREBASE_DATABASE_EMULATOR_HOST"), Config.DatabaseHost, Config.DatabasePort);
	EFBEmulatorPrivate::ApplyEnvOverride(TEXT("FIREBASE_STORAGE_EMULATOR_HOST"), Config.StorageHost, Config.StoragePort);
	EFBEmulatorPrivate::ApplyEnvOverride(TEXT("FIREBASE_FUNCTIONS_EMULATOR_HOST"), Config.FunctionsHost, Config.FunctionsPort);
#endif
	return Config;
}

FString FEFBEmulatorConfig::GetHostPortForService(EEFBService Service) const
{
#if EFB_ALLOW_DEV_FEATURES
	if (!bEnabled)
	{
		return FString();
	}

	auto FormatHostPort = [this](const FString& ServiceHost, int32 Port) -> FString
	{
		if (Port <= 0)
		{
			return FString();
		}
		const FString EffectiveHost = ServiceHost.IsEmpty() ? (Host.IsEmpty() ? TEXT("127.0.0.1") : Host) : ServiceHost;
		return FString::Printf(TEXT("%s:%d"), *EffectiveHost, Port);
	};

	switch (Service)
	{
	case EEFBService::Auth:      return FormatHostPort(AuthHost, AuthPort);
	case EEFBService::Firestore: return FormatHostPort(FirestoreHost, FirestorePort);
	case EEFBService::Database:  return FormatHostPort(DatabaseHost, DatabasePort);
	case EEFBService::Storage:   return FormatHostPort(StorageHost, StoragePort);
	case EEFBService::Functions: return FormatHostPort(FunctionsHost, FunctionsPort);
	default:                     return FString();
	}
#else
	(void)Service;
	return FString();
#endif
}

bool FEFBEmulatorConfig::IsServiceEmulated(EEFBService Service) const
{
	return !GetHostPortForService(Service).IsEmpty();
}

FString FEFBEmulatorConfig::RewriteUrl(EEFBService Service, const FString& ProductionUrl, const FString& ProjectId) const
{
#if EFB_ALLOW_DEV_FEATURES
	const FString HostPort = GetHostPortForService(Service);
	if (HostPort.IsEmpty() || ProductionUrl.IsEmpty())
	{
		return ProductionUrl;
	}

	// Already targeting this emulator host:port or loopback emulator
	const FString ExpectedPrefix = FString::Printf(TEXT("http://%s"), *HostPort);
	if (ProductionUrl.StartsWith(ExpectedPrefix, ESearchCase::IgnoreCase)
		|| ProductionUrl.StartsWith(TEXT("http://127.0.0.1"), ESearchCase::IgnoreCase)
		|| ProductionUrl.StartsWith(TEXT("http://localhost"), ESearchCase::IgnoreCase)
		|| ProductionUrl.StartsWith(TEXT("http://[::1]"), ESearchCase::IgnoreCase))
	{
		return ProductionUrl;
	}

	const int32 SchemeEnd = ProductionUrl.Find(TEXT("://"));
	if (SchemeEnd == INDEX_NONE)
	{
		return ProductionUrl;
	}
	const FString WithoutScheme = ProductionUrl.Mid(SchemeEnd + 3);
	const int32 PathStart = WithoutScheme.Find(TEXT("/"));
	const FString HostOnly = PathStart == INDEX_NONE ? WithoutScheme : WithoutScheme.Left(PathStart);
	const FString PathAndQuery = PathStart == INDEX_NONE ? FString(TEXT("/")) : WithoutScheme.Mid(PathStart);

	switch (Service)
	{
	case EEFBService::Auth:
		// Auth emulator keeps the upstream hostname in the path:
		// http://127.0.0.1:9099/identitytoolkit.googleapis.com/v1/...
		return FString::Printf(TEXT("http://%s/%s%s"), *HostPort, *HostOnly, *PathAndQuery);

	case EEFBService::Firestore:
		return FString::Printf(TEXT("http://%s%s"), *HostPort, *PathAndQuery);

	case EEFBService::Database:
	{
		FString Rewritten = FString::Printf(TEXT("http://%s%s"), *HostPort, *PathAndQuery);
		if (!EFBEmulatorPrivate::HasQueryParam(Rewritten, TEXT("ns")))
		{
			const FString Namespace = EFBEmulatorPrivate::ExtractRtdbNamespaceFromHost(HostOnly, ProjectId);
			if (!Namespace.IsEmpty())
			{
				const TCHAR* Sep = Rewritten.Contains(TEXT("?")) ? TEXT("&") : TEXT("?");
				Rewritten += FString::Printf(TEXT("%sns=%s"), Sep, *Namespace);
			}
		}
		return Rewritten;
	}

	case EEFBService::Storage:
		return FString::Printf(TEXT("http://%s%s"), *HostPort, *PathAndQuery);

	case EEFBService::Functions:
	{
		// https://{region}-{project}.cloudfunctions.net/{name} -> http://host:port/{project}/{region}/{name}
		const FString Suffix = TEXT(".cloudfunctions.net");
		if (HostOnly.EndsWith(Suffix, ESearchCase::IgnoreCase) && !ProjectId.IsEmpty())
		{
			const FString Prefix = HostOnly.Left(HostOnly.Len() - Suffix.Len());
			const FString ProjectSuffix = TEXT("-") + ProjectId;
			if (Prefix.EndsWith(ProjectSuffix, ESearchCase::IgnoreCase))
			{
				const FString Region = Prefix.Left(Prefix.Len() - ProjectSuffix.Len());
				return FString::Printf(TEXT("http://%s/%s/%s%s"), *HostPort, *ProjectId, *Region, *PathAndQuery);
			}
		}
		return FString::Printf(TEXT("http://%s%s"), *HostPort, *PathAndQuery);
	}

	default:
		return ProductionUrl;
	}
#else
	(void)Service;
	(void)ProjectId;
	return ProductionUrl;
#endif
}
