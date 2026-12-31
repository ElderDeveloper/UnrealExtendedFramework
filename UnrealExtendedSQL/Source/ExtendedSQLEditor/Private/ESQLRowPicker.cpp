// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPropertyData.h"

#include "ESQLDesign.h"
#include "DetailWidgetRow.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphUtilities.h"
#include "IPropertyTypeCustomization.h"
#include "K2Node_CallFunction.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "SGraphPin.h"
#if __has_include("Widgets/Input/SSearchableComboBox.h")
#include "Widgets/Input/SSearchableComboBox.h"
#else
#include "SSearchableComboBox.h"
#endif
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Properties
{
	TSharedRef<SWidget> Picker(TArray<FChoice> Options, TFunction<TOptional<FString>()> GetValue,
		TFunction<void(const FChoice*)> SetValue, bool bOptional, TFunction<FString()> MissingTitle)
	{
		return Picker(MakeShared<const FOptions>(MoveTemp(Options)), MoveTemp(GetValue), MoveTemp(SetValue), bOptional, MoveTemp(MissingTitle));
	}

	TSharedRef<SWidget> Picker(TSharedRef<const FOptions> Options, TFunction<TOptional<FString>()> GetValue,
		TFunction<void(const FChoice*)> SetValue, bool bOptional, TFunction<FString()> MissingTitle)
	{
		const auto Labels = MakeShared<TArray<TSharedPtr<FString>>>(Options->Labels);
		if (bOptional) Labels->Add(MakeShared<FString>(TEXT("Clear selection")));
		return SNew(SSearchableComboBox)
			.OptionsSource(&Labels.Get())
			.SearchVisibility(EVisibility::Visible)
			.bAlwaysSelectItem(true) // Enter confirms a row that the arrow keys already selected. An undo can also bring an old value back.
			.OnGenerateWidget_Lambda([](TSharedPtr<FString> Label)
			{
				return SNew(STextBlock).Text(FText::FromString(*Label));
			})
			.OnSelectionChanged_Lambda([Options, Labels, SetValue](TSharedPtr<FString> Label, ESelectInfo::Type Select)
			{
				if (!Label || (Select != ESelectInfo::OnKeyPress && Select != ESelectInfo::OnMouseClick)) return;
				const int32 Index = Labels->IndexOfByKey(Label);
				if (Index != INDEX_NONE) SetValue(Options->Choices.IsValidIndex(Index) ? &Options->Choices[Index] : nullptr);
			})
			[
				// Slate asks for this text on every frame. Search the rows only when the value changed.
				SNew(STextBlock).Text_Lambda([Options, GetValue, MissingTitle, Known = TOptional<FString>(), Title = FText()]() mutable
				{
					const auto Value = GetValue();
					if (!Value.IsSet()) return FText::FromString(TEXT("Select…"));
					if (Known.IsSet() && Exact(*Known, *Value)) return Title;
					const auto* Choice = Options->Choices.FindByPredicate([&](const FChoice& Item) { return Exact(Item.Value, *Value); });
					Title = FText::FromString(Choice ? Choice->Title : TEXT("Missing — ") + (MissingTitle ? MissingTitle() : *Value));
					Known = Value;
					return Title;
				})
			];
	}

	namespace
	{
		struct FBinding
		{
			FString Profile;
			FString Table;
			FString Label;
			FESQLRowFilter Filter;
			bool bOptional = true;
			TFunction<FESQLRowRef()> Get;
			TFunction<void(const FESQLRowRef&)> Set;

			void Metadata(const FProperty* Property)
			{
				if (!Property) return;
				Profile = Property->GetMetaData(TEXT("ESQLProfile"));
				Table = Property->GetMetaData(TEXT("ESQLTable"));
				Label = Property->GetMetaData(TEXT("ESQLLabel"));
				Filter.Column = Property->GetMetaData(TEXT("ESQLFilterColumn"));
				Filter.JsonPath = Property->GetMetaData(TEXT("ESQLFilterJsonPath"));
				Filter.Value = Property->GetMetaData(TEXT("ESQLFilterValue"));
				Filter.bMatchEmptyString = Property->HasMetaData(TEXT("ESQLFilterValue"));
				if (Property->HasMetaData(TEXT("ESQLAllowNone")))
					bOptional = Property->GetBoolMetaData(TEXT("ESQLAllowNone"));
			}
		};

		class SRowPicker final : public SCompoundWidget
		{
		public:
			SLATE_BEGIN_ARGS(SRowPicker) {}
			SLATE_END_ARGS()

			void Construct(const FArguments&, FBinding InBinding)
			{
				Binding = MoveTemp(InBinding);
				OnCatalogChanged.AddSP(this, &SRowPicker::Refresh);
				Refresh();
			}

		private:
			FBinding Binding;

			void Refresh()
			{
				const FESQLRowRef Old = Binding.Get();
				FString Error;
				auto Catalog = Lookup(Binding.Profile.IsEmpty() ? Old.Profile : Binding.Profile, Error);
				if (!Catalog)
				{
					ChildSlot[SNew(STextBlock).Text(FText::FromString(Old.Key + TEXT("  ") + Error)).AutoWrapText(true)];
					return;
				}
				const auto Options = Catalog->RowOptions(Binding.Table, Binding.Label, Binding.Filter);
				const FString Profile = Catalog->Profile;
				ChildSlot[Picker(Options, [Source = Binding, Profile]() -> TOptional<FString>
				{
					FESQLRowRef Current = Source.Get();
					if (!Current.IsSet()) return {};
					if (Current.Profile.IsEmpty()) Current.Profile = Profile;
					if (Current.Table.IsEmpty()) Current.Table = Source.Table;
					return Token(Current);
				}, [Source = Binding, Options](const FChoice* Choice)
				{
					Source.Set(Choice ? Options->Rows[UE_PTRDIFF_TO_INT32(Choice - Options->Choices.GetData())] : FESQLRowRef());
				}, Binding.bOptional, [Source = Binding] { return Source.Get().Key; })];
			}
		};

		class FDetails final : public IPropertyTypeCustomization
		{
		public:
			virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row,
				IPropertyTypeCustomizationUtils&) override
			{
				FBinding Source;
				Source.Metadata(Handle->GetProperty());
				Source.Get = [Handle]
				{
					FString Text;
					FESQLRowRef Ref;
					if (Handle->GetValueAsFormattedString(Text) == FPropertyAccess::Success) ReadReference(Text, Ref);
					return Ref;
				};
				Source.Set = [Handle](const FESQLRowRef& Value)
				{
					Handle->SetValueFromFormattedString(ExportReference(Value));
				};
				Row.NameContent()[Handle->CreatePropertyNameWidget()]
					.ValueContent().MinDesiredWidth(240)[SNew(SRowPicker, MoveTemp(Source))];
			}
			virtual void CustomizeChildren(TSharedRef<IPropertyHandle>, IDetailChildrenBuilder&,
				IPropertyTypeCustomizationUtils&) override {}
		};

		class SRowPin final : public SGraphPin
		{
		public:
			SLATE_BEGIN_ARGS(SRowPin) {}
			SLATE_END_ARGS()

			void Construct(const FArguments&, UEdGraphPin* Pin)
			{
				SGraphPin::Construct(SGraphPin::FArguments(), Pin);
			}

			virtual TSharedRef<SWidget> GetDefaultValueWidget() override
			{
				FBinding Source;
				if (const auto* Call = Cast<UK2Node_CallFunction>(GraphPinObj->GetOwningNode()))
					if (UFunction* Target = Call->GetTargetFunction())
						Source.Metadata(FindFProperty<FProperty>(Target, GraphPinObj->PinName));
				Source.Get = [this]
				{
					FESQLRowRef Row;
					if (GraphPinObj) ReadReference(GraphPinObj->DefaultValue, Row);
					return Row;
				};
				Source.Set = [this](const FESQLRowRef& Ref)
				{
					if (!GraphPinObj || !GraphPinObj->GetSchema()) return;
					const FString Value = ExportReference(Ref);
					if (Exact(Value, GraphPinObj->DefaultValue)) return;
					const FScopedTransaction Transaction(NSLOCTEXT("ExtendedSQL", "RowPin", "Change SQL row"));
					GraphPinObj->Modify();
					GraphPinObj->GetSchema()->TrySetDefaultValue(*GraphPinObj, Value);
				};
				return SNew(SBox).MinDesiredWidth(220).Visibility(this, &SGraphPin::GetDefaultValueVisibility)
					[SNew(SRowPicker, MoveTemp(Source))];
			}
		};

		struct FPinFactory final : public FGraphPanelPinFactory
		{
			virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* Pin) const override
			{
				if (!Pin || Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Struct ||
					Pin->PinType.PinSubCategoryObject != FESQLRowRef::StaticStruct() || Pin->PinType.IsContainer()) return nullptr;
				return SNew(SRowPin, Pin);
			}
		};

		TSharedPtr<FPinFactory> Factory;
	}
}

void ESQL::RegisterProperties()
{
	using namespace Properties;
	if (Factory) return;
	auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	Module.RegisterCustomPropertyTypeLayout(FESQLRowRef::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateLambda([] { return MakeShared<FDetails>(); }));
	Module.NotifyCustomizationModuleChanged();
	Factory = MakeShared<FPinFactory>();
	FEdGraphUtilities::RegisterVisualPinFactory(Factory);
	RegisterReferences();
}

void ESQL::UnregisterProperties()
{
	using namespace Properties;
	if (!Factory) return;
	UnregisterReferences();
	FEdGraphUtilities::UnregisterVisualPinFactory(Factory);
	Factory.Reset();
	if (auto* Module = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
	{
		Module->UnregisterCustomPropertyTypeLayout(FESQLRowRef::StaticStruct()->GetFName());
		Module->NotifyCustomizationModuleChanged();
	}
	ForgetWorkbenches();
}
