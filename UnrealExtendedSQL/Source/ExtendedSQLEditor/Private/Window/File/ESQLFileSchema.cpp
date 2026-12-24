// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFile.h"

#include "Widgets/Layout/SBox.h"
#include "Window/ESQLWindowGrid.h"

/** The schema of an opened file and its forms. A form asks the tool for a plan, shows its SQL, and applies it after a second click. */
namespace ESQL::Window
{
using namespace File;

struct FFileGuest::FSchemaForm
{
	/** One column of a new table. */
	struct FField
	{
		FString Name, Type = TEXT("TEXT"), Default, OnUpdate = TEXT("NO ACTION"), OnDelete = TEXT("NO ACTION");
		bool bKey = false, bRequired = false, bUnique = false, bDefault = false;
		/** The place in Targets. */
		int32 Target = INDEX_NONE;
	};
	/** The form of Tools/esql_file_schema.py: create_table, add_column, edit_column, create_index, drop_index, rename_table ... */
	FString Kind, Name, Heading;
	int32 Place = 0, Chosen = 0;
	TArray<FField> Fields;
	bool bStrict = true, bNoRowid = false, bUnique = false;
	/** Columns of an index in their order, and those that sort downwards. */
	TArray<int32> Columns;
	TSet<int32> Down;
	/** What the tool said about the column that is edited, and what the user made of it. */
	TSharedPtr<FJsonObject> Column;
	FString Type = TEXT("keep"), Default, Extra, Preview;
	bool bRequired = false;
	TSharedPtr<FJsonObject> Plan;

