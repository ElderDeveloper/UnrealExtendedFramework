// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFile.h"

#include "Widgets/Layout/SBox.h"

/** The dialog for one row of an opened file. The draft lives here, and only Save row reaches the database. */
namespace ESQL::Window
{
using namespace File;

/** One field as the user left it. A value that was not touched is never written. */
struct FFileGuest::FRowForm
{
	struct FField
	{
		int32 Column = 0;
		/** The editor's type: TEXT, INTEGER, REAL, NUMERIC, BLOB, JSON or BOOLEAN. */
		FString Type;
		/** value, null or default */
		FString Mode, OldMode, Value, OldValue;
		TArray<FOption> Modes;
		const FLink* Link = nullptr;
		bool bShow = true;
	};
	/** edit, copy or insert */
	FString Kind, Search, Heading;
	TArray<FField> Fields;
	TSharedPtr<FJsonObject> Identity;
	/** The panel in front of the form: the field whose key is looked up, or whose JSON is open. */
	int32 Lookup = INDEX_NONE, Document = INDEX_NONE;
	TArray<FString> Matches;
	FString LookupTitle, LookupSearch;
	bool bReading = false;

	TSharedPtr<FJsonTree> Tree;
	FString Raw, NewKind;
	TArray<FString> History;
	bool bRaw = false, bDirty = false;

	FField* Field(int32 Column) { return Fields.FindByPredicate([Column](const FField& Item) { return Item.Column == Column; }); }
};

namespace
{
	FString ValueId(int32 Column) { return FString::Printf(TEXT("#dbValue%d"), Column); }
	FString ModeId(int32 Column) { return FString::Printf(TEXT("#dbMode%d"), Column); }
	/** The column in "#dbValue12", or INDEX_NONE for another control. */
	int32 Place(const FString& Id, const TCHAR* Start) { return Id.StartsWith(Start, ESearchCase::CaseSensitive) ? FCString::Atoi(*Id.RightChop(FCString::Strlen(Start))) : INDEX_NONE; }
}

bool FFileGuest::ActOnRow(const FString& Name, const FString& Id, const FString& Sub)
{
	if (!bReady || Table().bView) return true;
	if (Name == TEXT("dbRowNew") || Name == TEXT("dbRowEdit") || Name == TEXT("dbRowDuplicate"))
	{
		if (Name != TEXT("dbRowNew") && !CanEdit()) W.Fail(TEXT("This row has no usable key or rowid."));
		else ShowRowForm(Name, Id);
		return true;
	}
	if (Name == TEXT("dbRowDelete"))
	{
		if (!CanEdit()) { W.Fail(TEXT("This row has no usable key or rowid.")); return true; }
		W.Modal(TEXT("Delete row · ") + Now.View.Table, {Pre(RowName(*Picked())), Notice(TEXT("Deleting this row in the working copy also runs its triggers and foreign key actions."), TEXT("warn")),
			Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("dbRowConfirmDelete"), TEXT("Delete row"), TEXT("trash"), TEXT("danger"))})});
		return true;
	}
	if (Name == TEXT("dbRowConfirmDelete"))
	{
		if (CanEdit()) Edit(TEXT("Delete row · ") + Now.View.Table, Json({{TEXT("row"), Json({{TEXT("table"), Now.View.Table}, {TEXT("mode"), TEXT("delete")}, {TEXT("identity"), Picked()->Identity.ToSharedRef()}})}}), Now.View.Table);
		return true;
	}
	if (!Form) return true;
	if (Name == TEXT("dbRowSave")) SaveRow();
	else if (Name == TEXT("dbRowJson")) OpenTree(FCString::Atoi(*Id));
	else if (Name == TEXT("dbRowLookup"))
	{
		Form->Lookup = FCString::Atoi(*Id);
		Form->LookupSearch.Reset();
		DrawLookup();
		return ActOnRow(TEXT("dbRowFind"), Id, {});
	}
	else if (Name == TEXT("dbRowFind"))
	{
		const auto* Field = Form->Field(Form->Lookup);
		if (!Field || !Field->Link) return true;
		if (W.Find(TEXT("#dbLookup"))) Form->LookupSearch = W.Value(TEXT("#dbLookup"));
		const auto Request = Ask({{TEXT("target"), Field->Link->Target}, {TEXT("search"), Form->LookupSearch}});
		if (!Field->Link->To.IsEmpty()) Request->SetStringField(TEXT("column"), Field->Link->To);
		Form->bReading = true;
		W.RedrawPart(TEXT("matches"));
		Send(TEXT("db form"), TEXT("db_lookup"), Request, [this](const FJsonObject& Reply)
		{
			if (!Form || Form->Lookup == INDEX_NONE) return;
			Form->bReading = false;
			Form->Matches = Strings(Reply, TEXT("keys"));
			W.RedrawPart(TEXT("matches"));
		});
	}
	else if (Name == TEXT("dbRowPick"))
	{
		auto* Field = Form->Field(Form->Lookup);
		const int32 Match = FCString::Atoi(*Sub);
		if (!Field || !Form->Matches.IsValidIndex(Match)) return true;
		if (Form->Matches[Match].Contains(TEXT("\n"))) { W.Fail(TEXT("This field cannot represent the selected key exactly. Use Edit SQL.")); return true; }
		Field->Value = Form->Matches[Match];
		Field->Mode = TEXT("value");
		Form->Lookup = INDEX_NONE;
		DrawRowForm();
		W.Focus(ValueId(Field->Column));
	}
	else if (Name == TEXT("dbRowBack")) { Form->Lookup = Form->Document = INDEX_NONE; DrawRowForm(); }
	else if (Form->Document != INDEX_NONE) ActOnTree(Name, Id);
	return true;
}

