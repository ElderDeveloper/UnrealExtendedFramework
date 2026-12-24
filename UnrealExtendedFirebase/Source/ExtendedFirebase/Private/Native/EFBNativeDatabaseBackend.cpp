// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBNativeBackends.h"

#if WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_DATABASE

#include "Native/EFBAppRegistry.h"
#include "Native/EFBFutureBridge.h"
#include "Native/EFBNativeCodecs.h"
#include "Native/EFBThirdPartyIncludes.h"
#include <atomic>
#include <exception>
#include <map>

namespace
{
	FEFBError CatchDbSdkException(const std::exception& Ex)
	{
		return FEFBError::InvalidArgument(EEFBService::Database,
			FString::Printf(TEXT("Realtime Database native SDK exception: %s"), UTF8_TO_TCHAR(Ex.what())));
	}

	struct FEFBNativeDbListenerState
	{
		std::atomic<bool> bActive{ true };
		TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> Callback;
		TFunction<void()> OnEnded;
	};

	class FEFBNativeValueListener final : public firebase::database::ValueListener
	{
	public:
		FEFBNativeValueListener(
			FString InPath,
			TSharedRef<FEFBServiceCore> InCore,
			TSharedRef<FEFBNativeDbListenerState, ESPMode::ThreadSafe> InState)
			: Path(MoveTemp(InPath))
			, ServiceCore(MoveTemp(InCore))
			, Lifetime(ServiceCore->GetLifetime())
			, State(MoveTemp(InState))
		{
		}

		void Deactivate()
		{
			State->bActive.store(false, std::memory_order_release);
		}

		virtual void OnValueChanged(const firebase::database::DataSnapshot& Snapshot) override
		{
			if (!State->bActive.load(std::memory_order_acquire) || !Lifetime->IsAlive()) return;
			FEFBDatabaseSnapshot UeSnap = EFBNativeCodecs::DataSnapshotToDatabaseSnapshot(Snapshot, Path);
			TWeakPtr<FEFBServiceCore> WeakCore = ServiceCore;
			TSharedRef<FEFBNativeDbListenerState, ESPMode::ThreadSafe> LocalState = State;
			if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
			{
				Core->PostToGameThread([LocalState, UeSnap = MoveTemp(UeSnap)]() mutable
				{
					if (LocalState->bActive.load(std::memory_order_acquire) && LocalState->Callback)
					{
						LocalState->Callback(FEFBError::Ok(EEFBService::Database), UeSnap);
					}
				});
			}
		}

		virtual void OnCancelled(const firebase::database::Error& Error, const char* ErrorMessage) override
		{
			if (!State->bActive.exchange(false, std::memory_order_acq_rel) || !Lifetime->IsAlive()) return;
			const FEFBError UeErr = EFBErrorMapper::FromNativeCode(
				EEFBService::Database, static_cast<int32>(Error),
				ErrorMessage ? FString(UTF8_TO_TCHAR(ErrorMessage)) : FString(), false);
			TWeakPtr<FEFBServiceCore> WeakCore = ServiceCore;
			TSharedRef<FEFBNativeDbListenerState, ESPMode::ThreadSafe> LocalState = State;
			if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
			{
				Core->PostToGameThread([LocalState, UeErr]()
				{
					TFunction<void()> EndFn = MoveTemp(LocalState->OnEnded);
					LocalState->OnEnded = nullptr;
					TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> Cb = MoveTemp(LocalState->Callback);
					LocalState->Callback = nullptr;
					if (EndFn)
					{
						EndFn();
					}
					if (Cb)
					{
						Cb(UeErr, FEFBDatabaseSnapshot());
					}
				});
			}
		}

	private:
		FString Path;
		TSharedRef<FEFBServiceCore> ServiceCore;
		TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime;
		TSharedRef<FEFBNativeDbListenerState, ESPMode::ThreadSafe> State;
	};

	class FEFBServerTimeOffsetListener final : public firebase::database::ValueListener
	{
	public:
		FEFBServerTimeOffsetListener(TSharedRef<FEFBServerClock> InClock, TSharedRef<FEFBServiceCore> InCore)
			: ServerClock(MoveTemp(InClock))
			, ServiceCore(MoveTemp(InCore))
			, Lifetime(ServiceCore->GetLifetime())
		{
		}

