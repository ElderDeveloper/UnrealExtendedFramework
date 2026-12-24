// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Rest/EFBRestDatabaseBackend.h"

#include "Dom/JsonObject.h"
#include "EFBCodecs.h"
#include "EFBRestEndpoints.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace EFBRestDbPrivate
{
	void DeferCallback(TFunction<void()> Fn)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Fn = MoveTemp(Fn)](float) mutable
		{
			if (Fn) Fn();
			return false;
		}), 0.f);
	}

	FString LeafKeyFromPath(const FString& Path)
	{
		FString Clean = Path;
		while (Clean.EndsWith(TEXT("/"))) Clean.LeftChopInline(1);
		int32 LastSlash = INDEX_NONE;
		return Clean.FindLastChar(TEXT('/'), LastSlash) ? Clean.Mid(LastSlash + 1) : Clean;
	}

	bool ValueContainsIncrementSentinel(const FEFBValue& V)
	{
		if (V.IsMap())
		{
			const TMap<FString, FEFBValue>& Map = V.AsMap();
			if (const FEFBValue* Sv = Map.Find(TEXT(".sv")))
			{
				if (Sv->IsMap() && Sv->AsMap().Contains(TEXT("increment")))
				{
					return true;
				}
			}
			for (const TPair<FString, FEFBValue>& Pair : Map)
			{
				if (ValueContainsIncrementSentinel(Pair.Value))
				{
					return true;
				}
			}
		}
		else if (V.IsArray())
		{
			for (const FEFBValue& Elem : V.AsArray())
			{
				if (ValueContainsIncrementSentinel(Elem))
				{
					return true;
				}
			}
		}
		return false;
	}

	bool TryGetNestedChild(const FEFBValue& Root, const FString& ChildPath, FEFBValue& OutVal)
	{
		if (!ChildPath.Contains(TEXT("/")))
		{
			return Root.TryGetField(ChildPath, OutVal);
		}
		TArray<FString> Segments;
		ChildPath.ParseIntoArray(Segments, TEXT("/"), true);
		FEFBValue Cur = Root;
		for (const FString& Seg : Segments)
		{
			FEFBValue Next;
			if (!Cur.TryGetField(Seg, Next))
			{
				OutVal = FEFBValue::MakeNull();
				return false;
			}
			Cur = MoveTemp(Next);
		}
		OutVal = MoveTemp(Cur);
		return true;
	}

	void SortKeys(const FEFBDatabaseQuery& QuerySpec, const TMap<FString, FEFBValue>& Map, TArray<FString>& OutKeys)
	{
		Map.GetKeys(OutKeys);
		if (OutKeys.Num() <= 1) return;

		auto CompareValues = [](const FEFBValue& A, const FEFBValue& B) -> int32
		{
			auto Rank = [](const FEFBValue& V) -> int32
			{
				switch (V.GetType())
				{
				case EEFBValueType::Null: return 0;
				case EEFBValueType::Bool: return 1;
				case EEFBValueType::Integer:
				case EEFBValueType::Double: return 2;
				case EEFBValueType::String: return 3;
				default: return 4;
				}
			};
			const int32 RA = Rank(A), RB = Rank(B);
			if (RA != RB) return RA < RB ? -1 : 1;
			if (RA == 1) return (A.AsBool() == B.AsBool()) ? 0 : (A.AsBool() ? 1 : -1);
			if (RA == 2) return (A.AsDouble() < B.AsDouble()) ? -1 : ((A.AsDouble() > B.AsDouble()) ? 1 : 0);
			if (RA == 3) return A.AsString().Compare(B.AsString(), ESearchCase::CaseSensitive);
			return 0;
		};

		OutKeys.Sort([&](const FString& A, const FString& B)
		{
			const FEFBValue VA = Map.FindRef(A);
			const FEFBValue VB = Map.FindRef(B);
			if (QuerySpec.OrderBy == EEFBDatabaseOrderBy::Value)
			{
				const int32 C = CompareValues(VA, VB);
				if (C != 0) return C < 0;
			}
			else if (QuerySpec.OrderBy == EEFBDatabaseOrderBy::Priority)
			{
				FEFBValue PA, PB;
				VA.TryGetField(TEXT(".priority"), PA);
				VB.TryGetField(TEXT(".priority"), PB);
				const int32 C = CompareValues(PA, PB);
				if (C != 0) return C < 0;
			}
			else if (QuerySpec.OrderBy == EEFBDatabaseOrderBy::Child && !QuerySpec.OrderByChildPath.IsEmpty())
			{
				FEFBValue CA, CB;
				TryGetNestedChild(VA, QuerySpec.OrderByChildPath, CA);
				TryGetNestedChild(VB, QuerySpec.OrderByChildPath, CB);
				const int32 C = CompareValues(CA, CB);
				if (C != 0) return C < 0;
			}
			return A.Compare(B, ESearchCase::CaseSensitive) < 0;
		});
	}

	FEFBDatabaseSnapshot BuildSnapshot(const FString& Path, const FEFBValue& Value, const FString& ETag = FString(), const FEFBDatabaseQuery* QueryOpt = nullptr)
	{
		FEFBDatabaseSnapshot Snap;
		Snap.Path = Path;
		Snap.Key = LeafKeyFromPath(Path);
		Snap.Value = Value;
		Snap.bExists = !Value.IsNull();
		Snap.ETag = ETag;
		if (Value.IsMap())
		{
			if (QueryOpt)
			{
				SortKeys(*QueryOpt, Value.AsMap(), Snap.OrderedChildKeys);
			}
			else
			{
				Value.AsMap().GetKeys(Snap.OrderedChildKeys);
				Snap.OrderedChildKeys.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
			}
		}
		return Snap;
	}
}