void FFileGuest::ShowRowForm(const FString& Action, const FString& Column)
{
	const bool bEdit = Action == TEXT("dbRowEdit"), bCopy = Action == TEXT("dbRowDuplicate");
	const FRow* Old = bEdit || bCopy ? Picked() : nullptr;
	const FRelation& Of = Table();
	Form = MakeShared<FRowForm>();
	Form->Kind = bEdit ? TEXT("edit") : bCopy ? TEXT("copy") : TEXT("insert");
	if (Old) Form->Identity = Old->Identity;
	for (int32 I = 0; I < Of.Columns.Num(); ++I)
	{
		const FColumn& Info = Of.Columns[I];
		if (Info.Hidden || (Old && Old->Omitted.Contains(I))) continue;
		auto& Field = Form->Fields.AddDefaulted_GetRef();
		Field.Column = I;
		Field.Type = Info.Type != TEXT("JSON") && (Info.Declared.IsEmpty() || Info.Declared.Equals(TEXT("ANY"), ESearchCase::IgnoreCase)) ? FString(TEXT("TEXT")) : Info.Type;
		const bool bAuto = Info.Name.Equals(Of.Alias, ESearchCase::CaseSensitive) && !Of.Alias.IsEmpty(), bNullable = !Info.bRequired && !bAuto;
		const bool bNull = !Old || !Old->Values[I], bUseDefault = !bEdit && (bAuto || (!bCopy && Info.bDefault));
		Field.Mode = bUseDefault ? TEXT("default") : bNull && bNullable ? TEXT("null") : TEXT("value");
		Field.Value = bUseDefault || bNull ? (Field.Type == TEXT("BOOLEAN") && !bUseDefault ? FString(TEXT("0")) : FString()) : *Old->Values[I];
		Field.OldMode = Field.Mode;
		Field.OldValue = Field.Value;
		Field.Modes = {{TEXT("value"), TEXT("Value")}};
		if (bNullable || (bEdit && bNull)) Field.Modes.Emplace(TEXT("null"), TEXT("NULL"));
		if (!bEdit && (bAuto || Info.bDefault)) Field.Modes.Emplace(TEXT("default"), bAuto ? TEXT("Auto ID") : TEXT("Default"));
		const auto* Link = Of.Links.FindByPredicate([&Info](const FLink& Item) { return Item.From.Equals(Info.Name, ESearchCase::CaseSensitive); });
		// A key of several columns has to be chosen as a whole.
		if (Link && Field.Type != TEXT("BLOB") && Of.Links.FilterByPredicate([Link](const FLink& Item) { return Item.Id == Link->Id; }).Num() == 1) Field.Link = Link;
	}
	DrawRowForm();
	if (Column.IsEmpty() || !Form->Field(FCString::Atoi(*Column))) return;
	const int32 At = FCString::Atoi(*Column);
	if (Form->Field(At)->Type == TEXT("JSON")) OpenTree(At);
	else W.Focus(ValueId(At));
}