	bool IsDesign() const { return Kind == TEXT("create_table") || Kind == TEXT("add_column"); }
};

namespace
{
	const TCHAR* Types[] = {TEXT("TEXT"), TEXT("INTEGER"), TEXT("REAL"), TEXT("BOOLEAN"), TEXT("JSON"), TEXT("BLOB")};
	FString Joined(const TArray<FString>& Parts) { return FString::Join(Parts, TEXT(" + ")); }
	FInput Named(const FString& Label) { FInput Look; Look.Label = Label; return Look; }
}

// ---- The tab ----

FItems FFileGuest::SchemaTools()
{
	const FRelation& Of = Table();
	FItems Items = {Clip(Text(Of.Name, TEXT("h2"))), Tag(Of.bView ? TEXT("view") : TEXT("table"))};
	if (Of.bStrict) Items.Add(Tag(TEXT("STRICT"), TEXT("info")));
	if (Of.bWithoutRowid) Items.Add(Tag(TEXT("WITHOUT ROWID")));
	Items.Append({Grow(), Of.Scanned >= 0 ? Tag(FString::Printf(TEXT("%lld rows scanned · %d paths"), Of.Scanned, Of.Paths), TEXT("info"))
		: Btn(TEXT("scanPaths"), TEXT("Scan all rows"), TEXT("search"), TEXT("clear"), TEXT("Discover JSON fields across all pages, ignoring filters")), Btn(TEXT("tab:data"), TEXT("Browse rows"), TEXT("table"), TEXT("")), Btn(TEXT("tab:query"), TEXT("Query"), TEXT("code"), TEXT(""))});
	return Items;
}

FWidget FFileGuest::SchemaBody()
{
	const FRelation& Of = Table();
	FItems Bar = {Btn(TEXT("dbSchemaNew"), TEXT("New table"), TEXT("plus"), TEXT(""))};
	if (!Of.bView) Bar.Append({Btn(TEXT("dbSchemaAdd"), TEXT("Add column"), TEXT("plus"), TEXT("")), Btn(TEXT("dbColumnEdit"), TEXT("Edit column"), TEXT("edit"), TEXT("")), Btn(TEXT("dbSchemaMenu"), TEXT("Edit table"), TEXT("schema"), TEXT(""))});
	Bar.Add(Grow());
	const auto Head = [this, &Bar](const TCHAR* Id, const FString& Label) { Bar.Add(Btn(FString(TEXT("fileMode:")) + Id, Label, {}, Mode == Id ? TEXT("active") : TEXT("clear"))); };
	Head(TEXT("columns"), FString::Printf(TEXT("Columns · %d"), Of.Columns.Num()));
	Head(TEXT("links"), FString::Printf(TEXT("Relations · %d"), Of.Links.Num()));
	Head(TEXT("indexes"), FString::Printf(TEXT("Indexes · %d"), Of.Indexes.Num()));
	Head(TEXT("ddl"), TEXT("SQL"));

	FItems Body;
	if (Mode == TEXT("columns"))
	{
		FGrid Grid;
		Grid.Id = TEXT("#fileColumns");
		Grid.bClick = true;
		Grid.Rows = Of.Columns.Num();
		for (const TCHAR* Caption : {TEXT("Column"), TEXT("Declared"), TEXT("Affinity"), TEXT("Editor"), TEXT("Required"), TEXT("Default SQL")})
		{
			auto& Column = Grid.Columns.AddDefaulted_GetRef();
			Column.Id = Caption;
			Column.Head = {Text(Caption, TEXT("h4"))};
		}
		Grid.Selected = [this](int32 Index) { return Index == Now.View.Field; };
		Grid.Cell = [this](int32 Index, int32 Place) -> FWidget
		{
			if (!Table().Columns.IsValidIndex(Index)) return None();
			const FColumn& Item = Table().Columns[Index];
			if (Place == 1) return Text(Item.Declared.IsEmpty() ? FString(TEXT("—")) : Item.Declared);
			if (Place == 2) return Text(Item.Affinity);
			if (Place == 3) return Tag(Item.Type, Item.Type == TEXT("JSON") ? TEXT("warn") : TEXT(""));
			if (Place == 4) return Text(Item.bRequired ? TEXT("Yes") : Item.Key ? TEXT("PK") : TEXT("No"));
			if (Place == 5) return Text(Item.bDefault ? Item.Default : FString(TEXT("—")));
			FItems Name;
			if (Item.Key) Name.Append({Ic(TEXT("key"), TEXT("gold"), 13), Text(LexToString(Item.Key))});
			Name.Add(Text(Item.Name));
			return BtnOf(FString::Printf(TEXT("fileColumn:%d"), Index), {Row(Name, 4)}, {}, TEXT("clear mini"));
		};
		return Col({Brow({}, Bar), Grow(Window::Grid(Grid))}, 0);
	}
	if (Mode == TEXT("ddl"))
	{
		Body.Append({Text(TEXT("Current SQLite definition"), TEXT("h3")), Pre(Of.Sql, TEXT("sql"))});
		for (const FIndex& Item : Of.Indexes) if (!Item.Sql.IsEmpty()) Body.Add(Pre(Item.Sql, TEXT("sql")));
		for (const FTrigger& Item : Of.Triggers) Body.Add(Pre(Item.Sql, TEXT("sql")));
	}
	if (Mode == TEXT("indexes"))
	{
		for (const FIndex& Item : Of.Indexes)
		{
			TArray<FString> Parts;
			for (const FPart& Part : Item.Columns) Parts.Add((Part.Name.IsEmpty() ? FString(TEXT("Expression")) : Part.Name) + (Part.bDesc ? TEXT(" DESC · ") : TEXT(" ASC · ")) + Part.Collation);
			Body.Add(Card({Clip(Text(Item.Name, TEXT("h3"))), Tag(Item.bUnique ? TEXT("Unique") : TEXT("Index")), Item.bPartial ? Tag(TEXT("Partial")) : None()},
				{Inset({P(FString::Join(Parts, TEXT(", "))), Item.Sql.IsEmpty() ? None() : Pre(Item.Sql, TEXT("sql"))})}));
		}
		if (Body.IsEmpty()) Body.Add(Blank(TEXT("No separate indexes. See Columns for the declared key.")));
	}
	if (Mode == TEXT("links"))
	{
		for (int32 I = 0; I < Relations.Num(); ++I)
			for (const FLink& Link : Relations[I].Links)
			{
				const int32 To = Relations.IndexOfByPredicate([&Link](const FRelation& Item) { return Item.Name.Equals(Link.Target, ESearchCase::IgnoreCase); });
				if (&Relations[I] != &Of && (To == INDEX_NONE || &Relations[To] != &Of)) continue;
				const FString Column = !Link.To.IsEmpty() ? Link.To : To != INDEX_NONE && Relations[To].Keys.IsValidIndex(Link.Seq) ? Relations[To].Keys[Link.Seq] : FString(TEXT("(primary key)"));
				Body.Add(Card({Btn(FString::Printf(TEXT("fileTable:%d"), I), Relations[I].Name + TEXT(".") + Link.From, TEXT("table"), TEXT("")), Ic(TEXT("right"), TEXT("blue")),
					Btn(FString::Printf(TEXT("fileTable:%d"), To), Link.Target + TEXT(".") + Column, TEXT("key"), TEXT(""), Link.Target, To == INDEX_NONE)},
					{Inset({Text(FString::Printf(TEXT("FK %d · part %d · On update %s · On delete %s"), Link.Id, Link.Seq + 1, *Link.Update, *Link.Delete), TEXT("mute"))})}));
			}
		if (Body.IsEmpty()) Body.Add(Blank(TEXT("No declared foreign keys to or from this relation.")));
	}
	return Col({Brow({}, Bar), Grow(Page(TEXT("file schema ") + Mode + TEXT(" ") + Of.Name, Body))}, 0);
}

FItems FFileGuest::SchemaFoot()
{
	return {Clip(Text(Table().KeyProblem.IsEmpty() ? TEXT("Key order · ") + Joined(Table().Keys) : Table().KeyProblem)), Grow(), Tag(FString::Printf(TEXT("%d triggers"), Table().Triggers.Num()))};
}

FPanel FFileGuest::ColumnDetails()
{
	const FRelation& Of = Table();
	if (!Of.Columns.IsValidIndex(Now.View.Field)) return {TEXT("Column details")};
	const int32 At = Now.View.Field;
	const FColumn& Item = Of.Columns[At];
	TArray<FOption> Columns;
	for (int32 I = 0; I < Of.Columns.Num(); ++I) Columns.Emplace(LexToString(I), Of.Columns[I].Name);
	FItems Definition = {Select(TEXT("bind:fileField"), Columns, LexToString(At), Named(TEXT("Column"))), Field(TEXT("Declared"), Text(Item.Declared.IsEmpty() ? TEXT("Untyped") : Item.Declared)), Field(TEXT("Affinity"), Text(Item.Affinity)),
		Field(TEXT("Editor type"), Tag(Item.Type, TEXT("info"))), Field(TEXT("Key position"), Text(Item.Key ? LexToString(Item.Key) : FString(TEXT("—")))), Field(TEXT("Default"), Mono(Item.bDefault ? Item.Default : FString(TEXT("—"))))};
	if (Item.Hidden) Definition.Add(Field(TEXT("Generated"), Text(Item.Hidden == 2 ? TEXT("Virtual") : TEXT("Stored"))));
	if (!Item.Hint.IsEmpty()) Definition.Add(P(Item.Hint + TEXT(". Original storage is unchanged."), TEXT("small mute")));
	if (!Of.bView) Definition.Append({Btn(TEXT("dbColumnEdit"), TEXT("Edit column"), TEXT("edit"), TEXT("")), Btn(TEXT("dbSchemaRenameColumn"), TEXT("Rename column"), TEXT("edit"))});
	if (!Item.Key && Item.Type != TEXT("JSON")) Definition.Add(Btn(FString::Printf(TEXT("fileHint:%d"), At), TEXT("Interpret as JSON"), TEXT("json")));

	TMap<FString, int32> Stored;
	if (bReady) for (const FRow& Row : Rows) if (Row.Types.IsValidIndex(At)) ++Stored.FindOrAdd(Row.Types[At]);
	FItems Storage;
	for (const auto& Kind : Stored) Storage.Add(Field(Kind.Key, Tag(LexToString(Kind.Value))));
	if (Storage.IsEmpty()) Storage.Add(Text(TEXT("No loaded values."), TEXT("mute")));
	FItems Body = {Section(TEXT("Definition"), Definition), Section(TEXT("Storage on this page"), Storage)};
	if (!Item.Hint.IsEmpty())
		Body.Add(Section(TEXT("Structured values"), {Field(TEXT("Containers"), Text(LexToString(Item.Containers))), Field(TEXT("Blank strings"), Text(LexToString(Item.Blank))), Field(TEXT("Invalid JSON"), Text(LexToString(Item.Broken)))}));
	return {TEXT("Column details"), Body};
}

// ---- Forms ----

bool FFileGuest::ActOnSchema(const FString& Name, const FString& Id)
{
	const FRelation& Of = Table();
	const int32 At = Id.IsEmpty() ? Now.View.Field : FCString::Atoi(*Id);
	if (Name == TEXT("dbSchemaNew")) { ShowSchemaForm(TEXT("create_table"), 0); return true; }
	if (Of.bView) return true;
	if (Name == TEXT("dbSchemaMenu"))
	{
		const auto Line = [](const TCHAR* Act, const TCHAR* Label, const TCHAR* Icon, bool bOff = false) { return Btn(Act, Label, Icon, TEXT("navline"), {}, bOff); };
		W.Modal(TEXT("Edit table · ") + Of.Name, {Bar({Text(TEXT("Table"), TEXT("bold")), Tag(Of.Rows() + TEXT(" rows"))}), Line(TEXT("dbSchemaRenameTable"), TEXT("Rename table"), TEXT("edit")),
			Bar({Text(TEXT("Columns"), TEXT("bold")), Clip(Mono(Of.Columns.IsValidIndex(At) ? Of.Columns[At].Name : FString()))}), Line(TEXT("dbSchemaAdd"), TEXT("Add column"), TEXT("plus")),
			Line(TEXT("dbColumnEdit"), TEXT("Edit column"), TEXT("edit")), Line(TEXT("dbSchemaRenameColumn"), TEXT("Rename column"), TEXT("edit")), Text(TEXT("Indexes"), TEXT("bold")),
			Line(TEXT("dbSchemaIndex"), TEXT("Create index"), TEXT("plus")), Line(TEXT("dbSchemaDropIndex"), TEXT("Drop index"), TEXT("trash"), !Of.Indexes.ContainsByPredicate([](const FIndex& Item) { return Item.Origin == TEXT("c"); })),
			Text(TEXT("Remove"), TEXT("bold")), Line(TEXT("dbSchemaDropColumn"), TEXT("Drop column"), TEXT("trash")), Line(TEXT("dbSchemaDropTable"), TEXT("Drop table"), TEXT("trash"))});
		return true;
	}
	static const TMap<FString, FString> Forms = {{TEXT("dbSchemaAdd"), TEXT("add_column")}, {TEXT("dbColumnEdit"), TEXT("edit_column")}, {TEXT("dbSchemaIndex"), TEXT("create_index")}, {TEXT("dbSchemaDropIndex"), TEXT("drop_index")},
		{TEXT("dbSchemaRenameTable"), TEXT("rename_table")}, {TEXT("dbSchemaRenameColumn"), TEXT("rename_column")}, {TEXT("dbSchemaDropColumn"), TEXT("drop_column")}, {TEXT("dbSchemaDropTable"), TEXT("drop_table")}};
	if (const FString* Kind = Forms.Find(Name)) { ShowSchemaForm(*Kind, At); return true; }
	if (!Schema) return true;
	if (Name == TEXT("dbSchemaReview")) ReviewSchema();
	else if (Name == TEXT("dbSchemaBack")) { Schema->Plan.Reset(); DrawSchemaForm(); }
	else if (Name == TEXT("dbSchemaApply"))
	{
		if (!Schema->Plan) return true;
		const FString Next = Str(*Schema->Plan, TEXT("table"));
		Edit(Str(*Schema->Plan, TEXT("label")), Json({{TEXT("plan"), Schema->Plan.ToSharedRef()}}), Next);
	}
	else if (Schema->IsDesign())
	{
		auto& Fields = Schema->Fields;
		if (Name == TEXT("dbSchemaPick")) Schema->Chosen = At;
		else if (Schema->Kind != TEXT("create_table")) return true;
		else if (Name == TEXT("dbSchemaPlus")) Schema->Chosen = Fields.AddDefaulted();
		else if (!Fields.IsValidIndex(At)) return true;
		else if (Name == TEXT("dbSchemaRemove") && Fields.Num() > 1) { Fields.RemoveAt(At); Schema->Chosen = FMath::Min(At, Fields.Num() - 1); }
		else if (const int32 To = At + (Name == TEXT("dbSchemaUp") ? -1 : 1); (Name == TEXT("dbSchemaUp") || Name == TEXT("dbSchemaDown")) && Fields.IsValidIndex(To)) { Fields.Swap(At, To); Schema->Chosen = To; }
		DrawSchemaForm();
		if (Name != TEXT("dbSchemaPick")) W.Focus(FString::Printf(TEXT("db-col:name:%d"), Schema->Chosen));
	}
	return true;
}

void FFileGuest::ShowSchemaForm(const FString& Kind, int32 Place)
{
	const FRelation& Of = Table();
	Form.Reset();
	Schema = MakeShared<FSchemaForm>();
	Schema->Kind = Kind;
	Schema->Place = FMath::Clamp(Place, 0, FMath::Max(0, Of.Columns.Num() - 1));
	const FString Column = Of.Columns.IsValidIndex(Schema->Place) ? Of.Columns[Schema->Place].Name : FString();
	if (Schema->IsDesign())
	{
		auto& First = Schema->Fields.AddDefaulted_GetRef();
		if (Kind == TEXT("create_table")) { First.Name = TEXT("id"); First.bKey = First.bRequired = true; }
	}
	else if (Kind == TEXT("create_index")) { Schema->Name = TEXT("ix_") + Of.Name + TEXT("_") + Column; Schema->Columns = {Schema->Place}; }
	else if (Kind == TEXT("drop_index"))
	{
		const auto* Index = Of.Indexes.FindByPredicate([](const FIndex& Item) { return Item.Origin == TEXT("c"); });
		if (!Index) { W.Fail(TEXT("No user-created indexes on this table.")); Schema.Reset(); return; }
		Schema->Name = Index->Name;
	}
	else if (Kind == TEXT("rename_table")) Schema->Name = Of.Name;
	else if (Kind == TEXT("rename_column")) Schema->Name = Column;
	else if (Kind == TEXT("edit_column"))
	{
		Now.View.Field = Schema->Place;
		// The tool takes the original text of the declaration apart. Until then nothing can be shown.
		Send(TEXT("db form"), TEXT("db_plan"), Ask({{TEXT("form"), Kind}, {TEXT("table"), Of.Name}, {TEXT("place"), Schema->Place}, {TEXT("preview"), true}}), [this](const FJsonObject& Reply)
		{
			if (!Schema || Schema->Kind != TEXT("edit_column")) return;
			Schema->Column = MakeShared<FJsonObject>(Reply);
			Schema->Default = Str(Reply, TEXT("default"));
			Schema->Extra = Str(Reply, TEXT("extra"));
			Schema->bRequired = Flag(Reply, TEXT("required"));
			Schema->Preview = Str(Reply, TEXT("preview"));
			DrawSchemaForm();
		});
		return;
	}
	DrawSchemaForm();
	if (Kind == TEXT("create_table")) W.Focus(TEXT("#dbTableName"));
}

void FFileGuest::DrawSchemaForm()
{
	const FRelation& Of = Table();
	const FString& Kind = Schema->Kind;
	const FString Sum = FString::Printf(TEXT("%s rows · %d indexes · %d triggers"), *Of.Rows(), Of.Indexes.Num(), Of.Triggers.Num());
	TArray<FOption> Columns;
	for (int32 I = 0; I < Of.Columns.Num(); ++I) Columns.Emplace(LexToString(I), Of.Columns[I].Name);
	FItems Body;
	FString& Heading = Schema->Heading;
	FString Class = TEXT("wide");
	if (Schema->IsDesign())
	{
		const bool bNew = Kind == TEXT("create_table");
		Heading = bNew ? FString(TEXT("Create table")) : TEXT("Add column · ") + Of.Name;
		Class = TEXT("designer");
		if (bNew)
		{
			FInput Look = Named(TEXT("Table name"));
			Look.Hint = TEXT("table_name");
			Body.Append({Row({Text(TEXT("Table")), Grow(Input(TEXT("#dbTableName"), Schema->Name, Look)), Check(TEXT("#dbStrict"), TEXT("Strict types"), Schema->bStrict), Check(TEXT("#dbNoRowid"), TEXT("Without row ID"), Schema->bNoRowid)}),
				Bar({Text(TEXT("Columns"), TEXT("bold")), Text(TEXT("Select multiple keys for a composite key in column order."), TEXT("small mute")), Btn(TEXT("dbSchemaPlus"), TEXT("Add column"), TEXT("plus"), TEXT(""))})});
		}
		else Body.Add(P(TEXT("For existing rows, supply a default or allow NULL. Use Edit table to add a unique index after adding the column."), TEXT("small mute")));
		TArray<FString> Titles = {TEXT("#"), TEXT("Column name"), TEXT("Type")};
		if (bNew) Titles.Add(TEXT("Key"));
		Titles.Add(TEXT("Required"));
		if (bNew) Titles.Append({TEXT("Unique"), TEXT("Actions")});
		TArray<TArray<FCell>> Lines;
		for (int32 I = 0; I < Schema->Fields.Num(); ++I)
		{
			const auto& Item = Schema->Fields[I];
			const auto Id = [I](const TCHAR* Part) { return FString::Printf(TEXT("db-col:%s:%d"), Part, I); };
			const auto Label = [I](const TCHAR* Words) { return Named(FString::Printf(TEXT("%s %d"), Words, I + 1)); };
			FInput NameLook = Label(TEXT("Column name")), MustLook = Label(TEXT("Required"));
			NameLook.Hint = TEXT("column_name");
			MustLook.bDisabled = Item.bKey;
			TArray<FOption> Choices;
			for (const TCHAR* Type : Types) Choices.Add(Type);
			TArray<FCell>& Line = Lines.AddDefaulted_GetRef();
			Line.Add(Btn(FString::Printf(TEXT("dbSchemaPick:%d"), I), LexToString(I + 1), {}, TEXT("clear"), TEXT("Column settings")));
			Line.Add(FWidget(SNew(SBox).MinDesiredWidth(210)[Input(Id(TEXT("name")), Item.Name, NameLook)]));
			Line.Add(FWidget(SNew(SBox).MinDesiredWidth(110)[Select(Id(TEXT("type")), Choices, Item.Type, Label(TEXT("Column type")))]));
			if (bNew) Line.Add(Check(Id(TEXT("pk")), {}, Item.bKey, Label(TEXT("Primary key"))));
			Line.Add(Check(Id(TEXT("required")), {}, Item.bRequired, MustLook));
			if (!bNew) continue;
			Line.Add(Check(Id(TEXT("unique")), {}, Item.bUnique, Label(TEXT("Unique"))));
			const auto Tool = [I](const TCHAR* Act, const TCHAR* Icon, const TCHAR* Tip, bool bOff) { return Btn(FString::Printf(TEXT("%s:%d"), Act, I), {}, Icon, TEXT("clear"), Tip, bOff); };
			Line.Add(Row({Tool(TEXT("dbSchemaPick"), TEXT("gear"), TEXT("Default and reference"), false), Tool(TEXT("dbSchemaUp"), TEXT("up"), TEXT("Move up"), !I),
				Tool(TEXT("dbSchemaDown"), TEXT("down"), TEXT("Move down"), I == Schema->Fields.Num() - 1), Tool(TEXT("dbSchemaRemove"), TEXT("trash"), TEXT("Remove column"), Schema->Fields.Num() == 1)}, 0));
		}
		Body.Add(SNew(SBox).MinDesiredHeight(116).MaxDesiredHeight(W.Height * .41f)[Scroll(TEXT("design columns"), SimpleGrid(Titles, Lines, [this](int32 Index) { return Schema && Schema->Chosen == Index; }))]);
		Body.Add(W.Live(TEXT("design settings"), [this]() -> FWidget
		{
			if (!Schema || !Schema->Fields.IsValidIndex(Schema->Chosen)) return None();
			const auto& Item = Schema->Fields[Schema->Chosen];
			const TCHAR* Note = Item.Type == TEXT("JSON") ? TEXT("Stored as TEXT with a json_valid check.") : Item.Type == TEXT("BOOLEAN") ? TEXT("Stored as INTEGER with a 0 or 1 check.")
				: Item.Type == TEXT("BLOB") ? TEXT("Enter a pair of hexadecimal digits per byte.") : TEXT("Defaults are literal values.");
			FInput Value = Named(TEXT("Default")), On;
			Value.Hint = Item.Type == TEXT("BLOB") ? TEXT("Hex bytes") : Item.Type == TEXT("JSON") ? TEXT("{}") : TEXT("Literal value");
			Value.bDisabled = Item.bKey || !Item.bDefault;
			On.bDisabled = Item.bKey;
			TArray<FOption> References = {{TEXT(""), TEXT("None")}};
			for (int32 I = 0; I < Targets.Num(); ++I) References.Emplace(LexToString(I), Targets[I].Key + TEXT(".") + Targets[I].Value);
			FItems Lines = {Bar({Clip(Text(Item.Name.IsEmpty() ? FString::Printf(TEXT("Column %d"), Schema->Chosen + 1) : Item.Name, TEXT("bold blue"))), Text(Note, TEXT("small mute"))}),
				Row({Check(TEXT("#dbDefaultOn"), TEXT("Default"), Item.bDefault, On), Grow(Item.Type == TEXT("BOOLEAN") ? Select(TEXT("#dbDefault"), {{TEXT("0"), TEXT("False")}, {TEXT("1"), TEXT("True")}}, Item.Default.IsEmpty() ? FString(TEXT("0")) : Item.Default, Value)
					: Input(TEXT("#dbDefault"), Item.Default, Value)), Text(TEXT("References")), Fixed(Select(TEXT("#dbRef"), References, Item.Target == INDEX_NONE ? FString() : LexToString(Item.Target), Named(TEXT("References"))), 300)})};
			if (Item.Target != INDEX_NONE)
			{
				const TArray<FOption> Actions = {TEXT("NO ACTION"), TEXT("RESTRICT"), TEXT("CASCADE"), TEXT("SET NULL"), TEXT("SET DEFAULT")};
				Lines.Add(Row({Text(TEXT("On update")), Select(TEXT("#dbOnUpdate"), Actions, Item.OnUpdate, Named(TEXT("On update"))), Text(TEXT("On delete")), Select(TEXT("#dbOnDelete"), Actions, Item.OnDelete, Named(TEXT("On delete")))}));
			}
			return Col(Lines);
		}));
	}
	else if (Kind == TEXT("edit_column"))
	{
		if (!Schema->Column) return;
		const FColumn& Item = Of.Columns[Schema->Place];
		const FString Known = Str(*Schema->Column, TEXT("known"));
		Heading = TEXT("Edit column · ") + Of.Name;
		TArray<FOption> Choices = {{TEXT("keep"), Known.IsEmpty() ? FString(TEXT("Untyped")) : Known}};
		for (const TCHAR* Type : {TEXT("TEXT"), TEXT("INTEGER"), TEXT("REAL"), TEXT("BLOB"), TEXT("JSON"), TEXT("BOOLEAN"), Of.bStrict ? TEXT("ANY") : TEXT("NUMERIC")}) if (Known != Type) Choices.Add(Type);
		FInput TypeLook = Named(TEXT("Type")), MustLook, DefaultLook = Named(TEXT("Default SQL")), ExtraLook = Named(TEXT("Other constraints and expressions"));
		TypeLook.bDisabled = MustLook.bDisabled = Item.Key > 0;
		DefaultLook.bDisabled = Item.Hidden > 0;
		DefaultLook.Hint = TEXT("Blank for no default, or e.g. 0, 'untitled'");
		DefaultLook.Class = ExtraLook.Class = TEXT("mono");
		Body = {Row({Select(TEXT("#dbEditField"), Columns, LexToString(Schema->Place), Named(TEXT("Choose column"))), Grow(), Btn(FString::Printf(TEXT("dbSchemaRenameColumn:%d"), Schema->Place), TEXT("Rename"), TEXT("edit"), TEXT("")),
				Btn(FString::Printf(TEXT("dbSchemaDropColumn:%d"), Schema->Place), TEXT("Drop column"), TEXT("trash"))}),
			Row({Text(TEXT("Type")), Select(TEXT("#dbColType"), Choices, Schema->Type, TypeLook), Grow(), Check(TEXT("#dbColRequired"), TEXT("NOT NULL"), Schema->bRequired, MustLook)}),
			Field(TEXT("Default SQL"), Input(TEXT("#dbColDefault"), Schema->Default, DefaultLook)), Text(TEXT("Other constraints and expressions")), TextArea(TEXT("#dbColExtra"), Schema->Extra, 3, ExtraLook),
			P(TEXT("Review existing checks and references before changing type. The editor keeps the primary key, generated columns and other definitions. Use Edit SQL for a different key layout."), TEXT("small mute")),
			Col({Text(TEXT("Current declaration"), TEXT("bold")), Pre(Str(*Schema->Column, TEXT("before")), TEXT("sql")), Text(TEXT("Replacement"), TEXT("bold")),
				W.Live(TEXT("column preview"), [this] { return Schema ? Pre(Schema->Preview, TEXT("sql")) : None(); })}, 0)};
	}
	else if (Kind == TEXT("create_index"))
	{
		Heading = TEXT("Create index · ") + Of.Name;
		FItems Lines;
		for (int32 I = 0; I < Of.Columns.Num(); ++I)
		{
			FInput Sort = Named(TEXT("Sort ") + Of.Columns[I].Name);
			Sort.bDisabled = !Schema->Columns.Contains(I);
			Lines.Add(Bar({Check(FString::Printf(TEXT("index-col:%d"), I), Of.Columns[I].Name, !Sort.bDisabled), Select(FString::Printf(TEXT("#dbIndexSort%d"), I), {TEXT("ASC"), TEXT("DESC")}, Schema->Down.Contains(I) ? TEXT("DESC") : TEXT("ASC"), Sort)}));
		}
		Body = {Row({Text(TEXT("Name")), Grow(Input(TEXT("#dbIndexName"), Schema->Name, Named(TEXT("Name")))), Check(TEXT("#dbUnique"), TEXT("Unique"), Schema->bUnique)}),
			P(TEXT("Select columns in index order. Clear and select a column again to move it to the end."), TEXT("small mute")),
			SNew(SBox).MaxDesiredHeight(W.Height * .34f)[Scroll(TEXT("index columns"), Col(Lines))], W.Live(TEXT("index order"), [this]() -> FWidget
			{
				TArray<FString> Parts;
				if (Schema) for (const int32 I : Schema->Columns) Parts.Add(TEXT("\"") + Table().Columns[I].Name.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\" ") + (Schema->Down.Contains(I) ? TEXT("DESC") : TEXT("ASC")));
				return P(FString::Join(Parts, TEXT(", ")), TEXT("mono"));
			})};
	}
	else if (Kind == TEXT("drop_index"))
	{
		Heading = TEXT("Drop index · ") + Of.Name;
		TArray<FOption> Choices;
		for (const FIndex& Item : Of.Indexes) if (Item.Origin == TEXT("c")) Choices.Add(Item.Name);
		Body = {Field(TEXT("Index"), Select(TEXT("#dbIndexChoice"), Choices, Schema->Name)), W.Live(TEXT("index text"), [this]() -> FWidget
		{
			const auto* Index = Schema ? Table().Indexes.FindByPredicate([this](const FIndex& Item) { return Item.Name == Schema->Name; }) : nullptr;
			return Index ? Pre(Index->Sql, TEXT("sql")) : None();
		})};
	}
	else
	{
		const bool bDrop = Kind.StartsWith(TEXT("drop")), bColumn = Kind.EndsWith(TEXT("column"));
		Heading = FString(bDrop ? TEXT("Drop") : TEXT("Rename")) + (bColumn ? TEXT(" column · ") : TEXT(" table · ")) + Of.Name;
		int32 Incoming = 0;
		for (const FRelation& Item : Relations) if (&Item != &Of) Incoming += Item.Links.FilterByPredicate([&Of](const FLink& Link) { return Link.Target.Equals(Of.Name, ESearchCase::IgnoreCase); }).Num();
		if (bColumn) Body.Add(Field(TEXT("Column"), Select(TEXT("#dbExistingColumn"), Columns, LexToString(Schema->Place))));
		Body.Append({bDrop ? Notice(FString::Printf(TEXT("This removes %s from the working copy. Review the SQL before applying."), bColumn ? TEXT("the column’s values") : TEXT("the table and its contents")), TEXT("warn"))
			: Field(TEXT("New name"), Input(TEXT("#dbNewName"), Schema->Name)), P(Sum + FString::Printf(TEXT(" · %d incoming references"), Incoming), TEXT("small mute"))});
	}
	Body.Add(ModalBtns(TEXT("dbSchemaReview"), TEXT("Review SQL")));
	W.Modal(Heading, {Col(Body)}, Class);
}

