// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Included inside ESGItems. A host applies one catalog release after loading
// storage and before accepting inputs. The Rules transaction covers all rows.

static bool ValidateStoredItems(FStore& S)
{
	auto& C=S.C;
	for (const TCHAR* Key : {TEXT("holds"),TEXT("pins"),TEXT("generations"),TEXT("jobs"),TEXT("payloads"),TEXT("attempts"),TEXT("recipes"),TEXT("grants")})
	{
		if (!S.State.HasField(Key)) continue;
		const auto* Group=Obj(S.State,Key);
		if (!Group) return C.Fail(TEXT("invalid_inventory"));
		if (FString(Key)==TEXT("generations")) continue;
		for (const auto& Row : Group->Values)
			if (!World::AsRow(Row.Value)) return C.Fail(TEXT("invalid_inventory"));
	}
	TSet<FString> Verified;
	for (const auto& Row : S.Catalog.Values)
	{
		const auto* D=World::AsRow(Row.Value);
		if (!D || Str(*D,TEXT("item"))!=Row.Key) return C.Fail(TEXT("missing_definition"));
		if (!ValidateDefinition(S,*D)) return false;
		// Even a retired definition can have a pending expiry.
		FString Next=Row.Key;
		TSet<FString> Path;
		while (!Next.IsEmpty() && !Verified.Contains(Next))
		{
			const auto* Definition=Obj(S.Catalog,Next);
			if (!Definition || Path.Contains(Next)) return C.Fail(TEXT("invalid_conversion"));
			Path.Add(Next);
			Next=Str(*Definition,TEXT("turns_into"));
		}
		Verified.Append(Path);
	}
	for (const auto& Row : S.Bags.Values)
	{
		const auto* Bag=World::AsRow(Row.Value);
		if (!Bag || !Id(Row.Key) || !IdList(*Bag,TEXT("accepts")) || !OptionalFields(*Bag,EJson::Array,{TEXT("slot_names")}) ||
			!OptionalIntegers(*Bag,{TEXT("slots"),TEXT("columns"),TEXT("stack_limit")},1,4096)) return C.Fail(TEXT("invalid_container"));
		TSet<FString> Names;
		for (const auto& Slot : Arr(*Bag,TEXT("slot_names")))
		{
			const auto* Place=World::AsRow(Slot);
			if (!Place || !Id(Str(*Place,TEXT("name"))) || !IdList(*Place,TEXT("accepts")) || Names.Contains(Str(*Place,TEXT("name"))))
				return C.Fail(TEXT("invalid_slot"));
			Names.Add(Str(*Place,TEXT("name")));
		}
		if (!Bag->HasField(TEXT("parent")))
		{
			if (!Id(Str(*Bag,TEXT("owner")))) return C.Fail(TEXT("invalid_tree"));
			continue;
		}
		const auto* Parent=Obj(S.Stacks,Str(*Bag,TEXT("parent")));
		if (!Parent || Str(*Parent,TEXT("inner"))!=Row.Key || Int(*Parent,TEXT("count"))!=1) return C.Fail(TEXT("invalid_tree"));
	}

	// No unit of an original lot can appear twice, including units held
	// outside the inventory while an attempt awaits a result or refund.
	struct FInterval { int64 First, End; };
	struct FLot
	{
		FString Item, Origin;
		int64 Cost=0, Units=0;
		TArray<FInterval> Pieces;
	};
	TMap<int64,FLot> Supplies;
	auto ValidLots=[&](const FJsonObject& Stack)
	{
		const auto Item=Str(Stack,TEXT("item"));
		if (!Obj(S.Catalog,Item) || !Stack.HasField(TEXT("count")) || !CountValid(Stack)) return false;
		int64 Sum=0;
		for (const auto& Entry : Arr(Stack,TEXT("lots")))
		{
			const auto* Part=World::AsRow(Entry);
			if (!Part || !OptionalIntegers(*Part,{TEXT("cost")},0,1000000000)) return false;
			const int64 Birth=Int(*Part,TEXT("birth")), Units=Int(*Part,TEXT("units")), Amount=Int(*Part,TEXT("cost"),-1);
			const int64 Start=Int(*Part,TEXT("start"),Part->HasField(TEXT("start")) ? -1 : 0), End=Int(*Part,TEXT("end"));
			const FString Origin=Str(*Part,TEXT("origin"));
			if (Birth<1 || Birth>Int(S.State,TEXT("created")) || Units<1 || Units>1000000 ||
				Start<0 || Start>=End || End>Units || Origin.IsEmpty()) return false;
			auto& Lot=Supplies.FindOrAdd(Birth);
			if (Lot.Pieces.IsEmpty())
			{
				Lot.Item=Item;
				Lot.Origin=Origin;
				Lot.Units=Units;
				Lot.Cost=Amount;
			}
			else if (Lot.Item!=Item || Lot.Origin!=Origin || Lot.Units!=Units || Lot.Cost!=Amount) return false;
			Lot.Pieces.Add(FInterval{Start,End});
			Sum+=End-Start;
			if (Sum>Int(Stack,TEXT("count"))) return false;
		}
		if (Sum!=Int(Stack,TEXT("count"))) return false;
		auto Copy=Clone(Stack);
		Cost(*Copy);
		return SameField(*Copy,Stack,TEXT("cost"));
	};
	auto& Holds=Ensure(S.State,TEXT("holds"));
	auto& Jobs=Ensure(S.State,TEXT("jobs"));
	auto& Sequences=Ensure(S.State,TEXT("generations"));
	auto& Payloads=Ensure(S.State,TEXT("payloads"));
	for (const auto& Row : S.Stacks.Values)
	{
		const auto* Stack=World::AsRow(Row.Value);
		if (!Stack || !Id(Row.Key) || !Obj(S.Catalog,Str(*Stack,TEXT("item")))) return C.Fail(TEXT("missing_definition"));
		if (!ValidLots(*Stack)) return C.Fail(TEXT("invalid_lots"));
		if (Int(*Stack,TEXT("revision"))<1 || Int(*Stack,TEXT("revision"))>=9007199254740991LL || Int(*Stack,TEXT("birth"))<1 ||
			!OptionalFields(*Stack,EJson::Object,{TEXT("links"),TEXT("state")})) return C.Fail(TEXT("invalid_inventory"));
		if (S.Owner(Str(*Stack,TEXT("container"))).IsEmpty()) return C.Fail(TEXT("invalid_tree"));
		if (Stack->HasField(TEXT("inner")))
		{
			const auto* Child=Obj(S.Bags,Str(*Stack,TEXT("inner")));
			if (!Child || Str(*Child,TEXT("parent"))!=Row.Key) return C.Fail(TEXT("invalid_tree"));
		}
		if (Stack->HasField(TEXT("hold")))
		{
			const auto* Hold=Obj(Holds,Str(*Stack,TEXT("hold")));
			if (!Hold || !Includes(Arr(*Hold,TEXT("stacks")),Row.Key)) return C.Fail(TEXT("wrong_hold"));
		}
		if (const auto* Links=Obj(*Stack,TEXT("links")))
			for (const auto& Pair : Links->Values)
			{
				const auto* Ref=Obj(Payloads,Str(*Links,Pair.Key));
				if (!Ref || !Id(Pair.Key) || Int(*Ref,TEXT("base"))<1) return C.Fail(TEXT("missing_attachment"));
			}
	}
	for (const auto& Row : Holds.Values)
	{
		const auto& Hold=*Row.Value->AsObject();
		if (!Id(Row.Key) || !Id(Str(Hold,TEXT("issuer"))) || Arr(Hold,TEXT("stacks")).IsEmpty() || !IdList(Hold,TEXT("stacks")) ||
			Int(Hold,TEXT("generation"))<1 || Int(Hold,TEXT("generation"))!=Int(Sequences,Row.Key)) return C.Fail(TEXT("wrong_hold"));
		for (const auto& Key : Arr(Hold,TEXT("stacks")))
		{
			const auto* Stack=Obj(S.Stacks,Key->AsString());
			if (!Stack || Str(*Stack,TEXT("hold"))!=Row.Key) return C.Fail(TEXT("wrong_hold"));
		}
		if (Bool(Hold,TEXT("job_hold")))
		{
			const auto* Job=Obj(Jobs,Row.Key);
			if (!Job || Str(*Job,TEXT("status"))!=TEXT("active") || Int(*Job,TEXT("generation"))!=Int(Hold,TEXT("generation")) ||
				Str(*Job,TEXT("issuer"))!=Str(Hold,TEXT("issuer")) || !SameField(*Job,Hold,TEXT("stacks"))) return C.Fail(TEXT("wrong_hold"));
		}
	}
	for (const auto& Row : Ensure(S.State,TEXT("pins")).Values)
	{
		const auto& Pin=*Row.Value->AsObject();
		const auto* Target=Obj(S.Stacks,Str(Pin,TEXT("stack")));
		if (!Target || Target->HasField(TEXT("spawn")) || Str(Pin,TEXT("owner"))!=S.Owner(Str(*Target,TEXT("container"))) ||
			Row.Key!=Str(Pin,TEXT("owner"))+TEXT("/")+Str(Pin,TEXT("pin"))) return C.Fail(TEXT("invalid_pin"));
	}
	for (const auto& Row : Ensure(S.State,TEXT("attempts")).Values)
	{
		const auto& Attempt=*Row.Value->AsObject();
		for (const auto& Entry : Arr(Attempt,TEXT("escrow")))
		{
			const auto* Lot=World::AsRow(Entry);
			const auto* Part=Lot ? Obj(*Lot,TEXT("piece")) : nullptr;
			if (!Part || !ValidLots(*Part)) return C.Fail(TEXT("invalid_lots"));
		}
	}
	for (auto& Row : Supplies)
	{
		auto& Pieces=Row.Value.Pieces;
		Pieces.Sort([](const FInterval& A,const FInterval& B){return A.First<B.First;});
		for (int32 I=1; I<Pieces.Num(); ++I)
			if (Pieces[I].First<Pieces[I-1].End) return C.Fail(TEXT("invalid_lots"));
	}
	for (const auto* Group : {&Jobs,&Ensure(S.State,TEXT("recipes"))})
		for (const auto& Row : Group->Values)
		{
			const auto& Record=*Row.Value->AsObject();
			if (Group==&Jobs && Str(Record,TEXT("status"))==TEXT("active") && !Obj(Holds,Row.Key)) return C.Fail(TEXT("wrong_hold"));
			if (Record.HasField(TEXT("upgrade"))) continue;
			auto Valid=[&](const FJsonObject* Product){return Product && CountValid(*Product) && Obj(S.Catalog,Str(*Product,TEXT("item")));};
			if (!Valid(Obj(Record,TEXT("output")))) return C.Fail(TEXT("missing_definition"));
			for (const auto& Product : Arr(Record,TEXT("byproducts")))
				if (!Valid(World::AsRow(Product))) return C.Fail(TEXT("missing_definition"));
		}
	return true;
}

