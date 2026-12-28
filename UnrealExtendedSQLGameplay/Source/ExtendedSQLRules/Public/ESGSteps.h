// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGView.h"
#include "ESGSteps.generated.h"

/** One action of a plan, or one question. Every operation has a typed node that makes one. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGStep
{
	GENERATED_BODY()
	TSharedPtr<const FJsonObject> Object;
};

/** A condition over the state of the world, for a plan, a branch, a watch or a definition. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGCondition
{
	GENERATED_BODY()
	TSharedPtr<FJsonValue> Value;
	bool IsSet() const { return Value.IsValid(); }
};

UENUM(BlueprintType)
enum class EESGCompare : uint8 { AtLeast, AtMost, Equal };

/** Put typed steps and conditions together. The result is the same text that a designer could write by hand. */
UCLASS()
class EXTENDEDSQLRULES_API UESGSteps final : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Steps that succeed or fail together. When, if set, must hold first. Bind replaces every "@name" in them. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Plan", meta=(AutoCreateRefTerm="When,Bind"))
	static FString MakeGameplayPlan(const TArray<FESGStep>& Steps, const FESGCondition& When, const TMap<FString, FString>& Bind);
	/** Either branch may be empty. A condition without an answer refuses the plan. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Plan", meta=(AutoCreateRefTerm="Otherwise"))
	static FESGStep GameplayBranch(const FESGCondition& When, const TArray<FESGStep>& Then, const TArray<FESGStep>& Otherwise);
	/** A step written as text, for example an action of your own. An invalid text gives an empty step, which refuses the plan. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Plan")
	static FESGStep ParseGameplayStep(const FString& Json);

	/** Compare a number in the answer of a question. An empty field takes its main value. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition CheckGameplayNumber(const FESGStep& Question, EESGCompare Compare, double Value, const FString& Field = TEXT(""));
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition CheckGameplayText(const FESGStep& Question, const FString& Is, const FString& Field = TEXT(""));
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition CheckGameplayFlag(const FESGStep& Question, bool Is = true, const FString& Field = TEXT(""));
	/** Compare with the answer of another question, multiplied and shifted: gold at least price times 2 plus 5. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition CompareGameplayQuestions(const FESGStep& Question, EESGCompare Compare, const FESGStep& Other, double Times = 1, double Plus = 0);
	/** True with a probability from 0 to 1. The same slot in one plan gives the same result again. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition GameplayChance(double Chance, const FString& Slot = TEXT(""));
	/** How many members of a group fulfil the condition. "@member" in it stands for each of them. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition CountGameplayMembers(const FString& Group, const FESGCondition& Each, EESGCompare Compare, int32 Count);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition AllGameplayConditions(const TArray<FESGCondition>& Conditions);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition AnyGameplayCondition(const TArray<FESGCondition>& Conditions);
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FESGCondition NotGameplayCondition(const FESGCondition& Condition);

	/** For Watch Gameplay Rule and everything else that takes a condition as text. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FString GameplayConditionText(const FESGCondition& Condition);
	/** For Open Gameplay View: the question itself. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Condition")
	static FString GameplayQuestionText(const FESGStep& Question);
};

/** Used by the generated nodes. */
namespace ESG::Typed
{
	EXTENDEDSQLRULES_API TSharedRef<FJsonObject> Begin(const TCHAR* Operation);
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, const FString& Value);
	inline void Set(FJsonObject& O, const TCHAR* Field, const TCHAR* Value) { Set(O,Field,FString(Value)); }
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, int64 Value);
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, double Value);
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, bool Value);
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, const TArray<FString>& Value);
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, const TArray<FESGStep>& Value);
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, const FESGCondition& Value);
	EXTENDEDSQLRULES_API void Set(FJsonObject& O, const TCHAR* Field, const FESGData& Value);
	/** Any value written as text: a number, a list, an object or a quoted string. */
	EXTENDEDSQLRULES_API void SetJson(FJsonObject& O, const TCHAR* Field, const FString& Json);
	EXTENDEDSQLRULES_API void Merge(FJsonObject& O, const FESGData& Fields);
	inline FESGStep Finish(const TSharedRef<FJsonObject>& O) { FESGStep Out; Out.Object = O; return Out; }

	EXTENDEDSQLRULES_API bool Get(const FJsonObject& O, const TCHAR* Field, FString& Out);
	EXTENDEDSQLRULES_API bool Get(const FJsonObject& O, const TCHAR* Field, int64& Out);
	EXTENDEDSQLRULES_API bool Get(const FJsonObject& O, const TCHAR* Field, double& Out);
	EXTENDEDSQLRULES_API bool Get(const FJsonObject& O, const TCHAR* Field, bool& Out);
	EXTENDEDSQLRULES_API bool Get(const FJsonObject& O, const TCHAR* Field, TArray<FString>& Out);
	EXTENDEDSQLRULES_API bool Get(const FJsonObject& O, const TCHAR* Field, FESGData& Out);
	EXTENDEDSQLRULES_API bool Get(const FJsonObject& O, const TCHAR* Field, TArray<FESGData>& Out);
	EXTENDEDSQLRULES_API bool GetJson(const FJsonObject& O, const TCHAR* Field, FString& Out);
}
