// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLExtensions.h"

#include "ESQLWorkbench.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Extensions
{
	struct FRegistration
	{
		FString Profile;
		FString Id;
		int32 Version;
		FGuid Token;
		TSharedRef<IESQLEditorExtension> Provider;
	};

	static TArray<FRegistration> Registry;

	static const FRegistration* Find(const FString& Profile, const FString& Id, int32 Version)
	{
		check(IsInGameThread());
		return Registry.FindByPredicate([&](const FRegistration& Entry)
		{
			return Entry.Version == Version && Entry.Profile.Equals(Profile, ESearchCase::CaseSensitive)
				&& Entry.Id.Equals(Id, ESearchCase::CaseSensitive);
		});
	}

	static const FJsonObject* Child(const FJsonObject* Parent, const FString& Name)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		return Parent && Parent->TryGetObjectField(Name, Object) ? Object->Get() : nullptr;
	}

	static bool IsExtension(const FJsonObject* Field)
	{
		FString Type;
		return Field && Field->TryGetStringField(TEXT("type"), Type) && Type == TEXT("extension");
	}

	static const FJsonObject* Declaration(const FJsonObject& Page, const FString& Table, const FString& Column)
	{
		const auto* Meta = Child(Child(&Page, TEXT("candidate_metadata")), Table);
		return Child(Child(Meta, TEXT("columns")), Column);
	}

	static TSharedPtr<IESQLEditorExtension> Resolve(const FJsonObject& Result, const FJsonObject* Field,
		const FString& Table, const FString& Column, FString& OutError)
	{
		FString Profile, Id;
		int32 Version;
		if (IsExtension(Field) && Result.TryGetStringField(TEXT("profile"), Profile)
			&& Field->TryGetStringField(TEXT("id"), Id) && Field->TryGetNumberField(TEXT("version"), Version))
		{
			if (const auto* Entry = Find(Profile, Id, Version)) return Entry->Provider;
			OutError = FString::Printf(TEXT("Missing project extension '%s' v%d for %s.%s in profile '%s'. Load the module that registered that version."),
				*Id, Version, *Table, *Column, *Profile);
		}
		else OutError = FString::Printf(TEXT("Invalid extension declaration for %s.%s."), *Table, *Column);
		return nullptr;
	}
}

FGuid FESQLExtensions::Register(const FString& Profile, const FString& Id, int32 Version,
	TSharedRef<IESQLEditorExtension> Provider, FString& OutError)
{
	using namespace ESQL::Extensions;
	OutError.Reset();
	if (Profile.IsEmpty() || Id.IsEmpty() || Version < 1)
	{
		OutError = TEXT("Extension registration requires a profile, field ID and positive version.");
		return {};
	}
	if (Find(Profile, Id, Version))
	{
		OutError = FString::Printf(TEXT("Duplicate extension '%s' v%d in profile '%s'."), *Id, Version, *Profile);
		return {};
	}
	const FGuid Token = FGuid::NewGuid();
	Registry.Add(FRegistration{Profile, Id, Version, Token, MoveTemp(Provider)});
	return Token;
}

bool FESQLExtensions::Unregister(FGuid Token)
{
	check(IsInGameThread());
	return ESQL::Extensions::Registry.RemoveAllSwap([&](const ESQL::Extensions::FRegistration& Entry)
	{
		return Entry.Token == Token;
	}) != 0;
}

bool FESQLExtensions::NeedsPreflight(const FString& Action)
{
	// Every action under EDITS in Tools/esql_work.py that saves a draft.
	static const TSet<FString> Edits = { TEXT("edit"), TEXT("paste"), TEXT("json_edit"), TEXT("import"), TEXT("undo"), TEXT("redo"),
		TEXT("schema_apply"), TEXT("visual_save"), TEXT("apply_suggestions"), TEXT("row_apply"), TEXT("table_rename"),
		TEXT("table_drop"), TEXT("file_save"), TEXT("change_revert"), TEXT("resolve"), TEXT("projection_apply") };
	return Edits.Contains(Action);
}

bool FESQLExtensions::CheckCandidate(const FJsonObject& Result, FString& OutError)
{
	using namespace ESQL::Extensions;
	// Conflicts have no publishable candidate yet. Keep their choices available to the reviewer.
	const TArray<TSharedPtr<FJsonValue>>* Conflicts = nullptr;
	if (Result.TryGetArrayField(TEXT("conflicts"), Conflicts) && !Conflicts->IsEmpty()) return true;
	const auto* Metadata = Child(&Result, TEXT("candidate_metadata"));
	if (!Metadata)
	{
		OutError = TEXT("The workbench did not return candidate metadata.");
		return false;
	}
	const auto* Tables = Child(Child(&Result, TEXT("candidate")), TEXT("tables"));
	for (const auto& Table : Metadata->Values)
	{
		const FString TableName(Table.Key);
		const auto* Fields = Child(Child(Metadata, TableName), TEXT("columns"));
		if (!Fields) continue;
		for (const auto& Column : Fields->Values)
		{
			const FString ColumnName(Column.Key);
			const auto* Field = Child(Fields, ColumnName);
			if (!IsExtension(Field)) continue;
			const auto Provider = Resolve(Result, Field, TableName, ColumnName, OutError);
			if (!Provider) return false;
			// Pages may be filtered or truncated. Only trial/merge replies contain a complete candidate.
			if (!Tables && Result.HasField(TEXT("rows")) && !Result.HasField(TEXT("candidate"))) continue;
			const auto* Info = Child(Tables, TableName);
			TArray<FString> Names;
			const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
			if (!Info || !Info->TryGetStringArrayField(TEXT("columns"), Names)
				|| !Info->TryGetArrayField(TEXT("rows"), Rows) || !Names.Contains(ColumnName))
			{
				OutError = FString::Printf(TEXT("Missing candidate data for %s.%s."), *Table.Key, *Column.Key);
				return false;
			}
			const int32 Index = Names.IndexOfByKey(ColumnName);
			for (int32 Row = 0; Row < Rows->Num(); ++Row)
			{
				const auto& Cells = (*Rows)[Row]->AsArray();
				FString Reason;
				if (!Cells.IsValidIndex(Index) || Cells[Index]->Type != EJson::Object || !Provider->Validate(*Cells[Index]->AsObject(), Reason))
				{
					OutError = FString::Printf(TEXT("%s.%s row %d failed validation. %s"), *Table.Key, *Column.Key, Row + 1, *Reason);
					return false;
				}
			}
		}
	}
	return true;
}