FEFBRestDatabaseBackend::FEFBRestDatabaseBackend(
	FString InDatabaseUrl,
	TSharedRef<FEFBRestClient> InRestClient,
	TSharedRef<IEFBClock> InClock,
	int32 InMaxRestListenersPerHost,
	float InKeepAliveTimeoutSeconds)
	: DatabaseUrl(MoveTemp(InDatabaseUrl))
	, RestClient(MoveTemp(InRestClient))
	, Clock(MoveTemp(InClock))
	, MaxRestListenersPerHost(FMath::Clamp(InMaxRestListenersPerHost, 1, 14))
	, KeepAliveTimeoutSeconds(FMath::Max(5.f, InKeepAliveTimeoutSeconds))
{
}

FEFBRestDatabaseBackend::~FEFBRestDatabaseBackend()
{
	RemoveAllListeners(/*bNotifyCancelled=*/false);
}

FEFBBackendCapabilities FEFBRestDatabaseBackend::GetCapabilities() const
{
	FEFBBackendCapabilities Caps;
	Caps.bSupportsListeners = true; // Server-Sent Events on Foundation 1.4!
	Caps.bSupportsOfflineCache = false;
	Caps.bSupportsOnDisconnect = false;
	return Caps;
}

void FEFBRestDatabaseBackend::GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone, bool bShallow)
{
	FEFBDatabaseQuery Q;
	Q.bShallow = bShallow;
	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::BuildDatabaseQueryUrl(DatabaseUrl, Path, Q);

	RestClient->Send(Req, [Path, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBDatabaseSnapshot());
			return;
		}
		FEFBValue Val;
		if (!EFBCodecs::DatabaseJsonStringToValue(Resp.Body, Val))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Database, EFBResultCodes::Internal, TEXT("Failed to parse Realtime Database JSON response.")), FEFBDatabaseSnapshot());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Database), EFBRestDbPrivate::BuildSnapshot(Path, Val, Resp.GetHeader(TEXT("ETag"))));
	});
}

void FEFBRestDatabaseBackend::Query(const FString& Path, const FEFBDatabaseQuery& QuerySpec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.RetryKind = EEFBRetryKind::SafeRead;
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::BuildDatabaseQueryUrl(DatabaseUrl, Path, QuerySpec);

	RestClient->Send(Req, [Path, QuerySpec, OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (!Resp.IsOk())
		{
			if (OnDone) OnDone(Resp.Error, FEFBDatabaseSnapshot());
			return;
		}
		FEFBValue Val;
		if (!EFBCodecs::DatabaseJsonStringToValue(Resp.Body, Val))
		{
			if (OnDone) OnDone(FEFBError::Make(EEFBService::Database, EFBResultCodes::Internal, TEXT("Failed to parse Realtime Database query JSON response.")), FEFBDatabaseSnapshot());
			return;
		}
		if (OnDone) OnDone(FEFBError::Ok(EEFBService::Database), EFBRestDbPrivate::BuildSnapshot(Path, Val, FString(), &QuerySpec));
	});
}

