// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLVisual.h"

#include "ESQLPropertyData.h"
#include "ESQLQueryWorkspace.h"
#include "Json/EFJsonLibrary.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Visual
{
using namespace ESQL::Properties;
using FChoices = TArray<FChoice>;

static TSharedRef<SWidget> Button(const FString& Title, TFunction<void()> Press)
{
	return SNew(SButton).Text(FText::FromString(Title)).OnClicked_Lambda([Press = MoveTemp(Press)]
	{
		Press();
		return FReply::Handled();
	});
}

static TSharedRef<SWidget> Label(const FString& Text)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true);
}

static FValues Items(const FDocument& Object, const TCHAR* Key)
{
	const FValues* Found;
	return Object->TryGetArrayField(Key, Found) ? *Found : FValues();
}

static FChoices Options(std::initializer_list<const TCHAR*> Titles)
{
	FChoices Result;
	for (const TCHAR* Title : Titles) Result.Add(FChoice{Title, Title});
	return Result;
}

static TSharedRef<SWidget> Choose(FChoices Choices, FString Value, TFunction<void(const FString&)> Select,
	const FString& Placeholder = {})
{
	if (!Placeholder.IsEmpty()) Choices.Insert(FChoice{TEXT(""), Placeholder}, 0);
	else if (Value.IsEmpty() && !Choices.ContainsByPredicate([](const FChoice& Item){ return Item.Value.IsEmpty(); }))
		Choices.Insert(FChoice{TEXT(""), TEXT("Select…")}, 0);
	return Picker(MoveTemp(Choices), [Value]{ return TOptional<FString>(Value); },
		[Select = MoveTemp(Select)](const FChoice* Selected)
		{
			if (Selected) Select(Selected->Value);
		}, false, [Value]{ return Value; });
}

static FDocument Pin(const FString& Prefix)
{
	auto Result = MakeShared<FJsonObject>();
	Result->SetStringField(TEXT("id"), Prefix + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower());
	return Result;
}

class SVisualDesigner final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVisualDesigner) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, FESQLWorkbench InWorkbench, const FString& Table,
		TFunction<void(bool)> InDirty, TFunction<void()> InClose)
	{
		Workbench = MoveTemp(InWorkbench);
		OnDirty = MoveTemp(InDirty);
		OnClose = MoveTemp(InClose);
		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Body, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(2, 6)
			[SAssignNew(Problem, STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f,.45f,.3f))]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Review, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(2, 6)
			[Button(TEXT("Close without saving"), [this]{ OnDirty(false); OnClose(); })]
		];
		auto Info = Call(TEXT("visual_info"), MakeShared<FJsonObject>());
		if (!Info) return;
		OpeningRevision = Read(*Info, TEXT("revision"));
		Tables = Info->GetObjectField(TEXT("tables"));
		Graphs = Info->GetObjectField(TEXT("designs"));
		if (!Tables->HasField(Table)) return Fail(TEXT("Open a table in the workbench first."));
		NewDesign(Table);
	}

