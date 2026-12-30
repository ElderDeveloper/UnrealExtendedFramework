// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemPlans.h"
#include "ESGContext.h"

namespace ESG::ItemNodes
{
	using FValues = TArray<TSharedPtr<FJsonValue>>;
	using FStep = TSharedRef<FJsonObject>;
	static constexpr int64 Exact = 9007199254740991LL;

	static FStep Step(const FString& Op)
	{
		auto Out=MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("do"),Op);
		return Out;
	}

	static bool Optional(FJsonObject& Out,const FString& Field,const FString& Key)
	{
		if (Key.IsEmpty()) return true;
		if (!Id(Key)) return false;
		Out.SetStringField(Field,Key);
		return true;
	}

	static bool Positive(FJsonObject& Out,const FString& Field,int64 Value,bool Required=false)
	{
		if (!Value && !Required) return true;
		if (Value<1 || Value>Exact) return false;
		Out.SetNumberField(Field,Value);
		return true;
	}

	static bool Names(FJsonObject& Out,const FString& Field,const TArray<FString>& Keys)
	{
		if (Keys.IsEmpty()) return true;
		TSet<FString> Seen;
		FValues List;
		for (const auto& Key : Keys)
		{
			if (!Id(Key) || Seen.Contains(Key)) return false;
			Seen.Add(Key);
			List.Add(MakeShared<FJsonValueString>(Key));
		}
		Out.SetArrayField(Field,MoveTemp(List));
		return true;
	}

	static bool Line(FJsonObject& Row,const FESGItemMove& Move)
	{
		if (!Id(Move.Stack) || !Id(Move.From) || !Id(Move.To) || Move.Count>1000000 ||
			Move.Slot<-1 || Move.Slot>=4096 || (Move.Slot!=-1 && !Move.SlotName.IsEmpty()) ||
			!Optional(Row,TEXT("slot_name"),Move.SlotName) || !Positive(Row,TEXT("revision"),Move.Revision,true) ||
			!Positive(Row,TEXT("count"),Move.Count) || !Positive(Row,TEXT("birth"),Move.Birth) ||
			!Positive(Row,TEXT("custody"),Move.Custody) || !Positive(Row,TEXT("spawn"),Move.Spawn)) return false;
		Row.SetStringField(TEXT("stack"),Move.Stack);
		Row.SetStringField(TEXT("from"),Move.From);
		Row.SetStringField(TEXT("to"),Move.To);
		if (Move.Slot>=0) Row.SetNumberField(TEXT("slot"),Move.Slot);
		if (Move.Turn) Row.SetBoolField(TEXT("turn"),true);
		return true;
	}

	static bool Payment(FJsonObject& Out,const TArray<FString>& Roots,const TArray<FESGItemNeed>& Price)
	{
		if (Roots.IsEmpty() || Roots.Num()>32 || Price.IsEmpty() || Price.Num()>64 || !Names(Out,TEXT("roots"),Roots)) return false;
		FValues Lines;
		for (const auto& Demand : Price)
		{
			auto Row=MakeShared<FJsonObject>();
			if ((Demand.Stack.IsEmpty() && Demand.Item.IsEmpty() && Demand.Tag.IsEmpty() && Demand.Alternatives.IsEmpty()) ||
				!Optional(*Row,TEXT("item"),Demand.Item) || !Optional(*Row,TEXT("stack"),Demand.Stack) || !Optional(*Row,TEXT("tag"),Demand.Tag) ||
				!Names(*Row,TEXT("any"),Demand.Alternatives) || (Demand.Stack.IsEmpty() && Demand.Revision) ||
				!Positive(*Row,TEXT("revision"),Demand.Revision) || !Positive(*Row,TEXT("count"),Demand.Count,true) || Demand.Count>1000000) return false;
			if (Demand.MatchQuality)
			{
				if (!FMath::IsFinite(Demand.Quality)) return false;
				Row->SetNumberField(TEXT("quality"),Demand.Quality);
			}
			Lines.Add(MakeShared<FJsonValueObject>(Row));
		}
		Out.SetArrayField(TEXT("price"),MoveTemp(Lines));
		return true;
	}

	static bool Layout(FJsonObject& Out,int32 Slots,int32 Columns)
	{
		if (Slots<0 || Slots>4096 || Columns<0 || Columns>4096) return false;
		if (Slots) Out.SetNumberField(TEXT("slots"),Slots);
		if (Columns) Out.SetNumberField(TEXT("columns"),Columns);
		return true;
	}

	static FString Wrapped(const FJsonObject& Out)
	{
		auto Body=Json(Out);
		return Body.Len()<=131072 && SafeDepth(Body) ? Body : FString();
	}
}