TSharedRef<FJsonObject> FFileGuest::SchemaRequest() const
{
	const auto Request = Ask({{TEXT("form"), Schema->Kind}, {TEXT("name"), Schema->Name}});
	if (Schema->Kind != TEXT("create_table")) Request->SetStringField(TEXT("table"), Now.View.Table);
	if (Schema->Kind.EndsWith(TEXT("_column")) && Schema->Kind != TEXT("add_column")) Request->SetNumberField(TEXT("place"), Schema->Place);
	if (Schema->IsDesign())
	{
		FCells Fields;
		for (const auto& Item : Schema->Fields)
		{
			const auto Field = Json({{TEXT("name"), Item.Name}, {TEXT("type"), Item.Type}, {TEXT("key"), Item.bKey}, {TEXT("required"), Item.bRequired}, {TEXT("unique"), Item.bUnique}, {TEXT("on_update"), Item.OnUpdate}, {TEXT("on_delete"), Item.OnDelete}});
			if (Item.bDefault && !Item.bKey) Field->SetStringField(TEXT("default"), Item.Default);
			else Field->SetField(TEXT("default"), MakeShared<FJsonValueNull>());
			if (Targets.IsValidIndex(Item.Target)) Field->SetArrayField(TEXT("target"), {MakeShared<FJsonValueString>(Targets[Item.Target].Key), MakeShared<FJsonValueString>(Targets[Item.Target].Value)});
			Fields.Add(MakeShared<FJsonValueObject>(Field));
		}
		Request->SetArrayField(TEXT("fields"), Fields);
		Request->SetBoolField(TEXT("strict"), Schema->bStrict);
		Request->SetBoolField(TEXT("without_rowid"), Schema->bNoRowid);
	}
	if (Schema->Kind == TEXT("edit_column"))
	{
		Request->SetStringField(TEXT("type"), Schema->Type);
		Request->SetStringField(TEXT("default"), Schema->Default);
		Request->SetStringField(TEXT("extra"), Schema->Extra);
		Request->SetBoolField(TEXT("required"), Schema->bRequired);
	}
	if (Schema->Kind == TEXT("create_index"))
	{
		FCells Columns;
		for (const int32 I : Schema->Columns) Columns.Add(MakeShared<FJsonValueObject>(Json({{TEXT("name"), Table().Columns[I].Name}, {TEXT("desc"), Schema->Down.Contains(I)}})));
		Request->SetArrayField(TEXT("columns"), Columns);
		Request->SetBoolField(TEXT("unique"), Schema->bUnique);
	}
	return Request;
}