private:
	FESQLWorkbench Workbench;
	TFunction<void(bool)> OnDirty;
	TFunction<void()> OnClose;
	TSharedPtr<SVerticalBox> Body, Review;
	TSharedPtr<STextBlock> Problem;
	FDocument Tables, Graphs, Design;
	FString BudgetText, OpenedIdentity, OpeningRevision;
	bool bDirty = false;

	void Fail(const FString& Message) { Problem->SetText(FText::FromString(Message)); }

	FDocument Call(const TCHAR* Action, TSharedRef<FJsonObject> Request)
	{
		FDocument Reply;
		FString Error;
		if (Workbench.Run(Action, Request, Reply, Error)) return Reply;
		Fail(Error);
		return nullptr;
	}

	void Add(TSharedRef<SWidget> Control) { Body->AddSlot().AutoHeight().Padding(1, 2)[Control]; }
	void Explain(const FString& Text) { Add(Label(Text)); }
	TSharedRef<SWrapBox> Bar()
	{
		auto Controls = SNew(SWrapBox).UseAllottedSize(true);
		Add(Controls);
		return Controls;
	}

	void Changed(bool bRender = true)
	{
		Review->ClearChildren();
		Fail({});
		bDirty = true;
		OnDirty(true);
		if (bRender) Draw();
	}

	void NewDesign(const FString& Table)
	{
		OpenedIdentity.Reset();
		Design = MakeShared<FJsonObject>();
		Design->SetStringField(TEXT("id"), TEXT("list_") + Table.Left(59));
		Review->ClearChildren();
		Design->SetStringField(TEXT("table"), Table);
		BudgetText = TEXT(R"({"class":"interaction","max_rows":100})");
		Draw();
	}

	void LoadDesign(const FString& Identity)
	{
		if (Identity.IsEmpty()) return;
		if (bDirty) return Fail(TEXT("Save or close this design before opening another."));
		OpenedIdentity = Identity;
		Design = Graphs->GetObjectField(Identity);
		BudgetText = Design->HasField(TEXT("budget"))
			? UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Design->GetObjectField(TEXT("budget"))))
			: TEXT(R"({"class":"interaction","max_rows":100})");
		Review->ClearChildren();
		Draw();
	}

	void Input(const FDocument& Object, const TCHAR* Field, const TCHAR* Hint)
	{
		Add(SNew(SEditableTextBox).HintText(FText::FromString(Hint)).Text(FText::FromString(Read(*Object, Field)))
			.OnTextChanged_Lambda([this, Object, Field](const FText& Value)
			{
				Object->SetStringField(Field, Value.ToString());
				Changed(false);
			}));
	}

	TSharedRef<SWidget> Select(const FDocument& Object, const TCHAR* Field, FChoices Choices)
	{
		return Choose(MoveTemp(Choices), Read(*Object, Field), [this, Object, Field](const FString& Value)
		{
			Object->SetStringField(Field, Value);
			Changed();
		});
	}

	void Append(const FDocument& Object, const TCHAR* Field, const FDocument& Item)
	{
		FValues List = Items(Object, Field);
		List.Add(MakeShared<FJsonValueObject>(Item));
		Object->SetArrayField(Field, List);
		Changed();
	}

	void EditList(TSharedRef<SWrapBox> Controls, FDocument Object, const TCHAR* Field, int32 Index)
	{
		if (Index > 0)
		{
			Controls->AddSlot().Padding(1)[Button(TEXT("Move up"), [this, Object, Field, Index]
			{
				auto List = Items(Object, Field);
				List.Swap(Index - 1, Index);
				Object->SetArrayField(Field, List);
				Changed();
			})];
		}
		Controls->AddSlot().Padding(1)[Button(TEXT("Remove"), [this, Object, Field, Index]
		{
			auto List = Items(Object, Field);
			List.RemoveAt(Index);
			Object->SetArrayField(Field, List);
			Changed();
		})];
	}

	FChoices TableChoices() const
	{
		FChoices Result;
		for (const auto& Entry : Tables->Values)
		{
			const FString Name(Entry.Key);
			const FString LabelText = Read(*Entry.Value->AsObject(), TEXT("database")) + TEXT(".") + Name;
			Result.Add(FChoice{Name, LabelText});
		}
		return Result;
	}

	FChoices Fields(const FString& Table) const
	{
		FChoices Result;
		if (!Tables->HasField(Table)) return Result;
		const auto Columns = Tables->GetObjectField(Table)->GetObjectField(TEXT("fields"));
		for (const auto& Column : Columns->Values)
		{
			FString Type = Read(*Column.Value->AsObject(), TEXT("type"));
			if (Type.IsEmpty()) continue;
			if (Column.Value->AsObject()->GetBoolField(TEXT("nullable"))) Type += TEXT("?");
			const FString Name(Column.Key);
			Result.Add(FChoice{Name, Name + TEXT("  ·  ") + Type});
		}
		return Result;
	}

	void DrawJoin(const FString& Left)
	{
		const auto Links = Items(Tables->GetObjectField(Left), TEXT("links"));
		if (!Design->HasField(TEXT("join")))
		{
			for (const auto& Entry : Links)
			{
				auto Link = Entry->AsObject();
				FString LabelText = TEXT("+ Join ") + Read(*Link, TEXT("table")) + TEXT(" on ");
				TArray<FString> Parts;
				for (const auto& Pair : Items(Link, TEXT("pairs")))
				{
					Parts.Add(Read(*Pair->AsObject(), TEXT("left")) + TEXT(" = ") + Read(*Pair->AsObject(), TEXT("right")));
				}
				Add(Button(LabelText + FString::Join(Parts, TEXT(", ")), [this, Link]
				{
					auto Relationship = MakeShared<FJsonObject>();
					Relationship->SetStringField(TEXT("table"), Read(*Link, TEXT("table")));
					Relationship->SetStringField(TEXT("kind"), TEXT("LEFT"));
					FValues Pairs;
					for (const auto& Pair : Items(Link, TEXT("pairs")))
						Pairs.Add(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>(*Pair->AsObject())));
					Relationship->SetArrayField(TEXT("pairs"), Pairs);
					Design->SetObjectField(TEXT("join"), Relationship);
					Changed();
				}));
			}
			Add(Choose(TableChoices(), {}, [this](const FString& Table)
			{
				if (Table.IsEmpty()) return;
				auto Join = MakeShared<FJsonObject>();
				Join->SetStringField(TEXT("table"), Table);
				Join->SetStringField(TEXT("kind"), TEXT("LEFT"));
				Design->SetObjectField(TEXT("join"), Join);
				Append(Join, TEXT("pairs"), MakeShared<FJsonObject>());
			}, TEXT("Map a join manually…")));
			return;
		}
		auto Join = Design->GetObjectField(TEXT("join"));
		const FString Right = Read(*Join, TEXT("table"));
		auto Controls = Bar();
		Controls->AddSlot()[Select(Join, TEXT("kind"), Options({TEXT("LEFT"), TEXT("INNER")}))];
		Controls->AddSlot().Padding(3)[Label(TEXT("JOIN  ") + Right + TEXT("  AS b"))];
		Controls->AddSlot()[Button(TEXT("Remove join"), [this]
		{
			Design->RemoveField(TEXT("join"));
			Changed();
		})];
		int32 Index = 0;
		for (const auto& Entry : Items(Join, TEXT("pairs")))
		{
			auto Pair = Entry->AsObject();
			auto Mapping = Bar();
			Mapping->AddSlot()[Select(Pair, TEXT("left"), Fields(Left))];
			Mapping->AddSlot().Padding(4)[Label(TEXT("="))];
			Mapping->AddSlot()[Select(Pair, TEXT("right"), Fields(Right))];
			EditList(Mapping, Join, TEXT("pairs"), Index++);
		}
		Add(Button(TEXT("+ Match another key part"), [this, Join]{ Append(Join, TEXT("pairs"), MakeShared<FJsonObject>()); }));
	}

	void Project(const FString& Side, const TArray<FString>& Names)
	{
		auto Columns = Items(Design, TEXT("columns"));
		TSet<FString> Used;
		for (const auto& Entry : Columns) Used.Add(Read(*Entry->AsObject(), TEXT("alias")));
		for (const auto& Column : Names)
		{
			auto Item = Pin(TEXT("out_"));
			Item->SetStringField(TEXT("side"), Side);
			Item->SetStringField(TEXT("column"), Column);
			FString Alias = Column;
			for (int32 N = 2; Used.Contains(Alias); ++N)
				Alias = Column.Left(56) + TEXT("_") + FString::FromInt(N);
			Used.Add(Alias);
			Item->SetStringField(TEXT("alias"), Alias);
			Columns.Add(MakeShared<FJsonValueObject>(Item));
		}
		Design->SetArrayField(TEXT("columns"), Columns);
		Changed();
	}

	void PickField(const FString& Table, const FString& Side, bool bFilter)
	{
		const FString Title = FString(bFilter ? TEXT("+ Filter ") : TEXT("+ Output ")) + Table + (Side == TEXT("right") ? TEXT(" (b)") : TEXT(" (a)"));
		auto Choices = Fields(Table);
		auto Controls = Bar();
		if (!bFilter && !Choices.IsEmpty())
		{
			Controls->AddSlot()[Button(TEXT("All fields from ") + Table, [this, Side, Table]
			{
				TArray<FString> Names;
				for (const auto& Choice : Fields(Table)) Names.Add(Choice.Value);
				Project(Side, Names);
			})];
		}
		Controls->AddSlot()[Choose(MoveTemp(Choices), {}, [this, Side, bFilter](const FString& Column)
		{
			if (Column.IsEmpty()) return;
			if (!bFilter) return Project(Side, {Column});
			auto Item = Pin(TEXT("in_"));
			Item->SetStringField(TEXT("side"), Side);
			Item->SetStringField(TEXT("column"), Column);
			Item->SetStringField(TEXT("op"), TEXT("="));
			Item->SetStringField(TEXT("name"), Column);
			Item->SetBoolField(TEXT("on"), Side == TEXT("right"));
			Append(Design, TEXT("filters"), Item);
		}, Title)];
	}

	void DrawPins(bool bFilter)
	{
		Explain(bFilter ? TEXT("Filters   ·   ON retains unmatched rows of a LEFT JOIN.")
			: TEXT("Outputs   ·   Non-aggregate fields become group keys."));
		const TCHAR* Field = bFilter ? TEXT("filters") : TEXT("columns");
		int32 Index = 0;
		for (const auto& Entry : Items(Design, Field))
		{
			const auto Spec = Entry->AsObject();
			FString Prefix = Read(*Spec, TEXT("side")) == TEXT("right") ? TEXT("b.") : TEXT("a.");
			Explain(Prefix + Read(*Spec, TEXT("column")) + TEXT("   ·   ") + Read(*Spec, TEXT("id")));
			auto Controls = Bar();
			if (bFilter)
			{
				Controls->AddSlot()[Select(Spec, TEXT("op"), Options({TEXT("="), TEXT("!="), TEXT("<"), TEXT("<="),
					TEXT(">"), TEXT(">="), TEXT("LIKE"), TEXT("IS NULL"), TEXT("IS NOT NULL")}))];
				bool bOn = false;
				Spec->TryGetBoolField(TEXT("on"), bOn);
				if (Design->HasField(TEXT("join")) || bOn)
				{
					Controls->AddSlot()[Button(bOn ? TEXT("ON → WHERE") : TEXT("WHERE → ON"), [this, Spec, bOn]
					{
						Spec->SetBoolField(TEXT("on"), !bOn);
						Changed();
					})];
				}
				if (!Read(*Spec, TEXT("op")).StartsWith(TEXT("IS "))) Input(Spec, TEXT("name"), TEXT("Parameter name"));
			}
			else
			{
				auto Functions = Options({TEXT("COUNT"), TEXT("MIN"), TEXT("MAX"), TEXT("SUM"), TEXT("AVG")});
				Functions.Insert(FChoice{TEXT(""), TEXT("Value")}, 0);
				Controls->AddSlot()[Select(Spec, TEXT("aggregate"), MoveTemp(Functions))];
				bool bHidden = false;
				Spec->TryGetBoolField(TEXT("hidden"), bHidden);
				Controls->AddSlot()[Button(bHidden ? TEXT("Show") : TEXT("Hide"), [this, Spec, bHidden]
				{
					Spec->SetBoolField(TEXT("hidden"), !bHidden);
					Changed();
				})];
				Input(Spec, TEXT("alias"), TEXT("SQL result alias"));
				Input(Spec, TEXT("member"), TEXT("Blueprint member (defaults from alias)"));
			}
			EditList(Controls, Design, Field, Index++);
		}
		PickField(Read(*Design, TEXT("table")), TEXT("left"), bFilter);
		if (Design->HasField(TEXT("join")))
			PickField(Read(*Design->GetObjectField(TEXT("join")), TEXT("table")), TEXT("right"), bFilter);
	}

	void DrawOrder()
	{
		FChoices Outputs;
		for (const auto& Entry : Items(Design, TEXT("columns")))
		{
			const auto Spec = Entry->AsObject();
			bool bHidden = false;
			if (Spec->TryGetBoolField(TEXT("hidden"), bHidden) && bHidden) continue;
			Outputs.Add(FChoice{Read(*Spec, TEXT("id")), Read(*Spec, TEXT("alias"))});
		}
		int32 Index = 0;
		for (const auto& Entry : Items(Design, TEXT("order")))
		{
			auto Controls = Bar();
			Controls->AddSlot()[Select(Entry->AsObject(), TEXT("id"), Outputs)];
			Controls->AddSlot()[Select(Entry->AsObject(), TEXT("direction"), Options({TEXT("ASC"), TEXT("DESC")}))];
			EditList(Controls, Design, TEXT("order"), Index++);
		}
		Add(Choose(MoveTemp(Outputs), {}, [this](const FString& Id)
		{
			if (Id.IsEmpty()) return;
			auto Sort = MakeShared<FJsonObject>();
			Sort->SetStringField(TEXT("id"), Id);
			Sort->SetStringField(TEXT("direction"), TEXT("ASC"));
			Append(Design, TEXT("order"), Sort);
		}, TEXT("+ Sort by output")));
	}

	void Draw()
	{
		Body->ClearChildren();
		Explain(TEXT("Visual query   ·   Selected fields keep their pin IDs when moved or renamed."));
		if (!bDirty)
		{
			FChoices Saved;
			for (const auto& Pair : Graphs->Values) Saved.Add(FChoice{FString(Pair.Key), FString(Pair.Key)});
			if (!Saved.IsEmpty())
				Add(Choose(MoveTemp(Saved), {}, [this](const FString& Id){ LoadDesign(Id); }, TEXT("Open a saved graph…")));
		}
		Input(Design, TEXT("id"), TEXT("Query name"));
		const FString Left = Read(*Design, TEXT("table"));
		Explain(TEXT("FROM   ") + Left + TEXT("   AS a"));
		if (!Tables->HasField(Left)) return Fail(TEXT("Source table no longer exists."));
		if (!bDirty)
		{
			Add(Choose(TableChoices(), {}, [this](const FString& Table)
			{
				if (bDirty) return Fail(TEXT("Save or close this design before switching tables."));
				if (!Table.IsEmpty()) NewDesign(Table);
			}, TEXT("Start from another table…")));
		}
		DrawJoin(Left);
		DrawPins(false);
		DrawPins(true);
		DrawOrder();
		Explain(TEXT("Budget   ·   Frame queries need a fixtures array of typed parameter sets."));
		Add(SNew(SMultiLineEditableTextBox).AutoWrapText(true).Text(FText::FromString(BudgetText))
			.OnTextChanged_Lambda([this](const FText& Value)
			{
				BudgetText = Value.ToString();
				Changed(false);
			}));
		Add(Button(TEXT("Generate SQL and pins"), [this]{ Compile(); }));
	}

	void Compile()
	{
		Review->ClearChildren();
		Fail({});
		const FString Identity = Read(*Design, TEXT("id"));
		if (Graphs->HasField(Identity) && !Exact(Identity, OpenedIdentity))
			return Fail(TEXT("This query already exists. Open its saved graph or choose another name."));
		FEFJsonObject Budget;
		if (!UEFJsonLibrary::ParseJsonObject(BudgetText, Budget) || !Budget.IsValid())
			return Fail(TEXT("Enter a valid JSON budget object."));
		Design->SetObjectField(TEXT("budget"), Budget.Object);
		auto Request = MakeShared<FJsonObject>();
		Request->SetObjectField(TEXT("design"), Design);
		Request->SetStringField(TEXT("expected_revision"), OpeningRevision);
		auto Result = Call(TEXT("visual_compile"), Request);
		if (!Result) return;
		const auto Contract = Result->GetObjectField(TEXT("contract"));
		Review->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(240)
			[SNew(SMultiLineEditableTextBox).AutoWrapText(true).IsReadOnly(true)
			.Text(FText::FromString(Read(*Result, TEXT("sql"))))]];
		Review->AddSlot().AutoHeight()[Label(TEXT("Contract   ·   ") + Read(*Contract, TEXT("cardinality")))];
		for (bool bInput : {true, false})
		{
			for (const auto& Entry : Items(Contract, bInput ? TEXT("parameters") : TEXT("columns")))
			{
				const auto Field = Entry->AsObject();
				FString PinText = bInput ? TEXT("In   ") + Read(*Field, TEXT("name"))
					: TEXT("Out   ") + Read(*Field, TEXT("alias")) + TEXT(" → ") + Read(*Field, TEXT("member"));
				PinText += TEXT("   ·   ") + Read(*Field, TEXT("type")) + TEXT("   ·   ") + Read(*Field, TEXT("id"));
				Review->AddSlot().AutoHeight().Padding(1, 2)[Label(PinText)];
			}
		}
		Review->AddSlot().AutoHeight().Padding(1, 4)[Button(TEXT("Save query to draft"), [this, Result]
		{
			auto Save = MakeShared<FJsonObject>();
			Save->SetObjectField(TEXT("design"), Result->GetObjectField(TEXT("design")));
			Save->SetStringField(TEXT("expected_revision"), Read(*Result, TEXT("revision")));
			if (Call(TEXT("visual_save"), Save))
			{
				OnDirty(false);
				OnClose();
			}
		})];
		Review->AddSlot().AutoHeight().Padding(1, 4)[MakeQueryWorkspace(Workbench, Result)];
	}
};
}

TSharedRef<SWidget> ESQL::MakeVisualDesigner(const FESQLWorkbench& Workbench, const FString& Table,
	TFunction<void(bool)> OnDirty, TFunction<void()> OnClose)
{
	return SNew(Visual::SVisualDesigner, Workbench, Table, MoveTemp(OnDirty), MoveTemp(OnClose));
}
