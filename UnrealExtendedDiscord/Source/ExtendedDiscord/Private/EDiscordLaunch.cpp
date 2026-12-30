// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDiscordLaunch.h"

#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#endif

namespace EDiscordLaunchPrivate
{
	/** The command that starts what runs now: the packaged game, or the editor with this project as a game. */
	FString GetOwnCommand()
	{
		const FString Executable = FPaths::ConvertRelativePathToFull(FPlatformProcess::ExecutablePath());
#if WITH_EDITOR
		return FString::Printf(TEXT("\"%s\" \"%s\" -game"), *Executable, *FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()));
#else
		return FString::Printf(TEXT("\"%s\""), *Executable);
#endif
	}

	FString GetSteamAddress(int32 SteamAppId)
	{
		return FString::Printf(TEXT("steam://rungameid/%d"), SteamAppId);
	}

#if PLATFORM_WINDOWS

	/** Name is null for the key's default value. */
	bool WriteRegistry(const FString& Key, const TCHAR* Name, const FString& Value)
	{
		HKEY Handle = nullptr;
		if (::RegCreateKeyExW(HKEY_CURRENT_USER, *Key, 0, nullptr, 0, KEY_WRITE, nullptr, &Handle, nullptr) != ERROR_SUCCESS)
		{
			return false;
		}
		const DWORD Size = static_cast<DWORD>((Value.Len() + 1) * sizeof(TCHAR));
		const bool bWritten = ::RegSetValueExW(Handle, Name, 0, REG_SZ, reinterpret_cast<const BYTE*>(*Value), Size) == ERROR_SUCCESS;
		::RegCloseKey(Handle);
		return bWritten;
	}

	FString FindSteam()
	{
		TCHAR Path[1024] = {};
		DWORD Size = sizeof(Path) - sizeof(TCHAR);
		if (::RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamExe", RRF_RT_REG_SZ, nullptr, Path, &Size) != ERROR_SUCCESS)
		{
			return FString();
		}
		return FString(Path).Replace(TEXT("/"), TEXT("\\"));
	}

	bool RegisterHere(const FString& ApplicationId, int32 SteamAppId, FString& OutProblem)
	{
		FString Command = GetOwnCommand().Replace(TEXT("/"), TEXT("\\"));
		if (SteamAppId > 0)
		{
			const FString Steam = FindSteam();
			if (Steam.IsEmpty())
			{
				OutProblem = TEXT("Steam is not installed");
				return false;
			}
			Command = FString::Printf(TEXT("\"%s\" %s"), *Steam, *GetSteamAddress(SteamAppId));
		}
		const FString Key = TEXT("Software\\Classes\\discord-") + ApplicationId;
		if (!WriteRegistry(Key, nullptr, FString::Printf(TEXT("URL:Run game %s"), FApp::GetProjectName()))
			|| !WriteRegistry(Key, TEXT("URL Protocol"), FString())
			|| !WriteRegistry(Key + TEXT("\\shell\\open\\command"), nullptr, Command))
		{
			OutProblem = TEXT("the registry could not be written");
			return false;
		}
		return true;
	}

#elif PLATFORM_LINUX

	bool RegisterHere(const FString& ApplicationId, int32 SteamAppId, FString& OutProblem)
	{
		const FString Home = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME"));
		if (Home.IsEmpty())
		{
			OutProblem = TEXT("the user has no home folder");
			return false;
		}
		// The entry has to take the address that Discord opens, %u, though nobody needs it. xdg-open fails with a
		// second argument, so a shell drops it. The game would take it for the name of a map, but not behind a switch.
		const FString Command = SteamAppId > 0
			? FString::Printf(TEXT("sh -c \"xdg-open %s\" %%u"), *GetSteamAddress(SteamAppId))
			: GetOwnCommand() + TEXT(" -discord=%u");
		const FString Scheme = TEXT("discord-") + ApplicationId;
		const FString File = Scheme + TEXT(".desktop");
		const FString Entry = FString::Printf(TEXT("[Desktop Entry]\nName=%s\nExec=%s\nType=Application\nNoDisplay=true\nCategories=Game;\nMimeType=x-scheme-handler/%s;\n"),
			FApp::GetProjectName(), *Command, *Scheme);
		if (!FFileHelper::SaveStringToFile(Entry, *(Home / TEXT(".local/share/applications") / File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutProblem = TEXT("the desktop entry could not be written");
			return false;
		}
		const FString Arguments = FString::Printf(TEXT("xdg-mime default %s x-scheme-handler/%s"), *File, *Scheme);
		FProcHandle Process = FPlatformProcess::CreateProc(TEXT("/usr/bin/env"), *Arguments, /*bLaunchDetached*/ true,
			/*bLaunchHidden*/ true, /*bLaunchReallyHidden*/ true, nullptr, 0, nullptr, nullptr);
		if (!Process.IsValid())
		{
			OutProblem = TEXT("xdg-mime could not be started");
			return false;
		}
		FPlatformProcess::CloseProc(Process);
		return true;
	}

#elif PLATFORM_MAC

	bool RegisterHere(const FString& ApplicationId, int32 SteamAppId, FString& OutProblem)
	{
		// Discord looks for a file of its own here, with an address to open. A game outside Steam would need
		// the scheme in its Info.plist instead.
		const FString Home = FPlatformMisc::GetEnvironmentVariable(TEXT("HOME"));
		if (SteamAppId <= 0 || Home.IsEmpty())
		{
			OutProblem = TEXT("on macOS only a game on Steam can be started this way; set Steam App Id");
			return false;
		}
		const FString File = Home / TEXT("Library/Application Support/discord/games") / ApplicationId + TEXT(".json");
		if (!FFileHelper::SaveStringToFile(FString::Printf(TEXT("{\"command\": \"%s\"}"), *GetSteamAddress(SteamAppId)), *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			OutProblem = TEXT("Discord's folder could not be written");
			return false;
		}
		return true;
	}

#else

	bool RegisterHere(const FString&, int32, FString& OutProblem)
	{
		OutProblem = TEXT("Discord cannot start games on this platform");
		return false;
	}

#endif
}

#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif

bool EDiscordLaunch::Register(const FString& ApplicationId, int32 SteamAppId, FString& OutProblem)
{
	return EDiscordLaunchPrivate::RegisterHere(ApplicationId, SteamAppId, OutProblem);
}
