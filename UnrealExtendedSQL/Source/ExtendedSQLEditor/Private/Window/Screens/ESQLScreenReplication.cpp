// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenReplication.h"

#include "ESQLAudiences.h"
#include "Misc/FileHelper.h"
#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"

namespace ESQL::Window
{
namespace
{
	/** One line under another, with an edge above it. */
	FWidget EdgedRow(const FItems& Items, const FMargin& Margin, const TCHAR* Fill, const TCHAR* Edge = nullptr, float Gap = 6)
	{
		FFlex Shape;
		Shape.Gap = Gap;
		Shape.Pad = Margin;
		Shape.Back = Style::Box(Fill);
		const FWidget Line = Flex(Items, Shape);
		if (!Edge) return Line;
		FFlex Over;
		Over.bColumn = true;
		Over.Align = EAlign::Stretch;
		Over.Pad = FMargin(0, 1, 0, 0);
		Over.Back = Style::Box(Edge);
		return Flex({Line}, Over);
	}

	/** A row that scrolls sideways when it is too long, with one of its buttons in view. */
	FWidget Sideways(const FString& Id, const FWidget& Content, const FString& Shown)
	{
		static const FScrollBoxStyle Bare = FScrollBoxStyle().SetTopShadowBrush(*Style::None()).SetBottomShadowBrush(*Style::None())
			.SetLeftShadowBrush(*Style::None()).SetRightShadowBrush(*Style::None());
		const auto Box = SNew(SScrollBox).Orientation(Orient_Horizontal).Style(&Bare).ScrollBarStyle(&Style::ScrollBar()).ScrollBarThickness(FVector2D(6, 6))
			.ConsumeMouseWheel(EConsumeMouseWheel::Never).AnimateWheelScrolling(false) + SScrollBox::Slot()[Content];
		const TWeakPtr<SScrollBox> Weak = Box;
		Keep(Box, TEXT("scroll ") + Id, [Weak] { const auto Pinned = Weak.Pin(); return LexToString(Pinned ? Pinned->GetScrollOffset() : 0); },
			[Weak](const FString& Value) { if (const auto Pinned = Weak.Pin()) Pinned->SetScrollOffset(FCString::Atof(*Value)); });
		if (const auto Control = FindControl(Content, Shown))
			if (const auto Button = Control->Widget.Pin()) Box->ScrollDescendantIntoView(Button, false, EDescendantScrollDestination::IntoView);
		return Box;
	}

