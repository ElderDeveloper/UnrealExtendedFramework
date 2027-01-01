// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Metadata for one exact channel. Process-wide declarations carry no game state or listeners.
 * Modules register in StartupModule, often before UObject initialization. Resolve reflected types
 * only on the game thread at inspection or dispatch time. Unregister before unloading the module.
 */
struct EXTENDEDFOUNDATION_API FEFMessageContract
{
	using FType = UScriptStruct* (*)();

	FName Owner;
	FType Resolve = nullptr;
	int32 Version = 1;
	bool bAuthorityOnly = false;
	bool bAllowEmpty = false;
	bool bAllowDerived = false;
	/** Only these fields may be forwarded to analytics. Never forward an entire registered struct. */
	TArray<FName> AnalyticsFields;

	bool Accepts(const UScriptStruct* Actual) const;
};

namespace EFMessages
{
	/** An identical declaration is idempotent. Conflicts leave the first registration intact. */
	EXTENDEDFOUNDATION_API bool RegisterContract(FName Channel, const FEFMessageContract& Contract);
	EXTENDEDFOUNDATION_API void UnregisterOwner(FName Owner);
	/** The returned view is valid only until a catalog change. Do not retain it across callbacks. */
	EXTENDEDFOUNDATION_API const FEFMessageContract* Find(FName Channel);
	EXTENDEDFOUNDATION_API TArray<FName> Channels();

	template<typename T>
	bool Register(FName Channel, FName Owner, bool bAuthorityOnly = false,
		TArray<FName> AnalyticsFields = {}, int32 Version = 1, bool bAllowDerived = false, bool bAllowEmpty = false)
	{
		FEFMessageContract Contract;
		Contract.Owner = Owner;
		Contract.Resolve = []() -> UScriptStruct* { return T::StaticStruct(); };
		Contract.Version = Version;
		Contract.bAuthorityOnly = bAuthorityOnly;
		Contract.AnalyticsFields = MoveTemp(AnalyticsFields);
		Contract.bAllowDerived = bAllowDerived;
		Contract.bAllowEmpty = bAllowEmpty;
		return RegisterContract(Channel, Contract);
	}

	/** For tags that explicitly carry no payload. */
	inline bool RegisterSignal(FName Channel, FName Owner, bool bAuthorityOnly = false)
	{
		FEFMessageContract Contract;
		Contract.Owner = Owner;
		Contract.bAuthorityOnly = bAuthorityOnly;
		Contract.bAllowEmpty = true;
		return RegisterContract(Channel, Contract);
	}
}
