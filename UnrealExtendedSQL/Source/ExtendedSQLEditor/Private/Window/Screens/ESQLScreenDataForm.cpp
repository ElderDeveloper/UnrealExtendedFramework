// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenData.h"

#include "ESQLExtensions.h"
#include "ESQLScreenDataLooks.h"
#include "Internationalization/Regex.h"
#include "SESQLStudio.h"
#include "Widgets/Layout/SBox.h"
#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window
{
namespace
{
	/** A longer list of rows is searched in a dialog. */
	constexpr int32 LongList = 500;

	bool Same(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }

	/** The storage type of a column's values. Empty for a column that takes any. */
	FString StorageOf(const FString& Type)
	{
		if (Type == TEXT("INTEGER") || Type == TEXT("BOOLEAN")) return TEXT("integer");
		if (Type == TEXT("TEXT") || Type == TEXT("JSON")) return TEXT("text");
		return Type == TEXT("REAL") ? TEXT("real") : Type == TEXT("BLOB") ? TEXT("blob") : FString();
	}

	bool IsReal(const FString& Text)
	{
		static const FRegexPattern Pattern(TEXT("^[+-]?([0-9]+\\.?[0-9]*|\\.[0-9]+)([eE][+-]?[0-9]+)?$"));
		return FRegexMatcher(Pattern, Text).FindNext() && FMath::IsFinite(FCString::Atod(*Text));
	}

	/** An INTEGER as the tool writes it. False with a reason in the words of the HTML editor. */
	bool ReadInteger(const FString& Typed, const FString& Name, FString& Out, FString& Error)
	{
		static const FRegexPattern Whole(TEXT("^[+-]?[0-9]+$"));
		const FString Text = Typed.TrimStartAndEnd();
		if (FRegexMatcher(Whole, Text).FindNext())
		{
			FString Digits = Text;
			const bool bMinus = Digits.StartsWith(TEXT("-"));
			if (bMinus || Digits.StartsWith(TEXT("+"))) Digits.RightChopInline(1);
			while (Digits.Len() > 1 && Digits[0] == '0') Digits.RightChopInline(1);
			Out = (bMinus && Digits != TEXT("0") ? TEXT("-") : TEXT("")) + Digits;
			if (LexToString(FCString::Strtoi64(*Out, nullptr, 10)) == Out) return true;
			Error = TEXT("Enter a signed 64-bit integer for ") + Name + TEXT(".");
			return false;
		}
		const double Number = IsReal(Text) ? FCString::Atod(*Text) : .5;
		if (Number == FMath::FloorToDouble(Number) && FMath::Abs(Number) <= 9007199254740991.) { Out = LexToString(int64(Number)); return true; }
		Error = TEXT("Enter a valid INTEGER for ") + Name + TEXT(".");
		return false;
	}

	FString Limits(const FColumnInfo& Column)
	{
		if (!Column.Min.IsEmpty() && !Column.Max.IsEmpty()) return TEXT(" · ") + Column.Min + TEXT(" to ") + Column.Max;
		return !Column.Min.IsEmpty() ? TEXT(" · at least ") + Column.Min : !Column.Max.IsEmpty() ? TEXT(" · at most ") + Column.Max : FString();
	}

	/** Tables whose names stand in the text of a view. Words in quotes, texts and comments do not count. */
	TArray<FString> Sources(const FProject& Project, const FString& Sql)
	{
		FString Text;
		for (int32 I = FMath::Max(0, Sql.Find(TEXT(" AS "))); I < Sql.Len(); ++I)
		{
			if (Sql[I] == '\'') { while (++I < Sql.Len() && Sql[I] != '\'') {} Text += ' '; continue; }
			if (Sql[I] == '-' && Sql.Mid(I, 2) == TEXT("--")) while (I < Sql.Len() && Sql[I] != '\n') ++I;
			if (I < Sql.Len()) Text += FChar::IsAlnum(Sql[I]) || Sql[I] == '_' ? Sql[I] : TCHAR(' ');
		}
		TArray<FString> Words, Result;
		Text.ParseIntoArrayWS(Words);
		for (const FTableInfo& Table : Project.Tables) if (Words.Contains(Table.Name)) Result.Add(Table.Name);
		return Result;
	}

	/** A gold point behind the title of a field that differs from the stored row. */
	class SChangedDot final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SChangedDot) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&, const TSharedRef<FRowForm>& Form, int32 Index)
		{
			SetToolTipText(FText::FromString(TEXT("Not applied yet")));
			SetVisibility(TAttribute<EVisibility>::CreateLambda([Weak = TWeakPtr<FRowForm>(Form), Index]
			{
				const auto Owner = Weak.Pin();
				return Owner && Owner->Fields.IsValidIndex(Index) && Owner->Fields[Index].Old && Owner->Fields[Index].IsChanged() ? EVisibility::Visible : EVisibility::Hidden;
			}));
			ChildSlot[Dot(TEXT("gold"), 6)];
		}
	};
}

// The form

bool FRowForm::FField::IsChanged() const
{
	return bNull != bStartNull || (!bNull && (!Same(Text, StartText) || (HasKind() && Kind != StartKind)));
}

bool FRowForm::FField::Fits(const FString& Storage) const { return Storage == TEXT("null") || Storage == StorageOf(Column.Type); }

