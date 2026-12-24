// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenSchemaDesigner.h"

#include "Rendering/DrawElements.h"
#include "Widgets/Layout/SBox.h"
#include "Window/ESQLPolicyRule.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window
{
namespace
{
	const TCHAR* FieldTypes[] = {TEXT("TEXT"), TEXT("INTEGER"), TEXT("REAL"), TEXT("BOOLEAN"), TEXT("JSON"), TEXT("BLOB")};

	/** The type of a cell in a column. */
	const TCHAR* CellType(const FString& Type)
	{
		if (Type == TEXT("INTEGER") || Type == TEXT("BOOLEAN")) return TEXT("integer");
		return Type == TEXT("REAL") ? TEXT("real") : Type == TEXT("BLOB") ? TEXT("blob") : TEXT("text");
	}

	bool IsNumber(const FString& Type) { return Type == TEXT("INTEGER") || Type == TEXT("REAL"); }

	/** A line is a choice. The empty text, and one that a line cannot hold, stands there as a JSON text. */
	FString ChoiceLine(const FString& Choice)
	{
		int32 At;
		return Choice.IsEmpty() || Choice[0] == '"' || Choice.FindChar('\n', At) || Choice.FindChar('\r', At) ? Quote(Choice) : Choice;
	}

	TArray<FString> ChoicesOf(const FString& Text)
	{
		TArray<FString> Result;
		Text.ParseIntoArrayLines(Result);
		for (FString& Line : Result)
		{
			if (Line[0] != '"') continue;
			FCells Read;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("[") + Line + TEXT("]")), Read) && Read.Num() == 1 && Read[0]->Type == EJson::String) Line = Read[0]->AsString();
		}
		return Result;
	}

	FCells Texts(const TArray<FString>& List)
	{
		FCells Result;
		for (const FString& Item : List) Result.Add(MakeShared<FJsonValueString>(Item));
		return Result;
	}

	/** One column of the table in the dialog. It is blue while it is the current one, without a redraw that would take the mouse away. */
	class SFieldRow final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SFieldRow) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FWidget& Content, bool bInEven, TFunction<bool()> InCurrent)
		{
			bEven = bInEven;
			Current = MoveTemp(InCurrent);
			ChildSlot[Content];
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Widget, bool bEnabled) const override
		{
			const FVector2f Size = Geometry.GetLocalSize();
			const bool bCurrent = Current();
			if (bCurrent || bEven) Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(), Style::Box(bCurrent ? TEXT("#194871") : TEXT("#ffffff04")));
			if (bCurrent) Style::Paint(Out, Layer++, Geometry.ToPaintGeometry(FVector2f(3, Size.Y), FSlateLayoutTransform()), Style::Box(TEXT("#48a6ff")));
			return SCompoundWidget::OnPaint(Args, Geometry, Cull, Out, Layer, Widget, bEnabled);
		}

	private:
		TFunction<bool()> Current;
		bool bEven = false;
	};

	/** The widths of the browser's table: number, name, type, key, required, unique, index, actions. */
	constexpr float Shares[] = {70, 277, 139, 50, 87, 74, 64, 163};

	FWidget Cells(const TArray<FWidget>& Items, float Height, const TCHAR* Under, bool bHead = false)
	{
		FFlex Shape;
		Shape.Gap = 0;
		Shape.Align = EAlign::Stretch;
		FItems Result;
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			FFlex Cell;
			Cell.Justify = EJustify::Center;
			Cell.Pad = FMargin(I == 7 ? 4 : 9, 0);
			Cell.Min = FVector2f(0, Height);
			const bool bWide = !bHead && (I == 1 || I == 2); // The name and the type fill their cells.
			FFlex Edge;
			Edge.Gap = 0;
			Edge.Align = EAlign::Stretch;
			FFlex Side;
			Side.Min = Side.Max = FVector2f(1, 0);
			Side.Max.Y = 1e6f;
			Side.Back = Style::Box(TEXT("#ffffff0d"));
			Result.Add(Grow(Flex({Grow(Flex({bWide ? Grow(Items[I]) : FItem(Items[I])}, Cell)), I == 7 ? None() : Flex({}, Side)}, Edge), Shares[I]));
		}
		FFlex Outer;
		Outer.bColumn = true;
		Outer.Align = EAlign::Stretch;
		Outer.Gap = 0;
		FFlex Bottom;
		Bottom.Min = FVector2f(0, 1);
		Bottom.Back = Style::Box(Under);
		return Flex({Flex(Result, Shape), Flex({}, Bottom)}, Outer);
	}

	FWidget Inked(const TCHAR* Color, const FWidget& Content)
	{
		FFlex Shape;
		Shape.Gap = 0;
		Shape.Ink = Style::Color(Color);
		return Flex({Content}, Shape);
	}
}

TArray<FTableLink> TableLinks(const FTableInfo& Table)
{
	TArray<FTableLink> Result;
	if (Table.Json)
		for (const auto& Item : Items(*Table.Json, TEXT("references")))
			Result.Add({Table.Name, Str(*Item->AsObject(), TEXT("table")), Strings(*Item->AsObject(), TEXT("columns")), Strings(*Item->AsObject(), TEXT("target"))});
	return Result;
}

FString FTableDesigner::Title() const
{
	return !Source.IsEmpty() ? TEXT("Edit table · ") + Source : !Copy.IsEmpty() ? TEXT("Duplicate table") : TEXT("Create table");
}

FTableDesigner::FField& FTableDesigner::Add(const FString& NewName)
{
	auto& Item = Fields.AddDefaulted_GetRef();
	Item.Id = NextId++;
	Item.Name = NewName;
	return Item;
}

