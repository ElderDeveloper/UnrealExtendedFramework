// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Containers/UnrealString.h"

struct sqlite3;

namespace ESQL::FileLayer
{
	// Register once at module startup. Close all connections before unregistering.
	bool IsSupported();
	bool Register();
	void Unregister();
	EXTENDEDSQL_API const char* Name();
	void DiscardNewFile(sqlite3* Db);

	// Win32 calls for a path of any length. They repeat for about a second while a virus scanner or a
	// backup tool holds the file. On failure GetLastError has the reason.
	void* OpenHandle(const FString& Path, uint32 Access, uint32 Share, uint32 Disposition);
	// Never replaces a file. The new name survives a power failure.
	bool Rename(const FString& From, const FString& To);
	// True once no file has this name.
	bool Remove(const FString& Path);
	// A crash left a log or a journal that belongs to the database.
	bool NeedsRecovery(const FString& Path);
	// Exact time of the last write, or zero. The engine rounds it to a second.
	uint64 LastWrite(const FString& Path);

	// Apply overrides only to our connections, including those opened in memory.
	EXTENDEDSQL_API bool Configure(sqlite3* Db);

#if ESQL_PROBE
	// For isolated test processes only. Negative disables, zero counts, positive stops at N.
	EXTENDEDSQL_API void SetStopAfter(int32 FileOperation);
	EXTENDEDSQL_API int32 GetOperationCount();
#endif
}
