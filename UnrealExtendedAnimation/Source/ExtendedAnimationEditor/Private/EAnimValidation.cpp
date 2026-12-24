// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimToolkit.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EAnimProgram.h"
#include "EAnimRecords.h"
#include "Editor.h"
#include "Misc/ScopedSlowTask.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SDockTab> EAnimEditor::ValidationTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab).TabRole(ETabRole::NomadTab)[ValidationView()];
}

TSharedRef<SWidget> EAnimEditor::ValidationView()
{
	auto Results = SNew(SScrollBox);
	auto Run = [Results]()
	{
		auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		FARFilter Filter;
		for (const UClass* Class : AssetClasses())
			Filter.ClassPaths.Add(Class->GetClassPathName());
		TArray<FAssetData> Assets;
		Registry.GetAssets(Filter, Assets);
		FScopedSlowTask Progress(Assets.Num(), NSLOCTEXT("EAnim", "Wait", "Validating animation assets"));
		Progress.MakeDialog(true);
		Results->ClearChildren();
		for (const auto& Data : Assets)
		{
			if (Progress.ShouldCancel()) break;
			Progress.EnterProgressFrame(1);
			auto* Asset = Data.GetAsset();
			FString Diagnostic = TEXT("Could not load asset");
			const bool bValid = Asset && Validate(Asset, Diagnostic);
			Results->AddSlot().Padding(4)
			[
				SNew(SButton).HAlign(HAlign_Left)
				.OnClicked_Lambda([Data]()
				{
					if (auto* Object = Data.GetAsset()) GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Object);
					return FReply::Handled();
				})
				[
					SNew(STextBlock).AutoWrapText(true)
					.ColorAndOpacity(bValid ? FLinearColor(.24f,.84f,.56f) : FLinearColor(1,.48f,.26f))
					.Text(FText::FromString(Data.PackageName.ToString() + TEXT("    ") + (bValid ? TEXT("Valid") : Diagnostic)))
				]
			];
		}
		if (Assets.IsEmpty()) Results->AddSlot()[SNew(STextBlock).Text(NSLOCTEXT("EAnim","Empty","No animation assets found."))];
		return FReply::Handled();
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(6)
		[SNew(SButton).Text(NSLOCTEXT("EAnim", "Scan", "Validate project animation assets")).OnClicked_Lambda(Run)]
		+ SVerticalBox::Slot().FillHeight(1)[Results];
}