FString UESGItemPlans::GiveItems(const FString& Item, const FString& Destination, int32 Count, const FString& Stack, const FString& SlotName)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_give"));
	if (!Id(Item) || !Id(Destination) || !Optional(*Out,TEXT("stack"),Stack) || !Optional(*Out,TEXT("slot_name"),SlotName) ||
		!Positive(*Out,TEXT("count"),Count,true) || Count>1000000) return {};
	Out->SetStringField(TEXT("item"),Item);
	Out->SetStringField(TEXT("to"),Destination);
	return Json(*Out);
}

static FString BuildItemMoves(const TArray<FESGItemMove>& Moves, int32& FailingLine, FString& Reason)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	FailingLine=INDEX_NONE;
	Reason=TEXT("bad_move");
	if (Moves.IsEmpty() || Moves.Num()>128) return {};
	FValues Lines;
	TSet<FString> Taken;
	for (const auto& Move : Moves)
	{
		FailingLine=Lines.Num();
		auto Row=MakeShared<FJsonObject>();
		if (!Line(*Row,Move)) return {};
		// One stack may go to several places, but nothing is left after a line that takes all of it.
		if (Taken.Contains(Move.Stack))
		{
			Reason=TEXT("duplicate_stack");
			return {};
		}
		if (Move.Count<=0) Taken.Add(Move.Stack);
		Lines.Add(MakeShared<FJsonValueObject>(Row));
	}
	auto Out=Step(TEXT("item_move"));
	Out->SetArrayField(TEXT("moves"),MoveTemp(Lines));
	FailingLine=INDEX_NONE;
	auto Result=Wrapped(*Out);
	if (!Result.IsEmpty()) Reason.Reset();
	return Result;
}

FString UESGItemPlans::MoveStacks(const TArray<FESGItemMove>& Moves)
{
	int32 FailingLine;
	FString Reason;
	return BuildItemMoves(Moves,FailingLine,Reason);
}

bool UESGItemPlans::CheckItemMoves(const TArray<FESGItemMove>& Moves, int32& FailingLine, FString& Reason)
{
	return !BuildItemMoves(Moves,FailingLine,Reason).IsEmpty();
}

FString UESGItemPlans::PreviewTransfer(EESGItemGesture Gesture, const FESGItemMove& Move, const FString& OtherStack, int64 OtherRevision)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_plan_move"));
	if (!Line(*Out,Move)) return {};
	const bool Anchored=Move.Slot>=0 || !Move.SlotName.IsEmpty();
	if (!Anchored && Gesture!=EESGItemGesture::Swap && Move.Turn) return {};
	if (Gesture!=EESGItemGesture::Swap && (!OtherStack.IsEmpty() || OtherRevision)) return {};
	FString Action;
	switch (Gesture)
	{
	case EESGItemGesture::Quick:
		if (Anchored || Move.From==Move.To) return {};
		Action=TEXT("quick");
		break;
	case EESGItemGesture::Drag:
	case EESGItemGesture::Equip:
		if (!Anchored) return {};
		Action=Gesture==EESGItemGesture::Drag ? TEXT("drag") : TEXT("equip");
		break;
	case EESGItemGesture::Swap:
		if (!Id(OtherStack) || OtherStack==Move.Stack || Move.Count || Anchored ||
			!Positive(*Out,TEXT("other_revision"),OtherRevision,true)) return {};
		Out->SetStringField(TEXT("other"),OtherStack);
		Action=TEXT("swap");
		break;
	case EESGItemGesture::Split:
		if (!Move.Count) return {};
		Action=TEXT("split");
		break;
	case EESGItemGesture::Free:
		if (Anchored) return {};
		Action=TEXT("free");
		break;
	case EESGItemGesture::Drop: Action=TEXT("drop"); break;
	case EESGItemGesture::Pickup: Action=TEXT("pickup"); break;
	default: return {};
	}
	Out->SetStringField(TEXT("gesture"),Action);
	return Json(*Out);
}