const FJsonObject* FRowForm::FField::Spec() const
{
	const auto Found = Column.Json ? Member(*Column.Json, TEXT("meta")) : nullptr;
	return Found.Get();
}

FString FRowForm::FField::Special() const { return Spec() ? Str(*Spec(), TEXT("type")) : FString(); }

void FRowForm::Start(FField& Field, const TSharedPtr<FJsonObject>& Cell)
{
	Field.Old = Cell;
	Field.bNull = !Cell || Window::IsNull(*Cell);
	Field.Kind = Field.bNull ? StorageOf(Field.Column.Type) : Str(*Cell, TEXT("type"));
	if (Field.Kind.IsEmpty()) Field.Kind = TEXT("text");
	// An absent value offers the default when somebody clears NULL.
	Field.Text = !Field.bNull ? Str(*Cell, TEXT("value")) : Field.Column.bDefault ? Field.Column.Default : Field.Column.Type == TEXT("JSON") ? FString(TEXT("{}")) : FString();
	if (Field.Column.Type == TEXT("BOOLEAN") && Field.Text.IsEmpty()) Field.Text = TEXT("0");
	Field.StartText = Field.Text;
	Field.StartKind = Field.Kind;
	Field.bStartNull = Field.bNull;
}

void FRowForm::Open(const FTableInfo& Info, const FDataRows& Rows, const FCells& Cells, const FCells& NewKey)
{
	Table = Info.Name;
	Key = NewKey;
	Fields.Reset();
	for (const FColumnInfo& Column : Info.Columns)
	{
		const int32 Place = Rows.Columns.IndexOfByKey(Column.Name);
		if (!Cells.IsValidIndex(Place)) continue; // The rows are older than the design for a moment.
		FField& Field = Fields.AddDefaulted_GetRef();
		Field.Column = Column;
		Start(Field, Cells[Place]->AsObject());
		if (FString Shown, Note; Field.Special() == TEXT("extension") && !Field.bNull && Rows.Page && FESQLExtensions::ShowCell(*Rows.Page, Table, Column.Name, *Field.Old, Shown, Note))
			Field.Text = Field.StartText = Shown;
	}
}

void FRowForm::Rebase(const FDataRows& Rows, const FCells& Cells)
{
	for (FField& Field : Fields)
	{
		const int32 Place = Rows.Columns.IndexOfByKey(Field.Column.Name);
		if (!Cells.IsValidIndex(Place)) continue;
		const FField Mine = Field;
		Start(Field, Cells[Place]->AsObject());
		if (!Mine.IsChanged()) continue;
		Field.Text = Mine.Text;
		Field.Kind = Mine.Kind;
		Field.bNull = Mine.bNull;
	}
}

FRowForm::FField* FRowForm::Find(const FString& Column)
{
	return Fields.FindByPredicate([&Column](const FField& Item) { return Same(Item.Column.Name, Column); });
}

bool FRowForm::IsChanged() const { return Fields.ContainsByPredicate([](const FField& Item) { return Item.IsChanged(); }); }

TSharedPtr<FJsonObject> FRowForm::Value(const FField& Field, const FDataRows& Rows, FString& Error) const
{
	const FString& Name = Field.Column.Name;
	if (Field.bNull)
	{
		if (Field.IsNullable()) return Cell(TEXT("null"), FString());
		Error = Name + TEXT(" needs a value.");
		return nullptr;
	}
	if (Field.Old && !Field.IsChanged()) return Field.Old;
	if (Field.Special() == TEXT("extension"))
	{
		const auto Result = MakeShared<FJsonObject>();
		if (Rows.Page && FESQLExtensions::ReadText(*Rows.Page, Table, Name, Field.Text, false, *Result, Error)) return Result;
		return nullptr;
	}
	const FString Kind = Field.HasKind() ? Field.Kind : StorageOf(Field.Column.Type);
	if (Kind == TEXT("integer"))
	{
		FString Number;
		if (!ReadInteger(Field.Text, Name, Number, Error)) return nullptr;
		return Cell(TEXT("integer"), Number);
	}
	if (Kind == TEXT("real"))
	{
		if (const FString Number = Field.Text.TrimStartAndEnd(); IsReal(Number)) return Cell(TEXT("real"), Number);
		Error = TEXT("Enter a valid REAL for ") + Name + TEXT(".");
		return nullptr;
	}
	if (Kind == TEXT("blob"))
	{
		static const FRegexPattern Pairs(TEXT("^([0-9a-fA-F]{2})*$"));
		if (FRegexMatcher(Pairs, Field.Text).FindNext()) return Cell(TEXT("blob"), Field.Text.ToLower());
		Error = TEXT("Use pairs of hex digits for ") + Name + TEXT(".");
		return nullptr;
	}
	if (Field.Column.bKey && Rows.Keys.Num() == 1 && Field.Text.TrimStartAndEnd().IsEmpty()) // One part of a longer key can be empty.
	{
		Error = TEXT("Enter a primary key for ") + Name + TEXT(".");
		return nullptr;
	}
	return Cell(TEXT("text"), Field.Text);
}

// Drawing

FRowForm* FDataScreen::FormOf(const FString& Mode) const { return Mode == TEXT("entry") ? Entry.Get() : &Form.Get(); }

