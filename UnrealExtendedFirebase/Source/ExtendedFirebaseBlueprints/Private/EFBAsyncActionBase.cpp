// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAsyncActionBase.h"

void UEFBAsyncActionBase::BroadcastFailure(const FEFResult& Result)
{
	const FEFBError ErrorToBroadcast = bHasPendingFirebaseError
		? PendingFirebaseError
		: FEFBError::FromEFResult(GetFirebaseService(), Result, /*bAdmin=*/false);
	OnFailure.Broadcast(Result, ErrorToBroadcast);
}

void UEFBAsyncActionBase::FailWithFirebaseError(const FEFBError& Error)
{
	if (IsFinished())
	{
		return;
	}
	PendingFirebaseError = Error;
	bHasPendingFirebaseError = true;
	FailAction(Error.ToEFResult());
}

void UEFBAsyncActionBase::CompleteFromFirebaseError(const FEFBError& Error, TFunctionRef<void()> BroadcastSuccess)
{
	if (!Error.IsOk())
	{
		FailWithFirebaseError(Error);
		return;
	}
	if (FinishAction())
	{
		BroadcastSuccess();
	}
}

void UEFBAsyncActionBase::CompleteSimple(const FEFBError& Error, FEFBAsyncSuccessPin& SuccessPin)
{
	CompleteFromFirebaseError(Error, [&SuccessPin]() { SuccessPin.Broadcast(); });
}
