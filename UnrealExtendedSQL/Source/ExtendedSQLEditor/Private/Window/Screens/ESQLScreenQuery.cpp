// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenQuery.h"

#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"

namespace ESQL::Window
{
namespace
{
	const TCHAR* RunSlot = TEXT("query run");

	/** The first word of the code, after comments. */
	bool Writes(const FString& Sql)
	{
		int32 At = 0;
		while (At < Sql.Len())
		{
			if (FChar::IsWhitespace(Sql[At]) || Sql[At] == ';') { ++At; continue; }
			const bool bLine = Sql.Mid(At, 2) == TEXT("--"), bBlock = Sql.Mid(At, 2) == TEXT("/*");
			if (!bLine && !bBlock) break;
			const int32 End = Sql.Find(bLine ? TEXT("\n") : TEXT("*/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 2);
			At = End == INDEX_NONE ? Sql.Len() : End + (bLine ? 1 : 2);
		}
		for (const TCHAR* Word : {TEXT("INSERT"), TEXT("UPDATE"), TEXT("DELETE"), TEXT("REPLACE")}) if (Sql.Mid(At).StartsWith(Word)) return true;
		return false;
	}
}

FString PrettyJson(const FString& Text)
{
	FString Result;
	int32 Depth = 0;
	bool bText = false;
	const auto Line = [&] { Result += TEXT("\n") + FString::ChrN(Depth * 2, ' '); };
	const auto Following = [&Text](int32 At) { while (++At < Text.Len() && FChar::IsWhitespace(Text[At])) {} return At < Text.Len() ? Text[At] : TCHAR(0); };
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		const TCHAR Letter = Text[I];
		if (bText)
		{
			Result += Letter;
			if (Letter == '\\' && I + 1 < Text.Len()) Result += Text[++I];
			else if (Letter == '"') bText = false;
			continue;
		}
		if (FChar::IsWhitespace(Letter)) continue;
		if (Letter == '"') { bText = true; Result += Letter; }
		else if (Letter == '{' || Letter == '[')
		{
			Result += Letter;
			const TCHAR Close = Letter == '{' ? '}' : ']';
			if (Following(I) == Close) { while (Text[++I] != Close) {} Result += Close; continue; }
			++Depth;
			Line();
		}
		else if (Letter == '}' || Letter == ']') { --Depth; Line(); Result += Letter; }
		else if (Letter == ',') { Result += Letter; Line(); }
		else if (Letter == ':') Result += TEXT(": ");
		else Result += Letter;
	}
	return Result;
}

FString JsonLabel(const FString& Text)
{
	FEFJsonValue Parsed;
	if (!UEFJsonLibrary::ParseJsonValue(Text, Parsed) || !Parsed.Value) return {};
	if (Parsed.Value->Type == EJson::Array) return FString::Printf(TEXT("Array [%d]"), Parsed.Value->AsArray().Num());
	if (Parsed.Value->Type == EJson::Object) return FString::Printf(TEXT("Object {%d}"), Parsed.Value->AsObject()->Values.Num());
	if (Parsed.Value->Type == EJson::Null) return TEXT("JSON null");
	return TEXT("JSON · ") + (Parsed.Value->Type == EJson::String ? Parsed.Value->AsString() : Text.TrimStartAndEnd()).Left(45);
}

TPair<int32, int32> PairIndex(const FString& Text)
{
	FString First = Text, Second;
	Text.Split(TEXT("."), &First, &Second);
	return {FCString::Atoi(*First), FCString::Atoi(*Second)};
}

FQueryScreen::FQueryScreen(FWindow& In, const TSharedPtr<FOpenQueries>& InOwn) : IScreen(In), Mine(InOwn), Queries(Mine ? *Mine : In.Queries), Source(Queries.Source())
{
	Queries.OnChanged.AddLambda([this](FOpenQuery& Open) { Checked(Open); });
}

FQueryScreen::~FQueryScreen()
{
	if (Mine) Source.Drop(RunSlot); // The window lives on, and with it what still runs.
}

TSharedRef<IScreen> MakeQueryScreen(FWindow& W, const TSharedRef<IQuerySource>& Source)
{
	return MakeShared<FQueryScreen>(W, MakeShared<FOpenQueries>(W, Source));
}

void FQueryScreen::Reset()
{
	Source.Drop(RunSlot);
	Queries.Reset();
	Source.Query().Reset();
	Run = Counted = FRun();
	LastVisual.Reset();
	Next.Reset();
	Outputs.Reset();
	bBenchmark = bRunNext = bPlanNext = bTyped = false;
}

TSharedPtr<FOpenQuery> FQueryScreen::Query()
{
	auto Open = Queries.Open();
	if (!Open && !Source.Project().Tables.IsEmpty()) Open = Queries.Select(Source.Project().Table(Source.Table()) ? Source.Table() : Source.Project().Tables[0].Name);
	if (Open && Open->IsVisual()) LastVisual = Open->Id;
	return Open;
}

// The page

FItems FQueryScreen::Tools()
{
	const auto Open = Query();
	if (!Open) return {Text(TEXT("Queries"), TEXT("h3")), Grow()};
	const FString Locked = Source.Locked();
	const bool bSql = !Open->IsVisual(), bPending = Open->IsPending() && !Open->IsScratch() && Locked.IsEmpty();
	FItems Items = {Clip(Text(Open->Id, TEXT("h3")))};
	if (Open->bCommand) Items.Add(Tag(TEXT("Command"), TEXT("warn")));
	Items.Append({Seg({Btn(TEXT("visual"), TEXT("Visual"), TEXT("schema"), bSql ? TEXT("clear") : TEXT("active"), TEXT("Edit the visual query")),
			Btn(TEXT("manual"), TEXT("SQL"), TEXT("code"), bSql ? TEXT("active") : TEXT("clear"))}),
		Btn(TEXT("saveQuery"), TEXT("Save query"), TEXT("save"), TEXT("clear"), Locked.IsEmpty() ? FString(TEXT("Write this query and its contract into the draft")) : Locked, !bPending),
		Btn(TEXT("resetQuery"), TEXT("Reset"), TEXT("undo"), TEXT("clear"), Locked.IsEmpty() ? FString(TEXT("Back to the saved query")) : Locked, !bPending || !Open->IsSaved()), Grow(),
		Btn(TEXT("plan"), TEXT("Plan"), TEXT("search"), TEXT("clear"), TEXT("Explain query plan"), Open->bCommand),
		Btn(TEXT("run"), Open->bCommand ? TEXT("Rehearse") : TEXT("Run"), TEXT("play"), TEXT("primary"), TEXT("Run · Ctrl+Enter"))});
	return Items;
}

FWidget FQueryScreen::Body()
{
	const auto Open = Query();
	if (!Open) return Blank(TEXT("Create a table first. Then you can build a query."));
	Ensure();
	FFlex Under;
	Under.bColumn = true;
	Under.Gap = 0;
	Under.Align = EAlign::Stretch;
	Under.Back = Style::Box(TEXT("#101216"));
	Under.Pad = FMargin(0, 3, 0, 0);
	FFlex Fill = Under;
	Fill.Back = Style::Box(TEXT("#1c1f24"));
	Fill.Pad = FMargin(0);
	FItem Below(Flex({Grow(Flex({Grow(W.Live(TEXT("query run"), [this] { return Results(); }))}, Fill))}, Under));
	Below.Share = .43f;
	if (Open->IsVisual()) return Col({Grow(Builder(*Open)), Below}, 0);
	FInput Look;
	Look.Class = TEXT("sql");
	Look.Label = TEXT("Query SQL");
	return Col({Grow(TextArea(TEXT("#sqlText"), Open->Sql, 1, Look)), Below}, 0);
}

// Runs

void FQueryScreen::Changed()
{
	bTyped = false;
	if (const auto Open = Query()) Open->Changed();
	W.Redraw();
}

void FQueryScreen::Checked(FOpenQuery& Open)
{
	if (!Source.IsShown() || Open.Id != Source.Query()) return;
	if (bRunNext) { bRunNext = false; Execute(bPlanNext); }
	else Ensure();
	for (const auto& Input : Open.Inputs) W.RedrawPart(TEXT("query input ") + Str(*Input, TEXT("name")));
	for (const TCHAR* Part : {TEXT("query sql"), TEXT("query run"), TEXT("details")}) W.RedrawPart(Part);
}

void FQueryScreen::Ensure()
{
	const auto Open = Queries.Open();
	if (!Open || bTyped || Open->IsChecking() || Run.bRunning || IsCurrent(*Open)) return;
	if (RunsAlone(*Open)) { Execute(false); return; }
	// The result of an earlier text stays, marked as out of date.
	if (Run.For.IsEmpty() || !Run.For.StartsWith(Source.Project().Revision)) Run = FRun();
}

void FQueryScreen::Execute(bool bPlan)
{
	const auto Open = Queries.Open();
	if (!Open) return;
	Source.Drop(RunSlot);
	bTyped = false;
	Run = FRun();
	Run.Query = Open->Id;
	Run.bPlan = bPlan;
	Run.bRunning = true;
	if (Open->IsChecking())
	{
		// The check says which inputs the new text has. It answers within a moment.
		bRunNext = true;
		bPlanNext = bPlan;
		Open->Changed();
		return;
	}
	Run.For = Signature(*Open);
	const auto Request = Open->Request();
	if (bPlan) Request->SetBoolField(TEXT("plan"), true);
	if (bBenchmark) Request->SetBoolField(TEXT("benchmark"), true);
	Source.Later(RunSlot, TEXT("query_preview"), Request, [this](const TSharedPtr<FJsonObject>& Reply, const FString& Error)
	{
		Run.bRunning = false;
		Run.Reply = Reply;
		Run.Error = Error;
		if (Reply && !Run.bPlan) Counted = Run;
		if (const auto Now = Queries.Open()) if (Source.IsShown()) Ensure();
		W.RedrawPart(TEXT("query run"));
		if (Source.IsShown()) W.RedrawPart(TEXT("details"));
	});
}

FWidget FQueryScreen::Results()
{
	const auto Open = Queries.Open();
	if (!Open) return None();
	// A copy with the same text takes the result over. Any other query has no use for it.
	if (IsCurrent(*Open)) Run.Query = Open->Id;
	else if (!Run.bRunning && !Open->IsChecking() && Run.Query != Open->Id) Run = FRun();
	const bool bRunning = Run.bRunning || bRunNext;
	const FJsonObject* Reply = Run.Reply.Get();
	FString Status;
	if (!bRunning && !Run.For.IsEmpty())
	{
		const int32 Rows = Reply ? Items(*Reply, TEXT("rows")).Num() : 0;
		const FString Time = Reply ? FString::Printf(TEXT(" · %.2f ms"), Reply->GetNumberField(TEXT("elapsed_ms"))) : FString();
		Status = !IsCurrent(*Open) ? TEXT("Result out of date") : !Reply ? TEXT("Query failed") : Reply->HasField(TEXT("affected")) ? Plural(Items(*Reply, TEXT("affected")).Num(), TEXT("statement")) + Time
			: (Run.bPlan ? TEXT("Plan · ") : TEXT("")) + (Flag(*Reply, TEXT("more")) ? FString::Printf(TEXT("%d+ rows"), Rows) : Plural(Rows, TEXT("row"))) + Time;
	}
	FFlex Bar;
	Bar.Pad = FMargin(11, 0);
	Bar.Min = FVector2f(0, 38);
	Bar.Back = Style::Box(TEXT("bar"));
	FFlex Under;
	Under.bColumn = true;
	Under.Gap = 0;
	Under.Align = EAlign::Stretch;
	Under.Back = Style::Box(TEXT("edge"));
	Under.Pad = FMargin(0, 0, 0, 1);
	const FWidget Head = Flex({Flex({Ic(TEXT("table")), Text(TEXT("Results"), TEXT("bold")), Grow(), Mute(Status),
		bRunning ? Btn(TEXT("cancelRun"), TEXT("Cancel"), TEXT("close"), TEXT("clear small")) : None()}, Bar)}, Under);
	if (bRunning) return Col({Head, Blank(TEXT("Running…"))}, 0);
	if (Run.For.IsEmpty()) return Col({Head, Blank(Open->bCommand ? TEXT("Rehearse the command to see what it changes.") : TEXT("Run the query to see its rows."))}, 0);
	if (!Reply) return Col({Head, Grow(Scroll(TEXT("query error"), Inset({P(Run.Error, TEXT("red"))})))}, 0);
	return Col({Head, Grow(Reply->HasField(TEXT("affected")) ? Rehearsal(*Open, *Reply) : ResultRows(*Reply))}, 0);
}

FWidget FQueryScreen::ResultRows(const FJsonObject& Reply) const
{
	FGrid Data;
	Data.Id = TEXT("#output");
	Data.bCompact = true;
	const TSharedRef<FCells> Rows = MakeShared<FCells>(Items(Reply, TEXT("rows")));
	Data.Rows = Rows->Num();
	TArray<FString> Types;
	for (const auto& Item : Items(Reply, TEXT("columns")))
	{
		const FString Name = Str(*Item->AsObject(), TEXT("name")), Type = Str(*Item->AsObject(), TEXT("type"));
		Types.Add(Type);
		Data.Columns.Add({Name, {Text(Name, TEXT("h4")), Type.IsEmpty() ? None() : Tag(Type, TEXT("info"))}});
	}
	Data.Cell = [Rows, Types](int32 Row, int32 Column) -> FWidget
	{
		const auto& Cell = *(*Rows)[Row]->AsArray()[Column]->AsObject();
		const FString Value = Str(Cell, TEXT("value"));
		if (IsNull(Cell)) return Text(TEXT("NULL"), TEXT("violet mono"));
		if (Cell.HasField(TEXT("size"))) return Text(FString::Printf(TEXT("BLOB · %d bytes"), Int(Cell, TEXT("size"))));
		if (Types[Column].StartsWith(TEXT("BOOLEAN")))
		{
			if (Str(Cell, TEXT("type")) == TEXT("integer") && (Value == TEXT("0") || Value == TEXT("1"))) return Tag(Value == TEXT("1") ? TEXT("True") : TEXT("False"), Value == TEXT("1") ? TEXT("ok") : TEXT(""));
			return Window::Row({Tag(TEXT("Invalid Boolean · ") + Str(Cell, TEXT("type")).ToUpper(), TEXT("warn")), Text(Value)}, 4);
		}
		if (Types[Column].StartsWith(TEXT("JSON")))
			if (const FString Label = JsonLabel(Value); !Label.IsEmpty()) return Pill(FString::Printf(TEXT("resultJson:%d:%d"), Row, Column), Label);
		return Text(OneLine(Value));
	};
	if (Data.Rows == 0) return Col({Fixed(Grid(Data), 34), Blank(TEXT("No matching rows"))}, 0);
	return Grid(Data);
}

FWidget FQueryScreen::Rehearsal(const FOpenQuery& Open, const FJsonObject& Reply) const
{
	const auto& Expected = Open.Contract ? Items(*Open.Contract, TEXT("expect_rows")) : FCells();
	TArray<TArray<FCell>> Lines;
	const auto& Counts = Items(Reply, TEXT("affected"));
	for (int32 I = 0; I < Counts.Num(); ++I)
		Lines.Add({FCell(I + 1), FCell(static_cast<int32>(Counts[I]->AsNumber())), Expected.IsValidIndex(I) ? FCell(static_cast<int32>(Expected[I]->AsNumber())) : FCell(TEXT(""))});
	FItems All = {SimpleGrid({TEXT("Statement"), TEXT("Changed rows"), TEXT("Expected")}, Lines)};
	if (!Items(Reply, TEXT("columns")).IsEmpty()) All.Add(Fixed(ResultRows(Reply), 34 + 32 * FMath::Min(6, FMath::Max(1, Items(Reply, TEXT("rows")).Num()))));
	const FString Diff = Str(Reply, TEXT("diff"));
	All.Add(Inset({Pre(Diff.IsEmpty() ? FString(TEXT("No row changes.")) : Diff)}));
	return Scroll(TEXT("rehearsal ") + Open.Id, Col(All, 0));
}

// Input

void FQueryScreen::OnInput(const FString& Id, const FString& Value)
{
	const auto Open = Queries.Open();
	if (!Open) return;
	if (Queries.Take(Id, Value)) { W.RedrawPart(TEXT("query run")); return; }
	if (Id != TEXT("#sqlText") || Open->IsVisual() || Open->Sql.Equals(Value, ESearchCase::CaseSensitive)) return;
	Open->Sql = Value;
	bTyped = true;
	const bool bPending = Open->IsPending() && !Open->IsScratch() && Source.Locked().IsEmpty();
	W.SetDisabled(TEXT("saveQuery"), !bPending);
	W.SetDisabled(TEXT("resetQuery"), !bPending || !Open->IsSaved());
	Open->Changed(.4);
	W.RedrawPart(TEXT("query run"));
}

void FQueryScreen::OnChange(const FString& Id, const FString& Value)
{
	const auto Open = Queries.Open();
	FString Name = Id, Rest, Error;
	Id.Split(TEXT(":"), &Name, &Rest);
	if (!Open || Id == TEXT("#sqlText") || Name.StartsWith(TEXT("#"))) return;
	if (Name == TEXT("param"))
	{
		Queries.Take(Id, Value);
		if (!IsCurrent(*Open)) { bTyped = false; Open->Changed(); W.RedrawPart(TEXT("query run")); }
		return;
	}
	const bool bOn = Value == TEXT("true");
	bool bDone = true;
	if (Name == TEXT("proj")) Tick(Rest, bOn);
	else if (Name == TEXT("bind") && !Rest.StartsWith(TEXT("queryKind")))
	{
		FString What = Rest, Index;
		Rest.Split(TEXT(":"), &What, &Index);
		bDone = Build(What == TEXT("join") ? TEXT("joinkind") : TEXT("direction"), Index, Value, Error);
	}
	else if (Name == TEXT("vq"))
	{
		FString Key = Rest, Part;
		Rest.Split(TEXT(":"), &Key, &Part);
		if (Key == TEXT("benchmark")) bBenchmark = bOn;
		else if (Key == TEXT("null"))
		{
			if (bOn) Queries.Values.Add(Part, TOptional<FString>());
			else Queries.Values.Remove(Part);
			for (const auto& Input : Open->Inputs)
				if (!bOn && Str(*Input, TEXT("name")) == Part && !Queries.Value(*Input)) Queries.Values.Add(Part, FString(Str(*Input, TEXT("type")) == TEXT("text") ? TEXT("") : TEXT("0")));
		}
		else if (Key.StartsWith(TEXT("out"))) { OutputChanged(Key, FCString::Atoi(*Part), Value); return; }
		else if (Open->IsVisual()) bDone = Build(Key, Part, Value, Error);
		else bDone = ChangeContract(*Open, Key, Part, Value, Error);
	}
	else return;
	// A refused value makes room for the one that still counts.
	if (const auto Control = bDone ? nullptr : W.Find(Id); Control && Control->Set) Control->Set(Control->Initial);
	Changed();
	if (!bDone) W.Fail(Error);
}

bool FQueryScreen::OnKey(const FKeyEvent& Event, const FString&)
{
	if (W.HasModal() || Event.GetKey() != EKeys::Enter || !(Event.IsControlDown() || Event.IsCommandDown())) return false;
	W.Dispatch(TEXT("run"));
	return true;
}

bool FQueryScreen::CanLeave(const FString& Command)
{
	const auto Open = Queries.Open();
	if (Command == TEXT("save")) return !Open || !Source.Locked().IsEmpty() || Open->IsScratch() || !Open->IsPending() || Open->Save();
	static const TSet<FString> Ends = {TEXT("close"), TEXT("openProject"), TEXT("openDb"), TEXT("newProject")};
	FString Name = Command;
	Command.Split(TEXT(":"), &Name, nullptr);
	const auto Pending = Queries.Pending();
	if (!Ends.Contains(Name) || Pending.IsEmpty()) return true;
	Next = Command;
	W.Modal(TEXT("Keep your query edits?"), {P(FString::Join(Pending, TEXT(", ")) + (Pending.Num() == 1 ? TEXT(" has") : TEXT(" have")) + TEXT(" changes that are not in the draft.")),
		Wrap({Btn(TEXT("dismiss"), TEXT("Stay")), Btn(TEXT("queryDiscard"), TEXT("Discard edits")), Btn(TEXT("queryKeep"), TEXT("Save and continue"), TEXT("check"), TEXT("primary"))})});
	return false;
}

// Commands

bool FQueryScreen::Act(const FString& Name, const FString& Key, const FString& Sub)
{
	if (Name == TEXT("queryText")) { OpenScratch(Key, W.Recall(TEXT("query text"))); return true; }
	if (Name == TEXT("visualFor"))
	{
		if (Queries.Select(Key)) Source.Show();
		return true;
	}
	const auto Open = Query();
	if (!Open) return false;
	if (Name == TEXT("queryKeep") || Name == TEXT("queryDiscard"))
	{
		for (const FString& Id : Queries.Pending())
			if (Name == TEXT("queryDiscard")) Queries.Forget(Id);
			else if (const auto Pending = Queries.Open(Id); Pending && !Pending->Save()) return true;
		W.CloseModal();
		W.Redraw();
		W.Dispatch(Next);
		return true;
	}
	if (Name == TEXT("visual"))
	{
		if (!Open->IsVisual() || !Source.IsShown())
		{
			const auto* First = Source.Project().Queries.FindByPredicate([](const FQueryInfo& Item) { return Item.bVisual; });
			if (!LastVisual.IsEmpty() && Queries.Open(LastVisual)) Source.Query() = LastVisual;
			else if (First) Source.Query() = First->Id;
			else Queries.Select(Source.Project().Tables[0].Name);
			Source.Show();
		}
		return true;
	}
	if (!Source.IsShown()) return false;
	if (Name == TEXT("manual"))
	{
		if (!Open->IsVisual()) return true;
		if (Open->IsChecking())
			if (const auto Reply = Source.Call(TEXT("query_cost"), Open->Request())) Open->Adopt(*Reply);
		// The values stay with their names, because scratch SQL has no contract with defaults.
		for (const auto& Input : Open->Inputs) Queries.Values.Add(Str(*Input, TEXT("name")), Queries.Value(*Input));
		OpenScratch(TEXT("scratch"), FString(Open->Sql));
		return true;
	}
	if (Name == TEXT("resumeQuery")) { Source.Query() = TEXT("scratch"); W.Redraw(); return true; }
	if (Name == TEXT("run") || Name == TEXT("plan"))
	{
		if (Name == TEXT("run") || !Open->bCommand) Execute(Name == TEXT("plan"));
		W.RedrawPart(TEXT("query run"));
		return true;
	}
	if (Name == TEXT("cancelRun"))
	{
		Source.Drop(RunSlot);
		bRunNext = false;
		Run = FRun();
		Run.For = Signature(*Open);
		Run.Query = Open->Id;
		Run.Error = TEXT("Cancelled.");
		W.RedrawPart(TEXT("query run"));
		return true;
	}
	if (Name == TEXT("resultJson"))
	{
		if (!Run.Reply) return true;
		const int32 Row = FCString::Atoi(*Key), Column = FCString::Atoi(*Sub);
		const auto& Rows = Items(*Run.Reply, TEXT("rows"));
		const auto& Columns = Items(*Run.Reply, TEXT("columns"));
		if (!Rows.IsValidIndex(Row) || !Columns.IsValidIndex(Column)) return true;
		W.Modal(FString::Printf(TEXT("%s · row %d"), *Str(*Columns[Column]->AsObject(), TEXT("name")), Row + 1),
			{Pre(PrettyJson(Str(*Rows[Row]->AsArray()[Column]->AsObject(), TEXT("value"))))}, TEXT("wide"));
		return true;
	}
	if (Name == TEXT("saveQuery"))
	{
		W.Busy(TEXT("Saving the query"), [this, Open]
		{
			if (!Open->Save()) return;
			W.Redraw();
			W.Tell(FString::Printf(TEXT("Saved %s in the draft."), *Open->Id));
		});
		return true;
	}
	if (Name == TEXT("resetQuery"))
	{
		Open->Drop();
		W.Redraw();
		W.Tell(FString::Printf(TEXT("Back to the saved %s."), *Open->Id));
		return true;
	}
	if (Name == TEXT("nameQuery")) { ShowNames(); return true; }
	if (Name == TEXT("createQuery"))
	{
		W.Busy(TEXT("Saving the query"), [this, Open]
		{
			const FString Id = W.Value(TEXT("#newQuery")).TrimStartAndEnd();
			if (!Open->SaveAs(Id, W.Value(TEXT("bind:queryKind")) == TEXT("command"))) return;
			W.CloseModal();
			W.Redraw();
			W.Tell(FString::Printf(TEXT("Saved %s in the draft."), *Id));
		});
		return true;
	}
	if (Name == TEXT("deleteQuery")) { ShowDelete(); return true; }
	if (Name == TEXT("deleteQueryOk"))
	{
		const auto Doomed = Queries.Open(Key);
		if (!Doomed || !Doomed->Delete()) return true;
		Source.Query().Reset();
		W.CloseModal();
		W.Redraw();
		W.Tell(FString::Printf(TEXT("Deleted %s. Undo restores it."), *Key));
		return true;
	}
	if (Name == TEXT("copyQuery")) { W.Outside.Copy(Open->Sql.TrimEnd() + TEXT("\n")); W.Tell(TEXT("SQL copied.")); return true; }
	if (Name == TEXT("copyIndex"))
	{
		if (const auto Fix = Open->Cost ? Member(*Open->Cost, TEXT("fix")) : nullptr) { W.Outside.Copy(Str(*Fix, TEXT("sql"))); W.Tell(TEXT("Index copied.")); }
		return true;
	}
	if (Name == TEXT("addIndex")) { AddIndexes(); return true; }
	if (Name == TEXT("queryFile")) { ExportSql(); return true; }
	if (Name == TEXT("vqAccept")) { Open->Notice.Reset(); W.Redraw(); return true; }
	return BuildCommand(Name, Key);
}

void FQueryScreen::OpenScratch(const FString& Name, const FString& Sql)
{
	Queries.Add(Name, nullptr, Sql);
	W.CloseModal();
	Source.Show();
}

void FQueryScreen::ShowNames()
{
	const auto Open = Query();
	FInput Look;
	Look.MaxLength = 64;
	FItems Items = {Field(TEXT("Query ID"), Input(TEXT("#newQuery"), Open->Id + TEXT("_copy"), Look))};
	if (!Open->IsVisual())
	{
		const bool bWrites = Open->bCommand || (Open->Cost && Flag(*Open->Cost, TEXT("writes"))) || Writes(Open->Sql);
		Items.Add(Field(TEXT("Kind"), Select(TEXT("bind:queryKind"), {FOption(TEXT("query"), TEXT("Query · reads rows")), FOption(TEXT("command"), TEXT("Command · changes the world"))}, bWrites ? TEXT("command") : TEXT("query"))));
	}
	Items.Append({P(TEXT("Create a separate query in the project. Its SQL file and its contract are part of the draft."), TEXT("mute small")), ModalBtns(TEXT("createQuery"), TEXT("Create query"))});
	W.Modal(TEXT("Save as named query"), Items);
}

void FQueryScreen::ShowDelete()
{
	const FString Id = Query()->Id;
	W.Modal(FString::Printf(TEXT("Delete %s?"), *Id), {P(TEXT("Remove the SQL file and its contract from the draft? Blueprint nodes and code that use this query stop working. You can undo this action.")),
		Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("deleteQueryOk:") + Id, TEXT("Delete query"), TEXT("trash"), TEXT("danger"))})});
}

