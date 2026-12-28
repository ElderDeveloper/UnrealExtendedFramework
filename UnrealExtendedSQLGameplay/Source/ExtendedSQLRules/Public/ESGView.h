// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ESGView.generated.h"

class FESQLSession;

namespace ESG
{
	/** Ask one question for the eyes of one player. The rows are only read. Null when there is nothing that this
	 * player may see. A question names an operation and its arguments: {"ask":"quest_journal"}. bLive tells whether the
	 * answer can change without a commit, because the question or a condition behind it looks at the clock or the world. */
	EXTENDEDSQLRULES_API TSharedPtr<FJsonObject> Look(const FJsonObject& Root, const FString& Scope, const FString& Viewer,
		const FJsonObject& Question, int64 Now, TWeakPtr<FESQLSession> Authority = {}, bool* bLive = nullptr);
	/** One text for equal questions, whatever the order of their fields. Empty when it is no valid question. */
	EXTENDEDSQLRULES_API FString QuestionKey(const FString& Question);
	/** True when a player's client may open the question: made for viewers, with declared arguments of the right type. */
	EXTENDEDSQLRULES_API bool IsView(const FString& Question);
	/** Compact text with sorted fields. Equal content gives equal text. */
	EXTENDEDSQLRULES_API FString SortedJson(const FJsonObject& Object);
	/** The differences between two versions of a view, a null for a field that went away. Views themselves hold no nulls. */
	EXTENDEDSQLRULES_API TSharedRef<FJsonObject> ViewChanges(const FJsonObject& Before, const FJsonObject& After);
	EXTENDEDSQLRULES_API void ApplyViewChanges(FJsonObject& View, const FJsonObject& Changes);
}

/** A parsed answer or view. Copies share the same immutable content. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGData
{
	GENERATED_BODY()
	TSharedPtr<const FJsonObject> Object;
	bool IsValid() const { return Object.IsValid(); }
};

/** Read single values without writing JSON by hand. A path names nested fields: "quests.mill.progress". */
UCLASS()
class EXTENDEDSQLRULES_API UESGDataLibrary final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Parse the output of a plan, a receipt or a watch once and read it as often as needed. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static FESGData ParseGameplayData(const FString& Json);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static bool HasGameplayData(const FESGData& Data, const FString& Path);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static int64 GetGameplayInteger(const FESGData& Data, const FString& Path, int64 Default = 0);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static double GetGameplayNumber(const FESGData& Data, const FString& Path, double Default = 0);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static bool GetGameplayFlag(const FESGData& Data, const FString& Path, bool Default = false);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static FString GetGameplayText(const FESGData& Data, const FString& Path, const FString& Default = TEXT(""));
	/** The texts and whole numbers of a list, for example of IDs. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static TArray<FString> GetGameplayList(const FESGData& Data, const FString& Path);
	/** A nested object as data of its own. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static FESGData GetGameplayPart(const FESGData& Data, const FString& Path);
	/** The objects of a list. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static TArray<FESGData> GetGameplayParts(const FESGData& Data, const FString& Path);
	/** The field names of an object in alphabetical order, for example every quest ID of a journal. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static TArray<FString> GetGameplayKeys(const FESGData& Data, const FString& Path);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Data")
	static FString DescribeGameplayData(const FESGData& Data);
};