const FDataScreen::FParent& FDataScreen::ParentOf(const FColumnInfo& Column)
{
	if (ParentsRevision != W.Project.Revision) { Parents.Reset(); ParentsRevision = W.Project.Revision; }
	const FString Id = Column.RefTable + TEXT(".") + Column.RefColumn;
	if (const auto* Known = Parents.Find(Id)) return *Known;
	FParent& Result = Parents.Add(Id);
	const auto* Table = W.Project.Table(Column.RefTable);
	const auto Reply = Table ? W.Call(TEXT("page"), Json({{TEXT("table"), Table->Name}, {TEXT("limit"), LongList}})) : nullptr;
	if (!Reply) return Result;
	Result.Total = Int(*Reply, TEXT("total"));
	const auto Names = Strings(*Reply, TEXT("columns"));
	const FString Label = Str(*Table->Json, TEXT("label"));
	const int32 KeyAt = Names.IndexOfByKey(Column.RefColumn), LabelAt = Label == Column.RefColumn ? INDEX_NONE : Names.IndexOfByKey(Label);
	if (KeyAt == INDEX_NONE || Result.Total > LongList) return Result;
	for (const auto& Line : Items(*Reply, TEXT("rows")))
	{
		const auto& Cells = Line->AsArray();
		const FString Value = Str(*Cells[KeyAt]->AsObject(), TEXT("value"));
		const auto Title = LabelAt == INDEX_NONE ? nullptr : Cells[LabelAt]->AsObject();
		Result.Options.Add({Value, Title && !IsNull(*Title) ? Value + TEXT(" · ") + Str(*Title, TEXT("value")) : Value});
	}
	return Result;
}

FPanel FDataScreen::Details()
{
	Sync();
	if (W.Table.IsEmpty() || !Rows.Problem.IsEmpty()) return {TEXT("Row details")};
	const auto* Table = Info();
	if (const FString Shown = W.Table + TEXT(" ") + (Table ? KeyName(W.Key) : LexToString(Pick)); DrawnRow != Shown)
	{
		DrawnRow = Shown;
		W.Remember(Table ? TEXT("scroll details Row details") : TEXT("scroll details Derived view"), TEXT("0"), false);
	}
	if (!Rows.Matched)
		return {TEXT("Row details"), {Blank(Rows.Total ? TEXT("Clear the filter to see all rows.") : TEXT("No rows to inspect."),
			{Table ? Btn(TEXT("editTable:") + W.Table, TEXT("Edit table"), TEXT("edit"), TEXT(""), {}, !Table->bManaged) : None()})}};
	if (!Table) return ViewDetails();
	FItems Properties, Relations = {Btn(TEXT("refs"), TEXT("Find references"), TEXT("link"), TEXT("")), Btn(TEXT("rowSchema"), TEXT("View schema"), TEXT("schema"))};
	for (int32 I = 0; I < Form->Fields.Num(); ++I)
	{
		Properties.Add(Property(Form, I));
		const auto& Field = Form->Fields[I];
		if (!Field.Column.RefTable.IsEmpty() && Field.Old && !IsNull(*Field.Old))
			Relations.Add(Btn(TEXT("follow:") + Field.Column.Name, TEXT("Open ") + Field.Column.RefTable + TEXT(" · ") + Str(*Field.Old, TEXT("value")), TEXT("link")));
	}
	if (!Studio::FindPanel(W.Project.Profile, W.Table, true).IsNull()) Relations.Add(Btn(TEXT("tablePanel:row"), TEXT("Row panel"), TEXT("details"), TEXT("")));
	return {TEXT("Row details"), {Picture(), Form->Locked.IsEmpty() ? None() : Inset({Notice(Form->Locked)}), Section(TEXT("Properties"), Properties), Section(TEXT("Relationships"), Relations)},
		RowActions({Btn(TEXT("discardRow"), TEXT("Reset"), TEXT("undo")), Btn(TEXT("applyRecord"), TEXT("Apply row"), TEXT("check"), TEXT("primary"), {}, !IsPending())})};
}

FPanel FDataScreen::ViewDetails()
{
	FItems Values, More = {P(TEXT("Edit the source records to change these results."), TEXT("mute small"))};
	for (const FString& Name : Rows.Columns)
	{
		const auto Value = Rows.Cell(Pick, Name);
		Values.Add(Field(Name, Mono(!Value || IsNull(*Value) ? FString(TEXT("NULL")) : Str(*Value, TEXT("value")))));
	}
	for (const FString& Source : Sources(W.Project, View() ? View()->Sql : FString())) More.Add(Btn(TEXT("browse:") + Source, TEXT("Browse ") + Source, TEXT("table"), TEXT("")));
	More.Add(Btn(TEXT("ddl"), TEXT("View SQL"), TEXT("code"), TEXT("")));
	return {TEXT("Derived view"), {Section(TEXT("Record"), Values), Inset(More)}};
}