void FEFBRestDatabaseBackend::SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsWrite = true;
	Req.bExpectJson = false;
	Req.WriteOrderKey = TEXT("rtdb:") + Path;
	Req.RetryKind = EFBRestDbPrivate::ValueContainsIncrementSentinel(Value)
		? EEFBRetryKind::NonIdempotentWrite
		: EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Put;
	Req.Http.Url = EFBRestEndpoints::DatabaseUrl(DatabaseUrl, Path);
	Req.Http.QueryParameters.Add(TEXT("print"), TEXT("silent"));
	Req.Http.Body = EFBCodecs::ValueToDatabaseJsonString(Value);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestDatabaseBackend::UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnDone)
{
	const FEFBValue MapVal = FEFBValue::MakeMap(Updates);
	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsWrite = true;
	Req.bExpectJson = false;
	Req.WriteOrderKey = TEXT("rtdb:") + Path;
	Req.RetryKind = EFBRestDbPrivate::ValueContainsIncrementSentinel(MapVal)
		? EEFBRetryKind::NonIdempotentWrite
		: EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Patch;
	Req.Http.Url = EFBRestEndpoints::DatabaseUrl(DatabaseUrl, Path);
	Req.Http.QueryParameters.Add(TEXT("print"), TEXT("silent"));
	Req.Http.Body = EFBCodecs::ValueToDatabaseJsonString(MapVal);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestDatabaseBackend::PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString& GeneratedKey)> OnDone)
{
	const FDateTime Utc = Clock->NowUtc();
	const int64 NowMs = Utc.ToUnixTimestamp() * 1000LL + Utc.GetMillisecond();
	const FString PushKey = EFBRestEndpoints::GenerateDatabasePushId(NowMs);
	const FString ChildPath = Path.IsEmpty() ? PushKey : (Path + TEXT("/") + PushKey);

	SetValue(ChildPath, Value, [PushKey, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
	{
		if (OnDone) OnDone(Err, Err.IsOk() ? PushKey : FString());
	});
}

void FEFBRestDatabaseBackend::RemoveValue(const FString& Path, TFunction<void(const FEFBError&)> OnDone)
{
	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bIsWrite = true;
	Req.bExpectJson = false;
	Req.WriteOrderKey = TEXT("rtdb:") + Path;
	Req.RetryKind = EEFBRetryKind::IdempotentWrite;
	Req.Http.Verb = EEFHttpVerb::Delete;
	Req.Http.Url = EFBRestEndpoints::DatabaseUrl(DatabaseUrl, Path);

	RestClient->Send(Req, [OnDone = MoveTemp(OnDone)](const FEFBRestResponse& Resp) mutable
	{
		if (OnDone) OnDone(Resp.Error);
	});
}

void FEFBRestDatabaseBackend::SetPriority(const FString& Path, const FEFBValue& Priority, TFunction<void(const FEFBError&)> OnDone)
{
	const FString PriorityPath = Path.IsEmpty() ? TEXT(".priority") : (Path + TEXT("/.priority"));
	SetValue(PriorityPath, Priority, MoveTemp(OnDone));
}

void FEFBRestDatabaseBackend::RunTransaction(const FString& Path, TFunction<bool(const FEFBValue& Current, FEFBValue& OutNext)> Mutator, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone)
{
	// ETag compare-and-set loop (at most 5 attempts, reusing 412 value + ETag without extra read, §8.4, §11.7)
	struct FEtagRunner : public TSharedFromThis<FEtagRunner>
	{
		TWeakPtr<FEFBRestDatabaseBackend> WeakBackend;
		FString Path;
		TFunction<bool(const FEFBValue&, FEFBValue&)> Mutator;
		TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone;
		int32 AttemptsLeft = 5;

		void Begin()
		{
			TSharedPtr<FEFBRestDatabaseBackend> BE = WeakBackend.Pin();
			if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), FEFBDatabaseSnapshot()); return; }

			FEFBRestRequest ReadReq;
			ReadReq.Service = EEFBService::Database;
			ReadReq.RetryKind = EEFBRetryKind::SafeRead;
			ReadReq.Http.Verb = EEFHttpVerb::Get;
			ReadReq.Http.Url = EFBRestEndpoints::DatabaseUrl(BE->DatabaseUrl, Path);
			ReadReq.Http.Headers.Add(TEXT("X-Firebase-ETag"), TEXT("true"));

			TSharedRef<FEtagRunner> Self = AsShared();
			BE->RestClient->Send(ReadReq, [Self](const FEFBRestResponse& Resp)
			{
				if (!Resp.IsOk())
				{
					if (Self->OnDone) Self->OnDone(Resp.Error, FEFBDatabaseSnapshot());
					return;
				}
				FEFBValue Current;
				if (!EFBCodecs::DatabaseJsonStringToValue(Resp.Body, Current))
				{
					if (Self->OnDone) Self->OnDone(FEFBError::Make(EEFBService::Database, EFBResultCodes::Internal, TEXT("Failed to parse Realtime Database transaction value JSON.")), FEFBDatabaseSnapshot());
					return;
				}
				FString ETag = Resp.GetHeader(TEXT("ETag"));
				if (ETag.IsEmpty()) ETag = TEXT("null_etag");
				Self->TryWrite(Current, ETag);
			});
		}

		void TryWrite(const FEFBValue& Current, const FString& ETag)
		{
			TSharedPtr<FEFBRestDatabaseBackend> BE = WeakBackend.Pin();
			if (!BE.IsValid()) { if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), FEFBDatabaseSnapshot()); return; }

			FEFBValue NextValue = Current;
			if (!Mutator(Current, NextValue))
			{
				if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), EFBRestDbPrivate::BuildSnapshot(Path, Current, ETag));
				return;
			}

			FEFBRestRequest WriteReq;
			WriteReq.Service = EEFBService::Database;
			WriteReq.bIsWrite = true;
			WriteReq.RetryKind = EEFBRetryKind::NonIdempotentWrite;
			WriteReq.Http.Verb = EEFHttpVerb::Put;
			WriteReq.Http.Url = EFBRestEndpoints::DatabaseUrl(BE->DatabaseUrl, Path);
			WriteReq.Http.Headers.Add(TEXT("if-match"), ETag);
			WriteReq.Http.Body = EFBCodecs::ValueToDatabaseJsonString(NextValue);

			TSharedRef<FEtagRunner> Self = AsShared();
			BE->RestClient->Send(WriteReq, [Self, NextValue](const FEFBRestResponse& Resp)
			{
				if (Resp.IsOk())
				{
					const FString NewETag = Resp.GetHeader(TEXT("ETag"));
					if (Self->OnDone) Self->OnDone(FEFBError::Ok(EEFBService::Database), EFBRestDbPrivate::BuildSnapshot(Self->Path, NextValue, NewETag));
					return;
				}

				// 412 Precondition Failed carries the current value and ETag directly in the reply (§8.4)
				if (Resp.StatusCode == 412 && --Self->AttemptsLeft > 0)
				{
					FEFBValue ServerVal;
					if (!EFBCodecs::DatabaseJsonStringToValue(Resp.Body, ServerVal))
					{
						if (Self->OnDone) Self->OnDone(FEFBError::Make(EEFBService::Database, EFBResultCodes::Internal, TEXT("Failed to parse Realtime Database 412 transaction value JSON.")), FEFBDatabaseSnapshot());
						return;
					}
					FString ServerETag = Resp.GetHeader(TEXT("ETag"));
					if (ServerETag.IsEmpty()) ServerETag = TEXT("null_etag");
					Self->TryWrite(ServerVal, ServerETag);
					return;
				}

				FEFBError FinalErr = Resp.Error;
				if (Resp.StatusCode == 412)
				{
					FinalErr = FEFBError::Make(EEFBService::Database, EFBResultCodes::Aborted,
						TEXT("Realtime Database ETag transaction aborted after maximum retries."), true, 412, TEXT("ABORTED"), TEXT("ETAG_CONFLICT"));
				}
				if (Self->OnDone) Self->OnDone(FinalErr, FEFBDatabaseSnapshot());
			});
		}
	};

	TSharedRef<FEtagRunner> Runner = MakeShared<FEtagRunner>();
	Runner->WeakBackend = AsWeak();
	Runner->Path = Path;
	Runner->Mutator = MoveTemp(Mutator);
	Runner->OnDone = MoveTemp(OnDone);
	Runner->Begin();
}

