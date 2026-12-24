// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBNativeBackends.h"

#if WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_FIRESTORE

#include "EFBChecks.h"
#include "Native/EFBAppRegistry.h"
#include "Native/EFBFutureBridge.h"
#include "Native/EFBNativeCodecs.h"
#include "Native/EFBThirdPartyIncludes.h"
#include <atomic>
#include <exception>
#include <vector>

namespace
{
	FEFBError CatchSdkException(const std::exception& Ex)
	{
		return FEFBError::InvalidArgument(EEFBService::Firestore,
			FString::Printf(TEXT("Firestore native SDK rejected arguments: %s"), UTF8_TO_TCHAR(Ex.what())));
	}

	/** Parses a Firestore field path (including backtick-escaped segments) into a native FieldPath. */
	firebase::firestore::FieldPath ParseNativeFieldPath(const FString& RawPath)
	{
		if (RawPath == TEXT("__name__"))
		{
			return firebase::firestore::FieldPath::DocumentId();
		}

		std::vector<std::string> Segments;
		int32 Pos = 0;
		const int32 Len = RawPath.Len();
		while (Pos < Len)
		{
			FString Seg;
			if (RawPath[Pos] == TEXT('`'))
			{
				++Pos;
				while (Pos < Len && RawPath[Pos] != TEXT('`'))
				{
					if (RawPath[Pos] == TEXT('\\') && Pos + 1 < Len)
					{
						++Pos;
					}
					Seg.AppendChar(RawPath[Pos++]);
				}
				if (Pos < Len && RawPath[Pos] == TEXT('`'))
				{
					++Pos;
				}
				if (Pos < Len && RawPath[Pos] == TEXT('.'))
				{
					++Pos;
				}
			}
			else
			{
				while (Pos < Len && RawPath[Pos] != TEXT('.'))
				{
					Seg.AppendChar(RawPath[Pos++]);
				}
				if (Pos < Len && RawPath[Pos] == TEXT('.'))
				{
					++Pos;
				}
			}
			Segments.push_back(EFBFutureBridge::ToStdString(Seg));
		}

		if (Segments.empty())
		{
			return firebase::firestore::FieldPath({ EFBFutureBridge::ToStdString(RawPath) });
		}
		return firebase::firestore::FieldPath(Segments);
	}

	bool BuildUpdateMapWithTransforms(
		const TMap<FString, FEFBValue>& Fields,
		const TArray<FEFBFieldTransform>& Transforms,
		firebase::firestore::Firestore* Fs,
		firebase::firestore::MapFieldPathValue& OutMap,
		FEFBError& OutErr)
	{
		for (const auto& Pair : Fields)
		{
			OutMap[ParseNativeFieldPath(Pair.Key)] = EFBNativeCodecs::ValueToFieldValue(Pair.Value, Fs);
		}
		for (const FEFBFieldTransform& Tr : Transforms)
		{
			firebase::firestore::FieldValue Sentinel;
			if (!EFBNativeCodecs::TransformToFieldValue(Tr, Fs, Sentinel, OutErr))
			{
				return false;
			}
			// Overwrite colliding keys so explicit transforms take precedence over base field values.
			OutMap[ParseNativeFieldPath(Tr.FieldPath)] = MoveTemp(Sentinel);
		}
		return true;
	}

	bool HasUnsupportedPrecondition(const FEFBWriteOptions& Options, FEFBError& OutErr)
	{
		if (Options.bHasPreconditionExists || Options.bHasPreconditionUpdateTime)
		{
			OutErr = FEFBError::NotAvailable(EEFBService::Firestore,
				TEXT("Direct document write preconditions (exists/updateTime) are not exposed by the native Firebase C++ SDK; use RunTransaction or the REST back end."));
			return true;
		}
		return false;
	}

