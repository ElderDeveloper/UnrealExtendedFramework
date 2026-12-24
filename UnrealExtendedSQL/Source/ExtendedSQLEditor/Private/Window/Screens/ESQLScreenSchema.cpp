// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenSchemaDesigner.h"

#include "Misc/FileHelper.h"
#include "Window/ESQLWindowCanvas.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window
{
namespace
{
	constexpr float NodeWidth = 220, LineHeight = 28;


	/** The places of the tables in the diagram. They are kept for each project folder. */
	class FTablePlaces
	{
	public:
		explicit FTablePlaces(FWindow& In) : W(In) {}

		FVector2f Of(const FString& Table) const { return Places.FindRef(Table); }

		void Load()
		{
			Places.Reset();
			TArray<FString> Lines;
			W.Recall(Key()).ParseIntoArray(Lines, TEXT(";"));
			for (const FString& Line : Lines)
			{
				TArray<FString> Parts;
				if (Line.ParseIntoArray(Parts, TEXT(" ")) == 3) Places.Add(Parts[0], FVector2f(FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2])));
			}
		}

		void Move(const FString& Table, FVector2f At)
		{
			Places.Add(Table, At);
			Save();
		}

		void Rename(const FString& Old, const FString& New)
		{
			FVector2f At;
			if (!Old.IsEmpty() && Old != New && Places.RemoveAndCopyValue(Old, At)) Move(New, At);
		}

		/** Lanes of tables, each new one in the shortest lane. */
		void Arrange()
		{
			Places.Reset();
			const auto& Tables = W.Project.Tables;
			const int32 Lanes = FMath::Max(3, FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Tables.Num()))));
			TArray<float> Ends;
			for (int32 I = 0; I < Lanes; ++I) Ends.Add(I % 2 ? 62 : 32);
			for (int32 I = 0; I < Tables.Num(); ++I)
			{
				int32 Lane = I % Lanes;
				if (I >= Lanes * 2) for (int32 J = Lane = 0; J < Lanes; ++J) if (Ends[J] < Ends[Lane]) Lane = J;
				Places.Add(Tables[I].Name, FVector2f(24 + Lane * 280, Ends[Lane]));
				Ends[Lane] += Tables[I].Columns.Num() * LineHeight + 94;
			}
			Save();
		}

		/** Gives new tables a place under all others. Returns the size of the sheet. */
		FVector2f Fit()
		{
			if (Places.IsEmpty()) Arrange();
			FVector2f Size(820, 540);
			float End = 24;
			for (const FTableInfo& Table : W.Project.Tables)
				if (const auto* At = Places.Find(Table.Name)) End = FMath::Max(End, At->Y + Table.Columns.Num() * LineHeight + 78);
			for (const FTableInfo& Table : W.Project.Tables)
			{
				if (!Places.Contains(Table.Name))
				{
					Places.Add(Table.Name, FVector2f(24, End));
					End += Table.Columns.Num() * LineHeight + 78;
				}
				const FVector2f At = Places[Table.Name];
				Size = FVector2f(FMath::Max(Size.X, At.X + 260), FMath::Max(Size.Y, At.Y + Table.Columns.Num() * LineHeight + 68));
			}
			return Size;
		}

	private:
		FWindow& W;
		TMap<FString, FVector2f> Places;

		FString Key() const { return TEXT("diagram ") + W.Bench.GetSourceDirectory(); }
		void Save() const
		{
			FString Text;
			for (const auto& Item : Places) Text += FString::Printf(TEXT("%s %d %d;"), *Item.Key, FMath::RoundToInt(Item.Value.X), FMath::RoundToInt(Item.Value.Y));
			W.Remember(Key(), Text);
		}
	};

	class FSchemaScreen final : public IScreen
	{
	public:
		explicit FSchemaScreen(FWindow& In) : IScreen(In), Places(In), Designer(In)
		{
			Designer.Applied = [this](const FString& Old, const FString& New, const FString& Column, const FString& Message) { Applied(Old, New, Column, Message); };
		}

		virtual void Opened() override { if (!bLoaded) Load(); }
		virtual void Reset() override
		{
			bLoaded = bSql = false;
			Info.Reset();
			InfoOf.Reset();
			Designer.Forget();
		}

		virtual FItems Tools() override;
		virtual FWidget Body() override { return bSql ? Definition() : Diagram(); }
		virtual FItems Foot() override;
		virtual FPanel Details() override;
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override;
		virtual void OnInput(const FString& Id, const FString& Value) override { Designer.OnInput(Id, Value); }
		virtual void OnChange(const FString& Id, const FString& Value) override;
		virtual void OnFocus(const FString& Id) override { Designer.OnFocus(Id); }
		virtual bool CanDismiss() override { return Designer.CanDismiss(); }

	private:
		FTablePlaces Places;
		FTableDesigner Designer;
		bool bLoaded = false, bSql = false;
		float Scale = 1;
		/** The last reply of schema_info, for the draft and table in InfoOf. */
		TSharedPtr<FJsonObject> Info;
		FString InfoOf;
		/** One pair of columns of a reference, as lines of their nodes. */
		struct FPair { FString Parent, Child; int32 From, To; };
		TArray<FPair> Pairs;

		void Load()
		{
			bLoaded = true;
			Places.Load();
			Scale = FMath::Clamp(FCString::Atof(*W.Recall(ScaleKey(), TEXT("1"))), .25f, 2.f);
		}
		FString ScaleKey() const { return TEXT("diagram scale ") + W.Bench.GetSourceDirectory(); }
		const FTableInfo* Table() const { return W.Project.Table(W.SchemaTable); }
		const FJsonObject* Describe(const FString& Name);
		FString TableSql(const FString& Name);
		void Choose(const FString& Name, const FString& Column = {});
		void Reveal();
		void Zoom(int32 Step);

		FWidget Diagram();
		void Fill(FNode& Node) const;
		FWidget Definition();
		TArray<FWire> Wires() const;
		static FItems Exports(const FString& Name);
		void Export(const FString& Name, bool bRows);
		void DropTable(const FString& Name);
		void DraftMigration();
		void Applied(const FString& Old, const FString& New, const FString& Column, const FString& Message);
	};

	const FScreenEntry SchemaEntry(TEXT("schema"), [](FWindow& W) { return MakeShared<FSchemaScreen>(W); });
}

