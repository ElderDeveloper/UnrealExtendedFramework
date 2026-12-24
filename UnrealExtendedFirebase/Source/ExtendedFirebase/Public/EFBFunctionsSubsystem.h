// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/EFBBackendInterfaces.h"
#include "Core/EFBSubsystemBase.h"
#include "EFBCodecs.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "EFBFunctionsSubsystem.generated.h"

/**
 * Client Cloud Functions callable subsystem (§8.6).
 *
 * Supports named functions (region defaults to UEFBSettings::DefaultRegion) and full URLs,
 * typed USTRUCT request/response helpers, 70s default timeout, limited-use App Check tokens,
 * and explicit caller idempotency opt-in (bIdempotent).
 */
UCLASS()
class EXTENDEDFIREBASE_API UEFBFunctionsSubsystem : public UEFBSubsystemBase
{
	GENERATED_BODY()

public:
	using FOnCallResult = TFunction<void(const FEFBError&, const FEFBCallResult&)>;

	static UEFBFunctionsSubsystem* Get(const UObject* WorldContextObject);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void CallFunction(const FString& FunctionName, const FEFBValue& Payload, const FEFBCallOptions& Options, FOnCallResult OnDone);
	void CallFunctionByUrl(const FString& Url, const FEFBValue& Payload, const FEFBCallOptions& Options, FOnCallResult OnDone);

	/** Typed helper marshaling TRequest -> callable payload and callable result -> TResponse (§8.6). */
	template <typename TRequest, typename TResponse>
	void CallFunctionTyped(
		const FString& FunctionName,
		const TRequest& Request,
		const FEFBCallOptions& Options,
		TFunction<void(const FEFBError&, const TResponse&)> OnDone,
		EEFBFieldNaming Naming = EEFBFieldNaming::CamelCase)
	{
		if (!ValidateGameThread([OnDone](const FEFBError& E) { if (OnDone) OnDone(E, TResponse()); }))
		{
			return;
		}
		TMap<FString, FEFBValue> Fields;
		const FEFBError EncodeErr = EFBCodecs::StructToFieldMap(Request, Fields, Naming);
		if (!EncodeErr.IsOk())
		{
			FEFBError Adapted = EncodeErr;
			Adapted.Service = EEFBService::Functions;
			DeferError(Adapted, [OnDone = MoveTemp(OnDone)](const FEFBError& E) mutable
			{
				if (OnDone) OnDone(E, TResponse());
			});
			return;
		}

		CallFunction(FunctionName, FEFBValue::MakeMap(Fields), Options,
			[OnDone = MoveTemp(OnDone)](const FEFBError& Err, const FEFBCallResult& Res) mutable
			{
				if (!Err.IsOk())
				{
					if (OnDone) OnDone(Err, TResponse());
					return;
				}
				TResponse OutStruct{};
				if (Res.Data.IsMap())
				{
					const FEFBError DecodeErr = EFBCodecs::FieldMapToStruct(Res.Data.AsMap(), OutStruct);
					if (!DecodeErr.IsOk())
					{
						FEFBError Adapted = DecodeErr;
						Adapted.Service = EEFBService::Functions;
						if (OnDone) OnDone(Adapted, OutStruct);
						return;
					}
				}
				else if (!Res.Data.IsNull())
				{
					if (OnDone) OnDone(FEFBError::Make(EEFBService::Functions, EFBResultCodes::Internal, TEXT("Callable returned non-object payload for typed USTRUCT response.")), OutStruct);
					return;
				}
				if (OnDone) OnDone(FEFBError::Ok(EEFBService::Functions), OutStruct);
			});
	}

	/** Injects a custom back end (Native in Phase 4, or Fake in tests). */
	void SetBackend(TSharedPtr<IEFBFunctionsBackend> InBackend);

protected:
	virtual EEFBService GetFirebaseService() const override { return EEFBService::Functions; }

private:
	TSharedPtr<IEFBFunctionsBackend> GetOrCreateBackend();

	TSharedPtr<IEFBFunctionsBackend> Backend;
};