// ─── Server-Sent Events (SSE) Streaming Listeners (§7.3, §11.6) ────────────────

FEFBValue FEFBRestDatabaseBackend::ApplySubpathUpdate(const FEFBValue& Root, const FString& SubPath, const FEFBValue& NewValue, bool bMergePatch)
{
	FString Clean = SubPath;
	while (Clean.StartsWith(TEXT("/"))) Clean.RightChopInline(1);
	while (Clean.EndsWith(TEXT("/"))) Clean.LeftChopInline(1);

	if (Clean.IsEmpty())
	{
		if (bMergePatch && NewValue.IsMap())
		{
			FEFBValue Acc = Root;
			for (const TPair<FString, FEFBValue>& Pair : NewValue.AsMap())
			{
				Acc = ApplySubpathUpdate(Acc, Pair.Key, Pair.Value, /*bMergePatch=*/false);
			}
			return Acc;
		}
		return NewValue;
	}

	TArray<FString> Segments;
	Clean.ParseIntoArray(Segments, TEXT("/"), true);

	TFunction<FEFBValue(const FEFBValue&, int32)> Recurse = [&](const FEFBValue& Node, int32 Depth) -> FEFBValue
	{
		TMap<FString, FEFBValue> Map = Node.IsMap() ? Node.AsMap() : TMap<FString, FEFBValue>();
		const FString& Key = Segments[Depth];
		if (Depth == Segments.Num() - 1)
		{
			if (bMergePatch && NewValue.IsMap())
			{
				FEFBValue Existing = Map.FindRef(Key);
				for (const TPair<FString, FEFBValue>& P : NewValue.AsMap())
				{
					Existing = ApplySubpathUpdate(Existing, P.Key, P.Value, /*bMergePatch=*/false);
				}
				if (Existing.IsNull()) Map.Remove(Key);
				else Map.Add(Key, MoveTemp(Existing));
			}
			else if (NewValue.IsNull())
			{
				Map.Remove(Key);
			}
			else
			{
				Map.Add(Key, NewValue);
			}
			return Map.Num() == 0 ? FEFBValue::MakeNull() : FEFBValue::MakeMap(MoveTemp(Map));
		}

		const FEFBValue Child = Map.FindRef(Key);
		FEFBValue UpdatedChild = Recurse(Child, Depth + 1);
		if (UpdatedChild.IsNull())
		{
			Map.Remove(Key);
		}
		else
		{
			Map.Add(Key, MoveTemp(UpdatedChild));
		}
		return Map.Num() == 0 ? FEFBValue::MakeNull() : FEFBValue::MakeMap(MoveTemp(Map));
	};

	return Recurse(Root, 0);
}

