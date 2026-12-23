// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAuthoring.h"

#include "ESQLPropertyData.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Authoring
{
using FValues = TArray<TSharedPtr<FJsonValue>>;
using FObject = TSharedPtr<FJsonObject>;

static FString Read(const FJsonObject& Object, const TCHAR* Key)
{
	FString Result;
	Object.TryGetStringField(Key, Result);
	return Result;
}

static FValues Strings(const TArray<FString>& Values)
{
	FValues Result;
	for (const FString& Value : Values) Result.Add(MakeShared<FJsonValueString>(Value));
	return Result;
}

static FString Joined(const FJsonObject& Object, const TCHAR* Key)
{
	TArray<FString> Parts;
	Object.TryGetStringArrayField(Key, Parts);
	return FString::Join(Parts, TEXT(", "));
}

static FObject NewColumn()
{
	auto Column = MakeShared<FJsonObject>();
	Column->SetStringField(TEXT("type"), TEXT("TEXT"));
	return Column;
}

static TSharedRef<SWidget> Action(const FString& Title, TFunction<void()> Execute)
{
	return SNew(SButton).Text(FText::FromString(Title)).OnClicked_Lambda([Execute = MoveTemp(Execute)]
	{
		Execute();
		return FReply::Handled();
	});
}

class SAuthoringPane final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAuthoringPane) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, FForm InForm)
	{
		Form = MoveTemp(InForm);
		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Body, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(2, 6)
			[SAssignNew(Problem, STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f,.45f,.3f))]
			+ SVerticalBox::Slot().AutoHeight()[Action(TEXT("Cancel"), [this]{ Form.OnDirty(false); Form.Done(nullptr); })]
		];
		switch (Form.Mode)
		{
		case EMode::Json: Tree(); break;
		case EMode::Paste: Paste(); break;
		case EMode::Insert: Insert(); break;
		default: Schema(); break;
		}
	}

