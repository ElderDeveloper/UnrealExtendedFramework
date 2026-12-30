// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"

// Items, containers and recipes of the Gameplay editor, and the words of Items in the steps and conditions of authors.
namespace ESG::Content::Items
{
	// ---- Words

	static TSharedPtr<FRow> Give(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("item_give"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("item count quality state"));
		return Out;
	}
	static TSharedPtr<FRow> Take(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("item_take"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("item count"));
		return Out;
	}
	static TSharedPtr<FRow> Count(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("item_count"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("item tag"));
		return Out;
	}
	static TSharedPtr<FRow> Room(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("item_room"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("item"));
		return Out;
	}

	// ---- Definitions

	/** What a fee is paid with: the item called coin, or one with the tag currency. The editor counts with the same. */
	static FString Money(FScribe& S)
	{
		if (S.Find(TEXT("item_def"),TEXT("item_id"),TEXT("coin"))) return TEXT("coin");
		for (const auto& Row : S.Rows(TEXT("item_def")))
			for (const auto& Tag : Arr(*Row,TEXT("tags"))) if (Tag->AsString() == TEXT("currency")) return Str(*Row,TEXT("item_id"));
		return {};
	}

	static void ReadItem(FScribe& S, const FRow& Row)
	{
		// Whoever uses an item runs its steps. "target" is what the use was aimed at.
		static const FVoice Using = {{TEXT("me"),TEXT("@use.owner")},{TEXT("target"),TEXT("@use.target")}};
		const FString Id = Str(Row,TEXT("item_id"));
		S.At(TEXT("item_def"),Id);
		FRow& D = S.Define(TEXT("item"),Id,Row);
		Copy(Row,D,TEXT("title description icon max_stack weight value width height also_fills most_owned turns_into inner tags"));
		// Whatever is not square can be turned.
		if (Num(Row,TEXT("width"),1) != Num(Row,TEXT("height"),1)) D.SetBoolField(TEXT("rotate"),true);
		if (const FString Stays = Str(Row,TEXT("stays"),TEXT("free")); Stays != TEXT("free")) D.SetStringField(TEXT("stays"),Stays == TEXT("player") ? TEXT("owner") : Stays);
		if (Row.HasField(TEXT("lasts"))) D.SetNumberField(TEXT("lasts"),FMath::Max<int64>(1,Ms(Num(Row,TEXT("lasts")))));
		FList Gives;
		for (const auto& V : Arr(Row,TEXT("gives")))
		{
			auto Grant = Clone(*V->AsObject());
			if (Grant->HasField(TEXT("in")))
			{
				// What stands in the world belongs to nobody, so it can give nobody anything.
				FList In = Arr(*Grant,TEXT("in"));
				if (In.RemoveAll([](const FValue& Role) { return Role->AsString() == TEXT("placed"); })) S.Miss(TEXT("belongs_to_nobody"),TEXT("gives"));
				if (In.IsEmpty()) continue;
				Grant->SetArrayField(TEXT("in"),In);
			}
			if (const auto* Level = Obj(*Grant,TEXT("level")))
			{
				// Either the first level and so many more, or a level that each copy has of its own.
				if (!Level->HasField(TEXT("state")) && !Level->HasField(TEXT("trait")) && !Level->HasField(TEXT("of"))) Grant->SetNumberField(TEXT("level"),1 + Num(*Level,TEXT("plus")));
				else if (Level->HasField(TEXT("state")))
				{
					FRow& Field = Ensure(Ensure(D,TEXT("fields")),Str(*Level,TEXT("state")));
					Field.SetStringField(TEXT("type"),TEXT("int"));
					Field.SetNumberField(TEXT("default"),1);
				}
			}
			Gives.Add(MakeShared<FJsonValueObject>(Grant));
		}
		if (Gives.Num()) D.SetArrayField(TEXT("gives"),Gives);
		if (const auto* Traits = Obj(Row,TEXT("traits")))
			for (const auto& Pair : Traits->Values)
			{
				// Optional typed state from the editor catalog. Item definitions
				// validate these fields in the same way as native item_define.
				if (Pair.Key == TEXT("copy_fields") && Pair.Value->Type == EJson::Object)
				{
					FRow& Fields = Ensure(D,TEXT("fields"));
					for (const auto& Field : Pair.Value->AsObject()->Values)
						Fields.SetField(Field.Key,Clone(Field.Value));
					continue;
				}
				if (Pair.Key != TEXT("use")) { Ensure(D,TEXT("data")).SetField(Pair.Key,Clone(Pair.Value)); continue; }
				FScribe::FInside In(S,TEXT("traits"));
				if (const FList Steps = S.StepsIn(*Traits,TEXT("use"),Using); Steps.Num()) D.SetArrayField(TEXT("use"),Steps);
				S.Part(TEXT("use"),TEXT("use"));
			}
	}

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("item_container_def")))
		{
			const FString Id = Str(*Row,TEXT("item_container_def_id"));
			S.At(TEXT("item_container_def"),Id);
			FRow& D = S.Define(TEXT("container"),Id,*Row);
			Copy(*Row,D,TEXT("title role columns max_weight accepts slot_names stack_limit"));
			// Places with a name say themselves how many there are.
			if (IsEmpty(*Row,TEXT("slot_names"))) Copy(*Row,D,TEXT("slots"));
			if (Num(*Row,TEXT("joins"),1) == 0) D.SetBoolField(TEXT("joins"),false);
			if (Num(*Row,TEXT("binds")) != 0) D.SetBoolField(TEXT("binds"),true);
			if (Str(*Row,TEXT("takes")) == TEXT("server")) D.SetStringField(TEXT("deposits"),TEXT("none"));
		}
		// What something turns into has to be there before.
		TSet<FString> Done;
		TFunction<void(const FString&)> Visit = [&](const FString& Id)
		{
			const auto* Row = S.Find(TEXT("item_def"),TEXT("item_id"),Id);
			if (!Row || Done.Contains(Id)) return;
			Done.Add(Id);
			if (Row->HasField(TEXT("turns_into"))) Visit(Str(*Row,TEXT("turns_into")));
			ReadItem(S,*Row);
		};
		for (const auto& Row : S.Rows(TEXT("item_def"))) Visit(Str(*Row,TEXT("item_id")));
		const FString Coin = Money(S);
		static const FVoice Working = {{TEXT("me"),TEXT("@issuer")}};
		for (const auto& Row : S.Rows(TEXT("item_recipe_def")))
		{
			const FString Id = Str(*Row,TEXT("item_recipe_id"));
			S.At(TEXT("item_recipe_def"),Id);
			FRow& D = S.Define(TEXT("recipe"),Id,*Row);
			Copy(*Row,D,TEXT("title"));
			// One kind of station is one route, and its work waits in one line.
			const FString Station = Flat(Str(*Row,TEXT("station")),TEXT("anywhere"));
			for (const TCHAR* Field : {TEXT("route"),TEXT("lane")}) D.SetStringField(Field,Station);
			FList Price = Arr(*Row,TEXT("inputs"));
			S.Part(TEXT("price"),TEXT("inputs"));
			if (const double Fee = Num(*Row,TEXT("fee")); Fee > 0)
			{
				if (Coin.IsEmpty() || FMath::Frac(Fee) != 0) S.Refuse(Coin.IsEmpty() ? TEXT("no_currency") : TEXT("whole_number"),TEXT("fee"));
				S.Part(FString::Printf(TEXT("price[%d]"),Price.Num()),TEXT("fee"));
				auto Line = MakeShared<FRow>();
				Line->SetStringField(TEXT("item"),Coin);
				Line->SetNumberField(TEXT("count"),Fee);
				Price.Add(MakeShared<FJsonValueObject>(Line));
			}
			if (Price.IsEmpty()) S.Refuse(TEXT("no_price"),TEXT("inputs"));
			D.SetArrayField(TEXT("price"),Price);
			FList Makes = Arr(*Row,TEXT("makes"));
			if (Makes.IsEmpty()) S.Refuse(TEXT("no_product"),TEXT("makes"));
			else
			{
				S.Part(TEXT("output"),TEXT("makes[0]"));
				D.SetField(TEXT("output"),Makes[0]);
				Makes.RemoveAt(0);
				if (Makes.Num()) D.SetArrayField(TEXT("byproducts"),Makes);
				for (int32 I = 0; I < Makes.Num(); ++I) S.Part(FString::Printf(TEXT("byproducts[%d]"),I),FString::Printf(TEXT("makes[%d]"),I + 1));
			}
			D.SetNumberField(TEXT("duration"),Ms(Num(*Row,TEXT("seconds"))));
			if (const auto When = S.WhenIn(*Row,TEXT("only_when"),Working)) { D.SetObjectField(TEXT("only_when"),When); S.Part(TEXT("only_when"),TEXT("only_when")); }
			if (Str(*Row,TEXT("policy"),TEXT("reserve")) != TEXT("reserve")) S.Miss(TEXT("reserves_instead"),TEXT("policy"));
		}
	}

	// ---- In a scope

	static bool InstallContainers(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("kind"),R.Id);
			Body->SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("items"),TEXT("kinds"),R.Id));
			return Do(C,TEXT("item_container_define"),*Body);
		});
	}
	/** Items that a world knows already change together, in one release. */
	static bool Release(FESGContext& C, FList Updates)
	{
		const auto* State = Obj(*C.Root,TEXT("items"));
		FRow Next;
		Next.SetNumberField(TEXT("revision"),State ? Int(*State,TEXT("catalog_revision")) : 0);
		Next.SetArrayField(TEXT("updates"),MoveTemp(Updates));
		return Do(C,TEXT("item_migrate"),Next);
	}
	static bool InstallItems(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		FList Updates;
		for (At = 0; At < All.Num(); ++At)
		{
			const FString& Id = All[At]->Id;
			const auto Body = All[At]->Body();
			Body->SetStringField(TEXT("item"),Id);
			const auto* Old = Held(*C.Root,TEXT("items"),TEXT("catalog"),Id);
			if (!Old)
			{
				if (!Do(C,TEXT("item_define"),*Body)) return false;
				continue;
			}
			if (Same(FJsonValueObject(MakeShared<FRow>(*Old)),FJsonValueObject(Body))) continue;
			auto Update = MakeShared<FRow>();
			Update->SetStringField(TEXT("item"),Id);
			Update->SetObjectField(TEXT("define"),Body);
			Updates.Add(MakeShared<FJsonValueObject>(Update));
		}
		// The release does not say which of them it refuses.
		At = All.Num() == 1 ? 0 : INDEX_NONE;
		return Updates.IsEmpty() || Release(C,Updates);
	}
	static bool InstallRecipes(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		return Each(C,All,At,[](FESGContext& C, const FRecord& R)
		{
			const auto Body = R.Body();
			Body->SetStringField(TEXT("recipe"),R.Id);
			Body->SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("items"),TEXT("recipes"),R.Id));
			return Do(C,TEXT("item_recipe"),*Body);
		});
	}
	static FList One(const FString& Item, const TCHAR* Field, const FValue& V)
	{
		auto Update = MakeShared<FRow>();
		Update->SetStringField(TEXT("item"),Item);
		Update->SetField(Field,V);
		return {MakeShared<FJsonValueObject>(Update)};
	}
	template <int32 Family> static bool Has(const FJsonObject& Root, const FString& Id)
	{
		static const TCHAR* Families[] = {TEXT("kinds"),TEXT("catalog"),TEXT("recipes")};
		return Held(Root,TEXT("items"),Families[Family],Id) != nullptr;
	}
}

void RegisterESGItemContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Items;
	FReader Reader;
	Reader.Tables = TEXT("item_container_def(item_container_def_id):accepts,slot_names item_def(item_id):also_fills,gives,tags,traits item_recipe_def(item_recipe_id):inputs,makes,only_when");
	Reader.Names = TEXT("item:item_def:item turns_into:item_def:item stock_item:item_def:item makes:item_def:item inner:item_container_def:container");
	Reader.Read = &Own::Read;
	FKind Containers;
	Containers.Name = TEXT("container");
	Containers.Order = 40;
	Containers.Install = &Own::InstallContainers;
	Containers.Has = &Own::Has<0>;
	Containers.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("item_container_define"),{{TEXT("kind"),To},{TEXT("was"),From}}); };
	Containers.Remove = [](FESGContext& C, const FString& Id) { return Do(C,TEXT("item_container_define"),{{TEXT("kind"),Id}},TEXT("remove")); };
	FKind Things;
	Things.Name = TEXT("item");
	Things.Order = 41;
	Things.Install = &Own::InstallItems;
	Things.Has = &Own::Has<1>;
	Things.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Own::Release(C,Own::One(From,TEXT("renamed"),MakeShared<FJsonValueString>(To))); };
	Things.Remove = [](FESGContext& C, const FString& Id) { return Own::Release(C,Own::One(Id,TEXT("remove"),MakeShared<FJsonValueBoolean>(true))); };
	FKind Recipes;
	Recipes.Name = TEXT("recipe");
	Recipes.Order = 42;
	Recipes.Install = &Own::InstallRecipes;
	Recipes.Has = &Own::Has<2>;
	Recipes.Rename = [](FESGContext& C, const FString& From, const FString& To)
	{
		FRow Step;
		Step.SetStringField(TEXT("recipe"),To);
		Step.SetStringField(TEXT("was"),From);
		Step.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("items"),TEXT("recipes"),From));
		return Do(C,TEXT("item_recipe"),Step);
	};
	Recipes.Remove = [](FESGContext& C, const FString& Id)
	{
		FRow Gone;
		Gone.SetStringField(TEXT("recipe"),Id);
		Gone.SetNumberField(TEXT("revision"),RevisionOf(*C.Root,TEXT("items"),TEXT("recipes"),Id));
		Gone.SetBoolField(TEXT("remove"),true);
		return Do(C,TEXT("item_recipe"),Gone);
	};
	Reader.Kinds = {Containers,Things,Recipes};
	Reader.Actions = {{TEXT("item_give"),&Own::Give},{TEXT("item_take"),&Own::Take}};
	Reader.Questions = {{TEXT("item_count"),&Own::Count},{TEXT("item_tagged"),&Own::Count},{TEXT("item_room"),&Own::Room}};
	Register(TEXT("items"),Reader);
}