void FTableDesigner::Open(const FString& Table, EMode Mode, const FString& Focus)
{
	const auto* Info = W.Project.Table(Table);
	if (Mode != EMode::New)
	{
		if (!Info) return;
		if (const FString Locked = Info->DesignLock(); !Locked.IsEmpty() && Mode != EMode::Copy) { W.Tell(Locked); return; }
	}
	Work(W, TEXT("Opening the table"), [this, Table, Mode, Focus] { Load(Table, Mode, Focus); });
}

void FTableDesigner::Load(const FString& Table, EMode Mode, const FString& Focus)
{
	const auto* Info = W.Project.Table(Table);
	const auto Reply = W.Call(TEXT("schema_info"), Json({{TEXT("table"), Mode == EMode::New ? FString() : Table}, {TEXT("uses"), Mode != EMode::New && Mode != EMode::Copy}}));
	if (!Reply) return;
	Source = Mode == EMode::New || Mode == EMode::Copy ? FString() : Table;
	Copy = Mode == EMode::Copy ? Table : FString();
	Name = Source;
	if (!Copy.IsEmpty())
	{
		Name = Table + TEXT("_copy");
		for (int32 I = 2; W.Project.Table(Name); ++I) Name = FString::Printf(TEXT("%s_copy%d"), *Table, I);
	}
	bCatalog = Info && Mode != EMode::New && !Info->bWorld;
	bRows = bDirty = false;
	Shown = EShown::Nothing;
	Fields.Reset();
	Links.Reset();
	Keys.Reset();
	Uses.Reset();
	NextId = 1;
	Design = Member(*Reply, TEXT("design"));
	const auto Parts = Strings(*Design, TEXT("keys"));
	for (const auto& Item : Items(*Design, TEXT("columns")))
	{
		const auto Raw = Item->AsObject();
		auto& New = Add(Str(*Raw, TEXT("name")));
		const auto* Known = Info->Column(New.Name);
		New.Origin = New.Name;
		New.Raw = Raw;
		New.Type = Str(*Raw, TEXT("type"));
		if (New.Type == TEXT("INT")) New.Type = TEXT("INTEGER");
		if (New.Type == TEXT("TEXT") && (Flag(*Raw, TEXT("json")) || (Known && Known->Type == TEXT("JSON")))) New.Type = TEXT("JSON");
		New.RawType = New.Type;
		New.Part = Parts.IndexOfByKey(New.Name) + 1;
		New.bKey = New.Part > 0;
		New.bRequired = New.bKey || Flag(*Raw, TEXT("not_null"));
		New.bUnique = Flag(*Raw, TEXT("unique"));
		New.bIndexed = Flag(*Raw, TEXT("indexed"));
		if (const auto Default = Member(*Raw, TEXT("default")); Default && Str(*Default, TEXT("type")) == CellType(New.Type)) New.Default = Str(*Default, TEXT("value"));
		New.Min = Str(*Raw, TEXT("min"));
		New.Max = Str(*Raw, TEXT("max"));
		for (const FString& Choice : Strings(*Raw, TEXT("choices"))) New.Choices += (New.Choices.IsEmpty() ? TEXT("") : TEXT("\n")) + ChoiceLine(Choice);
	}
	const auto Read = [this](const FJsonObject& Item, int32 At)
	{
		FKeyLink Link;
		Link.At = At;
		Link.Table = Str(Item, TEXT("table"));
		Link.Target = Strings(Item, TEXT("target"));
		return Link;
	};
	int32 At = 0;
	for (const auto& Item : Items(*Design, TEXT("references")))
	{
		FKeyLink Link = Read(*Item->AsObject(), At++);
		for (const FString& Column : Strings(*Item->AsObject(), TEXT("columns")))
			if (const auto* Own = Fields.FindByPredicate([&Column](const FField& Other) { return Other.Origin == Column; })) Link.Columns.Add(Own->Id);
		auto* Only = Link.Columns.Num() == 1 ? Field(Link.Columns[0]) : nullptr;
		if (Only && Only->Ref.IsEmpty()) { Only->Ref = Link.Table + TEXT(".") + Link.Target[0]; Only->RefAt = Link.At; }
		else Links.Add(Link);
	}
	for (const auto& Item : Items(*Reply, TEXT("parents")))
		if (FKeyLink Link = Read(*Item->AsObject(), MAX_int32); Link.Target.Num() > 1) Keys.Add(Link);
	if (const auto Known = Member(*Reply, TEXT("uses")))
		for (const auto& Item : Known->Values) Uses.Add(FString(Item.Key), Strings(*Known, *FString(Item.Key)));
	if (Mode == EMode::New)
	{
		auto& Id = Add(TEXT("id"));
		Id.bKey = Id.bRequired = true;
	}
	Current = FMath::Max(0, Fields.IndexOfByPredicate([&Focus](const FField& Item) { return Item.Name == Focus; }));
	if (Mode == EMode::AddColumn) { Add(); Current = Fields.Num() - 1; }
	Show(Mode == EMode::AddColumn ? FString::Printf(TEXT("spec:name:%d"), Current) : Mode == EMode::Edit ? FString() : FString(TEXT("#tableName")));
}

void FTableDesigner::Changed()
{
	bDirty = true;
	const bool bShown = Shown != EShown::Nothing;
	Shown = EShown::Nothing;
	Reviewed.Reset();
	if (bShown) W.RedrawPart(TEXT("spec result"));
	W.Fail(FString());
}

/** The key columns in the order of the key. Columns without a place of their own follow in the order of the table. */
TArray<int32> FTableDesigner::KeyOrder() const
{
	TArray<const FField*> Parts;
	for (const FField& Item : Fields) if (Item.bKey) Parts.Add(&Item);
	Algo::StableSortBy(Parts, [](const FField* Item) { return Item->Part ? Item->Part : MAX_int32; });
	TArray<int32> Result;
	for (const FField* Item : Parts) Result.Add(Item->Id);
	return Result;
}

