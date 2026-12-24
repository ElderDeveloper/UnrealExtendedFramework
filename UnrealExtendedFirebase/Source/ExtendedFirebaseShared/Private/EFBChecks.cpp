// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBChecks.h"

#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBChecksPrivate
{
	int32 Utf8ByteLength(const FString& Str)
	{
		return FTCHARToUTF8(*Str).Length();
	}

	bool IsReservedDunder(const FString& Str)
	{
		return Str.Len() >= 4 && Str.StartsWith(TEXT("__")) && Str.EndsWith(TEXT("__"));
	}

	bool IsSimpleFieldSegment(const FString& Segment)
	{
		if (Segment.IsEmpty())
		{
			return false;
		}
		const TCHAR First = Segment[0];
		if (!((First >= TEXT('A') && First <= TEXT('Z'))
			|| (First >= TEXT('a') && First <= TEXT('z'))
			|| First == TEXT('_')))
		{
			return false;
		}
		for (int32 Index = 1; Index < Segment.Len(); ++Index)
		{
			const TCHAR Ch = Segment[Index];
			if (!((Ch >= TEXT('A') && Ch <= TEXT('Z'))
				|| (Ch >= TEXT('a') && Ch <= TEXT('z'))
				|| (Ch >= TEXT('0') && Ch <= TEXT('9'))
				|| Ch == TEXT('_')))
			{
				return false;
			}
		}
		return true;
	}

	FEFBError ValidateFilterRecursive(const FEFBFilter& Filter)
	{
		if (!Filter.IsValid())
		{
			return FEFBError::Ok(EEFBService::Firestore);
		}
		if (Filter.IsComposite())
		{
			for (const FEFBFilter& Child : Filter.GetChildren())
			{
				FEFBError ChildErr = ValidateFilterRecursive(Child);
				if (!ChildErr.IsOk())
				{
					return ChildErr;
				}
			}
			return FEFBError::Ok(EEFBService::Firestore);
		}

		const FString FieldPath = Filter.GetFieldPath();
		if (FieldPath != TEXT("__name__"))
		{
			FString Formatted, ErrStr;
			if (!EFBChecks::ParseAndFormatFieldPath(FieldPath, Formatted, ErrStr))
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, ErrStr);
			}
		}

		const EEFBFilterOp Op = Filter.GetFieldOp();
		const FEFBValue Val = Filter.GetFieldValue();
		if (Op == EEFBFilterOp::In || Op == EEFBFilterOp::ArrayContainsAny)
		{
			if (!Val.IsArray() || Val.AsArray().Num() == 0)
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("in/array-contains-any filter requires a non-empty array value."));
			}
			if (Val.AsArray().Num() > EFBChecks::MaxFirestoreInValues)
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("in/array-contains-any filter supports at most 30 values."));
			}
		}
		else if (Op == EEFBFilterOp::NotIn)
		{
			if (!Val.IsArray() || Val.AsArray().Num() == 0)
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("not-in filter requires a non-empty array value."));
			}
			if (Val.AsArray().Num() > EFBChecks::MaxFirestoreNotInValues)
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("not-in filter supports at most 10 values."));
			}
		}

		return EFBChecks::ValidateFirestoreValue(Val);
	}

	int64 EstimateDatabaseValueBytes(const FEFBValue& Value, int32 Depth, FString& OutError)
	{
		if (Depth > EFBChecks::MaxDatabaseDepth)
		{
			OutError = TEXT("Realtime Database nesting depth exceeds 31 levels.");
			return -1;
		}

		switch (Value.GetType())
		{
		case EEFBValueType::Null:
			return 4;
		case EEFBValueType::Bool:
			return Value.AsBool() ? 4 : 5;
		case EEFBValueType::Integer:
		case EEFBValueType::Double:
			return 16;
		case EEFBValueType::String:
		case EEFBValueType::Reference:
		{
			const int32 Bytes = Utf8ByteLength(Value.AsString());
			if (Bytes > EFBChecks::MaxDatabaseStringBytes)
			{
				OutError = TEXT("Realtime Database string exceeds 10 MB limit.");
				return -1;
			}
			return Bytes + 2;
		}
		case EEFBValueType::Timestamp:
			return 32;
		case EEFBValueType::Bytes:
		{
			const int64 Encoded = ((static_cast<int64>(Value.AsBytes().Num()) + 2LL) / 3LL) * 4LL;
			if (Encoded > EFBChecks::MaxDatabaseStringBytes)
			{
				OutError = TEXT("Realtime Database base64 payload exceeds 10 MB limit.");
				return -1;
			}
			return Encoded + 2;
		}
		case EEFBValueType::GeoPoint:
			return 48;
		case EEFBValueType::Array:
		{
			int64 Total = 2;
			for (const FEFBValue& Elem : Value.AsArray())
			{
				const int64 ElemBytes = EstimateDatabaseValueBytes(Elem, Depth + 1, OutError);
				if (ElemBytes < 0)
				{
					return -1;
				}
				Total += ElemBytes + 1;
				if (Total > EFBChecks::MaxDatabaseWriteBytes)
				{
					OutError = TEXT("Realtime Database write exceeds 16 MB limit.");
					return -1;
				}
			}
			return Total;
		}
		case EEFBValueType::Map:
		{
			const TMap<FString, FEFBValue>& Map = Value.AsMap();
			// Allow Realtime Database server-value sentinels: {".sv": "timestamp"} or {".sv": {"increment": delta}} (§8.4).
			if (Map.Num() == 1 && Map.Contains(TEXT(".sv")))
			{
				const FEFBValue& Sv = Map[TEXT(".sv")];
				if (Sv.IsString() && Sv.AsString().Equals(TEXT("timestamp"), ESearchCase::CaseSensitive))
				{
					return 32;
				}
				if (Sv.IsMap() && Sv.AsMap().Num() == 1 && Sv.AsMap().Contains(TEXT("increment")))
				{
					const FEFBValue& Delta = Sv.AsMap()[TEXT("increment")];
					if (Delta.IsInteger() || (Delta.IsDouble() && FMath::IsFinite(Delta.AsDouble())))
					{
						return 48;
					}
				}
				OutError = TEXT("Invalid Realtime Database '.sv' server-value sentinel.");
				return -1;
			}
			int64 Total = 2;
			for (const TPair<FString, FEFBValue>& Pair : Map)
			{
				const FEFBError KeyErr = EFBChecks::ValidateDatabaseKey(Pair.Key);
				if (!KeyErr.IsOk())
				{
					OutError = KeyErr.Result.Message;
					return -1;
				}
				const int64 ChildBytes = EstimateDatabaseValueBytes(Pair.Value, Depth + 1, OutError);
				if (ChildBytes < 0)
				{
					return -1;
				}
				Total += Utf8ByteLength(Pair.Key) + ChildBytes + 4;
				if (Total > EFBChecks::MaxDatabaseWriteBytes)
				{
					OutError = TEXT("Realtime Database write exceeds 16 MB limit.");
					return -1;
				}
			}
			return Total;
		}
		default:
			return 0;
		}
	}
}