FItems FSchemaScreen::Tools()
{
	const auto* Shown = Table();
	if (!Shown) return {Btn(TEXT("newTable"), TEXT("New table"), TEXT("plus"), TEXT("primary"))};
	const FString Why = Shown->DesignLock();
	FItems Items = {Seg({Btn(TEXT("showGraph"), TEXT("Diagram"), TEXT("schema"), bSql ? TEXT("clear") : TEXT("active")), Btn(TEXT("showSql"), TEXT("DDL"), TEXT("code"), bSql ? TEXT("active") : TEXT("clear"))}),
		Btn(TEXT("newTable"), TEXT("New table"), TEXT("plus"), TEXT("primary")), Btn(TEXT("editTable:") + Shown->Name, TEXT("Edit table"), TEXT("edit"), TEXT(""), Why, !Why.IsEmpty()),
		Btn(TEXT("newColumn:") + Shown->Name, TEXT("Add column"), TEXT("plus"), TEXT("clear"), Why, !Why.IsEmpty()), Grow()};
	if (!bSql)
		Items.Append({Btn(TEXT("arrange"), TEXT("Arrange")), Btn(TEXT("zoomOut"), {}, TEXT("minus"), TEXT("clear"), TEXT("Zoom out")),
			Btn(TEXT("zoomFit"), FString::Printf(TEXT("Fit · %d%%"), FMath::RoundToInt(Scale * 100)), {}, TEXT("clear"), TEXT("Fit diagram")), Btn(TEXT("zoomIn"), {}, TEXT("plus"), TEXT("clear"), TEXT("Zoom in"))});
	return Items;
}

FItems FSchemaScreen::Foot()
{
	int32 Links = 0;
	for (const FTableInfo& Item : W.Project.Tables) Links += TableLinks(Item).Num();
	FItems Items = {Text(FString::Printf(TEXT("%s · %s"), *Plural(W.Project.Tables.Num(), TEXT("table")), *Plural(Links, TEXT("foreign key"))))};
	if (Table()) Items.Add(Btn(TEXT("openData"), TEXT("Browse ") + W.SchemaTable, TEXT("table")));
	return Items;
}

