// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBNativeCodecs.h"

#if WITH_EXTENDEDFIREBASE_SDK

#include "Native/EFBFutureBridge.h"
#include <vector>

namespace EFBNativeCodecs
{
	FEFBValue VariantToValue(const firebase::Variant& V)
	{
		if (V.is_null())
		{
			return FEFBValue::MakeNull();
		}
		if (V.is_bool())
		{
			return FEFBValue::MakeBool(V.bool_value());
		}
		if (V.is_int64())
		{
			return FEFBValue::MakeInt64(V.int64_value());
		}
		if (V.is_double())
		{
			return FEFBValue::MakeDouble(V.double_value());
		}
		if (V.is_string())
		{
			return FEFBValue::MakeString(UTF8_TO_TCHAR(V.string_value()));
		}
		if (V.is_blob())
		{
			TArray<uint8> Bytes;
			if (V.blob_size() > 0 && V.blob_data())
			{
				Bytes.Append(V.blob_data(), static_cast<int32>(V.blob_size()));
			}
			return FEFBValue::MakeBytes(MoveTemp(Bytes));
		}
		if (V.is_vector())
		{
			TArray<FEFBValue> Arr;
			const std::vector<firebase::Variant>& Vec = V.vector();
			Arr.Reserve(static_cast<int32>(Vec.size()));
			for (const firebase::Variant& Item : Vec)
			{
				Arr.Add(VariantToValue(Item));
			}
			return FEFBValue::MakeArray(MoveTemp(Arr));
		}
		if (V.is_map())
		{
			TMap<FString, FEFBValue> Map;
			for (const auto& Pair : V.map())
			{
				FString KeyStr;
				if (Pair.first.is_string())
				{
					KeyStr = UTF8_TO_TCHAR(Pair.first.string_value());
				}
				else if (Pair.first.is_int64())
				{
					KeyStr = LexToString(Pair.first.int64_value());
				}
				Map.Add(MoveTemp(KeyStr), VariantToValue(Pair.second));
			}
			return FEFBValue::MakeMap(MoveTemp(Map));
		}
		return FEFBValue::MakeNull();
	}

