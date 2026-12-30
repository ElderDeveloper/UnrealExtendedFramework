// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"

// Effects and uses of the Gameplay editor. Their conditions have a language of their own, because an effect has to know
// at once when a label, another effect or an attribute changes. Whatever else an author asks is asked once, when the
// effect begins or the use is made.
namespace ESG::Content::Effects
{
	// ---- Words

	static TSharedPtr<FRow> Apply(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("effect_apply"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("effect inputs level"));
		// Whoever does this is the one it comes from.
		Out->SetStringField(TEXT("origin"),S.Speaks(TEXT("origin")) ? S.Who(A,TEXT("origin"),TEXT("origin")) : FString(TEXT("@issuer")));
		return Out;
	}
	static TSharedPtr<FRow> Remove(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("effect_remove"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		// An author who names an effect means it, also one that no cure takes away.
		Out->SetBoolField(TEXT("protected"),true);
		Ensure(*Out,TEXT("query")).SetArrayField(TEXT("effects"),{MakeShared<FJsonValueString>(Str(A,TEXT("effect")))});
		return Out;
	}
	static TSharedPtr<FRow> HasLabel(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("effect_labels"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("label"));
		Out->SetBoolField(TEXT("is"),true);
		return Out;
	}
	static TSharedPtr<FRow> IsLive(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("effect_stacks"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("effect"));
		Out->SetNumberField(TEXT("at_least"),1);
		return Out;
	}

	// ---- The language of effects

	/** True if every question in this condition is one that effects answer themselves. */
	static bool IsOwn(const FValue& V)
	{
		if (!V) return true;
		if (V->Type == EJson::Array) return !V->AsArray().ContainsByPredicate([](const FValue& Part) { return !IsOwn(Part); });
		if (V->Type != EJson::Object) return true;
		const FRow& Row = *V->AsObject();
		if (Row.HasField(TEXT("ask")))
		{
			const FString Ask = Str(Row,TEXT("ask"));
			if (Ask != TEXT("effect_labels") && Ask != TEXT("effect_live") && Ask != TEXT("attribute_amount")) return false;
		}
		for (const auto& Pair : Row.Values) if (!IsOwn(Pair.Value)) return false;
		return true;
	}
	/** The source is whoever applies it. For the runtime that is the origin, and a source is the thing that does it. */
	static FValue Role(const FString& Field, const FValue& V)
	{
		static const TSet<FString> Roles = {TEXT("of"),TEXT("whom"),TEXT("for")};
		return Roles.Contains(Field) && V && V->Type == EJson::String && V->AsString() == TEXT("source") ? MakeShared<FJsonValueString>(TEXT("origin")).ToSharedPtr() : V;
	}
	/** Whatever stands in an effect, with every question of the editor in the words of effects. */
	static FValue Own(const FValue& V)
	{
		if (!V) return V;
		if (V->Type == EJson::Array)
		{
			FList Out;
			for (const auto& Part : V->AsArray()) Out.Add(Own(Part));
			return MakeShared<FJsonValueArray>(Out);
		}
		if (V->Type != EJson::Object) return V;
		const FRow& Row = *V->AsObject();
		auto Out = MakeShared<FRow>();
		const FString Ask = Str(Row,TEXT("ask"));
		if (Ask.IsEmpty())
		{
			for (const auto& Pair : Row.Values) Out->SetField(FString(*Pair.Key),Role(FString(*Pair.Key),Own(Pair.Value)));
			return MakeShared<FJsonValueObject>(Out);
		}
		if (const auto Of = Row.TryGetField(TEXT("of")); Of && Str(Row,TEXT("of")) != TEXT("me")) Out->SetField(TEXT("of"),Role(TEXT("of"),Of));
		if (Ask == TEXT("effect_labels")) Copy(Row,*Out,TEXT("label"));
		else if (Ask == TEXT("effect_live")) Copy(Row,*Out,TEXT("effect"));
		else
		{
			Copy(Row,*Out,TEXT("attribute times plus"));
			for (const TCHAR* Bound : {TEXT("at_least"),TEXT("at_most")}) if (const auto Limit = Row.TryGetField(Bound)) Out->SetField(Bound,Own(Limit));
			if (const auto Same = Row.TryGetField(TEXT("is"))) for (const TCHAR* Bound : {TEXT("at_least"),TEXT("at_most")}) Out->SetField(Bound,Own(Same));
		}
		return MakeShared<FJsonValueObject>(Out);
	}
	/** What lasts has one number for its whole life. So a draw is made when it begins. */
	static FValue Drawn(const FValue& V)
	{
		if (!V) return V;
		if (V->Type == EJson::Array)
		{
			FList Out;
			for (const auto& Part : V->AsArray()) Out.Add(Drawn(Part));
			return MakeShared<FJsonValueArray>(Out);
		}
		if (V->Type != EJson::Object) return V;
		auto Out = MakeShared<FRow>();
		for (const auto& Pair : V->AsObject()->Values) Out->SetField(Pair.Key,Drawn(Pair.Value));
		if (Out->HasField(TEXT("random")) && !Out->HasField(TEXT("when"))) Out->SetStringField(TEXT("when"),TEXT("start"));
		return MakeShared<FJsonValueObject>(Out);
	}

	/** Groups in the words of the runtime. Nothing is stacked before the author has said by whom. */
	static void Stack(FRow& D, bool bWorn)
	{
		if (IsEmpty(*Obj(D,TEXT("stacking")),TEXT("by"))) { D.RemoveField(TEXT("stacking")); return; }
		FRow& Out = Ensure(D,TEXT("stacking"));
		// Two archers have a group each, and so do two rings that somebody wears.
		if (Str(Out,TEXT("by")) == TEXT("source") && !bWorn) Out.SetStringField(TEXT("by"),TEXT("origin"));
		if (IsEmpty(Out,TEXT("numbers"))) Out.SetStringField(TEXT("numbers"),TEXT("each"));
		if (Str(Out,TEXT("time")) == TEXT("shared")) Out.SetStringField(TEXT("time"),TEXT("together"));
		if (Str(Out,TEXT("rhythm")) == TEXT("on")) Out.SetStringField(TEXT("rhythm"),TEXT("keep"));
		else if (Str(Out,TEXT("rhythm")) == TEXT("again")) Out.SetStringField(TEXT("rhythm"),TEXT("restart"));
	}

	/** A list means that all of it has to hold. */
	static FValue Gate(const FValue& V)
	{
		if (!V || V->Type != EJson::Array) return Own(V);
		auto All = MakeShared<FRow>();
		All->SetField(TEXT("all"),Own(V));
		return MakeShared<FJsonValueObject>(All);
	}

	static void ReadEffect(FScribe& S, const FRow& Row, bool bWorn)
	{
		static const FVoice Living = {{TEXT("me"),TEXT("@effect.owner")},{TEXT("target"),TEXT("@effect.owner")},{TEXT("source"),TEXT("@effect.origin")}};
		const FString Id = Str(Row,TEXT("effect_id"));
		S.At(TEXT("effect_def"),Id);
		FRow& D = S.Define(TEXT("effect"),Id,Row);
		Copy(Row,D,TEXT("title description icon tags lifetime final_tick shows display seen_by"));
		for (const TCHAR* Field : {TEXT("seconds"),TEXT("period"),TEXT("while_active"),TEXT("on_tick"),TEXT("stacking"),TEXT("reacts"),TEXT("alters"),TEXT("starts"),TEXT("calculates")})
		{
			if (IsEmpty(Row,Field)) continue;
			// These parts are looked at again and again. Another feature cannot tell an effect when its answer changes.
			if (!IsOwn(Row.TryGetField(Field))) S.Refuse(TEXT("asks_another_feature"),Field);
			const auto Said = Own(Row.TryGetField(Field));
			D.SetField(Field,FCString::Strcmp(Field,TEXT("while_active")) == 0 ? Drawn(Said) : Said);
		}
		if (Obj(D,TEXT("stacking"))) Stack(D,bWorn);
		if (const auto* Needs = Obj(Row,TEXT("needs")))
		{
			FScribe::FInside In(S,TEXT("needs"));
			for (const auto& Pair : Needs->Values)
			{
				if (IsEmpty(*Needs,*Pair.Key)) continue;
				FRow& Mine = Ensure(D,TEXT("needs"));
				const FString Name = FString(*Pair.Key) == TEXT("to_stay") ? FString(TEXT("to_last")) : FString(*Pair.Key);
				const bool bGate = Name == TEXT("to_start") || Name == TEXT("to_work") || Name == TEXT("to_last");
				if (Name != FString(*Pair.Key)) S.Part(TEXT("needs.") + Name,FString(*Pair.Key));
				if (IsOwn(Pair.Value)) Mine.SetField(Name,bGate ? Gate(Pair.Value) : Own(Pair.Value));
				else if (FString(*Pair.Key) != TEXT("to_start")) S.Refuse(TEXT("asks_another_feature"),FString(*Pair.Key));
				else if (const auto When = S.WhenIn(*Needs,TEXT("to_start"),Living))
				{
					Mine.SetObjectField(TEXT("asks"),When);
					S.Part(TEXT("needs.asks"),TEXT("to_start"));
				}
			}
		}
		for (const TCHAR* Field : {TEXT("at_once"),TEXT("protected"),TEXT("ends_on_death")}) if (Num(Row,Field) != 0) D.SetBoolField(Field,true);
		FList Labels;
		for (int32 I = 0; I < Arr(Row,TEXT("gives")).Num(); ++I)
		{
			const FRow& Given = *Arr(Row,TEXT("gives"))[I]->AsObject();
			if (Given.HasField(TEXT("label"))) Labels.Add(Given.TryGetField(TEXT("label")));
			else S.Refuse(TEXT("only_labels"),FString::Printf(TEXT("gives[%d]"),I));
		}
		if (Labels.Num()) D.SetArrayField(TEXT("labels"),Labels);
	}

	static void Read(FScribe& S)
	{
		// What somebody wears gives an effect of its own for each thing.
		TSet<FString> Worn;
		for (const auto& Item : S.Rows(TEXT("item_def")))
			for (const auto& Gift : Arr(*Item,TEXT("gives"))) if (Gift->Type == EJson::Object) Worn.Add(Str(*Gift->AsObject(),TEXT("effect")));
		// An effect that another one needs as its child comes first. So do those that it may start.
		TSet<FString> Done;
		TFunction<void(const FString&)> Visit = [&](const FString& Id)
		{
			const auto* Row = S.Find(TEXT("effect_def"),TEXT("effect_id"),Id);
			if (!Row || Done.Contains(Id)) return;
			Done.Add(Id);
			for (const auto& Child : Arr(*Row,TEXT("starts"))) if (Child->Type == EJson::Object) Visit(Str(*Child->AsObject(),TEXT("effect")));
			ReadEffect(S,*Row,Worn.Contains(Id));
		};
		for (const auto& Row : S.Rows(TEXT("effect_def"))) Visit(Str(*Row,TEXT("effect_id")));
		static const FVoice Using = {{TEXT("me"),TEXT("@use.owner")},{TEXT("target"),TEXT("@use.target")}};
		for (const auto& Row : S.Rows(TEXT("effect_use_def")))
		{
			const FString Id = Str(*Row,TEXT("effect_use_id"));
			S.At(TEXT("effect_use_def"),Id);
			FRow& D = S.Define(TEXT("use"),Id,*Row);
			Copy(*Row,D,TEXT("title description icon tags rest_effect rest_label"));
			FList Costs;
			for (int32 I = 0; I < Arr(*Row,TEXT("costs")).Num(); ++I)
			{
				const auto& Cost = Arr(*Row,TEXT("costs"))[I];
				const double Amount = Cost->Type == EJson::Object ? Num(*Cost->AsObject(),TEXT("amount")) : 0;
				if (FMath::Frac(Amount) != 0) S.Refuse(TEXT("whole_number"),FString::Printf(TEXT("costs[%d].amount"),I));
				// What costs nothing is no price.
				if (Amount > 0) { S.Part(FString::Printf(TEXT("costs[%d]"),Costs.Num()),FString::Printf(TEXT("costs[%d]"),I)); Costs.Add(Cost); }
			}
			if (Costs.Num()) D.SetArrayField(TEXT("costs"),Costs);
			if (Num(*Row,TEXT("must_be_given")) != 0) D.SetBoolField(TEXT("must_be_given"),true);
			const auto Only = Row->TryGetField(TEXT("only_when"));
			if (!IsEmpty(*Row,TEXT("only_when")))
			{
				if (IsOwn(Only)) D.SetField(TEXT("only_when"),Gate(Only));
				else if (const auto When = S.WhenIn(*Row,TEXT("only_when"),Using)) { D.SetObjectField(TEXT("asks"),When); S.Part(TEXT("asks"),TEXT("only_when")); }
			}
			FList Hits;
			for (const auto& V : Arr(*Row,TEXT("effects")))
			{
				auto Hit = Clone(*V->AsObject());
				if (Str(*Hit,TEXT("of"),TEXT("me")) == TEXT("me")) Hit->RemoveField(TEXT("of"));
				Hits.Add(Own(MakeShared<FJsonValueObject>(Hit)));
			}
			D.SetArrayField(TEXT("effects"),Hits);
		}
	}

	// ---- In a scope

	static bool InstallEffects(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("effect"),R.Id);
			return Do(C,TEXT("effect_define"),*Body);
		});
	}
	static bool InstallUses(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			const auto* Old = Held(*C.Root,TEXT("effects"),TEXT("actions"),R.Id);
			Body->SetStringField(TEXT("use"),R.Id);
			Body->SetNumberField(TEXT("version"),Old ? Int(*Old,TEXT("version")) + 1 : 1);
			return Do(C,TEXT("effect_use_def"),*Body);
		});
	}
}

void RegisterESGEffectContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Effects;
	FReader Reader;
	Reader.Tables = TEXT("effect_def(effect_id):tags,seconds,period,while_active,on_tick,gives,stacking,needs,reacts,alters,starts,calculates,shows,display effect_use_def(effect_use_id):tags,costs,effects,only_when");
	Reader.Names = TEXT("effect:effect_def:effect effects:effect_def:effect rest_effect:effect_def:effect");
	Reader.Read = &Own::Read;
	FKind Effect;
	Effect.Name = TEXT("effect");
	Effect.Order = 30;
	Effect.Install = &Own::InstallEffects;
	Effect.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("effects"),TEXT("catalog"),Id) != nullptr; };
	Effect.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("effect_rename"),{{TEXT("effect"),From},{TEXT("to"),To}}); };
	Effect.Remove = [](FESGContext& C, const FString& Id) { return Do(C,TEXT("effect_define"),{{TEXT("effect"),Id}},TEXT("remove")); };
	FKind Use;
	Use.Name = TEXT("use");
	Use.Order = 31;
	Use.Install = &Own::InstallUses;
	Use.Has = [](const FJsonObject& Root, const FString& Id) { return Held(Root,TEXT("effects"),TEXT("actions"),Id) != nullptr; };
	Use.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("effect_use_def"),{{TEXT("use"),To},{TEXT("was"),From}}); };
	Use.Remove = [](FESGContext& C, const FString& Id) { return Do(C,TEXT("effect_use_def"),{{TEXT("use"),Id}},TEXT("remove")); };
	Reader.Kinds = {Effect,Use};
	Reader.Actions = {{TEXT("effect_apply"),&Own::Apply},{TEXT("effect_remove"),&Own::Remove}};
	Reader.Questions = {{TEXT("effect_labels"),&Own::HasLabel},{TEXT("effect_live"),&Own::IsLive}};
	Register(TEXT("effects"),Reader);
}
