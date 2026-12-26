// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESQLMapping.h"
#include "ESGTraits.generated.h"

/** Converts the host's resolved trait output to the same typed pins used by Map SQL Row to Struct. */
UCLASS()
class EXTENDEDSQLRULES_API UESGTraits final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Traits")
	static bool ResolvedTraitRecord(const FString& Output, const FString& ExpectedTrait, int32 ExpectedVersion, FESQLRecord& Record);

	template<typename T>
	static bool Read(const FString& Output, const FString& Trait, int32 Version, T& Out, FString& Error, const FESQLMappingOptions& Options = {})
	{
		FESQLRecord Row;
		if (!ResolvedTraitRecord(Output, Trait, Version, Row))
		{
			Error = TEXT("Trait identity, version or field type mismatch.");
			return false;
		}
		return UESQLMapping::Read(Row, Out, Error, Options);
	}
};