	firebase::Variant ValueToVariant(const FEFBValue& Value)
	{
		switch (Value.GetType())
		{
		case EEFBValueType::Null:
			return firebase::Variant::Null();
		case EEFBValueType::Bool:
			return firebase::Variant(Value.AsBool());
		case EEFBValueType::Integer:
			return firebase::Variant(static_cast<int64_t>(Value.AsInt64()));
		case EEFBValueType::Double:
			return firebase::Variant(Value.AsDouble());
		case EEFBValueType::Timestamp:
			return firebase::Variant::FromMutableString(EFBFutureBridge::ToStdString(Value.AsTimestamp().ToRfc3339()));
		case EEFBValueType::String:
			return firebase::Variant::FromMutableString(EFBFutureBridge::ToStdString(Value.AsString()));
		case EEFBValueType::Reference:
			return firebase::Variant::FromMutableString(EFBFutureBridge::ToStdString(Value.AsReference()));
		case EEFBValueType::Bytes:
		{
			const TArray<uint8>& Bytes = Value.AsBytes();
			return firebase::Variant::FromMutableBlob(Bytes.GetData(), static_cast<size_t>(Bytes.Num()));
		}
		case EEFBValueType::Array:
		{
			std::vector<firebase::Variant> Vec;
			const TArray<FEFBValue>& Arr = Value.AsArray();
			Vec.reserve(static_cast<size_t>(Arr.Num()));
			for (const FEFBValue& Item : Arr)
			{
				Vec.push_back(ValueToVariant(Item));
			}
			return firebase::Variant(Vec);
		}
		case EEFBValueType::Map:
		{
			std::map<firebase::Variant, firebase::Variant> Map;
			for (const auto& Pair : Value.AsMap())
			{
				Map.emplace(
					firebase::Variant::FromMutableString(EFBFutureBridge::ToStdString(Pair.Key)),
					ValueToVariant(Pair.Value));
			}
			return firebase::Variant(Map);
		}
		case EEFBValueType::GeoPoint:
		{
			const FEFBGeoPoint Gp = Value.AsGeoPoint();
			std::map<firebase::Variant, firebase::Variant> Map;
			Map.emplace(firebase::Variant("latitude"), firebase::Variant(Gp.Latitude));
			Map.emplace(firebase::Variant("longitude"), firebase::Variant(Gp.Longitude));
			return firebase::Variant(Map);
		}
		default:
			return firebase::Variant::Null();
		}
	}

#if WITH_EFB_AUTH
	FEFBUser UserToEFBUser(const firebase::auth::User& NativeUser)
	{
		FEFBUser Out;
		if (!NativeUser.is_valid())
		{
			return Out;
		}
		Out.Uid = EFBFutureBridge::FromStdString(NativeUser.uid());
		Out.Email = EFBFutureBridge::FromStdString(NativeUser.email());
		Out.DisplayName = EFBFutureBridge::FromStdString(NativeUser.display_name());
		Out.PhotoUrl = EFBFutureBridge::FromStdString(NativeUser.photo_url());
		Out.PhoneNumber = EFBFutureBridge::FromStdString(NativeUser.phone_number());
		Out.bIsAnonymous = NativeUser.is_anonymous();
		Out.bEmailVerified = NativeUser.is_email_verified();

		const firebase::auth::UserMetadata Meta = NativeUser.metadata();
		if (Meta.creation_timestamp > 0)
		{
			Out.CreatedAt.Seconds = static_cast<int64>(Meta.creation_timestamp / 1000ULL);
			Out.CreatedAt.Nanoseconds = static_cast<int32>((Meta.creation_timestamp % 1000ULL) * 1000000ULL);
		}
		if (Meta.last_sign_in_timestamp > 0)
		{
			Out.LastSignInAt.Seconds = static_cast<int64>(Meta.last_sign_in_timestamp / 1000ULL);
			Out.LastSignInAt.Nanoseconds = static_cast<int32>((Meta.last_sign_in_timestamp % 1000ULL) * 1000000ULL);
		}
		for (const firebase::auth::UserInfoInterface& Info : NativeUser.provider_data())
		{
			const FString Pid = EFBFutureBridge::FromStdString(Info.provider_id());
			if (!Pid.IsEmpty() && !Pid.Equals(TEXT("firebase"), ESearchCase::IgnoreCase))
			{
				Out.ProviderIds.AddUnique(Pid);
			}
		}

		if (Out.bIsAnonymous)
		{
			Out.ProviderId = TEXT("anonymous");
		}
		else if (Out.ProviderIds.Num() > 0)
		{
			Out.ProviderId = Out.ProviderIds[0];
		}
		else
		{
			const FString RawPid = EFBFutureBridge::FromStdString(NativeUser.provider_id());
			Out.ProviderId = RawPid.Equals(TEXT("firebase"), ESearchCase::IgnoreCase) ? TEXT("custom") : RawPid;
		}
		return Out;
	}
#endif

#if WITH_EFB_FIRESTORE
	FEFBValue FieldValueToValue(const firebase::firestore::FieldValue& FV)
	{
		using Type = firebase::firestore::FieldValue::Type;
		switch (FV.type())
		{
		case Type::kNull:
			return FEFBValue::MakeNull();
		case Type::kBoolean:
			return FEFBValue::MakeBool(FV.boolean_value());
		case Type::kInteger:
			return FEFBValue::MakeInt64(FV.integer_value());
		case Type::kDouble:
			return FEFBValue::MakeDouble(FV.double_value());
		case Type::kTimestamp:
		{
			const firebase::Timestamp Ts = FV.timestamp_value();
			FEFBTimestamp OutTs;
			OutTs.Seconds = Ts.seconds();
			OutTs.Nanoseconds = Ts.nanoseconds();
			return FEFBValue::MakeTimestamp(OutTs);
		}
		case Type::kString:
			return FEFBValue::MakeString(EFBFutureBridge::FromStdString(FV.string_value()));
		case Type::kBlob:
		{
			TArray<uint8> Bytes;
			if (FV.blob_size() > 0 && FV.blob_value())
			{
				Bytes.Append(FV.blob_value(), static_cast<int32>(FV.blob_size()));
			}
			return FEFBValue::MakeBytes(MoveTemp(Bytes));
		}
		case Type::kReference:
			return FEFBValue::MakeReference(EFBFutureBridge::FromStdString(FV.reference_value().path()));
		case Type::kGeoPoint:
		{
			const firebase::firestore::GeoPoint Gp = FV.geo_point_value();
			return FEFBValue::MakeGeoPoint(FEFBGeoPoint{ Gp.latitude(), Gp.longitude() });
		}
		case Type::kArray:
		{
			TArray<FEFBValue> Arr;
			const std::vector<firebase::firestore::FieldValue> NativeArr = FV.array_value();
			Arr.Reserve(static_cast<int32>(NativeArr.size()));
			for (const firebase::firestore::FieldValue& Elem : NativeArr)
			{
				Arr.Add(FieldValueToValue(Elem));
			}
			return FEFBValue::MakeArray(MoveTemp(Arr));
		}
		case Type::kMap:
		{
			TMap<FString, FEFBValue> Map;
			const firebase::firestore::MapFieldValue NativeMap = FV.map_value();
			for (const auto& Pair : NativeMap)
			{
				Map.Add(EFBFutureBridge::FromStdString(Pair.first), FieldValueToValue(Pair.second));
			}
			return FEFBValue::MakeMap(MoveTemp(Map));
		}
		default:
			return FEFBValue::MakeNull();
		}
	}

