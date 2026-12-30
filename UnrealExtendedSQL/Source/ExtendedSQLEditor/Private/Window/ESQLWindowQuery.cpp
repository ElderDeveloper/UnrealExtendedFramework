// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowQuery.h"

#include "ESQLWindow.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/DefaultValueHelper.h"

namespace ESQL::Window
{
namespace
{
	FString KindOf(const FString& Type)
	{
		if (Type == TEXT("TEXT") || Type == TEXT("JSON")) return TEXT("text");
		if (Type == TEXT("INTEGER") || Type == TEXT("BOOLEAN")) return TEXT("int64");
		if (Type == TEXT("REAL")) return TEXT("double");
		return Type == TEXT("BLOB") ? TEXT("bytes") : TEXT("");
	}

	TSharedPtr<FJsonObject> ParseText(const FString& Text)
	{
		FEFJsonObject Parsed;
		return UEFJsonLibrary::ParseJsonObject(Text, Parsed) && Parsed.IsValid() ? Parsed.Object : nullptr;
	}

	/** The lists that a design may leave out are there, so nobody has to ask. */
	TSharedPtr<FJsonObject> Full(const TSharedPtr<FJsonObject>& Design)
	{
		if (!Design) return nullptr;
		const auto Result = Copy(*Design);
		for (const TCHAR* List : {TEXT("filters"), TEXT("order")})
			if (!Result->HasField(List)) Result->SetArrayField(List, {});
		return Result;
	}

	class FProjectSource final : public IQuerySource
	{
	public:
		explicit FProjectSource(FWindow& In) : W(In) {}
		virtual const FProject& Project() const override { return W.Project; }
		virtual TSharedPtr<FJsonObject> Call(const FString& Action, const TSharedPtr<FJsonObject>& Request, FString* OutError) override { return W.Call(Action, Request, OutError); }
		virtual void Later(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FDone Done, double Delay) override { W.Later(Slot, Action, Request, MoveTemp(Done), Delay); }
		virtual void Drop(const FString& Slot) override { W.Drop(Slot); }
		virtual bool IsShown() const override { return W.Tab == TEXT("query"); }
		virtual void Show() override { W.Go(TEXT("query")); }
		virtual FString& Query() override { return W.Query; }
		virtual FString& Table() override { return W.Table; }

	private:
		FWindow& W;
	};

	bool ByPoint(const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; }
	bool IsBase(const FString& Side) { return Side.IsEmpty() || Side == TEXT("left"); }
	FString SideIn(const FJsonObject& Spec) { const FString Side = Str(Spec, TEXT("side")); return IsBase(Side) ? FString(TEXT("left")) : Side; }

