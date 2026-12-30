// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGView.h"
#include "ESGExtensions.h"
#include "ESGWorkerDispatch.h"
#include "ESQLSession.h"

namespace ESG
{
	const FProvider* FindProvider(const FString& Action);

	// Fields in alphabetical order and without nulls. An absent field and a null say the same to a viewer.
	static TSharedPtr<FJsonValue> Tidy(const TSharedPtr<FJsonValue>& V);
	static TSharedRef<FJsonObject> Tidy(const FJsonObject& O)
	{
		TArray<FString> Keys;
		ESG::JsonKeys(O.Values, Keys);
		Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
		auto Out = MakeShared<FJsonObject>();
		for (const FString& Key : Keys)
			if (const auto& V = O.Values[*Key]; V && !V->IsNull()) Out->SetField(Key,Tidy(V));
		return Out;
	}
	static TSharedPtr<FJsonValue> Tidy(const TSharedPtr<FJsonValue>& V)
	{
		if (V->Type == EJson::Object) return MakeShared<FJsonValueObject>(Tidy(*V->AsObject()));
		if (V->Type != EJson::Array) return V;
		TArray<TSharedPtr<FJsonValue>> Items;
		for (const auto& Item : V->AsArray()) Items.Add(Item && !Item->IsNull() ? Tidy(Item) : Item);
		return MakeShared<FJsonValueArray>(MoveTemp(Items));
	}
	FString SortedJson(const FJsonObject& Object) { return Json(*Tidy(Object)); }

	TSharedPtr<FJsonObject> Look(const FJsonObject& Root, const FString& Scope, const FString& Viewer, const FJsonObject& Question,
		int64 Now, TWeakPtr<FESQLSession> Authority, bool* bLive)
	{
		const FString Name = Str(Question,TEXT("ask"));
		if (!Id(Viewer) || Name.StartsWith(TEXT("custom_"),ESearchCase::CaseSensitive) || !Extensions::NativeQuestion(Name)) return {};
		auto Call = MakeShared<FJsonObject>(Question);
		Call->RemoveField(TEXT("ask"));
		Call->SetStringField(TEXT("do"),Name);
		const TArray<FString> Granted = {Json(Question)};
		FESGContext C;
		C.Root = Share(Root);
		C.Scope = Scope;
		C.Issuer = Viewer;
		C.Now = Now;
		C.Authority = Authority;
		// The provider sees a viewer, never the host.
		C.bResolvedIntent = true;
		C.VisibleQuestions = &Granted;
		const bool bAnswered = C.Run(Name,*Call);
		if (bLive) *bLive = C.bLiveQuestion || FindProvider(Name)->bLive;
		return bAnswered ? TSharedPtr<FJsonObject>(Tidy(*C.Output)) : nullptr;
	}

	FString QuestionKey(const FString& Question)
	{
		TSharedPtr<FJsonObject> O;
		if (Question.IsEmpty() || Question.Len() > 1024 || !Decode(Question,O) || !Id(Str(*O,TEXT("ask")))) return {};
		return SortedJson(*O);
	}

	bool IsView(const FString& Question)
	{
		TSharedPtr<FJsonObject> O;
		if (Question.Len() > 1024 || !Decode(Question,O)) return false;
		const auto* P = FindProvider(Str(*O,TEXT("ask")));
		if (!P || !P->bView || !Arguments::Mismatch(*P,*O).IsEmpty()) return false;
		for (const auto& Pair : O->Values)
		{
			if (Pair.Key == TEXT("ask")) continue;
			const auto* A = P->Arguments.FindByPredicate([&](const FArgument& Known) { return Known.Name.Equals(FString(*Pair.Key),ESearchCase::CaseSensitive); });
			// Only plain values come from a client, never plans or conditions.
			if (!A || A->Kind == EArgument::Steps || A->Kind == EArgument::Condition || A->Kind == EArgument::Object || A->Kind == EArgument::Any) return false;
		}
		return true;
	}

	TSharedRef<FJsonObject> ViewChanges(const FJsonObject& Before, const FJsonObject& After)
	{
		auto Out = MakeShared<FJsonObject>();
		for (const auto& Pair : Before.Values)
			if (!After.HasField(Pair.Key)) Out->SetField(Pair.Key,MakeShared<FJsonValueNull>());
		for (const auto& Pair : After.Values)
		{
			const auto Old = Before.TryGetField(Pair.Key);
			if (Old && Same(*Old,*Pair.Value)) continue;
			if (Old && Old->Type == EJson::Object && Pair.Value->Type == EJson::Object)
				Out->SetObjectField(Pair.Key,ViewChanges(*Old->AsObject(),*Pair.Value->AsObject()));
			else Out->SetField(Pair.Key,Pair.Value);
		}
		return Out;
	}

