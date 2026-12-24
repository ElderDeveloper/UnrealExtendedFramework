// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "SESQLWorkbench.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "ESQLAuthoring.h"
#include "ESQLSetup.h"
#include "ESQLDataTable.h"
#include "ESQLExtensions.h"
#include "ESQLProperties.h"
#include "ESQLPropertyData.h"
#include "Editor.h"
#include "SESQLStudio.h"
#include "UObject/StrongObjectPtr.h"
#include "ESQLPlayInspector.h"
#include "ESQLQueryWorkspace.h"
#include "ESQLVisual.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformProcess.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL
{
namespace
{
using FCells = TArray<TSharedPtr<FJsonValue>>;

FString Field(const FJsonObject& Object, const TCHAR* Key)
{
	FString Text;
	Object.TryGetStringField(Key, Text);
	return Text;
}
}

FString DisplayCell(const FJsonObject& Cell)
{
	const FString Type = Field(Cell, TEXT("type"));
	const FString Value = Field(Cell, TEXT("value"));
	if (Type == TEXT("null")) return TEXT("NULL");
	if (Type == TEXT("blob")) return TEXT("X'") + Value + TEXT("'");
	if (Type == TEXT("text") && Value.IsEmpty()) return TEXT("''");
	return Value;
}

namespace
{
TSharedRef<SWidget> Label(const FString& Text)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true);
}

TSharedRef<SWidget> Button(const FString& Text, TFunction<void()> Action, bool bEnabled = true)
{
	return SNew(SButton).IsEnabled(bEnabled).Text(FText::FromString(Text))
		.OnClicked_Lambda([Action = MoveTemp(Action)] { Action(); return FReply::Handled(); });
}