		virtual void OnValueChanged(const firebase::database::DataSnapshot& Snapshot) override
		{
			if (!Lifetime->IsAlive()) return;
			const firebase::Variant V = Snapshot.value();
			int64 OffsetMs = 0;
			bool bValid = false;
			if (V.is_int64())
			{
				OffsetMs = static_cast<int64>(V.int64_value());
				bValid = true;
			}
			else if (V.is_double())
			{
				OffsetMs = static_cast<int64>(V.double_value());
				bValid = true;
			}
			if (bValid)
			{
				TSharedRef<FEFBServerClock> ClockRef = ServerClock;
				ServiceCore->PostToGameThread([ClockRef, OffsetMs]()
				{
					ClockRef->UpdateOffsetMilliseconds(OffsetMs);
				});
			}
		}

		virtual void OnCancelled(const firebase::database::Error&, const char*) override {}

	private:
		TSharedRef<FEFBServerClock> ServerClock;
		TSharedRef<FEFBServiceCore> ServiceCore;
		TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime;
	};

	class FEFBNativeDatabaseBackend final : public IEFBDatabaseBackend, public TSharedFromThis<FEFBNativeDatabaseBackend>
	{
	public:
		struct FActiveSlot
		{
			firebase::database::DatabaseReference Ref;
			TSharedRef<FEFBNativeDbListenerState, ESPMode::ThreadSafe> State;
			TSharedRef<std::atomic<bool>> HandleActiveFlag;
			TUniquePtr<FEFBNativeValueListener> Listener;
			bool bShutDown = false;

			FActiveSlot(
				TSharedRef<FEFBNativeDbListenerState, ESPMode::ThreadSafe> InState,
				TSharedRef<std::atomic<bool>> InHandleActiveFlag)
				: State(MoveTemp(InState))
				, HandleActiveFlag(MoveTemp(InHandleActiveFlag))
			{
			}

			void Shutdown(bool bNotifyCancelled)
			{
				if (bShutDown)
				{
					return;
				}
				bShutDown = true;
				HandleActiveFlag->store(false, std::memory_order_release);
				const bool bWasActive = State->bActive.exchange(false, std::memory_order_acq_rel);
				if (Listener.IsValid())
				{
					Listener->Deactivate();
					if (Ref.is_valid())
					{
						try
						{
							Ref.RemoveValueListener(Listener.Get());
						}
						catch (const std::exception&)
						{
						}
					}
					Listener.Reset();
				}
				State->OnEnded = nullptr;
				TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> Cb = MoveTemp(State->Callback);
				State->Callback = nullptr;
				if (bNotifyCancelled && bWasActive && Cb)
				{
					Cb(FEFBError::Cancelled(EEFBService::Database), FEFBDatabaseSnapshot());
				}
			}

			~FActiveSlot()
			{
				Shutdown(false);
			}
		};

		FEFBNativeDatabaseBackend(
			firebase::database::Database* InDb,
			TSharedRef<FEFBServerClock> InServerClock,
			TSharedRef<FEFBServiceCore> InCore)
			: NativeDb(InDb)
			, ServerClock(MoveTemp(InServerClock))
			, ServiceCore(MoveTemp(InCore))
		{
			// Subscribe to .info/serverTimeOffset for server clock estimation (§11.12)
			if (NativeDb)
			{
				try
				{
					OffsetListener = MakeUnique<FEFBServerTimeOffsetListener>(ServerClock, ServiceCore);
					OffsetRef = NativeDb->GetReference(".info/serverTimeOffset");
					OffsetRef.AddValueListener(OffsetListener.Get());
				}
				catch (const std::exception&)
				{
					OffsetListener.Reset();
				}
			}
		}

		virtual ~FEFBNativeDatabaseBackend() override
		{
			RemoveAllListeners(false);
			if (OffsetListener.IsValid() && OffsetRef.is_valid())
			{
				try
				{
					OffsetRef.RemoveValueListener(OffsetListener.Get());
				}
				catch (const std::exception&)
				{
				}
			}
			OffsetListener.Reset();
		}

		firebase::database::DatabaseReference GetRef(const FString& Path) const
		{
			FString Clean = Path;
			while (Clean.StartsWith(TEXT("/"))) Clean.RightChopInline(1);
			return Clean.IsEmpty() ? NativeDb->GetReference() : NativeDb->GetReference(EFBFutureBridge::ToStdString(Clean).c_str());
		}