void FFileGuest::DrawRowForm()
{
	const FRelation& Of = Table();
	const bool bEdit = Form->Kind == TEXT("edit"), bCopy = Form->Kind == TEXT("copy");
	Form->Heading = FString(bEdit ? TEXT("Edit row") : bCopy ? TEXT("Duplicate row") : TEXT("Add row")) + TEXT(" · ") + Of.Name;
	const auto Lines = [this, &Of, bCopy]() -> FWidget
	{
		FItems Result;
		for (int32 I = 0; I < Of.Columns.Num(); ++I)
		{
			const FColumn& Info = Of.Columns[I];
			auto* Field = Form->Field(I);
			if (!Form->Search.IsEmpty() && !(Info.Name + TEXT(" ") + Info.Type).Contains(Form->Search)) continue;
			const auto* Link = Of.Links.FindByPredicate([&Info](const FLink& Item) { return Item.From.Equals(Info.Name, ESearchCase::CaseSensitive); });
			FItems Name;
			if (Info.Key) Name.Add(Ic(TEXT("key"), TEXT("gold"), 13));
			Name.Add(Clip(Text(Info.Name)));
			const FString Kind = (Field ? Field->Type : Info.Type) + (Info.bRequired ? TEXT(" · required") : TEXT("")) + (Link ? TEXT(" → ") + Link->Target + (Link->To.IsEmpty() ? FString() : TEXT(".") + Link->To) : FString());
			const FWidget Head = Bar({Clip(Row(Name, 4)), Text(Kind, TEXT("mute tiny"))});
			if (!Field)
			{
				const FRow* Old = Form->Kind == TEXT("insert") ? nullptr : Picked();
				Result.Add(Col({Head, Row({Tag(Info.Hidden ? TEXT("Generated") : bCopy ? TEXT("Copied in SQLite") : TEXT("Preserved")), Clip(Mono(Old && Old->Values.IsValidIndex(I) ? Old->Values[I].Get({}) : FString()))})}));
				continue;
			}
			const bool bAuto = Info.Name.Equals(Of.Alias, ESearchCase::CaseSensitive) && !Of.Alias.IsEmpty();
			FInput Look;
			Look.Label = Info.Name;
			Look.Hint = bAuto ? TEXT("Assigned by SQLite") : Info.bDefault ? TEXT("Default ") + Info.Default : Field->Type == TEXT("BLOB") ? TEXT("Hex byte pairs") : Field->Type == TEXT("JSON") ? TEXT("Object, array or scalar") : Field->Type;
			if (Field->Mode != TEXT("value")) Look.Class = TEXT("faint");
			const FString Id = ValueId(I);
			const FWidget Control = Field->Type == TEXT("BOOLEAN") ? Select(Id, {{TEXT("0"), TEXT("False")}, {TEXT("1"), TEXT("True")}}, Field->Value.IsEmpty() ? FString(TEXT("0")) : Field->Value, Look)
				: Field->Type == TEXT("INTEGER") || Field->Type == TEXT("REAL") ? Number(Id, Field->Value, Look) : Field->Type == TEXT("BLOB") ? Input(Id, Field->Value, Look)
				: TextArea(Id, Field->Value, Field->Type == TEXT("JSON") ? 2 : Field->Value.Contains(TEXT("\n")) ? 3 : 1, Look);
			FItems Line = {Grow(Control)};
			if (Field->Type == TEXT("JSON")) Line.Add(Btn(FString::Printf(TEXT("dbRowJson:%d"), I), TEXT("Tree"), TEXT("json"), TEXT(""), TEXT("Edit ") + Info.Name + TEXT(" as a tree")));
			if (Field->Link) Line.Add(Btn(FString::Printf(TEXT("dbRowLookup:%d"), I), {}, TEXT("link"), TEXT(""), TEXT("Choose ") + Info.Name + TEXT(" from ") + Field->Link->Target));
			FInput ModeLook;
			ModeLook.Label = TEXT("Mode for ") + Info.Name;
			if (Field->Modes.Num() > 1) Line.Add(Fixed(Select(ModeId(I), Field->Modes, Field->Mode, ModeLook), 92));
			Result.Add(Col({Head, Row(Line, 5)}));
		}
		return Col(Result, 11);
	};
	FItems Body = {P(FString(bCopy ? TEXT("Choose a new key or change the unique values. ") : TEXT("")) + TEXT("Typing switches a field to Value. Choose NULL for a missing value. ") +
		(bEdit ? TEXT("Only edited cells will be written.") : TEXT("Default lets SQLite supply a value.")), TEXT("small mute"))};
	if (Of.Columns.Num() > 5)
		Body.Add(Bar({Window::Find(TEXT("#dbFilterRow"), TEXT("Find a column"), Form->Search), W.Live(TEXT("row fields count"), [this, &Of]
		{
			int32 Visible = 0;
			for (const FColumn& Item : Of.Columns) Visible += Form->Search.IsEmpty() || (Item.Name + TEXT(" ") + Item.Type).Contains(Form->Search);
			return Mute(Visible == Of.Columns.Num() ? FString::Printf(TEXT("%d columns"), Visible) : FString::Printf(TEXT("%d of %d columns"), Visible, Of.Columns.Num()));
		})}));
	Body.Add(SNew(SBox).MaxDesiredHeight(W.Height * .5f)[Scroll(TEXT("row fields ") + Of.Name, Pad(FMargin(2, 5, 10, 5), W.Live(TEXT("row fields"), Lines)))]);
	Body.Add(ModalBtns(TEXT("dbRowSave"), bEdit ? TEXT("Save row") : TEXT("Add row")));
	W.Modal(Form->Heading, {Col(Body)}, TEXT("wide"));
}