FString UESGItemPlans::PlannedTransfer(const FESGReceipt& Preview)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (!Preview.Accepted || Preview.Output.Len()>1048576) return {};
	TSharedPtr<FJsonObject> Reply;
	if (!Decode(Preview.Output,Reply)) return {};
	const auto* Plan=Obj(*Reply,TEXT("plan"));
	if (!Plan || Str(*Plan,TEXT("do"))!=TEXT("item_move") || !Id(Str(*Plan,TEXT("planned_for"))) || !Obj(*Plan,TEXT("observed")) ||
		Arr(*Plan,TEXT("moves")).IsEmpty() || Arr(*Plan,TEXT("moves")).Num()>128) return {};
	return Wrapped(*Plan);
}

FString UESGItemPlans::TakeItems(const TArray<FString>& Roots, const TArray<FESGItemNeed>& Price)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_take"));
	return Payment(*Out,Roots,Price) ? Wrapped(*Out) : FString();
}

FString UESGItemPlans::QuoteItems(const TArray<FString>& Roots, const TArray<FESGItemNeed>& Price)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_quote"));
	return Payment(*Out,Roots,Price) ? Wrapped(*Out) : FString();
}

FString UESGItemPlans::ApplyItemQuote(const FString& Payment, const FESGReceipt& Quote)
{
	using namespace ESG;
	TSharedPtr<FJsonObject> Body, Reply;
	if (!Quote.Accepted || Quote.Output.Len()>1048576 || Payment.Len()>131072 ||
		!Decode(Payment,Body) || !Decode(Quote.Output,Reply)) return {};
	const auto Action=Str(*Body,TEXT("do"));
	const auto& Selection=Arr(*Reply,TEXT("selection"));
	if ((Action!=TEXT("item_hold") && Action!=TEXT("item_take")) || Arr(*Body,TEXT("price")).IsEmpty() ||
		Body->HasField(TEXT("selection")) || Selection.IsEmpty() || !Bool(*Reply,TEXT("value"))) return {};
	Body->SetArrayField(TEXT("selection"),Selection);
	return ItemNodes::Wrapped(*Body);
}

FString UESGItemPlans::ChangeStack(const FString& Stack, int64 Revision, double Quality)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_change"));
	if (!Id(Stack) || !Positive(*Out,TEXT("revision"),Revision,true) || !FMath::IsFinite(Quality)) return {};
	Out->SetStringField(TEXT("stack"),Stack);
	Out->SetNumberField(TEXT("quality"),Quality);
	return Json(*Out);
}

FString UESGItemPlans::LockStack(const FString& Stack, int64 Revision, bool Locked)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_change"));
	if (!Id(Stack) || !Positive(*Out,TEXT("revision"),Revision,true)) return {};
	Out->SetStringField(TEXT("stack"),Stack);
	Out->SetBoolField(TEXT("locked"),Locked);
	return Json(*Out);
}

FString UESGItemPlans::TidyContainer(const FString& Container, EESGItemSort Sort)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (!Id(Container)) return {};
	auto Out=Step(TEXT("item_tidy"));
	Out->SetStringField(TEXT("container"),Container);
	switch (Sort)
	{
	case EESGItemSort::Stack: Out->SetStringField(TEXT("sort"),TEXT("stack")); break;
	case EESGItemSort::Title: Out->SetStringField(TEXT("sort"),TEXT("title")); break;
	case EESGItemSort::Quality: Out->SetStringField(TEXT("sort"),TEXT("quality")); break;
	case EESGItemSort::Value: Out->SetStringField(TEXT("sort"),TEXT("value")); break;
	default: return {};
	}
	return Json(*Out);
}