FString EFBChecks::PercentEncodeSegment(const FString& Value)
{
	const FTCHARToUTF8 Utf8(*Value);
	FString Out;
	Out.Reserve(Utf8.Length() * 3);
	static const TCHAR HexDigits[] = TEXT("0123456789ABCDEF");

	const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());
	for (int32 Index = 0; Index < Utf8.Length(); ++Index)
	{
		const uint8 Byte = Bytes[Index];
		const bool bUnreserved =
			(Byte >= 'A' && Byte <= 'Z')
			|| (Byte >= 'a' && Byte <= 'z')
			|| (Byte >= '0' && Byte <= '9')
			|| Byte == '_'
			|| Byte == '-';

		if (bUnreserved)
		{
			Out.AppendChar(static_cast<TCHAR>(Byte));
		}
		else
		{
			Out.AppendChar(TEXT('%'));
			Out.AppendChar(HexDigits[(Byte >> 4) & 0x0F]);
			Out.AppendChar(HexDigits[Byte & 0x0F]);
		}
	}
	return Out;
}

FString EFBChecks::EscapeFieldSegment(const FString& Segment)
{
	if (EFBChecksPrivate::IsSimpleFieldSegment(Segment))
	{
		return Segment;
	}
	FString Escaped;
	Escaped.Reserve(Segment.Len() + 4);
	Escaped.AppendChar(TEXT('`'));
	for (const TCHAR Ch : Segment)
	{
		if (Ch == TEXT('\\') || Ch == TEXT('`'))
		{
			Escaped.AppendChar(TEXT('\\'));
		}
		Escaped.AppendChar(Ch);
	}
	Escaped.AppendChar(TEXT('`'));
	return Escaped;
}

FString EFBChecks::FormatFieldPath(const TArray<FString>& Segments)
{
	TArray<FString> Escaped;
	Escaped.Reserve(Segments.Num());
	for (const FString& Seg : Segments)
	{
		Escaped.Add(EscapeFieldSegment(Seg));
	}
	return FString::Join(Escaped, TEXT("."));
}

