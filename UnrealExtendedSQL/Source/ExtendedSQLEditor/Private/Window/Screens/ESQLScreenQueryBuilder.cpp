// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenQuery.h"

namespace ESQL::Window
{
namespace
{
	FString Suffix(int32 Index) { return Index ? FString::Printf(TEXT(":%d"), Index) : FString(); }
	FString PairSuffix(int32 Join, int32 Pair) { return Join || Pair ? FString::Printf(TEXT(":%d.%d"), Join, Pair) : FString(); }
	FString Own(const FString& Side, const FString& Column) { return FOpenQuery::AliasOf(Side) + TEXT(".") + Column; }

	/** "b.stars" is the side "right" and the column "stars". */
	void SplitOwn(const FString& Text, FString& Side, FString& Column)
	{
		FString Alias;
		if (!Text.Split(TEXT("."), &Alias, &Column)) { Side = TEXT("left"); Column = Text; return; }
		Side = FOpenQuery::SideOf(Alias);
	}

	FWidget Pick(const FString& Id, const TCHAR* Label, const TArray<FOption>& Values, const FString& Value)
	{
		FInput Look;
		Look.Label = Label;
		return Select(Id, Values, Value, Look);
	}

	TArray<FOption> TableNames(const FProject& Project, bool bNone)
	{
		TArray<FOption> Result;
		if (bNone) Result.Add({FString(), TEXT("No join")});
		for (const auto& Table : Project.Tables) Result.Add(Table.Name);
		return Result;
	}

	TArray<FString> ColumnNames(const FProject& Project, const FString& Table)
	{
		TArray<FString> Result;
		if (const auto* Info = Project.Table(Table)) for (const auto& Column : Info->Columns) Result.Add(Column.Name);
		return Result;
	}

	bool NeedsValue(const FJsonObject& Filter) { return !Str(Filter, TEXT("op")).StartsWith(TEXT("IS ")); }

	/** What an output shows: its value, a total, or the number of entries of a JSON column. */
	const TArray<FOption>& Totals()
	{
		static const TArray<FOption> All = {{TEXT(""), TEXT("Value")}, {TEXT("length"), TEXT("Number of entries")}, {TEXT("COUNT"), TEXT("Count")}, {TEXT("MIN"), TEXT("Minimum")},
			{TEXT("MAX"), TEXT("Maximum")}, {TEXT("SUM"), TEXT("Sum")}, {TEXT("AVG"), TEXT("Average")}};
		return All;
	}

	FString TotalName(const FString& Function)
	{
		const auto* Found = Totals().FindByPredicate([&Function](const FOption& Item) { return Item.Value == Function; });
		return Found ? Found->Text : Function;
	}