	firebase::firestore::FieldValue ValueToFieldValue(const FEFBValue& Value, firebase::firestore::Firestore* Firestore)
	{
		using FV = firebase::firestore::FieldValue;
		switch (Value.GetType())
		{
		case EEFBValueType::Null:
			return FV::Null();
		case EEFBValueType::Bool:
			return FV::Boolean(Value.AsBool());
		case EEFBValueType::Integer:
			return FV::Integer(static_cast<int64_t>(Value.AsInt64()));
		case EEFBValueType::Double:
			return FV::Double(Value.AsDouble());
		case EEFBValueType::Timestamp:
		{
			const FEFBTimestamp Ts = Value.AsTimestamp();
			return FV::Timestamp(firebase::Timestamp(Ts.Seconds, Ts.Nanoseconds));
		}
		case EEFBValueType::String:
			return FV::String(EFBFutureBridge::ToStdString(Value.AsString()));
		case EEFBValueType::Bytes:
		{
			const TArray<uint8>& Bytes = Value.AsBytes();
			return FV::Blob(Bytes.GetData(), static_cast<size_t>(Bytes.Num()));
		}
		case EEFBValueType::Reference:
			if (Firestore)
			{
				return FV::Reference(Firestore->Document(EFBFutureBridge::ToStdString(Value.AsReference())));
			}
			return FV::String(EFBFutureBridge::ToStdString(Value.AsReference()));
		case EEFBValueType::GeoPoint:
		{
			const FEFBGeoPoint Gp = Value.AsGeoPoint();
			return FV::GeoPoint(firebase::firestore::GeoPoint(Gp.Latitude, Gp.Longitude));
		}
		case EEFBValueType::Array:
		{
			std::vector<FV> Arr;
			const TArray<FEFBValue>& InArr = Value.AsArray();
			Arr.reserve(static_cast<size_t>(InArr.Num()));
			for (const FEFBValue& Elem : InArr)
			{
				Arr.push_back(ValueToFieldValue(Elem, Firestore));
			}
			return FV::Array(Arr);
		}
		case EEFBValueType::Map:
			return FV::Map(FieldMapToNative(Value.AsMap(), Firestore));
		default:
			return FV::Null();
		}
	}