bool EFBChecks::ParseAndFormatFieldPath(const FString& RawFieldPath, FString& OutFormatted, FString& OutError)
{
	if (RawFieldPath.IsEmpty())
	{
		OutError = TEXT("Firestore field path cannot be empty.");
		return false;
	}

	TArray<FString> Segments;
	FString Current;
	bool bInBackticks = false;
	bool bWasQuoted = false;
	bool bExpectDotAfterQuote = false;

	for (int32 Index = 0; Index < RawFieldPath.Len(); ++Index)
	{
		const TCHAR Ch = RawFieldPath[Index];
		if (bInBackticks)
		{
			if (Ch == TEXT('\\'))
			{
				if (Index + 1 >= RawFieldPath.Len())
				{
					OutError = TEXT("Unterminated escape in quoted Firestore field path.");
					return false;
				}
				const TCHAR NextCh = RawFieldPath[++Index];
				if (NextCh != TEXT('\\') && NextCh != TEXT('`'))
				{
					OutError = TEXT("Invalid escape sequence in quoted Firestore field path (only \\\\ and \\` are allowed).");
					return false;
				}
				Current.AppendChar(NextCh);
			}
			else if (Ch == TEXT('`'))
			{
				bInBackticks = false;
				bExpectDotAfterQuote = true;
			}
			else
			{
				Current.AppendChar(Ch);
			}
		}
		else if (bExpectDotAfterQuote)
		{
			if (Ch != TEXT('.'))
			{
				OutError = TEXT("Unexpected character immediately after closing backtick in Firestore field path.");
				return false;
			}
			if (Current.IsEmpty())
			{
				OutError = TEXT("Firestore field path contains an empty quoted segment.");
				return false;
			}
			Segments.Add(Current);
			Current.Reset();
			bWasQuoted = false;
			bExpectDotAfterQuote = false;
		}
		else if (Ch == TEXT('`'))
		{
			if (!Current.IsEmpty())
			{
				OutError = TEXT("Unexpected backtick inside unquoted Firestore field segment.");
				return false;
			}
			bInBackticks = true;
			bWasQuoted = true;
		}
		else if (Ch == TEXT('.'))
		{
			if (Current.IsEmpty() && !bWasQuoted)
			{
				OutError = TEXT("Firestore field path contains an empty segment.");
				return false;
			}
			Segments.Add(Current);
			Current.Reset();
			bWasQuoted = false;
		}
		else
		{
			Current.AppendChar(Ch);
		}
	}

	if (bInBackticks)
	{
		OutError = TEXT("Unterminated backtick in Firestore field path.");
		return false;
	}
	if (Current.IsEmpty())
	{
		OutError = TEXT("Firestore field path ends with an empty segment.");
		return false;
	}
	Segments.Add(Current);

	for (const FString& Seg : Segments)
	{
		const FEFBError FieldErr = ValidateFieldName(Seg);
		if (!FieldErr.IsOk())
		{
			OutError = FieldErr.Result.Message;
			return false;
		}
	}

	OutFormatted = FormatFieldPath(Segments);
	return true;
}

FEFBError EFBChecks::ValidateDocumentId(const FString& DocumentId)
{
	if (DocumentId.IsEmpty())
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document id cannot be empty."));
	}
	if (EFBChecksPrivate::Utf8ByteLength(DocumentId) > MaxFirestoreIdBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document id exceeds 1,500 UTF-8 bytes."));
	}
	if (DocumentId.Contains(TEXT("/")))
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document id cannot contain '/'."));
	}
	if (DocumentId == TEXT(".") || DocumentId == TEXT(".."))
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document id cannot be '.' or '..'."));
	}
	if (EFBChecksPrivate::IsReservedDunder(DocumentId))
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document id cannot match '__.*__'."));
	}
	// Reject unpaired UTF-16 surrogates (invalid UTF-8, §6.5).
	for (int32 i = 0; i < DocumentId.Len(); ++i)
	{
		const uint32 Ch = static_cast<uint32>(DocumentId[i]);
		if (Ch >= 0xD800u && Ch <= 0xDBFFu)
		{
			if (i + 1 >= DocumentId.Len() || static_cast<uint32>(DocumentId[i + 1]) < 0xDC00u || static_cast<uint32>(DocumentId[i + 1]) > 0xDFFFu)
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document id contains invalid UTF-8 (unpaired high surrogate)."));
			}
			++i;
		}
		else if (Ch >= 0xDC00u && Ch <= 0xDFFFu)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document id contains invalid UTF-8 (unpaired low surrogate)."));
		}
	}
	return FEFBError::Ok(EEFBService::Firestore);
}

FEFBError EFBChecks::ValidateDocumentPath(const FString& DocumentPath)
{
	if (DocumentPath.IsEmpty())
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document path cannot be empty."));
	}
	if (DocumentPath.StartsWith(TEXT("/")) || DocumentPath.EndsWith(TEXT("/")) || DocumentPath.Contains(TEXT("//")))
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document path has leading, trailing or empty segments."));
	}
	if (EFBChecksPrivate::Utf8ByteLength(DocumentPath) > MaxFirestoreDocNameBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document path exceeds 6 KiB."));
	}

	TArray<FString> Segments;
	DocumentPath.ParseIntoArray(Segments, TEXT("/"), false);
	if (Segments.Num() < 2 || (Segments.Num() % 2) != 0)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document path must have an even number of collection/document segments."));
	}
	for (const FString& Seg : Segments)
	{
		const FEFBError SegErr = ValidateDocumentId(Seg);
		if (!SegErr.IsOk())
		{
			return SegErr;
		}
	}
	return FEFBError::Ok(EEFBService::Firestore);
}