FWidget FSchemaScreen::Diagram()
{
	if (!bLoaded) Load();
	FCanvas Data;
	Data.Id = TEXT("#diagram");
	Data.Size = Places.Fit();
	Data.Scale = Scale;
	Pairs.Reset();
	for (const FTableInfo& Item : W.Project.Tables)
	{
		for (const FTableLink& Link : TableLinks(Item))
		{
			const auto* Parent = W.Project.Table(Link.Parent);
			const auto Line = [](const FTableInfo& Table, const FString& Column) { return Table.Columns.IndexOfByPredicate([&Column](const FColumnInfo& Other) { return Other.Name == Column; }); };
			for (int32 I = 0; Parent && I < FMath::Min(Link.Columns.Num(), Link.Target.Num()); ++I) Pairs.Add({Link.Parent, Item.Name, Line(*Parent, Link.Target[I]), Line(Item, Link.Columns[I])});
		}
		FNode Node;
		Node.Id = Item.Name;
		Node.At = Places.Of(Item.Name);
		Node.Width = NodeWidth;
		Node.bPick = Item.Name == W.SchemaTable;
		Node.Act = TEXT("col:") + Item.Name + TEXT(":") + (Item.Columns.IsEmpty() ? FString() : Item.Columns[0].Name);
		Node.Menu = TEXT("tableMenu:") + Item.Name;
		Node.Lines = Item.Columns.Num();
		Node.Fill = [this](FNode& Full) { Fill(Full); };
		Data.Nodes.Add(MoveTemp(Node));
	}
	Data.Wires = [this] { return Wires(); };
	Data.Moved = [this](const FString& Name, FVector2f At) { Places.Move(Name, At); };
	return Canvas(Data);
}

/** The head and the columns of a table. */
void FSchemaScreen::Fill(FNode& Node) const
{
	const auto* Found = W.Project.Table(Node.Id);
	if (!Found) return;
	const FTableInfo& Item = *Found;
	const FString Why = Item.DesignLock();
	Node.Head = {Ic(TEXT("table")), Clip(Text(Item.Name, TEXT("bold"))), Grow(), Tag(Item.bWorld ? TEXT("World") : TEXT("Catalog")),
		Btn(TEXT("editTable:") + Item.Name, {}, TEXT("edit"), TEXT("clear"), Why.IsEmpty() ? TEXT("Edit ") + Item.Name : Why, !Why.IsEmpty())};
	TMap<FString, FString> Parents;
	for (const FTableLink& Link : TableLinks(Item))
		for (int32 I = 0; I < Link.Columns.Num(); ++I) if (Link.Target.IsValidIndex(I)) Parents.FindOrAdd(Link.Columns[I]) = Link.Parent + TEXT(".") + Link.Target[I];
	for (const FColumnInfo& Column : Item.Columns)
	{
		const FString Parent = Parents.FindRef(Column.Name), Place = Item.Name + TEXT(":") + Column.Name;
		FItems Line = {Column.bKey ? Ic(TEXT("key"), TEXT("gold"), 13) : !Parent.IsEmpty() ? Ic(TEXT("link"), TEXT("blue"), 13) : Text(TEXT("·"), TEXT("mute")), Clip(Text(Column.Name)), Grow()};
		if (Column.bIndexed || Column.bUnique) Line.Add(Ic(TEXT("search"), TEXT("mute"), 13));
		Line.Add(Text(Column.Type, Column.Type == TEXT("JSON") ? TEXT("mono small gold") : TEXT("mono small mute")));
		Node.Slots.Add(WithDouble(Slot(TEXT("col:") + Place, Line, Column.Name + TEXT(" · ") + (Parent.IsEmpty() ? FString() : TEXT("→ ") + Parent + TEXT(" · ")) + TEXT("Double-click to edit"),
			Node.bPick && Column.Name == W.Column), TEXT("editTable:") + Place));
	}
}