	void ApplyViewChanges(FJsonObject& View, const FJsonObject& Changes)
	{
		for (const auto& Pair : Changes.Values)
		{
			if (Pair.Value->IsNull()) { View.RemoveField(Pair.Key); continue; }
			const auto Old = View.TryGetField(Pair.Key);
			if (Old && Old->Type == EJson::Object && Pair.Value->Type == EJson::Object)
			{
				// The earlier version may still be in use by a widget.
				auto Inner = MakeShared<FJsonObject>(*Old->AsObject());
				ApplyViewChanges(*Inner,*Pair.Value->AsObject());
				View.SetObjectField(Pair.Key,Inner);
			}
			else View.SetField(Pair.Key,Pair.Value);
		}
	}
}

static TSharedPtr<FJsonValue> GameplayValueAt(const FESGData& Data, const FString& Path)
{
	const FJsonObject* O = Data.Object.Get();
	TArray<FString> Names;
	Path.ParseIntoArray(Names,TEXT("."),true);
	for (int32 I = 0; O && I + 1 < Names.Num(); ++I) O = ESG::Obj(*O,Names[I]);
	return O && Names.Num() ? O->TryGetField(Names.Last()) : nullptr;
}

FESGData UESGDataLibrary::ParseGameplayData(const FString& Json)
{
	FESGData Out;
	TSharedPtr<FJsonObject> Parsed;
	if (ESG::Decode(Json,Parsed)) Out.Object = Parsed;
	return Out;
}
bool UESGDataLibrary::HasGameplayData(const FESGData& Data, const FString& Path) { return Path.IsEmpty() ? Data.IsValid() : GameplayValueAt(Data,Path).IsValid(); }
int64 UESGDataLibrary::GetGameplayInteger(const FESGData& Data, const FString& Path, int64 Default)
{
	const auto V = GameplayValueAt(Data,Path);
	return V && V->Type == EJson::Number && FMath::IsFinite(V->AsNumber()) && FMath::Abs(V->AsNumber()) <= 9007199254740991. ? int64(V->AsNumber()) : Default;
}
double UESGDataLibrary::GetGameplayNumber(const FESGData& Data, const FString& Path, double Default)
{
	const auto V = GameplayValueAt(Data,Path);
	return V && V->Type == EJson::Number ? V->AsNumber() : Default;
}
bool UESGDataLibrary::GetGameplayFlag(const FESGData& Data, const FString& Path, bool Default)
{
	const auto V = GameplayValueAt(Data,Path);
	return V && V->Type == EJson::Boolean ? V->AsBool() : Default;
}
FString UESGDataLibrary::GetGameplayText(const FESGData& Data, const FString& Path, const FString& Default)
{
	const auto V = GameplayValueAt(Data,Path);
	return V && V->Type == EJson::String ? V->AsString() : Default;
}
TArray<FString> UESGDataLibrary::GetGameplayList(const FESGData& Data, const FString& Path)
{
	TArray<FString> Out;
	if (const auto V = GameplayValueAt(Data,Path); V && V->Type == EJson::Array)
		for (const auto& Item : V->AsArray())
		{
			if (Item && Item->Type == EJson::String) Out.Add(Item->AsString());
			else if (Item && Item->Type == EJson::Number) Out.Add(LexToString(int64(Item->AsNumber())));
		}
	return Out;
}
FESGData UESGDataLibrary::GetGameplayPart(const FESGData& Data, const FString& Path)
{
	FESGData Out;
	if (const auto V = GameplayValueAt(Data,Path); V && V->Type == EJson::Object) Out.Object = V->AsObject();
	return Out;
}
TArray<FESGData> UESGDataLibrary::GetGameplayParts(const FESGData& Data, const FString& Path)
{
	TArray<FESGData> Out;
	if (const auto V = GameplayValueAt(Data,Path); V && V->Type == EJson::Array)
		for (const auto& Item : V->AsArray())
			if (Item && Item->Type == EJson::Object) Out.AddDefaulted_GetRef().Object = Item->AsObject();
	return Out;
}
TArray<FString> UESGDataLibrary::GetGameplayKeys(const FESGData& Data, const FString& Path)
{
	TArray<FString> Out;
	const auto Part = Path.IsEmpty() ? Data : GetGameplayPart(Data,Path);
	if (!Part.IsValid()) return Out;
	ESG::JsonKeys(Part.Object->Values, Out);
	Out.Sort();
	return Out;
}
FString UESGDataLibrary::DescribeGameplayData(const FESGData& Data) { return Data.IsValid() ? ESG::SortedJson(*Data.Object) : FString(); }