/** Files and references that need this column. They follow a new name, but nobody can remove the column under them. */
TArray<FString> FTableDesigner::UsersOf(const FField& Item) const
{
	TArray<FString> Result;
	if (Source.IsEmpty() || Item.Origin.IsEmpty()) return Result;
	for (const FTableInfo& Table : W.Project.Tables)
		for (const FTableLink& Link : TableLinks(Table))
			if (Link.Parent == Source && Table.Name != Source && Link.Target.Contains(Item.Origin)) Result.Add(Table.Name + TEXT(".") + FTableLink::Names(Link.Columns));
	Result.Append(Uses.FindRef(Item.Origin));
	return Result;
}

/** Every column of the project that is a key or unique and has the same type, then the keys with several columns. */
TArray<FOption> FTableDesigner::Targets(const FField& Item) const
{
	TArray<FOption> Result = {{FString(), TEXT("None")}};
	bool bListed = Item.Ref.IsEmpty();
	for (const FTableInfo& Table : W.Project.Tables)
		for (const FColumnInfo& Column : Table.Columns)
		{
			if (Column.Type != Item.Type || !((Column.bKey && Table.Keys.Num() == 1) || Column.bUnique)) continue;
			Result.Add(Table.Name + TEXT(".") + Column.Name);
			bListed |= Result.Last().Value == Item.Ref;
		}
	if (!bListed) Result.Add(Item.Ref);
	for (int32 I = 0; I < Keys.Num(); ++I)
	{
		const auto* Parent = W.Project.Table(Keys[I].Table);
		if (Parent && Keys[I].Target.ContainsByPredicate([&](const FString& Name) { const auto* Part = Parent->Column(Name); return Part && Part->Type == Item.Type; }))
			Result.Add({TEXT("key:") + Keys[I].Table, FString::Printf(TEXT("%s (%s)"), *Keys[I].Table, *FTableLink::Names(Keys[I].Target))});
	}
	return Result;
}

float FTableDesigner::TableHeight() const
{
	// The dialog takes 84 percent of the window. What stands around the table has to fit, so the table gives way.
	const float Height = W.Room().Y;
	float Rest = Height * .84f - 175;
	if (const auto Part = DetailPart.Pin()) Rest -= Part->GetDesiredSize().Y;
	if (const auto Part = ResultPart.Pin(); Part && Shown != EShown::Nothing) Rest -= Part->GetDesiredSize().Y + 13;
	return FMath::Clamp(FMath::FloorToFloat(Rest), 116.f, Height * .41f);
}

void FTableDesigner::Show(const FString& Focus)
{
	FInput NameLook, Role, Box;
	NameLook.Label = TEXT("Table name");
	NameLook.Hint = TEXT("table_name");
	NameLook.MaxLength = 64;
	Role.Label = TEXT("Storage");
	FItems Head = {Grow(Row({Text(TEXT("Table")), Grow(Input(TEXT("#tableName"), Name, NameLook))})),
		Row({Text(TEXT("Storage")), Select(TEXT("#tableRole"), {{TEXT("world"), TEXT("World · server")}, {TEXT("catalog"), TEXT("Catalog · shipped")}}, bCatalog ? TEXT("catalog") : TEXT("world"), Role)})};
	if (!Copy.IsEmpty()) Head.Add(Check(TEXT("#copyData"), TEXT("Copy rows"), bRows));
	FFlex Frame;
	Frame.bColumn = true;
	Frame.Align = EAlign::Stretch;
	Frame.Gap = 0;
	Frame.Pad = FMargin(1);
	Frame.Back = Style::Box(TEXT("#0000"), TEXT("#393e47"), 5);
	TArray<FWidget> Titles;
	for (const TCHAR* Word : {TEXT("#"), TEXT("Column name"), TEXT("Type"), TEXT("Key"), TEXT("Required"), TEXT("Unique"), TEXT("Index"), TEXT("Actions")}) Titles.Add(Inked(TEXT("#b7c1ce"), Text(Word, TEXT("h4"))));
	FFlex Top;
	Top.bColumn = true;
	Top.Align = EAlign::Stretch;
	Top.Back = Style::Box(Style::Color(TEXT("#2c3036")), FLinearColor::Transparent, FVector4f(4, 4, 0, 0));
	// The scroll bar of the lines takes its room from the titles too.
	const auto Beside = [this]() -> FMargin { return FMargin(0, 0, Fields.Num() * 32 > TableHeight() - 36 ? 10 : 0, 0); };
	const FWidget Details = W.Live(TEXT("spec detail"), [this] { return Detail(); }), Outcome = W.Live(TEXT("spec result"), [this] { return Result(); });
	DetailPart = Details;
	ResultPart = Outcome;
	const FWidget Table = Flex({Flex({SNew(SBox).Padding_Lambda(Beside)[Cells(Titles, 33, TEXT("edge"), true)]}, Top),
		SNew(SBox).MaxDesiredHeight_Lambda([this]() -> FOptionalSize { return TableHeight() - 36; })
			[Scroll(TEXT("spec table"), W.Live(TEXT("spec rows"), [this] { return Rows(); }))]}, Frame);
	// The words of the table, for the step files. Its inputs and buttons are compared as controls.
	const auto Sheet = MakeShared<FSheet>();
	for (const TCHAR* Word : {TEXT("#"), TEXT("Column name"), TEXT("Type"), TEXT("Key"), TEXT("Required"), TEXT("Unique"), TEXT("Index"), TEXT("Actions")}) Sheet->Columns.Add(Word);
	Sheet->Rows = [this] { return Fields.Num(); };
	Sheet->Row = [Num = Sheet->Columns.Num()](int32 Index)
	{
		TArray<FString> Result;
		Result.SetNum(Num);
		Result[0] = LexToString(Index + 1);
		return Result;
	};
	Table->AddMetadata(Sheet);
	W.Modal(Title(), {Bar(Head), Bar({Row({Text(TEXT("Columns"), TEXT("bold")), Tag(LexToString(Fields.Num()))}),
			Row({Btn(TEXT("specClone"), TEXT("Duplicate column"), TEXT("copy")), Btn(TEXT("specAdd"), TEXT("Add column"), TEXT("plus"), TEXT(""))})}),
		Table, Details, Outcome,
		Bar({Row({Btn(TEXT("specDDL"), TEXT("Preview SQL"), TEXT("code")), Btn(TEXT("specCheck"), TEXT("Test changes"), TEXT("valid"), TEXT(""))}),
			Row({Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("specApply"), Source.IsEmpty() ? TEXT("Create table") : TEXT("Apply changes"), TEXT("check"), TEXT("primary"))})})}, TEXT("designer"));
	if (Focus.IsEmpty()) return;
	W.Focus(Focus);
	if (const auto Control = W.Find(Focus); Control && Control->SetCaret)
		Control->SetCaret(FTextSelection(FTextLocation(0, 0), FTextLocation(0, Control->Get().Len())));
}