FString UESGItemPlans::PreviewTidy(const FString& Container, EESGItemSort Sort)
{
	TSharedPtr<FJsonObject> Step;
	if (!ESG::Decode(TidyContainer(Container,Sort),Step)) return {};
	Step->SetStringField(TEXT("do"),TEXT("item_plan_move"));
	Step->SetStringField(TEXT("gesture"),TEXT("sort"));
	return ESG::Json(*Step);
}

FString UESGItemPlans::ReserveStacks(const FString& Hold, const TArray<FString>& Roots, const TArray<FESGItemNeed>& Price, int64 Until)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_hold"));
	if (!Id(Hold) || !Positive(*Out,TEXT("until"),Until) || !Payment(*Out,Roots,Price)) return {};
	Out->SetStringField(TEXT("hold"),Hold);
	return Wrapped(*Out);
}

FString UESGItemPlans::ReleaseStacks(const FString& Hold, int64 Generation)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_release"));
	if (!Id(Hold) || !Positive(*Out,TEXT("generation"),Generation,true)) return {};
	Out->SetStringField(TEXT("hold"),Hold);
	return Json(*Out);
}

FString UESGItemPlans::PinStack(const FString& Owner, const FString& Pin, const FString& Stack, int64 Revision, bool Equipment)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_pin"));
	if (!Id(Owner) || !Id(Pin) || !Optional(*Out,TEXT("stack"),Stack) || (Stack.IsEmpty() && Revision) ||
		!Positive(*Out,TEXT("revision"),Revision,!Stack.IsEmpty())) return {};
	Out->SetStringField(TEXT("owner"),Owner);
	Out->SetStringField(TEXT("pin"),Pin);
	Out->SetStringField(TEXT("mode"),Equipment ? TEXT("equipment") : TEXT("hotbar"));
	return Json(*Out);
}

FString UESGItemPlans::AddContainer(const FString& Container, const FString& Owner, const FString& Role, int32 Slots, int32 Columns, const TArray<FESGItemSlot>& NamedSlots)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_container_add"));
	if (!Id(Owner) || !Id(Container) || !Layout(*Out,Slots,Columns) || !Optional(*Out,TEXT("role"),Role) ||
		NamedSlots.Num()>4096 || (!NamedSlots.IsEmpty() && (Columns || (Slots && Slots!=NamedSlots.Num())))) return {};
	Out->SetStringField(TEXT("container"),Container);
	Out->SetStringField(TEXT("owner"),Owner);
	if (!NamedSlots.IsEmpty())
	{
		FValues Rows;
		TSet<FString> Seen;
		for (const auto& Slot : NamedSlots)
		{
			auto Row=MakeShared<FJsonObject>();
			if (!Id(Slot.Name) || Seen.Contains(Slot.Name) || !Names(*Row,TEXT("accepts"),Slot.Accepts)) return {};
			Seen.Add(Slot.Name);
			Row->SetStringField(TEXT("name"),Slot.Name);
			Rows.Add(MakeShared<FJsonValueObject>(Row));
		}
		Out->SetArrayField(TEXT("slot_names"),MoveTemp(Rows));
	}
	return Wrapped(*Out);
}

FString UESGItemPlans::ResizeContainer(const FString& Container, int32 Slots, int32 Columns)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_container_set"));
	if (!Id(Container) || !Slots || !Layout(*Out,Slots,Columns)) return {};
	Out->SetStringField(TEXT("container"),Container);
	return Json(*Out);
}

FString UESGItemPlans::RemoveContainer(const FString& Container)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (!Id(Container)) return {};
	auto Out=Step(TEXT("item_container_remove"));
	Out->SetStringField(TEXT("container"),Container);
	return Json(*Out);
}