FEFBListenerHandle FEFBRestDatabaseBackend::ListenToPath(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnSnapshot)
{
	if (ActiveStreams.Num() >= MaxRestListenersPerHost)
	{
		EFBRestDbPrivate::DeferCallback([OnSnapshot = MoveTemp(OnSnapshot)]() mutable
		{
			if (OnSnapshot)
			{
				OnSnapshot(FEFBError::Make(EEFBService::Database, EFBResultCodes::ResourceExhausted,
					TEXT("Maximum concurrent REST Realtime Database listeners reached (MaxRestListenersPerHost)."), false, 0, TEXT("RESOURCE_EXHAUSTED")),
					FEFBDatabaseSnapshot());
			}
		});
		return FEFBListenerHandle();
	}

	const TSharedRef<FSseListener> Stream = MakeShared<FSseListener>();
	Stream->Id = ++NextStreamId;
	Stream->Path = Path;
	Stream->OnSnapshot = MoveTemp(OnSnapshot);
	Stream->LastActivityMonotonic = Clock->NowMonotonicSeconds();
	ActiveStreams.Add(Stream->Id, Stream);

	// Keep-alive watchdog (§11.6): silent dead connection triggers reconnect
	TWeakPtr<FEFBRestDatabaseBackend> WeakSelf = AsWeak();
	TWeakPtr<FSseListener> WeakStream = Stream;
	Stream->WatchdogTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf, WeakStream](float)
	{
		TSharedPtr<FEFBRestDatabaseBackend> Self = WeakSelf.Pin();
		TSharedPtr<FSseListener> S = WeakStream.Pin();
		if (!Self.IsValid() || !S.IsValid() || S->bRemoved || S->bEndedWithError)
		{
			return false;
		}
		const double IdleSec = Self->Clock->NowMonotonicSeconds() - S->LastActivityMonotonic;
		if (IdleSec >= Self->KeepAliveTimeoutSeconds && S->ActiveRequestHandle.IsValid())
		{
			Self->RestClient->Cancel(S->ActiveRequestHandle);
			S->ActiveRequestHandle.Reset();
			Self->ScheduleStreamReconnect(S.ToSharedRef(), /*bForceAuthRefresh=*/false);
		}
		return true;
	}), 5.0f);

	ConnectStream(Stream, /*bForceAuthRefresh=*/false);

	const int64 StreamId = Stream->Id;
	return FEFBListenerHandle([WeakSelf, StreamId]()
	{
		if (TSharedPtr<FEFBRestDatabaseBackend> Self = WeakSelf.Pin())
		{
			if (TSharedRef<FSseListener>* Found = Self->ActiveStreams.Find(StreamId))
			{
				Self->TerminateStream(*Found, /*bNotifyError=*/false, FEFBError::Ok(EEFBService::Database));
			}
		}
	}, Stream->ActiveFlag);
}