/** From the right or left edge of the parent's column to the nearest edge of the child's. The selected table's wires are bright. */
TArray<FWire> FSchemaScreen::Wires() const
{
	TArray<FWire> Result;
	for (const FPair& Pair : Pairs)
	{
		FVector2f From = Places.Of(Pair.Parent), To = Places.Of(Pair.Child);
		const bool bSame = FMath::Abs(From.X - To.X) < 218, bRight = From.X < To.X;
		From += FVector2f(bSame || bRight ? NodeWidth : 0, 49 + Pair.From * LineHeight);
		To += FVector2f(bSame || !bRight ? NodeWidth : 0, 49 + Pair.To * LineHeight);
		const float Handle = bSame ? 43 : (To.X - From.X) * .52f;
		const bool bHot = Pair.Parent == W.SchemaTable || Pair.Child == W.SchemaTable;
		FWire& Wire = Result.AddDefaulted_GetRef();
		Wire.Path = {From, From + FVector2f(Handle, 0), To + FVector2f(bSame ? Handle : -Handle, 0), To};
		Wire.Color = Style::Color(bHot ? TEXT("#69baff") : TEXT("#506480"));
		Wire.Start = Style::Color(TEXT("#ffcb73"));
		Wire.End = Style::Color(TEXT("#6fbaff"));
	}
	return Result;
}

const FJsonObject* FSchemaScreen::Describe(const FString& Name)
{
	const FString Wanted = W.Project.Revision + TEXT(" ") + Name;
	if (InfoOf != Wanted)
	{
		InfoOf = Wanted;
		Info = W.Call(TEXT("schema_info"), Json({{TEXT("table"), Name}}));
	}
	return Info.Get();
}

/** The SQL without the line that holds the design. */
FString FSchemaScreen::TableSql(const FString& Name)
{
	const auto* Shown = Describe(Name);
	FString Sql = Shown ? Str(*Shown, TEXT("sql")) : FString();
	if (Sql.StartsWith(TEXT("-- esql-design: "))) Sql.Split(TEXT("\n"), nullptr, &Sql);
	return Sql.TrimEnd();
}

FItems FSchemaScreen::Exports(const FString& Name)
{
	return {Btn(TEXT("saveDDL:") + Name, TEXT("Export DDL"), TEXT("download"), TEXT("")),
		Btn(TEXT("saveRows:") + Name, TEXT("Export rows"), TEXT("download"), TEXT(""), TEXT("Save the inserts in primary key order"))};
}

FWidget FSchemaScreen::Definition()
{
	if (!Table()) return Blank(TEXT("No tables yet"));
	FItems Head = {Text(W.SchemaTable + TEXT(" · Current definition"), TEXT("h3")), Grow()};
	Head.Append(Exports(W.SchemaTable));
	return Page(TEXT("ddl ") + W.SchemaTable, {Row(Head), Pre(TableSql(W.SchemaTable)), Row({Grow(Btn(TEXT("editDef"), TEXT("Draft a manual migration"), TEXT("code"), TEXT("")))})});
}

