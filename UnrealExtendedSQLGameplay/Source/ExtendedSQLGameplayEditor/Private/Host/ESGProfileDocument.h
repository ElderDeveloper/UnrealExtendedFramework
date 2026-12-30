// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class FESQLWorkbench;

namespace ESG::Page
{
	/** A native Gameplay page gets a private editor image. Only Workbench owns the source rows. */
	class IProfileDocument
	{
	public:
		virtual ~IProfileDocument() = default;
		virtual FString Name() const = 0;
		virtual bool Load(const TArray<uint8>& Blank, TArray<uint8>& Data, FString& Error) = 0;
		virtual bool Save(const TArray<uint8>& Data, FString& Error) = 0;

		/** Only publications request a read. The page accepts the new revision after
		 * it has installed the image or presented the differences for review. */
		virtual bool NeedsRefresh() const { return false; }
		virtual bool PollRefresh(TArray<uint8>& Data, FString& Error) { return false; }
		virtual void FinishRefresh(bool bAccepted) {}
	};

	/** Standalone projects leave the profile unset. Source projects use their configured Workbench. */
	TSharedPtr<IProfileDocument> ConfiguredDocument();
	TSharedRef<IProfileDocument> WorkbenchDocument(const FString& Id, const FString& Prefix,
		const FESQLWorkbench& Bench, bool bBuildCatalog);
}