	firebase::firestore::Filter ConvertFilter(const FEFBFilter& Filter, firebase::firestore::Firestore* Fs)
	{
		using F = firebase::firestore::Filter;
		if (Filter.IsComposite())
		{
			std::vector<F> Children;
			for (const FEFBFilter& Child : Filter.GetChildren())
			{
				if (Child.IsValid())
				{
					Children.push_back(ConvertFilter(Child, Fs));
				}
			}
			return Filter.GetCompositeOp() == EEFBCompositeOp::Or ? F::Or(Children) : F::And(Children);
		}

		const firebase::firestore::FieldPath Field = ParseNativeFieldPath(Filter.GetFieldPath());
		const FEFBValue Val = Filter.GetFieldValue();
		auto BuildArrayValues = [Fs, &Val]()
		{
			std::vector<firebase::firestore::FieldValue> Out;
			for (const FEFBValue& Elem : Val.AsArray())
			{
				Out.push_back(EFBNativeCodecs::ValueToFieldValue(Elem, Fs));
			}
			return Out;
		};

		switch (Filter.GetFieldOp())
		{
		case EEFBFilterOp::Equal:              return F::EqualTo(Field, EFBNativeCodecs::ValueToFieldValue(Val, Fs));
		case EEFBFilterOp::NotEqual:           return F::NotEqualTo(Field, EFBNativeCodecs::ValueToFieldValue(Val, Fs));
		case EEFBFilterOp::LessThan:           return F::LessThan(Field, EFBNativeCodecs::ValueToFieldValue(Val, Fs));
		case EEFBFilterOp::LessThanOrEqual:    return F::LessThanOrEqualTo(Field, EFBNativeCodecs::ValueToFieldValue(Val, Fs));
		case EEFBFilterOp::GreaterThan:        return F::GreaterThan(Field, EFBNativeCodecs::ValueToFieldValue(Val, Fs));
		case EEFBFilterOp::GreaterThanOrEqual: return F::GreaterThanOrEqualTo(Field, EFBNativeCodecs::ValueToFieldValue(Val, Fs));
		case EEFBFilterOp::ArrayContains:      return F::ArrayContains(Field, EFBNativeCodecs::ValueToFieldValue(Val, Fs));
		case EEFBFilterOp::ArrayContainsAny:   return F::ArrayContainsAny(Field, BuildArrayValues());
		case EEFBFilterOp::In:                 return F::In(Field, BuildArrayValues());
		case EEFBFilterOp::NotIn:              return F::NotIn(Field, BuildArrayValues());
		default:                               return F::EqualTo(Field, firebase::firestore::FieldValue::Null());
		}
	}

	firebase::firestore::Query BuildNativeQuery(firebase::firestore::Firestore* Fs, const FEFBFirestoreQuery& Spec)
	{
		firebase::firestore::Query Q = Spec.bCollectionGroup
			? Fs->CollectionGroup(EFBFutureBridge::ToStdString(Spec.CollectionPath))
			: static_cast<firebase::firestore::Query>(Fs->Collection(EFBFutureBridge::ToStdString(Spec.CollectionPath)));

		if (Spec.Filter.IsValid())
		{
			Q = Q.Where(ConvertFilter(Spec.Filter, Fs));
		}
		for (const FEFBOrderBy& Ord : Spec.OrderByFields)
		{
			const auto Dir = Ord.Direction == EEFBOrderDirection::Descending
				? firebase::firestore::Query::Direction::kDescending
				: firebase::firestore::Query::Direction::kAscending;
			Q = Q.OrderBy(ParseNativeFieldPath(Ord.FieldPath), Dir);
		}
		if (Spec.bHasStartCursor && Spec.StartCursorValues.Num() > 0)
		{
			std::vector<firebase::firestore::FieldValue> Vals;
			for (const FEFBValue& V : Spec.StartCursorValues) Vals.push_back(EFBNativeCodecs::ValueToFieldValue(V, Fs));
			Q = Spec.bStartAtInclusive ? Q.StartAt(Vals) : Q.StartAfter(Vals);
		}
		if (Spec.bHasEndCursor && Spec.EndCursorValues.Num() > 0)
		{
			std::vector<firebase::firestore::FieldValue> Vals;
			for (const FEFBValue& V : Spec.EndCursorValues) Vals.push_back(EFBNativeCodecs::ValueToFieldValue(V, Fs));
			Q = Spec.bEndAtInclusive ? Q.EndAt(Vals) : Q.EndBefore(Vals);
		}
		if (Spec.LimitCount > 0)
		{
			Q = Spec.bLimitToLast ? Q.LimitToLast(Spec.LimitCount) : Q.Limit(Spec.LimitCount);
		}
		return Q;
	}

	firebase::firestore::SetOptions BuildSetOptions(const FEFBWriteOptions& Options)
	{
		if (Options.MergeFields.Num() > 0)
		{
			std::vector<firebase::firestore::FieldPath> Paths;
			Paths.reserve(static_cast<size_t>(Options.MergeFields.Num()));
			for (const FString& F : Options.MergeFields)
			{
				Paths.push_back(ParseNativeFieldPath(F));
			}
			return firebase::firestore::SetOptions::MergeFieldPaths(Paths);
		}
		if (Options.bMerge)
		{
			return firebase::firestore::SetOptions::Merge();
		}
		return firebase::firestore::SetOptions();
	}