FString UESGItemPlans::ExpireStack(const FString& Stack, int64 Birth, int64 Custody, int64 Expires, int64 Spawn)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_expire"));
	if (!Id(Stack) || !Positive(*Out,TEXT("birth"),Birth,true) || !Positive(*Out,TEXT("custody"),Custody,true) ||
		!Positive(*Out,TEXT("expires"),Expires,true) || !Positive(*Out,TEXT("spawn"),Spawn)) return {};
	Out->SetStringField(TEXT("stack"),Stack);
	return Json(*Out);
}

FString UESGItemPlans::UseStack(const FString& Container, const FString& Stack, int64 Revision, int32 Count)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_use"));
	if (!Id(Stack) || !Id(Container) || !Positive(*Out,TEXT("revision"),Revision,true) ||
		!Positive(*Out,TEXT("count"),Count,true) || Count>1000000) return {};
	Out->SetStringField(TEXT("stack"),Stack);
	Out->SetStringField(TEXT("from"),Container);
	return Json(*Out);
}

FString UESGItemPlans::InspectStack(const FString& Stack)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (!Id(Stack)) return {};
	auto Out=Step(TEXT("item_inspect"));
	Out->SetStringField(TEXT("stack"),Stack);
	return Json(*Out);
}

FString UESGItemPlans::CountItems(const FString& Container, const FString& Item)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_count"));
	if (!Id(Container) || !Optional(*Out,TEXT("item"),Item)) return {};
	Out->SetStringField(TEXT("from"),Container);
	return Json(*Out);
}

FString UESGItemPlans::ItemRoom(const FString& Container, const FString& Item)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (!Id(Container) || !Id(Item)) return {};
	auto Out=Step(TEXT("item_room"));
	Out->SetStringField(TEXT("to"),Container);
	Out->SetStringField(TEXT("item"),Item);
	return Json(*Out);
}

FString UESGItemPlans::ItemTagged(const FString& Container, const FString& Tag)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (!Id(Container) || !Id(Tag)) return {};
	auto Out=Step(TEXT("item_tagged"));
	Out->SetStringField(TEXT("from"),Container);
	Out->SetStringField(TEXT("tag"),Tag);
	return Json(*Out);
}

FString UESGItemPlans::ItemWeight(const FString& Container)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (!Id(Container)) return {};
	auto Out=Step(TEXT("item_weight"));
	Out->SetStringField(TEXT("from"),Container);
	return Json(*Out);
}

FString UESGItemPlans::ItemGives(const FString& Owner, const FString& Stack, const FString& Grant)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	auto Out=Step(TEXT("item_gives"));
	if (!Id(Owner) || !Optional(*Out,TEXT("stack"),Stack) || !Optional(*Out,TEXT("grant"),Grant)) return {};
	Out->SetStringField(TEXT("owner"),Owner);
	return Json(*Out);
}

