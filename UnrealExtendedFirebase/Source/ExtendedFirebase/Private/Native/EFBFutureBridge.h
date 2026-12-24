// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "EFBErrors.h"
#include "EFBServiceCore.h"
#include "EFBTypes.h"

#if WITH_EXTENDEDFIREBASE_SDK

#include "Native/EFBThirdPartyIncludes.h"
#include <atomic>
#include <string>

/**
 * Bridges Firebase C++ SDK Futures onto the Unreal game thread safely (§4.4, §11.1, §11.2).
 *
 * Rules enforced:
 *  - Every SDK value is converted/copied to pure UE types ON THE SDK THREAD inside OnCompletion.
 *  - No SDK pointer or Future ever crosses onto the game thread.
 *  - FEFBLifetime is checked on the SDK thread AND again on the game thread inside PostToGameThread.
 *  - Registered as a cancelable on ServiceCore so Deinitialize() always delivers Cancelled cleanly.
 *  - Optional TimeoutSeconds delivers TimedOut/DeadlineExceeded (WriteOutcome::Unknown on writes).
 *  - Game-thread callbacks are never destroyed on SDK background threads.
 *  - Callbacks never run synchronously inside the initiating call.
 */
namespace EFBFutureBridge
{
	inline FString FromStdString(const std::string& Str)
	{
		return UTF8_TO_TCHAR(Str.c_str());
	}

	inline std::string ToStdString(const FString& Str)
	{
		const FTCHARToUTF8 Utf8(*Str);
		return std::string(Utf8.Get(), Utf8.Length());
	}

	/** Maps a completed Firebase Future into an FEFBError via the unified §6.2 mapping table. */
	inline FEFBError ExtractError(EEFBService Service, const firebase::FutureBase& Future, bool bIsWrite = false)
	{
		const int32 Code = Future.error();
		if (Code == 0)
		{
			return FEFBError::Ok(Service);
		}
		const char* RawMsg = Future.error_message();
		const FString Msg = RawMsg ? FString(UTF8_TO_TCHAR(RawMsg)) : FString();
		return EFBErrorMapper::FromNativeCode(Service, Code, Msg, bIsWrite);
	}

	/** Bridges Future<void> onto the game thread via ServiceCore with Deinitialize cancellation & optional timeout. */
	inline void BindVoid(
		const firebase::Future<void>& Future,
		const TSharedRef<FEFBServiceCore>& ServiceCore,
		EEFBService Service,
		bool bIsWrite,
		TFunction<void(const FEFBError&)> OnGameThread,
		float TimeoutSeconds = 0.f)
	{
		struct FState
		{
			std::atomic<bool> bDelivered{ false };
			int64 CancelId = 0;
			FTSTicker::FDelegateHandle TimeoutHandle;
			TFunction<void(const FEFBError&)> Callback;
		};

		const TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime = ServiceCore->GetLifetime();
		TWeakPtr<FEFBServiceCore> WeakCore = ServiceCore;
		TSharedRef<FState, ESPMode::ThreadSafe> State = MakeShared<FState, ESPMode::ThreadSafe>();
		State->Callback = MoveTemp(OnGameThread);

		auto DeliverOnceOnGameThread = [WeakCore, State](const FEFBError& Err)
		{
			if (State->bDelivered.exchange(true, std::memory_order_acq_rel))
			{
				return;
			}
			if (State->TimeoutHandle.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(State->TimeoutHandle);
				State->TimeoutHandle.Reset();
			}
			if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
			{
				if (State->CancelId != 0)
				{
					Core->UnregisterCancelable(State->CancelId);
					State->CancelId = 0;
				}
			}
			TFunction<void(const FEFBError&)> Cb = MoveTemp(State->Callback);
			State->Callback = nullptr;
			if (Cb)
			{
				Cb(Err);
			}
		};

		State->CancelId = ServiceCore->RegisterCancelable([DeliverOnceOnGameThread, Service]()
		{
			DeliverOnceOnGameThread(FEFBError::Cancelled(Service));
		});

		if (TimeoutSeconds > 0.f)
		{
			State->TimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateLambda([DeliverOnceOnGameThread, Service, bIsWrite, TimeoutSeconds](float)
				{
					FEFBError TimeoutErr = FEFBError::TimedOut(Service, TimeoutSeconds);
					if (bIsWrite)
					{
						TimeoutErr.WriteOutcome = EEFBWriteOutcome::Unknown;
					}
					DeliverOnceOnGameThread(TimeoutErr);
					return false;
				}),
				TimeoutSeconds);
		}