FEFBError EFBChecks::ValidateCollectionPath(const FString& CollectionPath)
{
	if (CollectionPath.IsEmpty())
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore collection path cannot be empty."));
	}
	if (CollectionPath.StartsWith(TEXT("/")) || CollectionPath.EndsWith(TEXT("/")) || CollectionPath.Contains(TEXT("//")))
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore collection path has leading, trailing or empty segments."));
	}
	if (EFBChecksPrivate::Utf8ByteLength(CollectionPath) > MaxFirestoreDocNameBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore collection path exceeds 6 KiB."));
	}

	TArray<FString> Segments;
	CollectionPath.ParseIntoArray(Segments, TEXT("/"), false);
	if ((Segments.Num() % 2) != 1)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore collection path must have an odd number of segments."));
	}
	for (const FString& Seg : Segments)
	{
		const FEFBError SegErr = ValidateDocumentId(Seg);
		if (!SegErr.IsOk())
		{
			return SegErr;
		}
	}
	return FEFBError::Ok(EEFBService::Firestore);
}

FEFBError EFBChecks::ValidateFieldName(const FString& FieldName)
{
	if (FieldName.IsEmpty())
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore field name cannot be empty."));
	}
	if (EFBChecksPrivate::Utf8ByteLength(FieldName) > MaxFirestoreIdBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore field name exceeds 1,500 UTF-8 bytes."));
	}
	if (EFBChecksPrivate::IsReservedDunder(FieldName))
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore field name cannot match '__.*__'."));
	}
	return FEFBError::Ok(EEFBService::Firestore);
}

int64 EFBChecks::ComputeFirestoreValueSize(const FEFBValue& Value)
{
	switch (Value.GetType())
	{
	case EEFBValueType::Null:      return 1;
	case EEFBValueType::Bool:      return 1;
	case EEFBValueType::Integer:   return 8;
	case EEFBValueType::Double:    return 8;
	case EEFBValueType::Timestamp: return 8;
	case EEFBValueType::GeoPoint:  return 16;
	case EEFBValueType::String:    return EFBChecksPrivate::Utf8ByteLength(Value.AsString()) + 1;
	case EEFBValueType::Bytes:     return Value.AsBytes().Num();
	case EEFBValueType::Reference: return EFBChecksPrivate::Utf8ByteLength(Value.AsReference()) + 16;
	case EEFBValueType::Array:
	{
		int64 Sum = 0;
		for (const FEFBValue& Elem : Value.AsArray())
		{
			Sum += ComputeFirestoreValueSize(Elem);
		}
		return Sum;
	}
	case EEFBValueType::Map:
	{
		int64 Sum = 0;
		for (const TPair<FString, FEFBValue>& Pair : Value.AsMap())
		{
			Sum += EFBChecksPrivate::Utf8ByteLength(Pair.Key) + 1 + ComputeFirestoreValueSize(Pair.Value);
		}
		return Sum;
	}
	default:
		return 0;
	}
}

int64 EFBChecks::ComputeFirestoreDocumentSize(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields)
{
	int64 Size = 32; // Firestore fixed overhead per document
	TArray<FString> Segments;
	DocumentPath.ParseIntoArray(Segments, TEXT("/"), true);
	for (const FString& Seg : Segments)
	{
		Size += EFBChecksPrivate::Utf8ByteLength(Seg) + 1;
	}
	Size += 16; // project/database prefix estimate

	for (const TPair<FString, FEFBValue>& Pair : Fields)
	{
		Size += EFBChecksPrivate::Utf8ByteLength(Pair.Key) + 1 + ComputeFirestoreValueSize(Pair.Value);
	}
	return Size;
}

FEFBError EFBChecks::ValidateFirestoreValue(const FEFBValue& Value, int32 CurrentDepth, bool bInsideArray)
{
	const EEFBValueType Type = Value.GetType();
	if (Type == EEFBValueType::Array)
	{
		if (CurrentDepth > MaxFirestoreNestingDepth)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore value exceeds maximum nesting depth of 20."));
		}
		if (bInsideArray)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore arrays cannot directly contain another array."));
		}
		for (const FEFBValue& Elem : Value.AsArray())
		{
			const FEFBError ElemErr = ValidateFirestoreValue(Elem, CurrentDepth + 1, true);
			if (!ElemErr.IsOk())
			{
				return ElemErr;
			}
		}
	}
	else if (Type == EEFBValueType::Map)
	{
		if (CurrentDepth > MaxFirestoreNestingDepth)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore value exceeds maximum nesting depth of 20."));
		}
		for (const TPair<FString, FEFBValue>& Pair : Value.AsMap())
		{
			const FEFBError FieldErr = ValidateFieldName(Pair.Key);
			if (!FieldErr.IsOk())
			{
				return FieldErr;
			}
			const FEFBError ChildErr = ValidateFirestoreValue(Pair.Value, CurrentDepth + 1, false);
			if (!ChildErr.IsOk())
			{
				return ChildErr;
			}
		}
	}
	else if (Type == EEFBValueType::String || Type == EEFBValueType::Bytes)
	{
		if (ComputeFirestoreValueSize(Value) > MaxFirestoreFieldValueBytes)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore field value exceeds maximum size (1 MiB - 89 bytes)."));
		}
	}
	else if (Type == EEFBValueType::GeoPoint)
	{
		const FEFBGeoPoint Gp = Value.AsGeoPoint();
		if (!FMath::IsFinite(Gp.Latitude) || !FMath::IsFinite(Gp.Longitude)
			|| Gp.Latitude < -90.0 || Gp.Latitude > 90.0 || Gp.Longitude < -180.0 || Gp.Longitude > 180.0)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore GeoPoint latitude/longitude out of range or non-finite."));
		}
	}

	return FEFBError::Ok(EEFBService::Firestore);
}

