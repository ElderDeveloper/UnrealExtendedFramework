// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFBFunctionsSubsystem.h"

#include "EFBAppSubsystem.h"
#include "EFBLog.h"
#include "EFBSettings.h"
#include "Native/EFBNativeBackends.h"
#include "Rest/EFBRestFunctionsBackend.h"
#include "Subsystems/EFSubsystems.h"

UEFBFunctionsSubsystem* UEFBFunctionsSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFBFunctionsSubsystem>(WorldContextObject);
}

void UEFBFunctionsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFBAppSubsystem>();
}

void UEFBFunctionsSubsystem::Deinitialize()
{
	Backend.Reset();
	Super::Deinitialize();
}

void UEFBFunctionsSubsystem::SetBackend(TSharedPtr<IEFBFunctionsBackend> InBackend)
{
	Backend = MoveTemp(InBackend);
}

TSharedPtr<IEFBFunctionsBackend> UEFBFunctionsSubsystem::GetOrCreateBackend()
{
	if (Backend.IsValid())
	{
		return Backend;
	}
	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App || !App->IsReady())
	{
		return nullptr;
	}
	const UEFBSettings* Settings = UEFBSettings::Get();
	const FString Region = Settings ? Settings->DefaultRegion : TEXT("us-central1");
	const float Timeout = Settings ? Settings->FunctionsTimeoutSeconds : 70.f;
	if (App->GetActiveBackend() == EEFBActiveBackend::Native)
	{
		Backend = EFBNativeBackends::CreateFunctionsBackend(App->GetAppName(), Region, App->GetEmulatorConfig(), ServiceCore.ToSharedRef());
	}
	if (!Backend.IsValid())
	{
		Backend = MakeShared<FEFBRestFunctionsBackend>(App->GetActiveOptions().ProjectId, Region, Timeout, App->GetRestClient());
	}
	return Backend;
}

void UEFBFunctionsSubsystem::CallFunction(const FString& FunctionName, const FEFBValue& Payload, const FEFBCallOptions& Options, FOnCallResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); })) return;
	if (FunctionName.IsEmpty() || FunctionName.Contains(TEXT("/")) || FunctionName.Contains(TEXT("?")))
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::Functions, TEXT("FunctionName must be a non-empty identifier without '/' or '?'.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Functions), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); });
		return;
	}
	TWeakObjectPtr<UEFBFunctionsSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Functions,
		[WeakThis, FunctionName, Payload, Options, OnDone]()
		{
			if (UEFBFunctionsSubsystem* Self = WeakThis.Get()) Self->CallFunction(FunctionName, Payload, Options, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Functions), FEFBCallResult());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); }))
	{
		return;
	}

	TSharedPtr<IEFBFunctionsBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Functions),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); });
		return;
	}

	TWeakObjectPtr<UEFBFunctionsSubsystem> WeakObj(this);
	BE->CallFunction(FunctionName, Payload, Options, [WeakObj, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBCallResult& Res) mutable
	{
		UEFBFunctionsSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (OnDone) OnDone(Err, Res);
	});
}

void UEFBFunctionsSubsystem::CallFunctionByUrl(const FString& Url, const FEFBValue& Payload, const FEFBCallOptions& Options, FOnCallResult OnDone)
{
	if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); })) return;
	const bool bIsHttps = Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase);
	const bool bIsHttp = Url.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase);
	if (!bIsHttps && !bIsHttp)
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::Functions, TEXT("Function URL must start with https:// or http://.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); });
		return;
	}
	if (bIsHttp && !EFBLog::IsDevFeaturesAllowed())
	{
		DeferError(FEFBError::InvalidArgument(EEFBService::Functions, TEXT("Plaintext http:// function URLs are forbidden in Shipping builds.")),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); });
		return;
	}

	UEFBAppSubsystem* App = GetAppSubsystem();
	if (!App)
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Functions), [OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); });
		return;
	}
	TWeakObjectPtr<UEFBFunctionsSubsystem> WeakThis(this);
	if (!App->EnsureReadyOrQueue(EEFBService::Functions,
		[WeakThis, Url, Payload, Options, OnDone]()
		{
			if (UEFBFunctionsSubsystem* Self = WeakThis.Get()) Self->CallFunctionByUrl(Url, Payload, Options, OnDone);
			else if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Functions), FEFBCallResult());
		},
		[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); }))
	{
		return;
	}

	TSharedPtr<IEFBFunctionsBackend> BE = GetOrCreateBackend();
	if (!BE.IsValid())
	{
		DeferError(FEFBError::NotConfigured(EEFBService::Functions),
			[OnDone](const FEFBError& E) { if (OnDone) OnDone(E, FEFBCallResult()); });
		return;
	}

	TWeakObjectPtr<UEFBFunctionsSubsystem> WeakObj(this);
	BE->CallFunctionByUrl(Url, Payload, Options, [WeakObj, OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBCallResult& Res) mutable
	{
		UEFBFunctionsSubsystem* Self = WeakObj.Get();
		if (!Self || !Self->ServiceCore->IsAlive()) return;
		if (OnDone) OnDone(Err, Res);
	});
}