	bool TransformToFieldValue(const FEFBFieldTransform& Transform, firebase::firestore::Firestore* Firestore, firebase::firestore::FieldValue& OutFieldValue, FEFBError& OutError)
	{
		using FV = firebase::firestore::FieldValue;
		switch (Transform.Type)
		{
		case EEFBFieldTransformType::ServerTimestamp:
			OutFieldValue = FV::ServerTimestamp();
			return true;
		case EEFBFieldTransformType::Delete:
			OutFieldValue = FV::Delete();
			return true;
		case EEFBFieldTransformType::IncrementInt:
			OutFieldValue = FV::Increment(static_cast<int64_t>(Transform.IntDelta));
			return true;
		case EEFBFieldTransformType::IncrementDouble:
			OutFieldValue = FV::Increment(Transform.DoubleDelta);
			return true;
		case EEFBFieldTransformType::ArrayUnion:
		{
			std::vector<FV> Elems;
			Elems.reserve(static_cast<size_t>(Transform.Elements.Num()));
			for (const FEFBValue& E : Transform.Elements)
			{
				Elems.push_back(ValueToFieldValue(E, Firestore));
			}
			OutFieldValue = FV::ArrayUnion(Elems);
			return true;
		}
		case EEFBFieldTransformType::ArrayRemove:
		{
			std::vector<FV> Elems;
			Elems.reserve(static_cast<size_t>(Transform.Elements.Num()));
			for (const FEFBValue& E : Transform.Elements)
			{
				Elems.push_back(ValueToFieldValue(E, Firestore));
			}
			OutFieldValue = FV::ArrayRemove(Elems);
			return true;
		}
		case EEFBFieldTransformType::Maximum:
		case EEFBFieldTransformType::Minimum:
			// Firebase C++ client SDK exposes no Maximum/Minimum field transform (§6.1).
			OutError = FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Maximum/Minimum field transforms are only available on the REST and Admin back ends."));
			return false;
		default:
			OutError = FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Unknown field transform type."));
			return false;
		}
	}

	firebase::firestore::MapFieldValue FieldMapToNative(const TMap<FString, FEFBValue>& Fields, firebase::firestore::Firestore* Firestore)
	{
		firebase::firestore::MapFieldValue Map;
		for (const auto& Pair : Fields)
		{
			Map.emplace(EFBFutureBridge::ToStdString(Pair.Key), ValueToFieldValue(Pair.Value, Firestore));
		}
		return Map;
	}

	firebase::firestore::Source ToNativeSource(EEFBGetSource Source)
	{
		switch (Source)
		{
		case EEFBGetSource::Server: return firebase::firestore::Source::kServer;
		case EEFBGetSource::Cache:  return firebase::firestore::Source::kCache;
		default:                    return firebase::firestore::Source::kDefault;
		}
	}

	firebase::firestore::DocumentSnapshot::ServerTimestampBehavior ToNativeTsBehavior(EEFBServerTimestampBehavior Behavior)
	{
		using STB = firebase::firestore::DocumentSnapshot::ServerTimestampBehavior;
		switch (Behavior)
		{
		case EEFBServerTimestampBehavior::Previous: return STB::kPrevious;
		case EEFBServerTimestampBehavior::None:     return STB::kNone;
		default:                                    return STB::kEstimate;
		}
	}