		Future.OnCompletion([Lifetime, WeakCore, Service, bIsWrite, State, DeliverOnceOnGameThread](const firebase::Future<void>& Completed)
		{
			if (State->bDelivered.load(std::memory_order_acquire) || !Lifetime->IsAlive())
			{
				// Ensure any game-thread callback captures are destroyed on the game thread, never on an SDK thread.
				AsyncTask(ENamedThreads::GameThread, [State]() mutable
				{
					State->Callback = nullptr;
				});
				return;
			}
			const FEFBError Err = ExtractError(Service, Completed, bIsWrite);
			if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
			{
				Core->PostToGameThread([DeliverOnceOnGameThread, Err]()
				{
					DeliverOnceOnGameThread(Err);
				});
			}
			else
			{
				AsyncTask(ENamedThreads::GameThread, [State]() mutable
				{
					State->Callback = nullptr;
				});
			}
		});
	}

	/**
	 * Bridges Future<TNative> onto the game thread:
	 *  - ExtractOnSdkThread runs on the SDK thread only when Completed.error() == 0 && Completed.result() != nullptr.
	 *  - DeliverOnGameThread runs strictly on the game thread if Lifetime is still alive, at most once.
	 *  - Deinitialize delivers Cancelled; optional TimeoutSeconds delivers TimedOut.
	 */
	template <typename TNative, typename TUePayload>
	inline void Bind(
		const firebase::Future<TNative>& Future,
		const TSharedRef<FEFBServiceCore>& ServiceCore,
		EEFBService Service,
		bool bIsWrite,
		TFunction<TUePayload(const TNative&)> ExtractOnSdkThread,
		TFunction<void(const FEFBError&, const TUePayload&)> DeliverOnGameThread,
		float TimeoutSeconds = 0.f)
	{
		struct FState
		{
			std::atomic<bool> bDelivered{ false };
			int64 CancelId = 0;
			FTSTicker::FDelegateHandle TimeoutHandle;
			TFunction<void(const FEFBError&, const TUePayload&)> Callback;
		};

		const TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime = ServiceCore->GetLifetime();
		TWeakPtr<FEFBServiceCore> WeakCore = ServiceCore;
		auto SharedExtract = MakeShared<TFunction<TUePayload(const TNative&)>, ESPMode::ThreadSafe>(MoveTemp(ExtractOnSdkThread));
		TSharedRef<FState, ESPMode::ThreadSafe> State = MakeShared<FState, ESPMode::ThreadSafe>();
		State->Callback = MoveTemp(DeliverOnGameThread);

		auto DeliverOnceOnGameThread = [WeakCore, State](const FEFBError& Err, TUePayload Payload)
		{
			if (State->bDelivered.exchange(true, std::memory_order_acq_rel))
			{
				return;
			}
			if (State->TimeoutHandle.IsValid())
			{
				FTSTicker::GetCoreTicker().RemoveTicker(State->TimeoutHandle);
				State->TimeoutHandle.Reset();
			}
			if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
			{
				if (State->CancelId != 0)
				{
					Core->UnregisterCancelable(State->CancelId);
					State->CancelId = 0;
				}
			}
			TFunction<void(const FEFBError&, const TUePayload&)> Cb = MoveTemp(State->Callback);
			State->Callback = nullptr;
			if (Cb)
			{
				Cb(Err, Payload);
			}
		};

		State->CancelId = ServiceCore->RegisterCancelable([DeliverOnceOnGameThread, Service]()
		{
			DeliverOnceOnGameThread(FEFBError::Cancelled(Service), TUePayload{});
		});

		if (TimeoutSeconds > 0.f)
		{
			State->TimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(
				FTickerDelegate::CreateLambda([DeliverOnceOnGameThread, Service, bIsWrite, TimeoutSeconds](float)
				{
					FEFBError TimeoutErr = FEFBError::TimedOut(Service, TimeoutSeconds);
					if (bIsWrite)
					{
						TimeoutErr.WriteOutcome = EEFBWriteOutcome::Unknown;
					}
					DeliverOnceOnGameThread(TimeoutErr, TUePayload{});
					return false;
				}),
				TimeoutSeconds);
		}

		Future.OnCompletion([Lifetime, WeakCore, Service, bIsWrite, SharedExtract, State, DeliverOnceOnGameThread](const firebase::Future<TNative>& Completed)
		{
			if (State->bDelivered.load(std::memory_order_acquire) || !Lifetime->IsAlive())
			{
				AsyncTask(ENamedThreads::GameThread, [State]() mutable
				{
					State->Callback = nullptr;
				});
				return;
			}

			FEFBError Err = ExtractError(Service, Completed, bIsWrite);
			TUePayload Payload{};
			if (Err.IsOk())
			{
				if (const TNative* NativeResult = Completed.result())
				{
					if (*SharedExtract)
					{
						Payload = (*SharedExtract)(*NativeResult);
					}
				}
			}

			if (TSharedPtr<FEFBServiceCore> Core = WeakCore.Pin())
			{
				Core->PostToGameThread([DeliverOnceOnGameThread, Err, MovedPayload = MoveTemp(Payload)]() mutable
				{
					DeliverOnceOnGameThread(Err, MoveTemp(MovedPayload));
				});
			}
			else
			{
				AsyncTask(ENamedThreads::GameThread, [State]() mutable
				{
					State->Callback = nullptr;
				});
			}
		});
	}
}

#endif // WITH_EXTENDEDFIREBASE_SDK
