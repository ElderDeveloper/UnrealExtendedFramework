// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBValue.h"
#include "EFBQuery.generated.h"

UENUM(BlueprintType)
enum class EEFBFilterOp : uint8
{
	Equal,
	NotEqual,
	LessThan,
	LessThanOrEqual,
	GreaterThan,
	GreaterThanOrEqual,
	ArrayContains,
	ArrayContainsAny,
	In,
	NotIn
};

UENUM(BlueprintType)
enum class EEFBCompositeOp : uint8
{
	And,
	Or
};

UENUM(BlueprintType)
enum class EEFBOrderDirection : uint8
{
	Ascending,
	Descending
};

struct FEFBFilterData;

/**
 * Immutable Firestore query filter handle supporting field filters and arbitrarily nested AND/OR
 * composite filters (§6.1, §8.3).
 */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBFilter
{
	GENERATED_BODY()

	FEFBFilter() = default;
	explicit FEFBFilter(TSharedPtr<const FEFBFilterData, ESPMode::ThreadSafe> InData)
		: Data(MoveTemp(InData))
	{
	}

	static FEFBFilter Field(const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value);
	static FEFBFilter And(TArray<FEFBFilter> Filters);
	static FEFBFilter Or(TArray<FEFBFilter> Filters);

	bool IsValid() const { return Data.IsValid(); }
	bool IsComposite() const;
	EEFBCompositeOp GetCompositeOp() const;
	const TArray<FEFBFilter>& GetChildren() const;
	FString GetFieldPath() const;
	EEFBFilterOp GetFieldOp() const;
	FEFBValue GetFieldValue() const;

private:
	TSharedPtr<const FEFBFilterData, ESPMode::ThreadSafe> Data;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBOrderBy
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString FieldPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	EEFBOrderDirection Direction = EEFBOrderDirection::Ascending;
};

/** Immutable/fluent Cloud Firestore query builder (§6.1, §8.3, §12). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBFirestoreQuery
{
	GENERATED_BODY()

	/** Collection path (e.g. "players") or collection id when bCollectionGroup is true. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FString CollectionPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	bool bCollectionGroup = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	FEFBFilter Filter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TArray<FEFBOrderBy> OrderByFields;

	/** 0 means no limit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore", meta = (ClampMin = "0"))
	int32 LimitCount = 0;

	/** When true, LimitCount acts as limitToLast (reversed query re-ordered back). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	bool bLimitToLast = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	bool bHasStartCursor = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	bool bStartAtInclusive = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TArray<FEFBValue> StartCursorValues;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	bool bHasEndCursor = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	bool bEndAtInclusive = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TArray<FEFBValue> EndCursorValues;

	/** Optional projection mask (field paths to return). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Firestore")
	TArray<FString> SelectFields;

	static FEFBFirestoreQuery Collection(const FString& InCollectionPath);
	static FEFBFirestoreQuery CollectionGroup(const FString& InCollectionId);

	FEFBFirestoreQuery Where(const FEFBFilter& InFilter) const;
	FEFBFirestoreQuery WhereField(const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value) const;
	FEFBFirestoreQuery OrderBy(const FString& FieldPath, EEFBOrderDirection Direction = EEFBOrderDirection::Ascending) const;
	FEFBFirestoreQuery Limit(int32 InLimit) const;
	FEFBFirestoreQuery LimitToLast(int32 InLimit) const;
	FEFBFirestoreQuery StartAt(TArray<FEFBValue> Values) const;
	FEFBFirestoreQuery StartAfter(TArray<FEFBValue> Values) const;
	FEFBFirestoreQuery EndAt(TArray<FEFBValue> Values) const;
	FEFBFirestoreQuery EndBefore(TArray<FEFBValue> Values) const;
	FEFBFirestoreQuery Select(TArray<FString> FieldPaths) const;
};

UENUM(BlueprintType)
enum class EEFBDatabaseOrderBy : uint8
{
	None,
	Child,
	Key,
	Value,
	Priority
};

/** Realtime Database query specification (§6.1, §8.4). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBDatabaseQuery
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	EEFBDatabaseOrderBy OrderBy = EEFBDatabaseOrderBy::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	FString OrderByChildPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	bool bHasStartAt = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	FEFBValue StartAtValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	bool bHasEndAt = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	FEFBValue EndAtValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	bool bHasEqualTo = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	FEFBValue EqualToValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database", meta = (ClampMin = "0"))
	int32 LimitToFirst = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database", meta = (ClampMin = "0"))
	int32 LimitToLast = 0;

	/** Shallow read: cannot be combined with any other query parameters (§7.3, §8.4). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Database")
	bool bShallow = false;

	bool HasOtherParametersBesidesShallow() const;
};
