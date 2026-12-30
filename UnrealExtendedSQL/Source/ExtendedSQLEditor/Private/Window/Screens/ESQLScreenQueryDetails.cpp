// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLScreenQuery.h"

namespace ESQL::Window
{
namespace
{
	struct FKind { const TCHAR* Id; const TCHAR* Title; };
	/** The names of the pin types, as Blueprint shows them. The last two are texts with a meaning. */
	constexpr FKind Kinds[] = {{TEXT("text"), TEXT("String")}, {TEXT("int64"), TEXT("Int64")}, {TEXT("int32"), TEXT("Int32")}, {TEXT("double"), TEXT("Double")},
		{TEXT("bool"), TEXT("Boolean")}, {TEXT("bytes"), TEXT("Bytes")}, {TEXT("json"), TEXT("JSON")}, {TEXT("localized"), TEXT("Text")}};

	TArray<FOption> TypeChoices(bool bOutput)
	{
		TArray<FOption> Result;
		for (const FKind& Kind : Kinds)
			if (bOutput || &Kind < Kinds + 6) Result.Append({FOption(FString(Kind.Id), FString(Kind.Title)), FOption(FString(Kind.Id) + TEXT("?"), FString(Kind.Title) + TEXT("?"))});
		return Result;
	}

	FString TypeOf(const FJsonObject& Pin)
	{
		FString Type = Str(Pin, TEXT("type"));
		const bool bOptional = Type.RemoveFromEnd(TEXT("?"));
		const FString Special = Str(Pin, TEXT("pin"));
		return (Special.IsEmpty() ? Type : Special) + (bOptional ? TEXT("?") : TEXT(""));
	}

	FString DefaultOf(const FJsonObject& Pin)
	{
		const auto Default = Pin.TryGetField(TEXT("default"));
		return !Default ? FString() : Default->IsNull() ? FString(TEXT("NULL")) : Plain(*Default);
	}

	bool Whole(const FString& Text, int32 Least, int32& Number, FString& Error)
	{
		const FString Trimmed = Text.TrimStartAndEnd();
		if (LexTryParseString(Number, *Trimmed) && LexToString(Number) == Trimmed && Number >= Least) return true;
		Error = FString::Printf(TEXT("Enter a whole number of at least %d."), Least);
		return false;
	}

	FString FixtureText(const FJsonObject& Budget)
	{
		TArray<FString> All;
		for (const auto& Item : Items(Budget, TEXT("fixtures")))
		{
			TArray<FString> One;
			for (const auto& Value : Item->AsObject()->Values) One.Add(FString(Value.Key) + TEXT(" = ") + (IsNull(*Value.Value->AsObject()) ? FString(TEXT("NULL")) : Str(*Value.Value->AsObject(), TEXT("value"))));
			All.Add(One.IsEmpty() ? FString(TEXT("no values")) : FString::Join(One, TEXT(", ")));
		}
		return FString::Join(All, TEXT(" · "));
	}