FPanel FSchemaScreen::Details()
{
	const auto* Shown = Table();
	if (!Shown) return {TEXT("Schema details"), {Blank(TEXT("No tables yet"))}};
	const auto* Column = Shown->Column(W.Column);
	const FString Why = Shown->DesignLock(), Name = Shown->Name;
	const bool bLocked = !Why.IsEmpty();
	FInput TableLook, ColumnLook;
	TableLook.Label = TEXT("Table");
	ColumnLook.Label = TEXT("Column");
	TArray<FOption> Tables, Columns;
	for (const FTableInfo& Item : W.Project.Tables) Tables.Add(Item.Name);
	for (const FColumnInfo& Item : Shown->Columns) Columns.Add(Item.Name);
	FPanel Panel{TEXT("Schema details"), {}};
	Panel.Body.Add(Section(TEXT("Table"), {Select(TEXT("bind:schemaTable"), Tables, Name, TableLook), Field(TEXT("Storage"), Tag(Shown->bWorld ? TEXT("World") : TEXT("Catalog"))),
		Field(TEXT("Rows"), Tag(LexToString(Shown->Rows))), Btn(TEXT("editTable:") + Name, TEXT("Edit table"), TEXT("edit"), TEXT("primary"), Why, bLocked),
		Btn(TEXT("duplicateTable:") + Name, TEXT("Duplicate table"), TEXT("copy"), TEXT("")), Btn(TEXT("dropTable:") + Name, TEXT("Drop table"), TEXT("trash"), TEXT("clear red"), Why, bLocked),
		Btn(TEXT("openData"), TEXT("Browse rows"), TEXT("table")), Btn(TEXT("rulesFor:") + Name, TEXT("Replication"), TEXT("net"))}));
	if (Column)
	{
		const int32 Part = Shown->Keys.IndexOfByKey(Column->Name) + 1;
		const auto* Known = Describe(Name);
		const auto Clauses = Known ? Member(*Known, TEXT("clauses")) : nullptr;
		FItems Items = {Select(TEXT("bind:schemaCol"), Columns, Column->Name, ColumnLook), Field(TEXT("Type"), Tag(Column->Type, TEXT("info"))),
			Field(TEXT("Primary key"), Tag(Part ? FString::Printf(TEXT("Part %d"), Part) : FString(TEXT("No")))), Field(TEXT("Nullable"), Tag(Column->bRequired ? TEXT("No") : TEXT("Yes"))),
			Pre(Clauses ? Str(*Clauses, *Column->Name) : Column->Declared, TEXT("small")), Btn(TEXT("editTable:") + Name + TEXT(":") + Column->Name, TEXT("Edit column"), TEXT("edit"), TEXT(""), Why, bLocked)};
		const auto Jump = [&Items](const FString& Arrow, const FString& Other, const TArray<FString>& Names)
		{
			Items.Add(Btn(TEXT("col:") + Other + TEXT(":") + Names[0], Arrow + Other + TEXT(".") + FTableLink::Names(Names), TEXT("link")));
		};
		for (const FTableLink& Link : TableLinks(*Shown)) if (Link.Columns.Contains(Column->Name) && !Link.Target.IsEmpty()) Jump(TEXT("→ "), Link.Parent, Link.Target);
		for (const FTableInfo& Other : W.Project.Tables)
			for (const FTableLink& Link : TableLinks(Other)) if (Link.Parent == Name && Link.Target.Contains(Column->Name) && !Link.Columns.IsEmpty()) Jump(TEXT("← "), Other.Name, Link.Columns);
		Panel.Body.Add(Section(TEXT("Column"), Items));
	}
	Panel.Body.Add(Section(TEXT("Shortcuts"), {Btn(TEXT("visualFor:") + Name, TEXT("Build a query"), TEXT("code"), TEXT("")), Btn(TEXT("editDef"), TEXT("Edit as migration"), TEXT("history")),
		P(TEXT("Drag a table header to move it. Double-click a field to edit. Use Arrange to reset the layout."), TEXT("mute small"))}));
	return Panel;
}

void FSchemaScreen::Choose(const FString& Name, const FString& Column)
{
	const auto* Item = W.Project.Table(Name);
	if (!Item) return;
	W.SchemaTable = Name;
	W.Column = Item->Column(Column) ? Column : Item->Columns.IsEmpty() ? FString() : Item->Columns[0].Name;
	W.Redraw();
	Reveal();
}

void FSchemaScreen::Reveal()
{
	const auto Shown = W.Find(TEXT("#diagram"));
	if (const auto Widget = Shown ? Shown->Widget.Pin() : nullptr) ShowNode(Widget.ToSharedRef(), TEXT("#diagram"), W.SchemaTable);
}

void FSchemaScreen::Zoom(int32 Step)
{
	const FVector2f Size = Places.Fit();
	const auto Shown = W.Find(TEXT("#diagram"));
	const auto Widget = Shown ? Shown->Widget.Pin() : nullptr;
	const FVector2f Room = Widget ? CanvasRoom(Widget.ToSharedRef(), TEXT("#diagram")) : Size;
	Scale = Step ? FMath::Clamp(Scale + Step * .1f, .25f, 2.f) : FMath::Clamp(FMath::Min(Room.X / Size.X, Room.Y / Size.Y), .25f, 1.2f);
	W.Remember(ScaleKey(), FString::SanitizeFloat(Scale));
	W.RedrawPart(TEXT("tools"));
	W.RedrawPart(TEXT("body"));
}

void FSchemaScreen::OnChange(const FString& Id, const FString& Value)
{
	if (Id == TEXT("bind:schemaTable")) Choose(Value);
	if (Id == TEXT("bind:schemaCol")) Choose(W.SchemaTable, Value);
}

