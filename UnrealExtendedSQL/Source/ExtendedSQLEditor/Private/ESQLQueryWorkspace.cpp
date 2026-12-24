// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLQueryWorkspace.h"

#include "ESQLPropertyData.h"
#include "SESQLWorkbench.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Queries
{
using namespace ESQL::Properties;

class SQueryWorkspace final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SQueryWorkspace) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const FESQLWorkbench& InWorkbench, FDocument Visual)
	{
		Workbench = InWorkbench;
		ChildSlot
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Names, SWrapBox).UseAllottedSize(true)]
			+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Inputs, SVerticalBox)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 5)[SAssignNew(Results, SVerticalBox)]
		];
		if (Visual)
		{
			Revision = Read(*Visual, TEXT("revision"));
			Select(Visual);
			return;
		}
		auto Info = Call(TEXT("query_info"), MakeShared<FJsonObject>());
		if (!Info) return;
		Revision = Read(*Info, TEXT("revision"));
		const auto& Entries = Info->GetArrayField(TEXT("entries"));
		if (Entries.IsEmpty()) Line(*Inputs, TEXT("Use the visual designer or add a named SQL file with a contract."));
		for (const auto& Entry : Entries)
		{
			auto Item = Entry->AsObject();
			const auto Contract = Item->GetObjectField(TEXT("contract"));
			const FString Title = Read(*Contract, TEXT("mode")) + TEXT("   ·   ") + Read(*Contract, TEXT("id"));
			Names->AddSlot().Padding(2)[SNew(SButton).Text(FText::FromString(Title))
				.OnClicked_Lambda([this, Item]{ Select(Item); return FReply::Handled(); })];
		}
	}