void FEFBRestDatabaseBackend::ConnectStream(const TSharedRef<FSseListener>& Stream, bool bForceAuthRefresh)
{
	if (Stream->bRemoved || Stream->bEndedWithError)
	{
		return;
	}

	if (Stream->ReconnectTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Stream->ReconnectTickerHandle);
		Stream->ReconnectTickerHandle.Reset();
	}
	if (Stream->ActiveRequestHandle.IsValid())
	{
		const FEFBRestRequestHandle OldHandle = Stream->ActiveRequestHandle;
		Stream->ActiveRequestHandle.Reset();
		RestClient->Cancel(OldHandle);
	}

	const int64 AttemptId = ++Stream->ConnectionAttemptId;
	Stream->RawLineBuffer.Reset();
	Stream->CurrentEventName.Reset();
	Stream->CurrentDataLines.Reset();
	Stream->LastActivityMonotonic = Clock->NowMonotonicSeconds();

	if (bForceAuthRefresh)
	{
		if (TSharedPtr<IEFBRequestAuthorizer> Auth = RestClient->GetConfig().DefaultAuthorizer)
		{
			if (Auth->SupportsRefresh())
			{
				TWeakPtr<FEFBRestDatabaseBackend> WeakSelf = AsWeak();
				Auth->RefreshCredential([WeakSelf, Stream, AttemptId](const FEFBError& RefreshErr)
				{
					TSharedPtr<FEFBRestDatabaseBackend> Self = WeakSelf.Pin();
					if (!Self.IsValid() || Stream->bRemoved || Stream->bEndedWithError || Stream->ConnectionAttemptId != AttemptId)
					{
						return;
					}
					if (!RefreshErr.IsOk())
					{
						if (RefreshErr.IsRetryable())
						{
							Self->ScheduleStreamReconnect(Stream, /*bForceAuthRefresh=*/true);
						}
						else
						{
							Self->TerminateStream(Stream, true, RefreshErr);
						}
						return;
					}
					Self->ConnectStream(Stream, /*bForceAuthRefresh=*/false);
				});
				return;
			}
		}
	}

	FEFBRestRequest Req;
	Req.Service = EEFBService::Database;
	Req.bExpectJson = false;
	Req.bNoTotalTimeout = true;
	Req.RetryKind = EEFBRetryKind::NonIdempotentWrite; // Reconnect loop handles retries with backoff
	Req.Http.Verb = EEFHttpVerb::Get;
	Req.Http.Url = EFBRestEndpoints::DatabaseUrl(DatabaseUrl, Stream->Path);
	Req.Http.Headers.Add(TEXT("Accept"), TEXT("text/event-stream"));
	Req.Http.TimeoutSeconds = 0.f; // Open-ended SSE connection
	Req.Http.ActivityTimeoutSeconds = KeepAliveTimeoutSeconds + 15.f;

	TWeakPtr<FEFBRestDatabaseBackend> WeakSelf = AsWeak();
	Req.OnStreamChunk = [WeakSelf, Stream, AttemptId](const uint8* Data, int32 NumBytes) -> bool
	{
		// Keep local strong references so re-entrant TerminateStream/Cancel inside FeedSseChunk cannot free captures mid-call.
		TSharedPtr<FEFBRestDatabaseBackend> Self = WeakSelf.Pin();
		const TSharedRef<FSseListener> LocalStream = Stream;
		if (!Self.IsValid() || LocalStream->bRemoved || LocalStream->bEndedWithError || LocalStream->ConnectionAttemptId != AttemptId)
		{
			return false;
		}
		Self->FeedSseChunk(LocalStream, Data, NumBytes);
		return !LocalStream->bRemoved && !LocalStream->bEndedWithError && LocalStream->ConnectionAttemptId == AttemptId;
	};

	Stream->ActiveRequestHandle = RestClient->Send(Req, [WeakSelf, Stream, AttemptId](const FEFBRestResponse& Resp)
	{
		TSharedPtr<FEFBRestDatabaseBackend> Self = WeakSelf.Pin();
		if (!Self.IsValid() || Stream->bRemoved || Stream->bEndedWithError || Stream->ConnectionAttemptId != AttemptId)
		{
			return;
		}
		Stream->ActiveRequestHandle.Reset();

		// Permission denied / non-retryable 4xx ends the listener cleanly (§11.6)
		if (!Resp.IsOk() && (Resp.Error.HasCode(EFBResultCodes::PermissionDenied) || Resp.Error.HasCode(EFBResultCodes::Unauthenticated) || Resp.StatusCode == 403 || Resp.StatusCode == 400))
		{
			Self->TerminateStream(Stream, true, Resp.Error);
			return;
		}

		// Otherwise reconnect with exponential backoff (1..60s)
		Self->ScheduleStreamReconnect(Stream, /*bForceAuthRefresh=*/false);
	});
}