bool FSchemaScreen::Act(const FString& Name, const FString& Key, const FString& Sub)
{
	if (Designer.Act(Name, Key, Sub)) return true;
	const bool bHere = W.Tab == TEXT("schema");
	if (Name == TEXT("newTable")) { Designer.Open({}, FTableDesigner::EMode::New); return true; }
	if (Name == TEXT("editTable")) { Designer.Open(Key, FTableDesigner::EMode::Edit, Sub.IsEmpty() && Key == W.SchemaTable && bHere ? W.Column : Sub); return true; }
	if (Name == TEXT("newColumn")) { Designer.Open(Key.IsEmpty() ? W.SchemaTable : Key, FTableDesigner::EMode::AddColumn); return true; }
	if (Name == TEXT("duplicateTable")) { Designer.Open(Key, FTableDesigner::EMode::Copy); return true; }
	if (Name == TEXT("dropTable")) { FTableDesigner::Work(W, TEXT("Looking for users of the table"), [this, Key] { DropTable(Key); }); return true; }
	if (Name == TEXT("dropNow"))
	{
		const FString Before = W.SchemaTable;
		const auto Reply = W.Call(TEXT("table_drop"), Json({{TEXT("table"), Key}, {TEXT("limit"), 1}}));
		if (!Reply) return true;
		W.CloseModal();
		W.Refresh();
		if (!W.Project.Tables.IsEmpty() && W.SchemaTable != Before) { W.SchemaTable = W.Project.Tables[0].Name; W.Column = W.Project.Tables[0].Columns[0].Name; }
		W.Redraw();
		W.Tell(TEXT("Dropped ") + Key + TEXT(". Undo restores this table."));
		return true;
	}
	if (Name == TEXT("tableDDL"))
	{
		if (W.Project.Table(Key)) W.Modal(Key + TEXT(" · SQL"), {Pre(TableSql(Key)), Row(Exports(Key))}, TEXT("wide"));
		return true;
	}
	if (Name == TEXT("saveDDL") || Name == TEXT("saveRows")) { Export(Key, Name == TEXT("saveRows")); return true; }
	if (Name == TEXT("rowSchema") || Name == TEXT("schemaFor"))
	{
		bSql = false;
		const FString Wanted = Key.IsEmpty() ? W.Table : Key;
		W.Go(TEXT("schema"));
		Choose(Wanted);
		return true;
	}
	if (Name == TEXT("draftDefinition")) { DraftMigration(); return true; }
	if (!bHere) return false;
	if (Name == TEXT("open") && W.Project.Table(Key)) { Choose(Key); return true; }
	if (Name == TEXT("openData")) { W.OpenTable(W.SchemaTable); return true; }
	if (Name == TEXT("col"))
	{
		Choose(Key, Sub);
		if (Style::Below(745)) W.ShowSide(TEXT("right"), true);
		return true;
	}
	if (Name == TEXT("showSql") || Name == TEXT("showGraph")) { bSql = Name == TEXT("showSql"); W.Redraw(); return true; }
	if (Name == TEXT("arrange")) { Places.Arrange(); W.RedrawPart(TEXT("body")); return true; }
	if (Name == TEXT("zoomIn") || Name == TEXT("zoomOut") || Name == TEXT("zoomFit")) { Zoom(Name == TEXT("zoomIn") ? 1 : Name == TEXT("zoomOut") ? -1 : 0); return true; }
	if (Name == TEXT("editDef"))
	{
		W.Modal(TEXT("Edit ") + W.SchemaTable + TEXT(".") + W.Column, {P(TEXT("Write a change for this column in a new migration draft and test it on a private copy.")),
			ModalBtns(TEXT("draftDefinition"), TEXT("Open migration editor"))});
		return true;
	}
	return false;
}

void FSchemaScreen::Applied(const FString& Old, const FString& New, const FString& Column, const FString& Message)
{
	Places.Rename(Old, New);
	const bool bOpenTable = !Old.IsEmpty() && W.Table == Old;
	if (W.PolicyTable == Old) W.PolicyTable = New;
	if (W.Tab == TEXT("schema"))
	{
		if (bOpenTable) { W.Table = New; W.Key.Reset(); }
		bSql = false;
		Choose(New, Column);
	}
	else
	{
		W.SchemaTable = New;
		W.OpenTable(New, bOpenTable ? W.Key : FCells());
	}
	W.Tell(Message);
}

