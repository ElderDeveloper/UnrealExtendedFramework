// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimToolkit.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "EAnimCapture.h"
#include "EAnimGraph.h"
#include "EAnimPreview.h"
#include "EAnimRecords.h"
#include "Editor.h"
#include "EditorUndoClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GraphEditor.h"
#include "IDetailCustomization.h"
#include "IDetailPropertyRow.h"
#include "IDetailsView.h"
#include "InputCoreTypes.h"
#include "Misc/MessageDialog.h"
#include "Motion/EAnimImporter.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "EAnimWorkspace"
namespace EAnimEditor
{
	DECLARE_MULTICAST_DELEGATE_ThreeParams(FLocateIssue,UObject*,FName,FName)
	static FLocateIssue OnLocateIssue;

	struct FSelection
	{
		TArray<FName> Lists;
		FName List, Id;
		int32 Index = INDEX_NONE;
	};

	class FSelectionDetails final : public IDetailCustomization
	{
	public:
		explicit FSelectionDetails(TSharedPtr<FSelection> InSelection) : Selection(MoveTemp(InSelection)) {}
		virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
		{
			for (const FName List : Selection->Lists)
			{
				auto Array = Layout.GetProperty(List);
				Layout.HideProperty(Array);
				if (List != Selection->List || Selection->Index < 0) continue;
				auto Row = Array->GetChildHandle(uint32(Selection->Index));
				if (!Row || !Row->IsValidHandle()) continue;
				uint32 Count = 0;
				Row->GetNumChildren(Count);
				auto& Category = Layout.EditCategory("Selected", FText::FromName(Selection->Id), ECategoryPriority::Important);
				for (uint32 i = 0; i < Count; ++i)
				{
					auto Field = Row->GetChildHandle(i);
					if (!Field || !Field->GetProperty() || Field->GetProperty()->GetFName() == "Id" ||
						!Field->GetProperty()->HasAnyPropertyFlags(CPF_Edit)) continue;
					auto& Property = Category.AddProperty(Field);
					if (!Field->GetProperty()->IsA<FNameProperty>()) continue;
					const FName Key = Field->GetProperty()->GetFName();
					const FName Source = ReferenceList(List,Key);
					if (Source.IsNone()) continue;
					Property.CustomWidget()
						.NameContent()[Field->CreatePropertyNameWidget()]
						.ValueContent().MinDesiredWidth(120)
						[
							SNew(SComboButton)
							.OnGetMenuContent_Lambda([Field,Source](){ return ReferenceMenu(Field,Source); })
							.ButtonContent()[SNew(STextBlock).Text_Lambda([Field]()
							{
								FName Name;
								if (Field->IsValidHandle()) Field->GetValue(Name);
								return Name.IsNone() ? LOCTEXT("Unbound","None") : FText::FromName(Name);
							})]
						];
				}
			}
		}
	private:
		static FName ReferenceList(FName List,FName Field)
		{
			if (Field == "From" || Field == "To" || Field == "Entry" || Field == "State") return "States";
			if (Field == "Mask") return "Masks";
			if (Field == "Guard") return "Inputs";
			if (Field == "Clip") return "Takes";
			if (Field == "Group") return "Groups";
			if (Field == "Layer") return "Layers";
			if (Field == "Joint" || Field == "Driver") return "Joints";
			if (Field == "Socket") return "Sockets";
			if (List == "Bodies" && Field == "Parent") return "Bodies";
			return NAME_None;
		}

