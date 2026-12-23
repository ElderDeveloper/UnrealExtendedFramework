// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESQLSettings.generated.h"

/** Opt-in settings stored in the resident sql_config table of a world. */
UCLASS()
class EXTENDEDSQL_API UESQLSettings final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category="Extended SQL|Config", meta=(DisplayName="SQL Config Schema"))
	static FString Schema();

	/** Native command builders use the normal session writer and can also join a larger transaction. */
	static FESQLResult Defaults(const TMap<FString, FESQLValue>& Values, FESQLCommand& Out);
	static FESQLResult Change(const FString& Key, const FESQLValue* Value, FESQLCommand& Out);
	static bool Lookup(const FESQLSession& Session, const FString& Key, FESQLValue& Out, bool bDefault = false);
	static TMap<FString, FESQLValue> ByPrefix(const FESQLSession& Session, const FString& Prefix);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Config", meta=(WorldContext="WorldContextObject"))
	static bool GetSQLConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, FESQLValue& Value, bool bDefault = false);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Config", meta=(WorldContext="WorldContextObject"))
	static TMap<FString, FESQLValue> GetSQLConfigByPrefix(UObject* WorldContextObject, const FString& ProfileId, const FString& Prefix);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Config", meta=(WorldContext="WorldContextObject"))
	static bool GetSQLConfigBool(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, bool Fallback = false);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Config", meta=(WorldContext="WorldContextObject"))
	static int64 GetSQLConfigInteger(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, int64 Fallback = 0);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Config", meta=(WorldContext="WorldContextObject"))
	static double GetSQLConfigFloat(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, double Fallback = 0.0);

	UFUNCTION(BlueprintPure, Category="Extended SQL|Config", meta=(WorldContext="WorldContextObject"))
	static FString GetSQLConfigString(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, const FString& Fallback);
};
