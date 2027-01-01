// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

#if ESQL_WITH_PLATFORM_SAVES

namespace ESQL::PlatformSave
{
	// Version 1 through the generation GUID. Used only to recognize our own torn first write.
	constexpr int32 GenerationPrefixBytes = 3 * 4 + 8 + 16;

	struct FEnvelope
	{
		int64 Sequence = 0;
		FGuid Generation;
		FGuid Parent;
		bool bDeleted = false;
		FString WorldId;
		int64 Epoch = 0;
		int64 Revision = 0;
		int32 Version = 0;
		FString CatalogHash;
		TArray<uint8> Database;
		TArray<uint8> Paired;
		// Metadata reads verify the full record without copying either payload.
		bool bPairedOmitted = false;
		bool HasPair() const { return bPairedOmitted || !Paired.IsEmpty(); }
	};

	// Key identifies the logical user/profile/slot across both physical copies.
	// MaxBytes covers the complete record. Failures leave Out untouched.
	FESQLResult Encode(const FString& Key, const FEnvelope& Save, int32 MaxBytes, TArray<uint8>& Out);
	FESQLResult Decode(const FString& Key, const TArray<uint8>& Bytes, int32 MaxBytes, FEnvelope& Out,
		bool bMetadataOnly = false);
}

#endif