FEFBError EFBChecks::ValidateFirestoreFields(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms)
{
	if (Transforms.Num() > MaxFirestoreTransformsPerDoc)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore write exceeds 500 field transforms per document."));
	}

	for (const TPair<FString, FEFBValue>& Pair : Fields)
	{
		const FEFBError KeyErr = ValidateFieldName(Pair.Key);
		if (!KeyErr.IsOk())
		{
			return KeyErr;
		}
		const FEFBError ValErr = ValidateFirestoreValue(Pair.Value, 1, false);
		if (!ValErr.IsOk())
		{
			return ValErr;
		}
	}

	int64 TransformBytes = 0;
	for (const FEFBFieldTransform& Transform : Transforms)
	{
		if (Transform.Type == EEFBFieldTransformType::None)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore field transform type cannot be None."));
		}
		FString Formatted, ErrStr;
		if (!ParseAndFormatFieldPath(Transform.FieldPath, Formatted, ErrStr))
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, ErrStr);
		}
		TransformBytes += EFBChecksPrivate::Utf8ByteLength(Transform.FieldPath) + 16;
		if (Transform.Type == EEFBFieldTransformType::Maximum
			|| Transform.Type == EEFBFieldTransformType::Minimum)
		{
			if (!Transform.Operand.IsNumber())
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Maximum/Minimum Firestore field transform requires an integer or double operand."));
			}
			const FEFBError OpErr = ValidateFirestoreValue(Transform.Operand, 1, false);
			if (!OpErr.IsOk())
			{
				return OpErr;
			}
			TransformBytes += ComputeFirestoreValueSize(Transform.Operand);
		}
		else if (Transform.Type == EEFBFieldTransformType::IncrementInt
			|| Transform.Type == EEFBFieldTransformType::IncrementDouble)
		{
			TransformBytes += 8;
		}
		for (const FEFBValue& Elem : Transform.Elements)
		{
			const FEFBError ElemErr = ValidateFirestoreValue(Elem, 1, true);
			if (!ElemErr.IsOk())
			{
				return ElemErr;
			}
			TransformBytes += ComputeFirestoreValueSize(Elem);
		}
	}

	if (ComputeFirestoreDocumentSize(DocumentPath, Fields) + TransformBytes > MaxFirestoreDocBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore document exceeds 1 MiB limit."));
	}
	return FEFBError::Ok(EEFBService::Firestore);
}

FEFBError EFBChecks::ValidateFirestoreBatch(const FEFBWriteBatch& Batch)
{
	int64 TotalCommitBytes = 0;
	for (const FEFBWriteOp& Op : Batch.Operations)
	{
		const FEFBError PathErr = ValidateDocumentPath(Op.DocumentPath);
		if (!PathErr.IsOk())
		{
			return PathErr;
		}
		if (Op.Options.bHasPreconditionExists && Op.Options.bHasPreconditionUpdateTime)
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore write cannot combine exists and updateTime preconditions."));
		}
		if (Op.Kind != EEFBWriteOpKind::Delete)
		{
			const FEFBError FieldsErr = ValidateFirestoreFields(Op.DocumentPath, Op.Fields, Op.Transforms);
			if (!FieldsErr.IsOk())
			{
				return FieldsErr;
			}
			TotalCommitBytes += ComputeFirestoreDocumentSize(Op.DocumentPath, Op.Fields);
			for (const FEFBFieldTransform& Tr : Op.Transforms)
			{
				TotalCommitBytes += EFBChecksPrivate::Utf8ByteLength(Tr.FieldPath) + 16 + ComputeFirestoreValueSize(Tr.Operand);
				for (const FEFBValue& El : Tr.Elements)
				{
					TotalCommitBytes += ComputeFirestoreValueSize(El);
				}
			}
		}
		else
		{
			TotalCommitBytes += EFBChecksPrivate::Utf8ByteLength(Op.DocumentPath) + 32;
		}
	}

	if (TotalCommitBytes > MaxFirestoreCommitBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Firestore commit exceeds 10 MiB limit."));
	}
	return FEFBError::Ok(EEFBService::Firestore);
}