void FEFBRestDatabaseBackend::ScheduleStreamReconnect(const TSharedRef<FSseListener>& Stream, bool bForceAuthRefresh)
{
	if (Stream->bRemoved || Stream->bEndedWithError || Stream->ReconnectTickerHandle.IsValid())
	{
		return;
	}
	++Stream->ConsecutiveFailures;
	const float Delay = FMath::Min(60.f, static_cast<float>(1 << FMath::Min(Stream->ConsecutiveFailures - 1, 6)));

	TWeakPtr<FEFBRestDatabaseBackend> WeakSelf = AsWeak();
	Stream->ReconnectTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf, Stream, bForceAuthRefresh](float)
	{
		Stream->ReconnectTickerHandle.Reset();
		if (TSharedPtr<FEFBRestDatabaseBackend> Self = WeakSelf.Pin())
		{
			Self->ConnectStream(Stream, bForceAuthRefresh);
		}
		return false;
	}), Delay);
}

void FEFBRestDatabaseBackend::FeedSseChunk(const TSharedRef<FSseListener>& InStream, const uint8* Data, int32 NumBytes)
{
	const TSharedRef<FSseListener> Stream = InStream;
	const int64 InitialAttemptId = Stream->ConnectionAttemptId;
	Stream->LastActivityMonotonic = Clock->NowMonotonicSeconds();
	Stream->ConsecutiveFailures = 0;

	if (Data && NumBytes > 0)
	{
		Stream->RawLineBuffer.Append(Data, NumBytes);
	}

	int32 ReadStart = 0;
	const int32 TotalLen = Stream->RawLineBuffer.Num();
	for (int32 i = 0; i < TotalLen; ++i)
	{
		if (Stream->RawLineBuffer[i] != '\n')
		{
			continue;
		}
		int32 LineEnd = i;
		if (LineEnd > ReadStart && Stream->RawLineBuffer[LineEnd - 1] == '\r')
		{
			--LineEnd;
		}
		const int32 LineByteLen = LineEnd - ReadStart;
		FString Line;
		if (LineByteLen > 0)
		{
			const FUTF8ToTCHAR Conv(reinterpret_cast<const ANSICHAR*>(Stream->RawLineBuffer.GetData() + ReadStart), LineByteLen);
			Line.Append(Conv.Get(), Conv.Length());
		}
		ReadStart = i + 1;

		if (Line.IsEmpty())
		{
			// Blank line terminates an SSE frame
			if (!Stream->CurrentEventName.IsEmpty() || !Stream->CurrentDataLines.IsEmpty())
			{
				const FString EventName = MoveTemp(Stream->CurrentEventName);
				const FString DataPayload = MoveTemp(Stream->CurrentDataLines);
				Stream->CurrentEventName.Reset();
				Stream->CurrentDataLines.Reset();
				DispatchSseEvent(Stream, EventName, DataPayload);
				if (Stream->bRemoved || Stream->bEndedWithError || Stream->ConnectionAttemptId != InitialAttemptId)
				{
					return;
				}
			}
			continue;
		}

		if (Line.StartsWith(TEXT(":")))
		{
			continue; // SSE comment
		}

		if (Line.StartsWith(TEXT("event:")))
		{
			Stream->CurrentEventName = Line.Mid(6).TrimStartAndEnd();
		}
		else if (Line.StartsWith(TEXT("data:")))
		{
			if (!Stream->CurrentDataLines.IsEmpty()) Stream->CurrentDataLines += TEXT("\n");
			Stream->CurrentDataLines += Line.Mid(5).TrimStart();
		}
	}

	if (ReadStart > 0 && Stream->ConnectionAttemptId == InitialAttemptId)
	{
		Stream->RawLineBuffer.RemoveAt(0, ReadStart, EAllowShrinking::No);
	}
}