/** True when the control belongs to the form. */
bool FFileGuest::RowInput(const FString& Id, const FString& Value, bool bDone)
{
	if (Id == TEXT("#dbFilterRow"))
	{
		if (Form->Search == Value) return true;
		Form->Search = Value;
		W.RedrawPart(TEXT("row fields"));
		W.RedrawPart(TEXT("row fields count"));
		return true;
	}
	if (Id == TEXT("#dbLookup")) { Form->LookupSearch = Value; return true; }
	if (Id == TEXT("#dbRawText"))
	{
		Form->Raw = Value;
		W.RedrawPart(TEXT("raw problem"));
		return true;
	}
	if (Id == TEXT("#dbKey") || Id == TEXT("#jVal") || Id == TEXT("bind:jBool")) { Form->bDirty |= !bDone; return true; }
	if (Id == TEXT("bind:dbType"))
	{
		Form->NewKind = Value;
		Form->bDirty = true;
		W.RedrawPart(TEXT("json value"));
		return true;
	}
	if (auto* Field = Form->Field(Place(Id, TEXT("#dbMode"))))
	{
		Field->Mode = Value;
		W.RedrawPart(TEXT("row fields"));
		return true;
	}
	auto* Field = Form->Field(Place(Id, TEXT("#dbValue")));
	if (!Field) return false;
	if (Field->Value.Equals(Value, ESearchCase::CaseSensitive)) return true;
	Field->Value = Value;
	if (Field->Mode == TEXT("value")) return true;
	Field->Mode = TEXT("value"); // Typing chooses it.
	W.SetValue(ModeId(Field->Column), Field->Mode);
	return true;
}