	void PutFilters(const FOpenQuery& Open, const FCells& Filters) { Open.Design->SetArrayField(TEXT("filters"), Filters); }
}

/** Every column of all tables once, with the design's entry if it has one. JSON columns also offer their number of entries. */
TArray<FQueryScreen::FChoice> FQueryScreen::Choices(const FOpenQuery& Open) const
{
	TArray<FChoice> Result;
	TArray<FString> Taken;
	const auto& Specs = Items(*Open.Design, TEXT("columns"));
	for (const auto& Item : Specs) Taken.Add(Str(*Item->AsObject(), TEXT("alias")));
	TSet<const FJsonObject*> Listed;
	const auto SideOf = [](const FJsonObject& Spec) { const FString Side = Str(Spec, TEXT("side")); return Side.IsEmpty() ? FString(TEXT("left")) : Side; };
	for (const FString& Side : Open.Sides())
	{
		const auto* Table = Source.Project().Table(Open.TableOf(Side));
		if (!Table) continue;
		for (const bool bLength : {false, true})
		{
			for (const auto& Column : Table->Columns)
			{
				if (bLength && Column.Type != TEXT("JSON")) continue;
				FChoice& Choice = Result.Add_GetRef({FString(), Side, &Column, bLength});
				for (const auto& Item : Specs)
				{
					const auto Spec = Item->AsObject();
					if (SideOf(*Spec) != Side || Str(*Spec, TEXT("column")) != Column.Name || Flag(*Spec, TEXT("length")) != bLength || !Str(*Spec, TEXT("aggregate")).IsEmpty()) continue;
					Choice.Spec = Spec;
					Choice.bOn = !Flag(*Spec, TEXT("hidden"));
					Choice.Key = Str(*Spec, TEXT("alias"));
					Listed.Add(Spec.Get());
					break;
				}
				if (Choice.Spec) continue;
				Choice.Key = FreeName((Side == TEXT("left") ? FString() : Table->Name + TEXT("_")) + Column.Name + (bLength ? TEXT("_count") : TEXT("")), Taken);
				Taken.Add(Choice.Key);
			}
		}
	}
	for (const auto& Item : Specs)
	{
		const auto Spec = Item->AsObject();
		if (Listed.Contains(Spec.Get())) continue;
		if (const auto From = Open.Source(*Spec); From.Column) Result.Add({Str(*Spec, TEXT("alias")), SideOf(*Spec), From.Column, Flag(*Spec, TEXT("length")), !Flag(*Spec, TEXT("hidden")), Spec});
	}
	return Result;
}

FWidget FQueryScreen::Builder(const FOpenQuery& Open)
{
	const auto Joins = Open.Joins();
	const auto Sides = Open.Sides();
	const TArray<FOption> Kinds = {TEXT("LEFT JOIN"), TEXT("INNER JOIN")};
	const auto Kind = [&](int32 I) { return Pick(TEXT("bind:join") + Suffix(I), TEXT("Join type"), Kinds, Joins[I].bLeft ? TEXT("LEFT JOIN") : TEXT("INNER JOIN")); };
	const auto Joined = [&](int32 I) { return Pick(TEXT("vq:join") + Suffix(I), TEXT("Join table"), TableNames(Source.Project(), true), Joins.IsValidIndex(I) ? Joins[I].Table : FString()); };

	FItems Lines = {Brow(TEXT("FROM"), {Pick(TEXT("vq:table"), TEXT("Source table"), TableNames(Source.Project(), false), Open.TableOf({})), Joins.IsEmpty() ? None() : Kind(0), Joined(0)})};
	for (int32 I = 0; I < Joins.Num(); ++I)
	{
		const auto& Join = Joins[I];
		if (I) Lines.Add(Brow(TEXT("JOIN"), {Kind(I), Joined(I)}));
		FItems On;
		TArray<FOption> Right;
		for (const FString& Column : ColumnNames(Source.Project(), Join.Table)) Right.Add(Own(Join.Side, Column));
		for (int32 N = 0; N < Join.Pairs.Num(); ++N)
		{
			TArray<FOption> Left;
			for (int32 S = 0; S <= I; ++S)
				if (N == 0 || Sides[S] == Join.From) for (const FString& Column : ColumnNames(Source.Project(), Open.TableOf(Sides[S]))) Left.Add(Own(Sides[S], Column));
			if (N) On.Add(Mute(TEXT("AND")));
			On.Append({Pick(TEXT("vq:left") + PairSuffix(I, N), TEXT("Left join column"), Left, Own(Join.From, Join.Pairs[N].Key)), Text(TEXT("=")),
				Pick(TEXT("vq:right") + PairSuffix(I, N), TEXT("Right join column"), Right, Own(Join.Side, Join.Pairs[N].Value))});
			if (Join.Pairs.Num() > 1) On.Add(Btn(FString::Printf(TEXT("vqPairDrop:%d.%d"), I, N), {}, TEXT("close"), TEXT("clear"), TEXT("Remove this column pair")));
		}
		On.Add(Btn(FString::Printf(TEXT("vqPair:%d"), I), TEXT("Match another column"), TEXT("plus")));
		if (I == Joins.Num() - 1 && Joins.Num() < 24) On.Add(Btn(TEXT("vqJoin"), TEXT("Add join"), TEXT("link")));
		Lines.Add(Brow(TEXT("ON"), On));
	}

	FItems Ticks;
	for (const auto& Choice : Choices(Open))
	{
		const auto From = Open.Source(Choice.Side, Choice.Column->Name);
		const FString Total = Choice.Spec ? Str(*Choice.Spec, TEXT("aggregate")) : FString();
		FInput Look;
		Look.Tip = From.Table + TEXT(".") + Choice.Column->Name + TEXT(" · ") + (Choice.bLength ? FString(TEXT("INTEGER? · number of entries"))
			: Choice.Column->Type + (From.bNullable ? TEXT("?") : TEXT("")) + (Total.IsEmpty() ? FString() : TEXT(" · ") + TotalName(Total).ToLower()));
		Look.Class = TEXT("small");
		const FWidget Box = Check(TEXT("proj:") + Choice.Key, Choice.Key, Choice.bOn, Look);
		if (!Total.IsEmpty()) Ticks.Add(Row({Box, Tag(TotalName(Total), TEXT("warn"))}, 4));
		else if (Choice.Column->Type == TEXT("JSON") && !Choice.bLength) Ticks.Add(Row({Box, Tag(TEXT("JSON"), TEXT("info"))}, 4));
		else Ticks.Add(Box);
	}
	Ticks.Append({Btn(TEXT("vq-all"), TEXT("Select all"), {}, TEXT("clear small")),
		Btn(TEXT("vqColumns"), TEXT("Order and names"), TEXT("details"), TEXT("clear small"), TEXT("Order, names and totals of the columns"))});
	Lines.Add(Brow(TEXT("SELECT"), Ticks));

	TArray<FOption> Columns = {{FString(), TEXT("No filter")}};
	for (const FString& Side : Sides)
		for (const FString& Column : ColumnNames(Source.Project(), Open.TableOf(Side)))
			if (Open.Source(Side, Column).Kind != TEXT("bytes")) Columns.Add({Own(Side, Column), Joins.IsEmpty() ? Column : Own(Side, Column)});
	const auto& Filters = Items(*Open.Design, TEXT("filters"));
	if (Filters.IsEmpty()) Lines.Add(Brow(TEXT("WHERE"), Filter(Open, nullptr, 0, Columns, true)));
	for (int32 I = 0; I < Filters.Num(); ++I) Lines.Add(Brow(I ? TEXT("AND") : TEXT("WHERE"), Filter(Open, Filters[I]->AsObject().Get(), I, Columns, I == Filters.Num() - 1)));

	TArray<FOption> Sorts = {{FString(), TEXT("No order")}};
	TArray<FString> Plain;
	bool bGrouped = false;
	for (const auto& Item : Items(*Open.Design, TEXT("columns")))
	{
		const auto& Spec = *Item->AsObject();
		if (Flag(Spec, TEXT("hidden"))) continue;
		Sorts.Add({Str(Spec, TEXT("id")), Str(Spec, TEXT("alias"))});
		if (Str(Spec, TEXT("aggregate")).IsEmpty()) Plain.Add(Str(Spec, TEXT("alias")));
		else bGrouped = true;
	}
	if (bGrouped) Lines.Add(Brow(TEXT("GROUP BY"), {Mono(Plain.IsEmpty() ? FString(TEXT("All rows")) : FString::Join(Plain, TEXT(", ")))}));
	FItems Order;
	const auto& Used = Items(*Open.Design, TEXT("order"));
	for (int32 I = 0; I < FMath::Max(1, Used.Num()); ++I)
	{
		const FString Id = Used.IsValidIndex(I) ? Str(*Used[I]->AsObject(), TEXT("id")) : FString();
		Order.Add(Pick(TEXT("vq:order") + Suffix(I), TEXT("Order by"), Sorts, Id));
		if (!Id.IsEmpty()) Order.Add(Pick(TEXT("bind:order") + Suffix(I), TEXT("Sort direction"), {TEXT("DESC"), TEXT("ASC")}, Str(*Used[I]->AsObject(), TEXT("direction"))));
	}
	if (!Used.IsEmpty() && Used.Num() < Sorts.Num() - 1) Order.Add(Btn(TEXT("vqOrder"), TEXT("Then by"), TEXT("plus")));
	Lines.Add(Brow(TEXT("ORDER BY"), Order));
	Lines.Add(W.Live(TEXT("query sql"), [this]() -> FWidget
	{
		const auto Now = Queries.Open();
		return Pre(Now ? Now->Sql.TrimEnd() : FString());
	}));
	return Scroll(TEXT("builder ") + Open.Id, Col(Lines, 0));
}

FItems FQueryScreen::Filter(const FOpenQuery& Open, const FJsonObject* Spec, int32 Index, const TArray<FOption>& Columns, bool bLast)
{
	const FString Part = Suffix(Index);
	if (!Spec) return {Pick(TEXT("vq:where"), TEXT("Filter column"), Columns, {})};
	FItems Result = {Pick(TEXT("vq:where") + Part, TEXT("Filter column"), Columns, Own(Str(*Spec, TEXT("side")), Str(*Spec, TEXT("column")))),
		Pick(TEXT("vq:op") + Part, TEXT("Filter operator"), {TEXT("="), TEXT("!="), TEXT(">"), TEXT(">="), TEXT("<"), TEXT("<="), TEXT("LIKE"), TEXT("IS NULL"), TEXT("IS NOT NULL")}, Str(*Spec, TEXT("op")))};
	if (NeedsValue(*Spec))
	{
		const auto Fixed = Member(*Spec, TEXT("value"));
		Result.Add(Pick(TEXT("vq:by") + Part, TEXT("Compare with"), {FOption(TEXT("name"), TEXT("Parameter")), FOption(TEXT("value"), TEXT("Fixed value"))}, Fixed ? TEXT("value") : TEXT("name")));
		FInput Look;
		if (Fixed)
		{
			const auto Values = FixedChoices(Open, *Spec);
			Look.Label = TEXT("Filter value");
			Result.Add(Values.IsEmpty() ? Input(TEXT("vq:value") + Part, Str(*Fixed, TEXT("value")), Look) : Select(TEXT("vq:value") + Part, Values, Str(*Fixed, TEXT("value")), Look));
		}
		else
		{
			const FString Name = Str(*Spec, TEXT("name"));
			Look.Label = TEXT("Parameter name");
			Result.Add(Window::Fixed(Input(TEXT("vq:name") + Part, Name, Look), 110));
			// The tool knows the control after it has seen the new filter.
			Result.Add(W.Live(TEXT("query input ") + Name, [this, Name]() -> FWidget
			{
				const auto Now = Queries.Open();
				const auto* Known = Now ? Now->Inputs.FindByPredicate([&Name](const TSharedPtr<FJsonObject>& Item) { return Str(*Item, TEXT("name")) == Name; }) : nullptr;
				return Known ? Queries.Control(**Known) : Queries.Control(*Json({{TEXT("name"), Name}, {TEXT("value"), TEXT("")}}));
			}));
		}
	}
	if (Open.Sides().Num() > 1)
	{
		FInput Look;
		Look.Class = TEXT("small");
		Result.Add(Check(TEXT("vq:on") + Part, TEXT("In join"), Flag(*Spec, TEXT("on")), Look));
	}
	if (bLast) Result.Add(Btn(TEXT("vqFilter"), TEXT("Add filter"), TEXT("plus")));
	return Result;
}

TArray<FOption> FQueryScreen::FixedChoices(const FOpenQuery& Open, const FJsonObject& Spec)
{
	const auto From = Open.Source(Spec);
	if (!From.Column || Str(Spec, TEXT("op")) == TEXT("LIKE")) return {};
	if (From.Column->Type == TEXT("BOOLEAN")) return {FOption(TEXT("0"), TEXT("False")), FOption(TEXT("1"), TEXT("True"))};
	const auto* Own = Source.Project().Table(From.Table);
	const bool bReference = !From.Column->RefTable.IsEmpty();
	const FString Table = bReference ? From.Column->RefTable : Own && Own->Keys == TArray<FString>{From.Column->Name} ? From.Table : FString();
	const FString Column = bReference ? From.Column->RefColumn : From.Column->Name;
	const auto* Parent = Source.Project().Table(Table);
	if (Parent && Parent->Rows > 0 && Parent->Rows <= 500)
	{
		if (KeysOf != Source.Project().Revision) { Keys.Reset(); KeysOf = Source.Project().Revision; }
		const FString Key = Table + TEXT(".") + Column;
		if (const auto* Known = Keys.Find(Key)) return *Known;
		TArray<FOption> Result;
		if (const auto Reply = Source.Call(TEXT("page"), Json({{TEXT("table"), Table}, {TEXT("limit"), 500}})))
		{
			const auto Names = Strings(*Reply, TEXT("columns"));
			const int32 At = Names.IndexOfByKey(Column), Label = Names.IndexOfByKey(Str(*Parent->Json, TEXT("label")));
			for (const auto& Line : Items(*Reply, TEXT("rows")))
			{
				const auto& Cells = Line->AsArray();
				const FString Value = Str(*Cells[At]->AsObject(), TEXT("value"));
				const bool bLabel = Cells.IsValidIndex(Label) && !IsNull(*Cells[Label]->AsObject());
				Result.Add({Value, bLabel ? Str(*Cells[Label]->AsObject(), TEXT("value")) : Value});
			}
		}
		return Keys.Add(Key, Result);
	}
	TArray<FOption> Result;
	for (const FString& Choice : From.Column->Choices) Result.Add(Choice);
	return Result;
}

/** Gives a filter a parameter or a fixed value, with a value that exists where there is one. */
void FQueryScreen::Compare(FJsonObject& Spec, bool bValue)
{
	const auto Open = Queries.Open();
	for (const TCHAR* Part : {TEXT("name"), TEXT("value"), TEXT("default")}) Spec.RemoveField(Part);
	if (!NeedsValue(Spec)) return;
	if (!bValue)
	{
		TArray<FString> Taken;
		for (const auto& Item : Items(*Open->Design, TEXT("filters"))) if (Item->AsObject().Get() != &Spec) Taken.Add(Str(*Item->AsObject(), TEXT("name")));
		Spec.SetStringField(TEXT("name"), FreeName(Str(Spec, TEXT("column")), Taken));
		return;
	}
	const auto From = Open->Source(Spec);
	const auto Values = FixedChoices(*Open, Spec);
	const bool bReal = From.Kind == TEXT("double"), bWhole = From.Kind == TEXT("int64");
	FString Text = bReal ? TEXT("0.0") : bWhole ? TEXT("0") : TEXT("");
	if (!Values.IsEmpty()) Text = Values[0].Value;
	else if (const auto Reply = Source.Call(TEXT("page"), Json({{TEXT("table"), From.Table}, {TEXT("limit"), 1}})))
	{
		const int32 At = Strings(*Reply, TEXT("columns")).IndexOfByKey(Str(Spec, TEXT("column")));
		const auto& Rows = Items(*Reply, TEXT("rows"));
		if (Rows.Num() && Rows[0]->AsArray().IsValidIndex(At))
			if (const auto First = Rows[0]->AsArray()[At]->AsObject(); !IsNull(*First) && Str(*First, TEXT("type")) != TEXT("blob")) Text = Str(*First, TEXT("value"));
	}
	Spec.SetObjectField(TEXT("value"), Cell(bReal ? TEXT("real") : bWhole ? TEXT("integer") : TEXT("text"), Text));
}

/** A pin that changes its column gets a new ID. Its old ID is retired with it. */
void FQueryScreen::SetFilter(int32 Index, const FString& Side, const FString& Column)
{
	const auto Open = Queries.Open();
	const auto& All = Items(*Open->Design, TEXT("filters"));
	const auto Old = All.IsValidIndex(Index) ? All[Index]->AsObject() : nullptr;
	const FString Op = Old ? Str(*Old, TEXT("op")) : FString(TEXT("="));
	const bool bValue = Old && Old->HasField(TEXT("value"));
	if (Old) Open->Remove([Gone = Old.Get()](const FJsonObject& Spec) { return &Spec == Gone; });
	if (Column.IsEmpty()) return;
	const auto Spec = Json({{TEXT("id"), Open->NewPin(TEXT("in_"))}, {TEXT("column"), Column}, {TEXT("op"), Op}});
	if (Side != TEXT("left")) Spec->SetStringField(TEXT("side"), Side);
	if (Op == TEXT("LIKE") && Open->Source(*Spec).Kind != TEXT("text")) Spec->SetStringField(TEXT("op"), TEXT("="));
	FCells Filters = Items(*Open->Design, TEXT("filters"));
	Filters.Insert(MakeShared<FJsonValueObject>(Spec), FMath::Min(Index, Filters.Num()));
	PutFilters(*Open, Filters);
	Compare(*Spec, bValue);
}

void FQueryScreen::Tick(const FString& Key, bool bOn)
{
	const auto Open = Queries.Open();
	if (!Open || !Open->IsVisual()) return;
	const auto All = Choices(*Open);
	const auto* Choice = All.FindByPredicate([&Key](const FChoice& Item) { return Item.Key.Equals(Key, ESearchCase::CaseSensitive); });
	if (!Choice) return;
	Open->Notice.Reset();
	if (Choice->Spec)
	{
		if (Open->ShowOutput(Str(*Choice->Spec, TEXT("id")), bOn)) return;
		W.SetValue(TEXT("proj:") + Key, TEXT("true"));
		W.Fail(TEXT("The query needs at least one output field."));
		return;
	}
	if (!bOn) return;
	FCells Columns = Items(*Open->Design, TEXT("columns"));
	Columns.Add(MakeShared<FJsonValueObject>(Open->NewOutput(Open->NewPin(TEXT("out_")), Choice->Side, *Choice->Column, Choice->Key, Choice->bLength)));
	Open->Design->SetArrayField(TEXT("columns"), Columns);
}

bool FQueryScreen::Build(const FString& Key, const FString& Rest, const FString& Value, FString& Error)
{
	const auto Open = Queries.Open();
	if (!Open || !Open->IsVisual()) return true;
	const int32 Index = FCString::Atoi(*Rest);
	auto& Design = *Open->Design;
	FString Side, Column;
	if (Key == TEXT("table"))
	{
		if (Value != Open->TableOf({})) Queries.Select(Value);
		return true;
	}
	Open->Notice.Reset();
	if (Key == TEXT("join")) { Open->SetJoin(Index, Value); return true; }
	if (Key == TEXT("joinkind") || Key == TEXT("left") || Key == TEXT("right"))
	{
		const auto At = PairIndex(Rest);
		auto Joins = Open->Joins();
		if (!Joins.IsValidIndex(At.Key)) return true;
		auto& Join = Joins[At.Key];
		if (Key == TEXT("joinkind")) Join.bLeft = Value.StartsWith(TEXT("LEFT"));
		else if (Join.Pairs.IsValidIndex(At.Value))
		{
			SplitOwn(Value, Side, Column);
			auto& Pair = Join.Pairs[At.Value];
			(Key == TEXT("left") ? Pair.Key : Pair.Value) = Column;
			// All pairs of a join start from one table.
			if (Key == TEXT("left") && Side != Join.From) { Join.From = Side; Join.Pairs = {TPair<FString, FString>(Pair)}; }
		}
		Open->WriteJoin(At.Key, Join);
		return true;
	}
	if (Key == TEXT("where"))
	{
		SplitOwn(Value, Side, Column);
		SetFilter(Index, Side, Column);
		return true;
	}
	if (Key == TEXT("order") || Key == TEXT("direction"))
	{
		FCells Order = Items(Design, TEXT("order"));
		if (Key == TEXT("direction")) { if (Order.IsValidIndex(Index)) Order[Index]->AsObject()->SetStringField(TEXT("direction"), Value); return true; }
		const bool bUsed = Order.ContainsByPredicate([&Value](const TSharedPtr<FJsonValue>& Item) { return Str(*Item->AsObject(), TEXT("id")) == Value; });
		if (Value.IsEmpty()) { if (Order.IsValidIndex(Index)) Order.RemoveAt(Index); }
		else if (!bUsed)
		{
			const FString Direction = Order.IsValidIndex(Index) ? Str(*Order[Index]->AsObject(), TEXT("direction")) : FString(TEXT("ASC"));
			const TSharedPtr<FJsonValue> Sort = MakeShared<FJsonValueObject>(Json({{TEXT("id"), Value}, {TEXT("direction"), Direction}}));
			if (Order.IsValidIndex(Index)) Order[Index] = Sort;
			else Order.Add(Sort);
		}
		Design.SetArrayField(TEXT("order"), Order);
		return true;
	}
	const auto& Filters = Items(Design, TEXT("filters"));
	if (!Filters.IsValidIndex(Index)) return true;
	const auto Spec = Filters[Index]->AsObject();
	if (Key == TEXT("op"))
	{
		const bool bValue = Spec->HasField(TEXT("value")), bHad = NeedsValue(*Spec);
		Spec->SetStringField(TEXT("op"), Value);
		if (!NeedsValue(*Spec) || !bHad) Compare(*Spec, bValue);
	}
	else if (Key == TEXT("by")) Compare(*Spec, Value == TEXT("value"));
	else if (Key == TEXT("on"))
	{
		if (Value == TEXT("true")) Spec->SetBoolField(TEXT("on"), true);
		else Spec->RemoveField(TEXT("on"));
	}
	else if (Key == TEXT("name"))
	{
		const FString Name = Value.TrimStartAndEnd(), Old = Str(*Spec, TEXT("name"));
		if (Name == Old) return true;
		if (!IsSqlName(Name)) { Error = TEXT("Use a lower_case name for the parameter."); return false; }
		if (Open->Param(Name)) { Error = TEXT("Another filter already uses this name."); return false; }
		if (const auto* Known = Queries.Values.Find(Old)) Queries.Values.Add(Name, TOptional<FString>(*Known));
		Spec->SetStringField(TEXT("name"), Name);
	}
	else if (Key == TEXT("value"))
	{
		const auto Made = FOpenQueries::CellOf(Open->Source(*Spec).Kind, Value, Str(*Spec, TEXT("column")), Error);
		if (!Made) return false;
		Spec->SetObjectField(TEXT("value"), Made);
	}
	return true;
}

bool FQueryScreen::BuildCommand(const FString& Name, const FString& Key)
{
	const auto Open = Queries.Open();
	if (Name == TEXT("vqFixture"))
	{
		FString Error;
		if (!Open->UseFixture(Error)) { W.Fail(Error); return true; }
		Changed();
		return true;
	}
	if (!Open || !Open->IsVisual()) return false;
	auto& Design = *Open->Design;
	const int32 Index = FCString::Atoi(*Key);
	if (Name == TEXT("vq-all"))
	{
		for (const auto& Choice : Choices(*Open)) if (!Choice.bOn) Tick(Choice.Key, true);
	}
	else if (Name == TEXT("vqFilter"))
	{
		const auto& Filters = Items(Design, TEXT("filters"));
		const int32 Count = Filters.Num();
		for (const FString& Side : Open->Sides())
		{
			for (const FString& Column : ColumnNames(Source.Project(), Open->TableOf(Side)))
			{
				const FString Kind = Open->Source(Side, Column).Kind;
				if (Kind.IsEmpty() || Kind == TEXT("bytes")) continue;
				if (Filters.ContainsByPredicate([&](const TSharedPtr<FJsonValue>& Item) { return Own(Str(*Item->AsObject(), TEXT("side")), Str(*Item->AsObject(), TEXT("column"))) == Own(Side, Column); })) continue;
				SetFilter(Count, Side, Column);
				break;
			}
			if (Items(Design, TEXT("filters")).Num() > Count) break;
		}
	}
	else if (Name == TEXT("vqOrder"))
	{
		FCells Order = Items(Design, TEXT("order"));
		for (const auto& Item : Items(Design, TEXT("columns")))
		{
			const FString Id = Str(*Item->AsObject(), TEXT("id"));
			if (Flag(*Item->AsObject(), TEXT("hidden")) || Order.ContainsByPredicate([&Id](const TSharedPtr<FJsonValue>& Sort) { return Str(*Sort->AsObject(), TEXT("id")) == Id; })) continue;
			Order.Add(MakeShared<FJsonValueObject>(Json({{TEXT("id"), Id}, {TEXT("direction"), TEXT("ASC")}})));
			break;
		}
		Design.SetArrayField(TEXT("order"), Order);
	}
	else if (Name == TEXT("vqPair"))
	{
		auto Joins = Open->Joins();
		if (!Joins.IsValidIndex(Index)) return true;
		auto& Join = Joins[Index];
		auto Left = ColumnNames(Source.Project(), Open->TableOf(Join.From)), Right = ColumnNames(Source.Project(), Join.Table);
		for (const auto& Pair : Join.Pairs) { Left.Remove(Pair.Key); Right.Remove(Pair.Value); }
		if (Left.IsEmpty() || Right.IsEmpty()) { W.Fail(TEXT("All columns are matched already.")); return true; }
		const FString* Both = Left.FindByPredicate([&Right](const FString& Column) { return Right.Contains(Column); });
		Join.Pairs.Emplace(Both ? *Both : Left[0], Both ? *Both : Right[0]);
		Open->WriteJoin(Index, Join);
	}
	else if (Name == TEXT("vqPairDrop"))
	{
		const auto At = PairIndex(Key);
		auto Joins = Open->Joins();
		if (!Joins.IsValidIndex(At.Key) || !Joins[At.Key].Pairs.IsValidIndex(At.Value)) return true;
		Joins[At.Key].Pairs.RemoveAt(At.Value);
		Open->WriteJoin(At.Key, Joins[At.Key]);
	}
	else if (Name == TEXT("vqJoin")) Open->SetJoin(Open->Joins().Num(), Open->NextJoin());
	else if (Name == TEXT("vqVersion"))
	{
		const int32 Version = Int(Design, TEXT("version"));
		Design.SetNumberField(TEXT("version"), FMath::Max(1, Version) + 1);
	}
	else if (Name == TEXT("vqColumns")) { Outputs = Items(*Copy(Design), TEXT("columns")); ShowOutputs(); return true; }
	else if (Name == TEXT("outUp") || Name == TEXT("outDown") || Name == TEXT("outDrop"))
	{
		const int32 Other = Index + (Name == TEXT("outUp") ? -1 : 1);
		if (Name == TEXT("outDrop")) { if (Outputs.IsValidIndex(Index)) Outputs.RemoveAt(Index); }
		else if (Outputs.IsValidIndex(Index) && Outputs.IsValidIndex(Other)) Outputs.Swap(Index, Other);
		ShowOutputs();
		return true;
	}
	else if (Name == TEXT("applyColumns"))
	{
		FString Error;
		if (!ApplyOutputs(Error)) { W.Fail(Error); return true; }
		W.CloseModal();
	}
	else return false;
	Changed();
	return true;
}

// Order, names and totals of the outputs

void FQueryScreen::ShowOutputs()
{
	const auto Open = Queries.Open();
	TArray<TArray<FCell>> Lines;
	for (int32 I = 0; I < Outputs.Num(); ++I)
	{
		const auto& Spec = *Outputs[I]->AsObject();
		const auto From = Open->Source(Spec);
		const bool bNumber = From.Kind == TEXT("int64") || From.Kind == TEXT("double");
		TArray<FOption> How;
		for (const auto& Item : Totals())
			if ((Item.Value != TEXT("length") || (From.Column && From.Column->Type == TEXT("JSON"))) && (bNumber || (Item.Value != TEXT("SUM") && Item.Value != TEXT("AVG")))) How.Add(Item);
		FInput Name, Shown;
		Name.Label = FString::Printf(TEXT("Name of column %d"), I + 1);
		Shown.Label = FString::Printf(TEXT("Show column %d"), I + 1);
		const FString Total = Flag(Spec, TEXT("length")) ? FString(TEXT("length")) : Str(Spec, TEXT("aggregate"));
		Lines.Add({FCell(Mono(Own(Str(Spec, TEXT("side")), Str(Spec, TEXT("column"))))), FCell(Input(FString::Printf(TEXT("vq:outname:%d"), I), Str(Spec, TEXT("alias")), Name)),
			FCell(Pick(FString::Printf(TEXT("vq:outvalue:%d"), I), *FString::Printf(TEXT("Value of column %d"), I + 1), How, Total)),
			FCell(Check(FString::Printf(TEXT("vq:outshown:%d"), I), {}, !Flag(Spec, TEXT("hidden")), Shown)),
			FCell(Row({Btn(FString::Printf(TEXT("outUp:%d"), I), {}, TEXT("up"), TEXT("clear"), TEXT("Move up"), I == 0), Btn(FString::Printf(TEXT("outDown:%d"), I), {}, TEXT("down"), TEXT("clear"), TEXT("Move down"), I == Outputs.Num() - 1),
				Btn(FString::Printf(TEXT("outDrop:%d"), I), {}, TEXT("trash"), TEXT("clear"), TEXT("Remove column"), Outputs.Num() == 1)}))});
	}
	TArray<FOption> All = {{FString(), TEXT("Choose…")}};
	for (const FString& Side : Open->Sides()) for (const FString& Column : ColumnNames(Source.Project(), Open->TableOf(Side))) All.Add(Own(Side, Column));
	W.Modal(TEXT("Columns of ") + Open->Id, {SimpleGrid({TEXT("Column"), TEXT("Name"), TEXT("Value"), TEXT("Shown"), TEXT("")}, Lines),
		Field(TEXT("Add a column"), Pick(TEXT("vq:outadd"), TEXT("Add a column"), All, {})),
		P(TEXT("A count, sum or other total makes one row for each combination of the plain values."), TEXT("small mute")), ModalBtns(TEXT("applyColumns"), TEXT("Apply columns"))}, TEXT("wide"));
}

void FQueryScreen::OutputChanged(const FString& Key, int32 Index, const FString& Value)
{
	const auto Open = Queries.Open();
	if (!Open || !Open->IsVisual()) return;
	if (Key == TEXT("outadd"))
	{
		FString Side, Column;
		SplitOwn(Value, Side, Column);
		const auto From = Open->Source(Side, Column);
		if (!From.Column) return;
		TArray<FString> Taken;
		for (const auto& Item : Outputs) Taken.Add(Str(*Item->AsObject(), TEXT("alias")));
		Outputs.Add(MakeShared<FJsonValueObject>(Open->NewOutput(Open->NewPin(TEXT("out_"), Outputs), Side, *From.Column, FreeName(Column, Taken))));
		ShowOutputs();
		return;
	}
	if (!Outputs.IsValidIndex(Index)) return;
	auto& Spec = *Outputs[Index]->AsObject();
	if (Key == TEXT("outname")) Spec.SetStringField(TEXT("alias"), Value.TrimStartAndEnd());
	else if (Key == TEXT("outshown"))
	{
		if (Value == TEXT("true")) Spec.RemoveField(TEXT("hidden"));
		else Spec.SetBoolField(TEXT("hidden"), true);
	}
	else if (Key == TEXT("outvalue"))
	{
		for (const TCHAR* Part : {TEXT("aggregate"), TEXT("length"), TEXT("type"), TEXT("pin")}) Spec.RemoveField(Part);
		if (Value == TEXT("length")) Spec.SetBoolField(TEXT("length"), true);
		else if (!Value.IsEmpty()) Spec.SetStringField(TEXT("aggregate"), Value);
		else if (const auto From = Open->Source(Spec); From.Column)
		{
			const auto Plain = Open->NewOutput(TEXT("x"), {}, *From.Column, TEXT("x"));
			for (const TCHAR* Part : {TEXT("type"), TEXT("pin")}) if (Plain->HasField(Part)) Spec.SetStringField(Part, Str(*Plain, Part));
		}
	}
}

bool FQueryScreen::ApplyOutputs(FString& Error)
{
	const auto Open = Queries.Open();
	TSet<FString> Names, Kept, Shown;
	for (const auto& Item : Outputs)
	{
		const auto& Spec = *Item->AsObject();
		const FString Name = Str(Spec, TEXT("alias"));
		Kept.Add(Str(Spec, TEXT("id")));
		if (Flag(Spec, TEXT("hidden"))) continue;
		if (!IsSqlName(Name)) Error = TEXT("Use lower-case letters, digits and _ for the name of ") + Str(Spec, TEXT("column")) + TEXT(".");
		else if (Names.Contains(Name)) Error = TEXT("Two columns have the name ") + Name + TEXT(".");
		if (!Error.IsEmpty()) return false;
		Names.Add(Name);
		Shown.Add(Str(Spec, TEXT("id")));
	}
	if (Shown.IsEmpty()) { Error = TEXT("The query needs at least one output field."); return false; }
	// Removed pins are retired by their IDs. The new list then takes the place of the old one.
	FCells All = Outputs;
	for (const auto& Item : Items(*Open->Design, TEXT("columns"))) if (!Kept.Contains(Str(*Item->AsObject(), TEXT("id")))) All.Add(Item);
	Open->Design->SetArrayField(TEXT("columns"), All);
	TSet<FString> Filters;
	for (const auto& Item : Items(*Open->Design, TEXT("filters"))) Filters.Add(Str(*Item->AsObject(), TEXT("id")));
	Open->Remove([&](const FJsonObject& Spec) { const FString Id = Str(Spec, TEXT("id")); return !Kept.Contains(Id) && !Filters.Contains(Id); });
	FCells Order = Items(*Open->Design, TEXT("order"));
	Order.RemoveAll([&Shown](const TSharedPtr<FJsonValue>& Sort) { return !Shown.Contains(Str(*Sort->AsObject(), TEXT("id"))); });
	Open->Design->SetArrayField(TEXT("order"), Order);
	Open->Notice.Reset();
	Outputs.Reset();
	return true;
}
}