	FWidget Stack(const FItems& Items) { return Col(Items, 8); }
}

FPanel FQueryScreen::Details()
{
	const auto Open = Query();
	if (!Open) return {TEXT("Query details"), {Blank(TEXT("No query to inspect."))}};
	FPanel Panel;
	Panel.Title = TEXT("Query details");
	Panel.Body = {Section(TEXT("Parameters"), {Stack(Parameters(*Open))}), Section(TEXT("Cost check"), {Stack(CostCheck(*Open))})};
	if (!Open->IsVisual() && Open->Contract && Open->IsSaved()) Panel.Body.Add(Section(TEXT("Contract"), {Stack(ContractPart(*Open))}));
	Panel.Body.Add(Section(TEXT("Query source"), SourcePart(*Open)));
	const FString Locked = Source.Locked();
	const bool bMany = Source.Project().Json && Flag(*Source.Project().Json, TEXT("benchmark"));
	FInput Look;
	Look.bDisabled = !bMany;
	Look.Class = TEXT("small");
	if (!bMany) Look.Tip = TEXT("Add seeds/benchmark.sql to test with many rows.");
	Panel.Body.Add(Section(TEXT("Execution"), {P(FString::Printf(TEXT("A disposable SQLite snapshot reads the %s. Results are capped at 200 rows, 256k characters or four seconds. Click a JSON cell to inspect it."),
		Locked.IsEmpty() ? TEXT("current draft") : TEXT("opened file")), TEXT("small mute")),
		Locked.IsEmpty() ? Row({Check(TEXT("vq:benchmark"), TEXT("Include benchmark data"), bBenchmark && bMany, Look)}) : None()}));
	return Panel;
}

FItems FQueryScreen::Parameters(const FOpenQuery& Open) const
{
	FItems Result;
	for (const auto& Item : Open.Inputs)
	{
		const FString Name = Str(*Item, TEXT("name"));
		FWidget Control = Queries.Control(*Item);
		if (Flag(*Item, TEXT("optional")))
		{
			FInput Look;
			Look.Label = Name + TEXT(" is NULL");
			Look.Class = TEXT("small");
			Control = Row({Grow(Control), Check(TEXT("vq:null:") + Name, TEXT("NULL"), !Queries.Value(*Item), Look)});
		}
		Result.Add(Field(TEXT(":") + Name, Control));
	}
	if (Result.IsEmpty()) Result.Add(P(Open.IsChecking() && !Open.Cost ? TEXT("Reading the query…") : TEXT("No parameters. Add a filter, or write :name in SQL."), TEXT("small mute")));
	return Result;
}

FItems FQueryScreen::CostCheck(const FOpenQuery& Open) const
{
	const auto Note = [](const TCHAR* Words) { return P(Words, TEXT("mute small")); };
	if (Open.bCommand) return {Note(TEXT("A command changes the world. Rehearse runs it on a scratch copy and shows the changed rows."))};
	if (!Open.Cost) return {Note(TEXT("Reading the plan…"))};
	const auto& Cost = *Open.Cost;
	const auto Budget = Member(Cost, TEXT("budget"));
	const bool bRan = Counted.Reply && Counted.For == Signature(Open);
	const int32 Rows = bRan ? Items(*Counted.Reply, TEXT("rows")).Num() : 0, Steps = bRan ? Int(*Counted.Reply, TEXT("steps")) : 0;
	const bool bMore = bRan && Flag(*Counted.Reply, TEXT("more")), bTooMany = bRan && (bMore || Rows > FrameRows);
	FItems Result;
	if (!Str(Cost, TEXT("error")).IsEmpty()) Result.Add(Note(TEXT("SQLite cannot plan this statement yet.")));
	else
	{
		TArray<FString> Problems = Strings(Cost, TEXT("problems"));
		const bool bPlan = !Problems.IsEmpty(), bReads = !Flag(Cost, TEXT("writes")) && !(bPlan && Problems[0] == TEXT("It is not a query."));
		if (bTooMany) Problems.Add(FString::Printf(TEXT("It returned more than %d rows, or more text than the preview reads."), FrameRows));
		Result.Add(Row({Tag(Problems.IsEmpty() ? TEXT("No plan warnings") : TEXT("Frame budget warning"), Problems.IsEmpty() ? TEXT("ok") : TEXT("warn"))}));
		for (const FString& Problem : Problems) Result.Add(P(Problem, TEXT("small")));
		const auto Fix = Member(Cost, TEXT("fix"));
		if (!bReads) {}
		else if (Problems.IsEmpty()) Result.Add(Note(TEXT("This is a plan estimate. Verify row and step limits on representative data before using a frame query.")));
		else if (Fix)
		{
			Result.Append({P(bTooMany ? TEXT("This index improves the plan. The result still exceeds the preview limit.") : TEXT("This index clears the plan warnings."), TEXT("small")),
				Pre(Str(*Fix, TEXT("sql")), TEXT("small")), Btn(TEXT("copyIndex"), TEXT("Copy index"), TEXT("copy"), TEXT(""))});
			if (!Items(*Fix, TEXT("add")).IsEmpty() && Source.Locked().IsEmpty()) Result.Add(Btn(TEXT("addIndex"), TEXT("Add this index"), TEXT("plus"), TEXT(""), TEXT("Add it to the design of the table")));
			Result.Add(Note(TEXT("SQLite planned the query on a scratch copy. Every index also costs space and write time.")));
		}
		else if (bPlan && Flag(Cost, TEXT("tried"))) Result.Add(Note(TEXT("No simple index fixes this. Give the query an interaction or background budget.")));
		else if (!bPlan) Result.Add(Note(TEXT("Choose a narrower filter, or give the query an interaction or background budget.")));
		else Result.Add(Note(TEXT("Add an index or a LIMIT, or give the query an interaction or background budget.")));
	}
	if (!Budget) return Result;
	const FString Class = Str(*Budget, TEXT("class"));
	const int32 MaxRows = Int(*Budget, TEXT("max_rows")), MaxSteps = Int(*Budget, TEXT("max_steps"));
	Result.Append({Field(TEXT("Budget"), Small(Class.Left(1).ToUpper() + Class.Mid(1))),
		Field(TEXT("Rows"), Text(bRan ? FString::Printf(TEXT("%d%s of %d"), Rows, bMore ? TEXT("+") : TEXT(""), MaxRows) : FString::Printf(TEXT("Up to %d"), MaxRows), bRan && (bMore || Rows > MaxRows) ? TEXT("small red") : TEXT("small"))),
		Field(TEXT("Steps"), Text(bRan ? FString::Printf(TEXT("%d of %d"), Steps, MaxSteps) : FString::Printf(TEXT("Up to %d"), MaxSteps), bRan && Steps > MaxSteps ? TEXT("small red") : TEXT("small")))});
	return Result;
}

FItems FQueryScreen::ContractPart(const FOpenQuery& Open) const
{
	const auto& Contract = *Open.Contract;
	const auto Wrong = IsCurrent(Open) && Run.Reply ? Member(*Run.Reply, TEXT("wrong")) : nullptr;
	const auto Edit = [](const FString& Id, const FString& Label, const FString& Value, const TCHAR* Hint = TEXT(""))
	{
		FInput Look;
		Look.Label = Label;
		Look.Hint = Hint;
		return Input(TEXT("vq:") + Id, Value, Look);
	};
	const auto Choose = [](const FString& Id, const FString& Label, const TArray<FOption>& Values, const FString& Value)
	{
		FInput Look;
		Look.Label = Label;
		return Select(TEXT("vq:") + Id, Values, Value, Look);
	};
	FItems Result;
	const auto Reason = [&](const FString& PinId)
	{
		const FString Why = Wrong ? Str(*Wrong, *PinId) : FString();
		if (!Why.IsEmpty()) Result.Add(P(Why, TEXT("small red")));
	};
	const auto& Columns = Items(Contract, TEXT("columns"));
	if (!Columns.IsEmpty())
		Result.Add(Field(TEXT("Returns"), Choose(TEXT("returns"), TEXT("Returns"), {FOption(TEXT("many"), TEXT("Rows")), FOption(TEXT("one"), TEXT("One row")),
			FOption(TEXT("optional"), TEXT("One row or none")), FOption(TEXT("scalar"), TEXT("One value"))}, Str(Contract, TEXT("cardinality")))));
	if (!Open.bCommand)
	{
		const auto Budget = Member(Contract, TEXT("budget"));
		const FString Class = Budget ? Str(*Budget, TEXT("class")) : FString(TEXT("interaction"));
		const auto Limits = Open.Cost ? Member(*Open.Cost, TEXT("budget")) : nullptr;
		const int32 Rows = Limits ? Int(*Limits, TEXT("max_rows")) : Budget ? Int(*Budget, TEXT("max_rows")) : 200;
		Result.Append({Field(TEXT("Budget"), Choose(TEXT("budget"), TEXT("Budget"), {FOption(TEXT("frame"), TEXT("Frame")), FOption(TEXT("interaction"), TEXT("Interaction")), FOption(TEXT("background"), TEXT("Background"))}, Class)),
			Field(TEXT("Row limit"), Edit(TEXT("maxrows"), TEXT("Row limit"), LexToString(Rows)))});
		if (Class == TEXT("frame"))
			Result.Append({P(TEXT("Every build measures it with ") + FixtureText(*Budget) + TEXT("."), TEXT("mute small")), Btn(TEXT("vqFixture"), TEXT("Use the current values"), TEXT("check"))});
	}
	Result.Add(Field(TEXT("Version"), Edit(TEXT("version"), TEXT("Version"), LexToString(Int(Contract, TEXT("version"))))));
	if (Open.bCommand)
	{
		const auto& Counts = Items(Contract, TEXT("expect_rows"));
		const auto Reasons = Strings(Contract, TEXT("refused_as"));
		for (int32 I = 0; I < Counts.Num(); ++I)
			Result.Add(Field(FString::Printf(TEXT("Statement %d"), I + 1), Row({
				Fixed(Edit(FString::Printf(TEXT("expect:%d"), I), FString::Printf(TEXT("Rows that statement %d changes"), I + 1), LexToString(static_cast<int32>(Counts[I]->AsNumber()))), 52),
				Grow(Edit(FString::Printf(TEXT("refused:%d"), I), FString::Printf(TEXT("Reason when statement %d does not fit"), I + 1), Reasons.IsValidIndex(I) ? Reasons[I] : FString(), TEXT("Refused as…")))})));
	}
	for (const auto& Item : Items(Contract, TEXT("parameters")))
	{
		const auto& Pin = *Item->AsObject();
		const FString Id = Str(Pin, TEXT("id")), Name = Str(Pin, TEXT("name"));
		Result.Add(Field(TEXT(":") + Name, Row({Grow(Choose(TEXT("pin:") + Id, Name + TEXT(" type"), TypeChoices(false), TypeOf(Pin))),
			Grow(Edit(TEXT("default:") + Id, Name + TEXT(" default"), DefaultOf(Pin), TEXT("No default")))})));
		Reason(Id);
	}
	for (const auto& Item : Columns)
	{
		const auto& Pin = *Item->AsObject();
		const FString Id = Str(Pin, TEXT("id")), Name = Str(Pin, TEXT("alias"));
		Result.Add(Field(Name, Choose(TEXT("pin:") + Id, Name + TEXT(" type"), TypeChoices(true), TypeOf(Pin))));
		Reason(Id);
	}
	Result.Add(P(Open.bCommand ? TEXT("The numbers say how many rows each statement must change. Otherwise the game refuses the whole command.") : TEXT("New outputs get their type when the query is saved."), TEXT("small mute")));
	return Result;
}

FItems FQueryScreen::SourcePart(const FOpenQuery& Open) const
{
	const bool bSql = !Open.IsVisual();
	FItems Result = {Field(TEXT("Owner"), Tag(bSql ? (Open.IsScratch() ? TEXT("SQL scratch") : TEXT("SQL file")) : TEXT("Visual graph"), TEXT("info")))};
	if (!Open.Problem.IsEmpty())
	{
		Result.Add(Notice(Open.Problem, TEXT("warn")));
		if (!bSql && Open.Problem.Contains(TEXT("Raise the version"))) Result.Add(Btn(TEXT("vqVersion"), TEXT("Raise the version"), TEXT("plus"), TEXT("")));
	}
	if (!Open.Notice.IsEmpty()) Result.Append({Notice(Open.Notice, TEXT("warn")), Btn(TEXT("vqAccept"), TEXT("Accept the repaired query"), TEXT("check"), TEXT(""))});
	const FString Locked = Source.Locked();
	if (!Locked.IsEmpty())
	{
		Result.Append({P(bSql ? TEXT("This SQL stays in memory. Visual returns to the last query graph.") : TEXT("Choose a table in FROM. SQL forks the generated statement into a scratch query."), TEXT("small mute")),
			P(TEXT("Queries read the entire working copy. Use Edit SQL to apply writes."), TEXT("mute")), Btn(TEXT("dbSQL"), TEXT("Edit SQL"), TEXT("edit"), TEXT(""))});
	}
	else Result.Add(P(bSql ? TEXT("Save query writes the SQL file and its contract into the draft. Visual opens the last graph without importing this text.")
		: TEXT("Choose a table in FROM. SQL forks the generated statement into a scratch query."), TEXT("small mute")));
	Result.Add(Btn(TEXT("nameQuery"), TEXT("Save as named query"), TEXT("save"), TEXT(""), Locked, !Locked.IsEmpty()));
	if (Open.IsSaved()) Result.Add(Btn(TEXT("deleteQuery"), TEXT("Delete query"), TEXT("trash"), TEXT("clear red")));
	if (Queries.Has(TEXT("scratch")) && Open.Id != TEXT("scratch")) Result.Add(Btn(TEXT("resumeQuery"), TEXT("Resume scratch SQL"), TEXT("history")));
	Result.Append({Btn(TEXT("copyQuery"), TEXT("Copy SQL"), TEXT("copy"), TEXT("")), Btn(TEXT("queryFile"), TEXT("Export query"), TEXT("download"), TEXT("")),
		Btn(TEXT("tab:bp"), TEXT("View visual query pins"), TEXT("bp"))});
	return Result;
}

bool FQueryScreen::ChangeContract(FOpenQuery& Open, const FString& Key, const FString& Rest, const FString& Value, FString& Error)
{
	if (!Open.Contract) return true;
	auto& Contract = *Open.Contract;
	int32 Number = 0;
	const auto Budget = [&Contract]
	{
		const auto Old = Member(Contract, TEXT("budget"));
		return Old ? Copy(*Old) : Json({{TEXT("class"), TEXT("interaction")}});
	};
	if (Key == TEXT("returns")) Contract.SetStringField(TEXT("cardinality"), Value);
	else if (Key == TEXT("budget"))
	{
		const auto Old = Member(Contract, TEXT("budget"));
		const auto Now = Budget();
		Now->SetStringField(TEXT("class"), Value);
		Now->RemoveField(TEXT("fixtures"));
		Contract.SetObjectField(TEXT("budget"), Now);
		if (Value != TEXT("frame") || Open.UseFixture(Error)) return true;
		if (Old) Contract.SetObjectField(TEXT("budget"), Old);
		else Contract.RemoveField(TEXT("budget"));
		return false;
	}
	else if (Key == TEXT("maxrows") || Key == TEXT("version"))
	{
		if (!Whole(Value, 1, Number, Error)) return false;
		if (Key == TEXT("version")) { Contract.SetNumberField(TEXT("version"), Number); return true; }
		const auto Now = Budget();
		Now->SetNumberField(TEXT("max_rows"), Number);
		Contract.SetObjectField(TEXT("budget"), Now);
	}
	else if (Key == TEXT("expect"))
	{
		if (!Whole(Value, 0, Number, Error)) return false;
		FCells Counts = Items(Contract, TEXT("expect_rows"));
		if (const int32 At = FCString::Atoi(*Rest); Counts.IsValidIndex(At)) Counts[At] = MakeShared<FJsonValueNumber>(Number);
		Contract.SetArrayField(TEXT("expect_rows"), Counts);
	}
	else if (Key == TEXT("refused"))
	{
		const auto Old = Strings(Contract, TEXT("refused_as"));
		TArray<FString> Reasons;
		for (int32 I = 0; I < Items(Contract, TEXT("expect_rows")).Num(); ++I)
		{
			const FString Reason = I == FCString::Atoi(*Rest) ? Value.TrimStartAndEnd() : Old.IsValidIndex(I) ? Old[I] : FString();
			Reasons.Add(Reason.IsEmpty() ? FString(TEXT("refused")) : Reason);
		}
		Contract.SetField(TEXT("refused_as"), FEntry(TEXT("refused_as"), Reasons).Value);
	}
	else if (const auto Pin = Open.Pin(Rest))
	{
		FString Type = Str(*Pin, TEXT("type"));
		Type.RemoveFromEnd(TEXT("?"));
		if (Key == TEXT("pin"))
		{
			FString Base = Value;
			const bool bOptional = Base.RemoveFromEnd(TEXT("?")), bSpecial = Base == TEXT("json") || Base == TEXT("localized");
			Pin->RemoveField(TEXT("pin"));
			Pin->RemoveField(TEXT("default"));
			if (bSpecial) Pin->SetStringField(TEXT("pin"), Base);
			Pin->SetStringField(TEXT("type"), (bSpecial ? FString(TEXT("text")) : Base) + (bOptional ? TEXT("?") : TEXT("")));
		}
		else if (Key == TEXT("default"))
		{
			if (Value.IsEmpty()) { Pin->RemoveField(TEXT("default")); return true; }
			const auto Made = FOpenQueries::CellOf(Type, Value, TEXT(":") + Str(*Pin, TEXT("name")), Error);
			if (!Made) return false;
			if (Type == TEXT("bytes")) { Error = TEXT("A bytes input cannot have a default."); return false; }
			const FString Text = Str(*Made, TEXT("value"));
			if (Type == TEXT("text")) Pin->SetStringField(TEXT("default"), Text);
			else if (Type == TEXT("bool")) Pin->SetBoolField(TEXT("default"), Text == TEXT("1"));
			else
			{
				const double Now = FCString::Atod(*Text);
				if (Type != TEXT("double") && FMath::Abs(Now) > 9007199254740991.) { Error = TEXT("A default holds whole numbers up to 9007199254740991."); return false; }
				Pin->SetNumberField(TEXT("default"), Now);
			}
		}
	}
	return true;
}
}