FWidget FTableDesigner::Rows()
{
	FItems Result;
	for (int32 I = 0; I < Fields.Num(); ++I) Result.Add(Line(I));
	return Col(Result, 0);
}

FWidget FTableDesigner::Line(int32 Index)
{
	const FField& Item = Fields[Index];
	const FString Number = LexToString(Index + 1), Place = LexToString(Index);
	const auto Box = [&](const TCHAR* Key, const TCHAR* Label, bool bOn, bool bLocked = false)
	{
		FInput Look;
		Look.Label = FString(Label) + TEXT(" ") + Number;
		Look.bDisabled = bLocked;
		return Check(FString::Printf(TEXT("spec:%s:%d"), Key, Index), {}, bOn, Look);
	};
	FInput NameLook, TypeLook;
	NameLook.Label = TEXT("Column name ") + Number;
	NameLook.Hint = TEXT("column_name");
	NameLook.Class = TypeLook.Class = TEXT("mono");
	NameLook.MaxLength = 64;
	TypeLook.Label = TEXT("Column type ") + Number;
	TArray<FOption> Types;
	for (const TCHAR* Type : FieldTypes) Types.Add(Type);
	if (!Types.ContainsByPredicate([&Item](const FOption& Type) { return Type.Value == Item.Type; })) Types.Insert(FOption(Item.Type), 0);
	const auto Needed = UsersOf(Item);
	const FString Why = Needed.IsEmpty() ? FString(TEXT("Remove column")) : TEXT("Used by ") + FString::Join(Needed, TEXT(", "));
	const auto Act = [&Place](const TCHAR* Name) { return FString(Name) + TEXT(":") + Place; };
	const int32 Id = Item.Id;
	return SNew(SFieldRow, Cells({Btn(Act(TEXT("specPick")), Number, {}, TEXT("clear"), TEXT("Column settings")),
		Input(TEXT("spec:name:") + Place, Item.Name, NameLook), Select(TEXT("spec:type:") + Place, Types, Item.Type, TypeLook),
		Box(TEXT("pk"), TEXT("Primary key"), Item.bKey), Box(TEXT("required"), TEXT("Required"), Item.bRequired, Item.bKey), Box(TEXT("unique"), TEXT("Unique"), Item.bUnique),
		Box(TEXT("indexed"), TEXT("Index"), Item.bIndexed),
		Row({Btn(Act(TEXT("specPick")), {}, Item.Ref.IsEmpty() ? TEXT("gear") : TEXT("link"), TEXT("clear"), TEXT("Default and reference")),
			Btn(Act(TEXT("specUp")), {}, TEXT("up"), TEXT("clear"), TEXT("Move up"), Index == 0),
			Btn(Act(TEXT("specDown")), {}, TEXT("down"), TEXT("clear"), TEXT("Move down"), Index == Fields.Num() - 1),
			Btn(Act(TEXT("specRemove")), {}, TEXT("trash"), TEXT("clear"), Why, Fields.Num() == 1 || !Needed.IsEmpty())}, 0)}, 31, TEXT("#ffffff08")),
		Index % 2 == 1, [this, Id] { return Fields.IsValidIndex(Current) && Fields[Current].Id == Id; });
}