FEFBError EFBChecks::ValidateFirestoreQuery(const FEFBFirestoreQuery& Query)
{
	if (Query.bCollectionGroup)
	{
		if (Query.CollectionPath.IsEmpty() || Query.CollectionPath.Contains(TEXT("/")))
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Collection group query requires a single collection id without '/'."));
		}
		const FEFBError IdErr = ValidateDocumentId(Query.CollectionPath);
		if (!IdErr.IsOk())
		{
			return IdErr;
		}
	}
	else
	{
		const FEFBError ColErr = ValidateCollectionPath(Query.CollectionPath);
		if (!ColErr.IsOk())
		{
			return ColErr;
		}
	}

	if (Query.LimitCount < 0)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Query limit cannot be negative."));
	}
	if (Query.bLimitToLast && Query.LimitCount <= 0)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("LimitToLast requires a positive LimitCount."));
	}
	if (Query.bLimitToLast && Query.OrderByFields.Num() == 0)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("LimitToLast requires at least one OrderBy field."));
	}

	for (const FEFBOrderBy& Order : Query.OrderByFields)
	{
		if (Order.FieldPath != TEXT("__name__"))
		{
			FString Formatted, ErrStr;
			if (!ParseAndFormatFieldPath(Order.FieldPath, Formatted, ErrStr))
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, ErrStr);
			}
		}
	}

	if (Query.bHasStartCursor)
	{
		if (Query.StartCursorValues.IsEmpty())
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Start cursor cannot be empty."));
		}
		if (Query.StartCursorValues.Num() > Query.OrderByFields.Num())
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("Start cursor cannot have more values than OrderBy clauses."));
		}
		for (const FEFBValue& Val : Query.StartCursorValues)
		{
			const FEFBError ValErr = ValidateFirestoreValue(Val, 1, false);
			if (!ValErr.IsOk())
			{
				return ValErr;
			}
		}
	}
	if (Query.bHasEndCursor)
	{
		if (Query.EndCursorValues.IsEmpty())
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("End cursor cannot be empty."));
		}
		if (Query.EndCursorValues.Num() > Query.OrderByFields.Num())
		{
			return FEFBError::InvalidArgument(EEFBService::Firestore, TEXT("End cursor cannot have more values than OrderBy clauses."));
		}
		for (const FEFBValue& Val : Query.EndCursorValues)
		{
			const FEFBError ValErr = ValidateFirestoreValue(Val, 1, false);
			if (!ValErr.IsOk())
			{
				return ValErr;
			}
		}
	}

	for (const FString& SelectField : Query.SelectFields)
	{
		if (SelectField != TEXT("__name__"))
		{
			FString Formatted, ErrStr;
			if (!ParseAndFormatFieldPath(SelectField, Formatted, ErrStr))
			{
				return FEFBError::InvalidArgument(EEFBService::Firestore, ErrStr);
			}
		}
	}

	return EFBChecksPrivate::ValidateFilterRecursive(Query.Filter);
}

FEFBError EFBChecks::ValidateDatabaseKey(const FString& Key)
{
	if (Key.IsEmpty())
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database key cannot be empty."));
	}
	if (EFBChecksPrivate::Utf8ByteLength(Key) > MaxDatabaseKeyBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database key exceeds 768 UTF-8 bytes."));
	}
	for (const TCHAR Ch : Key)
	{
		if (Ch < 32 || Ch == 127
			|| Ch == TEXT('.') || Ch == TEXT('$') || Ch == TEXT('#')
			|| Ch == TEXT('[') || Ch == TEXT(']') || Ch == TEXT('/'))
		{
			return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database key contains forbidden characters."));
		}
	}
	return FEFBError::Ok(EEFBService::Database);
}

FEFBError EFBChecks::ValidateDatabasePath(const FString& Path, bool bAllowEmptyRoot)
{
	FString Trimmed = Path;
	while (Trimmed.StartsWith(TEXT("/")))
	{
		Trimmed.RightChopInline(1);
	}
	while (Trimmed.EndsWith(TEXT("/")))
	{
		Trimmed.LeftChopInline(1);
	}

	if (Trimmed.IsEmpty())
	{
		return bAllowEmptyRoot
			? FEFBError::Ok(EEFBService::Database)
			: FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database path cannot be empty."));
	}

	if (Trimmed.Contains(TEXT("//")))
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database path contains empty segments."));
	}

	TArray<FString> Segments;
	Trimmed.ParseIntoArray(Segments, TEXT("/"), false);
	if (Segments.Num() > MaxDatabaseDepth)
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database path exceeds 31 levels."));
	}

	for (const FString& Seg : Segments)
	{
		// Allow special .info/* paths for read/listen (.info/connected, .info/serverTimeOffset)
		if (Segments[0] == TEXT(".info") && &Seg == &Segments[0])
		{
			continue;
		}
		const FEFBError KeyErr = ValidateDatabaseKey(Seg);
		if (!KeyErr.IsOk())
		{
			return KeyErr;
		}
	}
	return FEFBError::Ok(EEFBService::Database);
}

