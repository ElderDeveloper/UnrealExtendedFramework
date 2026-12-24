// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBAdminAsyncActionBase.h"

void UEFBAdminAsyncActionBase::BroadcastFailure(const FEFResult& Result)
{
	const FEFBError Err = bHasPendingAdminError
		? PendingAdminError
		: FEFBError::FromEFResult(GetFirebaseService(), Result, /*bAdmin=*/true);
	OnFailure.Broadcast(Result, Err);
}

void UEFBAdminAsyncActionBase::FailWithAdminError(const FEFBError& Error)
{
	if (IsFinished())
	{
		return;
	}
	PendingAdminError = Error;
	bHasPendingAdminError = true;
	FailAction(Error.ToEFResult());
}

void UEFBAdminAsyncActionBase::CompleteFromAdminError(const FEFBError& Error, TFunctionRef<void()> BroadcastSuccess)
{
	if (!Error.IsOk())
	{
		FailWithAdminError(Error);
		return;
	}
	if (FinishAction())
	{
		BroadcastSuccess();
	}
}

void UEFBAdminAsyncActionBase::CompleteSimple(const FEFBError& Error, FEFBAdminSuccessPin& SuccessPin)
{
	CompleteFromAdminError(Error, [&SuccessPin]() { SuccessPin.Broadcast(); });
}