FWidget FTableDesigner::Detail()
{
	if (!Fields.IsValidIndex(Current)) return None();
	const FField& Item = Fields[Current];
	const FString Hint = Item.Type == TEXT("JSON") ? TEXT("Stored as checked TEXT") : Item.Type == TEXT("BOOLEAN") ? TEXT("Stored as checked INTEGER")
		: Item.Type == TEXT("BLOB") ? TEXT("Enter bytes as hexadecimal") : Item.bKey ? TEXT("Primary keys are required") : TEXT("Default, reference and limits");
	const auto Named = [](const TCHAR* Word, const FWidget& Control) { return Row({Text(Word), Grow(Control)}); };
	FInput Off, Value, Ref, Low, High, List, Order;
	Off.bDisabled = Item.bKey;
	Value.Label = TEXT("Default value");
	Value.Hint = TEXT("Enter value");
	Value.bDisabled = Item.bKey || !Item.Default;
	Ref.Label = TEXT("References");
	const FString Default = Item.Default.Get(FString());
	const FWidget Entry = Item.Type == TEXT("BOOLEAN") ? Select(TEXT("#specDefault"), {{TEXT("0"), TEXT("False")}, {TEXT("1"), TEXT("True")}}, Default, Value) : Input(TEXT("#specDefault"), Default, Value);
	FItems Parts = {Bar({Clip(Text(Item.Name.IsEmpty() ? FString::Printf(TEXT("Column %d"), Current + 1) : Item.Name, TEXT("bold blue"))), Mute(Hint)}),
		Row({Grow(Row({Check(TEXT("#hasDefault"), TEXT("Default"), Item.Default.IsSet(), Off), Grow(Entry)})), Grow(Named(TEXT("References"), Select(TEXT("#specRef"), Targets(Item), Item.Ref, Ref)))})};

	FItems Limits;
	const auto KeyIds = KeyOrder();
	if (Item.bKey && KeyIds.Num() > 1)
	{
		TArray<FOption> Places;
		for (int32 I = 1; I <= KeyIds.Num(); ++I) Places.Add({LexToString(I), FString::Printf(TEXT("%d of %d"), I, KeyIds.Num())});
		Order.Label = TEXT("Key part");
		Limits.Add(Named(TEXT("Key part"), Select(TEXT("#specPart"), Places, LexToString(KeyIds.IndexOfByKey(Item.Id) + 1), Order)));
	}
	if (IsNumber(Item.Type))
	{
		Low.Label = TEXT("Minimum");
		High.Label = TEXT("Maximum");
		Low.Hint = High.Hint = TEXT("No limit");
		Limits.Add(Grow(Named(TEXT("Minimum"), Input(TEXT("#specMin"), Item.Min, Low))));
		Limits.Add(Grow(Named(TEXT("Maximum"), Input(TEXT("#specMax"), Item.Max, High))));
	}
	if (IsNumber(Item.Type) || Item.Type == TEXT("TEXT"))
	{
		List.Label = TEXT("Choices");
		List.Hint = TEXT("Any value, or one choice per line. \"\" is empty");
		Limits.Add(Grow(Named(TEXT("Choices"), TextArea(TEXT("#specChoices"), Item.Choices, 2, List)), 2));
	}
	if (!Limits.IsEmpty()) Parts.Add(Row(Limits));

	for (int32 I = 0; I < Links.Num(); ++I)
	{
		FItems Line = {Text(TEXT("References ") + Links[I].Table)};
		for (int32 J = 0; J < Links[I].Target.Num(); ++J)
		{
			TArray<FOption> Own;
			for (const FField& Other : Fields) Own.Add({LexToString(Other.Id), Other.Name});
			FInput Look;
			Look.Label = Links[I].Table + TEXT(".") + Links[I].Target[J];
			Look.Class = TEXT("mono");
			Line.Append({Mute(Links[I].Target[J]), Grow(Select(FString::Printf(TEXT("#specLink%d_%d"), I, J), Own, Links[I].Columns.IsValidIndex(J) ? LexToString(Links[I].Columns[J]) : FString(), Look))});
		}
		Line.Add(Btn(FString::Printf(TEXT("specUnlink:%d"), I), {}, TEXT("trash"), TEXT("clear"), TEXT("Remove reference")));
		Parts.Add(Row(Line));
	}
	if (const auto Checks = Strings(*Design, TEXT("checks")); !Checks.IsEmpty()) Parts.Add(P(TEXT("Checks of the table: ") + FString::Join(Checks, TEXT(" · ")), TEXT("mute small")));
	if (const auto Needed = UsersOf(Item); !Needed.IsEmpty())
		Parts.Add(P(TEXT("Used by ") + FString::Join(Needed, TEXT(", ")) + TEXT(". They follow a new name. Take the column out of them before you remove it."), TEXT("mute small")));
	if (bCatalog) Parts.Add(P(TEXT("Catalog data ships to every player. Field permissions apply only to world tables."), TEXT("gold small")));
	FFlex Shape;
	Shape.bColumn = true;
	Shape.Align = EAlign::Stretch;
	Shape.Gap = 10;
	Shape.Pad = FMargin(13);
	Shape.Back = Style::Box(TEXT("#1c2026"), TEXT("#373d48"), 6);
	return Flex(Parts, Shape);
}

FWidget FTableDesigner::Result()
{
	if (Shown == EShown::Nothing) return None();
	// The layout gives whole pixels. Without rounding up, a part of one is enough for a scroll bar.
	const auto Limited = [Most = W.Room().Y * .24f](const FWidget& Content)
	{
		return SNew(SBox).HeightOverride_Lambda([Most, Held = TWeakPtr<SWidget>(Content)]() -> FOptionalSize
		{
			const auto Text = Held.Pin();
			return Text ? FMath::Min(FMath::CeilToFloat(Text->GetDesiredSize().Y) + 1, Most) : Most;
		})[Scroll(TEXT("spec result"), Content)];
	};
	if (Shown == EShown::Sql) return Limited(Col({Text(TEXT("Resulting definition"), TEXT("h4")), Pre(Sql)}));
	const bool bWarn = Shown == EShown::Leaving || !Risks.IsEmpty();
	FFlex Shape;
	Shape.bColumn = true;
	Shape.Align = EAlign::Stretch;
	Shape.Gap = 0;
	Shape.Pad = FMargin(13, 10);
	Shape.Ink = Style::Color(bWarn ? TEXT("#f2c883") : TEXT("#bfdafa"));
	Shape.Back = bWarn ? Style::Box(TEXT("#352f25"), TEXT("#564626"), 5) : Style::Box(TEXT("#222e3c"), TEXT("#304258"), 5);
	FItems Parts;
	if (Shown == EShown::Leaving)
	{
		Parts.Add(P(TEXT("Your changes to this table are not applied."), TEXT("small bold")));
		Parts.Add(Pad(FMargin(0, 6, 0, 0), Row({Btn(TEXT("specStay"), TEXT("Keep editing")), Btn(TEXT("specLeave"), TEXT("Discard changes"), TEXT("trash"), TEXT("danger"))})));
		return Flex(Parts, Shape);
	}
	Parts.Add(P(TEXT("SQLite checks passed"), TEXT("small bold")));
	for (const FString& Line : Report) Parts.Add(P(Line, TEXT("small")));
	if (!Risks.IsEmpty())
	{
		FFlex Rule;
		Rule.Min = FVector2f(0, 1);
		Rule.Back = Style::Box(TEXT("#77756f"));
		Parts.Add(Pad(FMargin(0, 6), Flex({}, Rule)));
		for (const FString& Line : Risks) Parts.Add(P(Line, TEXT("small")));
		Parts.Add(Row({Btn(TEXT("specApply:confirmed"), TEXT("Confirm changes"), TEXT("check"), TEXT("danger"))}));
	}
	return Limited(Flex(Parts, Shape));
}