	FWidget Hint(const FString& Words) { return Pad(FMargin(13, 9), P(Words, TEXT("mute small"))); }
	FWidget Wrong(const FString& Words) { return P(Words, TEXT("red small")); }
}

FReplicationScreen::FReplicationScreen(FWindow& In) : IScreen(In), Visible(MakeShared<FVisibility>()) {}

TSharedRef<FVisibility> VisibilityOf(FWindow& W)
{
	return StaticCastSharedPtr<FReplicationScreen>(W.Screen(TEXT("net")))->Visible;
}

void FReplicationScreen::Opened()
{
	Search.Reset();
}

void FReplicationScreen::Reset()
{
	Visible->Reset();
	Pending.Reset();
	Problem = {};
	Known = {};
	Folded.Reset();
	Search.Reset();
	Viewer.Reset();
	bViewer = false;
}

const FTableInfo* FReplicationScreen::Table() const { return W.Project.Table(W.PolicyTable); }

/** Everything that one drawing of the page needs. The parts of the page ask for it one after the other, and only a change makes it new. */
bool FReplicationScreen::Prepare()
{
	const FString Before = Visible->Text(W.PolicyTable);
	const FString Stamp = W.PolicyTable + TEXT("|") + W.Project.Revision;
	if (!bWorking && (!Known.bReady || Known.Stamp != Stamp) && Table() && Table()->Rows > 5 * PartRows)
	{
		if (!W.IsBusy()) Heavy([this] { W.Redraw(); });
		return false;
	}
	LoadError.Reset();
	const bool bLoaded = Visible->Load(W, LoadError);
	if (!bLoaded || Known.Stamp != Stamp || !Before.Equals(Visible->Text(W.PolicyTable), ESearchCase::CaseSensitive))
	{
		Known = {};
		Known.Stamp = Stamp;
	}
	if (!bLoaded || Known.bReady) return true;
	Known.bReady = true;
	if (!bViewer) { bViewer = true; Viewer = W.Recall(TEXT("viewer ") + W.Project.Profile, Visible->Person(TEXT("?")).Id); }
	const FString Text = Visible->Text(W.PolicyTable);
	Known.bRule = !Text.IsEmpty();
	Known.Rule = Default();
	if (Known.bRule && !FRule::Read(Text, Known.Rule, Known.Unreadable)) Known.Rule = Default();
	const FRule& Shown = Rule();
	if (Table())
		for (const FColumnInfo& Column : Table()->Columns)
			if (Column.Type == TEXT("JSON") || Shown.JsonColumns.Contains(Column.Name)) Known.JsonColumns.Add(Column.Name);
	// A rule that is not finished sends nothing, because the game would refuse it.
	if (Pending) { Known.Seen.Total = Table() ? Table()->Rows : 0; }
	else Known.Seen = Visible->See(W.PolicyTable, Visible->Person(Viewer));
	Known.Fields = FindFields(*Visible, W.PolicyTable, Known.JsonColumns, Shown, Known.bCut);
	Known.Delivered = CountFields(Known.Seen, Shown);
	return true;
}

FRule FReplicationScreen::Default() const
{
	FRule Rule;
	Rule.Table = W.PolicyTable;
	if (Table()) Rule.Keys = Rule.Columns = Table()->Keys;
	return Rule;
}

const FRule& FReplicationScreen::Rule() const { return Pending ? Pending.GetValue() : Known.Rule; }

bool FReplicationScreen::IsLocked() const
{
	return !Table() || Visible->IsPublic(W.PolicyTable) || !Known.Unreadable.IsEmpty() || !LoadError.IsEmpty();
}

/** The reason that belongs to one place of the rule. */
FString FReplicationScreen::ProblemAt(const FString& Field) const
{
	const FESQLPolicyIssue* Issue = Pending ? &Problem : Visible->Problems().Find(W.PolicyTable);
	return Issue && Issue->Table == W.PolicyTable && Issue->Field.Equals(Field, ESearchCase::CaseSensitive) ? Issue->Reason : FString();
}

TArray<FOption> FReplicationScreen::Audiences(const FString& Current, bool bRows) const
{
	TArray<FOption> Result = {{TEXT("everyone"), TEXT("Everyone")}};
	const bool bFollows = !bRows && Rule().Audience == TEXT("same_as");
	if (!bFollows)
	{
		TArray<FString> Groups = Visible->GroupNames();
		for (const auto& Group : Rule().Groups) Groups.AddUnique(Group.Key);
		for (const FString& Group : Groups) Result.Add({Group, TitleCase(Group)});
		Result.Add({TEXT("owner"), TEXT("Owner")});
	}
	Result.Add({ServerOnly, TEXT("Server only")});
	if (bRows) Result.Append({{TEXT("custom"), TEXT("Custom")}, {TEXT("same_as"), TEXT("Same as another table")}});
	if (!Result.ContainsByPredicate([&Current](const FOption& Item) { return Item.Value == Current; })) Result.Add({Current, TitleCase(Current)});
	return Result;
}

FItems FReplicationScreen::Tools()
{
	if (!Prepare()) return {Ic(TEXT("net"), TEXT("blue")), Text(TEXT("Replication policy"), TEXT("h3")), Grow()};
	const bool bRule = Known.bRule && !Pending && !Visible->IsPublic(W.PolicyTable);
	return {Ic(TEXT("net"), TEXT("blue")), Text(TEXT("Replication policy"), TEXT("h3")), Pending ? Tag(TEXT("Not saved"), TEXT("warn")) : None(), Grow(),
		Btn(TEXT("viewerSetup"), TEXT("Test viewers"), TEXT("eye"), TEXT("clear"), TEXT("Choose the table with the players of the preview")),
		Btn(TEXT("policyExport"), TEXT("Export rule"), TEXT("download"), TEXT(""), bRule ? TEXT("Save this rule as a file") : TEXT("There is no saved rule to export"), !bRule)};
}

FWidget FReplicationScreen::Body()
{
	if (!Prepare()) return None();
	FItems Chips;
	for (const FTableInfo& Item : W.Project.Tables)
	{
		const bool bOpen = Item.Name == W.PolicyTable;
		const FString Audience = bOpen && Item.bWorld ? AudienceName(Rule().Audience) : Visible->Audience(Item.Name);
		Chips.Add(BtnOf(TEXT("policy:") + Item.Name, {Window::Text(Item.Name), Tag(Audience)}, {}, bOpen ? TEXT("active") : TEXT(""), TEXT("Edit ") + Item.Name + TEXT(" policy")));
	}
	FFlex Shape;
	Shape.bColumn = true;
	Shape.Align = EAlign::Stretch;
	Shape.Gap = 11;
	Shape.Pad = FMargin(Style::Below(745) ? 10 : 18);
	return Scroll(TEXT("net ") + W.PolicyTable, Flex({Sideways(TEXT("net chips"), Row(Chips, 5), TEXT("policy:") + W.PolicyTable), Preview(), Warning(), Fields()}, Shape));
}

FItems FReplicationScreen::Foot()
{
	const bool bPublic = Visible->IsPublic(W.PolicyTable);
	return {Clip(Small(bPublic ? TEXT("Read-only catalog") : TEXT("Simulated delivery · no live connection"))),
		Btn(TEXT("pieCompare"), TEXT("Compare recipients"), TEXT("pulse"), TEXT("clear"))};
}

FWidget FReplicationScreen::Preview()
{
	const bool bPublic = Visible->IsPublic(W.PolicyTable);
	const FSeen& Seen = Known.Seen;
	const FPerson Who = Visible->Person(Viewer);
	TArray<FOption> People;
	// A list of thousands helps nobody. The chosen player is always in it.
	for (const FPerson& Person : Visible->People())
		if (People.Num() < PreviewRows || Person.Id == Who.Id) People.Add({Person.Id, Person.Title()});
	People.Add({FString(), TEXT("Spectator")});
	const auto Format = [this](const TCHAR* Name) { return Btn(FString(TEXT("net-format:")) + Name, Name, {}, bGrid == (FString(Name) == TEXT("Table")) ? TEXT("active") : TEXT("clear")); };
	FInput Options;
	Options.Label = TEXT("Recipient");
	const int32 Count = Seen.Rows.Num(), Printed = FMath::Min(Count, PreviewRows);
	FWidget Out = None();
	if (bGrid)
	{
		// Only columns with at least one value, as the guest would find them.
		TArray<int32> Columns;
		for (int32 I = 0; I < Seen.Columns.Num(); ++I)
			for (int32 Row = 0; Row < Count; ++Row)
				if (Seen.Arrives(Row, I)) { Columns.Add(I); break; }
		FGrid Data;
		Data.Id = TEXT("#netGrid");
		Data.Rows = Printed;
		Data.bCompact = true;
		for (const int32 I : Columns) Data.Columns.Add({Seen.Columns[I], {Text(Seen.Columns[I], TEXT("h4"))}, Seen.Columns[I]});
		Data.Cell = [Rows = MakeShared<FSeen>(Seen), Columns](int32 Index, int32 Column) -> FWidget
		{
			const auto& From = Rows->Rows[Index];
			const int32 I = Columns[Column];
			if (!Rows->Arrives(Index, I)) return Text(TEXT("—"), TEXT("mute"));
			const auto& Value = From.Values[I];
			return Value.Type == EESQLType::Null ? Text(TEXT("NULL"), TEXT("violet mono italic")) : Row({Clip(Text(Plain(Value)))});
		};
		Out = Count ? StaticCastSharedRef<SWidget>(SNew(SBox).HeightOverride(FMath::Min(210, 35 + Printed * 32))[Grid(Data)]) : Blank(TEXT("No visible rows"));
	}
	else
	{
		TArray<FString> Lines;
		for (int32 I = 0; I < Printed; ++I) Lines.Add(Seen.Line(I));
		const FWidget Inner = Scroll(TEXT("net out ") + W.PolicyTable, Pre(JsonList(Lines), TEXT("json bare")));
		// A height of whole pixels. Half a pixel less would already bring the scroll bar.
		Out = SNew(SBox).HeightOverride_Lambda([Inner]() -> FOptionalSize { return FMath::Clamp(FMath::CeilToFloat(Inner->GetDesiredSize().Y), 65.f, 210.f); })[Inner];
	}
	FString Told = FString::Printf(TEXT("%s of %s records visible to %s. "), *CountText(Count), *CountText(Seen.Total), *Who.Name);
	if (Count > Printed) Told += FString::Printf(TEXT("The first %d are shown. "), Printed);
	if (!bPublic) Told += TEXT("Access loss removes the row or replaces its filtered payload.");
	return Card({Clip(Text(W.PolicyTable + (bPublic ? TEXT(" · catalog") : TEXT(" · recipient preview")), TEXT("h3"))),
			Select(TEXT("bind:viewer"), People, Who.Id, Options), Seg({Format(TEXT("JSON")), Format(TEXT("Table"))})},
		{Out, Hint(Told)});
}

FWidget FReplicationScreen::Warning()
{
	if (!LoadError.IsEmpty()) return Notice(LoadError, TEXT("warn"));
	if (Visible->IsPublic(W.PolicyTable)) return Notice(TEXT("Every player can inspect this catalog. The next build ships these rows."));
	if (Pending) return Notice(Problem.Reason + TEXT(" The rule is saved as soon as it is complete."), TEXT("warn"));
	if (!Known.Unreadable.IsEmpty()) return Notice(TEXT("This rule can only be edited as text. ") + Known.Unreadable, TEXT("warn"));
	for (const auto& Item : Visible->Problems())
		return Notice(FString::Printf(TEXT("The game refuses all rules until %s is repaired. %s"), *Item.Key, *Item.Value.Reason), TEXT("warn"));
	if (!Known.Seen.Problem.IsEmpty()) return Notice(Known.Seen.Problem, TEXT("warn"));
	if (!Known.bRule) return Notice(TEXT("This table has no rule, so nothing of it leaves the server. Choose an audience in Policy details to add one."));
	if (Rule().Audience == ServerOnly) return Notice(TEXT("No rows leave the server. Choose a row audience in Policy details to preview delivery."));
	return None();
}

FWidget FReplicationScreen::Fields()
{
	if (IsLocked() || Known.JsonColumns.IsEmpty()) return None();
	return Card({Clip(Text(TEXT("Nested field access"), TEXT("h3"))), Tag(TEXT("Unlisted fields withheld"), TEXT("info")), Find(TEXT("#pathSearch"), TEXT("Find a field"), Search)},
		{Hint(TEXT("Row, column, group and field rules must all allow delivery. Group limits can only narrow access. [] applies to every array item, * to every key.")),
			W.Live(TEXT("net fields"), [this] { return FieldLines(); })});
}

FWidget FReplicationScreen::FieldLines()
{
	const FRule& Shown = Rule();
	FItems Lines;
	int32 Listed = 0, Left = 0;
	const auto Audience = [this](const FString& Id, const FString& Label, const FString& Value, bool bActive) -> FItem
	{
		FInput Options;
		Options.Label = Label;
		Options.bDisabled = !bActive;
		return Fixed(Select(Id, Audiences(Value, false), Value, Options), Style::Below(480) ? 120 : 152);
	};
	const auto AddProblem = [&](const FGrant& Place)
	{
		int32 Index = 0;
		for (const FGrant& Item : Shown.Grants)
		{
			if (Item.IsLimit() != Place.IsLimit()) continue;
			if (Item.Same(Place))
				if (const FString Reason = ProblemAt(FString::Printf(TEXT("%s[%d]"), Place.IsLimit() ? TEXT("branch_limits") : TEXT("fields"), Index)); !Reason.IsEmpty()) Lines.Add(Pad(FMargin(36, 2, 13, 7), Wrong(Reason)));
			++Index;
		}
	};
	for (const FString& Column : Known.JsonColumns)
	{
		const FString Gate = Shown.Gate(Column);
		const bool bActive = Gate != ServerOnly, bJson = !bActive || Shown.JsonColumns.Contains(Column);
		int32 On = 0, All = 0;
		for (const FFieldLine& Line : Known.Fields)
		{
			if (Line.Place.Column != Column || Line.Place.IsLimit()) continue;
			++All;
			const FGrant* Grant = Shown.Grant(Line.Place);
			On += Grant && Grant->Audience != ServerOnly;
		}
		FInput Send;
		Send.Label = TEXT("Send ") + Column;
		Lines.Add(EdgedRow({Ic(TEXT("json"), TEXT("blue")), Clip(Text(Column, TEXT("mono"))), Tag(FString::Printf(TEXT("%d / %d fields"), On, All)), Grow(),
			Check(TEXT("net-enable:") + Column, TEXT("Send column"), bActive, Send)}, FMargin(13, 10), TEXT("#222831"), Lines.IsEmpty() ? nullptr : TEXT("line"), 8));
		if (!bJson) { Lines.Add(Hint(TEXT("This rule sends the whole value as text. Send the column again to choose its fields."))); continue; }
		for (const FFieldLine& Line : Known.Fields)
		{
			const FGrant& Place = Line.Place;
			if (Place.Column != Column) continue;
			const FString Id = Place.Id(), Label = PathName(Place.Path);
			if (!Search.IsEmpty() ? !(Column + TEXT(".") + Label).Contains(Search) : IsFolded(Place)) continue;
			if (++Listed > 300) { ++Left; continue; }
			int32 Names = 0;
			for (const FPathPart& Part : Place.Path) Names += Part.Kind != FPathPart::EKind::Item;
			const FMargin Margin(13 + FMath::Clamp(Names - 1, 0, 4) * 15, 5, 13, 4);
			const FGrant* Grant = Shown.Grant(Place);
			FWidget Widget = None();
			if (Place.IsLimit())
			{
				const FWidget Fold = Item(TEXT("net-fold:") + Id, Row({Ic(Folded.Contains(W.PolicyTable + Id) ? TEXT("right") : TEXT("down"), {}, 16), Clip(Text(Label, TEXT("mono small")))}, 7), {}, Style::Box(TEXT("#363b42"), TEXT("#0000"), 4));
				Fold->GetMetaData<FControl>()->Kind = TEXT("button"); // A button without the margins of one.
				Widget = EdgedRow({Clip(Fold),
					Tag(Place.Type), Grow(), Style::Below(480) ? None() : Mute(TEXT("Group limit")),
					Audience(TEXT("net-parent:") + Id, TEXT("Group limit for ") + Column + TEXT(".") + Label, Grant ? Grant->Audience : FString(TEXT("everyone")), bActive)},
					Margin, TEXT("#292f37"), TEXT("#34383f"));
			}
			else
			{
				FInput Options;
				Options.Class = TEXT("mono");
				Options.Label = TEXT("Send ") + Column + TEXT(".") + Label;
				Options.bDisabled = !bActive;
				const FString Value = Grant ? Grant->Audience : FString(ServerOnly);
				const int32 Arrived = Known.Delivered.FindRef(Id);
				Widget = EdgedRow({Clip(Check(TEXT("net-path:") + Id, Label, Value != ServerOnly, Options)), Text(Place.Type, TEXT("tiny mute")), Grow(),
					Text(FString::Printf(TEXT("%s / %s rows"), *CountText(Arrived), *CountText(Known.Seen.Rows.Num())), Arrived ? TEXT("tiny green") : TEXT("tiny mute")),
					Audience(TEXT("net-grant:") + Id, TEXT("Audience for ") + Column + TEXT(".") + Label, Value, bActive)}, Margin, TEXT("#24282e"), TEXT("#34383f"));
			}
			if (!bActive) Widget->SetRenderOpacity(.57f);
			Lines.Add(Widget);
			AddProblem(Place);
		}
		if (!All) Lines.Add(Hint(TEXT("No scalar values yet. Add JSON data to discover selectable paths.")));
	}
	if (Left) Lines.Add(Hint(FString::Printf(TEXT("%d more fields. Search for a name to see them."), Left)));
	if (Known.bCut) Lines.Add(Hint(FString::Printf(TEXT("These are the fields of the first %s rows."), *CountText(FieldRows))));
	return Col(Lines, 0);
}

bool FReplicationScreen::IsFolded(const FGrant& Place) const
{
	if (Folded.IsEmpty()) return false;
	FGrant Parent{Place.Column};
	for (int32 I = 0; I < Place.Path.Num(); ++I)
	{
		Parent.Type = Place.Path[I].Kind == FPathPart::EKind::Item ? TEXT("array") : TEXT("object");
		if (Folded.Contains(W.PolicyTable + Parent.Id())) return true;
		Parent.Path.Add(Place.Path[I]);
	}
	return false;
}

FPanel FReplicationScreen::Details()
{
	FPanel Panel;
	Panel.Title = TEXT("Policy details");
	if (!Prepare() || !Table()) return Panel;
	Panel.Body = {Section(TEXT("Row access"), RowAccess()), Section(TEXT("Columns"), ColumnAccess())};
	const bool bPublic = Visible->IsPublic(W.PolicyTable);
	if (bPublic) return Panel;
	const bool bSame = !Pending && Visible->Text(W.PolicyTable).Equals(Visible->Published(W.PolicyTable), ESearchCase::CaseSensitive);
	Panel.Body.Add(Section(TEXT("Preview"), {
		Btn(TEXT("resetPolicy"), TEXT("Restore default rule"), TEXT("undo"), TEXT(""), bSame ? TEXT("This is the published state") : TEXT("Back to the published rule, or to no rule"), bSame),
		Btn(TEXT("policyText"), TEXT("Edit as text"), TEXT("code"), TEXT(""), TEXT("The rule as it is in its file"), !LoadError.IsEmpty()),
		P(Pending ? TEXT("Not saved yet.") : Known.bRule ? TEXT("Saved as policies/") + W.PolicyTable + TEXT(".policy.json.") : FString(TEXT("No policy file yet. The first change creates it.")), TEXT("mute small"))}));
	return Panel;
}

FItems FReplicationScreen::RowAccess()
{
	const FTableInfo& Info = *Table();
	const FRule& Shown = Rule();
	TArray<FOption> Tables;
	for (const FTableInfo& Item : W.Project.Tables) Tables.Add(Item.Name);
	FItems Items = {Field(TEXT("Table"), Select(TEXT("bind:policyTable"), Tables, W.PolicyTable))};
	const auto Add = [&](const TCHAR* Name, const FWidget& Control, const FString& Place)
	{
		Items.Add(Field(Name, Control));
		if (const FString Reason = ProblemAt(Place); !Reason.IsEmpty()) Items.Add(Wrong(Reason));
	};
	if (Visible->IsPublic(W.PolicyTable)) { Items.Add(P(TEXT("A catalog ships with the game. No runtime rule can conceal its contents."), TEXT("mute small"))); return Items; }
	if (IsLocked()) { Items.Add(P(TEXT("Use Edit as text to repair this rule."), TEXT("mute small"))); return Items; }

	const auto Texts = [&Info](const FString& Current)
	{
		TArray<FOption> Result = {{FString(), TEXT("Unmapped")}};
		for (const FColumnInfo& Column : Info.Columns) if (Column.Type == TEXT("TEXT") || Column.Name == Current) Result.Add(Column.Name);
		return Result;
	};
	Add(TEXT("Audience"), Select(TEXT("bind:scope"), Audiences(Shown.Audience, true), Shown.Audience), TEXT("audience.kind"));
	if (Shown.Audience == TEXT("custom"))
	{
		TArray<FOption> Offered;
		for (const auto& Item : FESQLAudiences::All()) Offered.Add({RuleValue(Item.Id, LexToString(Item.Version), Item.Inputs), FString::Printf(TEXT("%s · version %d"), *Item.Id, Item.Version)});
		const FString Now = RuleValue(Shown.RuleId, Shown.RuleVersion, Shown.RuleInputs);
		if (!Offered.ContainsByPredicate([&Now](const FOption& Item) { return Item.Value == Now; }))
			Offered.Insert({Now, Shown.RuleId.IsEmpty() ? FString(TEXT("Choose a rule")) : FString::Printf(TEXT("%s · version %s"), *Shown.RuleId, *Shown.RuleVersion)}, 0);
		Add(TEXT("C++ rule"), Select(TEXT("bind:rule"), Offered, Now), TEXT("audience.rule"));
		if (!Shown.RuleId.IsEmpty()) Items.Add(P(TEXT("Inputs: ") + (Shown.RuleInputs.IsEmpty() ? FString(TEXT("none")) : FString::Join(Shown.RuleInputs, TEXT(", "))) + TEXT("."), TEXT("mute small")));
	}
	if (Shown.Audience == TEXT("same_as"))
	{
		TArray<FOption> Parents, Columns;
		if (Shown.Parent.IsEmpty()) Parents.Add({FString(), TEXT("Choose a table")});
		if (Shown.ParentColumn.IsEmpty()) Columns.Add({FString(), TEXT("Choose a column")});
		for (const FTableInfo& Item : W.Project.Tables)
			if (Item.Name == Shown.Parent || (Item.bWorld && Item.Name != Info.Name && Item.Keys.Num() == 1 && Visible->HasRule(Item.Name))) Parents.Add(Item.Name);
		for (const FColumnInfo& Column : Info.Columns) if (Column.Type != TEXT("JSON")) Columns.Add(Column.Name);
		Add(TEXT("Follow table"), Select(TEXT("bind:follow"), Parents, Shown.Parent), TEXT("audience.table"));
		Add(TEXT("By column"), Select(TEXT("bind:followBy"), Columns, Shown.ParentColumn), TEXT("audience.column"));
		Items.Add(P(TEXT("A row is visible while the row it points at is visible."), TEXT("small mute")));
	}
	else
	{
		Add(TEXT("Owner ID"), Select(TEXT("net-map:owner"), Texts(Shown.Owner), Shown.Owner), TEXT("audience.owner_column"));
		TArray<FString> Groups = Visible->GroupNames();
		for (const auto& Group : Shown.Groups) Groups.AddUnique(Group.Key);
		for (const FString& Group : Groups)
		{
			auto Columns = Texts(Shown.Group(Group));
			Columns.Add({TEXT("$owner"), TEXT("From owner")});
			Add(*(TitleCase(Group) + TEXT(" ID")), Select(TEXT("net-map:") + Group, Columns, Shown.Group(Group)), TEXT("audience.group_columns.") + Group);
		}
		Items.Add(P(TEXT("Owner uses a player ID. A group uses its ID or looks up the group of the owner. Unmapped identities grant no access."), TEXT("small mute")));
	}
	TArray<FOption> Conditions = {{FString(), TEXT("Every row")}};
	for (const FColumnInfo& Column : Info.Columns)
		if (Column.Type == TEXT("BOOLEAN")) Conditions.Append({{Column.Name + TEXT(" = 1"), TEXT("Only if ") + Column.Name}, {Column.Name + TEXT(" = 0"), TEXT("Only if not ") + Column.Name}});
	if (!Conditions.ContainsByPredicate([&Shown](const FOption& Item) { return Item.Value == Shown.Rows; })) Conditions.Add(Shown.Rows);
	if (Conditions.Num() > 1) Add(TEXT("Rows"), Select(TEXT("bind:rowRule"), Conditions, Shown.Rows), TEXT("rows"));
	Add(TEXT("Rule version"), Number(TEXT("net-version"), Shown.Version), TEXT("version"));
	FRule Old;
	FString Error;
	const FString Published = Visible->Published(W.PolicyTable);
	const bool bRaise = !Published.IsEmpty() && !Published.Equals(Pending ? FString() : Visible->Text(W.PolicyTable), ESearchCase::CaseSensitive) && FRule::Read(Published, Old, Error) && Old.Version == Shown.Version;
	Items.Add(bRaise ? P(FString::Printf(TEXT("This rule changed since version %s was published. Raise the version."), *Old.Version), TEXT("small gold"))
		: P(TEXT("Raise the version for each published change."), TEXT("small mute")));
	return Items;
}

FItems FReplicationScreen::ColumnAccess()
{
	const bool bPublic = Visible->IsPublic(W.PolicyTable), bLocked = IsLocked();
	const FRule& Shown = Rule();
	FItems Items;
	for (const FColumnInfo& Column : Table()->Columns)
	{
		const bool bKey = Shown.Keys.Contains(Column.Name);
		const FString Gate = bPublic ? TEXT("everyone") : Shown.Gate(Column.Name);
		FInput Send, Who;
		Send.Class = TEXT("mono");
		Send.Label = Send.Tip = Column.Name;
		Send.bDisabled = bLocked || bKey;
		Who.Label = TEXT("Column audience for ") + Column.Name;
		const FWidget Icon = bKey ? Ic(TEXT("key"), TEXT("gold")) : Column.Type == TEXT("JSON") ? Ic(TEXT("json"), TEXT("blue")) : None();
		Items.Add(Row({Clip(Check(TEXT("allowed:") + Column.Name, Column.Name, bKey || Gate != ServerOnly, Send)), Icon, Grow(),
			bKey || bLocked ? FItem(Tag(bPublic ? TEXT("Catalog") : bKey ? TEXT("Row key") : TEXT("Text")))
				: Fixed(Select(TEXT("net-column:") + Column.Name, Audiences(Gate, false), Gate, Who), 108)}, 4));
		if (const FString Reason = ProblemAt(TEXT("column_audiences.") + Column.Name); !Reason.IsEmpty()) Items.Add(Wrong(Reason));
	}
	for (const TCHAR* Place : {TEXT("columns"), TEXT("json_columns"), TEXT("key")})
		if (const FString Reason = ProblemAt(Place); !Reason.IsEmpty()) Items.Add(Wrong(Reason));
	Items.Add(P(bPublic ? TEXT("All catalog data is public.") : TEXT("Keys always identify visible rows. Everyone still requires row access."), TEXT("mute small")));
	return Items;
}

const FScreenEntry ReplicationEntry(TEXT("net"), [](FWindow& W) { return MakeShared<FReplicationScreen>(W); });
}
