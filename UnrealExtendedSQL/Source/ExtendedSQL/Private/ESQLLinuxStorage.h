// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#if ESQL_WITH_LINUX_VFS

#include "ESQLLinuxFiles.h"
#include "Containers/UnrealString.h"
#include "Containers/StringConv.h"
#include "Misc/Paths.h"

namespace ESQL::LinuxStorage
{
	// FString map equality folds case. Preserve every UTF-8 byte, even in a
	// TMap lookup, without changing the path passed to the operating system.
	inline FString Key(const FString& Path)
	{
		const FString Full = FPaths::ConvertRelativePathToFull(Path);
		const FTCHARToUTF8 Name(*Full);
		return BytesToHex(reinterpret_cast<const uint8*>(Name.Get()), Name.Length());
	}

	// Never let a denied open, an unsafe alias or a failed metadata read
	// trigger first-run creation. Only ENOENT means absent.
	inline bool Size(const FString& Path, int64& Out)
	{
		const FTCHARToUTF8 Name(*Path);
		struct stat Info{};
		if (!LinuxFiles::Stat(Name.Get(), Info))
		{
			Out = -1;
			return errno == ENOENT;
		}
		Out = Info.st_size;
		return true;
	}
}

#endif