void FTableDesigner::OnFocus(const FString& Id)
{
	FString Place;
	if (!IsOpen() || !Id.StartsWith(TEXT("spec:")) || !Id.Split(TEXT(":"), nullptr, &Place, ESearchCase::CaseSensitive, ESearchDir::FromEnd)) return;
	const int32 Index = FCString::Atoi(*Place);
	if (Index == Current || !Fields.IsValidIndex(Index)) return;
	Current = Index;
	W.RedrawPart(TEXT("spec detail"));
}

void FTableDesigner::OnInput(const FString& Id, const FString& Value)
{
	if (!IsOpen()) return;
	const bool bOn = Value == TEXT("true");
	if (Id == TEXT("#tableName")) { Name = Value; Changed(); return; }
	if (Id == TEXT("#tableRole")) { bCatalog = Value == TEXT("catalog"); Changed(); W.RedrawPart(TEXT("spec detail")); return; }
	if (Id == TEXT("#copyData")) { bRows = bOn; Changed(); return; }
	TArray<FString> Parts;
	if (Id.ParseIntoArray(Parts, TEXT(":")) == 3 && Parts[0] == TEXT("spec"))
	{
		const int32 Index = FCString::Atoi(*Parts[2]);
		if (!Fields.IsValidIndex(Index)) return;
		FField& Item = Fields[Index];
		const FString& Key = Parts[1];
		Current = Index;
		Changed();
		if (Key == TEXT("name")) Item.Name = Value;
		if (Key == TEXT("required")) Item.bRequired = bOn;
		if (Key == TEXT("unique")) Item.bUnique = bOn;
		if (Key == TEXT("indexed")) Item.bIndexed = bOn;
		if (Key == TEXT("type"))
		{
			// The settings of one type mean nothing in another.
			Item.Type = Value;
			Item.Default.Reset();
			if (Value == TEXT("JSON")) Item.Default = FString(TEXT("{}"));
			if (Value == TEXT("BOOLEAN")) Item.Default = FString(TEXT("0"));
			Item.Ref.Reset();
			Item.Min.Reset();
			Item.Max.Reset();
			Item.Choices.Reset();
		}
		if (Key == TEXT("pk"))
		{
			Item.bKey = bOn;
			if (bOn) { Item.bRequired = true; Item.Default.Reset(); }
			const FString Required = FString::Printf(TEXT("spec:required:%d"), Index);
			W.SetValue(Required, Item.bRequired ? TEXT("true") : TEXT("false"));
			W.SetDisabled(Required, bOn);
		}
		W.RedrawPart(TEXT("spec detail"));
		return;
	}
	if (!Fields.IsValidIndex(Current)) return;
	FField& Item = Fields[Current];
	if (Id == TEXT("#hasDefault"))
	{
		Item.Default.Reset();
		if (bOn) Item.Default = W.Value(TEXT("#specDefault"));
		Changed();
		W.SetDisabled(TEXT("#specDefault"), !bOn);
		if (bOn) W.Focus(TEXT("#specDefault"));
	}
	else if (Id == TEXT("#specDefault")) { Item.Default = Value; Changed(); }
	else if (Id == TEXT("#specRef"))
	{
		FString Table;
		if (Value.Split(TEXT("key:"), nullptr, &Table)) { AddLink(Keys.IndexOfByPredicate([&Table](const FKeyLink& Key) { return Key.Table == Table; })); return; }
		Item.Ref = Value;
		Changed();
		W.RedrawPart(TEXT("spec rows"));
	}
	else if (Id == TEXT("#specMin")) { Item.Min = Value; Changed(); }
	else if (Id == TEXT("#specMax")) { Item.Max = Value; Changed(); }
	else if (Id == TEXT("#specChoices")) { Item.Choices = Value; Changed(); }
	else if (Id == TEXT("#specPart"))
	{
		auto Order = KeyOrder();
		Order.Remove(Item.Id);
		Order.Insert(Item.Id, FMath::Clamp(FCString::Atoi(*Value) - 1, 0, Order.Num()));
		for (int32 I = 0; I < Order.Num(); ++I) Field(Order[I])->Part = I + 1;
		Changed();
		W.RedrawPart(TEXT("spec detail"));
	}
	else if (FString Left, Right; Id.StartsWith(TEXT("#specLink")) && Id.RightChop(9).Split(TEXT("_"), &Left, &Right))
	{
		const int32 I = FCString::Atoi(*Left), J = FCString::Atoi(*Right);
		if (!Links.IsValidIndex(I) || !Links[I].Columns.IsValidIndex(J)) return;
		Links[I].Columns[J] = FCString::Atoi(*Value);
		Changed();
	}
}

/** A reference to a key with several columns. Each part starts with the column of the same name, else with the current one,
 * else with the next free one of its type. */