bool FESQLExtensions::ShowCell(const FJsonObject& Page, const FString& Table, const FString& Column, const FJsonObject& Cell,
	FString& OutText, FString& OutNote)
{
	using namespace ESQL::Extensions;
	const auto Provider = Resolve(Page, Declaration(Page, Table, Column), Table, Column, OutNote);
	if (!Provider) return false;
	if (Provider->Validate(Cell, OutNote))
	{
		OutText = Provider->Format(Cell);
		OutNote = Provider->Inspect(Cell);
	}
	return true;
}

bool FESQLExtensions::ReadText(const FJsonObject& Page, const FString& Table, const FString& Column, const FString& Text, bool bImport,
	FJsonObject& OutCell, FString& OutError)
{
	using namespace ESQL::Extensions;
	const auto Provider = Resolve(Page, Declaration(Page, Table, Column), Table, Column, OutError);
	return Provider && (bImport ? Provider->Import(Text, OutCell, OutError) : Provider->Parse(Text, OutCell, OutError)) && Provider->Validate(OutCell, OutError);
}

bool FESQLExtensions::ApplyText(const FESQLWorkbench& Workbench, const FJsonObject& Page, const FString& Table,
	const FString& Column, const TArray<TSharedPtr<FJsonValue>>& Key, const FJsonObject& Cell,
	const FString& Text, bool bImport, FString& OutError)
{
	auto Value = MakeShared<FJsonObject>();
	if (!ReadText(Page, Table, Column, Text, bImport, *Value, OutError)) return false;
	auto Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("table"), Table);
	Request->SetArrayField(TEXT("key"), Key);
	Request->SetStringField(TEXT("column"), Column);
	Request->SetObjectField(TEXT("expected_cell"), MakeShared<FJsonObject>(Cell));
	Request->SetStringField(TEXT("expected_revision"), Page.GetStringField(TEXT("revision")));
	Request->SetObjectField(TEXT("value"), Value);
	TSharedPtr<FJsonObject> Reply;
	return Workbench.Run(TEXT("edit"), Request, Reply, OutError);
}

TSharedPtr<SWidget> FESQLExtensions::MakeEditor(const FESQLWorkbench& Workbench, const FJsonObject& Page,
	const FString& Table, const FString& Column, const TArray<TSharedPtr<FJsonValue>>& Key,
	const FJsonObject& Cell, TFunction<void()> OnApplied, TFunction<void(bool)> OnDirty)
{
	using namespace ESQL::Extensions;
	const auto* Field = Declaration(Page, Table, Column);
	if (!IsExtension(Field)) return nullptr;
	FString Message, Initial;
	if (!ShowCell(Page, Table, Column, Cell, Initial, Message)) return SNew(STextBlock).Text(FText::FromString(Message)).AutoWrapText(true);
	const auto Input = SNew(SEditableTextBox).Text(FText::FromString(Initial))
		.OnTextChanged_Lambda([OnDirty](const FText&) { OnDirty(true); });
	const auto Status = SNew(STextBlock).Text(FText::FromString(Message)).AutoWrapText(true);
	// Resolve again on click. The project module may have been removed since this page opened.
	const auto Apply = [Workbench, Page, Table, Column, Key, Cell, Input, Status, OnApplied](bool bImport)
	{
		FString Error;
		if (ApplyText(Workbench, Page, Table, Column, Key, Cell, Input->GetText().ToString(), bImport, Error)) OnApplied();
		else Status->SetText(FText::FromString(Error));
		return FReply::Handled();
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(2, 6)[SNew(STextBlock).Text(FText::FromString(Column + TEXT("   ·   ") + Field->GetStringField(TEXT("id"))))]
		+ SVerticalBox::Slot().AutoHeight()[Input]
		+ SVerticalBox::Slot().AutoHeight().Padding(2, 6)[Status]
		+ SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(NSLOCTEXT("ExtendedSQL", "ApplyField", "Apply to draft")).OnClicked_Lambda([Apply] { return Apply(false); })]
		+ SVerticalBox::Slot().AutoHeight()[SNew(SButton).Text(NSLOCTEXT("ExtendedSQL", "ImportField", "Import to draft")).OnClicked_Lambda([Apply] { return Apply(true); })];
}