FEFBError EFBChecks::ValidateDatabaseValue(const FEFBValue& Value, int32 BaseDepth)
{
	FString ErrorMessage;
	const int64 Size = EFBChecksPrivate::EstimateDatabaseValueBytes(Value, BaseDepth, ErrorMessage);
	if (Size < 0)
	{
		return FEFBError::InvalidArgument(EEFBService::Database, ErrorMessage);
	}
	if (Size > MaxDatabaseWriteBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database write exceeds 16 MB limit."));
	}
	return FEFBError::Ok(EEFBService::Database);
}

FEFBError EFBChecks::ValidateDatabaseQuery(const FEFBDatabaseQuery& Query)
{
	if (Query.bShallow && Query.HasOtherParametersBesidesShallow())
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database shallow=true cannot be combined with other query parameters."));
	}
	if (Query.OrderBy == EEFBDatabaseOrderBy::Child)
	{
		const FEFBError PathErr = ValidateDatabasePath(Query.OrderByChildPath, false);
		if (!PathErr.IsOk())
		{
			return PathErr;
		}
	}
	if (Query.LimitToFirst < 0 || Query.LimitToLast < 0)
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database query limit cannot be negative."));
	}
	if (Query.LimitToFirst > 0 && Query.LimitToLast > 0)
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Cannot set both LimitToFirst and LimitToLast."));
	}
	if (Query.bHasEqualTo && (Query.bHasStartAt || Query.bHasEndAt))
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database equalTo cannot be combined with startAt or endAt."));
	}
	if (Query.OrderBy == EEFBDatabaseOrderBy::None
		&& (Query.bHasStartAt || Query.bHasEndAt || Query.bHasEqualTo || Query.LimitToFirst > 0 || Query.LimitToLast > 0))
	{
		return FEFBError::InvalidArgument(EEFBService::Database, TEXT("Realtime Database filter/limit query requires OrderBy."));
	}
	return FEFBError::Ok(EEFBService::Database);
}

FEFBError EFBChecks::ValidateStorageObjectName(const FString& ObjectName)
{
	const int32 ByteLen = EFBChecksPrivate::Utf8ByteLength(ObjectName);
	if (ByteLen < 1 || ByteLen > MaxStorageObjectNameBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Storage object name must be 1 to 1,024 UTF-8 bytes."));
	}
	if (ObjectName == TEXT(".") || ObjectName == TEXT(".."))
	{
		return FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Storage object name cannot be '.' or '..'."));
	}
	if (ObjectName.StartsWith(TEXT(".well-known/acme-challenge/"), ESearchCase::IgnoreCase))
	{
		return FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Storage object name cannot start with '.well-known/acme-challenge/'."));
	}
	for (const TCHAR Ch : ObjectName)
	{
		if (Ch < 32 || Ch == 127
			|| Ch == TEXT('#') || Ch == TEXT('[') || Ch == TEXT(']')
			|| Ch == TEXT('*') || Ch == TEXT('?')
			|| Ch == TEXT(':') || Ch == TEXT('"') || Ch == TEXT('<') || Ch == TEXT('>') || Ch == TEXT('|'))
		{
			return FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Storage object name contains forbidden characters."));
		}
	}
	return FEFBError::Ok(EEFBService::Storage);
}

FEFBError EFBChecks::ValidateStorageCustomMetadata(const TMap<FString, FString>& CustomMetadata)
{
	int32 TotalBytes = 0;
	for (const TPair<FString, FString>& Pair : CustomMetadata)
	{
		TotalBytes += EFBChecksPrivate::Utf8ByteLength(Pair.Key) + EFBChecksPrivate::Utf8ByteLength(Pair.Value);
		if (TotalBytes > MaxStorageCustomMetadataBytes)
		{
			return FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Storage custom metadata exceeds 8 KiB limit."));
		}
	}
	return FEFBError::Ok(EEFBService::Storage);
}

FEFBError EFBChecks::ValidateUid(const FString& Uid)
{
	if (Uid.IsEmpty() || Uid.Len() > MaxUidChars)
	{
		return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Firebase uid must be 1 to 128 characters."));
	}
	return FEFBError::Ok(EEFBService::Auth);
}