/** Marks the columns in the designs of their tables, as the table designer does. */
void FQueryScreen::AddIndexes()
{
	const auto Open = Query();
	const auto Fix = Open->Cost ? Member(*Open->Cost, TEXT("fix")) : nullptr;
	if (!Fix) return;
	TArray<FString> Done;
	for (const auto& Item : Items(*Fix, TEXT("add")))
	{
		const FString Table = Str(*Item->AsObject(), TEXT("table")), Column = Str(*Item->AsObject(), TEXT("column"));
		const auto Info = Source.Call(TEXT("schema_info"), Json({{TEXT("table"), Table}}));
		const auto Design = Info ? Member(*Info, TEXT("design")) : nullptr;
		if (!Design) return;
		for (const auto& Field : Items(*Design, TEXT("columns")))
			if (Str(*Field->AsObject(), TEXT("name")) == Column) Field->AsObject()->SetBoolField(TEXT("indexed"), true);
		const auto Plan = Source.Call(TEXT("schema_preview"), Json({{TEXT("design"), Design.ToSharedRef()}}));
		if (!Plan || !Source.Call(TEXT("schema_apply"), Json({{TEXT("design"), Design.ToSharedRef()}, {TEXT("expected_revision"), Str(*Plan, TEXT("revision"))}}))) return;
		Done.Add(Table + TEXT(".") + Column);
	}
	W.Redraw();
	W.Tell(FString::Printf(TEXT("Added %s on %s to the draft."), Done.Num() == 1 ? TEXT("an index") : TEXT("indexes"), *FString::Join(Done, TEXT(" and "))));
}

void FQueryScreen::ExportSql()
{
	const auto Open = Query();
	FString Path;
	if (!W.Outside.SaveFile(TEXT("Export query"), FPaths::ProjectSavedDir(), Open->Id + TEXT(".sql"), TEXT("SQL files|*.sql"), Path)) return;
	if (FFileHelper::SaveStringToFile(Open->Sql.TrimEnd() + TEXT("\n"), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) W.Tell(TEXT("Exported ") + ShortPath(Path) + TEXT("."));
	else W.Fail(TEXT("Could not write ") + Path + TEXT("."));
}

namespace
{
	const FScreenEntry QueryEntry(TEXT("query"), [](FWindow& W) { return MakeShared<FQueryScreen>(W); });
}
}