private:
	FESQLWorkbench Workbench;
	TSharedPtr<SWrapBox> Names;
	TSharedPtr<SVerticalBox> Inputs, Results;
	FString Revision, Cap = TEXT("50");
	bool bBenchmark = false;

	struct FParameter
	{
		FString Name, Type, Value;
		bool bNull = false;
	};
	TArray<TSharedPtr<FParameter>> Parameters;

	static void Line(SVerticalBox& Box, const FString& Label)
	{
		Box.AddSlot().AutoHeight().Padding(1, 3)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(Label))];
	}

	static void Block(SVerticalBox& Box, const FString& Text)
	{
		Box.AddSlot().AutoHeight().Padding(1, 2)[SNew(SBox).MaxDesiredHeight(200)
			[SNew(SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(true).Text(FText::FromString(Text))]];
	}

	FDocument Call(const TCHAR* Action, TSharedRef<FJsonObject> Request)
	{
		FString Error;
		FDocument Reply;
		if (Workbench.Run(Action, Request, Reply, Error)) return Reply;
		Results->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Error)).AutoWrapText(true)
			.ColorAndOpacity(FLinearColor(1.f, .45f, .3f))];
		return nullptr;
	}

	void Parameter(const FJsonObject& Pin, const FDocument& Defaults)
	{
		auto Param = MakeShared<FParameter>();
		Parameters.Add(Param);
		Param->Name = Read(Pin, TEXT("name"));
		FString Type = Read(Pin, TEXT("type"));
		const bool bOptional = Type.RemoveFromEnd(TEXT("?"));
		Param->Type = Type == TEXT("text") ? TEXT("text") : Type == TEXT("bytes") ? TEXT("blob")
			: Type == TEXT("double") ? TEXT("real") : TEXT("integer");
		const FDocument* Initial = nullptr;
		if (Defaults && Defaults->TryGetObjectField(Param->Name, Initial))
		{
			Param->bNull = Read(**Initial, TEXT("type")) == TEXT("null");
			Param->Value = Read(**Initial, TEXT("value"));
		}
		FString Title = TEXT(":") + Param->Name + TEXT("   ·   ") + Read(Pin, TEXT("type"));
		if (Type == TEXT("bytes")) Title += TEXT("   ·   hex");
		if (Type == TEXT("bool")) Title += TEXT("   ·   0 or 1");
		if (Initial) Title += TEXT("   ·   default ") + DisplayCell(**Initial);
		Line(*Inputs, Title);
		if (bOptional)
		{
			Inputs->AddSlot().AutoHeight()[SNew(SCheckBox)
				.IsChecked(Param->bNull ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
				.OnCheckStateChanged_Lambda([this, Param](ECheckBoxState State)
				{
					Param->bNull = State == ECheckBoxState::Checked;
					Results->ClearChildren();
				})[SNew(STextBlock).Text(FText::FromString(TEXT("SQL NULL")))]];
		}
		Inputs->AddSlot().AutoHeight().Padding(1, 2)[SNew(SEditableTextBox).Text(FText::FromString(Param->Value))
			.IsEnabled_Lambda([Param]{ return !Param->bNull; })
			.OnTextChanged_Lambda([this, Param](const FText& Text)
			{
				Param->Value = Text.ToString();
				Results->ClearChildren();
			})];
	}

	void Select(const FDocument& Item)
	{
		Inputs->ClearChildren();
		Results->ClearChildren();
		Parameters.Reset();
		const auto Contract = Item->GetObjectField(TEXT("contract"));
		const bool bWrite = Read(*Contract, TEXT("mode")) == TEXT("write");
		Line(*Inputs, Read(*Contract, TEXT("id")) + TEXT("   ·   revision ") + Revision.Left(12));
		if (!Item->HasField(TEXT("design"))) Block(*Inputs, Read(*Item, TEXT("sql")));
		const FDocument* Defaults = nullptr;
		Item->TryGetObjectField(TEXT("defaults"), Defaults);
		for (const auto& Pin : Contract->GetArrayField(TEXT("parameters")))
			Parameter(*Pin->AsObject(), Defaults ? *Defaults : FDocument());
		if (bWrite) Line(*Inputs, TEXT("Rehearse on a private copy of the seeded world. The copy is discarded after each run."));
		else
		{
			Line(*Inputs, TEXT("Preview rows   ·   1 to 200"));
			Inputs->AddSlot().AutoHeight()[SNew(SEditableTextBox).Text(FText::FromString(Cap))
				.OnTextChanged_Lambda([this](const FText& Text)
				{
					Cap = Text.ToString();
					Results->ClearChildren();
				})];
		}
		Inputs->AddSlot().AutoHeight().Padding(1, 4)[SNew(SCheckBox)
			.IsChecked(bBenchmark ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
			.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
			{
				bBenchmark = State == ECheckBoxState::Checked;
				Results->ClearChildren();
			})[SNew(STextBlock).Text(FText::FromString(TEXT("Include benchmark fixtures")))]];
		Inputs->AddSlot().AutoHeight()[SNew(SButton)
			.Text(FText::FromString(bWrite ? TEXT("Rehearse command") : TEXT("Run query")))
			.OnClicked_Lambda([this, Item, bWrite]{ Run(Item, bWrite); return FReply::Handled(); })];
	}

	void Run(const FDocument& Item, bool bWrite)
	{
		Results->ClearChildren();
		int32 Limit = 50;
		if (!bWrite && (!LexTryParseString(Limit, *Cap) || Limit < 1 || Limit > 200 || FString::FromInt(Limit) != Cap))
		{
			Line(*Results, TEXT("Choose a preview size between 1 and 200 rows."));
			return;
		}
		auto Request = MakeShared<FJsonObject>();
		if (Item->HasField(TEXT("design")))
		{
			Request->SetObjectField(TEXT("design"), Item->GetObjectField(TEXT("design")));
			Request->SetStringField(TEXT("visual_revision"), Revision);
		}
		else
		{
			Request->SetStringField(TEXT("id"), Read(*Item->GetObjectField(TEXT("contract")), TEXT("id")));
			Request->SetStringField(TEXT("expected_revision"), Revision);
		}
		auto Params = MakeShared<FJsonObject>();
		for (const auto& Param : Parameters)
		{
			auto Value = MakeShared<FJsonObject>();
			Value->SetStringField(TEXT("type"), Param->bNull ? TEXT("null") : Param->Type);
			Value->SetStringField(TEXT("value"), Param->bNull ? FString() : Param->Value);
			Params->SetObjectField(Param->Name, Value);
		}
		Request->SetObjectField(TEXT("params"), Params);
		Request->SetNumberField(TEXT("limit"), Limit);
		Request->SetBoolField(TEXT("benchmark"), bBenchmark);
		const auto Reply = Call(TEXT("query_run"), Request);
		if (!Reply) return;
		const auto Budget = Reply->GetObjectField(TEXT("budget"));
		Line(*Results, FString::Printf(TEXT("%s   ·   %.0f / %.0f steps   ·   %.3f ms"),
			*Read(*Budget, TEXT("class")), Reply->GetNumberField(TEXT("steps")),
			Budget->GetNumberField(TEXT("max_steps")), Reply->GetNumberField(TEXT("elapsed_ms"))));
		if (bWrite)
		{
			TArray<FString> Counts;
			for (const auto& Count : Reply->GetArrayField(TEXT("affected")))
				Counts.Add(FString::FromInt(static_cast<int32>(Count->AsNumber())));
			Line(*Results, TEXT("Rehearsal discarded   ·   affected rows per statement   ") + FString::Join(Counts, TEXT(", ")));
			Block(*Results, Read(*Reply, TEXT("diff")));
		}
		else ShowRows(*Reply, *Budget);
		TArray<FString> Plan;
		Reply->TryGetStringArrayField(TEXT("plan"), Plan);
		Line(*Results, TEXT("SQLite query plan"));
		Block(*Results, Plan.IsEmpty() ? TEXT("No scan or search reported.") : FString::Join(Plan, TEXT("\n")));
	}

	void ShowRows(const FJsonObject& Reply, const FJsonObject& Budget)
	{
		const auto& Rows = Reply.GetArrayField(TEXT("rows"));
		const auto& Fields = Reply.GetArrayField(TEXT("columns"));
		Line(*Results, FString::Printf(TEXT("%d of %.0f rows   ·   budget %.0f%s"), Rows.Num(),
			Reply.GetNumberField(TEXT("count")), Budget.GetNumberField(TEXT("max_rows")),
			Reply.GetBoolField(TEXT("more")) ? TEXT("   ·   preview capped") : TEXT("")));
		auto Grid = SNew(SGridPanel);
		for (int32 I = 0; I < Fields.Num(); ++I)
		{
			const auto Field = Fields[I]->AsObject();
			Grid->AddSlot(I, 0).Padding(5)[SNew(STextBlock).Text(FText::FromString(
				Read(*Field, TEXT("alias")) + TEXT("\n") + Read(*Field, TEXT("type"))))];
		}
		for (int32 Row = 0; Row < Rows.Num(); ++Row)
		{
			const auto& Cells = Rows[Row]->AsArray();
			for (int32 I = 0; I < Cells.Num(); ++I)
			{
				const FText Text = FText::FromString(DisplayCell(*Cells[I]->AsObject()));
				Grid->AddSlot(I, Row + 1).Padding(5, 1)[SNew(STextBlock).Text(Text).ToolTipText(Text).WrapTextAt(240)];
			}
		}
		Results->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(280)
			[SNew(SScrollBox).Orientation(Orient_Horizontal) + SScrollBox::Slot()[SNew(SScrollBox) + SScrollBox::Slot()[Grid]]]];
	}
};
}

TSharedRef<SWidget> ESQL::MakeQueryWorkspace(const FESQLWorkbench& Workbench, TSharedPtr<FJsonObject> Visual)
{
	return SNew(Queries::SQueryWorkspace, Workbench, MoveTemp(Visual));
}