/** The picture above the fields, for a table with an image column. */
FWidget FDataScreen::Picture()
{
	const auto* Table = Info();
	const auto* Image = Looks::Find(*Table, TEXT("image"));
	const auto Value = Image ? Rows.Cell(Pick, Image->Name) : nullptr;
	if (!Value) return None();
	const auto Shown = [this](const FString& Column) { const auto Cell = Rows.Cell(Pick, Column); return Cell && !IsNull(*Cell) ? Str(*Cell, TEXT("value")) : FString(); };
	const auto* Title = Looks::Find(*Table, TEXT("title"));
	const auto* Icon = Title && Table->Column(Looks::With(*Title)) ? Table->Column(Looks::With(*Title)) : Looks::Find(*Table, TEXT("icon"));
	const FString Id = KeyName(Rows.Key(Pick)), Label = Shown(Str(*Table->Json, TEXT("label")));
	FItems Legend;
	if (Icon)
	{
		const auto* Tone = Looks::With(*Icon).IsEmpty() ? Icon : Table->Column(Looks::With(*Icon));
		Legend.Add(Looks::Medal(Shown(Icon->Name), Looks::Accent(Tone, Tone ? Shown(Tone->Name) : FString()), 36));
	}
	FFlex Under;
	Under.Ink = Style::Color(TEXT("#c3cfdd"));
	Legend.Add(Clip(Col({Text(Label.IsEmpty() ? Id : Label, TEXT("title white")), Flex({Clip(Text(Id, TEXT("mono small")))}, Under)}, 2)));
	const FString Stored = Str(*Value, TEXT("value"));
	const auto Meta = Member(*Image->Json, TEXT("meta"));
	if (Meta && Str(*Meta, TEXT("type")) == TEXT("asset") && Properties::HoldsPath(*Meta, Stored)) return Looks::Preview(Stored, Legend);
	return Looks::Poster(Looks::Accent(Image, Stored), Legend);
}

FWidget FDataScreen::Property(const TSharedRef<FRowForm>& Owner, int32 Index)
{
	const auto& Field = Owner->Fields[Index];
	const auto& Column = Field.Column;
	const bool bLocked = !Owner->Locked.IsEmpty(), bEntry = Owner->Mode == TEXT("entry");
	TArray<FWidget> Below;
	const FWidget Main = Editor(Owner, Index, Below);
	FItems Line;
	if (Column.Type == TEXT("BOOLEAN") && !Field.HasKind()) Line.Append({Main, Grow()});
	else Line.Add(Grow(Main));
	if (Field.HasKind())
	{
		// Beside the value there would be no room for it.
		FInput Look;
		Look.Label = TEXT("Type of ") + Column.Name;
		Look.bDisabled = bLocked || Field.bNull;
		Below.Add(Select(TEXT("kind:") + Column.Name, {{TEXT("text"), TEXT("TEXT")}, {TEXT("integer"), TEXT("INTEGER")}, {TEXT("real"), TEXT("REAL")}, {TEXT("blob"), TEXT("BLOB")}}, Field.Kind, Look));
	}
	if (Field.IsNullable())
	{
		FInput Look;
		Look.Tip = TEXT("Store SQL NULL");
		Look.Class = TEXT("tiny mono");
		Look.bDisabled = bLocked;
		Line.Add(Check(TEXT("null:") + Column.Name, TEXT("NULL"), Field.bNull, Look));
	}
	FItems Content = {Row(Line, 5)};
	for (const FWidget& Part : Below) Content.Add(Part);
	const FWidget Title = Row({Clip(Text(Column.Title(), TEXT("small"))), Column.bKey ? Ic(TEXT("key"), TEXT("gold"), 13) : !Column.RefTable.IsEmpty() ? Ic(TEXT("link"), TEXT("blue"), 13) : None(),
		StaticCastSharedRef<SWidget>(SNew(SChangedDot, Owner, Index))}, 4);
	const FString Tip = Column.Name + TEXT(" · ") + Column.Type + (Column.bRequired ? TEXT(" · required") : TEXT("")) + Limits(Column) +
		(Column.RefTable.IsEmpty() ? FString() : TEXT(" → ") + Column.RefTable + TEXT(".") + Column.RefColumn);
	const Style::FMetrics Old = Style::Metrics();
	if (bEntry)
	{
		// The dialog is wider than the panel.
		Style::FMetrics Wide = Old;
		Wide.LabelShare = .26f;
		Style::SetMetrics(Wide);
	}
	const FWidget Result = Window::Field(Title, Column.Name, Content.Num() == 1 ? Content[0].Widget : Col(Content, 5), Tip);
	Style::SetMetrics(Old);
	return Result;
}

