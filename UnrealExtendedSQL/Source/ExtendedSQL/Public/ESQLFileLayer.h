// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Containers/UnrealString.h"

struct sqlite3;

namespace ESQL::FileLayer
{
	// Native storage only. A memory-only backend must never enable the file and slot APIs.
	bool IsSupported();
	bool Register();
	// Register the target's native or memory-only VFS at startup. Drain sessions before unloading.
	bool RegisterRuntime();
	bool IsRuntimeReady();
#if defined(ESQL_WITH_CONSOLE_MEMORY) && ESQL_WITH_CONSOLE_MEMORY
	// Optional fallback for a console whose default SQLite VFS cannot supply random bytes.
	// On the game thread, before any session. The function must remain loaded through SQL
	// shutdown, be safe on workers and fill the entire buffer without calling SQLite.
	using FConsoleRandomSource = bool (*)(uint8* Out, int32 Count);
	EXTENDEDSQL_API bool TryRegisterConsoleMemory(FConsoleRandomSource Fill);
#endif
	// Check ownership before touching native paths, including on workers that must not register a VFS.
	inline bool IsNativeReady() { return IsSupported() && IsRuntimeReady(); }
	void Unregister();
	EXTENDEDSQL_API const char* Name();
	void DiscardNewFile(sqlite3* Db);
	// Called with synchronous=FULL on the connection's exclusive SQL worker.
	int CommitFull(sqlite3* Db);

	// Win32 calls for a path of any length. They repeat for about a second while a virus scanner or a
	// backup tool holds the file. On failure GetLastError has the reason.
	void* OpenHandle(const FString& Path, uint32 Access, uint32 Share, uint32 Disposition);
	// Never replace a file. Linux callers needing a distinct post-rename sync error use LinuxFiles::Publish.
	bool Rename(const FString& From, const FString& To);
	// True once no file has this name.
	bool Remove(const FString& Path);
	// A crash left a log or a journal that belongs to the database.
	bool NeedsRecovery(const FString& Path);
	// Native last-write timestamp for comparison on this backend, or zero.
	uint64 LastWrite(const FString& Path);

	// Apply overrides only to our connections, including those opened in memory.
	EXTENDEDSQL_API bool Configure(sqlite3* Db);
}