		virtual FEFBBackendCapabilities GetCapabilities() const override
		{
			FEFBBackendCapabilities Caps;
			Caps.bSupportsListeners = true;
			Caps.bSupportsOfflineCache = true;
			Caps.bSupportsOnDisconnect = true;
			return Caps;
		}

		virtual void GetValue(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone, bool bShallow) override
		{
			if (bShallow)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
				{
					if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("Shallow reads are REST-only.")), FEFBDatabaseSnapshot());
				});
				return;
			}
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				EFBFutureBridge::Bind<firebase::database::DataSnapshot, FEFBDatabaseSnapshot>(
					RefKeepAlive->GetValue(), ServiceCore, EEFBService::Database, false,
					[Path](const firebase::database::DataSnapshot& S) { return EFBNativeCodecs::DataSnapshotToDatabaseSnapshot(S, Path); },
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) mutable
					{
						if (OnDone) OnDone(Err, Snap);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBDatabaseSnapshot()); });
			}
		}

		virtual void Query(const FString& Path, const FEFBDatabaseQuery& Spec, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone) override
		{
			if (Spec.bShallow)
			{
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
				{
					if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("Shallow reads are REST-only.")), FEFBDatabaseSnapshot());
				});
				return;
			}

			try
			{
				auto QueryKeepAlive = MakeShared<firebase::database::Query>(GetRef(Path));
				switch (Spec.OrderBy)
				{
				case EEFBDatabaseOrderBy::Child:    *QueryKeepAlive = QueryKeepAlive->OrderByChild(EFBFutureBridge::ToStdString(Spec.OrderByChildPath).c_str()); break;
				case EEFBDatabaseOrderBy::Key:      *QueryKeepAlive = QueryKeepAlive->OrderByKey(); break;
				case EEFBDatabaseOrderBy::Value:    *QueryKeepAlive = QueryKeepAlive->OrderByValue(); break;
				case EEFBDatabaseOrderBy::Priority: *QueryKeepAlive = QueryKeepAlive->OrderByPriority(); break;
				default: break;
				}
				if (Spec.bHasStartAt) *QueryKeepAlive = QueryKeepAlive->StartAt(EFBNativeCodecs::ValueToVariant(Spec.StartAtValue));
				if (Spec.bHasEndAt)   *QueryKeepAlive = QueryKeepAlive->EndAt(EFBNativeCodecs::ValueToVariant(Spec.EndAtValue));
				if (Spec.bHasEqualTo) *QueryKeepAlive = QueryKeepAlive->EqualTo(EFBNativeCodecs::ValueToVariant(Spec.EqualToValue));
				if (Spec.LimitToFirst > 0) *QueryKeepAlive = QueryKeepAlive->LimitToFirst(static_cast<size_t>(Spec.LimitToFirst));
				if (Spec.LimitToLast > 0)  *QueryKeepAlive = QueryKeepAlive->LimitToLast(static_cast<size_t>(Spec.LimitToLast));

				EFBFutureBridge::Bind<firebase::database::DataSnapshot, FEFBDatabaseSnapshot>(
					QueryKeepAlive->GetValue(), ServiceCore, EEFBService::Database, false,
					[Path](const firebase::database::DataSnapshot& S) { return EFBNativeCodecs::DataSnapshotToDatabaseSnapshot(S, Path); },
					[QueryKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) mutable
					{
						if (OnDone) OnDone(Err, Snap);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBDatabaseSnapshot()); });
			}
		}

		virtual void SetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				EFBFutureBridge::BindVoid(RefKeepAlive->SetValue(EFBNativeCodecs::ValueToVariant(Value)), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void UpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				std::map<std::string, firebase::Variant> Map;
				for (const auto& Pair : Updates)
				{
					Map.emplace(EFBFutureBridge::ToStdString(Pair.Key), EFBNativeCodecs::ValueToVariant(Pair.Value));
				}
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				EFBFutureBridge::BindVoid(RefKeepAlive->UpdateChildren(Map), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void PushValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&, const FString&)> OnDone) override
		{
			try
			{
				auto ChildKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path).PushChild());
				const FString Key = ChildKeepAlive->key() ? FString(UTF8_TO_TCHAR(ChildKeepAlive->key())) : FString();
				EFBFutureBridge::BindVoid(ChildKeepAlive->SetValue(EFBNativeCodecs::ValueToVariant(Value)), ServiceCore, EEFBService::Database, true,
					[ChildKeepAlive, Key, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
					{
						if (OnDone) OnDone(Err, Err.IsOk() ? Key : FString());
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FString()); });
			}
		}

		virtual void RemoveValue(const FString& Path, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				EFBFutureBridge::BindVoid(RefKeepAlive->RemoveValue(), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void SetPriority(const FString& Path, const FEFBValue& Priority, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				EFBFutureBridge::BindVoid(RefKeepAlive->SetPriority(EFBNativeCodecs::ValueToVariant(Priority)), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void RunTransaction(const FString& Path, TFunction<bool(const FEFBValue&, FEFBValue&)> Mutator, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				auto SharedMut = MakeShared<TFunction<bool(const FEFBValue&, FEFBValue&)>, ESPMode::ThreadSafe>(MoveTemp(Mutator));
				auto bUserAborted = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(false);

				const firebase::Future<firebase::database::DataSnapshot> Fut = RefKeepAlive->RunTransaction(
					[SharedMut, bUserAborted](firebase::database::MutableData* Data) -> firebase::database::TransactionResult
					{
						bUserAborted->store(false, std::memory_order_release);
						if (!Data || !(*SharedMut))
						{
							bUserAborted->store(true, std::memory_order_release);
							return firebase::database::kTransactionResultAbort;
						}
						try
						{
							const FEFBValue Cur = EFBNativeCodecs::VariantToValue(Data->value());
							FEFBValue Next;
							if (!(*SharedMut)(Cur, Next))
							{
								bUserAborted->store(true, std::memory_order_release);
								return firebase::database::kTransactionResultAbort;
							}
							Data->set_value(EFBNativeCodecs::ValueToVariant(Next));
							return firebase::database::kTransactionResultSuccess;
						}
						catch (const std::exception&)
						{
							bUserAborted->store(true, std::memory_order_release);
							return firebase::database::kTransactionResultAbort;
						}
					});

				EFBFutureBridge::Bind<firebase::database::DataSnapshot, FEFBDatabaseSnapshot>(
					Fut, ServiceCore, EEFBService::Database, true,
					[Path](const firebase::database::DataSnapshot& S) { return EFBNativeCodecs::DataSnapshotToDatabaseSnapshot(S, Path); },
					[RefKeepAlive, bUserAborted, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) mutable
					{
						if (bUserAborted->load(std::memory_order_acquire) && Err.IsOk())
						{
							// Match REST transaction semantics: returning false from mutator reports Cancelled (§8.4).
							if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Database), Snap);
							return;
						}
						if (OnDone) OnDone(Err, Snap);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBDatabaseSnapshot()); });
			}
		}

		virtual FEFBListenerHandle ListenToPath(const FString& Path, TFunction<void(const FEFBError&, const FEFBDatabaseSnapshot&)> OnSnapshot) override
		{
			try
			{
				const int64 Id = ++NextListenerId;
				TSharedRef<FEFBNativeDbListenerState, ESPMode::ThreadSafe> State = MakeShared<FEFBNativeDbListenerState, ESPMode::ThreadSafe>();
				State->Callback = MoveTemp(OnSnapshot);
				TSharedRef<std::atomic<bool>> HandleFlag = MakeShared<std::atomic<bool>>(true);

				TSharedRef<FActiveSlot> Slot = MakeShared<FActiveSlot>(State, HandleFlag);
				Slot->Ref = GetRef(Path);

				TWeakPtr<FEFBNativeDatabaseBackend> WeakSelf = AsWeak();
				State->OnEnded = [WeakSelf, Id, HandleFlag]()
				{
					HandleFlag->store(false, std::memory_order_release);
					if (TSharedPtr<FEFBNativeDatabaseBackend> Self = WeakSelf.Pin())
					{
						if (TSharedRef<FActiveSlot>* Found = Self->ActiveListeners.Find(Id))
						{
							(*Found)->Shutdown(false);
							Self->ActiveListeners.Remove(Id);
						}
					}
				};

				Slot->Listener = MakeUnique<FEFBNativeValueListener>(Path, ServiceCore, State);
				Slot->Ref.AddValueListener(Slot->Listener.Get());
				ActiveListeners.Add(Id, Slot);

				return FEFBListenerHandle([WeakSelf, Id, Slot]()
				{
					Slot->Shutdown(false);
					if (TSharedPtr<FEFBNativeDatabaseBackend> Self = WeakSelf.Pin())
					{
						Self->ActiveListeners.Remove(Id);
					}
				}, HandleFlag);
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnSnapshot = MoveTemp(OnSnapshot), Err]() mutable { if (OnSnapshot) OnSnapshot(Err, FEFBDatabaseSnapshot()); });
				return FEFBListenerHandle();
			}
		}

		virtual void OnDisconnectSetValue(const FString& Path, const FEFBValue& Value, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				firebase::database::DisconnectionHandler* Handler = RefKeepAlive->OnDisconnect();
				if (!Handler)
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect handler unavailable."))); });
					return;
				}
				EFBFutureBridge::BindVoid(Handler->SetValue(EFBNativeCodecs::ValueToVariant(Value)), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void OnDisconnectUpdateChildren(const FString& Path, const TMap<FString, FEFBValue>& Updates, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				firebase::database::DisconnectionHandler* Handler = RefKeepAlive->OnDisconnect();
				if (!Handler)
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect handler unavailable."))); });
					return;
				}
				std::map<std::string, firebase::Variant> Map;
				for (const auto& Pair : Updates)
				{
					Map.emplace(EFBFutureBridge::ToStdString(Pair.Key), EFBNativeCodecs::ValueToVariant(Pair.Value));
				}
				EFBFutureBridge::BindVoid(Handler->UpdateChildren(Map), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void OnDisconnectRemoveValue(const FString& Path, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				firebase::database::DisconnectionHandler* Handler = RefKeepAlive->OnDisconnect();
				if (!Handler)
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect handler unavailable."))); });
					return;
				}
				EFBFutureBridge::BindVoid(Handler->RemoveValue(), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void OnDisconnectCancel(const FString& Path, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				auto RefKeepAlive = MakeShared<firebase::database::DatabaseReference>(GetRef(Path));
				firebase::database::DisconnectionHandler* Handler = RefKeepAlive->OnDisconnect();
				if (!Handler)
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotAvailable(EEFBService::Database, TEXT("OnDisconnect handler unavailable."))); });
					return;
				}
				EFBFutureBridge::BindVoid(Handler->Cancel(), ServiceCore, EEFBService::Database, true,
					[RefKeepAlive, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable { if (OnDone) OnDone(Err); });
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchDbSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual int32 GetActiveListenerCount() const override { return ActiveListeners.Num(); }

		virtual void RemoveAllListeners(bool bNotifyCancelled) override
		{
			TArray<TSharedRef<FActiveSlot>> All;
			ActiveListeners.GenerateValueArray(All);
			ActiveListeners.Reset();
			for (const TSharedRef<FActiveSlot>& Slot : All)
			{
				Slot->Shutdown(bNotifyCancelled);
			}
		}

	private:
		firebase::database::Database* NativeDb = nullptr;
		TSharedRef<FEFBServerClock> ServerClock;
		TSharedRef<FEFBServiceCore> ServiceCore;
		firebase::database::DatabaseReference OffsetRef;
		TUniquePtr<FEFBServerTimeOffsetListener> OffsetListener;
		int64 NextListenerId = 0;
		TMap<int64, TSharedRef<FActiveSlot>> ActiveListeners;
	};
}

TSharedPtr<IEFBDatabaseBackend> EFBNativeBackends::CreateDatabaseBackend(
	const FString& AppName, const FString& DatabaseUrl, const FString& ProjectId,
	const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServerClock>& ServerClock, const TSharedRef<FEFBServiceCore>& ServiceCore)
{
	firebase::database::Database* Db = FEFBAppRegistry::Get().GetDatabase(AppName, DatabaseUrl, ProjectId, Emulator);
	if (!Db) return nullptr;
	return MakeShared<FEFBNativeDatabaseBackend>(Db, ServerClock, ServiceCore);
}

#else

TSharedPtr<IEFBDatabaseBackend> EFBNativeBackends::CreateDatabaseBackend(
	const FString&, const FString&, const FString&, const FEFBEmulatorConfig&, const TSharedRef<FEFBServerClock>&, const TSharedRef<FEFBServiceCore>&)
{
	return nullptr;
}

#endif
