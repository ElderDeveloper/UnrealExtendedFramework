// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EFBTypes.h"
#include <atomic>
#include "EFBListenerHandle.generated.h"

/**
 * Handle for any active Firebase listener (Auth state, Firestore document/query, Realtime Database,
 * Remote Config updates, Messaging, §11.6).
 *
 * Calling Remove() guarantees no callback runs after Remove() returns (even from inside a callback).
 * Binding a UObject owner stops the listener quietly if the owner is destroyed.
 */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASE_API FEFBListenerHandle
{
	GENERATED_BODY()

	FEFBListenerHandle() = default;

	explicit FEFBListenerHandle(TFunction<void()> InRemoveFn, TSharedPtr<std::atomic<bool>> InActiveFlag = nullptr)
		: RemoveFn(MakeShared<TFunction<void()>>(MoveTemp(InRemoveFn)))
		, ActiveFlag(InActiveFlag.IsValid() ? MoveTemp(InActiveFlag) : MakeShared<std::atomic<bool>>(true))
	{
	}

	bool IsValid() const
	{
		return RemoveFn.IsValid()
			&& static_cast<bool>(*RemoveFn)
			&& (!ActiveFlag.IsValid() || ActiveFlag->load(std::memory_order_acquire));
	}

	void MarkEnded() const
	{
		if (ActiveFlag.IsValid())
		{
			ActiveFlag->store(false, std::memory_order_release);
		}
	}

	void Remove()
	{
		if (ActiveFlag.IsValid())
		{
			ActiveFlag->store(false, std::memory_order_release);
		}
		if (RemoveFn.IsValid())
		{
			TFunction<void()> Fn = MoveTemp(*RemoveFn);
			*RemoveFn = nullptr;
			RemoveFn.Reset();
			if (Fn)
			{
				Fn();
			}
		}
	}

private:
	TSharedPtr<TFunction<void()>> RemoveFn;
	TSharedPtr<std::atomic<bool>> ActiveFlag;
};

/**
 * Handle for an active Cloud Storage upload or download (§8.5).
 * Supports Cancel on all back ends and Pause/Resume on the Native back end.
 */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASE_API FEFBTransferHandle
{
	GENERATED_BODY()

	struct FControl
	{
		TFunction<void()> CancelFn;
		TFunction<bool()> PauseFn;
		TFunction<bool()> ResumeFn;
		bool bDone = false;
	};

	FEFBTransferHandle() = default;
	explicit FEFBTransferHandle(TSharedRef<FControl> InControl)
		: Control(MoveTemp(InControl))
	{
	}

	bool IsValid() const { return Control.IsValid() && !Control->bDone; }

	void Cancel()
	{
		if (Control.IsValid() && !Control->bDone)
		{
			Control->bDone = true;
			if (Control->CancelFn)
			{
				TFunction<void()> Fn = MoveTemp(Control->CancelFn);
				Control->CancelFn = nullptr;
				Fn();
			}
		}
	}

	bool Pause()
	{
		return Control.IsValid() && !Control->bDone && Control->PauseFn ? Control->PauseFn() : false;
	}

	bool Resume()
	{
		return Control.IsValid() && !Control->bDone && Control->ResumeFn ? Control->ResumeFn() : false;
	}

private:
	TSharedPtr<FControl> Control;
};
