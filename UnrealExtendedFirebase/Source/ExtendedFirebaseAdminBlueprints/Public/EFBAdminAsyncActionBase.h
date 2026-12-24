// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Async/EFAsyncActionBase.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "EFBAdminAsyncActionBase.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEFBAdminFailurePin, const FEFResult&, Result, const FEFBError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FEFBAdminSuccessPin);

/**
 * Base class for Firebase Admin Blueprint async nodes (dedicated servers & editor utilities, §9.1, §12).
 *
 * Where the Admin subsystem does not exist (game clients, listen servers, mobile), nodes fail cleanly
 * with NotAvailable (Source = "FirebaseAdmin").
 */
UCLASS(Abstract)
class EXTENDEDFIREBASEADMINBLUEPRINTS_API UEFBAdminAsyncActionBase : public UEFAsyncActionBase
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintAssignable, Category = "Firebase|Admin")
	FEFBAdminFailurePin OnFailure;

protected:
	virtual FName GetResultSource() const override { return EFBResultSources::FirebaseAdmin; }
	virtual EEFBService GetFirebaseService() const { return EEFBService::Admin; }

	virtual void BroadcastFailure(const FEFResult& Result) override;
	void FailWithAdminError(const FEFBError& Error);
	void CompleteFromAdminError(const FEFBError& Error, TFunctionRef<void()> BroadcastSuccess);
	void CompleteSimple(const FEFBError& Error, FEFBAdminSuccessPin& SuccessPin);

private:
	FEFBError PendingAdminError;
	bool bHasPendingAdminError = false;
};