void FFileGuest::PreviewColumn()
{
	const auto Request = SchemaRequest();
	Request->SetBoolField(TEXT("preview"), true);
	Send(TEXT("db form"), TEXT("db_plan"), Request, [this](const FJsonObject& Reply)
	{
		if (!Schema) return;
		Schema->Preview = Str(Reply, TEXT("preview"));
		W.RedrawPart(TEXT("column preview"));
	});
}

void FFileGuest::ReviewSchema()
{
	Send(TEXT("db form"), TEXT("db_plan"), SchemaRequest(), [this](const FJsonObject& Reply)
	{
		if (!Schema || !W.HasModal()) return;
		Schema->Plan = MakeShared<FJsonObject>(Reply);
		const bool bDanger = Flag(Reply, TEXT("danger")), bRebuild = Reply.HasField(TEXT("rebuild"));
		FItems Body = {Notice(Str(Reply, TEXT("label")) + TEXT("\n") + Str(Reply, TEXT("impact")), bDanger ? TEXT("warn") : TEXT("")), Pre(Str(Reply, TEXT("sql")), TEXT("sql"))};
		if (bRebuild) Body.Add(Notice(TEXT("After creating the replacement, copy all rows, restore the original table name, indexes and triggers, then check foreign keys and database integrity. A failure discards the entire edit.")));
		Body.Append({P(TEXT("Apply to the working copy. Save the database to keep your changes."), TEXT("small mute")),
			Row({Btn(TEXT("dbSchemaBack"), TEXT("Back"), TEXT("left")), Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), bRebuild || !bDanger ? Btn(TEXT("dbSchemaApply"), bRebuild ? TEXT("Apply column changes") : TEXT("Apply changes"), TEXT("check"), TEXT("primary"))
				: Btn(TEXT("dbSchemaApply"), TEXT("Confirm drop"), TEXT("trash"), TEXT("danger"))})});
		W.Modal(Schema->Heading, {Col(Body)}, Schema->IsDesign() ? TEXT("designer") : TEXT("wide"));
	});
}

