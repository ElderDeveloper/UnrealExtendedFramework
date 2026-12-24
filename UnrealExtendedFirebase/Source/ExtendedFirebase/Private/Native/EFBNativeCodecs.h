// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "EFBValue.h"

#if WITH_EXTENDEDFIREBASE_SDK

#include "Native/EFBThirdPartyIncludes.h"

/**
 * Conversions between Firebase C++ SDK types and UE ExtendedFirebaseShared types (§6.1).
 * Safe to invoke on SDK threads (pure data conversion, zero UObject access).
 */
namespace EFBNativeCodecs
{
	// General firebase::Variant <-> FEFBValue (Realtime Database & Cloud Functions)
	FEFBValue VariantToValue(const firebase::Variant& Variant);
	firebase::Variant ValueToVariant(const FEFBValue& Value);

#if WITH_EFB_AUTH
	FEFBUser UserToEFBUser(const firebase::auth::User& NativeUser);
#endif

#if WITH_EFB_FIRESTORE
	FEFBValue FieldValueToValue(const firebase::firestore::FieldValue& FieldVal);
	firebase::firestore::FieldValue ValueToFieldValue(const FEFBValue& Value, firebase::firestore::Firestore* Firestore);
	bool TransformToFieldValue(const FEFBFieldTransform& Transform, firebase::firestore::Firestore* Firestore, firebase::firestore::FieldValue& OutFieldValue, FEFBError& OutError);
	firebase::firestore::MapFieldValue FieldMapToNative(const TMap<FString, FEFBValue>& Fields, firebase::firestore::Firestore* Firestore);
	FEFBDocument DocumentSnapshotToDocument(const firebase::firestore::DocumentSnapshot& Snapshot, EEFBServerTimestampBehavior TsBehavior);
	firebase::firestore::Source ToNativeSource(EEFBGetSource Source);
	firebase::firestore::DocumentSnapshot::ServerTimestampBehavior ToNativeTsBehavior(EEFBServerTimestampBehavior Behavior);
#endif

#if WITH_EFB_DATABASE
	FEFBDatabaseSnapshot DataSnapshotToDatabaseSnapshot(const firebase::database::DataSnapshot& Snapshot, const FString& PathOverride = FString());
#endif

#if WITH_EFB_STORAGE
	FEFBStorageMetadata MetadataToEFBMetadata(const firebase::storage::Metadata& Meta);
	void ApplyEFBMetadataToNative(const FEFBStorageMetadata& InMeta, firebase::storage::Metadata& OutNative);
#endif
}

#endif // WITH_EXTENDEDFIREBASE_SDK