void FFileGuest::SaveRow()
{
	const auto Set = MakeShared<FJsonObject>();
	TArray<FString> Defaults;
	const bool bInsert = Form->Kind == TEXT("insert");
	for (const auto& Field : Form->Fields)
	{
		const FString& Name = Table().Columns[Field.Column].Name;
		if (Field.Mode == TEXT("default")) { Defaults.Add(Name); continue; }
		const bool bChanged = Field.Mode != Field.OldMode || (Field.Mode == TEXT("value") && !Field.Value.Equals(Field.OldValue, ESearchCase::CaseSensitive));
		if (!bChanged && !bInsert) continue;
		if (Field.Mode == TEXT("null")) Set->SetField(Name, MakeShared<FJsonValueNull>());
		else Set->SetObjectField(Name, Json({{TEXT("kind"), Field.Type}, {TEXT("text"), Field.Value}}));
	}
	if (Form->Kind == TEXT("edit") && Set->Values.IsEmpty()) { W.CloseModal(); Form.Reset(); return; }
	const auto Request = Json({{TEXT("table"), Now.View.Table}, {TEXT("mode"), Form->Kind}, {TEXT("set"), Set}, {TEXT("default"), Defaults}});
	if (Form->Identity) Request->SetObjectField(TEXT("identity"), Form->Identity);
	Edit(FString(bInsert ? TEXT("Add") : Form->Kind == TEXT("copy") ? TEXT("Duplicate") : TEXT("Edit")) + TEXT(" row · ") + Now.View.Table, Json({{TEXT("row"), Request}}), Now.View.Table);
}

void FFileGuest::DrawLookup()
{
	const auto* Field = Form->Field(Form->Lookup);
	if (!Field || !Field->Link) { W.Fail(TEXT("Referenced key unavailable.")); return; }
	const FRelation* Target = Relations.FindByPredicate([Field](const FRelation& Item) { return Item.Name.Equals(Field->Link->Target, ESearchCase::IgnoreCase); });
	const FString Name = (Target ? Target->Name : Field->Link->Target) + TEXT(".") + (!Field->Link->To.IsEmpty() ? Field->Link->To : Target && !Target->Keys.IsEmpty() ? Target->Keys[0] : FString());
	const int32 At = Form->Lookup;
	W.Modal(Form->Heading, {Col({
		Bar({Btn(TEXT("dbRowBack"), TEXT("Row"), TEXT("left")), Clip(Text(Name, TEXT("bold"))), Window::Find(TEXT("#dbLookup"), TEXT("Find a key"), Form->LookupSearch), Btn(FString::Printf(TEXT("dbRowFind:%d"), At), TEXT("Find"), TEXT("search"), TEXT(""))}),
		SNew(SBox).MaxDesiredHeight(W.Height * .5f)[Scroll(TEXT("matches"), W.Live(TEXT("matches"), [this, At]() -> FWidget
		{
			if (!Form || Form->bReading) return Mute(TEXT("Reading keys…"));
			FItems Lines;
			for (int32 I = 0; I < Form->Matches.Num(); ++I)
				Lines.Add(Btn(FString::Printf(TEXT("dbRowPick:%d:%d"), At, I), Form->Matches[I], TEXT("key"), TEXT("navline")));
			if (Lines.IsEmpty()) Lines.Add(P(TEXT("No matching keys."), TEXT("mute")));
			Lines.Add(P(TEXT("Up to 100 matches. Use Edit SQL for binary keys or text with zero bytes or carriage returns."), TEXT("mute small")));
			return Col(Lines);
		}))]})}, TEXT("wide"));
}