bool UESGItemPlans::ReadItemReply(const FESGReceipt& Receipt, FESGItemAnswer& Answer)
{
	using namespace ESG;
	Answer=FESGItemAnswer{};
	TSharedPtr<FJsonObject> Body;
	if (!Receipt.Accepted || Receipt.Output.Len()>1048576 || !Decode(Receipt.Output,Body)) return false;
	Answer.Stack=Str(*Body,TEXT("stack"));
	Answer.Container=Str(*Body,TEXT("container"));
	Answer.Item=Str(*Body,TEXT("item"));
	Answer.Revision=Int(*Body,TEXT("revision"));
	Answer.Birth=Int(*Body,TEXT("birth"));
	Answer.Custody=Int(*Body,TEXT("custody"));
	Answer.Spawn=Int(*Body,TEXT("spawn"));
	Answer.Expires=Int(*Body,TEXT("expires"));
	Answer.ViewRevision=Int(*Body,TEXT("view_revision"));
	Answer.Generation=Int(*Body,TEXT("generation"));
	Answer.Count=Int(*Body,TEXT("count"));
	Answer.Reserved=Int(*Body,TEXT("reserved"));
	Answer.Available=Body->HasTypedField<EJson::Boolean>(TEXT("available")) ?
		(Bool(*Body,TEXT("available")) ? Answer.Count : 0) : Int(*Body,TEXT("available"));
	Answer.Weight=Num(*Body,TEXT("weight"));
	Answer.Quality=Num(*Body,TEXT("quality"));
	Answer.Value=Bool(*Body,TEXT("value"));
	Answer.Locked=Bool(*Body,TEXT("locked"));
	if (const auto* Weights=Obj(*Body,TEXT("weights")))
		for (const auto& Change : Weights->Values)
			Answer.WeightChanges.Add(FString(*Change.Key),Num(*Weights,FString(*Change.Key)));
	for (const auto& Part : Arr(*Body,TEXT("transfers")))
	{
		if (Part->Type!=EJson::Object) continue;
		const auto& Record=*Part->AsObject();
		auto& Row=Answer.Transfers.AddDefaulted_GetRef();
		Row.Source=Str(Record,TEXT("source"));
		Row.Stack=Str(Record,TEXT("stack"));
		Row.Container=Str(Record,TEXT("container"));
		Row.Item=Str(Record,TEXT("item"));
		Row.Count=Int(Record,TEXT("count"));
		Row.Total=Int(Record,TEXT("total"));
		Row.Revision=Int(Record,TEXT("revision"));
		Row.Slot=Int(Record,TEXT("slot"),-1);
		Row.Turn=Bool(Record,TEXT("turn"));
		for (const auto& Cell : Arr(Record,TEXT("cells")))
		{
			int32 Index;
			if (Cell->Type==EJson::Number && Cell->TryGetNumber(Index) && Index>=0 && Index<4096)
				Row.Cells.Add(Index);
		}
	}
	return true;
}

FString UESGItemPlans::WithItemAccess(const FString& Body, bool Verified, const TMap<FString,int64>& Generations)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	TSharedPtr<FJsonObject> Row;
	if (!Verified || Generations.Num()>256 || Body.Len()>131072 || !Decode(Body,Row) ||
		OwnerOf(Str(*Row,TEXT("do")))!=TEXT("items") || Row->HasField(TEXT("when")) || Row->HasField(TEXT("sql_reads"))) return {};
	if (Row->HasField(TEXT("access")))
	{
		const auto* Prior=Obj(*Row,TEXT("access"));
		if (!Prior) return {};
		for (const auto& Key : Prior->Values)
			if (!Generations.Contains(FString(*Key.Key)) || Int(*Prior,FString(*Key.Key),-1)!=Generations.FindChecked(FString(*Key.Key))) return {};
	}
	for (const auto& Lease : Generations)
		if (!Id(Lease.Key) || !Positive(Ensure(*Row,TEXT("access")),Lease.Key,Lease.Value,true)) return {};
	Row->SetBoolField(TEXT("verified"),true);
	return Wrapped(*Row);
}

FString UESGItemPlans::ItemOperation(const FString& Operation, const FString& Arguments)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	TSharedPtr<FJsonObject> Out;
	if (!Id(Operation) || OwnerOf(Operation)!=TEXT("items") || Arguments.Len()>131072 || !Decode(Arguments,Out) ||
		Out->HasField(TEXT("do")) || Out->HasField(TEXT("when")) || Out->HasField(TEXT("sql_reads"))) return {};
	Out->SetStringField(TEXT("do"),Operation);
	return Wrapped(*Out);
}

FString UESGItemPlans::ItemBatch(const TArray<FString>& Steps)
{
	using namespace ESG;
	using namespace ESG::ItemNodes;
	if (Steps.IsEmpty() || Steps.Num()>255) return {};
	FValues Rows;
	int64 Length=0;
	for (const auto& Body : Steps)
	{
		Length+=Body.Len();
		TSharedPtr<FJsonObject> Row;
		if (Length>131072 || !Decode(Body,Row) || OwnerOf(Str(*Row,TEXT("do")))!=TEXT("items") ||
			Row->HasField(TEXT("when")) || Row->HasField(TEXT("sql_reads"))) return {};
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}
	FJsonObject Batch;
	Batch.SetArrayField(TEXT("do"),MoveTemp(Rows));
	return Wrapped(Batch);
}