bool FFileGuest::SchemaInput(const FString& Id, const FString& Value, bool bDone)
{
	const bool bOn = Value == TEXT("true");
	auto& Of = *Schema;
	if (Id == TEXT("#dbTableName") || Id == TEXT("#dbNewName") || Id == TEXT("#dbIndexName")) Of.Name = Value;
	else if (Id == TEXT("#dbStrict")) Of.bStrict = bOn;
	else if (Id == TEXT("#dbNoRowid")) Of.bNoRowid = bOn;
	else if (Id == TEXT("#dbUnique")) Of.bUnique = bOn;
	else if (Id == TEXT("#dbIndexChoice")) { Of.Name = Value; W.RedrawPart(TEXT("index text")); }
	else if (Id == TEXT("#dbExistingColumn"))
	{
		Of.Place = FCString::Atoi(*Value);
		if (Of.Kind != TEXT("rename_column")) return true;
		Of.Name = Table().Columns[Of.Place].Name;
		W.SetValue(TEXT("#dbNewName"), Of.Name);
	}
	else if (Id == TEXT("#dbEditField")) { if (bDone && FCString::Atoi(*Value) != Of.Place) ShowSchemaForm(TEXT("edit_column"), FCString::Atoi(*Value)); }
	else if (Id == TEXT("#dbColType") || Id == TEXT("#dbColRequired") || Id == TEXT("#dbColDefault") || Id == TEXT("#dbColExtra"))
	{
		if (Id == TEXT("#dbColType")) Of.Type = Value;
		else if (Id == TEXT("#dbColRequired")) Of.bRequired = bOn;
		else (Id == TEXT("#dbColDefault") ? Of.Default : Of.Extra) = Value;
		PreviewColumn();
	}
	else if (Id.StartsWith(TEXT("index-col:")))
	{
		const int32 At = FCString::Atoi(*Id.RightChop(10));
		if (Of.Columns.Contains(At) == bOn) return true;
		if (bOn) Of.Columns.Add(At);
		else Of.Columns.Remove(At);
		W.SetDisabled(FString::Printf(TEXT("#dbIndexSort%d"), At), !bOn);
		W.RedrawPart(TEXT("index order"));
	}
	else if (Id.StartsWith(TEXT("#dbIndexSort")))
	{
		const int32 At = FCString::Atoi(*Id.RightChop(12));
		if (Value == TEXT("DESC")) Of.Down.Add(At);
		else Of.Down.Remove(At);
		W.RedrawPart(TEXT("index order"));
	}
	else if (Of.IsDesign())
	{
		FString Rest = Id, Part, Line;
		if (Rest.RemoveFromStart(TEXT("db-col:")) && Rest.Split(TEXT(":"), &Part, &Line) && Of.Fields.IsValidIndex(FCString::Atoi(*Line)))
		{
			const int32 At = FCString::Atoi(*Line);
			auto& Field = Of.Fields[At];
			// A field reports its text again when it loses the keyboard. A redraw then would close the list that was just opened.
			bool bChanged = Of.Chosen != At;
			Of.Chosen = At;
			if (Part == TEXT("name")) { bChanged |= !Field.Name.Equals(Value, ESearchCase::CaseSensitive); Field.Name = Value; }
			else if (Part == TEXT("type") && Field.Type != Value)
			{
				bChanged = true;
				Field.Type = Value;
				Field.bDefault = !Field.bKey && (Value == TEXT("JSON") || Value == TEXT("BOOLEAN"));
				Field.Default = Value == TEXT("JSON") ? TEXT("{}") : Value == TEXT("BOOLEAN") ? TEXT("0") : TEXT("");
				Field.Target = INDEX_NONE;
			}
			else if (Part == TEXT("pk") && Field.bKey != bOn)
			{
				bChanged = true;
				Field.bKey = bOn;
				if (bOn) { Field.bDefault = false; Field.bRequired = true; }
				W.SetValue(FString::Printf(TEXT("db-col:required:%d"), At), Field.bRequired ? TEXT("true") : TEXT("false"));
				W.SetDisabled(FString::Printf(TEXT("db-col:required:%d"), At), bOn);
			}
			else if (Part == TEXT("required")) Field.bRequired = bOn;
			else if (Part == TEXT("unique")) Field.bUnique = bOn;
			if (bChanged) W.RedrawPart(TEXT("design settings"));
			return true;
		}
		if (!Of.Fields.IsValidIndex(Of.Chosen)) return false;
		auto& Field = Of.Fields[Of.Chosen];
		if (Id == TEXT("#dbDefaultOn"))
		{
			if (Field.bDefault == bOn) return true;
			Field.bDefault = bOn;
			if (bOn && Field.Default.IsEmpty()) Field.Default = Field.Type == TEXT("JSON") ? TEXT("{}") : Field.Type == TEXT("BOOLEAN") ? TEXT("0") : TEXT("");
			W.RedrawPart(TEXT("design settings"));
			if (bOn) W.Focus(TEXT("#dbDefault"));
		}
		else if (Id == TEXT("#dbDefault")) Field.Default = Value;
		else if (Id == TEXT("#dbRef"))
		{
			const int32 To = Value.IsEmpty() ? INDEX_NONE : FCString::Atoi(*Value);
			if (To == Field.Target) return true;
			Field.Target = To;
			Field.OnUpdate = Field.OnDelete = TEXT("NO ACTION");
			W.RedrawPart(TEXT("design settings"));
		}
		else if (Id == TEXT("#dbOnUpdate")) Field.OnUpdate = Value;
		else if (Id == TEXT("#dbOnDelete")) Field.OnDelete = Value;
		else return false;
	}
	else return false;
	return true;
}
}