	FEFBDocument DocumentSnapshotToDocument(const firebase::firestore::DocumentSnapshot& Snapshot, EEFBServerTimestampBehavior TsBehavior)
	{
		FEFBDocument Doc;
		Doc.Id = EFBFutureBridge::FromStdString(Snapshot.id());
		Doc.Path = EFBFutureBridge::FromStdString(Snapshot.reference().path());
		Doc.bExists = Snapshot.exists();
		Doc.bFromCache = Snapshot.metadata().is_from_cache();
		Doc.bHasPendingWrites = Snapshot.metadata().has_pending_writes();

		if (Doc.bExists)
		{
			const firebase::firestore::MapFieldValue NativeFields = Snapshot.GetData(ToNativeTsBehavior(TsBehavior));
			for (const auto& Pair : NativeFields)
			{
				Doc.Fields.Add(EFBFutureBridge::FromStdString(Pair.first), FieldValueToValue(Pair.second));
			}
		}
		return Doc;
	}
#endif

#if WITH_EFB_DATABASE
	FEFBDatabaseSnapshot DataSnapshotToDatabaseSnapshot(const firebase::database::DataSnapshot& Snapshot, const FString& PathOverride)
	{
		FEFBDatabaseSnapshot Out;
		Out.Key = Snapshot.key() ? FString(UTF8_TO_TCHAR(Snapshot.key())) : FString();
		Out.Path = PathOverride.IsEmpty() ? Out.Key : PathOverride;
		Out.bExists = Snapshot.exists();
		Out.Value = VariantToValue(Snapshot.value());
		Out.Priority = VariantToValue(Snapshot.priority());

		if (Snapshot.has_children())
		{
			const std::vector<firebase::database::DataSnapshot> Children = Snapshot.children();
			Out.OrderedChildKeys.Reserve(static_cast<int32>(Children.size()));
			for (const firebase::database::DataSnapshot& Child : Children)
			{
				if (Child.key())
				{
					Out.OrderedChildKeys.Add(FString(UTF8_TO_TCHAR(Child.key())));
				}
			}
		}
		return Out;
	}
#endif

#if WITH_EFB_STORAGE
	FEFBStorageMetadata MetadataToEFBMetadata(const firebase::storage::Metadata& Meta)
	{
		FEFBStorageMetadata Out;
		if (!Meta.is_valid())
		{
			return Out;
		}
		if (Meta.name()) Out.Name = UTF8_TO_TCHAR(Meta.name());
		if (Meta.bucket()) Out.Bucket = UTF8_TO_TCHAR(Meta.bucket());
		Out.Generation = LexToString(Meta.generation());
		Out.Metageneration = LexToString(Meta.metadata_generation());
		if (Meta.content_type()) Out.ContentType = UTF8_TO_TCHAR(Meta.content_type());
		Out.SizeBytes = Meta.size_bytes();
		if (Meta.cache_control()) Out.CacheControl = UTF8_TO_TCHAR(Meta.cache_control());
		if (Meta.content_disposition()) Out.ContentDisposition = UTF8_TO_TCHAR(Meta.content_disposition());
		if (Meta.content_encoding()) Out.ContentEncoding = UTF8_TO_TCHAR(Meta.content_encoding());
		if (Meta.content_language()) Out.ContentLanguage = UTF8_TO_TCHAR(Meta.content_language());
		if (Meta.creation_time() > 0)
		{
			Out.CreatedAt.Seconds = Meta.creation_time() / 1000LL;
			Out.CreatedAt.Nanoseconds = static_cast<int32>((Meta.creation_time() % 1000LL) * 1000000LL);
		}
		if (Meta.updated_time() > 0)
		{
			Out.UpdatedAt.Seconds = Meta.updated_time() / 1000LL;
			Out.UpdatedAt.Nanoseconds = static_cast<int32>((Meta.updated_time() % 1000LL) * 1000000LL);
		}
		if (const std::map<std::string, std::string>* Custom = Meta.custom_metadata())
		{
			for (const auto& Pair : *Custom)
			{
				Out.CustomMetadata.Add(EFBFutureBridge::FromStdString(Pair.first), EFBFutureBridge::FromStdString(Pair.second));
			}
		}
		return Out;
	}

	void ApplyEFBMetadataToNative(const FEFBStorageMetadata& InMeta, firebase::storage::Metadata& OutNative)
	{
		if (!InMeta.ContentType.IsEmpty()) OutNative.set_content_type(EFBFutureBridge::ToStdString(InMeta.ContentType));
		if (!InMeta.CacheControl.IsEmpty()) OutNative.set_cache_control(EFBFutureBridge::ToStdString(InMeta.CacheControl));
		if (!InMeta.ContentDisposition.IsEmpty()) OutNative.set_content_disposition(EFBFutureBridge::ToStdString(InMeta.ContentDisposition));
		if (!InMeta.ContentEncoding.IsEmpty()) OutNative.set_content_encoding(EFBFutureBridge::ToStdString(InMeta.ContentEncoding));
		if (!InMeta.ContentLanguage.IsEmpty()) OutNative.set_content_language(EFBFutureBridge::ToStdString(InMeta.ContentLanguage));
		if (InMeta.CustomMetadata.Num() > 0)
		{
			if (std::map<std::string, std::string>* Custom = OutNative.custom_metadata())
			{
				Custom->clear();
				for (const auto& Pair : InMeta.CustomMetadata)
				{
					Custom->emplace(EFBFutureBridge::ToStdString(Pair.Key), EFBFutureBridge::ToStdString(Pair.Value));
				}
			}
		}
	}
#endif
}

#endif // WITH_EXTENDEDFIREBASE_SDK