FWidget FDataScreen::Editor(const TSharedRef<FRowForm>& Owner, int32 Index, TArray<FWidget>& Below)
{
	const auto& Field = Owner->Fields[Index];
	const auto& Column = Field.Column;
	const FString Id = Owner->Mode + TEXT(":") + Column.Name, Special = Field.Special();
	const bool bLocked = !Owner->Locked.IsEmpty();
	FInput Look;
	Look.Label = Column.Name;
	Look.bDisabled = bLocked || Field.bNull;
	const auto WithPick = [&](const FWidget& Input, const TCHAR* Tip) { return Row({Grow(Input), Btn(TEXT("pick:") + Column.Name, {}, TEXT("search"), TEXT(""), Tip, Look.bDisabled)}, 5); };

	if (Field.HasKind()) return Input(Id, Field.Text, Look);
	if (Special == TEXT("extension"))
	{
		FString Shown, Note;
		const bool bKnown = Rows.Page && (!Field.Old || FESQLExtensions::ShowCell(*Rows.Page, Owner->Table, Column.Name, *Field.Old, Shown, Note));
		if (const FString* Fresh = Notes.Find(Column.Name)) Note = *Fresh;
		if (!Note.IsEmpty()) Below.Add(P(Note, bKnown ? TEXT("mute small") : TEXT("red small")));
		Look.bDisabled |= !bKnown;
		return Row({Grow(Input(Id, Field.Text, Look)), Btn(TEXT("import:") + Column.Name, TEXT("Import"), {}, TEXT(""), TEXT("Read the text in the format of the project's importer"), Look.bDisabled)}, 5);
	}
	if (Column.Type == TEXT("JSON"))
	{
		if (Owner->Mode == TEXT("record"))
			return LinkRow(TEXT("jsonField:") + Column.Name, Looks::Summary(*(Field.bNull || !Field.Old ? Cell(TEXT("null"), FString()) : Cell(TEXT("text"), Field.Text))), TEXT("json"), TEXT("Edit ") + Column.Name);
		return TextArea(Id, Field.Text, 2, Look);
	}
	if (!Column.RefTable.IsEmpty())
	{
		const FParent& Parent = ParentOf(Column);
		if (Parent.Total > LongList) return WithPick(Input(Id, Field.Text, Look), TEXT("Find a row"));
		TArray<FOption> Options = Parent.Options;
		if (!Field.Text.IsEmpty() && !Options.ContainsByPredicate([&Field](const FOption& Item) { return Same(Item.Value, Field.Text); })) Options.Insert({Field.Text}, 0);
		return Select(Id, Options, Field.Text, Look);
	}
	if (!Column.Choices.IsEmpty())
	{
		TArray<FOption> Options;
		if (!Field.Text.IsEmpty() && !Column.Choices.Contains(Field.Text)) Options.Add({Field.Text});
		for (const FString& Choice : Column.Choices) Options.Add({Choice});
		return Select(Id, Options, Field.Text, Look);
	}
	if (Column.Type == TEXT("BOOLEAN")) return Check(Id, {}, Field.Text == TEXT("1"), Look);
	const FString Computed = Column.Json ? Str(*Column.Json, TEXT("default_sql")) : FString();
	Look.Hint = Field.bComputed ? Computed : Column.Type == TEXT("BLOB") ? FString(TEXT("Hex bytes")) : Column.Type;
	if (Column.Type == TEXT("INTEGER") || Column.Type == TEXT("REAL"))
	{
		if (!Field.bComputed) Look.Hint.Reset();
		return Number(Id, Field.Text, Look);
	}
	if (Special == TEXT("enum") || Special == TEXT("tag")) return WithPick(Input(Id, Field.Text, Look), TEXT("Choose a name"));
	if (Special == TEXT("asset") || Special == TEXT("class"))
	{
		if (!Field.bNull && !Field.Text.IsEmpty() && !Properties::HoldsPath(*Field.Spec(), Field.Text)) Below.Add(P(TEXT("Missing or incompatible."), TEXT("red small")));
		const TWeakPtr<FRowForm> Weak = Owner;
		const FWidget Picker = SNew(SBox)[Properties::PathPicker(*Field.Spec(), Field.bNull ? FString() : Field.Text, Field.IsNullable(), [this, Weak, Name = Column.Name](const TOptional<FString>& Path)
		{
			if (const auto Pinned = Weak.Pin()) SetField(Pinned->Mode, Name, Path);
		})];
		Mark(Picker, TEXT("pick:") + Column.Name, TEXT("button"), Special == TEXT("asset") ? TEXT("Choose an asset") : TEXT("Choose a class"));
		Picker->SetEnabled(!bLocked);
		Below.Add(Picker);
		return Input(Id, Field.Text, Look);
	}
	if (Special == TEXT("localized"))
	{
		FESQLRowRef Self;
		Self.Profile = W.Project.Profile;
		Self.Table = Owner->Table;
		Self.Key = Properties::RowKey(Owner->Key);
		Self.bHasKey = true;
		const FString Namespace = Str(*Field.Spec(), TEXT("namespace")), Name = Properties::Token(Self) + TEXT("/") + Column.Name;
		if (Owner->Key.IsEmpty()) Below.Add(Mute(TEXT("Translated in ") + Namespace));
		else
		{
			const FWidget Line = Mute(TEXT("Translated in ") + Namespace);
			Line->SetToolTipText(FText::FromString(Namespace + TEXT(" / ") + Name));
			Below.Add(Line);
			const FString Translated = FText::ChangeKey(Namespace, Name, FText::FromString(Field.StartText)).ToString();
			if (!Same(Translated, Field.StartText)) Below.Add(P(Translated, TEXT("small")));
		}
	}
	if (Field.Text.Contains(TEXT("\n")) || Field.StartText.Contains(TEXT("\n"))) return TextArea(Id, Field.Text, 3, Look);
	return Input(Id, Field.Text, Look);
}

// Changes

void FDataScreen::RedrawForm(const FString& Mode) { W.RedrawPart(Mode == TEXT("entry") ? TEXT("entry") : TEXT("details")); }

