// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UObject/Interface.h"
#include "ESGWorldFacts.generated.h"

class FESQLSession;

USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGWorldSample
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite, Category="Gameplay") bool Known = false;
	UPROPERTY(BlueprintReadWrite, Category="Gameplay") double Value = 0;
};

UINTERFACE(BlueprintType, Blueprintable)
class EXTENDEDSQLRULES_API UESGWorldSource : public UInterface
{
	GENERATED_BODY()
};

/** Answer on the host game thread. No mutations, async work or retained inputs. */
class EXTENDEDSQLRULES_API IESGWorldSource
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Extended SQL|Gameplay")
	FESGWorldSample ReadGameplayFact(const FString& Name, int32 Version, const FString& Scope,
		const FString& Issuer, const FString& Target) const;
};

UCLASS()
class EXTENDEDSQLRULES_API UESGWorldFacts : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	using FReader = TFunction<FESGWorldSample(const FString& Scope, const FString& Issuer, const FString& Target)>;
	/** Native callers retain the returned token for explicit unbinding. Closing the session clears all providers. */
	static FGuid Register(TSharedRef<FESQLSession> Session, const FString& Name, int32 Version, FReader Reader);
	/** Host-side identity for invalidating pending observations when a provider is replaced. */
	static FGuid Binding(TSharedRef<FESQLSession> Session, const FString& Name, int32 Version);
	static bool Remove(TSharedRef<FESQLSession> Session, FGuid Binding);
	static FESGWorldSample Read(TSharedRef<FESQLSession> Session, const FString& Name, int32 Version,
		const FString& Scope, const FString& Issuer, const FString& Target);

	/** Source must implement ESGWorldSource in the same authority world. An invalid token means no registration. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay", meta=(WorldContext="WorldContextObject"))
	static FGuid BindGameplayFact(UObject* WorldContextObject, const FString& Profile, const FString& Name, int32 Version, UObject* Source);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay", meta=(WorldContext="WorldContextObject"))
	static bool UnbindGameplayFact(UObject* WorldContextObject, const FString& Profile, FGuid Binding);
};