	FCells PairCells(const TArray<TPair<FString, FString>>& Pairs)
	{
		FCells Result;
		for (const auto& Pair : Pairs) Result.Add(MakeShared<FJsonValueObject>(Json({{TEXT("left"), Pair.Key}, {TEXT("right"), Pair.Value}})));
		return Result;
	}
}

FOpenQuery::FOpenQuery(FOpenQueries& In) : Owner(In), W(In.W), Origin(In.Origin.Get()) {}

FOpenQueries::FOpenQueries(FWindow& In) : W(In), Origin(MakeShared<FProjectSource>(In)) {}

FString Plain(const FJsonValue& Value)
{
	if (Value.Type == EJson::Boolean) return Value.AsBool() ? TEXT("1") : TEXT("0");
	FString Text;
	Value.TryGetString(Text);
	return Text;
}

FString Compact(const TSharedPtr<FJsonValue>& Value)
{
	if (!Value) return TEXT("null");
	if (Value->Type == EJson::Object) return Compact(Value->AsObject());
	if (Value->Type != EJson::Array) return UEFJsonLibrary::JsonValueToString(FEFJsonValue(Value));
	FString Result;
	for (const auto& Item : Value->AsArray()) Result += (Result.IsEmpty() ? TEXT("") : TEXT(",")) + Compact(Item);
	return TEXT("[") + Result + TEXT("]");
}

FString Compact(const TSharedPtr<FJsonObject>& Object)
{
	if (!Object) return TEXT("null");
	TArray<FString> Keys;
	Keys.Reserve(Object->Values.Num());
	for (const auto& Pair : Object->Values) Keys.Emplace(Pair.Key);
	Keys.Sort(ByPoint);
	FString Result;
	for (const FString& Key : Keys) Result += (Result.IsEmpty() ? TEXT("\"") : TEXT(",\"")) + Key + TEXT("\":") + Compact(Object->TryGetField(Key));
	return TEXT("{") + Result + TEXT("}");
}

TSharedRef<FJsonObject> Copy(const FJsonObject& Object)
{
	const TSharedPtr<const FJsonObject> From = MakeShared<FJsonObject>(Object);
	const TSharedPtr<FJsonObject> To = MakeShared<FJsonObject>();
	FJsonObject::Duplicate(From, To);
	return To.ToSharedRef();
}

FString Pascal(const FString& Name)
{
	TArray<FString> Parts;
	Name.ParseIntoArray(Parts, TEXT("_"));
	FString Result;
	for (const FString& Part : Parts) Result += Part.Left(1).ToUpper() + Part.Mid(1);
	return Result;
}

bool IsSqlName(const FString& Name)
{
	if (Name.IsEmpty() || Name.Len() > 64 || Name[0] < 'a' || Name[0] > 'z') return false;
	for (const TCHAR Letter : Name)
		if (!((Letter >= 'a' && Letter <= 'z') || (Letter >= '0' && Letter <= '9') || Letter == '_')) return false;
	return true;
}

FString FreeName(const FString& Name, const TArray<FString>& Taken)
{
	FString Result = Name;
	for (int32 I = 2; Taken.Contains(Result); ++I) Result = FString::Printf(TEXT("%s_%d"), *Name, I);
	return Result;
}

bool FOpenQuery::IsPending() const
{
	if (IsVisual()) return !OldDesign || Compact(OldDesign) != Compact(Design);
	return !Sql.Equals(OldSql, ESearchCase::CaseSensitive) || (IsSaved() && Compact(ParseText(OldContract)) != Compact(Contract));
}

TSharedPtr<FJsonObject> FOpenQuery::Param(const FString& Name) const
{
	if (!IsVisual() && !Contract) return nullptr;
	for (const auto& Item : Items(Edited(), IsVisual() ? TEXT("filters") : TEXT("parameters")))
		if (Str(*Item->AsObject(), TEXT("name")).Equals(Name)) return Item->AsObject();
	return nullptr;
}

TSharedPtr<FJsonObject> FOpenQuery::Pin(const FString& PinId) const
{
	if (!IsVisual() && !Contract) return nullptr;
	for (const TCHAR* List : {IsVisual() ? TEXT("filters") : TEXT("parameters"), TEXT("columns")})
		for (const auto& Item : Items(Edited(), List))
			if (Str(*Item->AsObject(), TEXT("id")) == PinId) return Item->AsObject();
	return nullptr;
}

// Tables and joins

TArray<FQueryJoin> FOpenQuery::Joins() const
{
	TArray<FQueryJoin> Result;
	const auto Add = [&Result](const FJsonObject& Spec, const FString& Side)
	{
		const FString From = Str(Spec, TEXT("from"));
		FQueryJoin& Join = Result.Add_GetRef({Side, From.IsEmpty() ? FString(TEXT("left")) : From, Str(Spec, TEXT("table")), Str(Spec, TEXT("kind")) == TEXT("LEFT")});
		for (const auto& Pair : Items(Spec, TEXT("pairs"))) Join.Pairs.Emplace(Str(*Pair->AsObject(), TEXT("left")), Str(*Pair->AsObject(), TEXT("right")));
	};
	if (!Design) return Result;
	if (const auto First = Member(*Design, TEXT("join"))) Add(*First, TEXT("right"));
	for (const auto& Item : Items(*Design, TEXT("joins"))) Add(*Item->AsObject(), Str(*Item->AsObject(), TEXT("side")));
	return Result;
}

TArray<FString> FOpenQuery::Sides() const
{
	TArray<FString> Result = {TEXT("left")};
	for (const auto& Join : Joins()) Result.Add(Join.Side);
	return Result;
}

FString FOpenQuery::TableOf(const FString& Side) const
{
	if (!Design) return {};
	if (IsBase(Side)) return Str(*Design, TEXT("table"));
	for (const auto& Join : Joins()) if (Join.Side == Side) return Join.Table;
	return {};
}

FString FOpenQuery::AliasOf(const FString& Side) { return IsBase(Side) ? FString(TEXT("a")) : Side == TEXT("right") ? FString(TEXT("b")) : Side; }
FString FOpenQuery::SideOf(const FString& Alias) { return Alias == TEXT("a") ? FString(TEXT("left")) : Alias == TEXT("b") ? FString(TEXT("right")) : Alias; }

FQuerySource FOpenQuery::Source(const FJsonObject& Spec) const { return Source(Str(Spec, TEXT("side")), Str(Spec, TEXT("column"))); }

FQuerySource FOpenQuery::Source(const FString& Side, const FString& Column) const
{
	FQuerySource Result;
	Result.Table = TableOf(Side);
	const auto* Table = Origin.Project().Table(Result.Table);
	Result.Column = Table ? Table->Column(Column) : nullptr;
	if (!Result.Column) return Result;
	Result.Kind = KindOf(Result.Column->Type);
	Result.bNullable = !Result.Column->bRequired;
	// Rows without a partner leave the columns of a LEFT JOIN empty.
	for (const auto& Join : Joins()) Result.bNullable |= Join.Side == Side && Join.bLeft;
	return Result;
}

/** How two tables belong together: a reference of the left one, else one of the right one. */
TArray<TPair<FString, FString>> FOpenQuery::Link(const FString& Left, const FString& Right) const
{
	const auto Find = [this](const FString& From, const FString& To, bool bSingle)
	{
		TArray<TPair<FString, FString>> Result;
		const auto* Table = Origin.Project().Table(From);
		if (!Table || !Table->Json) return Result;
		for (const auto& Item : Items(*Table->Json, TEXT("references")))
		{
			const auto& Reference = *Item->AsObject();
			const auto Columns = Strings(Reference, TEXT("columns")), Target = Strings(Reference, TEXT("target"));
			if (Str(Reference, TEXT("table")) != To || bSingle != (Columns.Num() == 1) || Columns.Num() != Target.Num()) continue;
			for (int32 I = 0; I < Columns.Num(); ++I) Result.Emplace(Columns[I], Target[I]);
			break;
		}
		return Result;
	};
	for (const bool bSingle : {true, false})
	{
		auto Result = Find(Left, Right, bSingle);
		if (!Result.IsEmpty()) return Result;
		Result = Find(Right, Left, bSingle);
		for (auto& Pair : Result) Swap(Pair.Key, Pair.Value);
		if (!Result.IsEmpty()) return Result;
	}
	return {};
}

void FOpenQuery::WriteJoin(int32 Index, const FQueryJoin& Join)
{
	const auto Spec = Json({{TEXT("table"), Join.Table}, {TEXT("kind"), Join.bLeft ? TEXT("LEFT") : TEXT("INNER")}, {TEXT("pairs"), PairCells(Join.Pairs)}});
	if (Index == 0) { Design->SetObjectField(TEXT("join"), Spec); return; }
	Spec->SetStringField(TEXT("side"), Join.Side);
	if (!IsBase(Join.From)) Spec->SetStringField(TEXT("from"), Join.From);
	FCells More = Items(*Design, TEXT("joins"));
	if (More.IsValidIndex(Index - 1)) More[Index - 1] = MakeShared<FJsonValueObject>(Spec);
	else More.Add(MakeShared<FJsonValueObject>(Spec));
	Design->SetArrayField(TEXT("joins"), More);
}

/** Takes a join away, and every join that starts from it. The next one takes the place of the first. */
void FOpenQuery::DropJoin(const FString& Side, bool bKeep)
{
	TSet<FString> Gone = {Side};
	TArray<FQueryJoin> Rest = Joins();
	for (const auto& Join : Rest) if (Gone.Contains(Join.From)) Gone.Add(Join.Side);
	Remove([&Gone](const FJsonObject& Spec) { return Gone.Contains(SideIn(Spec)); });
	Rest.RemoveAll([&](const FQueryJoin& Join) { return Gone.Contains(Join.Side) && !(bKeep && Join.Side == Side); });
	Design->RemoveField(TEXT("join"));
	Design->RemoveField(TEXT("joins"));
	if (Rest.IsEmpty()) return;
	if (const FString First = Rest[0].Side; First != TEXT("right"))
	{
		Rest[0].Side = TEXT("right");
		for (auto& Join : Rest) if (Join.From == First) Join.From = TEXT("right");
		for (const TCHAR* List : {TEXT("columns"), TEXT("filters")})
			for (const auto& Item : Items(*Design, List))
				if (SideIn(*Item->AsObject()) == First) Item->AsObject()->SetStringField(TEXT("side"), TEXT("right"));
	}
	for (int32 I = 0; I < Rest.Num(); ++I) WriteJoin(I, Rest[I]);
}

void FOpenQuery::SetJoin(int32 Index, const FString& Table)
{
	const auto Old = Joins();
	const bool bNew = !Old.IsValidIndex(Index);
	if (Table.IsEmpty())
	{
		if (!bNew) DropJoin(Old[Index].Side, false);
		return;
	}
	if (!bNew) DropJoin(Old[Index].Side, true);
	FQueryJoin Join;
	Join.Table = Table;
	Join.bLeft = bNew || Old[Index].bLeft;
	TArray<FString> Used = Sides();
	if (!bNew) Join.Side = Old[Index].Side;
	else if (Index == 0) Join.Side = TEXT("right");
	else for (TCHAR Letter = 'c'; Letter <= 'z' && Join.Side.IsEmpty(); ++Letter) if (!Used.Contains(FString::Chr(Letter))) Join.Side = FString::Chr(Letter);
	// The first table before it that has a relationship with it, else the first column of both keys.
	Used.SetNum(FMath::Min(Used.Num(), Index + 1));
	Join.From = TEXT("left");
	for (const FString& Side : Used)
	{
		Join.Pairs = Link(TableOf(Side), Table);
		if (!Join.Pairs.IsEmpty()) { Join.From = Side; break; }
	}
	if (Join.Pairs.IsEmpty())
	{
		const auto First = [this](const FString& Name) { const auto* Info = Origin.Project().Table(Name); return !Info || Info->Columns.IsEmpty() ? FString() : Info->Keys.IsEmpty() ? Info->Columns[0].Name : Info->Keys[0]; };
		Join.Pairs.Emplace(First(TableOf({})), First(Table));
	}
	WriteJoin(Index, Join);
}

FString FOpenQuery::NextJoin() const
{
	TArray<FString> Used;
	for (const FString& Side : Sides()) Used.Add(TableOf(Side));
	FString Any;
	for (const auto& Table : Origin.Project().Tables)
	{
		if (Used.Contains(Table.Name)) continue;
		if (Any.IsEmpty()) Any = Table.Name;
		for (const FString& Name : Used) if (!Link(Name, Table.Name).IsEmpty()) return Table.Name;
	}
	return Any.IsEmpty() ? TableOf({}) : Any;
}

// Pins

FString FOpenQuery::NewPin(const FString& Prefix, const FCells& Others) const
{
	int32 Highest = 0;
	const auto Look = [&](const FString& Used) { if (Used.StartsWith(Prefix, ESearchCase::CaseSensitive)) Highest = FMath::Max(Highest, FCString::Atoi(*Used.Mid(Prefix.Len()))); };
	for (const auto& Item : Others) Look(Str(*Item->AsObject(), TEXT("id")));
	for (const auto& One : {Design, OldDesign})
	{
		if (!One) continue;
		for (const TCHAR* List : {TEXT("columns"), TEXT("filters")})
			for (const auto& Item : Items(*One, List)) Look(Str(*Item->AsObject(), TEXT("id")));
		for (const FString& Used : Strings(*One, TEXT("retired"))) Look(Used);
	}
	return FString::Printf(TEXT("%s%02d"), *Prefix, Highest + 1);
}

TSharedRef<FJsonObject> FOpenQuery::NewOutput(const FString& PinId, const FString& Side, const FColumnInfo& Column, const FString& Alias, bool bLength) const
{
	const auto Result = Json({{TEXT("id"), PinId}, {TEXT("column"), Column.Name}, {TEXT("alias"), Alias}});
	if (!IsBase(Side)) Result->SetStringField(TEXT("side"), Side);
	if (bLength) Result->SetBoolField(TEXT("length"), true);
	else if (Column.Type == TEXT("BOOLEAN")) Result->SetStringField(TEXT("type"), TEXT("bool"));
	else if (Column.Type == TEXT("JSON")) Result->SetStringField(TEXT("pin"), TEXT("json"));
	return Result;
}

TSharedPtr<FJsonObject> FOpenQuery::Output(const FString& PinId) const
{
	if (!IsVisual() && !Contract) return nullptr;
	for (const auto& Item : Items(Edited(), TEXT("columns")))
		if (Str(*Item->AsObject(), TEXT("id")) == PinId) return Item->AsObject();
	return nullptr;
}

bool FOpenQuery::WasSaved(const FString& PinId) const
{
	if (OldDesign)
		for (const TCHAR* List : {TEXT("columns"), TEXT("filters")})
			for (const auto& Item : Items(*OldDesign, List)) if (Str(*Item->AsObject(), TEXT("id")) == PinId) return true;
	return false;
}

bool FOpenQuery::ShowOutput(const FString& PinId, bool bShow)
{
	const auto Spec = Output(PinId);
	if (!Spec || !IsVisual()) return false;
	if (bShow) { Spec->RemoveField(TEXT("hidden")); return true; }
	int32 Visible = 0;
	for (const auto& Item : Items(*Design, TEXT("columns"))) Visible += !Flag(*Item->AsObject(), TEXT("hidden"));
	if (Visible < 2) return false;
	if (!WasSaved(PinId)) { Remove([&PinId](const FJsonObject& Other) { return Str(Other, TEXT("id")) == PinId; }); return true; }
	Spec->SetBoolField(TEXT("hidden"), true);
	FCells Order = Items(*Design, TEXT("order"));
	Order.RemoveAll([&PinId](const TSharedPtr<FJsonValue>& Sort) { return Str(*Sort->AsObject(), TEXT("id")) == PinId; });
	Design->SetArrayField(TEXT("order"), Order);
	return true;
}

void FOpenQuery::Remove(TFunctionRef<bool(const FJsonObject&)> Gone)
{
	if (!IsVisual()) return;
	TSet<FString> Lost, Retired(Strings(*Design, TEXT("retired")));
	bool bVisible = false;
	for (const TCHAR* List : {TEXT("columns"), TEXT("filters")})
	{
		FCells Kept;
		for (const auto& Item : Items(*Design, List))
		{
			const auto& Spec = *Item->AsObject();
			const FString PinId = Str(Spec, TEXT("id"));
			if (!Gone(Spec)) { Kept.Add(Item); bVisible |= Spec.HasField(TEXT("alias")) && !Flag(Spec, TEXT("hidden")); continue; }
			Lost.Add(PinId);
			if (WasSaved(PinId)) Retired.Add(PinId);
		}
		Design->SetArrayField(List, Kept);
	}
	FCells Order = Items(*Design, TEXT("order"));
	Order.RemoveAll([&Lost](const TSharedPtr<FJsonValue>& Sort) { return Lost.Contains(Str(*Sort->AsObject(), TEXT("id"))); });
	Design->SetArrayField(TEXT("order"), Order);
	if (!Retired.IsEmpty())
	{
		TArray<FString> Sorted = Retired.Array();
		Sorted.Sort(ByPoint);
		Design->SetField(TEXT("retired"), FEntry(TEXT("retired"), Sorted).Value);
	}
	const auto* Base = Origin.Project().Table(TableOf({}));
	const bool bOutputs = !Lost.IsEmpty() && !bVisible;
	if (!bOutputs || !Base || Base->Columns.IsEmpty()) return;
	// A query returns something. The first column stands in until the user chooses.
	FCells Columns = Items(*Design, TEXT("columns"));
	TArray<FString> Taken;
	for (const auto& Item : Columns) Taken.Add(Str(*Item->AsObject(), TEXT("alias")));
	Columns.Add(MakeShared<FJsonValueObject>(NewOutput(NewPin(TEXT("out_")), {}, Base->Columns[0], FreeName(Base->Columns[0].Name, Taken))));
	Design->SetArrayField(TEXT("columns"), Columns);
}

bool FOpenQuery::UseFixture(FString& Error)
{
	const auto Fixture = MakeShared<FJsonObject>();
	for (const auto& Input : Inputs)
	{
		const auto Cell = Owner.Bound(*Input, Error);
		if (!Cell) return false;
		Fixture->SetObjectField(Str(*Input, TEXT("name")), Cell);
	}
	const auto Old = Member(Edited(), TEXT("budget"));
	const auto Budget = Old ? Copy(*Old) : Json({{TEXT("class"), TEXT("frame")}});
	Budget->SetArrayField(TEXT("fixtures"), {MakeShared<FJsonValueObject>(Fixture)});
	if (const int32 Rows = Int(*Budget, TEXT("max_rows")); Rows < 1 || Rows > 100) Budget->SetNumberField(TEXT("max_rows"), 100);
	Edited().SetObjectField(TEXT("budget"), Budget);
	return true;
}

// The tool

TSharedRef<FJsonObject> FOpenQuery::Request() const
{
	const auto Result = MakeShared<FJsonObject>();
	if (IsVisual()) Result->SetObjectField(TEXT("design"), Copy(*Design));
	else
	{
		Result->SetStringField(TEXT("sql"), Sql);
		if (Contract) Result->SetObjectField(TEXT("contract"), Copy(*Contract));
	}
	const auto Values = MakeShared<FJsonObject>();
	for (const auto& Item : Owner.Values)
	{
		if (Item.Value) Values->SetStringField(Item.Key, Item.Value.GetValue());
		else Values->SetField(Item.Key, MakeShared<FJsonValueNull>());
	}
	Result->SetObjectField(TEXT("values"), Values);
	return Result;
}

FString FOpenQuery::Signature() const
{
	FString Result = Origin.Project().Revision + TEXT("|") + Sql;
	for (const auto& Input : Inputs) Result += TEXT("|") + Str(*Input, TEXT("name")) + TEXT("=") + Owner.Value(*Input).Get(TEXT("\x1"));
	return Result;
}

void FOpenQuery::Adopt(const FJsonObject& Reply)
{
	Inputs.Reset();
	for (const auto& Item : Items(Reply, TEXT("inputs"))) Inputs.Add(Item->AsObject());
	Problem = Str(Reply, TEXT("problem"));
	if (!IsVisual()) return;
	Sql = Str(Reply, TEXT("sql"));
	Contract = Member(Reply, TEXT("contract"));
}

void FOpenQuery::Changed(double Delay)
{
	bChecking = true;
	Origin.Later(TEXT("check ") + Id, TEXT("query_cost"), Request(), [Weak = TWeakPtr<FOpenQuery>(AsShared())](const TSharedPtr<FJsonObject>& Reply, const FString& Error)
	{
		const auto Query = Weak.Pin();
		if (!Query) return;
		Query->bChecking = false;
		Query->Cost = Reply ? Reply : Json({{TEXT("error"), Error}}).ToSharedPtr();
		if (Reply) Query->Adopt(*Reply);
		else Query->Problem = Error;
		Query->Owner.OnChanged.Broadcast(*Query);
	}, Delay);
}

bool FOpenQuery::Load()
{
	const auto Reply = Origin.Call(TEXT("file_read"), Json({{TEXT("paths"), TArray<FString>{Path(TEXT(".sql")), Path(TEXT(".contract.json"))}}}));
	const auto Files = Reply ? Member(*Reply, TEXT("files")) : nullptr;
	const auto Fresh = Files ? ParseText(Files->GetStringField(Path(TEXT(".contract.json")))) : nullptr;
	if (!Fresh) return false;
	OldSql = Sql = Files->GetStringField(Path(TEXT(".sql")));
	OldContract = Files->GetStringField(Path(TEXT(".contract.json")));
	Contract = Fresh;
	OldDesign = Full(Member(*Contract, TEXT("visual")));
	Design = OldDesign ? Copy(*OldDesign).ToSharedPtr() : nullptr;
	Problem.Reset();
	Notice.Reset();
	Changed();
	return true;
}

void FOpenQuery::Drop()
{
	if (IsSaved() && Load()) Owner.OnChanged.Broadcast(*this);
}

bool FOpenQuery::Save()
{
	if (!Notice.IsEmpty()) { W.Fail(TEXT("The schema changed and this query was repaired. Check it and accept it first.")); return false; }
	const auto Data = Request();
	Data->SetStringField(TEXT("id"), Id);
	Data->SetStringField(TEXT("kind"), bCommand ? TEXT("command") : TEXT("query"));
	if (IsSaved()) Data->SetObjectField(TEXT("opened"), Json({{TEXT("sql"), OldSql}, {TEXT("contract"), OldContract}}));
	else Data->SetBoolField(TEXT("new"), true);
	if (!Origin.Call(TEXT("query_save"), Data) || !Load()) return false;
	Owner.OnChanged.Broadcast(*this);
	return true;
}

bool FOpenQuery::SaveAs(const FString& NewId, bool bAsCommand)
{
	const TSharedPtr<FOpenQuery> Made = MakeShareable(new FOpenQuery(Owner));
	Made->Id = NewId;
	Made->bCommand = bAsCommand;
	Made->Notice = Notice;
	Made->Sql = Sql;
	if (IsVisual())
	{
		Made->Design = Copy(*Design);
		Made->Design->SetStringField(TEXT("id"), NewId);
		Made->Design->RemoveField(TEXT("retired")); // Nothing of the first query is reserved in the copy.
	}
	else if (Contract)
	{
		Made->Contract = Copy(*Contract);
		Made->Contract->SetStringField(TEXT("id"), NewId);
	}
	if (!Made->Save()) return false;
	const TSharedRef<FOpenQuery> Self = AsShared();
	if (!IsScratch()) Owner.Forget(Id);
	Owner.Buffers.Add(NewId, Made);
	Origin.Query() = NewId;
	return true;
}

bool FOpenQuery::Delete()
{
	FCells Files;
	for (const auto& File : {TPair<FString, FString>(Path(TEXT(".sql")), OldSql), TPair<FString, FString>(Path(TEXT(".contract.json")), OldContract)})
	{
		const auto Item = Json({{TEXT("path"), File.Key}, {TEXT("expected"), File.Value}});
		Item->SetField(TEXT("text"), MakeShared<FJsonValueNull>());
		Files.Add(MakeShared<FJsonValueObject>(Item));
	}
	if (!Origin.Call(TEXT("file_save"), Json({{TEXT("files"), Files}}))) return false;
	const TSharedRef<FOpenQuery> Self = AsShared();
	Owner.Forget(Id);
	return true;
}

void FOpenQuery::Repair()
{
	if (!Design) return;
	const auto Gone = [this](const FJsonObject& Spec) { return !Source(Spec).Column; };
	const FString Before = Compact(Design);
	if (!Origin.Project().Table(TableOf({}))) return; // The caller starts another one.
	for (int32 I = Joins().Num() - 1; I >= 0; --I)
	{
		const auto All = Joins();
		if (!All.IsValidIndex(I)) continue;
		const auto& Join = All[I];
		bool bWhole = Origin.Project().Table(Join.Table) != nullptr;
		if (!bWhole) { DropJoin(Join.Side, false); continue; }
		for (const auto& Pair : Join.Pairs) bWhole &= Source(Join.From, Pair.Key).Column && Source(Join.Side, Pair.Value).Column;
		if (!bWhole) SetJoin(I, Join.Table);
	}
	bool bGone = false;
	for (const TCHAR* List : {TEXT("columns"), TEXT("filters")})
		for (const auto& Item : Items(*Design, List)) bGone |= Gone(*Item->AsObject());
	if (bGone) Remove(Gone);
	if (Before != Compact(Design)) Notice = TEXT("Schema changed. A renamed or removed column took its output, filter and sort with it. Check the query before saving.");
}

// The open queries

void FOpenQueries::Reset()
{
	Buffers.Reset();
	Values.Reset();
	Revision.Reset();
}

void FOpenQueries::Forget(const FString& Id)
{
	Origin->Drop(TEXT("check ") + Id);
	Buffers.Remove(Id);
}

TArray<FString> FOpenQueries::Pending() const
{
	TArray<FString> Result;
	for (const auto& Item : Buffers) if (Item.Value->IsSaved() && Item.Value->IsPending()) Result.Add(Item.Key);
	return Result;
}

void FOpenQueries::Follow()
{
	if (Revision == Origin->Project().Revision) return;
	Revision = Origin->Project().Revision;
	TArray<FString> Ids;
	Buffers.GetKeys(Ids);
	for (const FString& Id : Ids)
	{
		const TSharedPtr<FOpenQuery> Query = Buffers[Id];
		const bool bTable = !Query->Design || Origin->Project().Table(Query->TableOf({}));
		if (!bTable || (Query->IsSaved() && (!Origin->Project().Query(Id) || !Query->IsPending()))) { Forget(Id); continue; }
		Query->Repair();
		Query->Changed(); // The rows behind its inputs can be others now.
	}
}

TSharedPtr<FOpenQuery> FOpenQueries::Open() { return Open(Origin->Query()); }

TSharedPtr<FOpenQuery> FOpenQueries::Open(const FString& Id)
{
	Follow();
	if (const auto* Known = Buffers.Find(Id)) return *Known;
	const auto* Info = Origin->Project().Query(Id);
	if (!Info) return nullptr;
	const TSharedPtr<FOpenQuery> Query = MakeShareable(new FOpenQuery(*this));
	Query->Id = Id;
	Query->bCommand = Info->bCommand;
	return Query->Load() ? Buffers.Add(Id, Query) : nullptr;
}

TSharedPtr<FOpenQuery> FOpenQueries::Add(const FString& Id, const TSharedPtr<FJsonObject>& Design, const FString& Sql)
{
	Follow();
	const TSharedPtr<FOpenQuery> Query = MakeShareable(new FOpenQuery(*this));
	Query->Id = Id;
	Query->Design = Full(Design);
	Query->Sql = Sql;
	Buffers.Add(Id, Query);
	Origin->Query() = Id;
	Query->Changed();
	return Query;
}

TSharedPtr<FOpenQuery> FOpenQueries::Select(const FString& Table)
{
	const auto* Info = Origin->Project().Table(Table);
	if (!Info) return nullptr;
	FString Id = TEXT("select_") + Table;
	const auto* Saved = Origin->Project().Query(Id);
	if (Has(Id) || (Saved && Saved->bVisual)) { Origin->Query() = Id; return Open(Id); }
	TArray<FString> Taken;
	for (const auto& Item : Origin->Project().Queries) Taken.Add(Item.Id);
	Id = FreeName(Id, Taken);
	const TSharedRef<FOpenQuery> Blank = MakeShareable(new FOpenQuery(*this));
	FCells Columns, Order;
	for (int32 I = 0; I < FMath::Min(Info->Columns.Num(), 128); ++I)
		Columns.Add(MakeShared<FJsonValueObject>(Blank->NewOutput(FString::Printf(TEXT("out_%02d"), I + 1), {}, Info->Columns[I], Info->Columns[I].Name)));
	for (const FString& Key : Info->Keys)
		if (const int32 At = Info->Columns.IndexOfByPredicate([&Key](const FColumnInfo& Column) { return Column.Name == Key; }); Columns.IsValidIndex(At))
			Order.Add(MakeShared<FJsonValueObject>(Json({{TEXT("id"), Str(*Columns[At]->AsObject(), TEXT("id"))}, {TEXT("direction"), TEXT("ASC")}})));
	return Add(Id, Json({{TEXT("id"), Id}, {TEXT("table"), Table}, {TEXT("columns"), Columns}, {TEXT("filters"), FCells()}, {TEXT("order"), Order}}));
}

// Parameters

TOptional<FString> FOpenQueries::Value(const FJsonObject& Input) const
{
	if (const auto* Known = Values.Find(Str(Input, TEXT("name")))) return *Known;
	const auto Default = Input.TryGetField(TEXT("value"));
	return !Default || Default->IsNull() ? TOptional<FString>() : Plain(*Default);
}

TSharedPtr<FJsonObject> FOpenQueries::Bound(const FJsonObject& Input, FString& Error) const
{
	const auto Given = Value(Input);
	const FString Name = TEXT(":") + Str(Input, TEXT("name"));
	if (Given) return CellOf(Str(Input, TEXT("type")), Given.GetValue(), Name, Error);
	if (Flag(Input, TEXT("optional"))) return Cell(TEXT("null"), FString());
	Error = Name + TEXT(" cannot be NULL.");
	return nullptr;
}

TSharedPtr<FJsonObject> FOpenQueries::CellOf(const FString& Kind, const FString& Text, const FString& Name, FString& Error)
{
	const auto Refuse = [&](const TCHAR* What) { Error = FString::Printf(TEXT("Enter a valid %s for %s."), What, *Name); return nullptr; };
	if (Kind == TEXT("text")) return Cell(TEXT("text"), Text);
	FString Number = Text.TrimStartAndEnd();
	if (Kind == TEXT("bytes"))
	{
		bool bHex = Number.Len() % 2 == 0;
		for (const TCHAR Letter : Number) bHex &= FChar::IsHexDigit(Letter);
		if (bHex) return Cell(TEXT("blob"), Number.ToLower());
		return Refuse(TEXT("Bytes"));
	}
	Number.RemoveFromStart(TEXT("+"));
	if (Kind == TEXT("double"))
	{
		if (FDefaultValueHelper::IsStringValidFloat(Number) || FDefaultValueHelper::IsStringValidInteger(Number)) return Cell(TEXT("real"), Number);
		return Refuse(TEXT("Double"));
	}
	int64 Whole = 0;
	const bool bWhole = LexTryParseString(Whole, *Number) && LexToString(Whole) == Number;
	const bool bBool = Kind == TEXT("bool"), bSmall = Kind == TEXT("int32");
	if (bWhole && (!bBool || Whole == 0 || Whole == 1) && (!bSmall || (Whole >= MIN_int32 && Whole <= MAX_int32))) return Cell(TEXT("integer"), Number);
	return Refuse(bBool ? TEXT("Boolean") : bSmall ? TEXT("Int32") : TEXT("Int64"));
}

FWidget FOpenQueries::Control(const FJsonObject& Input) const
{
	const FString Name = Str(Input, TEXT("name")), Id = TEXT("param:") + Name;
	const auto Now = Value(Input);
	FInput Options;
	Options.Label = Name;
	Options.bDisabled = !Now;
	const auto& List = Items(Input, TEXT("choices"));
	if (List.IsEmpty()) return Window::Input(Id, Now.Get({}), Options);
	TArray<FOption> Entries;
	for (const auto& Item : List) Entries.Add({Item->AsArray()[0]->AsString(), Item->AsArray()[1]->AsString()});
	return Window::Select(Id, Entries, Now.Get({}), Options);
}

bool FOpenQueries::Take(const FString& ControlId, const FString& Text)
{
	FString Name = ControlId;
	if (!Name.RemoveFromStart(TEXT("param:"))) return false;
	Values.Add(Name, Text);
	return true;
}
}
