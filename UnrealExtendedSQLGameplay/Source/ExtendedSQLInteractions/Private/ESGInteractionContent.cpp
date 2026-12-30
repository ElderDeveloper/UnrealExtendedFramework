// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"

// Objects of the Gameplay editor and what players can do with them. The level registers its objects with these
// definitions and measures who is near enough.
namespace ESG::Content::Objects
{
	/** The things that an object holds, as one of its values. */
	static const TCHAR* Stock = TEXT("stock");
	/** While a verb of this object runs, its author means this very one. */
	static FString Itself(const FString& Id) { return TEXT("object/") + Id; }

	// ---- Words

	/** An author names a kind of object, and means every one that the level has. */
	static TSharedPtr<FRow> Set(FScribe& S, const FRow& A)
	{
		const FString Id = Str(A,TEXT("object"));
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("interaction_set"));
		if (S.Speaks(*Itself(Id))) Out->SetStringField(TEXT("object"),S.Who(FRow(),TEXT("object"),*Itself(Id)));
		else Out->SetStringField(TEXT("definition"),Id);
		Copy(A,*Out,TEXT("state"));
		return Out;
	}

	// ---- Definitions

	/** The IDs in a column such as states, and under which name each of them was known before. */
	static FList Names(const FRow& Row, const TCHAR* Column, FRow& Was)
	{
		FList Out;
		for (const auto& V : Arr(Row,Column))
		{
			if (V->Type != EJson::Object) continue;
			const FString Id = Str(*V->AsObject(),TEXT("id"));
			Out.Add(MakeShared<FJsonValueString>(Id));
			for (const auto& Old : Arr(*V->AsObject(),TEXT("was"))) Ensure(Was,Column).SetStringField(Old->AsString(),Id);
		}
		return Out;
	}
	static FValue Step(const TSharedRef<FRow>& Row) { return MakeShared<FJsonValueObject>(Row); }

	/** Nothing happens before the last part is used in time. Then everything does, once for all of them: the steps of the
	 * verb that was the last one, and the way to its state, or to the first other one that the object has. */
	static void UseTogether(FScribe& S, const FRow& Object, const FRow& Row, FRow& N, FList Steps)
	{
		auto Turn = [](const FString& State)
		{
			auto Out = MakeShared<FRow>();
			Out->SetStringField(TEXT("do"),TEXT("interaction_set"));
			Out->SetStringField(TEXT("object"),TEXT("@use.object"));
			Out->SetStringField(TEXT("state"),State);
			return Step(Out);
		};
		N.RemoveField(TEXT("next"));
		if (Int(Row,TEXT("stock"))) S.Miss(TEXT("only_a_single_use"),TEXT("stock"));
		FList Way;
		if (!IsEmpty(Row,TEXT("to_state"))) Way.Add(Turn(Str(Row,TEXT("to_state"))));
		else
			for (int32 I = Arr(Row,TEXT("from_states")).Num() - 1; I >= 0; --I)
			{
				const FString From = Arr(Row,TEXT("from_states"))[I]->AsString();
				const auto* Other = Arr(Object,TEXT("states")).FindByPredicate([&](const FValue& V) { return V->Type == EJson::Object && Str(*V->AsObject(),TEXT("id")) != From; });
				const FList Then = Other ? FList{Turn(Str(*(*Other)->AsObject(),TEXT("id")))} : FList();
				if (Way.IsEmpty() || (Then.Num() && Json(*Then[0]->AsObject()) == Json(*Way[0]->AsObject()))) { Way = Then; continue; }
				auto Is = MakeShared<FRow>();
				Is->SetStringField(TEXT("ask"),TEXT("interaction_read"));
				Is->SetStringField(TEXT("object"),TEXT("@use.object"));
				Is->SetStringField(TEXT("field"),TEXT("state"));
				Is->SetStringField(TEXT("is"),From);
				Way = {Branch(Is,Then,Way)};
			}
		Steps.Append(Way);
		const FRow& Together = *Obj(Object,TEXT("together"));
		auto Count = MakeShared<FRow>();
		Count->SetStringField(TEXT("do"),TEXT("interaction_contribute"));
		Count->SetStringField(TEXT("group"),TEXT("@use.{object}_together"));
		Count->SetStringField(TEXT("attempt"),TEXT("@use.attempt"));
		Count->SetStringField(TEXT("endpoint"),TEXT("@use.object"));
		Copy(Row,*Count,TEXT("pair>part"));
		Count->SetNumberField(TEXT("required"),FMath::Max(1,Arr(Together,TEXT("parts")).Num()));
		Count->SetNumberField(TEXT("window"),FMath::Max<int64>(1,Ms(Num(Together,TEXT("within"),10))));
		if (Steps.Num()) Count->SetArrayField(TEXT("actions"),Steps);
		N.SetArrayField(TEXT("actions"),{Step(Count)});
	}

	static void ReadVerb(FScribe& S, const FRow& Object, const FRow& Row, FRow& N)
	{
		const FString Id = Str(Object,TEXT("interaction_kind_id"));
		const FVoice Using = {{TEXT("me"),TEXT("@use.holder")},{Itself(Id),TEXT("@use.object")}};
		Copy(Row,N,TEXT("title>prompt part from_states>states to_state>next chance"));
		N.SetNumberField(TEXT("order"),Int(Row,TEXT("sort")));
		// Every key has a prompt of its own.
		if (!IsEmpty(Row,TEXT("input"))) N.SetStringField(TEXT("slot"),Flat(Str(Row,TEXT("input")),TEXT("use")));
		if (Str(Row,TEXT("gesture")) == TEXT("hold"))
		{
			const int64 Hold = Ms(Num(Row,TEXT("seconds")));
			N.SetNumberField(TEXT("hold"),Hold);
			// A claim lives for thirty seconds. A longer one needs its time and a moment to let go.
			if (Hold >= 20000) N.SetNumberField(TEXT("ttl"),Hold + 10000);
		}
		if (const auto Only = S.WhenIn(Row,TEXT("only_when"),Using))
		{
			N.SetObjectField(TEXT("ready_when"),Only);
			// A player sees what is missing, unless another verb of the same key is open.
			for (const TCHAR* Shown : {TEXT("block"),TEXT("fallback")}) N.SetBoolField(Shown,true);
			N.SetStringField(TEXT("reason"),TEXT("condition"));
		}
		FList Steps = S.StepsIn(Row,TEXT("actions"),Using);
		if (!IsEmpty(Row,TEXT("pair")) && Obj(Object,TEXT("together"))) return UseTogether(S,Object,Row,N,Steps);
		const int64 Change = Int(Row,TEXT("stock"));
		if (Change > 0)
		{
			Ensure(N,TEXT("set")).SetNumberField(Stock,Change);
			N.SetBoolField(TEXT("restock"),true);
		}
		if (Change < 0)
		{
			FRow& Take = Ensure(N,TEXT("stock"));
			Take.SetStringField(TEXT("value"),Stock);
			Take.SetNumberField(TEXT("take"),-Change);
			Copy(Row,Take,TEXT("when_empty>empty"));
			if (!IsEmpty(Object,TEXT("stock_item")))
			{
				auto Give = MakeShared<FRow>();
				Give->SetStringField(TEXT("do"),TEXT("item_give"));
				Copy(Object,*Give,TEXT("stock_item>item"));
				Give->SetNumberField(TEXT("count"),-Change);
				Steps.Append(S.Steps(MakeShared<FJsonValueArray>(FList{Step(Give)}),Using));
			}
		}
		else if (!IsEmpty(Row,TEXT("when_empty"))) S.Miss(TEXT("takes_nothing"),TEXT("when_empty"));
		if (!IsEmpty(Row,TEXT("pair"))) S.Miss(TEXT("no_use_together"),TEXT("pair"));
		if (Steps.Num()) N.SetArrayField(TEXT("actions"),Steps);
	}

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("interaction_kind")))
		{
			const FString Id = Str(*Row,TEXT("interaction_kind_id"));
			S.At(TEXT("interaction_kind"),Id);
			FRow& D = S.Define(TEXT("object"),Id,*Row);
			FRow Was;
			Copy(*Row,D,TEXT("starts>state slots>capacity reach on_remove"));
			for (const TCHAR* Column : {TEXT("states"),TEXT("parts")})
			{
				if (const FList All = Names(*Row,Column,Was); All.Num()) D.SetArrayField(Column,All);
				S.Part(Column,Column);
			}
			S.Part(TEXT("state"),TEXT("starts"));
			if (!IsEmpty(*Row,TEXT("stock_item")) || Num(*Row,TEXT("stock_count")))
			{
				Ensure(D,TEXT("types")).SetStringField(Stock,TEXT("integer"));
				Ensure(D,TEXT("values")).SetNumberField(Stock,Int(*Row,TEXT("stock_count")));
				D.SetArrayField(TEXT("public"),{MakeShared<FJsonValueString>(Stock)});
			}
			FRow& Verbs = Ensure(D,TEXT("verbs"));
			for (const FRow* Verb : S.Of(TEXT("interaction_verb"),TEXT("interaction_kind_id"),Id))
			{
				const FString Name = Str(*Verb,TEXT("interaction_verb_id"));
				S.At(TEXT("interaction_verb"),Id + TEXT("/") + Name);
				S.Part(TEXT("verbs.") + Name);
				S.Part(TEXT("verbs.") + Name + TEXT(".states"),TEXT("from_states"));
				S.Part(TEXT("verbs.") + Name + TEXT(".next"),TEXT("to_state"));
				ReadVerb(S,*Row,*Verb,Ensure(Verbs,Name));
				for (const auto& Old : Arr(*Verb,TEXT("was"))) Ensure(Was,TEXT("verbs")).SetStringField(Old->AsString(),Name);
			}
			S.At(TEXT("interaction_kind"),Id);
			if (Verbs.Values.IsEmpty()) S.Refuse(TEXT("no_verbs"));
			if (Was.Values.Num()) D.SetObjectField(TEXT("_was"),Clone(Was));
		}
	}

	// ---- Into a scope

	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			const auto Names = Obj(*Body,TEXT("_was")) ? Clone(*Obj(*Body,TEXT("_was"))) : MakeShared<FRow>();
			Body->RemoveField(TEXT("_was"));
			Body->SetStringField(TEXT("definition"),R.Id);
			const FRow* Old = Held(*C.Root,TEXT("interactions"),TEXT("definitions"),R.Id);
			Body->SetNumberField(TEXT("revision"),Old ? Int(*Old,TEXT("revision")) : 0);
			// Objects in this save go from their old states, parts and verbs to the new ones.
			if (Old)
				for (const auto& Group : Names->Values)
				{
					const FRow* Then = Obj(*Old,FString(*Group.Key));
					for (const auto& Pair : Group.Value->AsObject()->Values)
					{
						auto Has = [&](const FRow& Shape, const FRow* Keys) { return Keys ? Keys->HasField(FString(*Pair.Key)) : Arr(Shape,*Group.Key).ContainsByPredicate([&](const FValue& V) { return V->AsString() == FString(*Pair.Key); }); };
						if (Has(*Old,Then) && !Has(*Body,Obj(*Body,FString(*Group.Key)))) Ensure(Ensure(*Body,TEXT("renames")),FString(*Group.Key)).SetField(FString(*Pair.Key),Pair.Value);
					}
				}
			return Do(C,TEXT("interaction_define"),*Body);
		});
	}
}

void RegisterESGInteractionContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Objects;
	FReader Reader;
	Reader.Tables = TEXT("interaction_kind(interaction_kind_id):states,parts,together interaction_verb(interaction_kind_id,interaction_verb_id):from_states,only_when,actions");
	Reader.Names = TEXT("object:interaction_kind:object");
	Reader.Read = &Own::Read;
	FKind Object;
	Object.Name = TEXT("object");
	Object.Order = 100;
	Object.Install = &Own::Install;
	Object.Rename = [](FESGContext& C, const FString& From, const FString& To)
	{
		FRow Step;
		Step.SetStringField(TEXT("definition"),To);
		Step.SetStringField(TEXT("was"),From);
		Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("interactions"),TEXT("definitions"),From));
		return Do(C,TEXT("interaction_define"),Step);
	};
	Object.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("interactions"),TEXT("definitions"),Id) != nullptr; };
	Object.Remove = [](FESGContext& C, const FString& Id)
	{
		FRow Step;
		Step.SetStringField(TEXT("definition"),Id);
		Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("interactions"),TEXT("definitions"),Id));
		Step.SetBoolField(TEXT("close"),true);
		return Do(C,TEXT("interaction_define"),Step);
	};
	Reader.Kinds = {Object};
	Reader.Actions = {{TEXT("object_set"),&Own::Set}};
	Register(TEXT("interactions"),Reader);
}