void FSchemaScreen::DropTable(const FString& Name)
{
	const auto* Item = W.Project.Table(Name);
	if (!Item) return;
	if (const FString Why = Item->DesignLock(); !Why.IsEmpty()) { W.Tell(Why); return; }
	int32 Shipped = 0;
	for (const FTableInfo& Other : W.Project.Tables) Shipped += !Other.bWorld;
	if (!Item->bWorld && Shipped == 1)
	{
		W.Modal(TEXT("Last catalog table"), {P(TEXT("A project keeps one catalog table. Rename this one, or create another before you drop it.")), Btn(TEXT("newTable"), TEXT("New table"), TEXT("plus"), TEXT("primary"))});
		return;
	}
	const auto Used = W.Call(TEXT("schema_info"), Json({{TEXT("table"), Name}, {TEXT("uses"), true}}));
	if (!Used) return;
	FItems Users;
	for (const FTableInfo& Other : W.Project.Tables)
		for (const FTableLink& Link : TableLinks(Other))
			if (Link.Parent == Name && Other.Name != Name) Users.Add(Btn(TEXT("editTable:") + Other.Name + TEXT(":") + Link.Columns[0], Other.Name + TEXT(".") + FTableLink::Names(Link.Columns), TEXT("link"), TEXT("navline")));
	for (const FString& Path : Strings(*Used, TEXT("used_by")))
	{
		FString Folder, File;
		Path.Split(TEXT("/"), &Folder, &File);
		const FString Id = FPaths::GetBaseFilename(File);
		if (W.Project.Query(Id) || W.Project.View(Id)) Users.Add(Btn(TEXT("open:") + Id, Path, Folder == TEXT("views") ? TEXT("eye") : TEXT("code"), TEXT("navline")));
		else Users.Add(Mono(Path));
	}
	if (!Users.IsEmpty())
	{
		Users.Insert(P(TEXT("These use the table. Change or remove them first.")), 0);
		W.Modal(TEXT("Drop ") + Name + TEXT("?"), Users);
		return;
	}
	W.Modal(TEXT("Drop ") + Name + TEXT("?"), {P(FString::Printf(TEXT("Remove the table and its %s from this draft? You can undo this action."), *Plural(Item->Rows, TEXT("row")))),
		Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("dropNow:") + Name, TEXT("Drop table"), TEXT("trash"), TEXT("danger"))})});
}

void FSchemaScreen::Export(const FString& Name, bool bRows)
{
	const auto* Item = W.Project.Table(Name);
	if (!Item) return;
	const FString File = Name + (bRows ? TEXT(".rows.sql") : Item->bManaged ? TEXT(".generated.sql") : TEXT(".sql"));
	FString Path;
	if (!W.Outside.SaveFile(bRows ? TEXT("Export rows") : TEXT("Export DDL"), W.Recall(TEXT("export folder"), FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir())), File, TEXT("SQL files|*.sql"), Path)) return;
	if (!W.Call(TEXT("export_file"), Json({{TEXT("what"), bRows ? TEXT("table_rows") : TEXT("table_sql")}, {TEXT("table"), Name}, {TEXT("path"), Path}}))) return;
	W.Remember(TEXT("export folder"), FPaths::GetPath(Path));
	W.Tell(TEXT("Saved ") + FPaths::GetCleanFilename(Path));
}

/** The text is a start. The Migrations tab runs it on a private copy. */
void FSchemaScreen::DraftMigration()
{
	const auto* Item = Table();
	const auto* Column = Item ? Item->Column(W.Column) : nullptr;
	if (!Column) return;
	const auto* Known = Describe(Item->Name);
	const auto Clauses = Known ? Member(*Known, TEXT("clauses")) : nullptr;
	const FString Clause = Clauses ? Str(*Clauses, *Column->Name) : Column->Declared;
	int32 Number = 0;
	for (const FString& Id : W.Project.Migrations) Number = FMath::Max(Number, FCString::Atoi(*Id));
	const FString Id = FString::Printf(TEXT("%04d_%s"), Number + 1, *(TEXT("rename_") + Column->Name).Left(50));
	const FString Text = FString::Printf(TEXT("-- Current definition: \"%s\" %s\nALTER TABLE \"%s\" RENAME COLUMN \"%s\" TO \"%s_new\";\n"),
		*Column->Name, *Clause, *Item->Name, *Column->Name, *Column->Name);
	const auto Save = Json({{TEXT("path"), TEXT("migrations/") + Id + TEXT(".sql")}, {TEXT("text"), Text}});
	Save->SetField(TEXT("expected"), MakeShared<FJsonValueNull>());
	if (!W.Call(TEXT("file_save"), Save)) return;
	W.CloseModal();
	W.Remember(TEXT("migration"), Id, false);
	W.Go(TEXT("migration"));
}
}
