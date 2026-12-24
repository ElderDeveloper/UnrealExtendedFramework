// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenData.h"

namespace ESQL::Window
{
namespace
{
	/** Enough to scroll back and forth without loading again. A whole table of 100,000 rows would take hundreds of megabytes. */
	constexpr int32 MostBlocks = 24;
}

void FDataRows::Fill(FJsonObject& Request) const
{
	Request.SetStringField(bView ? TEXT("view") : TEXT("table"), Table);
	Request.SetNumberField(TEXT("limit"), Block);
	if (!bView) Request.SetBoolField(TEXT("marks"), true);
	if (Ask.Column.IsEmpty() && Ask.Mode == TEXT("contains"))
	{
		if (!Ask.Search.IsEmpty()) Request.SetStringField(TEXT("search"), Ask.Search);
	}
	else if (!Ask.Search.IsEmpty() || Ask.Mode == TEXT("null"))
		Request.SetObjectField(TEXT("filter"), Json({{TEXT("column"), Ask.Column}, {TEXT("op"), Ask.Mode}, {TEXT("value"), Ask.Search}}));
	if (!Ask.Sort.IsEmpty()) Request.SetObjectField(TEXT("sort"), Json({{TEXT("column"), Ask.Sort}, {TEXT("descending"), Ask.bDown}}));
}

int32 FDataRows::Load(FWindow& W, const FString& Name, const FCells& Key)
{
	Table = Name;
	bView = W.Project.View(Name) != nullptr;
	Problem.Reset();
	return Accept(W, W.Call(TEXT("page"), Request(Key), &Problem));
}

TSharedRef<FJsonObject> FDataRows::Request(const FCells& Key) const
{
	const auto Result = MakeShared<FJsonObject>();
	Fill(*Result);
	if (!Key.IsEmpty()) Result->SetArrayField(TEXT("find"), Key);
	return Result;
}

int32 FDataRows::Accept(FWindow& W, const TSharedPtr<FJsonObject>& Reply)
{
	for (const FString& Slot : {SearchSlot, BlockSlot}) W.Drop(Slot); // They asked for rows of the old list.
	Revision = W.Project.Revision;
	Blocks.Reset();
	Marked.Reset();
	Labels.Reset();
	Total = Matched = 0;
	if (!Reply) return INDEX_NONE;
	Take(Reply.ToSharedRef(), true);
	int32 Found = INDEX_NONE;
	Reply->TryGetNumberField(TEXT("found"), Found);
	return Found;
}

bool FDataRows::LoadBlock(FWindow& W, int32 Index)
{
	const int32 Wanted = Index / Block;
	if (Index < 0 || Index >= Matched) return false;
	if (Blocks.Contains(Wanted)) return true;
	const auto Reply = W.Call(TEXT("page"), BlockRequest(Index), &Problem);
	if (Reply) Take(Reply.ToSharedRef(), false);
	return Blocks.Contains(Wanted);
}

TSharedRef<FJsonObject> FDataRows::BlockRequest(int32 Index) const
{
	const auto Result = Request({});
	Result->SetNumberField(TEXT("offset"), Index / Block * Block);
	return Result;
}

void FDataRows::Take(const TSharedRef<FJsonObject>& Reply, bool bFresh)
{
	if (bFresh)
	{
		Blocks.Reset();
		Marked.Reset();
		Labels.Reset();
	}
	Page = Reply;
	Columns = Strings(*Reply, TEXT("columns"));
	Keys = Strings(*Reply, TEXT("keys"));
	Total = Int(*Reply, TEXT("total"));
	Matched = Int(*Reply, TEXT("matched"));
	const int32 Offset = Int(*Reply, TEXT("offset"));
	Blocks.Add(Offset / Block, Items(*Reply, TEXT("rows")));
	while (Blocks.Num() > MostBlocks)
	{
		int32 Farthest = Offset / Block;
		for (const auto& Item : Blocks) if (FMath::Abs(Item.Key - Offset / Block) > FMath::Abs(Farthest - Offset / Block)) Farthest = Item.Key;
		Blocks.Remove(Farthest);
	}
	for (const auto& Place : Items(*Reply, TEXT("marked"))) Marked.Add(Offset + int32(Place->AsNumber()));
	if (const auto Known = Member(*Reply, TEXT("labels")))
		for (const auto& Column : Known->Values)
			for (const auto& Pair : Column.Value->AsArray())
				Labels.FindOrAdd(FString(Column.Key)).Add(Pair->AsArray()[0]->AsString(), Pair->AsArray()[1]->AsString());
}

const FCells* FDataRows::At(int32 Row) const
{
	const auto* Found = Row >= 0 ? Blocks.Find(Row / Block) : nullptr;
	return Found && Found->IsValidIndex(Row % Block) ? &(*Found)[Row % Block]->AsArray() : nullptr;
}

TSharedPtr<FJsonObject> FDataRows::Cell(int32 Row, const FString& Column) const
{
	const auto* Cells = At(Row);
	const int32 Place = Columns.IndexOfByKey(Column);
	return Cells && Cells->IsValidIndex(Place) ? (*Cells)[Place]->AsObject() : nullptr;
}

FCells FDataRows::Key(int32 Row) const
{
	FCells Result;
	const auto* Cells = At(Row);
	for (const FString& Name : Keys)
		if (const int32 Place = Columns.IndexOfByKey(Name); Cells && Cells->IsValidIndex(Place)) Result.Add((*Cells)[Place]);
	return Result;
}

const FString* FDataRows::Label(const FString& Column, const FString& Value) const
{
	const auto* Known = Labels.Find(Column);
	return Known ? Known->Find(Value) : nullptr;
}
}