void FTableDesigner::AddLink(int32 KeyIndex)
{
	const auto* Parent = Keys.IsValidIndex(KeyIndex) ? W.Project.Table(Keys[KeyIndex].Table) : nullptr;
	if (!Parent) return;
	FKeyLink Link = Keys[KeyIndex];
	for (const FString& Target : Link.Target)
	{
		const auto* There = Parent->Column(Target);
		const auto IsFree = [&](const FField& Own) { return There && Own.Type == There->Type && !Link.Columns.Contains(Own.Id) && !Link.Target.Contains(Own.Name); };
		const FField* Best = Fields.FindByPredicate([&](const FField& Own) { return Own.Name == Target; });
		if (!Best) Best = IsFree(Fields[Current]) ? &Fields[Current] : Fields.FindByPredicate(IsFree);
		Link.Columns.Add(Best ? Best->Id : Fields[Current].Id);
	}
	Links.Add(Link);
	Changed();
	W.RedrawPart(TEXT("spec detail"));
}

bool FTableDesigner::CanDismiss()
{
	if (!IsOpen()) return true;
	if (!bDirty || Shown == EShown::Leaving) { Forget(); return true; }
	Shown = EShown::Leaving;
	W.RedrawPart(TEXT("spec result"));
	return false;
}

bool FTableDesigner::Act(const FString& Command, const FString& Id, const FString& Sub)
{
	if (!Command.StartsWith(TEXT("spec")) || !IsOpen()) return false;
	const int32 Index = FCString::Atoi(*Id);
	if (Command == TEXT("specPick"))
	{
		if (Fields.IsValidIndex(Index)) Current = Index;
		W.RedrawPart(TEXT("spec detail"));
	}
	else if (Command == TEXT("specAdd") || Command == TEXT("specClone"))
	{
		if (Command == TEXT("specClone") && Fields.IsValidIndex(Current))
		{
			FField Twin = Fields[Current];
			Twin.Id = NextId++;
			Twin.Name += TEXT("_copy");
			Twin.Origin.Reset();
			Twin.bKey = Twin.bUnique = Twin.bRequired = false;
			Twin.Part = 0;
			Twin.RefAt = MAX_int32;
			Fields.Add(MoveTemp(Twin));
		}
		else Add();
		Current = Fields.Num() - 1;
		Changed();
		Show(FString::Printf(TEXT("spec:name:%d"), Current));
	}
	else if (Command == TEXT("specUp") || Command == TEXT("specDown"))
	{
		const int32 To = Index + (Command == TEXT("specUp") ? -1 : 1);
		if (!Fields.IsValidIndex(Index) || !Fields.IsValidIndex(To)) return true;
		Fields.Swap(Index, To);
		Current = To;
		Changed();
		Show(FString::Printf(TEXT("%s:%d"), *Command, To));
	}
	else if (Command == TEXT("specRemove"))
	{
		if (!Fields.IsValidIndex(Index) || Fields.Num() == 1) return true;
		const int32 Gone = Fields[Index].Id;
		Links.RemoveAll([Gone](const FKeyLink& Link) { return Link.Columns.Contains(Gone); });
		Fields.RemoveAt(Index);
		Current = FMath::Min(Index, Fields.Num() - 1);
		Changed();
		Show();
	}
	else if (Command == TEXT("specUnlink"))
	{
		if (Links.IsValidIndex(Index)) Links.RemoveAt(Index);
		Changed();
		W.RedrawPart(TEXT("spec detail"));
	}
	else if (Command == TEXT("specDDL") || Command == TEXT("specCheck"))
	{
		const bool bSql = Command == TEXT("specDDL");
		Work(W, bSql ? TEXT("Writing SQL") : TEXT("Testing changes"), [this, bSql]
		{
			if (Review()) { Shown = bSql ? EShown::Sql : EShown::Checks; W.RedrawPart(TEXT("spec result")); }
		});
	}
	else if (Command == TEXT("specApply"))
	{
		const bool bSure = Id == TEXT("confirmed");
		Work(W, TEXT("Applying the design"), [this, bSure] { Apply(bSure); });
	}
	else if (Command == TEXT("specStay")) { Shown = EShown::Nothing; W.RedrawPart(TEXT("spec result")); }
	else if (Command == TEXT("specLeave")) { Forget(); W.CloseModal(); }
	return true;
}

void FTableDesigner::Work(FWindow& W, const TCHAR* Label, TFunction<void()> Do)
{
	if (W.Project.Rows() > 5000 || W.Project.Tables.Num() > 40) W.Busy(Label, MoveTemp(Do));
	else Do();
}

TSharedRef<FJsonObject> FTableDesigner::Column(const FField& Item) const
{
	const bool bSame = Item.Raw && Item.Type == Item.RawType;
	const auto Result = Json({{TEXT("name"), Item.Name}, {TEXT("type"), bSame ? Str(*Item.Raw, TEXT("type")) : Item.Type}});
	const auto On = [&Result](const TCHAR* Key, bool bOn) { if (bOn) Result->SetBoolField(Key, true); };
	On(TEXT("json"), bSame && Flag(*Item.Raw, TEXT("json")));
	// The metadata alone can say that a text is JSON. Then the new type has to take it back.
	if (Item.Raw && !bSame && Item.RawType == TEXT("JSON") && Item.Type == TEXT("TEXT") && Str(*Item.Raw, TEXT("type")) == TEXT("TEXT")) Result->SetBoolField(TEXT("json"), false);
	On(TEXT("not_null"), Item.bKey ? Item.Raw && Flag(*Item.Raw, TEXT("not_null")) : Item.bRequired);
	On(TEXT("unique"), Item.bUnique);
	On(TEXT("indexed"), Item.bIndexed);
	if (Item.Default) Result->SetObjectField(TEXT("default"), Cell(CellType(Item.Type), Item.Default.GetValue()));
	else if (const auto Odd = bSame ? Member(*Item.Raw, TEXT("default")) : nullptr; Odd && Str(*Odd, TEXT("type")) != CellType(Item.Type)) Result->SetObjectField(TEXT("default"), Odd);
	if (!Item.Min.IsEmpty()) Result->SetStringField(TEXT("min"), Item.Min);
	if (!Item.Max.IsEmpty()) Result->SetStringField(TEXT("max"), Item.Max);
	if (const auto Choices = ChoicesOf(Item.Choices); !Choices.IsEmpty()) Result->SetArrayField(TEXT("choices"), Texts(Choices));
	return Result;
}