	class FEFBNativeFirestoreBackend final : public IEFBFirestoreBackend
	{
	public:
		FEFBNativeFirestoreBackend(FString InAppName, FEFBEmulatorConfig InEmulator, TSharedRef<FEFBServiceCore> InCore)
			: AppName(MoveTemp(InAppName))
			, Emulator(MoveTemp(InEmulator))
			, ServiceCore(MoveTemp(InCore))
		{
		}

		firebase::firestore::Firestore* ResolveDb(const FString& DatabaseId) const
		{
			return FEFBAppRegistry::Get().GetFirestore(AppName, DatabaseId, Emulator);
		}

		virtual FEFBBackendCapabilities GetCapabilities() const override
		{
			FEFBBackendCapabilities Caps;
			Caps.bSupportsListeners = true;
			Caps.bSupportsOfflineCache = true;
			return Caps;
		}

		virtual void GetDocument(const FString& DocumentPath, const FEFBGetOptions& Options, TFunction<void(const FEFBError&, const FEFBDocument&)> OnDone, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable.")), FEFBDocument()); }); return; }

			try
			{
				const EEFBServerTimestampBehavior TsB = Options.ServerTimestampBehavior;
				const firebase::Future<firebase::firestore::DocumentSnapshot> Fut =
					Fs->Document(EFBFutureBridge::ToStdString(DocumentPath)).Get(EFBNativeCodecs::ToNativeSource(Options.Source));
				EFBFutureBridge::Bind<firebase::firestore::DocumentSnapshot, FEFBDocument>(
					Fut, ServiceCore, EEFBService::Firestore, false,
					[TsB](const firebase::firestore::DocumentSnapshot& Snap) { return EFBNativeCodecs::DocumentSnapshotToDocument(Snap, TsB); },
					[OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBDocument& Doc) mutable
					{
						if (Err.IsOk() && !Doc.bExists)
						{
							// Match REST GetDocument parity: missing document reports NotFound (§6.2).
							if (OnDone) OnDone(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::NotFound, TEXT("Document does not exist."), false, 404, TEXT("NOT_FOUND")), Doc);
							return;
						}
						if (OnDone) OnDone(Err, Doc);
					},
					Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBDocument()); });
			}
		}

		virtual void SetDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override
		{
			FEFBError PreErr;
			if (HasUnsupportedPrecondition(Options, PreErr))
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), PreErr]() mutable { if (OnDone) OnDone(PreErr); });
				return;
			}
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }

			try
			{
				const firebase::Future<void> Fut = Fs->Document(EFBFutureBridge::ToStdString(DocumentPath))
					.Set(EFBNativeCodecs::FieldMapToNative(Fields, Fs), BuildSetOptions(Options));
				EFBFutureBridge::BindVoid(Fut, ServiceCore, EEFBService::Firestore, true, MoveTemp(OnDone), Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void UpdateDocument(const FString& DocumentPath, const TMap<FString, FEFBValue>& Fields, const TArray<FEFBFieldTransform>& Transforms, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override
		{
			FEFBError PreErr;
			if (HasUnsupportedPrecondition(Options, PreErr))
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), PreErr]() mutable { if (OnDone) OnDone(PreErr); });
				return;
			}
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }

			try
			{
				firebase::firestore::MapFieldPathValue NativeMap;
				FEFBError TrErr;
				if (!BuildUpdateMapWithTransforms(Fields, Transforms, Fs, NativeMap, TrErr))
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), TrErr]() mutable { if (OnDone) OnDone(TrErr); });
					return;
				}
				const firebase::Future<void> Fut = Fs->Document(EFBFutureBridge::ToStdString(DocumentPath)).Update(NativeMap);
				EFBFutureBridge::BindVoid(Fut, ServiceCore, EEFBService::Firestore, true, MoveTemp(OnDone), Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void AddDocument(const FString& CollectionPath, const TMap<FString, FEFBValue>& Fields, TFunction<void(const FEFBError&, const FString&)> OnDone, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable.")), FString()); }); return; }

			try
			{
				const firebase::Future<firebase::firestore::DocumentReference> Fut =
					Fs->Collection(EFBFutureBridge::ToStdString(CollectionPath)).Add(EFBNativeCodecs::FieldMapToNative(Fields, Fs));
				EFBFutureBridge::Bind<firebase::firestore::DocumentReference, FString>(
					Fut, ServiceCore, EEFBService::Firestore, true,
					[](const firebase::firestore::DocumentReference& Ref) { return EFBFutureBridge::FromStdString(Ref.path()); },
					MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FString()); });
			}
		}

		virtual void DeleteDocument(const FString& DocumentPath, const FEFBWriteOptions& Options, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override
		{
			FEFBError PreErr;
			if (HasUnsupportedPrecondition(Options, PreErr))
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), PreErr]() mutable { if (OnDone) OnDone(PreErr); });
				return;
			}
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }

			try
			{
				EFBFutureBridge::BindVoid(
					Fs->Document(EFBFutureBridge::ToStdString(DocumentPath)).Delete(),
					ServiceCore, EEFBService::Firestore, true, MoveTemp(OnDone), Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void CommitBatch(const FEFBWriteBatch& Batch, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override
		{
			float MaxTimeout = 0.f;
			for (const FEFBWriteOp& Op : Batch.Operations)
			{
				FEFBError PreErr;
				if (HasUnsupportedPrecondition(Op.Options, PreErr))
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), PreErr]() mutable { if (OnDone) OnDone(PreErr); });
					return;
				}
				if (Op.Options.TimeoutSeconds > MaxTimeout) MaxTimeout = Op.Options.TimeoutSeconds;
			}

			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }

			try
			{
				firebase::firestore::WriteBatch NativeBatch = Fs->batch();
				for (const FEFBWriteOp& Op : Batch.Operations)
				{
					firebase::firestore::DocumentReference Ref = Fs->Document(EFBFutureBridge::ToStdString(Op.DocumentPath));
					if (Op.Kind == EEFBWriteOpKind::Delete)
					{
						NativeBatch.Delete(Ref);
						continue;
					}
					if (Op.Kind == EEFBWriteOpKind::Set)
					{
						firebase::firestore::MapFieldValue NativeMap = EFBNativeCodecs::FieldMapToNative(Op.Fields, Fs);
						for (const FEFBFieldTransform& Tr : Op.Transforms)
						{
							firebase::firestore::FieldValue Sentinel;
							FEFBError TrErr;
							if (!EFBNativeCodecs::TransformToFieldValue(Tr, Fs, Sentinel, TrErr))
							{
								ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), TrErr]() mutable { if (OnDone) OnDone(TrErr); });
								return;
							}
							NativeMap[EFBFutureBridge::ToStdString(Tr.FieldPath)] = MoveTemp(Sentinel);
						}
						NativeBatch.Set(Ref, NativeMap, BuildSetOptions(Op.Options));
					}
					else
					{
						firebase::firestore::MapFieldPathValue NativeMap;
						FEFBError TrErr;
						if (!BuildUpdateMapWithTransforms(Op.Fields, Op.Transforms, Fs, NativeMap, TrErr))
						{
							ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), TrErr]() mutable { if (OnDone) OnDone(TrErr); });
							return;
						}
						NativeBatch.Update(Ref, NativeMap);
					}
				}
				EFBFutureBridge::BindVoid(NativeBatch.Commit(), ServiceCore, EEFBService::Firestore, true, MoveTemp(OnDone), MaxTimeout);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void RunQuery(const FEFBFirestoreQuery& Query, const FEFBQueryOptions& Options, TFunction<void(const FEFBError&, const FEFBQueryResult&)> OnDone, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable.")), FEFBQueryResult()); }); return; }

			try
			{
				const EEFBServerTimestampBehavior TsB = Options.ServerTimestampBehavior;
				const firebase::Future<firebase::firestore::QuerySnapshot> Fut =
					BuildNativeQuery(Fs, Query).Get(EFBNativeCodecs::ToNativeSource(Options.Source));
				EFBFutureBridge::Bind<firebase::firestore::QuerySnapshot, FEFBQueryResult>(
					Fut, ServiceCore, EEFBService::Firestore, false,
					[TsB](const firebase::firestore::QuerySnapshot& Snap)
					{
						FEFBQueryResult Out;
						Out.bDone = true;
						for (const firebase::firestore::DocumentSnapshot& DocSnap : Snap.documents())
						{
							Out.Documents.Add(EFBNativeCodecs::DocumentSnapshotToDocument(DocSnap, TsB));
						}
						return Out;
					},
					MoveTemp(OnDone),
					Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBQueryResult()); });
			}
		}

		virtual void RunAggregationQuery(const FEFBFirestoreQuery& Query, const TArray<FEFBAggregationSpec>& Aggregations, TFunction<void(const FEFBError&, const FEFBAggregationResult&)> OnDone, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable.")), FEFBAggregationResult()); }); return; }

			// Native C++ SDK 14.2.0 exposes Count() only (§8.3); Sum/Avg answer NotAvailable.
			if (Aggregations.Num() != 1 || Aggregations[0].Type != EEFBAggregationType::Count)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
				{
					if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore C++ SDK supports single Count aggregations only; use REST for Sum/Avg.")), FEFBAggregationResult());
				});
				return;
			}

			try
			{
				const FString Alias = Aggregations[0].Alias.IsEmpty() ? TEXT("count") : Aggregations[0].Alias;
				const firebase::Future<firebase::firestore::AggregateQuerySnapshot> Fut =
					BuildNativeQuery(Fs, Query).Count().Get(firebase::firestore::AggregateSource::kServer);
				EFBFutureBridge::Bind<firebase::firestore::AggregateQuerySnapshot, FEFBAggregationResult>(
					Fut, ServiceCore, EEFBService::Firestore, false,
					[Alias](const firebase::firestore::AggregateQuerySnapshot& Snap)
					{
						FEFBAggregationResult Res;
						Res.Values.Add(Alias, FEFBValue::MakeInt64(Snap.count()));
						return Res;
					},
					MoveTemp(OnDone),
					60.f);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAggregationResult()); });
			}
		}

		virtual void RunTransaction(
			const TArray<FString>& ReadPaths,
			TFunction<FEFBError(const TMap<FString, FEFBDocument>&, FEFBWriteBatch&)> Mutator,
			TFunction<void(const FEFBError&)> OnDone,
			const FString& DatabaseId,
			const FEFBWriteOptions& Options = FEFBWriteOptions()) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }

			try
			{
				struct FTxSharedErr
				{
					FCriticalSection Mutex;
					FEFBError UserErr;
				};
				auto SharedMutator = MakeShared<TFunction<FEFBError(const TMap<FString, FEFBDocument>&, FEFBWriteBatch&)>, ESPMode::ThreadSafe>(MoveTemp(Mutator));
				auto SharedErr = MakeShared<FTxSharedErr, ESPMode::ThreadSafe>();

				const firebase::Future<void> Fut = Fs->RunTransaction(
					[Fs, ReadPaths, SharedMutator, SharedErr](firebase::firestore::Transaction& Tx, std::string& ErrorMsg) -> firebase::firestore::Error
					{
						{
							FScopeLock Lock(&SharedErr->Mutex);
							SharedErr->UserErr = FEFBError::Ok(EEFBService::Firestore);
						}

						try
						{
							TMap<FString, FEFBDocument> Reads;
							for (const FString& Path : ReadPaths)
							{
								firebase::firestore::Error GetErr = firebase::firestore::Error::kErrorOk;
								std::string GetErrMsg;
								const firebase::firestore::DocumentSnapshot Snap = Tx.Get(Fs->Document(EFBFutureBridge::ToStdString(Path)), &GetErr, &GetErrMsg);
								if (GetErr != firebase::firestore::Error::kErrorOk)
								{
									ErrorMsg = GetErrMsg;
									return GetErr;
								}
								Reads.Add(Path, EFBNativeCodecs::DocumentSnapshotToDocument(Snap, EEFBServerTimestampBehavior::Estimate));
							}

							FEFBWriteBatch OutWrites;
							const FEFBError MutErr = (*SharedMutator)(Reads, OutWrites);
							if (!MutErr.IsOk())
							{
								{
									FScopeLock Lock(&SharedErr->Mutex);
									SharedErr->UserErr = MutErr;
								}
								ErrorMsg = EFBFutureBridge::ToStdString(MutErr.Result.Message);
								// Return kErrorFailedPrecondition (non-retriable by Firestore SDK) so user abort does NOT retry 5x!
								return firebase::firestore::Error::kErrorFailedPrecondition;
							}

							if (!OutWrites.IsEmpty())
							{
								const FEFBError BatchErr = EFBChecks::ValidateFirestoreBatch(OutWrites);
								if (!BatchErr.IsOk())
								{
									{
										FScopeLock Lock(&SharedErr->Mutex);
										SharedErr->UserErr = BatchErr;
									}
									ErrorMsg = EFBFutureBridge::ToStdString(BatchErr.Result.Message);
									return firebase::firestore::Error::kErrorInvalidArgument;
								}
							}

							for (const FEFBWriteOp& Op : OutWrites.Operations)
							{
								firebase::firestore::DocumentReference Ref = Fs->Document(EFBFutureBridge::ToStdString(Op.DocumentPath));
								if (Op.Kind == EEFBWriteOpKind::Delete)
								{
									Tx.Delete(Ref);
									continue;
								}
								if (Op.Kind == EEFBWriteOpKind::Set)
								{
									firebase::firestore::MapFieldValue NativeMap = EFBNativeCodecs::FieldMapToNative(Op.Fields, Fs);
									for (const FEFBFieldTransform& Tr : Op.Transforms)
									{
										firebase::firestore::FieldValue Sentinel;
										FEFBError TrErr;
										if (!EFBNativeCodecs::TransformToFieldValue(Tr, Fs, Sentinel, TrErr))
										{
											FScopeLock Lock(&SharedErr->Mutex);
											SharedErr->UserErr = TrErr;
											return firebase::firestore::Error::kErrorInvalidArgument;
										}
										NativeMap[EFBFutureBridge::ToStdString(Tr.FieldPath)] = MoveTemp(Sentinel);
									}
									Tx.Set(Ref, NativeMap, BuildSetOptions(Op.Options));
								}
								else
								{
									firebase::firestore::MapFieldPathValue NativeMap;
									FEFBError TrErr;
									if (!BuildUpdateMapWithTransforms(Op.Fields, Op.Transforms, Fs, NativeMap, TrErr))
									{
										FScopeLock Lock(&SharedErr->Mutex);
										SharedErr->UserErr = TrErr;
										return firebase::firestore::Error::kErrorInvalidArgument;
									}
									Tx.Update(Ref, NativeMap);
								}
							}
							return firebase::firestore::Error::kErrorOk;
						}
						catch (const std::exception& Ex)
						{
							const FEFBError ExErr = CatchSdkException(Ex);
							{
								FScopeLock Lock(&SharedErr->Mutex);
								SharedErr->UserErr = ExErr;
							}
							ErrorMsg = Ex.what();
							return firebase::firestore::Error::kErrorInvalidArgument;
						}
					});

				EFBFutureBridge::BindVoid(Fut, ServiceCore, EEFBService::Firestore, true,
					[SharedErr, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
					{
						FEFBError Captured;
						{
							FScopeLock Lock(&SharedErr->Mutex);
							Captured = SharedErr->UserErr;
						}
						if (!Captured.IsOk())
						{
							if (OnDone) OnDone(Captured);
							return;
						}
						if (OnDone) OnDone(Err);
					},
					Options.TimeoutSeconds);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual FEFBListenerHandle ListenToDocument(const FString& DocumentPath, const FEFBListenOptions& Options, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs)
			{
				ServiceCore->DeferToNextTick([OnSnapshot = MoveTemp(OnSnapshot)]() mutable
				{
					if (OnSnapshot) OnSnapshot(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable.")), FEFBSnapshot());
				});
				return FEFBListenerHandle();
			}

			try
			{
				TSharedRef<std::atomic<bool>> HandleFlag = MakeShared<std::atomic<bool>>(true);
				const TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime = ServiceCore->GetLifetime();
				TWeakPtr<FEFBServiceCore> WeakCore = ServiceCore;
				auto SharedCb = MakeShared<TFunction<void(const FEFBError&, const FEFBSnapshot&)>>(MoveTemp(OnSnapshot));
				auto RegBox = MakeShared<TSharedPtr<firebase::firestore::ListenerRegistration>>();
				const EEFBServerTimestampBehavior TsB = Options.ServerTimestampBehavior;
				const auto MetaChanges = Options.bIncludeMetadataChanges
					? firebase::firestore::MetadataChanges::kInclude
					: firebase::firestore::MetadataChanges::kExclude;

				*RegBox = MakeShared<firebase::firestore::ListenerRegistration>(
					Fs->Document(EFBFutureBridge::ToStdString(DocumentPath)).AddSnapshotListener(
						MetaChanges,
						[HandleFlag, Lifetime, WeakCore, SharedCb, RegBox, TsB](const firebase::firestore::DocumentSnapshot& Snap, firebase::firestore::Error Err, const std::string& ErrMsg)
						{
							if (!HandleFlag->load(std::memory_order_acquire) || !Lifetime->IsAlive()) return;
							FEFBError OutErr = Err == firebase::firestore::Error::kErrorOk
								? FEFBError::Ok(EEFBService::Firestore)
								: EFBErrorMapper::FromNativeCode(EEFBService::Firestore, static_cast<int32>(Err), EFBFutureBridge::FromStdString(ErrMsg), false);
							FEFBSnapshot OutSnap;
							if (OutErr.IsOk())
							{
								OutSnap.bFromCache = Snap.metadata().is_from_cache();
								OutSnap.bHasPendingWrites = Snap.metadata().has_pending_writes();
								OutSnap.Documents.Add(EFBNativeCodecs::DocumentSnapshotToDocument(Snap, TsB));
							}
							if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
							{
								Core->PostToGameThread([HandleFlag, SharedCb, RegBox, OutErr, OutSnap = MoveTemp(OutSnap)]() mutable
								{
									if (!HandleFlag->load(std::memory_order_acquire)) return;
									if (!OutErr.IsOk())
									{
										HandleFlag->store(false, std::memory_order_release);
										if (RegBox->IsValid())
										{
											(*RegBox)->Remove();
											RegBox->Reset();
										}
									}
									if (*SharedCb) (*SharedCb)(OutErr, OutSnap);
								});
							}
						}));

				return FEFBListenerHandle([HandleFlag, RegBox]()
				{
					HandleFlag->store(false, std::memory_order_release);
					if (RegBox->IsValid())
					{
						(*RegBox)->Remove();
						RegBox->Reset();
					}
				}, HandleFlag);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnSnapshot = MoveTemp(OnSnapshot), Err]() mutable { if (OnSnapshot) OnSnapshot(Err, FEFBSnapshot()); });
				return FEFBListenerHandle();
			}
		}

		virtual FEFBListenerHandle ListenToQuery(const FEFBFirestoreQuery& Query, const FEFBListenOptions& Options, TFunction<void(const FEFBError&, const FEFBSnapshot&)> OnSnapshot, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs)
			{
				ServiceCore->DeferToNextTick([OnSnapshot = MoveTemp(OnSnapshot)]() mutable
				{
					if (OnSnapshot) OnSnapshot(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable.")), FEFBSnapshot());
				});
				return FEFBListenerHandle();
			}

			try
			{
				TSharedRef<std::atomic<bool>> HandleFlag = MakeShared<std::atomic<bool>>(true);
				const TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime = ServiceCore->GetLifetime();
				TWeakPtr<FEFBServiceCore> WeakCore = ServiceCore;
				auto SharedCb = MakeShared<TFunction<void(const FEFBError&, const FEFBSnapshot&)>>(MoveTemp(OnSnapshot));
				auto RegBox = MakeShared<TSharedPtr<firebase::firestore::ListenerRegistration>>();
				const EEFBServerTimestampBehavior TsB = Options.ServerTimestampBehavior;
				const auto MetaChanges = Options.bIncludeMetadataChanges
					? firebase::firestore::MetadataChanges::kInclude
					: firebase::firestore::MetadataChanges::kExclude;

				*RegBox = MakeShared<firebase::firestore::ListenerRegistration>(
					BuildNativeQuery(Fs, Query).AddSnapshotListener(
						MetaChanges,
						[HandleFlag, Lifetime, WeakCore, SharedCb, RegBox, TsB, MetaChanges](const firebase::firestore::QuerySnapshot& Snap, firebase::firestore::Error Err, const std::string& ErrMsg)
						{
							if (!HandleFlag->load(std::memory_order_acquire) || !Lifetime->IsAlive()) return;
							FEFBError OutErr = Err == firebase::firestore::Error::kErrorOk
								? FEFBError::Ok(EEFBService::Firestore)
								: EFBErrorMapper::FromNativeCode(EEFBService::Firestore, static_cast<int32>(Err), EFBFutureBridge::FromStdString(ErrMsg), false);
							FEFBSnapshot OutSnap;
							if (OutErr.IsOk())
							{
								OutSnap.bFromCache = Snap.metadata().is_from_cache();
								OutSnap.bHasPendingWrites = Snap.metadata().has_pending_writes();
								for (const firebase::firestore::DocumentSnapshot& D : Snap.documents())
								{
									OutSnap.Documents.Add(EFBNativeCodecs::DocumentSnapshotToDocument(D, TsB));
								}
								for (const firebase::firestore::DocumentChange& Ch : Snap.DocumentChanges(MetaChanges))
								{
									FEFBDocumentChange OutCh;
									switch (Ch.type())
									{
									case firebase::firestore::DocumentChange::Type::kAdded:    OutCh.Type = EEFBDocumentChangeType::Added; break;
									case firebase::firestore::DocumentChange::Type::kModified: OutCh.Type = EEFBDocumentChangeType::Modified; break;
									case firebase::firestore::DocumentChange::Type::kRemoved:  OutCh.Type = EEFBDocumentChangeType::Removed; break;
									}
									OutCh.OldIndex = Ch.old_index() == firebase::firestore::DocumentChange::npos ? INDEX_NONE : static_cast<int32>(Ch.old_index());
									OutCh.NewIndex = Ch.new_index() == firebase::firestore::DocumentChange::npos ? INDEX_NONE : static_cast<int32>(Ch.new_index());
									OutCh.Document = EFBNativeCodecs::DocumentSnapshotToDocument(Ch.document(), TsB);
									OutSnap.Changes.Add(MoveTemp(OutCh));
								}
							}
							if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
							{
								Core->PostToGameThread([HandleFlag, SharedCb, RegBox, OutErr, OutSnap = MoveTemp(OutSnap)]() mutable
								{
									if (!HandleFlag->load(std::memory_order_acquire)) return;
									if (!OutErr.IsOk())
									{
										HandleFlag->store(false, std::memory_order_release);
										if (RegBox->IsValid())
										{
											(*RegBox)->Remove();
											RegBox->Reset();
										}
									}
									if (*SharedCb) (*SharedCb)(OutErr, OutSnap);
								});
							}
						}));

				return FEFBListenerHandle([HandleFlag, RegBox]()
				{
					HandleFlag->store(false, std::memory_order_release);
					if (RegBox->IsValid())
					{
						(*RegBox)->Remove();
						RegBox->Reset();
					}
				}, HandleFlag);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnSnapshot = MoveTemp(OnSnapshot), Err]() mutable { if (OnSnapshot) OnSnapshot(Err, FEFBSnapshot()); });
				return FEFBListenerHandle();
			}
		}

		virtual void SetNetworkEnabled(bool bEnabled, TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }
			try
			{
				EFBFutureBridge::BindVoid(bEnabled ? Fs->EnableNetwork() : Fs->DisableNetwork(), ServiceCore, EEFBService::Firestore, false, MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void WaitForPendingWrites(TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override
		{
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }
			try
			{
				EFBFutureBridge::BindVoid(Fs->WaitForPendingWrites(), ServiceCore, EEFBService::Firestore, false, MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void ClearPersistence(TFunction<void(const FEFBError&)> OnDone, const FString& DatabaseId) override
		{
			// Firestore C++ SDK requires Terminate() BEFORE ClearPersistence(), then recreating a fresh instance (§8.3).
			firebase::firestore::Firestore* Fs = ResolveDb(DatabaseId);
			if (!Fs) { ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Firestore, TEXT("Native Firestore unavailable."))); }); return; }

			firebase::firestore::Firestore* Detached = FEFBAppRegistry::Get().DetachFirestoreForClearPersistence(AppName, DatabaseId);
			if (!Detached) Detached = Fs;

			try
			{
				TSharedRef<FEFBServiceCore> Core = ServiceCore;
				EFBFutureBridge::BindVoid(Detached->Terminate(), Core, EEFBService::Firestore, false,
					[Detached, Core, OnDone = MoveTemp(OnDone)](const FEFBError& TermErr) mutable
					{
						if (!TermErr.IsOk())
						{
							if (OnDone) OnDone(TermErr);
							return;
						}
						try
						{
							EFBFutureBridge::BindVoid(Detached->ClearPersistence(), Core, EEFBService::Firestore, false,
								[Detached, OnDone = MoveTemp(OnDone)](const FEFBError& ClearErr) mutable
								{
									delete Detached;
									if (OnDone) OnDone(ClearErr);
								});
						}
						catch (const std::exception& Ex)
						{
							delete Detached;
							if (OnDone) OnDone(CatchSdkException(Ex));
						}
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

	private:
		FString AppName;
		FEFBEmulatorConfig Emulator;
		TSharedRef<FEFBServiceCore> ServiceCore;
	};
}

TSharedPtr<IEFBFirestoreBackend> EFBNativeBackends::CreateFirestoreBackend(const FString& AppName, const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServiceCore>& ServiceCore)
{
	return MakeShared<FEFBNativeFirestoreBackend>(AppName, Emulator, ServiceCore);
}

#else

TSharedPtr<IEFBFirestoreBackend> EFBNativeBackends::CreateFirestoreBackend(const FString&, const FEFBEmulatorConfig&, const TSharedRef<FEFBServiceCore>&)
{
	return nullptr;
}

#endif