		static TSharedRef<SWidget> ReferenceMenu(const TSharedPtr<IPropertyHandle>& Field,FName Source)
		{
			FMenuBuilder Menu(true,nullptr);
			TArray<UObject*> Objects;
			if (Field->IsValidHandle()) Field->GetOuterObjects(Objects);
			UObject* Owner = Objects.Num() ? Objects[0] : nullptr;
			if (auto* P = Cast<UEAnimMotionProgram>(Owner))
			{
				if (Source == "Takes") Owner = P->Bank.Get();
				if (Source == "Joints" || Source == "Sockets") Owner = P->Bank ? P->Bank->Rig.Get() : nullptr;
			}
			TArray<FName> Options = Owner ? Ids(Owner,Source) : TArray<FName>();
			Options.Insert(NAME_None,0);
			for (const FName Id : Options)
			{
				Menu.AddMenuEntry(Id.IsNone() ? LOCTEXT("Unbound","None") : FText::FromName(Id),
					FText::FromName(Source),FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Field,Id]()
					{
						if (Field->IsValidHandle()) Field->SetValue(Id);
					})));
			}
			return Menu.MakeWidget();
		}

		TSharedPtr<FSelection> Selection;
	};

	TSharedRef<SWidget> SelectionDetails(UObject* Asset, FName List, FName Id)
	{
		auto Selection = MakeShared<FSelection>();
		Selection->Lists = Lists(Asset);
		Selection->List = List;
		Selection->Id = Id;
		Selection->Index = List.IsNone() ? INDEX_NONE : Ids(Asset,List).IndexOfByKey(Id);
		FDetailsViewArgs Args;
		Args.bAllowSearch = false;
		Args.bHideSelectionTip = true;
		Args.bShowOptions = false;
		Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		Args.ColumnWidth = .58f;
		auto Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);
		Details->RegisterInstancedCustomPropertyLayout(Asset->GetClass(), FOnGetDetailCustomizationInstance::CreateLambda(
			[Selection]() { return MakeShared<FSelectionDetails>(Selection); }));
		Details->SetObject(Asset);
		return Details;
	}

	static FString Caption(FName List, bool bProgram)
	{
		if (List == "States") return TEXT("State graph");
		if (List == "Rules") return TEXT("Transition rules");
		if (List == "Layers") return TEXT("Layer stack");
		if (List == "Masks") return TEXT("Joint masks");
		if (List == "Cues") return TEXT("Action timeline");
		if (List == "Roles") return bProgram ? TEXT("Scene roles") : TEXT("Rig roles");
		if (List == "Constraints") return TEXT("IK & warping");
		if (List == "Bodies") return TEXT("Ragdoll bodies");
		if (List == "Channels") return TEXT("Face & morphs");
		if (List == "Garments") return TEXT("Cloth");
		if (List == "Parts") return TEXT("Parts & materials");
		return List.ToString();
	}

	class SEAnimWorkspace final : public SCompoundWidget, public FEditorUndoClient
	{
	public:
		SLATE_BEGIN_ARGS(SEAnimWorkspace) {}
		SLATE_END_ARGS()

		virtual ~SEAnimWorkspace() override { Graph.SaveLayout(); }

		void Construct(const FArguments& Args, UObject* Object, TWeakPtr<FEAnimToolkit> Owner)
		{
			Asset = Object;
			Toolkit = Owner;
			Program = Cast<UEAnimMotionProgram>(Asset);
			Bank = Cast<UEAnimMotionBank>(Asset);
			Selected->Lists = Lists(Asset);
			if (Selected->Lists.Num()) Selected->List = Program ? FName("States") : Selected->Lists[0];
			GEditor->RegisterForUndo(this);
			OnLocateIssue.AddSP(this,&SEAnimWorkspace::FocusIssue);
			TWeakPtr<SEAnimWorkspace> Weak = SharedThis(this);
			FDetailsViewArgs ViewArgs;
			ViewArgs.bHideSelectionTip = true;
			ViewArgs.bAllowSearch = true;
			Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(ViewArgs);
			Details->RegisterInstancedCustomPropertyLayout(Asset->GetClass(),
				FOnGetDetailCustomizationInstance::CreateLambda([Selection = Selected](){ return MakeShared<FSelectionDetails>(Selection); }));
			Details->SetObject(Asset);
			Details->OnFinishedChangingProperties().AddSP(this, &SEAnimWorkspace::Changed);
			if (Program)
			{
				Graph.Create(*Program, [Weak](FName From, FName To)
				{
					if (auto Self = Weak.Pin())
					{
						Self->Selected->Id = Connect(*Self->Program, From, To);
						Self->Selected->List = "Rules";
						Self->bRebuild = true;
					}
				}, [Weak](FName List, FName Id)
				{
					if (auto Self = Weak.Pin(); Self && !Self->Graph.bSelecting)
						Self->Select(List, Id);
				});
			}
			auto Navigation = SNew(SScrollBox);
			for (FName List : Selected->Lists)
			{
				Navigation->AddSlot().Padding(1,2)
				[
					SNew(SButton).ContentPadding(FMargin(8,7))
					.ButtonColorAndOpacity_Lambda([this,List](){ return Selected->List == List ? FLinearColor(.06f,.53f,.43f) : FLinearColor::White; })
					.Text(FText::FromString(Caption(List, !!Program)))
					.OnClicked_Lambda([this,List]()
					{
						Search->SetText(FText::GetEmpty());
						Select(List, Last.FindRef(List));
						return FReply::Handled();
					})
				];
			}
			auto Toolbar = SNew(SWrapBox).UseAllottedSize(true);
			Add(Toolbar, TEXT("Compile"), [this](){ Refresh(); });
			Add(Toolbar, TEXT("Go to issue"), [this](){ Locate(); });
			Add(Toolbar, TEXT("Save As"), [this](){ if (auto T = Toolkit.Pin()) T->SaveAssetAs_Execute(); });
			Add(Toolbar, TEXT("Diff"), [this](){ if (auto T = Toolkit.Pin()) T->Diff(); });
			Add(Toolbar, TEXT("Restore"), [this](){ if (auto T = Toolkit.Pin()) T->Restore(); Refresh(); });
			Add(Toolbar, TEXT("Undo"), [](){ GEditor->UndoTransaction(); });
			Add(Toolbar, TEXT("Redo"), [](){ GEditor->RedoTransaction(); });
			if (Program)
			{
				if (Program->Version != UEAnimMotionProgram::CurrentVersion)
					Add(Toolbar,TEXT("Upgrade source"),[this]()
					{
						FString Message;
						if (UpgradeSource(*Program,Message)) Refresh();
						Preview->Status = Message;
					});
				Add(Toolbar, TEXT("Character template"), [this](){ Example(true); });
				Add(Toolbar, TEXT("Mechanism template"), [this](){ Example(false); });
				Add(Toolbar, TEXT("Starter from bank"), [this]()
				{
					if (FillStarter(*Program)) Refresh();
					else Preview->Status = TEXT("Assign a populated bank to a program with no states.");
				});
				Add(Toolbar, TEXT("Pin next PIE"), [this](){ Preview->PinNext(); });
				Add(Toolbar, TEXT("Trace PIE surface"), [this](){ Preview->ToggleTrace(); });
				Add(Toolbar, TEXT("Arm PIE capture"), [this]()
				{
					auto Session = MakeShared<FEAnimCapture>();
					if (Session->Begin(Preview->PinnedWorld.Get(),Preview->Pinned,Preview->PinnedComponent.Get())) Capture = Session;
					else Preview->Report = TEXT("Pin a compatible live handle first.");
				});
				Add(Toolbar, TEXT("Replay PIE"), [this](){ ReplayPIE(false); });
				Add(Toolbar, TEXT("Export PIE"), [this](){ ReplayPIE(true); });
				Add(Toolbar, TEXT("Replay & compare"), [this](){ Preview->Compare(false); });
				Add(Toolbar, TEXT("Network replay"), [this](){ Preview->NetworkTrial(); });
				Add(Toolbar, TEXT("Clear commands"), [this](){ Preview->ResetCommands(); });
				Add(Toolbar, TEXT("Export fixture"), [this](){ Preview->Compare(true); });
			}
			if (auto* Profile = Cast<UEAnimQualityProfile>(Asset))
				Add(Toolbar, TEXT("Crowd profiler"), [this,Profile](){ Preview->Profile(*Profile); });
			if (Bank || Asset->IsA<UEAnimRigBinding>() || Asset->IsA<UEAnimPart>())
				Add(Toolbar, TEXT("Reimport"), [this](){ Reimport(); });
			if (Bank)
				Add(Toolbar, TEXT("Build visual pages"), [this]()
				{
					FString Message;
					bValid = FEAnimImporter::ExportPages(*Bank,Message);
					Preview->Status = Message;
				});
			Add(Toolbar, TEXT("Validation"), [](){ FGlobalTabmanager::Get()->TryInvokeTab(ValidationId); });
			Add(Toolbar, TEXT("Settings"), [](){ GetDefault<UEAnimSettings>()->OpenInEditor(); });

			auto Middle = SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(2)
				[SAssignNew(Search, SSearchBox).HintText(LOCTEXT("Filter","Filter by ID, trigger, claim or joint"))
					.OnTextChanged_Lambda([this](const FText& Value){ Filter = Value.ToString(); if (Rows) RebuildRows(); })]
				+ SVerticalBox::Slot().AutoHeight().Padding(2)[SAssignNew(Actions, SWrapBox).UseAllottedSize(true)]
				+ SVerticalBox::Slot().FillHeight(.5f)[SAssignNew(Rows, SScrollBox)]
				+ SVerticalBox::Slot().AutoHeight().Padding(3)[SAssignNew(LinksBox, SVerticalBox)];
			if (Program) Middle->AddSlot().FillHeight(1)[Graph.Widget.ToSharedRef()];
			auto Controls = SNew(SWrapBox).UseAllottedSize(true);
			Add(Controls, TEXT("Restart"), [this](){ Preview->Scrub(0); });
			Add(Controls, TEXT("Play / Pause"), [this](){ if (!Preview->Pinned.IsSet()) Preview->bPlaying = !Preview->bPlaying; });
			Add(Controls, TEXT("+1 frame"), [this](){ Preview->Scrub(Preview->Seconds + 1./60.); });
			Add(Controls, TEXT("Hit"), [this](){ Trigger(TEXT("Hit")); });
			Add(Controls, TEXT("Page miss"), [this](){ Preview->bPageMiss = !Preview->bPageMiss; Preview->Evaluate(); });
			Add(Controls, TEXT("Swap"), [this](){ Trigger(TEXT("EquipmentSwap")); });
			Controls->AddSlot()
			[
				SNew(SBox).WidthOverride(100)
				[SNew(SNumericEntryBox<double>).MinValue(0).AllowSpin(false)
					.Value_Lambda([this](){ return TOptional<double>(Preview->Seconds); })
					.OnValueCommitted_Lambda([this](double Time, ETextCommit::Type){ Preview->Scrub(Time); })]
			];
			auto View = SNew(SVerticalBox)
				+ SVerticalBox::Slot().FillHeight(1)[MakeViewport(Preview.ToSharedRef())]
				+ SVerticalBox::Slot().FillHeight(.5f)
				[SNew(SScrollBox)
					+ SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]()
					{
						return Capture ? FText::FromString(Capture->Status()) : FText::GetEmpty();
					})]
					+ SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).Text_Lambda([this](){ return FText::FromString(Preview->Describe()); })]
					+ SScrollBox::Slot()[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(.32f,.9f,.75f))
						.Text_Lambda([this](){ return FText::FromString(Preview->Report); })]];
			ChildSlot
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(4)[Toolbar]
				+ SVerticalBox::Slot().AutoHeight().Padding(8,4)
				[SNew(STextBlock).AutoWrapText(true).ColorAndOpacity_Lambda([this]()
					{ return bValid ? FLinearColor(.28f,.91f,.69f) : FLinearColor(1,.56f,.25f); })
					.Text_Lambda([this](){ return FText::FromString(Preview->Status); })]
				+ SVerticalBox::Slot().FillHeight(1)
				[SNew(SSplitter)
					+ SSplitter::Slot().Value(.13f)[Navigation]
					+ SSplitter::Slot().Value(.25f)[View]
					+ SSplitter::Slot().Value(.35f)[Middle]
					+ SSplitter::Slot().Value(.27f)[Details.ToSharedRef()]]
				+ SVerticalBox::Slot().AutoHeight().Padding(4)[Controls]
				+ SVerticalBox::Slot().AutoHeight().Padding(8,0)
				[MakeTimeline(Asset, Preview.ToSharedRef(), [Weak](FName Id)
				{
					if (auto Self = Weak.Pin())
					{
						if (Self->Program) Self->Select("Cues",Id);
						Self->bRebuild = true;
					}
				})]
				+ SVerticalBox::Slot().AutoHeight().Padding(8,4)
				[SNew(SSlider).Value_Lambda([this](){ return float(Preview->Seconds / Preview->Span); })
					.OnValueChanged_Lambda([this](float Value){ Preview->Scrub(Value * Preview->Span); })]
			];
			Refresh();
		}

		virtual void Tick(const FGeometry& Geometry, const double Now, const float Delta) override
		{
			SCompoundWidget::Tick(Geometry, Now, Delta);
			const bool bMouseDown = FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton);
			if (bRebuild && !bMouseDown) Refresh();
			else if (bCompile && !bMouseDown)
			{
				bCompile = false;
				if (Program) Graph.Rebuild(*Program);
				RebuildRows();
				Compile();
			}
			Preview->Step(Delta);
		}

		virtual void PostUndo(bool bSuccess) override { bRebuild = bSuccess; }
		virtual void PostRedo(bool bSuccess) override { bRebuild = bSuccess; }

		virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override
		{
			if (Editable() && Key.GetKey() == EKeys::Delete) ChangeRow(EChange::Remove);
			else if (Editable() && Key.IsControlDown() && Key.GetKey() == EKeys::D) ChangeRow(EChange::Duplicate);
			else return SCompoundWidget::OnKeyDown(Geometry, Key);
			return FReply::Handled();
		}

	private:
		UObject* Asset = nullptr;
		UEAnimMotionProgram* Program = nullptr;
		UEAnimMotionBank* Bank = nullptr;
		TWeakPtr<FEAnimToolkit> Toolkit;
		TSharedPtr<FSelection> Selected = MakeShared<FSelection>();
		TSharedPtr<FEAnimPreview> Preview = MakeShared<FEAnimPreview>();
		TSharedPtr<FEAnimCapture> Capture;
		TMap<FName,FName> Last;
		TSharedPtr<IDetailsView> Details;
		TSharedPtr<SSearchBox> Search;
		TSharedPtr<SScrollBox> Rows;
		TSharedPtr<SWrapBox> Actions;
		TSharedPtr<SVerticalBox> LinksBox;
		FEAnimGraphView Graph;
		FString Filter;
		FName Replacement;
		int32 Joint = 0;
		bool bRebuild = false, bCompile = false, bValid = false;

		bool Editable() const
		{
			return !Selected->List.IsNone() && Selected->List != "Joints" && Selected->List != "Sections";
		}

		static void Add(TSharedRef<SWrapBox> Bar, const TCHAR* Label, TFunction<void()> Action)
		{
			Bar->AddSlot().Padding(2)
			[
				SNew(SButton).Text(FText::FromString(Label))
				.OnClicked_Lambda([Run = MoveTemp(Action)]()
				{
					CommitFocusedField();
					Run();
					return FReply::Handled();
				})
			];
		}

		void Changed(const FPropertyChangedEvent&) { bCompile = true; }

		void Trigger(FName Input)
		{
			Preview->Issue(Input);
		}

		void ReplayPIE(bool bExport)
		{
			if (!Capture || Capture->Samples.IsEmpty())
			{
				Preview->Report = TEXT("Arm capture and start a new play on the pinned generation.");
				return;
			}
			Capture->Replay(bExport);
			Preview->Report = Capture->Snapshot->Report;
		}

		void Reimport()
		{
			FScopedTransaction Tx(LOCTEXT("Import", "Reimport animation source"));
			FString Error;
			bool bSuccess = false;
			if (auto* Rig = Cast<UEAnimRigBinding>(Asset)) bSuccess = FEAnimImporter::Reimport(*Rig, Error);
			else if (auto* Part = Cast<UEAnimPart>(Asset)) bSuccess = FEAnimImporter::Reimport(*Part, Error);
			else if (Bank) bSuccess = FEAnimImporter::Reimport(*Bank, Error);
			if (bSuccess) Refresh();
			else { Tx.Cancel(); Preview->Status = Error; bValid = false; }
		}

		void Example(bool bCharacter)
		{
			FString Message;
			if (InstallExample(*Program,bCharacter,Message)) Refresh();
			Preview->Status = Message;
		}

		void Locate()
		{
			FName List, Id;
			auto* Target = FindIssue(Asset,Preview->Status,List,Id);
			if (Target && Target != Asset)
			{
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Target);
			}
			OnLocateIssue.Broadcast(Target,List,Id);
		}

		void FocusIssue(UObject* Target,FName List,FName Id)
		{
			if (Target != Asset || List.IsNone()) return;
			Search->SetText(FText::GetEmpty());
			Select(List,Id);
		}

		void Compile()
		{
			const double Time = Preview->Seconds;
			bValid = Preview->Compile(Asset, Selected->List == "Takes" ? Selected->Id : Last.FindRef("Takes"));
			if (bValid && Time > 0) Preview->Scrub(Time);
		}

		void Refresh()
		{
			bRebuild = bCompile = false;
			if (Program) Graph.Rebuild(*Program);
			Select(Selected->List, Selected->Id);
			Compile();
		}

		void Select(FName List, FName Id)
		{
			CommitFocusedField();
			const auto All = Ids(Asset, List);
			Selected->List = List;
			Selected->Id = All.Contains(Id) ? Id : (All.IsEmpty() ? NAME_None : All[0]);
			Selected->Index = All.IndexOfByKey(Selected->Id);
			Last.Add(List, Selected->Id);
			if (List == "Masks") Preview->Mask = Selected->Id;
			if (List == "Joints") Preview->InspectJoint = Selected->Index;
			if (List == "Takes" && Preview->Bank && Preview->Bank->FindTake(Selected->Id))
			{
				Preview->Take = Selected->Id;
				Preview->Scrub(0);
			}
			Replacement = NAME_None;
			Graph.Highlight(List, Selected->Id);
			RebuildRows();
			RebuildActions();
			Details->ForceRefresh();
		}

		void RebuildRows()
		{
			Rows->ClearChildren();
			const FName List = Selected->List;
			const auto All = Ids(Asset, List);
			for (int32 i = 0; i < All.Num(); ++i)
			{
				const FName Id = All[i];
				FString Label = Id.ToString();
				if (Program && List == "Rules")
				{
					const auto& R = Program->Rules[i];
					Label = FString::Printf(TEXT("%s    %s > %s    %s    [%d]    %s"), *Label, *R.From.ToString(),
						*R.To.ToString(), *R.Trigger.ToString(), R.Priority, *R.Guard.ToString());
				}
				if (Program && List == "States")
					Label += FString::Printf(TEXT("   %s   %s"), *Program->States[i].Clip.ToString(), Program->Entry == Id ? TEXT("Entry") : TEXT(""));
				if (Program && List == "Layers")
					Label += FString::Printf(TEXT("   %s    %.2f   %s"), *Program->Layers[i].Mask.ToString(),
						Program->Layers[i].Weight, Program->Layers[i].bMuted ? TEXT("Muted") : TEXT(""));
				if (Program && List == "Cues")
				{
					const auto& C = Program->Cues[i];
					Label += FString::Printf(TEXT("    %.3f s    %s    %s    %s"), C.Time, *C.State.ToString(), *C.Trigger.ToString(), *C.Claim.ToString());
				}
				if (Program && List == "Constraints") Label += TEXT("    ") + Program->Constraints[i].Joint.ToString();
				if (Bank && List == "Takes") Label += FString::Printf(TEXT("    %.3f s    %d keys"), Bank->Takes[i].Duration, Bank->Takes[i].KeyCount);
				if (!Filter.IsEmpty() && !Label.Contains(Filter)) continue;
				Rows->AddSlot().Padding(1)
				[
					SNew(SButton).HAlign(HAlign_Left).ContentPadding(FMargin(6,5))
					.ButtonColorAndOpacity(Selected->Id == Id ? FLinearColor(.04f,.5f,.46f) : FLinearColor::White)
					.Text(FText::FromString(Label))
					.OnClicked_Lambda([this,List,Id](){ Select(List,Id); return FReply::Handled(); })
				];
			}
		}

		void RebuildActions()
		{
			Actions->ClearChildren();
			LinksBox->ClearChildren();
			if (!Editable()) return;
			const auto Bar = Actions.ToSharedRef();
			Add(Bar,TEXT("Add"),[this](){ ChangeRow(EChange::Add); });
			if (Selected->Index < 0) return;
			Add(Bar,TEXT("Duplicate"),[this](){ ChangeRow(EChange::Duplicate); });
			Add(Bar,TEXT("Earlier"),[this](){ ChangeRow(EChange::Earlier); });
			Add(Bar,TEXT("Later"),[this](){ ChangeRow(EChange::Later); });
			Add(Bar,TEXT("Remove"),[this](){ ChangeRow(EChange::Remove); });
			LinksBox->AddSlot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).Padding(2)
				[SNew(SEditableTextBox).Text(FText::FromName(Selected->Id)).ToolTipText(LOCTEXT("Name","Rename ID and its links"))
					.OnTextCommitted_Lambda([this](const FText& Name, ETextCommit::Type Type)
					{
						if (Type != ETextCommit::OnCleared && !Name.IsEmpty() && Name.ToString() != Selected->Id.ToString())
							ChangeRow(EChange::Rename,FName(*Name.ToString()));
					})]
				+ SHorizontalBox::Slot().FillWidth(1).Padding(2)
				[SNew(SEditableTextBox).HintText(LOCTEXT("Replace","Replacement ID for removal"))
					.OnTextChanged_Lambda([this](const FText& Name){ Replacement = FName(*Name.ToString()); })]
			];
			if (!Program) return;
			if (Selected->List == "Roles")
			{
				const FName RoleId = Selected->Id;
				LinksBox->AddSlot().AutoHeight().Padding(2)
				[
					SNew(SEditableTextBox)
					.HintText(LOCTEXT("OfferVariant","Offered preview variant (blank uses authored variant)"))
					.Text(Preview->OfferedVariants.Contains(RoleId) ? FText::FromName(Preview->OfferedVariants.FindChecked(RoleId)) : FText::GetEmpty())
					.OnTextCommitted_Lambda([this,RoleId](const FText& Text,ETextCommit::Type Type)
					{
						if (Type == ETextCommit::OnCleared) return;
						const FString Offer = Text.ToString().TrimStartAndEnd();
						if (Offer.IsEmpty()) Preview->OfferedVariants.Remove(RoleId);
						else Preview->OfferedVariants.Add(RoleId,FName(*Offer));
						Preview->bShowRoles = true;
						Preview->Evaluate();
					})
				];
				Add(Bar, TEXT("Transfer beat"),[this]()
				{
					if (!Preview->Program) return;
					for (const auto& Role : Preview->Program->Roles)
						if (Role.bRequired || !Preview->Omitted.Contains(Role.Id))
						{
							Preview->bShowRoles = true;
							Preview->Scrub(Role.Beat);
							return;
						}
				});
				Add(Bar, TEXT("Preview roles"),[this]()
				{
					Preview->bShowRoles = !Preview->bShowRoles;
					Preview->Evaluate();
				});
				Add(Bar,TEXT("Toggle admission"),[this]()
				{
					if (!Program->Roles.IsValidIndex(Selected->Index)) return;
					const auto& Role = Program->Roles[Selected->Index];
					if (Role.bRequired)
					{
						Preview->Status = TEXT("This role is required. Rebind its state or socket in Details.");
						return;
					}
					if (!Preview->Omitted.Remove(Role.Id)) Preview->Omitted.Add(Role.Id);
					Preview->bShowRoles = true;
					Preview->Evaluate();
				});
			}
			if (Selected->List == "Constraints")
			{
				Add(Bar,TEXT("Probe warp"),[this](){ Preview->Probe(Selected->Id,false); });
				Add(Bar,TEXT("Probe blocked"),[this](){ Preview->Probe(Selected->Id,true); });
				Add(Bar,TEXT("First residual"),[this]()
				{
					if (Preview->FirstResidual >= 0)
					{
						Preview->Scrub(Preview->FirstResidual);
						Select("Constraints",Preview->ProbeId);
					}
				});
			}
			if (Selected->List == "Garments" && Program->Garments.IsValidIndex(Selected->Index) && Program->Bank && Program->Bank->Rig)
			{
				const auto& Garment = Program->Garments[Selected->Index];
				for (int32 i = 0; i < Garment.Pins.Num(); ++i)
				{
					const auto& Pin = Garment.Pins[i];
					const FString Label = FString::Printf(TEXT("Rebind vertex %d    %s    %.2f"),Pin.Vertex,*Pin.Driver.ToString(),Pin.Weight);
					LinksBox->AddSlot().AutoHeight().Padding(2)
					[SNew(SComboButton).ButtonContent()[SNew(STextBlock).Text(FText::FromString(Label))]
						.OnGetMenuContent_Lambda([Self = TWeakPtr<SEAnimWorkspace>(SharedThis(this)),i,Id=Garment.Id]()
						{
							FMenuBuilder Menu(true,nullptr);
							const auto Editor = Self.Pin();
							if (Editor && Editor->Program->Bank && Editor->Program->Bank->Rig)
								for (const auto& Bone : Editor->Program->Bank->Rig->Joints)
									Menu.AddMenuEntry(FText::FromName(Bone.Id),LOCTEXT("Offset","Recompute offset in the new driver's rest space"),
										FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Self,i,Id,Driver=Bone.Id]()
										{
											if (auto UI = Self.Pin(); UI && RebindPin(*UI->Program,Id,i,Driver)) UI->bRebuild = true;
										})));
							return Menu.MakeWidget();
						})];
				}
			}
			if (Selected->List == "Channels")
			{
				Add(Bar, TEXT("Send sample"),[this]()
				{
					if (!Program->Channels.IsValidIndex(Selected->Index)) return;
					const auto& Channel = Program->Channels[Selected->Index];
					Preview->Issue(Channel.InputName(),1.f,Channel.Head);
				});
			}
			if (Selected->List == "Inputs")
			{
				LinksBox->AddSlot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(3)
					[SNew(STextBlock).Text(LOCTEXT("TestInput","Preview value"))]
					+ SHorizontalBox::Slot().FillWidth(1)
					[SNew(SNumericEntryBox<float>).AllowSpin(false)
						.Value_Lambda([this](){ return TOptional<float>(Preview->Player.Inputs.FindRef(Selected->Id)); })
						.OnValueCommitted_Lambda([this](float Value, ETextCommit::Type){ Preview->Issue(Selected->Id,Value); })]
				];
			}
			if (Selected->List == "States")
			{
				Add(Bar, TEXT("Make entry"), [this]()
				{
					const FScopedTransaction Tx(LOCTEXT("Entry", "Choose entry state"));
					Program->Modify();
					Program->Entry = Selected->Id;
					Program->PostEditChange();
					Refresh();
				});
			}
			if (Selected->List == "Rules")
			{
				Add(Bar, TEXT("Trigger now"), [this]()
				{
					if (Program->Rules.IsValidIndex(Selected->Index)) Trigger(Program->Rules[Selected->Index].Trigger);
				});
				Add(Bar, TEXT("Cue at playhead"), [this]()
				{
					if (Preview->Pinned.IsSet()) return;
					const FName Id = TriggerAt(*Program, Selected->Id, Preview->Player.Time());
					if (!Id.IsNone()) { Select("Cues",Id); Refresh(); }
				});
			}
			if (Selected->List == "Masks" && Program->Bank && Program->Bank->Rig)
			{
				auto* Rig = Program->Bank->Rig.Get();
				auto Bones = SNew(SScrollBox);
				for (int32 i = 0; i < Rig->Joints.Num(); ++i)
				{
					const auto& Bone = Rig->Joints[i];
					const float Weight = Program->Masks[Selected->Index].Weights.FindRef(Bone.Id);
					Bones->AddSlot()[SNew(SButton).HAlign(HAlign_Left)
						.ButtonColorAndOpacity(i == Joint ? FLinearColor(.08f,.5f,.42f) : FLinearColor::White)
						.Text(FText::FromString(FString::Printf(TEXT("%s    %.2f    %s"), *Bone.Id.ToString(), Weight,
							Bone.bPrivate ? TEXT("Private") : TEXT(""))))
						.OnClicked_Lambda([this,i](){ Preview->InspectJoint = Joint = i; RebuildActions(); return FReply::Handled(); })];
				}
				LinksBox->AddSlot().AutoHeight()[SNew(SBox).MaxDesiredHeight(128)[Bones]];
				Add(Bar,TEXT("Paint chain"),[this](){ PaintChain(1,false,false); });
				Add(Bar,TEXT("Exclude"),[this](){ PaintChain(0,false,false); });
				Add(Bar,TEXT("Feather"),[this](){ PaintChain(1,true,false); });
				Add(Bar,TEXT("Mirror"),[this](){ PaintChain(1,false,true); });
			}
		}

		void PaintChain(float Weight, bool bFeather, bool bMirror)
		{
			if (EAnimEditor::Paint(*Program, Selected->Id, Joint, Weight, bFeather, bMirror)) Refresh();
		}

		void ChangeRow(EChange Edit, FName Target = NAME_None)
		{
			FLinks References;
			if (Edit == EChange::Remove || Edit == EChange::Rename)
			{
				References = Links(Asset,Selected->List,Selected->Id);
				if (!References.Blocker.IsEmpty() && (Edit == EChange::Remove || !References.bRemovalOnly)) { Preview->Status = References.Blocker; return; }
				if (Edit == EChange::Remove)
				{
					Target = Replacement;
					if ((References.bNeedsReplacement || !Target.IsNone()) && (Target == Selected->Id ||
						!Ids(Asset,Selected->List).Contains(Target)))
					{
						Preview->Status = TEXT("Enter another ID from this list in Replacement ID before removal.");
						return;
					}
					FString Question = FString::Printf(TEXT("Remove %s?"), *Selected->Id.ToString());
					if (!References.Descriptions.IsEmpty())
					{
						Question += Target.IsNone() ? TEXT("\nIncident rules and cues will be removed. Entry and optional links will be reset.") :
							TEXT("\nReassign links to ") + Target.ToString();
						Question += TEXT("\n\n") + FString::Join(References.Descriptions,TEXT("\n"));
					}
					if (FMessageDialog::Open(EAppMsgType::YesNo,FText::FromString(Question)) != EAppReturnType::Yes) return;
				}
			}
			Selected->Id = Change(Asset, Selected->List, Selected->Id, Edit, Target, &References);
			bRebuild = true;
		}
	};

	TSharedRef<SWidget> Workspace(UObject* Asset, TWeakPtr<FEAnimToolkit> Toolkit)
	{
		return SNew(SEAnimWorkspace,Asset,Toolkit);
	}
}
#undef LOCTEXT_NAMESPACE