private:
	FForm Form;
	TSharedPtr<SVerticalBox> Body;
	TSharedPtr<STextBlock> Problem;
	TSharedPtr<SVerticalBox> Proposal;
	FObject Description, Design;
	TArray<FString> Path, ParentKinds;
	int32 Offset = 0;
	bool bDirty = false;

	void Fail(const FString& Message) { Problem->SetText(FText::FromString(Message)); }

	void Changed()
	{
		if (Proposal) Proposal->ClearChildren();
		Form.Request->RemoveField(TEXT("expected_revision"));
		Form.Request->RemoveField(TEXT("expected_candidate_digest"));
		Fail({});
		bDirty = true;
		Form.OnDirty(true);
	}

	FObject Call(const TCHAR* Name, TSharedRef<FJsonObject> Data)
	{
		FString Error;
		FObject Reply;
		if (Form.Workbench.Run(Name, Data, Reply, Error)) return Reply;
		Fail(Error);
		return nullptr;
	}

	void Apply(const TCHAR* Name)
	{
		Form.Request->SetNumberField(TEXT("limit"), 32);
		if (FObject Reply = Call(Name, Form.Request))
		{
			Form.OnDirty(false);
			Form.Done(Reply);
		}
	}

	void Add(TSharedRef<SWidget> Widget)
	{
		Body->AddSlot().AutoHeight().Padding(1, 3)[Widget];
	}

	void Caption(const FString& Text)
	{
		Add(SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true));
	}

	TSharedRef<SWrapBox> Bar()
	{
		auto Result = SNew(SWrapBox).UseAllottedSize(true);
		Add(Result);
		return Result;
	}

	void Input(const FObject& Target, const TCHAR* Key, const FString& Hint, bool bList = false)
	{
		Add(SNew(SEditableTextBox).HintText(FText::FromString(Hint))
			.Text(FText::FromString(bList ? Joined(*Target, Key) : Read(*Target, Key)))
			.OnTextChanged_Lambda([this, Target, Key, bList](const FText& Text)
			{
				if (bList)
				{
					TArray<FString> Parts;
					Text.ToString().ParseIntoArray(Parts, TEXT(","), false);
					for (FString& Part : Parts) Part.TrimStartAndEndInline();
					Target->SetArrayField(Key, Strings(Parts));
				}
				else Target->SetStringField(Key, Text.ToString());
				Changed();
			}));
	}

	void Multiline(const FObject& Target, const TCHAR* Key, const FString& Hint)
	{
		const FString Original = Read(*Target, Key);
		Add(SNew(SBox).MinDesiredHeight(80).MaxDesiredHeight(240)
			[SNew(SMultiLineEditableTextBox).AutoWrapText(true).HintText(FText::FromString(Hint))
				.Text(FText::FromString(Original))
				.OnTextChanged_Lambda([this, Target, Key, Original](const FText& Text)
				{
					Target->SetStringField(Key, Properties::EditedText(Text, Original));
					Changed();
				})]);
	}

	void Paste()
	{
		Caption(TEXT("Paste from ") + Read(*Form.Request, TEXT("column")) +
			TEXT(" across visible rows. Use tab-separated cells, CSV quoting and \\N for SQL NULL. Keys are locked."));
		Multiline(Form.Request, TEXT("tsv"), TEXT("Paste cells here"));
		Caption(TEXT("For JSON string values use triple quotes, for example \"\"\"42\"\"\". Check the decoded SQL before applying."));
		Add(Action(TEXT("Review paste"), [this]
		{
			Proposal->ClearChildren();
			auto Trial = MakeShared<FJsonObject>(*Form.Request);
			Trial->SetBoolField(TEXT("validate_only"), true);
			auto Result = Call(TEXT("paste"), Trial);
			if (!Result) return;
			Fail({});
			Form.Request->SetStringField(TEXT("expected_revision"), Read(*Result, TEXT("revision")));
			Form.Request->SetStringField(TEXT("expected_candidate_digest"), Read(*Result, TEXT("candidate_digest")));
			Proposal->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("Draft SQL including this block")))];
			Proposal->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(280)
				[SNew(SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(true)
					.Text(FText::FromString(Read(*Result, TEXT("sql"))))]];
			Proposal->AddSlot().AutoHeight()[Action(TEXT("Apply block to draft"), [this]{ Apply(TEXT("paste")); })];
		}));
		Add(SAssignNew(Proposal, SVerticalBox));
	}

	void Tree()
	{
		if (bDirty) { Fail(TEXT("Apply or cancel your changes before navigating.")); return; }
		Form.Request->SetArrayField(TEXT("path"), Strings(Path));
		Form.Request->SetNumberField(TEXT("offset"), Offset);
		auto Node = Call(TEXT("json_tree"), Form.Request);
		if (!Node)
		{
			// An external editor can leave a malformed document. Keep the optimistic
			// cell check when offering a repair, even when parsing failed.
			if (Path.IsEmpty() && Form.Request->HasField(TEXT("expected_cell")))
			{
				Body->ClearChildren();
				Caption(TEXT("Unable to build a tree. Repair the raw value or refresh if the row changed."));
				Form.Request->SetStringField(TEXT("raw"), Read(*Form.Request->GetObjectField(TEXT("expected_cell")), TEXT("value")));
				Multiline(Form.Request, TEXT("raw"), TEXT("Valid JSON"));
				Add(Action(TEXT("Apply repair"), [this]{ Apply(TEXT("json_edit")); }));
			}
			return;
		}
		Body->ClearChildren();
		const FString Kind = Read(*Node, TEXT("kind"));
		Caption(Read(*Form.Request, TEXT("column")) + TEXT("   /   ") + FString::Join(Path, TEXT(" / ")) + TEXT("   ·   ") + Kind);
		if (!Path.IsEmpty()) Add(Action(TEXT("Parent"), [this]
		{
			if (bDirty) return Fail(TEXT("Apply or cancel this edit first."));
			Path.Pop();
			ParentKinds.Pop();
			Offset = 0;
			Tree();
		}));
		for (const auto& Entry : Node->GetArrayField(TEXT("children")))
		{
			const auto Child = Entry->AsObject();
			const FString Name = Read(*Child, TEXT("name"));
			Add(Action(Name + TEXT("    ") + Read(*Child, TEXT("kind")) + TEXT("    ") + Read(*Child, TEXT("summary")),
				[this, Name, Kind]
				{
					if (bDirty) return Fail(TEXT("Apply or cancel this edit first."));
					Path.Add(Name);
					ParentKinds.Add(Kind);
					Offset = 0;
					Tree();
				}));
		}
		auto Pages = Bar();
		if (Offset) Pages->AddSlot()[Action(TEXT("Previous"), [this]{ if (!bDirty) { Offset = FMath::Max(0, Offset - 48); Tree(); } })];
		if (Node->GetBoolField(TEXT("more")))
		{
			const int32 Count = Node->GetArrayField(TEXT("children")).Num();
			Pages->AddSlot()[Action(TEXT("Next"), [this, Count]{ if (!bDirty) { Offset += Count; Tree(); } })];
		}
		const bool bObject = Kind == TEXT("object");
		const bool bRename = !ParentKinds.IsEmpty() && ParentKinds.Last() == TEXT("object");
		Form.Request->SetStringField(TEXT("raw"), Read(*Node, TEXT("raw")));
		Form.Request->SetStringField(TEXT("member"), FString());
		Caption(TEXT("Raw JSON for this value. To add a child, enter only its new value here."));
		Multiline(Form.Request, TEXT("raw"), TEXT("JSON value"));
		if (bObject || bRename) Input(Form.Request, TEXT("member"), TEXT("Member name for Add or Rename"));
		auto Buttons = Bar();
		const auto Operation = [this, Buttons](const TCHAR* Title, const TCHAR* Op)
		{
			Buttons->AddSlot().Padding(2)[Action(Title, [this, Op]
			{
				Form.Request->SetStringField(TEXT("operation"), Op);
				Apply(TEXT("json_edit"));
			})];
		};
		Operation(TEXT("Apply value"), TEXT("replace"));
		if (bObject || Kind == TEXT("array")) Operation(TEXT("Add child"), TEXT("add"));
		if (Path.IsEmpty()) Operation(TEXT("Set SQL NULL"), TEXT("sql_null"));
		else
		{
			if (bRename) Operation(TEXT("Rename"), TEXT("rename"));
			else
			{
				Operation(TEXT("Move up"), TEXT("up"));
				Operation(TEXT("Move down"), TEXT("down"));
			}
			Operation(TEXT("Remove"), TEXT("remove"));
		}
	}

	// A missing cell uses the managed default. Empty text and SQL NULL remain explicit.
	void CellInput(const FObject& Field, bool bSchema)
	{
		const TCHAR* Key = bSchema ? TEXT("default") : TEXT("cell");
		const TCHAR* Empty = bSchema ? TEXT("No default") : TEXT("Use default");
		const bool bPresent = Field->HasField(Key);
		const auto Cell = bPresent ? Field->GetObjectField(Key) : nullptr;
		const FString Type = Cell ? Read(*Cell, TEXT("type")) : FString();
		const FString Declared = Read(*Field, TEXT("type"));
		auto Options = Bar();
		const auto Option = [this, Options, Field, Key, Type, bSchema](FString Label, FString Storage)
		{
			Options->AddSlot().Padding(1)[Action(Type == Storage ? TEXT("[") + Label + TEXT("]") : Label,
				[this, Field, Key, Storage, bSchema]
				{
					if (Storage.IsEmpty()) Field->RemoveField(Key);
					else
					{
						const FString Value = Field->HasField(Key) && Storage != TEXT("null") ?
							Read(*Field->GetObjectField(Key), TEXT("value")) : FString();
						auto Item = MakeShared<FJsonObject>();
						Item->SetStringField(TEXT("type"), Storage);
						Item->SetStringField(TEXT("value"), Value);
						Field->SetObjectField(Key, Item);
					}
					Changed();
					if (bSchema) Schema(); else Insert();
				})];
		};
		Option(Empty, FString());
		for (const TCHAR* Kind : {TEXT("TEXT"), TEXT("INTEGER"), TEXT("REAL"), TEXT("BLOB")})
			if (Declared == Kind || Declared == TEXT("ANY") || (Declared == TEXT("INT") && FString(Kind) == TEXT("INTEGER")))
				Option(Kind, FString(Kind).ToLower());
		Option(TEXT("NULL"), TEXT("null"));
		if (Cell && Type != TEXT("null")) Multiline(Cell, TEXT("value"), Type == TEXT("blob") ? TEXT("Hex bytes") : TEXT("Value"));
	}

	void Insert()
	{
		if (!Description) Description = Call(TEXT("schema_info"), Form.Request);
		if (!Description) return;
		Body->ClearChildren();
		Design = Description->GetObjectField(TEXT("design"));
		Caption(TEXT("New row in ") + Read(*Design, TEXT("table")) +
			TEXT(". Omitted values use a managed default or SQL NULL."));
		for (const auto& Value : Design->GetArrayField(TEXT("columns")))
		{
			const auto Field = Value->AsObject();
			Caption(Read(*Field, TEXT("name")) + TEXT("   ·   ") + Read(*Field, TEXT("type")));
			CellInput(Field, false);
		}
		Add(Action(TEXT("Insert into draft"), [this]
		{
			TArray<FString> Columns;
			FValues Cells;
			for (const auto& Value : Design->GetArrayField(TEXT("columns")))
			{
				const auto Field = Value->AsObject();
				if (!Field->HasField(TEXT("cell"))) continue;
				Columns.Add(Read(*Field, TEXT("name")));
				Cells.Add(Field->TryGetField(TEXT("cell")));
			}
			Form.Request->SetBoolField(TEXT("insert"), true);
			Form.Request->SetArrayField(TEXT("columns"), Strings(Columns));
			Form.Request->SetArrayField(TEXT("rows"), {MakeShared<FJsonValueArray>(Cells)});
			Apply(TEXT("import"));
		}));
	}

	void Flag(TSharedRef<SWrapBox> Flags, FObject Column, const TCHAR* Key, const TCHAR* Title)
	{
		bool bChecked = false;
		Column->TryGetBoolField(Key, bChecked);
		Flags->AddSlot().Padding(4)[SNew(SCheckBox)
			.IsChecked(bChecked ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
			.OnCheckStateChanged_Lambda([this, Column, Key](ECheckBoxState State)
			{
				Column->SetBoolField(Key, State == ECheckBoxState::Checked);
				Changed();
			})
			[SNew(STextBlock).Text(FText::FromString(Title))]];
	}

	void ChangeList(const TCHAR* Key, FObject Entry, int32 Remove = INDEX_NONE)
	{
		auto Values = Design->GetArrayField(Key);
		if (Remove == INDEX_NONE) Values.Add(MakeShared<FJsonValueObject>(Entry));
		else Values.RemoveAt(Remove);
		Design->SetArrayField(Key, Values);
		Changed();
		Schema();
	}

	void Schema()
	{
		if (!Description)
		{
			Description = Call(TEXT("schema_info"), Form.Request);
			if (!Description) return;
			Design = Description->GetObjectField(TEXT("design"));
			if (Form.Mode == EMode::Create)
			{
				Design->SetArrayField(TEXT("columns"), {MakeShared<FJsonValueObject>(NewColumn())});
			}
		}
		Body->ClearChildren();
		if (!Description->GetBoolField(TEXT("managed")))
		{
			Caption(TEXT("Handwritten SQL is read-only here. Change it through a reviewed migration."));
			Caption(Read(*Description, TEXT("sql")));
			return;
		}
		if (Form.Mode == EMode::Create)
		{
			Caption(TEXT("New managed table"));
			Input(Design, TEXT("table"), TEXT("Table name"));
		}
		else
		{
			Caption(TEXT("Schema for ") + Read(*Design, TEXT("table")));
			Add(SNew(SBox).MaxDesiredHeight(126)[SNew(SMultiLineEditableTextBox).IsReadOnly(true)
				.AutoWrapText(true).Text(FText::FromString(Read(*Description, TEXT("sql"))))]);
		}
		Caption(TEXT("Ordered primary key"));
		Input(Design, TEXT("keys"), TEXT("Column names separated by commas"), true);
		int32 Index = 0;
		for (const auto& Item : Design->GetArrayField(TEXT("columns")))
		{
			auto Column = Item->AsObject();
			Caption(FString::Printf(TEXT("Column %d   ·   %s"), Index + 1, *Read(*Column, TEXT("type"))));
			Input(Column, TEXT("name"), TEXT("Column name"));
			auto Types = Bar();
			for (const TCHAR* Type : {TEXT("TEXT"), TEXT("INTEGER"), TEXT("REAL"), TEXT("BLOB"), TEXT("ANY")})
			{
				Types->AddSlot().Padding(1)[Action(Type, [this, Column, Type]
				{
					Column->SetStringField(TEXT("type"), Type);
					Changed();
					Schema();
				})];
			}
			auto Flags = Bar();
			Flag(Flags, Column, TEXT("not_null"), TEXT("Required"));
			Flag(Flags, Column, TEXT("json"), TEXT("JSON"));
			Flags->AddSlot().Padding(2)[Action(TEXT("Remove"), [this, Index]{ ChangeList(TEXT("columns"), nullptr, Index); })];
			CellInput(Column, true);
			++Index;
		}
		Add(Action(TEXT("Add column"), [this]{ ChangeList(TEXT("columns"), NewColumn()); }));
		Caption(TEXT("Foreign keys   ·   Enter local columns in the target key order."));
		Index = 0;
		for (const auto& Item : Design->GetArrayField(TEXT("references")))
		{
			const auto Ref = Item->AsObject();
			Caption(TEXT("References ") + Read(*Ref, TEXT("table")) + TEXT(" (") + Joined(*Ref, TEXT("target")) + TEXT(")"));
			Input(Ref, TEXT("columns"), TEXT("Local column names separated by commas"), true);
			Add(Action(TEXT("Remove reference"), [this, Index]{ ChangeList(TEXT("references"), nullptr, Index); }));
			++Index;
		}
		auto Parents = Bar();
		for (const auto& Item : Description->GetArrayField(TEXT("parents")))
		{
			const auto Parent = Item->AsObject();
			const FString Title = TEXT("+ ") + Read(*Parent, TEXT("table")) + TEXT(" (") + Joined(*Parent, TEXT("target")) + TEXT(")");
			Parents->AddSlot().Padding(2)[Action(Title, [this, Parent]
			{
				auto Ref = MakeShared<FJsonObject>(*Parent);
				Ref->SetArrayField(TEXT("columns"), {});
				ChangeList(TEXT("references"), Ref);
			})];
		}
		Add(Action(TEXT("Rehearse schema"), [this]{ Rehearse(); }));
		Add(SAssignNew(Proposal, SVerticalBox));
	}

	void Rehearse()
	{
		Proposal->ClearChildren();
		Form.Request->RemoveField(TEXT("expected_revision"));
		Form.Request->SetObjectField(TEXT("design"), Design);
		if (Form.Mode == EMode::Create)
		{
			TArray<FString> Existing;
			Description->TryGetStringArrayField(TEXT("tables"), Existing);
			if (Existing.Contains(Read(*Design, TEXT("table")))) return Fail(TEXT("This table already exists."));
		}
		auto Result = Call(TEXT("schema_preview"), Form.Request);
		if (!Result) return;
		Fail({});
		TArray<FString> Files;
		Result->TryGetStringArrayField(TEXT("files"), Files);
		Proposal->AddSlot().AutoHeight()[SNew(STextBlock).AutoWrapText(true)
			.Text(FText::FromString(Read(*Result, TEXT("sql")) + TEXT("\n") + FString::Join(Files, TEXT("\n"))))];
		const FString Revision = Read(*Result, TEXT("revision"));
		if (!Revision.IsEmpty())
		{
			Proposal->AddSlot().AutoHeight()[Action(TEXT("Apply reviewed schema to draft"), [this, Revision]
			{
				Form.Request->SetStringField(TEXT("expected_revision"), Revision);
				Apply(TEXT("schema_apply"));
			})];
		}
	}
};

TSharedRef<SWidget> MakePane(FForm Form)
{
	return SNew(SAuthoringPane, MoveTemp(Form));
}
}
