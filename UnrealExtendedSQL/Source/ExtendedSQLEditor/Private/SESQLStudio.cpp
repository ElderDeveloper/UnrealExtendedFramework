// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "SESQLStudio.h"

#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Studio
{
	TSharedRef<SWidget> MakeTools(const FESQLWorkbench& Bench, const FString& Table, TFunction<void()> Reload)
	{
		const auto Pane = SNew(SVerticalBox);
		const auto Output = SNew(STextBlock).AutoWrapText(true);
		const auto Group = SNew(SEditableTextBox).HintText(FText::FromString(TEXT("Optional group column")));
		const auto Details = SNew(SMultiLineEditableTextBox).AutoWrapText(true).IsReadOnly(true);
		const FString Source = Bench.GetSourceDirectory(), Work = Bench.GetWorkDirectory();
		Pane->AddSlot().AutoHeight()[Group];
		Pane->AddSlot().AutoHeight().Padding(0, 3)
		[
			SNew(SButton).Text(FText::FromString(TEXT("Profile full draft and compare with base")))
			.OnClicked_Lambda([=]
			{
				TArray<FESQLColumnStats> Stats;
				FString Report, Text;
				if (UESQLStudioLibrary::ProfileSQLTable(Source, Work, Table, Group->GetText().ToString(), 10, Stats, Report, Text))
				{
					for (const auto& Field : Stats)
					{
						Text += FString::Printf(TEXT("%s   %d distinct, %d null\n"), *Field.Column, Field.Distinct, Field.Nulls);
						if (!Field.bNumeric) continue;
						Text += FString::Printf(TEXT("Range %g to %g    mean %g    median %g\nHistogram   "),
							Field.Minimum, Field.Maximum, Field.Mean, Field.Median);
						for (int32 Count : Field.Histogram) Text += FString::FromInt(Count) + TEXT("  ");
						Text += FString::Printf(TEXT("\n%d outliers   %s\n"), Field.OutlierCount, *FString::Join(Field.OutlierKeys, TEXT(", ")));
					}
				}
				Output->SetText(FText::FromString(Text));
				Details->SetText(FText::FromString(Report));
				return FReply::Handled();
			})
		];
		TArray<FESQLColumnSuggestion> Suggestions;
		FString Review, Error;
		const auto Selected = MakeShared<TArray<FString>>();
		if (!UESQLStudioLibrary::SuggestSQLColumns(Source, Work, Table, Suggestions, Review, Error))
			Pane->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Error))];
		else if (Suggestions.IsEmpty())
			Pane->AddSlot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(TEXT("No suggested types for this table.")))];
		else
		{
			for (const auto& Item : Suggestions)
			{
				const FString Column = Item.Column;
				Pane->AddSlot().AutoHeight().Padding(0, 3)
				[
					SNew(SCheckBox).OnCheckStateChanged_Lambda([Selected, Column](ECheckBoxState State)
					{
						if (State == ECheckBoxState::Checked) Selected->AddUnique(Column);
						else Selected->Remove(Column);
					})
					[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(Column + TEXT("  (") + Item.Pattern + TEXT(")  ") + Item.DescriptorJson))]
				];
			}
			Pane->AddSlot().AutoHeight()
			[
				SNew(SButton).Text(FText::FromString(TEXT("Add selected types to draft")))
				.IsEnabled_Lambda([Selected]{ return !Selected->IsEmpty(); })
				.OnClicked_Lambda([=]
				{
					FString Message;
					if (UESQLStudioLibrary::ApplySQLSuggestions(Source, Work, Table, Review, *Selected, Message)) Reload();
					else Output->SetText(FText::FromString(Message));
					return FReply::Handled();
				})
			];
		}
		Pane->AddSlot().AutoHeight().Padding(0, 4)[Output];
		Pane->AddSlot().AutoHeight()[Details];
		return Pane;
	}
}