// ---- One JSON field as a tree ----

void FFileGuest::OpenTree(int32 Column)
{
	auto* Field = Form->Field(Column);
	if (!Field) return;
	const FColumn& Info = Table().Columns[Column];
	// A default such as '{"a":1}' is offered as its text. Any other one is an expression that only SQLite can compute.
	FString Example = TEXT("{}");
	if (Info.Default.Len() > 1 && Info.Default.StartsWith(TEXT("'")) && Info.Default.EndsWith(TEXT("'"))) Example = Info.Default.Mid(1, Info.Default.Len() - 2).Replace(TEXT("''"), TEXT("'"));
	Form->Document = Column;
	Form->Raw = Field->Mode == TEXT("value") ? Field->Value : Field->Mode == TEXT("null") ? FString(TEXT("null")) : Example;
	Form->History.Reset();
	Form->NewKind.Reset();
	Form->bDirty = false;
	const auto Tree = MakeShared<FJsonTree>();
	Tree->Root = Info.Name;
	Tree->Act = TEXT("dbRowJ");
	Form->Tree = Tree;
	FString Error;
	Form->bRaw = !Tree->Doc.Read(Form->Raw, Error);
	DrawTree();
}

void FFileGuest::DrawTree()
{
	const auto* Field = Form->Field(Form->Document);
	const FString Name = Table().Columns[Form->Document].Name;
	const bool bRaw = Form->bRaw;
	FItems Head = {Clip(Text(Name, TEXT("mono bold"))), Seg({Btn(TEXT("dbRowTree"), TEXT("Tree"), TEXT("schema"), bRaw ? TEXT("clear") : TEXT("active")), Btn(TEXT("dbRowRaw"), TEXT("Raw"), TEXT("code"), bRaw ? TEXT("active") : TEXT("clear"))}), Grow()};
	if (bRaw) Head.Add(Btn(TEXT("dbRowFormat"), TEXT("Format"), TEXT("code")));
	else Head.Append({Btn(TEXT("dbRowExpand"), TEXT("Expand all")), Btn(TEXT("dbRowCollapse"), TEXT("Collapse"))});
	Head.Add(Btn(TEXT("dbRowUndo"), {}, TEXT("undo"), TEXT("clear"), TEXT("Undo field edit"), Form->History.IsEmpty()));
	FItems Body = {Row(Head)};
	if (bRaw)
	{
		FInput Look;
		Look.Class = TEXT("sql json");
		Look.Label = TEXT("Raw JSON");
		Body.Append({Fixed(TextArea(TEXT("#dbRawText"), Form->Raw, 10, Look), W.Height * .37f), W.Live(TEXT("raw problem"), [this]() -> FWidget
		{
			JsonText::FDocument Doc;
			FString Error;
			return !Form || Doc.Read(Form->Raw, Error) ? None() : P(Error, TEXT("red small"));
		})});
	}
	else
	{
		Body.Add(Fixed(W.Live(TEXT("row tree"), [this]() -> FWidget { return Form && Form->Tree ? JsonLines(Form->Tree.ToSharedRef(), TEXT("#dbTree")) : None(); }), W.Height * .3f));
		const FJsonTree& Tree = *Form->Tree;
		const int32 At = Tree.Doc.Find(Tree.Path);
		if (At != INDEX_NONE)
		{
			const auto& Item = Tree.Doc.Node(At);
			const FString Where = JsonText::PathText(Tree.Path), Line = LexToString(Tree.Chosen());
			FItems Tools = {Clip(Text(Where, TEXT("mono gold"))), Grow()};
			if (Item.IsContainer()) Tools.Add(Btn(TEXT("dbRowJAdd:") + Line, Item.Kind == JsonText::EKind::Array ? TEXT("Add item") : TEXT("Add key"), TEXT("plus"), TEXT("")));
			if (!Tree.Path.IsEmpty() && Item.KeyStart == INDEX_NONE)
				Tools.Append({Btn(TEXT("dbRowUp"), {}, TEXT("up"), TEXT("clear"), TEXT("Move up"), !Item.Index), Btn(TEXT("dbRowDown"), {}, TEXT("down"), TEXT("clear"), TEXT("Move down"), Item.Next == INDEX_NONE)});
			Body.Add(Row(Tools));
			Body.Add(W.Live(TEXT("json value"), [this]() -> FWidget
			{
				const FJsonTree& Shown = *Form->Tree;
				const int32 Node = Shown.Doc.Find(Shown.Path);
				if (Node == INDEX_NONE) return None();
				const auto& Value = Shown.Doc.Node(Node);
				const FString Was = JsonText::KindName(Value.Kind), Kind = Form->NewKind.IsEmpty() ? Was : Form->NewKind;
				FInput KeyLook, TypeLook;
				KeyLook.Label = TEXT("Key");
				TypeLook.Label = TEXT("Value type");
				FItems Line;
				if (Value.KeyStart != INDEX_NONE) Line.Add(Grow(JsonWords(TEXT("#dbKey"), Shown.Path.Last().Name, KeyLook, true)));
				Line.Append({Select(TEXT("bind:dbType"), JsonKinds(), Kind, TypeLook), Grow(JsonValue(Kind, Kind == Was ? Shown.Doc.Raw(Node) : JsonBlank(Kind), Kind == Was ? Value.Count : 0, TEXT("#jVal"))),
					Btn(TEXT("dbRowJUpdate"), TEXT("Update value"), TEXT("check"), TEXT(""))});
				return Row(Line);
			}));
		}
	}
	const FString Words = Field->Mode == TEXT("value") ? FString(TEXT("Save the row to apply this field.")) : TEXT("Use JSON replaces ") + FString(Field->Mode == TEXT("null") ? TEXT("SQL NULL") : TEXT("the SQLite default")) + TEXT(" with explicit JSON.");
	Body.Add(Row({Btn(TEXT("dbRowBack"), TEXT("Cancel field"), TEXT("left")), Grow(Text(Words, TEXT("mute small"))), Btn(TEXT("dbRowUseJson"), TEXT("Use JSON"), TEXT("check"), TEXT("primary"))}));
	W.Modal(Form->Heading, {Col(Body)}, TEXT("wide"));
}

