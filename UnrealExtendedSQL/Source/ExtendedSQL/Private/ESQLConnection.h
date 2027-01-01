// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

struct sqlite3;

namespace ESQL
{
	class FConnection final
	{
	public:
		FESQLResult Open(const FESQLProfile& Profile);
		/** A private writable copy of a staged image. No shared cache or live sessions involved. */
		FESQLResult OpenCatalogCopy(const FString& Path, int32 MaxMB);
		/** bSign leaves a checksum beside a durable world, so that the next open notices a changed value. */
		FESQLResult Close(bool bSign = false);
		/** Win64 can discard a failed first open. Linux retains an already published world on reopen failure. */
		void Discard() { bDiscard = true; }
		bool CheckpointIfNeeded();
		/** Whole database, within the limits for reading a file instead of a play budget. */
		bool CheckForeignKeys();
		/** Open leaves the limits for reading a file on, and the checksum of the last close in place. Call when the file is
		 * loaded, before its first commit, because play has its own budgets. */
		void StartPlay();
		/** Publish a complete, checked copy under a new name. Setting Cancelled drops it at the next page run. */
		FESQLResult CopyTo(const FString& Destination, const TAtomic<bool>* Cancelled = nullptr) const;
		/** Write the pages without checking them. The caller owns every file that an interruption leaves. */
		FESQLResult WriteTo(const FString& Destination, const TAtomic<bool>* Cancelled, bool bCheck = false) const;
		sqlite3* Get() const { return Db; }
		FString CatalogFingerprint() const;
#if ESQL_WITH_PLATFORM_SAVES
		/** Reuse the writer's immutable catalog when checking the snapshot on that worker. */
		bool ShareCatalogFrom(const FConnection& Live) { Image = Live.Image; return Image.IsValid(); }
		/** Read-only inspection. Source must stay alive and unchanged until Close. */
		FESQLResult OpenMemoryImage(TArray<uint8>& Source, int32 MaxBytes, int32 ValueLimit);
		/** Capture the committed main database between groups. No catalog or temp pages. */
		FESQLResult CaptureMemory(int32 MaxBytes, TArray<uint8>& Out) const;
#endif
#if WITH_EDITOR
		FESQLResult OpenReportImages(const FString& WorldPath, const FString& WorldHash, const FString& CatalogPath,
			const FString& CatalogHash, const FESQLLimits& Limits);
		FESQLResult Capture(FConnection& Target, int32 MaxMB) const;
		FESQLResult SwapCatalog(const FString& Path, const FESQLProfile& CatalogProfile,
			class FFeed& Feed, TArray<FESQLDelta>& Deltas);
#endif

	private:
		sqlite3* Db = nullptr;
		bool bDurable = false;
		int32 WalFrames = 0;
		FString Created;
		bool bDiscard = false;
		int64 FileBytes = 0;
		int32 MaxValueBytes = 0;
		TUniquePtr<int64> StepsLeft;
		void BoundFile();
		TSharedPtr<TArray<uint8>> Image;
#if WITH_EDITOR
		TSharedPtr<TArray<uint8>> FailedImage;
		TSharedPtr<TArray<uint8>> ReportWorld;
#endif
		FESQLResult Inspect(const FESQLProfile& Profile, const FString& Path);
		/** Compare the file that Source holds with the checksum of its last close. */
		FESQLResult CheckClosed(sqlite3* Source, const FString& World, bool& bProven);
		FESQLResult AttachImage(const FString& Path, int32 MaxMB, bool bMain);
	};
}
