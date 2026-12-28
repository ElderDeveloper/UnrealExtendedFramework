// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSteps.h"
#include "ESGContext.h"
#include "Serialization/JsonSerializer.h"

namespace ESG::Typed
{
	using FValue = TSharedPtr<FJsonValue>;

	TSharedRef<FJsonObject> Begin(const TCHAR* Operation)
	{
		auto O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("do"),Operation);
		return O;
	}
	void Set(FJsonObject& O, const TCHAR* Field, const FString& Value) { O.SetStringField(Field,Value); }
	void Set(FJsonObject& O, const TCHAR* Field, int64 Value) { O.SetNumberField(Field,double(Value)); }
	void Set(FJsonObject& O, const TCHAR* Field, double Value) { O.SetNumberField(Field,Value); }
	void Set(FJsonObject& O, const TCHAR* Field, bool Value) { O.SetBoolField(Field,Value); }
	void Set(FJsonObject& O, const TCHAR* Field, const TArray<FString>& Value)
	{
		TArray<FValue> Items;
		for (const FString& Item : Value) Items.Add(MakeShared<FJsonValueString>(Item));
		O.SetArrayField(Field,Items);
	}
	// An empty step stays in the list as an invalid one. The plan then refuses instead of doing half the work.
	static TArray<FValue> List(const TArray<FESGStep>& Steps)
	{
		TArray<FValue> Items;
		for (const auto& Step : Steps) Items.Add(MakeShared<FJsonValueObject>(Step.Object ? MakeShared<FJsonObject>(*Step.Object) : MakeShared<FJsonObject>()));
		return Items;
	}
	void Set(FJsonObject& O, const TCHAR* Field, const TArray<FESGStep>& Value) { O.SetArrayField(Field,List(Value)); }
	void Set(FJsonObject& O, const TCHAR* Field, const FESGCondition& Value) { if (Value.Value) O.SetField(Field,Value.Value); }
	void Set(FJsonObject& O, const TCHAR* Field, const FESGData& Value) { O.SetObjectField(Field,Value.Object ? MakeShared<FJsonObject>(*Value.Object) : MakeShared<FJsonObject>()); }

	static FValue ParseValue(const FString& Text)
	{
		TSharedPtr<FJsonObject> Box;
		return Decode(TEXT("{\"v\":") + Text + TEXT("}"),Box) && Box->Values.Num() == 1 ? Box->TryGetField(TEXT("v")) : FValue();
	}
	void SetJson(FJsonObject& O, const TCHAR* Field, const FString& Text)
	{
		// Plain words are texts. Everything else is read as JSON.
		if (auto Value = ParseValue(Text)) O.SetField(Field,Value);
		else O.SetStringField(Field,Text);
	}

	void Merge(FJsonObject& O, const FESGData& Fields)
	{
		if (Fields.Object) for (const auto& Pair : Fields.Object->Values) if (!O.HasField(Pair.Key)) O.SetField(Pair.Key,Pair.Value);
	}

	bool Get(const FJsonObject& O, const TCHAR* Field, FString& Out) { return O.HasTypedField<EJson::String>(Field) && O.TryGetStringField(Field,Out); }
	bool Get(const FJsonObject& O, const TCHAR* Field, int64& Out)
	{
		const int64 Value = Int(O,Field,MIN_int64);
		if (Value == MIN_int64) return false;
		Out = Value;
		return true;
	}
	bool Get(const FJsonObject& O, const TCHAR* Field, double& Out)
	{
		if (!O.HasTypedField<EJson::Number>(Field)) return false;
		Out = O.GetNumberField(Field);
		return true;
	}
	bool Get(const FJsonObject& O, const TCHAR* Field, bool& Out)
	{
		if (!O.HasTypedField<EJson::Boolean>(Field)) return false;
		Out = O.GetBoolField(Field);
		return true;
	}
	bool Get(const FJsonObject& O, const TCHAR* Field, TArray<FString>& Out)
	{
		if (!O.HasTypedField<EJson::Array>(Field)) return false;
		for (const auto& Item : Arr(O,Field)) if (Item && Item->Type == EJson::String) Out.Add(Item->AsString());
		return true;
	}
	bool Get(const FJsonObject& O, const TCHAR* Field, FESGData& Out)
	{
		if (!O.HasTypedField<EJson::Object>(Field)) return false;
		Out.Object = O.GetObjectField(Field);
		return true;
	}
	bool Get(const FJsonObject& O, const TCHAR* Field, TArray<FESGData>& Out)
	{
		if (!O.HasTypedField<EJson::Array>(Field)) return false;
		for (const auto& Item : Arr(O,Field)) if (Item && Item->Type == EJson::Object) Out.AddDefaulted_GetRef().Object = Item->AsObject();
		return true;
	}
	static FString ValueText(const FValue& Value)
	{
		FJsonObject Box;
		Box.SetField(TEXT("v"),Value);
		const FString Text = Json(Box);
		return Text.Mid(5,Text.Len() - 6);
	}
	bool GetJson(const FJsonObject& O, const TCHAR* Field, FString& Out)
	{
		const auto Value = O.TryGetField(Field);
		if (!Value) return false;
		Out = Value->Type == EJson::String ? Value->AsString() : ValueText(Value);
		return true;
	}

	static FESGCondition Condition(const TSharedRef<FJsonObject>& O)
	{
		FESGCondition Out;
		Out.Value = MakeShared<FJsonValueObject>(O);
		return Out;
	}
	static TSharedRef<FJsonObject> Ask(const FESGStep& Question, const FString& Field)
	{
		auto O = Question.Object ? MakeShared<FJsonObject>(*Question.Object) : MakeShared<FJsonObject>();
		const FString Name = Str(*O,TEXT("do"));
		O->RemoveField(TEXT("do"));
		O->SetStringField(TEXT("ask"),Name);
		if (!Field.IsEmpty()) O->SetStringField(TEXT("field"),Field);
		return O;
	}
	static const TCHAR* Word(EESGCompare Compare) { return Compare == EESGCompare::AtLeast ? TEXT("at_least") : Compare == EESGCompare::AtMost ? TEXT("at_most") : TEXT("is"); }
	static FESGCondition Combine(const TCHAR* Word, const TArray<FESGCondition>& Parts)
	{
		// A pin that nobody has connected must not pass for a condition that holds. As a null it refuses the plan.
		TArray<FValue> Items;
		for (const auto& Part : Parts) Items.Add(Part.Value ? Part.Value : MakeShared<FJsonValueNull>());
		auto O = MakeShared<FJsonObject>();
		O->SetArrayField(Word,Items);
		return Condition(O);
	}
}