bool FDataScreen::ReadField(const FString& Id, const FString& Value, bool bDone)
{
	FString Prefix, Name;
	if (!Id.Split(TEXT(":"), &Prefix, &Name)) return false;
	const bool bPart = Prefix == TEXT("null") || Prefix == TEXT("kind");
	if (!bPart && Prefix != TEXT("record") && Prefix != TEXT("entry")) return false;
	const FString Mode = !bPart ? Prefix : W.HasModal() ? TEXT("entry") : TEXT("record");
	auto* Owner = FormOf(Mode);
	auto* Field = Owner && Owner->Locked.IsEmpty() ? Owner->Find(Name) : nullptr;
	if (!Field) return true;
	if (!bPart)
	{
		Field->Text = Field->Column.Type == TEXT("BOOLEAN") && !Field->HasKind() ? (Value == TEXT("true") ? TEXT("1") : TEXT("0")) : Value;
		if (Mode == TEXT("record")) W.SetDisabled(TEXT("applyRecord"), !IsPending());
		return true;
	}
	if (!bDone) return true;
	if (Prefix == TEXT("kind")) { Field->Kind = Value; RedrawForm(Mode); return true; }
	Field->bNull = Value == TEXT("true");
	Field->bComputed = false;
	if (!Field->bNull && Field->Text.IsEmpty())
	{
		// A list always shows an entry, so the form has to hold it.
		if (!Field->Column.RefTable.IsEmpty() && !ParentOf(Field->Column).Options.IsEmpty()) Field->Text = ParentOf(Field->Column).Options[0].Value;
		else if (!Field->Column.Choices.IsEmpty()) Field->Text = Field->Column.Choices[0];
	}
	RedrawForm(Mode);
	if (!Field->bNull) W.Focus(Mode + TEXT(":") + Name);
	return true;
}

/** A value from a picker. No text means NULL. */
void FDataScreen::SetField(const FString& Mode, const FString& Column, const TOptional<FString>& Text)
{
	auto* Owner = FormOf(Mode);
	auto* Field = Owner && Owner->Locked.IsEmpty() ? Owner->Find(Column) : nullptr;
	if (!Field) return;
	Field->bNull = !Text && Field->IsNullable();
	Field->bComputed = false;
	Field->Text = Text.Get(FString());
	RedrawForm(Mode);
}

bool FDataScreen::ApplyRow()
{
	if (!IsPending()) { W.CloseModal(); return true; }
	const auto Values = MakeShared<FJsonObject>(), Expected = MakeShared<FJsonObject>();
	bool bKey = false;
	for (const auto& Field : Form->Fields)
	{
		Expected->SetObjectField(Field.Column.Name, Field.Old);
		if (!Field.IsChanged()) continue;
		FString Error;
		const auto Value = Form->Value(Field, Rows, Error);
		if (!Value) { W.Fail(Error); return false; }
		Values->SetObjectField(Field.Column.Name, Value);
		bKey |= Field.Column.bKey;
	}
	const auto Request = Json({{TEXT("table"), W.Table}, {TEXT("op"), TEXT("update")}, {TEXT("key"), Form->Key}, {TEXT("expected"), Expected}, {TEXT("values"), Values}, {TEXT("find"), FCells()}});
	Rows.Fill(*Request);
	FString Error;
	const auto Reply = W.Call(TEXT("row_apply"), Request, &Error);
	if (!Reply)
	{
		if (Error.Contains(TEXT("changed since the row was loaded"))) ShowStale(Error);
		else W.Fail(Error);
		return false;
	}
	W.CloseModal();
	// The lists of a form show other tables. They stay as they are unless this row can be in them.
	const bool bParent = bKey || W.Project.Tables.ContainsByPredicate([this](const FTableInfo& Item)
		{ return Item.Columns.ContainsByPredicate([this](const FColumnInfo& Column) { return Column.RefTable == W.Table; }); });
	Written(*Reply);
	if (!bParent && ParentsRevision == W.Project.Revision) ParentsRevision = Rows.Revision;
	W.Redraw();
	W.Tell(TEXT("Applied row to ") + W.Table + TEXT("."));
	return true;
}

/** The reply of a written row holds the page around it, so nothing has to be loaded again. */
void FDataScreen::Written(const FJsonObject& Reply)
{
	for (const FString& Slot : {FDataRows::SearchSlot, FDataRows::BlockSlot}) W.Drop(Slot);
	Rows.Take(MakeShared<FJsonObject>(Reply), true);
	Rows.Revision = Str(Reply, TEXT("revision"));
	W.Key = Items(Reply, TEXT("key"));
	Form = MakeShared<FRowForm>();
	int32 Found = INDEX_NONE;
	Reply.TryGetNumberField(TEXT("found"), Found);
	Choose(FMath::Max(0, Found));
}

void FDataScreen::ShowStale(const FString& Error)
{
	W.Modal(TEXT("This row changed"), {P(Error + TEXT(".")), P(TEXT("Load the new values to go on. Your own changes stay in the form until you apply or reset them."), TEXT("mute")),
		ModalBtns(TEXT("rowReload"), TEXT("Load new values"))});
}

