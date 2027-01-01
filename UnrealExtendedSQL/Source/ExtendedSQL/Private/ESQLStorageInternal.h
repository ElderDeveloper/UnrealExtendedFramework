// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorld.h"
#if ESQL_WITH_LINUX_VFS
#include "ESQLLinuxFiles.h"
#endif

struct FXxHash128;

namespace ESQL
{
	/** Checking a file runs its own CHECK constraints and generated columns. A few bytes of SQL can ask for gigabytes or for
	 * hours there, so bound both by the size of the file. StepsLeft must live as long as the connection. */
	void BoundFileChecks(sqlite3* Db, int64 FileBytes, int32 MaxValueBytes, int64& StepsLeft);
}

namespace ESQL::World
{
	FString Fingerprint(const void* Bytes, int32 Count);
}

namespace ESQL::Slots
{
	FString Digest(const FString& Path);
	FString Hex(const FXxHash128& Hash);
	/** Create a file with these bytes, or flush an existing one. */
	bool Flush(const FString& Path, const TArray<uint8>* Data = nullptr);
	/** Passing metadata additionally requires a managed slot identity. */
	FESQLResult Inspect(const FString& Path, FESQLUpgradeReport* Out, const TAtomic<bool>* Cancelled = nullptr);
	/** Interrupt a long statement on a private connection once its copy is cancelled, and the answer for that copy. */
	void StopWhen(sqlite3* Db, const TAtomic<bool>* Cancelled);
	FESQLResult Dropped();
	/** A folder that holds saves, or the lock of an empty slot. */
	bool Exists(const FString& Directory);
#if ESQL_WITH_LINUX_VFS
	/** Publish complete UTF-8 text without replacing an existing file. */
	LinuxFiles::EPublish WriteText(const FString& Path, const FString& Value);
	/** Immediate slot directories, preserving Linux filenames exactly. A missing root is empty. */
	FESQLResult ListDirectories(const FString& Root, TArray<FString>& Out);
#endif
}
