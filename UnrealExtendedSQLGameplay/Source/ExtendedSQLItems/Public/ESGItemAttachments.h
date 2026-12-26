// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

class UESQLAttachmentComponent;
class APlayerController;

namespace ESG::Items
{
	/** Supply an authenticated issuer and item_attachment_put arguments. Bytes stay out of durable plan receipts. */
	EXTENDEDSQLITEMS_API void SubmitAttachment(TSharedRef<FESQLSession> Session, FESGRequest Request,
		TArray<uint8> Bytes, TFunction<void(FESGResult)> Reply);

	struct FAttachmentResult
	{
		FString Reason;
		int64 Revision = 0;
		TArray<uint8> Bytes;
		/** Only issued with a host Disclose policy. The serving session must be
		 * supplied by the transport. Use BindDownload for SQL attachment components. */
		TFunction<bool(const FESQLSession& Serving, const FString& Key, bool bUpload, int64 Base, int32 Size)> AllowPart;
		/** Replace the component's session guard. A missing grant installs a denial. */
		EXTENDEDSQLITEMS_API bool BindDownload(UESQLAttachmentComponent& Component, APlayerController& Controller) const;
	};

	struct FAttachmentExport
	{
		FString Reason, Manifest;
		int64 ScopeRevision = 0;
		/** Exactly one entry per referenced portable payload, even after a shared split. */
		TMap<FString, FAttachmentResult> Payloads;
	};

	/** Host-only item_export_check. Reads a bounded set of exact payloads, then checks
	 * the whole scope again. A failure returns no manifest or partial bytes. */
	EXTENDEDSQLITEMS_API void ExportAttachments(TSharedRef<FESQLSession> Session, FESGRequest Request,
		int32 ByteLimit, TFunction<void(FAttachmentExport)> Reply);

	/** Resolve the link on the host, fetch its exact payload and recheck custody before returning any bytes. */
	EXTENDEDSQLITEMS_API void ReadAttachment(TSharedRef<FESQLSession> Session, FESGRequest Request,
		TFunction<void(FAttachmentResult)> Reply);
}