void FDataScreen::RemoveRow()
{
	const auto Expected = MakeShared<FJsonObject>();
	for (const auto& Field : Form->Fields) Expected->SetObjectField(Field.Column.Name, Field.Old);
	const auto Request = Json({{TEXT("table"), W.Table}, {TEXT("op"), TEXT("delete")}, {TEXT("key"), Form->Key}, {TEXT("expected"), Expected}, {TEXT("find"), FCells()}});
	Rows.Fill(*Request);
	const auto Reply = W.Call(TEXT("row_apply"), Request);
	if (!Reply) return;
	W.CloseModal();
	Written(*Reply);
	bLeft = true;
	W.Redraw();
	W.Focus(TEXT("#grid"));
}

// A new row

FString FDataScreen::FreeValue(const FColumnInfo& Column, const FString& From)
{
	if (Column.Type == TEXT("INTEGER"))
	{
		const auto Reply = W.Call(TEXT("page"), Json({{TEXT("table"), W.Table}, {TEXT("limit"), 1}, {TEXT("sort"), Json({{TEXT("column"), Column.Name}, {TEXT("descending"), true}})}}));
		const int32 At = Reply ? Strings(*Reply, TEXT("columns")).IndexOfByKey(Column.Name) : INDEX_NONE;
		int64 Largest = 0;
		if (At != INDEX_NONE && !Items(*Reply, TEXT("rows")).IsEmpty()) LexTryParseString(Largest, *Str(*Items(*Reply, TEXT("rows"))[0]->AsArray()[At]->AsObject(), TEXT("value")));
		return LexToString(FMath::Max<int64>(0, Largest) + 1);
	}
	for (int32 I = 1; I < 100; ++I)
	{
		const FString Try = From + TEXT("_copy") + (I > 1 ? TEXT("_") + LexToString(I) : FString());
		const auto Reply = W.Call(TEXT("page"), Json({{TEXT("table"), W.Table}, {TEXT("limit"), 1}, {TEXT("filter"), Json({{TEXT("column"), Column.Name}, {TEXT("op"), TEXT("equals")}, {TEXT("value"), Try}})}}));
		if (!Reply || !Int(*Reply, TEXT("matched"))) return Try;
	}
	return From;
}

void FDataScreen::OpenEntry(bool bDuplicate)
{
	const auto* Table = Info();
	const FString Why = Locked();
	const auto* Cells = Rows.At(Pick);
	if (!Table || !Why.IsEmpty() || (bDuplicate && !Cells)) { W.Fail(Why.IsEmpty() ? FString(TEXT("Select a row first")) : Why); return; }
	Entry = MakeShared<FRowForm>();
	Entry->Mode = TEXT("entry");
	Entry->Table = W.Table;
	for (const FColumnInfo& Column : Table->Columns)
	{
		auto& Field = Entry->Fields.AddDefaulted_GetRef();
		Field.Column = Column;
		const auto Source = bDuplicate ? Rows.Cell(Pick, Column.Name) : nullptr;
		Entry->Start(Field, Source);
		Field.Old = nullptr;
		if (!Source)
		{
			Field.bComputed = Column.Json && !Str(*Column.Json, TEXT("default_sql")).IsEmpty() && !Column.bDefault;
			Field.bNull = Field.IsNullable() && !Column.bDefault && !Field.bComputed;
		}
		else if (Field.Special() == TEXT("extension") && !Field.bNull)
		{
			FString Shown, Note;
			if (Rows.Page && FESQLExtensions::ShowCell(*Rows.Page, W.Table, Column.Name, *Source, Shown, Note)) Field.Text = Shown;
		}
		const bool bOwn = Column.RefTable.IsEmpty() && !Field.bNull;
		if (bOwn && Column.Type == TEXT("INTEGER") && (Column.bKey || (bDuplicate && Column.bUnique))) Field.Text = FreeValue(Column, {});
		else if (bOwn && bDuplicate && Column.Type == TEXT("TEXT") && (Column.bKey || Column.bUnique)) Field.Text = FreeValue(Column, Field.Text);
		// A list shows its first entry, as in the browser.
		if (!Field.bNull && Field.Text.IsEmpty() && !Column.RefTable.IsEmpty() && !ParentOf(Column).Options.IsEmpty()) Field.Text = ParentOf(Column).Options[0].Value;
		if (!Field.bNull && Field.Text.IsEmpty() && !Column.Choices.IsEmpty()) Field.Text = Column.Choices[0];
	}
	Remember = bDuplicate ? TEXT("Duplicate row") : TEXT("Add row");
	ShowEntry();
}

void FDataScreen::ShowEntry()
{
	W.Modal(Remember + TEXT(" · ") + Entry->Table, {W.Live(TEXT("entry"), [this]() -> FWidget
		{
			FItems Items;
			for (int32 I = 0; Entry && I < Entry->Fields.Num(); ++I) Items.Add(Property(Entry.ToSharedRef(), I));
			return Col(Items, 11);
		}),
		P(TEXT("Defaults are prefilled. NULL stores an absent value. Open a structured field after adding the row to edit its tree."), TEXT("small mute")),
		ModalBtns(TEXT("addRecord"), TEXT("Add row"))}, TEXT("wide"));
}