FEFBError EFBChecks::ValidateEmailSyntax(const FString& Email)
{
	if (Email.IsEmpty())
	{
		return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Invalid email syntax."));
	}
	for (const TCHAR Ch : Email)
	{
		if (FChar::IsWhitespace(Ch))
		{
			return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Email cannot contain whitespace."));
		}
	}
	int32 AtIdx = INDEX_NONE;
	if (!Email.FindChar(TEXT('@'), AtIdx) || AtIdx <= 0 || AtIdx >= Email.Len() - 1)
	{
		return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Invalid email syntax."));
	}
	if (Email.Find(TEXT("@"), ESearchCase::CaseSensitive, ESearchDir::FromStart, AtIdx + 1) != INDEX_NONE)
	{
		return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Invalid email syntax."));
	}
	const FString Domain = Email.Mid(AtIdx + 1);
	int32 DotIdx = INDEX_NONE;
	if (!Domain.FindChar(TEXT('.'), DotIdx) || DotIdx <= 0 || DotIdx >= Domain.Len() - 1)
	{
		return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Invalid email domain syntax."));
	}
	return FEFBError::Ok(EEFBService::Auth);
}

bool EFBChecks::IsReservedCustomClaim(const FString& ClaimName)
{
	static const TCHAR* const Reserved[] = {
		TEXT("acr"), TEXT("amr"), TEXT("at_hash"), TEXT("aud"), TEXT("auth_time"),
		TEXT("azp"), TEXT("cnf"), TEXT("c_hash"), TEXT("exp"), TEXT("iat"),
		TEXT("iss"), TEXT("jti"), TEXT("nbf"), TEXT("nonce"), TEXT("sub"),
		TEXT("firebase"), TEXT("user_id")
	};
	for (const TCHAR* Name : Reserved)
	{
		if (ClaimName.Equals(Name, ESearchCase::CaseSensitive))
		{
			return true;
		}
	}
	return false;
}

FEFBError EFBChecks::ValidateCustomClaimsJson(const FString& ClaimsJson)
{
	if (ClaimsJson.IsEmpty())
	{
		return FEFBError::Ok(EEFBService::Auth);
	}
	if (EFBChecksPrivate::Utf8ByteLength(ClaimsJson) > MaxCustomClaimsBytes)
	{
		return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom claims JSON exceeds 1,000 bytes."));
	}
	TSharedPtr<FJsonObject> Obj;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(ClaimsJson);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom claims must be a valid JSON object."));
	}
	for (const auto& Pair : Obj->Values)
	{
		const FString Key(Pair.Key);
		if (IsReservedCustomClaim(Key))
		{
			return FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Custom claims cannot contain reserved JWT or Firebase claim names."));
		}
	}
	return FEFBError::Ok(EEFBService::Auth);
}

FEFBError EFBChecks::ValidateCustomSignals(const TMap<FString, FString>& Signals)
{
	if (Signals.Num() > MaxRemoteConfigSignals)
	{
		return FEFBError::InvalidArgument(EEFBService::RemoteConfig, TEXT("Remote Config supports at most 100 custom signals."));
	}
	for (const TPair<FString, FString>& Pair : Signals)
	{
		if (Pair.Key.IsEmpty() || Pair.Key.Len() > MaxRemoteConfigSignalKeyChars)
		{
			return FEFBError::InvalidArgument(EEFBService::RemoteConfig, TEXT("Remote Config custom signal key must be 1 to 250 characters."));
		}
		if (Pair.Value.Len() > MaxRemoteConfigSignalValueChars)
		{
			return FEFBError::InvalidArgument(EEFBService::RemoteConfig, TEXT("Remote Config custom signal value exceeds 500 characters."));
		}
	}
	return FEFBError::Ok(EEFBService::RemoteConfig);
}

FEFBError EFBChecks::ValidateTopicName(const FString& TopicName)
{
	if (TopicName.IsEmpty() || TopicName.Len() > MaxTopicNameChars)
	{
		return FEFBError::InvalidArgument(EEFBService::Messaging, TEXT("FCM topic name must be 1 to 900 characters."));
	}
	for (const TCHAR Ch : TopicName)
	{
		const bool bAllowed =
			(Ch >= TEXT('a') && Ch <= TEXT('z'))
			|| (Ch >= TEXT('A') && Ch <= TEXT('Z'))
			|| (Ch >= TEXT('0') && Ch <= TEXT('9'))
			|| Ch == TEXT('-') || Ch == TEXT('_') || Ch == TEXT('.') || Ch == TEXT('~') || Ch == TEXT('%');
		if (!bAllowed)
		{
			return FEFBError::InvalidArgument(EEFBService::Messaging, TEXT("FCM topic name contains forbidden characters."));
		}
	}
	return FEFBError::Ok(EEFBService::Messaging);
}

FEFBError EFBChecks::ValidatePlatformId(const FString& Id)
{
	return ValidateDocumentId(Id);
}

FEFBError EFBChecks::ValidateCloudFileName(const FString& FileName)
{
	if (FileName.Contains(TEXT("/")) || FileName.Contains(TEXT("\\")) || FileName.Contains(TEXT("..")))
	{
		return FEFBError::InvalidArgument(EEFBService::Storage, TEXT("Cloud file name cannot contain path separators or '..'."));
	}
	return ValidateStorageObjectName(FileName);
}