static bool Migrate(FESGContext& C, const FJsonObject& A)
{
	if (C.bResolvedIntent || C.VisibleQuestions || (!C.Caller.IsEmpty() && C.Caller!=TEXT("rules"))) return C.Fail(TEXT("access_denied"));
	const int64 Expected=Int(A,TEXT("revision"),-1);
	auto& State=C.State(TEXT("items"));
	if (Expected<0 || Expected>=9007199254740991LL ||
		Expected!=Int(State,TEXT("catalog_revision"),State.HasField(TEXT("catalog_revision")) ? -1 : 0)) return C.Fail(TEXT("stale_catalog"));
	if (A.Values.Num()!=3 || !A.HasTypedField<EJson::Array>(TEXT("updates")) || Arr(A,TEXT("updates")).Num()>256 ||
		!OptionalFields(State,EJson::Object,{TEXT("containers"),TEXT("catalog"),TEXT("stacks")})) return C.Fail(TEXT("invalid_migration"));
	FStore S(C);
	if (!ValidateStoredItems(S)) return false;
	TSet<FString> ChangedItems;
	for (const auto& V : Arr(A,TEXT("updates")))
	{
		const auto* Update=World::AsRow(V);
		if (!Update) return C.Fail(TEXT("invalid_migration"));
		const auto Item=Str(*Update,TEXT("item"));
		const bool Cap=Update->HasField(TEXT("max_stack")), Retire=Update->HasField(TEXT("retired"));
		if (!Id(Item) || (!Cap && !Retire) || Update->Values.Num()!=1+Cap+Retire || ChangedItems.Contains(Item) ||
			!OptionalIntegers(*Update,{TEXT("max_stack")},1,1000000) || !OptionalFields(*Update,EJson::Boolean,{TEXT("retired")}))
			return C.Fail(TEXT("invalid_migration"));
		if (!Obj(S.Catalog,Item)) return C.Fail(TEXT("missing_definition"));
		auto& D=Ensure(S.Catalog,Item);
		if (Cap) D.SetNumberField(TEXT("max_stack"),Int(*Update,TEXT("max_stack")));
		if (Retire) D.SetBoolField(TEXT("retired"),Bool(*Update,TEXT("retired")));
		ChangedItems.Add(Item);
	}
	int32 Oversized=0;
	for (auto& Row : S.Stacks.Values)
	{
		auto& Stack=*Row.Value->AsObject();
		const auto Item=Str(Stack,TEXT("item"));
		if (ChangedItems.Contains(Item)) Touch(Stack);
		if (Int(Stack,TEXT("count"))>Int(*Obj(S.Catalog,Item),TEXT("max_stack"),1)) ++Oversized;
	}
	S.State.SetNumberField(TEXT("catalog_revision"),Expected+1);
	C.Output=MakeShared<FJsonObject>();
	C.Output->SetNumberField(TEXT("revision"),Expected+1);
	C.Output->SetNumberField(TEXT("oversized"),Oversized);
	C.Output->SetNumberField(TEXT("definitions"),S.Catalog.Values.Num());
	return Finish(S,TEXT("item_migrated"),*C.Output);
}
