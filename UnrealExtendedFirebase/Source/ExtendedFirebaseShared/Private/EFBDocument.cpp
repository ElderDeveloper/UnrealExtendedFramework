// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBDocument.h"

FEFBValue FEFBDocument::GetField(const FString& Key) const
{
	if (const FEFBValue* Found = Fields.Find(Key))
	{
		return *Found;
	}
	return FEFBValue::MakeNull();
}

FEFBDocument FEFBDocument::WithField(const FString& Key, const FEFBValue& Value) const
{
	FEFBDocument Copy = *this;
	Copy.Fields.Add(Key, Value);
	return Copy;
}

FString FEFBDocument::ExtractIdFromPath(const FString& InPath)
{
	FString Trimmed = InPath;
	while (Trimmed.EndsWith(TEXT("/")))
	{
		Trimmed.LeftChopInline(1);
	}
	int32 SlashIdx = INDEX_NONE;
	if (Trimmed.FindLastChar(TEXT('/'), SlashIdx))
	{
		return Trimmed.Mid(SlashIdx + 1);
	}
	return Trimmed;
}

FEFBAggregationSpec FEFBAggregationSpec::Count(const FString& InAlias, int64 InUpTo)
{
	FEFBAggregationSpec Spec;
	Spec.Type = EEFBAggregationType::Count;
	Spec.Alias = InAlias.IsEmpty() ? TEXT("count") : InAlias;
	Spec.UpTo = InUpTo;
	return Spec;
}

FEFBAggregationSpec FEFBAggregationSpec::Sum(const FString& InFieldPath, const FString& InAlias)
{
	FEFBAggregationSpec Spec;
	Spec.Type = EEFBAggregationType::Sum;
	Spec.FieldPath = InFieldPath;
	Spec.Alias = InAlias.IsEmpty() ? TEXT("sum") : InAlias;
	return Spec;
}

FEFBAggregationSpec FEFBAggregationSpec::Avg(const FString& InFieldPath, const FString& InAlias)
{
	FEFBAggregationSpec Spec;
	Spec.Type = EEFBAggregationType::Avg;
	Spec.FieldPath = InFieldPath;
	Spec.Alias = InAlias.IsEmpty() ? TEXT("avg") : InAlias;
	return Spec;
}

FEFBWriteBatch& FEFBWriteBatch::Set(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, const TArray<FEFBFieldTransform>& Transforms)
{
	FEFBWriteOp& Op = Operations.AddDefaulted_GetRef();
	Op.Kind = EEFBWriteOpKind::Set;
	Op.DocumentPath = DocumentPath;
	Op.Fields = Fields;
	Op.Transforms = Transforms;
	Op.Options = Options;
	return *this;
}

FEFBWriteBatch& FEFBWriteBatch::Update(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, const TArray<FEFBFieldTransform>& Transforms)
{
	FEFBWriteOp& Op = Operations.AddDefaulted_GetRef();
	Op.Kind = EEFBWriteOpKind::Update;
	Op.DocumentPath = DocumentPath;
	Op.Fields = Fields;
	Op.Transforms = Transforms;
	Op.Options = Options;
	return *this;
}

FEFBWriteBatch& FEFBWriteBatch::Delete(const FString& DocumentPath, const FEFBWriteOptions& Options)
{
	FEFBWriteOp& Op = Operations.AddDefaulted_GetRef();
	Op.Kind = EEFBWriteOpKind::Delete;
	Op.DocumentPath = DocumentPath;
	Op.Options = Options;
	return *this;
}

FEFBWriteBatch& FEFBWriteBatch::Transform(const FString& DocumentPath, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options)
{
	FEFBWriteOp& Op = Operations.AddDefaulted_GetRef();
	Op.Kind = EEFBWriteOpKind::Transform;
	Op.DocumentPath = DocumentPath;
	Op.Transforms = Transforms;
	Op.Options = Options;
	return *this;
}

bool FEFBWriteBatch::IsIdempotent() const
{
	for (const FEFBWriteOp& Op : Operations)
	{
		for (const FEFBFieldTransform& Transform : Op.Transforms)
		{
			if (!Transform.IsIdempotent())
			{
				return false;
			}
		}
	}
	return true;
}
