// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Templates/Tuple.h"
#include <type_traits>

/** Callback helpers of the platform and lobby subsystems. */
namespace EFPlatformPrivate
{
	/** Keeps a function parameter out of template argument deduction. */
	template <typename T>
	struct TNonDeduced
	{
		using Type = T;
	};

	/**
	 * Wraps a callback so that an answer arriving before the call that started it returned
	 * (bCallReturned still false) waits for the next tick. No caller then ever sees its callback
	 * run inside the call. The callback parameter is not deduced: callers name ArgTypes and may
	 * pass a lambda.
	 */
	template <typename... ArgTypes>
	TFunction<void(ArgTypes...)> Deferred(typename TNonDeduced<TFunction<void(ArgTypes...)>>::Type OnDone, TSharedRef<bool> bCallReturned)
	{
		return [OnDone = MoveTemp(OnDone), bCallReturned](ArgTypes... Args) mutable
		{
			if (!OnDone)
			{
				return;
			}
			TFunction<void(ArgTypes...)> Callback = MoveTemp(OnDone);
			OnDone = nullptr;
			if (*bCallReturned)
			{
				Callback(Args...);
				return;
			}

			TTuple<std::decay_t<ArgTypes>...> Saved(Args...);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Callback = MoveTemp(Callback), Saved = MoveTemp(Saved)](float) mutable
				{
					Saved.ApplyAfter(Callback);
					return false;
				}));
		};
	}
}