void FFileGuest::ActOnTree(const FString& Name, const FString& Id)
{
	using namespace JsonText;
	FJsonTree& Tree = *Form->Tree;
	const auto Take = [this, &Tree](const FString& New, const FPath& Path)
	{
		FString Error;
		const FString Old = Form->Raw;
		if (!Tree.Doc.Read(New, Error)) { W.Fail(Error); return false; }
		if (!New.Equals(Old, ESearchCase::CaseSensitive)) Form->History.Add(Old);
		if (Form->History.Num() > 30) Form->History.RemoveAt(0);
		Form->Raw = New;
		Tree.Path = Path;
		Form->NewKind.Reset();
		Form->bDirty = false;
		return true;
	};
	if (Name == TEXT("dbRowUndo"))
	{
		if (Form->History.IsEmpty()) return;
		Form->Raw = Form->History.Pop();
		Tree.Path.Reset();
		Form->NewKind.Reset();
		Form->bDirty = false;
		FString Error;
		Form->bRaw |= !Tree.Doc.Read(Form->Raw, Error);
		DrawTree();
		return;
	}
	const FPath Before = Tree.Path;
	FPath Target = Tree.Place(Id);
	// A value that is typed but not taken over belongs to what the user wants to keep.
	if (Form->bRaw) { const FString Typed = Form->Raw; Form->Raw = Form->Tree->Doc.GetText().IsEmpty() ? Typed : Form->Tree->Doc.GetText(); if (!Take(Typed, {})) { Form->Raw = Typed; return; } }
	else if (Form->bDirty)
	{
		FString New;
		FPath Path;
		const int32 Node = Tree.Doc.Find(Tree.Path);
		if (Node == INDEX_NONE || !JsonUpdated(W, Tree, Form->NewKind.IsEmpty() ? FString(KindName(Tree.Doc.Node(Node).Kind)) : Form->NewKind, TEXT("#jVal"), TEXT("#dbKey"), New, Path) || !Take(New, Path)) return;
		// A command for a line meant one of the old lines. The key changed, and with it their order.
		if (Before != Tree.Path && Name != TEXT("dbRowJUpdate") && (Name.StartsWith(TEXT("dbRowJ")) || Name == TEXT("dbRowUp") || Name == TEXT("dbRowDown"))) { DrawTree(); return; }
	}
	if (Name == TEXT("dbRowUseJson"))
	{
		auto* Field = Form->Field(Form->Document);
		Field->Value = Form->Raw;
		Field->Mode = TEXT("value");
		Form->Document = INDEX_NONE;
		DrawRowForm();
		W.Focus(ValueId(Field->Column));
		return;
	}
	if (Name == TEXT("dbRowRaw") || Name == TEXT("dbRowTree")) Form->bRaw = Name == TEXT("dbRowRaw");
	else if (Name == TEXT("dbRowFormat")) Take(Tree.Doc.Formatted(true), {});
	else if (Name == TEXT("dbRowExpand") || Name == TEXT("dbRowCollapse")) { Tree.Fold(Name == TEXT("dbRowCollapse")); Tree.Path.Reset(); }
	else if (Name == TEXT("dbRowJSelect")) { Tree.Path = Target; Form->NewKind.Reset(); }
	else if (Name == TEXT("dbRowJFold"))
	{
		Tree.Toggle(Target);
		if (Tree.Folded.Contains(PathText(Target))) Tree.Path = Target;
	}
	else if (const int32 At = Tree.Doc.Find(Target); At != INDEX_NONE && Name != TEXT("dbRowJUpdate"))
	{
		const JsonText::FNode& Item = Tree.Doc.Node(At);
		if (Name == TEXT("dbRowJAdd") && Item.IsContainer())
		{
			FStep Step = Item.Kind == EKind::Array ? FStep(Item.Count) : FStep(TEXT("new_key"));
			for (int32 N = 2; Step.Index == INDEX_NONE && Tree.Doc.Child(At, Step) != INDEX_NONE; ++N) Step.Name = FString::Printf(TEXT("new_key_%d"), N);
			Tree.Folded.Remove(PathText(Target));
			FPath Path = Target;
			Path.Add(Step);
			Take(Tree.Doc.Added(At, Step.Name, TEXT("\"\"")), Path);
			DrawTree();
			W.Focus(Step.Index == INDEX_NONE ? TEXT("#dbKey") : TEXT("#jVal"));
			return;
		}
		if (!Target.IsEmpty())
		{
			FPath Path = Target;
			if (Name == TEXT("dbRowJDelete")) { Path.Pop(); Take(Tree.Doc.Removed(At), Path); }
			else if (Name == TEXT("dbRowJCopy"))
			{
				FStep& Last = Path.Last();
				if (Last.Index != INDEX_NONE) ++Last.Index;
				else do Last.Name += TEXT("_copy"); while (Tree.Doc.Child(Item.Parent, Last) != INDEX_NONE);
				Take(Tree.Doc.Copied(At, Last.Name), Path);
			}
			else if (Name == TEXT("dbRowUp") || Name == TEXT("dbRowDown"))
			{
				const int32 Other = Item.Index + (Name == TEXT("dbRowUp") ? -1 : 1);
				if (Path.Last().Index == INDEX_NONE || Other < 0 || Other >= Tree.Doc.Node(Item.Parent).Count) return;
				Path.Last().Index = Other;
				Take(Tree.Doc.Moved(Name == TEXT("dbRowUp") ? Tree.Doc.Child(Item.Parent, FStep(Other)) : At), Path);
			}
		}
	}
	DrawTree();
}
}