using namespace ESG;

FString UESGSteps::MakeGameplayPlan(const TArray<FESGStep>& Steps, const FESGCondition& When, const TMap<FString, FString>& Bind)
{
	FJsonObject Plan;
	Plan.SetArrayField(TEXT("do"),Typed::List(Steps));
	if (When.Value) Plan.SetField(TEXT("when"),When.Value);
	if (Bind.Num())
	{
		auto Names = MakeShared<FJsonObject>();
		for (const auto& Pair : Bind) Names->SetStringField(Pair.Key,Pair.Value);
		Plan.SetObjectField(TEXT("bind"),Names);
	}
	return Json(Plan);
}
FESGStep UESGSteps::GameplayBranch(const FESGCondition& When, const TArray<FESGStep>& Then, const TArray<FESGStep>& Otherwise)
{
	auto O = MakeShared<FJsonObject>();
	if (When.Value) O->SetField(TEXT("when"),When.Value);
	O->SetArrayField(TEXT("then"),Typed::List(Then));
	if (Otherwise.Num()) O->SetArrayField(TEXT("else"),Typed::List(Otherwise));
	return Typed::Finish(O);
}
FESGStep UESGSteps::ParseGameplayStep(const FString& Text)
{
	FESGStep Out;
	TSharedPtr<FJsonObject> O;
	if (Decode(Text,O)) Out.Object = O;
	return Out;
}
FESGCondition UESGSteps::CheckGameplayNumber(const FESGStep& Question, EESGCompare Compare, double Value, const FString& Field)
{
	auto O = Typed::Ask(Question,Field);
	O->SetNumberField(Typed::Word(Compare),Value);
	return Typed::Condition(O);
}
FESGCondition UESGSteps::CheckGameplayText(const FESGStep& Question, const FString& Is, const FString& Field)
{
	auto O = Typed::Ask(Question,Field);
	O->SetStringField(TEXT("is"),Is);
	return Typed::Condition(O);
}
FESGCondition UESGSteps::CheckGameplayFlag(const FESGStep& Question, bool Is, const FString& Field)
{
	auto O = Typed::Ask(Question,Field);
	O->SetBoolField(TEXT("is"),Is);
	return Typed::Condition(O);
}
FESGCondition UESGSteps::CompareGameplayQuestions(const FESGStep& Question, EESGCompare Compare, const FESGStep& Other, double Times, double Plus)
{
	auto Bound = Typed::Ask(Other,{});
	if (Times != 1) Bound->SetNumberField(TEXT("times"),Times);
	if (Plus != 0) Bound->SetNumberField(TEXT("plus"),Plus);
	auto O = Typed::Ask(Question,{});
	// Equal is both bounds at once.
	if (Compare != EESGCompare::AtMost) O->SetObjectField(TEXT("at_least"),Bound);
	if (Compare != EESGCompare::AtLeast) O->SetObjectField(TEXT("at_most"),MakeShared<FJsonObject>(*Bound));
	return Typed::Condition(O);
}
FESGCondition UESGSteps::GameplayChance(double Chance, const FString& Slot)
{
	auto O = MakeShared<FJsonObject>();
	O->SetNumberField(TEXT("chance"),Chance);
	if (!Slot.IsEmpty()) O->SetStringField(TEXT("slot"),Slot);
	return Typed::Condition(O);
}
FESGCondition UESGSteps::CountGameplayMembers(const FString& Group, const FESGCondition& Each, EESGCompare Compare, int32 Count)
{
	auto O = MakeShared<FJsonObject>();
	if (Each.Value) O->SetField(TEXT("each"),Each.Value);
	O->SetStringField(TEXT("group"),Group);
	O->SetNumberField(Typed::Word(Compare),Count);
	return Typed::Condition(O);
}
FESGCondition UESGSteps::AllGameplayConditions(const TArray<FESGCondition>& Conditions) { return Typed::Combine(TEXT("all"),Conditions); }
FESGCondition UESGSteps::AnyGameplayCondition(const TArray<FESGCondition>& Conditions) { return Typed::Combine(TEXT("any"),Conditions); }
FESGCondition UESGSteps::NotGameplayCondition(const FESGCondition& Condition)
{
	auto O = MakeShared<FJsonObject>();
	if (Condition.Value) O->SetField(TEXT("not"),Condition.Value);
	return Typed::Condition(O);
}
FString UESGSteps::GameplayConditionText(const FESGCondition& Condition) { return Condition.Value ? Typed::ValueText(Condition.Value) : FString(); }
FString UESGSteps::GameplayQuestionText(const FESGStep& Question) { return Question.Object ? Json(*Typed::Ask(Question,{})) : FString(); }