void FEFBRestDatabaseBackend::DispatchSseEvent(const TSharedRef<FSseListener>& Stream, const FString& EventName, const FString& DataJson)
{
	if (EventName.Equals(TEXT("keep-alive"), ESearchCase::IgnoreCase))
	{
		return;
	}

	if (EventName.Equals(TEXT("cancel"), ESearchCase::IgnoreCase))
	{
		TerminateStream(Stream, true, FEFBError::Make(EEFBService::Database, EFBResultCodes::PermissionDenied,
			TEXT("Realtime Database stream cancelled by security rules."), false, 403, TEXT("PERMISSION_DENIED")));
		return;
	}

	if (EventName.Equals(TEXT("auth_revoked"), ESearchCase::IgnoreCase))
	{
		if (Stream->ActiveRequestHandle.IsValid())
		{
			RestClient->Cancel(Stream->ActiveRequestHandle);
			Stream->ActiveRequestHandle.Reset();
		}
		ConnectStream(Stream, /*bForceAuthRefresh=*/true);
		return;
	}

	if (EventName.Equals(TEXT("put"), ESearchCase::IgnoreCase) || EventName.Equals(TEXT("patch"), ESearchCase::IgnoreCase))
	{
		TSharedPtr<FJsonObject> PayloadObj;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(DataJson);
		if (!FJsonSerializer::Deserialize(Reader, PayloadObj) || !PayloadObj.IsValid())
		{
			return;
		}
		FString SubPath = TEXT("/");
		PayloadObj->TryGetStringField(TEXT("path"), SubPath);
		FEFBValue DataVal;
		if (const TSharedPtr<FJsonValue> RawVal = PayloadObj->TryGetField(TEXT("data")))
		{
			EFBCodecs::DatabaseJsonToValue(RawVal, DataVal);
		}
		const bool bIsPatch = EventName.Equals(TEXT("patch"), ESearchCase::IgnoreCase);
		Stream->CachedRootValue = ApplySubpathUpdate(Stream->CachedRootValue, SubPath, DataVal, bIsPatch);

		if (Stream->OnSnapshot && !Stream->bRemoved && !Stream->bEndedWithError)
		{
			Stream->OnSnapshot(FEFBError::Ok(EEFBService::Database), EFBRestDbPrivate::BuildSnapshot(Stream->Path, Stream->CachedRootValue));
		}
	}
}

void FEFBRestDatabaseBackend::TerminateStream(const TSharedRef<FSseListener>& InStream, bool bNotifyError, const FEFBError& Error)
{
	const TSharedRef<FSseListener> Stream = InStream;
	if (Stream->bRemoved)
	{
		return;
	}
	Stream->bRemoved = true;
	Stream->bEndedWithError = bNotifyError;
	++Stream->ConnectionAttemptId;
	Stream->ActiveFlag->store(false, std::memory_order_release);
	ActiveStreams.Remove(Stream->Id);

	if (Stream->ReconnectTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Stream->ReconnectTickerHandle);
		Stream->ReconnectTickerHandle.Reset();
	}
	if (Stream->WatchdogTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(Stream->WatchdogTickerHandle);
		Stream->WatchdogTickerHandle.Reset();
	}

	const FEFBRestRequestHandle HandleToCancel = Stream->ActiveRequestHandle;
	Stream->ActiveRequestHandle.Reset();
	TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> Callback = MoveTemp(Stream->OnSnapshot);
	Stream->OnSnapshot = nullptr;

	if (HandleToCancel.IsValid())
	{
		RestClient->Cancel(HandleToCancel);
	}

	if (bNotifyError && Callback)
	{
		Callback(Error, FEFBDatabaseSnapshot());
	}
}

void FEFBRestDatabaseBackend::RemoveAllListeners(bool bNotifyCancelled)
{
	TArray<TSharedRef<FSseListener>> All;
	ActiveStreams.GenerateValueArray(All);
	for (const TSharedRef<FSseListener>& Stream : All)
	{
		TerminateStream(Stream, bNotifyCancelled, FEFBError::Cancelled(EEFBService::Database));
	}
	ActiveStreams.Reset();
}

void FEFBRestDatabaseBackend::NotifyResumeFromBackground()
{
	TArray<TSharedRef<FSseListener>> All;
	ActiveStreams.GenerateValueArray(All);
	for (const TSharedRef<FSseListener>& Stream : All)
	{
		if (Stream->ActiveRequestHandle.IsValid())
		{
			RestClient->Cancel(Stream->ActiveRequestHandle);
			Stream->ActiveRequestHandle.Reset();
		}
		ConnectStream(Stream, /*bForceAuthRefresh=*/false);
	}
}

void FEFBRestDatabaseBackend::OnDisconnectSetValue(const FString&, const FEFBValue&, TFunction<void(const FEFBError&)> OnDone)
{
	EFBRestDbPrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect operations require the Native back end.")));
	});
}

void FEFBRestDatabaseBackend::OnDisconnectUpdateChildren(const FString&, const TMap<FString, FEFBValue>&, TFunction<void(const FEFBError&)> OnDone)
{
	EFBRestDbPrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect operations require the Native back end.")));
	});
}

void FEFBRestDatabaseBackend::OnDisconnectRemoveValue(const FString&, TFunction<void(const FEFBError&)> OnDone)
{
	EFBRestDbPrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect operations require the Native back end.")));
	});
}

void FEFBRestDatabaseBackend::OnDisconnectCancel(const FString&, TFunction<void(const FEFBError&)> OnDone)
{
	EFBRestDbPrivate::DeferCallback([OnDone = MoveTemp(OnDone)]() mutable
	{
		if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect operations require the Native back end.")));
	});
}
