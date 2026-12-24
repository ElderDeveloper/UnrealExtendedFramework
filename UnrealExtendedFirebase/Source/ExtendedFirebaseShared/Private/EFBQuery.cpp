// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBQuery.h"

struct FEFBFilterData
{
	bool bIsComposite = false;
	EEFBCompositeOp CompositeOp = EEFBCompositeOp::And;
	TArray<FEFBFilter> Children;
	FString FieldPath;
	EEFBFilterOp FieldOp = EEFBFilterOp::Equal;
	FEFBValue FieldValue;
};

namespace EFBQueryPrivate
{
	const TArray<FEFBFilter>& EmptyFilters()
	{
		static const TArray<FEFBFilter> Empty;
		return Empty;
	}
}

FEFBFilter FEFBFilter::Field(const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value)
{
	TSharedRef<FEFBFilterData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBFilterData, ESPMode::ThreadSafe>();
	NewData->bIsComposite = false;
	NewData->FieldPath = FieldPath;
	NewData->FieldOp = Op;
	NewData->FieldValue = Value;
	return FEFBFilter(NewData);
}

FEFBFilter FEFBFilter::And(TArray<FEFBFilter> Filters)
{
	TSharedRef<FEFBFilterData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBFilterData, ESPMode::ThreadSafe>();
	NewData->bIsComposite = true;
	NewData->CompositeOp = EEFBCompositeOp::And;
	for (FEFBFilter& Child : Filters)
	{
		if (Child.IsValid())
		{
			NewData->Children.Add(MoveTemp(Child));
		}
	}
	return NewData->Children.Num() > 0 ? FEFBFilter(NewData) : FEFBFilter();
}

FEFBFilter FEFBFilter::Or(TArray<FEFBFilter> Filters)
{
	TSharedRef<FEFBFilterData, ESPMode::ThreadSafe> NewData = MakeShared<FEFBFilterData, ESPMode::ThreadSafe>();
	NewData->bIsComposite = true;
	NewData->CompositeOp = EEFBCompositeOp::Or;
	for (FEFBFilter& Child : Filters)
	{
		if (Child.IsValid())
		{
			NewData->Children.Add(MoveTemp(Child));
		}
	}
	return NewData->Children.Num() > 0 ? FEFBFilter(NewData) : FEFBFilter();
}

bool FEFBFilter::IsComposite() const
{
	return Data.IsValid() && Data->bIsComposite;
}

EEFBCompositeOp FEFBFilter::GetCompositeOp() const
{
	return Data.IsValid() ? Data->CompositeOp : EEFBCompositeOp::And;
}

const TArray<FEFBFilter>& FEFBFilter::GetChildren() const
{
	return Data.IsValid() ? Data->Children : EFBQueryPrivate::EmptyFilters();
}

FString FEFBFilter::GetFieldPath() const
{
	return Data.IsValid() ? Data->FieldPath : FString();
}

EEFBFilterOp FEFBFilter::GetFieldOp() const
{
	return Data.IsValid() ? Data->FieldOp : EEFBFilterOp::Equal;
}

FEFBValue FEFBFilter::GetFieldValue() const
{
	return Data.IsValid() ? Data->FieldValue : FEFBValue::MakeNull();
}

FEFBFirestoreQuery FEFBFirestoreQuery::Collection(const FString& InCollectionPath)
{
	FEFBFirestoreQuery Q;
	Q.CollectionPath = InCollectionPath;
	Q.bCollectionGroup = false;
	return Q;
}

FEFBFirestoreQuery FEFBFirestoreQuery::CollectionGroup(const FString& InCollectionId)
{
	FEFBFirestoreQuery Q;
	Q.CollectionPath = InCollectionId;
	Q.bCollectionGroup = true;
	return Q;
}

FEFBFirestoreQuery FEFBFirestoreQuery::Where(const FEFBFilter& InFilter) const
{
	if (!InFilter.IsValid())
	{
		return *this;
	}
	FEFBFirestoreQuery Copy = *this;
	if (!Copy.Filter.IsValid())
	{
		Copy.Filter = InFilter;
	}
	else if (Copy.Filter.IsComposite() && Copy.Filter.GetCompositeOp() == EEFBCompositeOp::And)
	{
		TArray<FEFBFilter> Merged = Copy.Filter.GetChildren();
		Merged.Add(InFilter);
		Copy.Filter = FEFBFilter::And(MoveTemp(Merged));
	}
	else
	{
		Copy.Filter = FEFBFilter::And({ Copy.Filter, InFilter });
	}
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::WhereField(const FString& FieldPath, EEFBFilterOp Op, const FEFBValue& Value) const
{
	return Where(FEFBFilter::Field(FieldPath, Op, Value));
}

FEFBFirestoreQuery FEFBFirestoreQuery::OrderBy(const FString& FieldPath, EEFBOrderDirection Direction) const
{
	FEFBFirestoreQuery Copy = *this;
	FEFBOrderBy& Entry = Copy.OrderByFields.AddDefaulted_GetRef();
	Entry.FieldPath = FieldPath;
	Entry.Direction = Direction;
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::Limit(int32 InLimit) const
{
	FEFBFirestoreQuery Copy = *this;
	Copy.LimitCount = InLimit;
	Copy.bLimitToLast = false;
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::LimitToLast(int32 InLimit) const
{
	FEFBFirestoreQuery Copy = *this;
	Copy.LimitCount = InLimit;
	Copy.bLimitToLast = true;
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::StartAt(TArray<FEFBValue> Values) const
{
	FEFBFirestoreQuery Copy = *this;
	Copy.bHasStartCursor = true;
	Copy.bStartAtInclusive = true;
	Copy.StartCursorValues = MoveTemp(Values);
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::StartAfter(TArray<FEFBValue> Values) const
{
	FEFBFirestoreQuery Copy = *this;
	Copy.bHasStartCursor = true;
	Copy.bStartAtInclusive = false;
	Copy.StartCursorValues = MoveTemp(Values);
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::EndAt(TArray<FEFBValue> Values) const
{
	FEFBFirestoreQuery Copy = *this;
	Copy.bHasEndCursor = true;
	Copy.bEndAtInclusive = true;
	Copy.EndCursorValues = MoveTemp(Values);
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::EndBefore(TArray<FEFBValue> Values) const
{
	FEFBFirestoreQuery Copy = *this;
	Copy.bHasEndCursor = true;
	Copy.bEndAtInclusive = false;
	Copy.EndCursorValues = MoveTemp(Values);
	return Copy;
}

FEFBFirestoreQuery FEFBFirestoreQuery::Select(TArray<FString> FieldPaths) const
{
	FEFBFirestoreQuery Copy = *this;
	Copy.SelectFields = MoveTemp(FieldPaths);
	return Copy;
}

bool FEFBDatabaseQuery::HasOtherParametersBesidesShallow() const
{
	return OrderBy != EEFBDatabaseOrderBy::None
		|| !OrderByChildPath.IsEmpty()
		|| bHasStartAt
		|| bHasEndAt
		|| bHasEqualTo
		|| LimitToFirst > 0
		|| LimitToLast > 0;
}
