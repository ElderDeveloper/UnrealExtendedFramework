// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "SESQLWorkbench.h"

#include "ESQLDesign.h"
#include "PropertyCustomizationHelpers.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> ESQL::MakeDesignTools(const FESQLWorkbench& Workbench, const FString& Table)
{
	const auto Panel = SNew(SVerticalBox);
	const auto Caption = [&Panel](const FString& Text)
	{
		Panel->AddSlot().AutoHeight().Padding(0, 7, 0, 3)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(Text))];
	};
	const auto Output = SNew(SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(true);
	Caption(TEXT("Catalog relationships"));
	Panel->AddSlot().AutoHeight()
	[
		SNew(SButton).Text(FText::FromString(TEXT("Check draft relationships")))
		.OnClicked_Lambda([Workbench, Output]
		{
			FString Report;
			const bool bValid = UESQLDesignLibrary::ValidateSQLRelationships(Workbench.GetSourceDirectory(),
				Workbench.GetWorkDirectory(), {}, Report);
			Output->SetText(FText::FromString(bValid ? Report : TEXT("Validation failed. ") + Report));
			return FReply::Handled();
		})
	];
	Caption(TEXT("Simulation for ") + Table);
	const auto Class = MakeShared<TStrongObjectPtr<UClass>>(UESQLSimulation::StaticClass());
	Panel->AddSlot().AutoHeight()
	[
		SNew(SClassPropertyEntryBox).MetaClass(UESQLSimulation::StaticClass()).AllowNone(false)
		.SelectedClass_Lambda([Class]() -> const UClass* { return Class->Get(); })
		.OnSetClass_Lambda([Class](const UClass* Chosen)
			{ if (Chosen) Class->Reset(const_cast<UClass*>(Chosen)); })
	];
	Caption(TEXT("Weight column · leave blank to draw rows uniformly"));
	const auto Weight = SNew(SEditableTextBox);
	Panel->AddSlot().AutoHeight()[Weight];
	Caption(TEXT("Trials"));
	const auto Count = SNew(SSpinBox<int32>).MinValue(1).MaxValue(100000).Value(1000);
	Panel->AddSlot().AutoHeight()[Count];
	Caption(TEXT("Seed"));
	const auto Seed = SNew(SSpinBox<int32>).Value(12345);
	Panel->AddSlot().AutoHeight()[Seed];
	const auto Compare = SNew(SCheckBox)
		[SNew(STextBlock).Text(FText::FromString(TEXT("Compare with last synchronized base")))];
	Panel->AddSlot().AutoHeight().Padding(0, 6)[Compare];
	Panel->AddSlot().AutoHeight()
	[
		SNew(SButton).Text(FText::FromString(TEXT("Run simulation")))
		.OnClicked_Lambda([Workbench, Table, Output, Weight, Count, Seed, Class, Compare]
		{
			FString Report;
			TArray<FESQLSimulationOutcome> Results;
			const bool bCompare = Compare->IsChecked();
			if (UESQLDesignLibrary::RunSQLSimulation(Workbench.GetSourceDirectory(), Workbench.GetWorkDirectory(), Table,
				Class->Get(), Weight->GetText().ToString().TrimStartAndEnd(), Count->GetValue(), Seed->GetValue(),
				bCompare, Results, Report))
			{
				Report = FString::Printf(TEXT("%d trials, seed %d\n"), Count->GetValue(), Seed->GetValue());
				Results.Sort([](const auto& A, const auto& B) { return A.DraftCount > B.DraftCount; });
				for (int32 Index = 0; Index < Results.Num(); ++Index)
				{
					if (Index == 100) { Report += TEXT("\nShowing the first 100 outcomes."); break; }
					const auto& Row = Results[Index];
					Report += FString::Printf(TEXT("\n%s   %d  (%.3f%%)"), *Row.Outcome, Row.DraftCount, Row.DraftPercent);
					if (bCompare)
						Report += FString::Printf(TEXT("   base %.3f%%   %+.3f pp"), Row.BaselinePercent,
							Row.DraftPercent - Row.BaselinePercent);
				}
			}
			Output->SetText(FText::FromString(Report));
			return FReply::Handled();
		})
	];
	Caption(TEXT("Results"));
	Panel->AddSlot().AutoHeight()[Output];
	return Panel;
}