TSharedRef<FJsonObject> FTableDesigner::Request() const
{
	const auto Named = [this](int32 Id) { const auto* Item = Fields.FindByPredicate([Id](const FField& Other) { return Other.Id == Id; }); return Item ? Item->Name : FString(); };
	const auto New = MakeShared<FJsonObject>(*Design); // Its checks stay as they are.
	New->SetStringField(TEXT("table"), Name);
	FCells Columns, Drops, Convert, References;
	TArray<FString> KeyNames;
	const auto Renames = MakeShared<FJsonObject>();
	TSet<FString> Kept;
	for (const FField& Item : Fields)
	{
		Columns.Add(MakeShared<FJsonValueObject>(Column(Item)));
		if (Item.Origin.IsEmpty()) continue;
		Kept.Add(Item.Origin);
		if (Item.Name != Item.Origin) Renames->SetStringField(Item.Name, Item.Origin);
		if (Item.Type != Item.RawType) Convert.Add(MakeShared<FJsonValueString>(Item.Name));
	}
	for (const int32 Id : KeyOrder()) KeyNames.Add(Named(Id));
	if (const auto* Info = W.Project.Table(Source.IsEmpty() ? Copy : Source))
		for (const FColumnInfo& Old : Info->Columns) if (!Kept.Contains(Old.Name)) Drops.Add(MakeShared<FJsonValueString>(Old.Name));

	struct FRef { int32 At; TSharedRef<FJsonObject> Json; };
	TArray<FRef> Refs;
	const auto Refer = [&Refs](int32 At, const TArray<FString>& Own, const FString& Table, const TArray<FString>& Target)
	{
		Refs.Add({At, Json({{TEXT("columns"), Own}, {TEXT("table"), Table}, {TEXT("target"), Target}})});
	};
	for (const FKeyLink& Link : Links)
	{
		TArray<FString> Own;
		for (const int32 Id : Link.Columns) Own.Add(Named(Id));
		Refer(Link.At, Own, Link.Table, Link.Target);
	}
	for (const FField& Item : Fields)
	{
		FString Table, Target;
		if (Item.Ref.Split(TEXT("."), &Table, &Target)) Refer(Item.RefAt, {Item.Name}, Table, {Target});
	}
	Algo::StableSortBy(Refs, &FRef::At);
	for (const FRef& Ref : Refs) References.Add(MakeShared<FJsonValueObject>(Ref.Json));
	New->SetArrayField(TEXT("columns"), Columns);
	New->SetArrayField(TEXT("keys"), Texts(KeyNames));
	New->SetArrayField(TEXT("references"), References);

	const auto Result = Json({{TEXT("design"), New}, {TEXT("storage"), bCatalog ? TEXT("catalog") : TEXT("world")}, {TEXT("source"), Source},
		{TEXT("renames"), Renames}, {TEXT("drops"), Drops}, {TEXT("convert"), Convert}});
	if (!Copy.IsEmpty()) { Result->SetStringField(TEXT("copy"), Copy); Result->SetBoolField(TEXT("with_rows"), bRows); }
	return Result;
}

bool FTableDesigner::Review()
{
	W.Fail(FString());
	const auto Reply = W.Call(TEXT("schema_preview"), Request());
	if (!Reply)
	{
		if (Shown != EShown::Nothing) { Shown = EShown::Nothing; W.RedrawPart(TEXT("spec result")); }
		return false;
	}
	Sql = Str(*Reply, TEXT("sql")).TrimEnd();
	Report = Strings(*Reply, TEXT("report"));
	Risks = Strings(*Reply, TEXT("risks"));
	Reviewed = Str(*Reply, TEXT("revision"));
	return true;
}

void FTableDesigner::Apply(bool bSure)
{
	// What was confirmed is what the user has read. Anything else is looked at first.
	if (!bSure || Reviewed.IsEmpty())
	{
		if (!Review()) return;
		if (!Risks.IsEmpty()) { Shown = EShown::Checks; W.RedrawPart(TEXT("spec result")); return; }
	}
	const auto Sent = Request();
	Sent->SetStringField(TEXT("expected_revision"), Reviewed);
	Sent->SetNumberField(TEXT("limit"), 1);
	const auto Reply = W.Call(TEXT("schema_apply"), Sent);
	if (!Reply) { Reviewed.Reset(); return; }
	W.Refresh();
	const auto* Now = W.Project.Table(Name);
	const int32 Count = Now ? Now->Rows : 0;
	const bool bReset = Strings(*Reply, TEXT("report")).ContainsByPredicate([](const FString& Line) { return Line.StartsWith(TEXT("Visibility resets")); });
	const FString Message = FString::Printf(TEXT("%s %s · %d row%s%s"), Source.IsEmpty() ? TEXT("Created") : TEXT("Updated"), *Name, Count, Count == 1 ? TEXT("") : TEXT("s"),
		bReset ? TEXT(" · Access reset to Server only") : TEXT(""));
	const FString Column = Fields.IsValidIndex(Current) ? Fields[Current].Name : FString();
	Forget();
	W.CloseModal();
	Applied(Source, Name, Column, Message);
}
}