class SESQLWorkbench final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SESQLWorkbench) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const FESQLWorkbench& InWorkbench)
	{
		Workbench = InWorkbench;
		TSharedRef<SWrapBox> Bar = SNew(SWrapBox).UseAllottedSize(true);
		const auto Add = [&Bar](FString Title, TFunction<void()> Action)
		{
			Bar->AddSlot().Padding(2)[Button(Title, MoveTemp(Action))];
		};
		Add(TEXT("Open project"), [this] { ChooseSource(); });
		Add(TEXT("New SQL project"), [this] { NewProject(); });
		Add(TEXT("Open / refresh"), [this] { Load(TEXT("init")); });
		Add(TEXT("Design query"), [this]
		{
			if (!Ready() || !Current) return;
			ClearReview();
			Detail->AddSlot().AutoHeight()[MakeVisualDesigner(Workbench, Table,
				[this](bool Dirty){ bDirty = Dirty; }, [this]{ bDirty = false; Load(); })];
		});
		Add(TEXT("Run named SQL"), [this]
		{
			if (!Ready() || !Current) return;
			ClearReview();
			Detail->AddSlot().AutoHeight()[MakeQueryWorkspace(Workbench)];
		});
		Add(TEXT("Simulate / validate"), [this]
		{
			if (!Ready() || !Current) return;
			ClearReview();
			Detail->AddSlot().AutoHeight()[MakeDesignTools(Workbench, Table)];
		});
		Add(TEXT("PIE inspector"), [this]
		{
			if (!Ready()) return;
			ClearReview();
			Detail->AddSlot().AutoHeight()[MakePlayInspector()];
		});
		Add(TEXT("Profile / suggest types"), [this]
		{
			if (!Ready() || !Current) return;
			ClearReview();
			Detail->AddSlot().AutoHeight()[Studio::MakeTools(Workbench, Table, [this]{ Load(); })];
		});
		Add(TEXT("Hand off .db"), [this] { Handoff(); });
		Add(TEXT("Preview SQL"), [this] { Review(); });
		Add(TEXT("Publish"), [this] { Publish(); });
		Add(TEXT("Recover"), [this] { Recover(); });
		Add(TEXT("Discard draft"), [this] { Discard(); });

		TSharedRef<SWrapBox> Exchange = SNew(SWrapBox).UseAllottedSize(true);
		for (bool bImport : {true, false})
		{
			const FString Verb = bImport ? TEXT("Import ") : TEXT("Export ");
			for (const FString Format : {FString(TEXT("csv")), FString(TEXT("json"))})
				Exchange->AddSlot().Padding(2)[Button(Verb + Format.ToUpper(), [this, bImport, Format] { FileExchange(bImport, Format); })];
			Exchange->AddSlot().Padding(2)[Button(Verb + TEXT("Data Table"), [this, bImport] { DataTableExchange(bImport); })];
		}
		ChildSlot.Padding(10)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(3)
			[SNew(STextBlock).Text_Lambda([this]{return FText::FromString(Workbench.GetSourceDirectory());})]
			+ SVerticalBox::Slot().AutoHeight()[Bar]
			+ SVerticalBox::Slot().AutoHeight().Padding(2,5)[SAssignNew(Tables, SWrapBox).UseAllottedSize(true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(3)
			[SAssignNew(Status, STextBlock).AutoWrapText(true)]
			+ SVerticalBox::Slot().FillHeight(1)
			[
				SNew(SSplitter)
				+ SSplitter::Slot().Value(.66f)
				[
					SNew(SScrollBox).Orientation(Orient_Horizontal)
					+ SScrollBox::Slot()[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(Grid, SGridPanel)]]
				]
				+ SSplitter::Slot().Value(.34f)
				[
					SNew(SScrollBox) + SScrollBox::Slot().Padding(8)[SAssignNew(Detail, SVerticalBox)]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,5)[SAssignNew(Paging, SWrapBox).UseAllottedSize(true)]
			+ SVerticalBox::Slot().AutoHeight()[Exchange]
		];
		Show(TEXT("Open the project catalog to start. Edits stay in a local draft until publication."));
		if (FPaths::FileExists(Workbench.GetSourceDirectory() / TEXT("profile.json"))) Load(TEXT("init"));
	}

private:
	FESQLWorkbench Workbench;
	TSharedPtr<SWrapBox> Tables, Paging;
	TSharedPtr<STextBlock> Status;
	TSharedPtr<SGridPanel> Grid;
	TSharedPtr<SVerticalBox> Detail;
	FString Table, Revision;
	TArray<FString> Columns, Keys;
	TArray<FCells> Pages;
	TSharedPtr<FJsonObject> Current;
	TSharedRef<FJsonObject> Choices = MakeShared<FJsonObject>();
	bool bDirty = false;

	void Show(const FString& Message, bool bError = false)
	{
		Status->SetText(FText::FromString(Message));
		Status->SetColorAndOpacity(bError ? FLinearColor(1.f,.38f,.28f) : FLinearColor(.65f,.85f,.9f));
	}

	bool Ready()
	{
		if (bDirty) Show(TEXT("Apply or cancel the current edit first."), true);
		return !bDirty;
	}

	void ClearReview()
	{
		Choices = MakeShared<FJsonObject>();
		Revision.Reset();
		Detail->ClearChildren();
	}

	TSharedRef<FJsonObject> Request() const
	{
		auto Data = MakeShared<FJsonObject>();
		if (!Table.IsEmpty()) Data->SetStringField(TEXT("table"), Table);
		return Data;
	}

	TSharedPtr<FJsonObject> Call(const FString& Action, TSharedRef<FJsonObject> Data)
	{
		FString Error;
		TSharedPtr<FJsonObject> Reply;
		if (Workbench.Run(Action, Data, Reply, Error)) return Reply;
		Show(Error, true);
		return nullptr;
	}

	void NewProject()
	{
		if (!Ready()) return;
		ClearReview();
		const auto Profile = SNew(SEditableTextBox).HintText(FText::FromString(TEXT("Profile ID, e.g. adventure")));
		const auto Durable = SNew(SCheckBox).IsChecked(ECheckBoxState::Checked)[Label(TEXT("Save changes between launches"))];
		const auto Package = SNew(SCheckBox).IsChecked(ECheckBoxState::Checked)[Label(TEXT("Build and configure packaging"))];
		Detail->AddSlot().AutoHeight().Padding(4)[Label(TEXT("Create a catalog and a world with a sample counter."))];
		Detail->AddSlot().AutoHeight().Padding(4)[Profile];
		Detail->AddSlot().AutoHeight().Padding(4)[Durable];
		Detail->AddSlot().AutoHeight().Padding(4)[Package];
		Detail->AddSlot().AutoHeight().Padding(4)[Button(TEXT("Review project"), [this, Profile, Durable, Package]
		{
			const FString Id = Profile->GetText().ToString().TrimStartAndEnd();
			FESQLSetupResult Result;
			FString Error;
			if (!UESQLSetupLibrary::SetupSQLProject(Id, Result, Error, Durable->IsChecked(), Package->IsChecked()))
			{
				Show(Error, true);
				return;
			}
			FString Review = Result.SourceDirectory + TEXT("\n\n") + FString::Join(Result.Files, TEXT("\n"));
			Review += Result.bExisting ? TEXT("\n\nReuse the identical starter files.") : TEXT("\n\nCreate the listed files.");
			if (Package->IsChecked())
				Review += TEXT(" Refresh configured catalogs and update DefaultGame.ini and DefaultEditor.ini.");
			Review += TEXT("\n\n") + Result.Instructions + TEXT("\n\nContinue?");
			if (FMessageDialog::Open(EAppMsgType::YesNo, FText::FromString(Review)) != EAppReturnType::Yes) return;
			if (!UESQLSetupLibrary::SetupSQLProject(Id, Result, Error, Durable->IsChecked(), Package->IsChecked(), false))
			{
				Show(Error, true);
				return;
			}
			OpenSource(Result.SourceDirectory);
			if (Current) Show(Result.Instructions);
		})];
	}

	void ChooseSource()
	{
		if (!Ready()) return;
		FString Path;
		IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
		if (!Desktop || !Desktop->OpenDirectoryDialog(nullptr, TEXT("Choose the folder containing profile.json"),
			Workbench.GetSourceDirectory(), Path)) return;
		if (!FPaths::FileExists(Path / TEXT("profile.json")))
		{
			Show(TEXT("The selected folder has no profile.json."), true);
			return;
		}
		OpenSource(Path);
	}

	void OpenSource(const FString& Path)
	{
		Workbench = FESQLWorkbench::ForSource(Path);
		Current.Reset();
		Table.Reset();
		Columns.Reset();
		Grid->ClearChildren();
		Tables->ClearChildren();
		Paging->ClearChildren();
		ClearReview();
		Load(TEXT("init"));
	}

	void Load(const FString& Action = TEXT("page"), TArray<FCells> History = {}, FString NewTable = {})
	{
		if (!Ready()) return;
		auto Data = Request();
		if (!NewTable.IsEmpty()) Data->SetStringField(TEXT("table"), NewTable);
		Data->SetNumberField(TEXT("limit"), 32);
		if (!History.IsEmpty())
		{
			if (History.Last().IsEmpty()) Data->SetNumberField(TEXT("offset"), History.Num() * 32);
			else Data->SetArrayField(TEXT("after"), History.Last());
		}
		if (auto Page = Call(Action, Data))
		{
			Pages = MoveTemp(History);
			Draw(*Page);
		}
	}

	void OpenPanel(TSoftClassPtr<UESQLTablePanel> PanelClass, FString Column = {}, FCells Key = {})
	{
		if (!Ready() || !Current) return;
		UClass* Class = PanelClass.LoadSynchronous();
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World || !Class || Class->HasAnyClassFlags(CLASS_Abstract))
		{
			Show(TEXT("Cannot load the registered SQL editor panel."), true);
			return;
		}
		TStrongObjectPtr<UESQLTablePanel> Panel(CreateWidget<UESQLTablePanel>(World, Class));
		const TWeakPtr<SESQLWorkbench> Owner = SharedThis(this);
		FString Error;
		if (!Panel.IsValid() || !Panel->OpenSQLPanel(Workbench, Table, Column, Properties::RowKey(Key),
			[Owner]{ if (auto Pinned = Owner.Pin()) Pinned->Load(); }, Error))
		{
			Show(Error.IsEmpty() ? TEXT("Could not create SQL panel.") : Error, true);
			return;
		}
		ClearReview();
		Detail->AddSlot().AutoHeight()[Panel->TakeWidget()];
	}

	void Draw(const FJsonObject& Page)
	{
		ClearReview();
		Current = MakeShared<FJsonObject>(Page);
		TrackWorkbench(Workbench, Page);
		Table = Field(Page, TEXT("table"));
		TArray<FString> Names, Editable, Types;
		Columns.Reset();
		Keys.Reset();
		Page.TryGetStringArrayField(TEXT("tables"), Names);
		Page.TryGetStringArrayField(TEXT("columns"), Columns);
		Page.TryGetStringArrayField(TEXT("keys"), Keys);
		Page.TryGetStringArrayField(TEXT("editable"), Editable);
		Page.TryGetStringArrayField(TEXT("types"), Types);
		Tables->ClearChildren();
		Grid->ClearChildren();
		Paging->ClearChildren();
		const auto TablePanel = Studio::FindPanel(Field(Page, TEXT("profile")), Table, false);
		const auto RowPanel = Studio::FindPanel(Field(Page, TEXT("profile")), Table, true);
		if (!TablePanel.IsNull())
			Paging->AddSlot().Padding(2)[Button(TEXT("Table panel"), [this, TablePanel]{ OpenPanel(TablePanel); })];
		for (const FString& Name : Names)
			Tables->AddSlot().Padding(2)[Button(Name, [this, Name]{ Load(TEXT("page"), {}, Name); }, Name != Table)];
		for (int32 I = 0; I < Columns.Num(); ++I)
		{
			const FString Header = Columns[I] + (Keys.Contains(Columns[I]) ? TEXT("  [key]") : TEXT(""));
			Grid->AddSlot(I, 0).Padding(4)[Label(Header + TEXT("\n") + (Types.IsValidIndex(I) ? Types[I] : FString()))];
		}
		int32 Number = 0;
		for (const auto& Item : Page.GetArrayField(TEXT("rows")))
		{
			const FCells& Cells = Item->AsArray();
			if (Cells.Num() != Columns.Num()) { Show(TEXT("Unexpected result shape."), true); return; }
			++Number;
			FCells Key;
			for (const auto& Name : Keys)
			{
				const int32 Index = Columns.IndexOfByKey(Name);
				if (!Cells.IsValidIndex(Index)) { Show(TEXT("Missing key column."), true); return; }
				Key.Add(Cells[Index]);
			}
			if (!RowPanel.IsNull() && !Key.IsEmpty())
				Grid->AddSlot(Columns.Num(), Number).Padding(1)
				[Button(TEXT("Row panel"), [this, RowPanel, Key]{ OpenPanel(RowPanel, Keys[0], Key); })];
			for (int32 I = 0; I < Columns.Num(); ++I)
			{
				const auto Cell = Cells[I]->AsObject();
				FString Text = DisplayCell(*Cell);
				Text.ReplaceInline(TEXT("\r"), TEXT("\\r"));
				Text.ReplaceInline(TEXT("\n"), TEXT("\\n"));
				const FString Name = Columns[I];
				const bool bEditable = !Key.IsEmpty() && Editable.Contains(Name) && !Keys.Contains(Name);
				Grid->AddSlot(I, Number).Padding(1)
				[
					SNew(SBox).MinDesiredWidth(108).MaxDesiredWidth(280)
					[
						Button(Text.Len() > 38 ? Text.Left(37) + TEXT("…") : Text,
							[this, Key, Name, Cell, bEditable, Row = Number-1] { Inspect(Key, Name, *Cell, bEditable, Row); })
					]
				];
			}
		}
		Paging->AddSlot().Padding(2)[Button(TEXT("Previous"), [this]
		{
			auto Prev = Pages;
			Prev.Pop();
			Load(TEXT("page"), MoveTemp(Prev));
		}, !Pages.IsEmpty())];
		Paging->AddSlot().Padding(6)[Label(FString::Printf(TEXT("Page %d   ·   %d rows"), Pages.Num()+1, Number))];
		const bool bMore = Page.GetBoolField(TEXT("more"));
		const FCells Next = bMore ? Page.GetArrayField(TEXT("next")) : FCells();
		Paging->AddSlot().Padding(2)[Button(TEXT("Next"), [this, Next]
		{
			auto History = Pages;
			History.Add(Next);
			Load(TEXT("page"), MoveTemp(History));
		}, bMore)];
		Paging->AddSlot().Padding(2)[Button(TEXT("New table"), [this]{ OpenForm(Authoring::EMode::Create, MakeShared<FJsonObject>()); })];
		Paging->AddSlot().Padding(2)[Button(TEXT("Schema"), [this]{ OpenForm(Authoring::EMode::Schema, Request()); })];
		Paging->AddSlot().Padding(2)[Button(TEXT("New row"), [this]{ OpenForm(Authoring::EMode::Insert, Request()); }, !Keys.IsEmpty())];
		Paging->AddSlot().Padding(2)[Button(TEXT("Undo"), [this]{ Load(TEXT("undo")); }, Page.GetBoolField(TEXT("can_undo")))];
		Paging->AddSlot().Padding(2)[Button(TEXT("Redo"), [this]{ Load(TEXT("redo")); }, Page.GetBoolField(TEXT("can_redo")))];
		Show(Table + (Page.GetBoolField(TEXT("draft")) ? TEXT("   ·   Draft saved locally") : TEXT("   ·   Working copy")));
		ShowSQL(Field(Page, TEXT("sql")));
	}

	void ShowSQL(const FString& SQL)
	{
		if (SQL.IsEmpty()) return;
		Detail->AddSlot().AutoHeight().Padding(2,8)[Label(TEXT("Proposed SQL"))];
		Detail->AddSlot().AutoHeight()[SNew(SMultiLineEditableTextBox).AutoWrapText(true).IsReadOnly(true).Text(FText::FromString(SQL))];
	}

	void OpenForm(Authoring::EMode Mode, TSharedRef<FJsonObject> Data)
	{
		if (!Ready()) return;
		if (Mode != Authoring::EMode::Json) ClearReview();
		Authoring::FForm Form;
		Form.Mode = Mode;
		Form.Workbench = Workbench;
		Form.Request = Data;
		Form.OnDirty = [this](bool Dirty){ bDirty = Dirty; };
		Form.Done = [this](TSharedPtr<FJsonObject> Reply)
		{
			if (!Reply) { ClearReview(); return; }
			Pages.Reset();
			Draw(*Reply);
		};
		Detail->AddSlot().AutoHeight()[Authoring::MakePane(MoveTemp(Form))];
	}

	void Paste(int32 First, const FString& Column)
	{
		if (!Ready()) return;
		auto Data = Request();
		Data->SetStringField(TEXT("column"), Column);
		FCells Targets;
		const auto& Rows = Current->GetArrayField(TEXT("rows"));
		for (int32 I = First; I < Rows.Num(); ++I)
		{
			auto Target = MakeShared<FJsonObject>();
			const auto& Cells = Rows[I]->AsArray();
			FCells Key;
			for (const auto& Name : Keys) Key.Add(Cells[Columns.IndexOfByKey(Name)]);
			Target->SetArrayField(TEXT("key"), Key);
			Target->SetArrayField(TEXT("cells"), Cells);
			Targets.Add(MakeShared<FJsonValueObject>(Target));
		}
		Data->SetArrayField(TEXT("targets"), Targets);
		OpenForm(Authoring::EMode::Paste, Data);
	}

	void Inspect(FCells Key, FString Name, const FJsonObject& Cell, bool bEditable, int32 Row)
	{
		if (!Ready()) return;
		ClearReview();
		const FString Initial = Field(Cell, TEXT("value"));
		const auto Expected = MakeShared<FJsonObject>(Cell);
		const auto Type = MakeShared<FString>(Field(Cell, TEXT("type")));
		if (!Key.IsEmpty()) Detail->AddSlot().AutoHeight()[MakeReferenceBrowser(Workbench, Table, Key)];
		if (bEditable)
		{
			Detail->AddSlot().AutoHeight().Padding(1,4)[Button(TEXT("Paste block here"), [this, Row, Name]{ Paste(Row, Name); })];
			const auto Fields = Current->GetObjectField(TEXT("metadata"))->GetObjectField(TEXT("columns"));
			const TSharedPtr<FJsonObject>* Spec = nullptr;
			if (Fields->TryGetObjectField(Name, Spec) && Field(**Spec, TEXT("type")) == TEXT("json"))
			{
				auto Data = Request();
				Data->SetStringField(TEXT("column"), Name);
				Data->SetArrayField(TEXT("key"), Key);
				Data->SetObjectField(TEXT("expected_cell"), Expected);
				OpenForm(Authoring::EMode::Json, Data);
				return;
			}
			if (auto Custom = FESQLExtensions::MakeEditor(Workbench, *Current, Table, Name, Key, Cell,
				[this]{ bDirty = false; Load(); }, [this](bool Dirty){ bDirty = Dirty; }))
			{
				Detail->AddSlot().AutoHeight()[Custom.ToSharedRef()];
				return;
			}
			if (auto Editor = MakePropertyEditor(Workbench, Table, Name, Key, Cell, [this]{ Load(); }))
			{
				Detail->AddSlot().AutoHeight()[Editor.ToSharedRef()];
				return;
			}
		}
		Detail->AddSlot().AutoHeight().Padding(2,6)
		[
			SNew(STextBlock).Text_Lambda([Type, Name]
			{
				return FText::FromString(Name + TEXT("   ·   ") + Type->ToUpper());
			})
		];
		if (bEditable)
		{
			TSharedRef<SWrapBox> Types = SNew(SWrapBox).UseAllottedSize(true);
			for (const TCHAR* Kind : {TEXT("text"), TEXT("integer"), TEXT("real"), TEXT("blob"), TEXT("null")})
				Types->AddSlot().Padding(1)[Button(Kind, [this, Type, Kind]{ *Type = Kind; bDirty = true; })];
			Detail->AddSlot().AutoHeight()[Types];
		}
		TSharedPtr<SMultiLineEditableTextBox> Value;
		Detail->AddSlot().AutoHeight().Padding(1,5)
		[
			SNew(SBox).MinDesiredHeight(60)
			[
				SAssignNew(Value, SMultiLineEditableTextBox)
				.Text(FText::FromString(Initial))
				.AutoWrapText(true)
				.IsReadOnly(!bEditable)
				.IsEnabled_Lambda([Type] { return *Type != TEXT("null"); })
				.OnTextChanged_Lambda([this](const FText&){ bDirty = true; })
			]
		];
		if (!bEditable)
		{
			Detail->AddSlot().AutoHeight()[Label(TEXT("Identity and unmanaged columns are read-only."))];
			return;
		}
		Detail->AddSlot().AutoHeight()[Label(TEXT("Use decimal numbers, hex for blobs and NULL for a missing value."))];
		Detail->AddSlot().AutoHeight().Padding(1,5)
		[
			Button(TEXT("Apply to draft"), [this, Key, Name, Type, Value, Expected, Initial]
			{
				auto Data = Request();
				Data->SetObjectField(TEXT("expected_cell"), Expected);
				Data->SetArrayField(TEXT("key"), Key);
				Data->SetStringField(TEXT("column"), Name);
				auto Proposed = MakeShared<FJsonObject>();
				Proposed->SetStringField(TEXT("type"), *Type);
				Proposed->SetStringField(TEXT("value"), *Type == TEXT("null") ? FString() : Properties::EditedText(Value->GetText(), Initial));
				Data->SetObjectField(TEXT("value"), Proposed);
				Data->SetNumberField(TEXT("limit"), 32);
				if (!Pages.IsEmpty()) Data->SetArrayField(TEXT("after"), Pages.Last());
				if (auto Reply = Call(TEXT("edit"), Data))
				{
					bDirty = false;
					Draw(*Reply);
				}
			})
		];
		Detail->AddSlot().AutoHeight()[Button(TEXT("Cancel edit"), [this] { bDirty = false; Detail->ClearChildren(); })];
	}

	void Handoff()
	{
		if (!Ready()) return;
		if (auto Reply = Call(TEXT("handoff"), Request()))
		{
			ClearReview();
			const FString Path = Field(*Reply, TEXT("path"));
			if (!FPaths::IsSamePath(Path, Workbench.GetWorkDirectory() / TEXT("work.db")) || !FPaths::FileExists(Path))
			{
				Show(TEXT("Unexpected working database path."), true);
				return;
			}
			Show(TEXT("Draft retained. Close the external editor before previewing SQL.   ") + Path);
			if (!FPlatformProcess::LaunchFileInDefaultExternalApplication(*Path))
				FPlatformProcess::ExploreFolder(*Workbench.GetWorkDirectory());
		}
	}

	void Review()
	{
		if (!Ready()) return;
		Revision.Reset();
		auto Data = Request();
		Data->SetObjectField(TEXT("choices"), Choices);
		const auto Plan = Call(TEXT("preview"), Data);
		if (!Plan) return;
		Detail->ClearChildren();
		const auto& Conflicts = Plan->GetArrayField(TEXT("conflicts"));
		for (const auto& Item : Conflicts)
		{
			const auto Conflict = Item->AsObject();
			const FString Id = Field(*Conflict, TEXT("id"));
			FString Key;
			for (const auto& Cell : Conflict->GetArrayField(TEXT("key")))
				Key += TEXT(" [") + DisplayCell(*Cell->AsObject()) + TEXT("]");
			const FString Title = Field(*Conflict, TEXT("table")) + Key + TEXT("   ·   ") + Field(*Conflict, TEXT("column"));
			Detail->AddSlot().AutoHeight().Padding(2,6)[Label(Title + TEXT("\nBase   ") + Field(*Conflict, TEXT("base")))];
			for (const TCHAR* Side : {TEXT("local"), TEXT("source")})
			{
				Detail->AddSlot().AutoHeight().Padding(2)
				[
					Button(FString(TEXT("Keep ")) + Side + TEXT("   ") + Field(*Conflict, Side),
						[this, Id, Side] { Choices->SetStringField(Id, Side); Review(); })
				];
			}
		}
		if (Conflicts.IsEmpty())
		{
			Revision = Field(*Plan, TEXT("revision"));
			Show(TEXT("Review the SQL and files before publishing."));
		}
		else Show(TEXT("Resolve the conflicting fields to continue."), true);
		TArray<FString> Files;
		Plan->TryGetStringArrayField(TEXT("files"), Files);
		if (!Files.IsEmpty()) Detail->AddSlot().AutoHeight().Padding(2,8)[Label(FString::Join(Files, TEXT("\n")))];
		ShowSQL(Field(*Plan, TEXT("sql")));
	}

	void Publish()
	{
		if (!Ready()) return;
		if (Revision.IsEmpty()) { Review(); return; }
		auto Data = Request();
		Data->SetObjectField(TEXT("choices"), Choices);
		Data->SetStringField(TEXT("expected_revision"), Revision);
		if (Call(TEXT("sync"), Data)) Load();
		else ClearReview();
	}

	void Recover()
	{
		if (Ready() && Call(TEXT("recover"), Request())) Load(TEXT("init"));
	}

	void Discard()
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo,
			NSLOCTEXT("ExtendedSQL", "Discard", "Discard all local draft edits in this workspace?")) != EAppReturnType::Yes) return;
		// The active table can itself be part of the discarded schema.
		if (Call(TEXT("discard"), MakeShared<FJsonObject>()))
		{
			bDirty = false;
			Table.Reset();
			Load();
		}
	}

	void FileExchange(bool bImport, const FString& Format)
	{
		if (!Ready() || Table.IsEmpty()) return;
		auto* Desktop = FDesktopPlatformModule::Get();
		if (!Desktop) return;
		const FString Filter = Format.ToUpper() + TEXT("|*.") + Format;
		const FString Default = Table + TEXT(".") + Format;
		TArray<FString> Files;
		const bool bSelected = bImport ?
			Desktop->OpenFileDialog(nullptr, TEXT("Import into draft"), Workbench.GetWorkDirectory(), Default, Filter, 0, Files) :
			Desktop->SaveFileDialog(nullptr, TEXT("Export table"), Workbench.GetWorkDirectory(), Default, Filter, 0, Files);
		if (!bSelected || Files.IsEmpty()) return;
		auto Data = Request();
		Data->SetStringField(TEXT("format"), Format);
		Data->SetStringField(TEXT("path"), FPaths::ConvertRelativePathToFull(Files[0]));
		if (Call(bImport ? TEXT("import") : TEXT("export"), Data))
		{
			if (bImport) Load();
			else Show(TEXT("Exported ") + Files[0]);
		}
	}

	void DataTableExchange(bool bImport)
	{
		if (!Ready() || Table.IsEmpty()) return;
		auto& Browser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get();
		auto Data = Request();
		FString Error;
		if (bImport)
		{
			FOpenAssetDialogConfig Open;
			Open.AssetClassNames.Add(UDataTable::StaticClass()->GetClassPathName());
			auto Assets = Browser.CreateModalOpenAssetDialog(Open);
			if (Assets.IsEmpty()) return;
			const auto* Source = Cast<UDataTable>(Assets[0].GetAsset());
			if (!Source) { Show(TEXT("Could not open this Data Table."), true); return; }
			if (!ReadDataTable(*Source, Columns, *Data, Error)) { Show(Error, true); return; }
			if (Call(TEXT("import"), Data)) Load();
			return;
		}
		FSaveAssetDialogConfig Save;
		Save.DefaultPath = TEXT("/Game/Editor");
		Save.DefaultAssetName = TEXT("DT_") + Table;
		Save.AssetClassNames.Add(UDataTable::StaticClass()->GetClassPathName());
		const FString ObjectPath = Browser.CreateModalSaveAssetDialog(Save);
		if (ObjectPath.IsEmpty()) return;
		const FString PackagePath = FPackageName::ObjectPathToPackageName(ObjectPath);
		if (!PackagePath.StartsWith(TEXT("/Game/Editor/")) || FindPackage(nullptr, *PackagePath) || FPackageName::DoesPackageExist(PackagePath))
		{
			Show(TEXT("Choose a new editor-only asset under /Game/Editor/."), true);
			return;
		}
		Data->SetStringField(TEXT("format"), TEXT("typed"));
		const auto Export = Call(TEXT("export"), Data);
		if (!Export) return;
		UPackage* Package = CreatePackage(*PackagePath);
		Package->SetPackageFlags(PKG_EditorOnly);
		auto* Asset = NewObject<UDataTable>(Package, FName(*FPackageName::ObjectPathToObjectName(ObjectPath)), RF_Public | RF_Transactional);
		if (!FillDataTable(*Export, *Asset, Error)) { Show(Error, true); return; }
		Asset->SetFlags(RF_Standalone);
		FAssetRegistryModule::AssetCreated(Asset);
		Asset->MarkPackageDirty();
		Browser.SyncBrowserToAssets(TArray<UObject*>{Asset});
		Show(TEXT("Data Table created. Save it in the Content Browser."));
	}
};
}

TSharedRef<SWidget> MakeWorkbench(const FESQLWorkbench& Workbench)
{
	return SNew(SESQLWorkbench, Workbench);
}
}