void FDataScreen::AddRow()
{
	if (!Entry) return;
	const auto Values = MakeShared<FJsonObject>();
	for (const auto& Field : Entry->Fields)
	{
		if (Field.bComputed && Field.Text.IsEmpty() && !Field.bNull) continue; // The table computes it.
		FString Error;
		const auto Value = Entry->Value(Field, Rows, Error);
		if (!Value) { W.Fail(Error); return; }
		Values->SetObjectField(Field.Column.Name, Value);
	}
	const auto Request = Json({{TEXT("table"), Entry->Table}, {TEXT("op"), TEXT("insert")}, {TEXT("values"), Values}, {TEXT("find"), FCells()}});
	{
		// The new row must be on the page, whatever the filter says.
		TGuardValue<FDataRows::FAsk> Guard(Rows.Ask, FDataRows::FAsk());
		Rows.Fill(*Request);
	}
	const auto Reply = W.Call(TEXT("row_apply"), Request);
	if (!Reply) return;
	Entry.Reset();
	W.CloseModal();
	ForgetFilter();
	Written(*Reply);
	bReveal = bLeft = true;
	W.Redraw();
}

void FDataScreen::ImportField(const FString& Column)
{
	const FString Mode = W.HasModal() ? TEXT("entry") : TEXT("record");
	auto* Owner = FormOf(Mode);
	auto* Field = Owner ? Owner->Find(Column) : nullptr;
	if (!Field || !Rows.Page) return;
	const auto Value = MakeShared<FJsonObject>();
	FString Error, Shown, Note;
	if (!FESQLExtensions::ReadText(*Rows.Page, Owner->Table, Column, Field->Text, true, *Value, Error)) { W.Fail(Error); return; }
	FESQLExtensions::ShowCell(*Rows.Page, Owner->Table, Column, *Value, Shown, Note);
	Field->Text = Shown;
	Notes.Add(Column, Note);
	RedrawForm(Mode);
}

// The search for one of many rows or names

void FDataScreen::OpenPick(const FString& Mode, const FString& Column)
{
	auto* Owner = FormOf(Mode);
	const auto* Field = Owner ? Owner->Find(Column) : nullptr;
	if (!Field) return;
	PickColumn = Mode + TEXT(":") + Column;
	const FString Target = Field->Column.RefTable.IsEmpty() ? Field->Column.Title() : Field->Column.RefTable;
	Picks.Reset();
	W.Modal(TEXT("Choose · ") + Target, {Window::Find(TEXT("#pickFind"), TEXT("Find")), W.Live(TEXT("picks"), [this]() -> FWidget
		{
			FItems Items;
			for (int32 I = 0; I < Picks.Num(); ++I) Items.Add(Btn(TEXT("picked:") + LexToString(I), Picks[I].Title, TEXT("link"), TEXT("navline")));
			if (Items.IsEmpty()) return Blank(TEXT("Nothing matches."));
			if (Picks.Num() >= 50) Items.Add(Mute(TEXT("The first 50. Type more to find others.")));
			return Col(Items);
		}), Row({Grow(), Btn(TEXT("pickBack"), TEXT("Back"))})}, TEXT("wide"));
	FindPicks();
}

void FDataScreen::FindPicks()
{
	FString Mode, Column;
	PickColumn.Split(TEXT(":"), &Mode, &Column);
	auto* Owner = FormOf(Mode);
	const auto* Field = Owner ? Owner->Find(Column) : nullptr;
	if (!Field) return;
	const FString Search = W.Value(TEXT("#pickFind"));
	Picks.Reset();
	if (Field->Column.RefTable.IsEmpty())
	{
		for (auto& Choice : Properties::Names(*Field->Spec())) if (Picks.Num() < 50 && (Search.IsEmpty() || Choice.Title.Contains(Search))) Picks.Add(MoveTemp(Choice));
	}
	else
	{
		const auto* Table = W.Project.Table(Field->Column.RefTable);
		const auto Reply = W.Call(TEXT("page"), Json({{TEXT("table"), Field->Column.RefTable}, {TEXT("limit"), 50}, {TEXT("search"), Search}}));
		const auto Names = Reply ? Strings(*Reply, TEXT("columns")) : TArray<FString>();
		const int32 KeyAt = Names.IndexOfByKey(Field->Column.RefColumn), LabelAt = Table ? Names.IndexOfByKey(Str(*Table->Json, TEXT("label"))) : INDEX_NONE;
		if (Reply && KeyAt != INDEX_NONE) for (const auto& Line : Items(*Reply, TEXT("rows")))
		{
			const FString Value = Str(*Line->AsArray()[KeyAt]->AsObject(), TEXT("value"));
			Picks.Add({Value, LabelAt == INDEX_NONE || LabelAt == KeyAt ? Value : Value + TEXT(" · ") + Str(*Line->AsArray()[LabelAt]->AsObject(), TEXT("value")), {}, false});
		}
	}
	W.RedrawPart(TEXT("picks"));
}

void FDataScreen::TakePick(int32 Index)
{
	if (!Picks.IsValidIndex(Index)) return;
	FString Mode, Column;
	PickColumn.Split(TEXT(":"), &Mode, &Column);
	const FString Value = Picks[Index].Value;
	W.CloseModal();
	SetField(Mode, Column, Value);
	if (Mode == TEXT("entry")) ShowEntry();
	W.Focus(PickColumn);
}
}
