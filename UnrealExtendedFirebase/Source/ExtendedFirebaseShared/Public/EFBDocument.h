// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "EFBDocument.generated.h"

/** Immutable snapshot of one Cloud Firestore document (§4.7, §6.1). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBDocument
{
	GENERATED_BODY()

	/** Relative document path, e.g. "players/uid123". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString Path;

	/** Last path segment (document id). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TMap<FString, FEFBValue> Fields;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	bool bExists = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	FEFBTimestamp CreateTime;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	FEFBTimestamp UpdateTime;

	/** Native SDK only: true when served from the local persistence cache. */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	bool bFromCache = false;

	/** Native SDK only: true when the document has unacknowledged local writes. */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	bool bHasPendingWrites = false;

	bool HasField(const FString& Key) const { return Fields.Contains(Key); }
	FEFBValue GetField(const FString& Key) const;
	FEFBDocument WithField(const FString& Key, const FEFBValue& Value) const;
	FEFBValue ToMapValue() const { return FEFBValue::MakeMap(Fields); }

	static FString ExtractIdFromPath(const FString& InPath);
};

UENUM(BlueprintType)
enum class EEFBDocumentChangeType : uint8
{
	Added,
	Modified,
	Removed
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBDocumentChange
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	EEFBDocumentChangeType Type = EEFBDocumentChangeType::Added;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	FEFBDocument Document;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	int32 OldIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	int32 NewIndex = INDEX_NONE;
};

/** Listener snapshot for a document or query (§4.7, §8.3). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	TArray<FEFBDocument> Documents;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	TArray<FEFBDocumentChange> Changes;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	bool bFromCache = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	bool bHasPendingWrites = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	FEFBTimestamp ReadTime;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBQueryResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	TArray<FEFBDocument> Documents;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	FEFBTimestamp ReadTime;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	int32 SkippedResults = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	bool bDone = true;
};

UENUM(BlueprintType)
enum class EEFBAggregationType : uint8
{
	Count,
	Sum,
	Avg
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBAggregationSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	EEFBAggregationType Type = EEFBAggregationType::Count;

	/** Output alias name in FEFBAggregationResult::Values. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString Alias;

	/** Required for Sum and Avg; ignored for Count. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString FieldPath;

	/** Optional count cap (0 means unlimited). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore", meta = (ClampMin = "0"))
	int64 UpTo = 0;

	static FEFBAggregationSpec Count(const FString& InAlias = TEXT("count"), int64 InUpTo = 0);
	static FEFBAggregationSpec Sum(const FString& InFieldPath, const FString& InAlias = TEXT("sum"));
	static FEFBAggregationSpec Avg(const FString& InFieldPath, const FString& InAlias = TEXT("avg"));
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBAggregationResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	TMap<FString, FEFBValue> Values;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Firestore")
	FEFBTimestamp ReadTime;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBDatabaseSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Database")
	FString Path;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Database")
	FString Key;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Database")
	FEFBValue Value;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Database")
	FEFBValue Priority;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Database")
	bool bExists = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Database")
	FString ETag;

	/** Ordered children for queries (REST results arrive unordered and are sorted here, §8.4). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Database")
	TArray<FString> OrderedChildKeys;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBCallResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Functions")
	FEFBValue Data;
};

UENUM(BlueprintType)
enum class EEFBWriteOpKind : uint8
{
	Set,
	Update,
	Delete,
	Transform
};

/** One write inside an atomic Firestore batch or transaction (§8.3, §11.7). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBWriteOp
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	EEFBWriteOpKind Kind = EEFBWriteOpKind::Set;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString DocumentPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TMap<FString, FEFBValue> Fields;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TArray<FEFBFieldTransform> Transforms;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FEFBWriteOptions Options;
};

/** Atomic Firestore write batch builder (§8.3, §11.7). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBWriteBatch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TArray<FEFBWriteOp> Operations;

	FEFBWriteBatch& Set(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options = FEFBWriteOptions(), const TArray<FEFBFieldTransform>& Transforms = TArray<FEFBFieldTransform>());
	FEFBWriteBatch& Update(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options = FEFBWriteOptions(), const TArray<FEFBFieldTransform>& Transforms = TArray<FEFBFieldTransform>());
	FEFBWriteBatch& Delete(const FString& DocumentPath, const FEFBWriteOptions& Options = FEFBWriteOptions());
	FEFBWriteBatch& Transform(const FString& DocumentPath, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options = FEFBWriteOptions());

	bool IsEmpty() const { return Operations.Num() == 0; }
	bool IsIdempotent() const;
};
