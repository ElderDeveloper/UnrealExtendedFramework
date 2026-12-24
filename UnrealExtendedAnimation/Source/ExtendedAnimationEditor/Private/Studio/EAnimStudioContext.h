// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EAnimProgram.h"
#include "EAnimPreview.h"
#include "EAnimCapture.h"
#include "EAnimRecords.h"
#include "Widgets/Text/STextBlock.h"

class SScrollBox;

namespace EAnimStudio
{
	// All views act on the same native document, clock and PIE recording.
	struct FStudioContext : TSharedFromThis<FStudioContext>
	{
		UObject* Root = nullptr;
		UObject* Asset = nullptr;
		UEAnimMotionProgram* Program = nullptr;
		UEAnimMotionBank* Bank = nullptr;
		UEAnimRigBinding* Rig = nullptr;
		UEAnimPart* Part = nullptr;
		UEAnimQualityProfile* Quality = nullptr;
		TSharedRef<FEAnimPreview> Preview = MakeShared<FEAnimPreview>();
		TSharedPtr<FEAnimCapture> Capture;
		TSharedPtr<struct FStudioToolState> ToolState;
		TSharedPtr<struct FStudioWorkload> Workload;
		FName Screen = "graph", List = "States", Id;
		TMap<FName,FString> RecordFilters;
		TMap<FName,float> RecordScroll;
		TMap<FName,bool> InspectorSections;
		TMap<FName,float> InspectorScroll;
		float DetailsWidth = 282;
		float DefaultPreviewShare = .34f;
		TMap<FName,float> Splits;
		float TimelineHeight = 234;
		TFunction<TSharedRef<SWidget>()> MakeStage;
		TMap<FName,FName> PartSections;
		TMap<FName,FName> TakeMarkers;
		TMap<FName,FName> RoleSockets;
		// Packages this document created or changed through a link, never arbitrary references.
		TArray<TWeakObjectPtr<UPackage>> CreatedPackages;
		float ImpactStrength = 35.f;
		bool bFullTakeover = false;
		bool bSequence = true;
		int32 ClothVertex = INDEX_NONE;
		bool bVerticalConstraint = false;
		int32 Joint = 0;
		bool bValid = false;
		bool bLoop = true;
		double Rate = 1.;
		FString Status;
		// Shown after the next compile, which otherwise replaces Status.
		FString Notice;
		TFunction<void(FName)> Navigate; // screen id
		TFunction<void(UObject*)> Open; // select a real asset
		TFunction<void(FName,FName)> Select; // list, record id
		TFunction<void()> Refresh; // recompile after edit
		TFunction<void()> Rebuild; // rebuild widgets only
		TFunction<void(EAnimEditor::EChange)> Edit; // current list, selection, add/duplicate/remove/earlier/later
		TFunction<void()> Record; // pin if needed and arm PIE capture
		TFunction<void()> Play; // toggle
		TFunction<void(const FString&,TSharedRef<SWidget>)> Popup;
		TFunction<void()> ClosePopup;
		TFunction<void()> UpdateImpact;
		TFunction<void()> Reimport; // active asset
		TFunction<void()> Pick; // asset picker
		TFunction<const UObject*(const UObject*)> Baseline; // last saved or opened copy
	};

	TSharedRef<SWidget> SplitPreview(TSharedRef<FStudioContext> C,TSharedRef<SWidget> View,TSharedRef<SWidget> Panel);
	TSharedRef<SWidget> IntegerSlider(int32 Value,int32 Low,int32 High,TFunction<void(int32)> Change,
		TFunction<void()> Finish,const FString& Tip=FString());
	const FButtonStyle* ButtonStyle(int32 Variant);
	FLinearColor Ink(uint32 RGB);
	FSlateFontInfo Font(float Size = 12, bool bBold = false);
	TSharedRef<STextBlock> Label(const FString& Text, float Size = 12, uint32 RGB = 0xe2e5e9, bool bBold = false);
	TSharedRef<SWidget> Button(const FString& Text, TFunction<void()> Action, bool bPrimary = false, const FString& Tip = FString(), FName Glyph = NAME_None);
	TSharedRef<SWidget> Box(uint32 RGB, TSharedRef<SWidget> Child, FMargin Padding = FMargin(0));
	TSharedRef<SWidget> ScrollPanel(TSharedRef<SWidget> Body, float Offset = 0.f, TFunction<void(float)> Save = {}, TWeakPtr<SScrollBox>* OutScroll = nullptr);
	// The tool screens rebuild while they measure. Keep each panel where the user left it.
	TSharedRef<SWidget> ScrollPanel(TSharedRef<SWidget> Body, TSharedRef<FStudioContext> C, const TCHAR* Panel);
	const FSlateBrush* GlyphBrush(FName Name);
	TSharedRef<SWidget> Icon(FName Name, uint32 RGB = 0xa6afbd, float Size = 16);
	TSharedRef<SWidget> PanelTitle(FName Glyph, const FString& Text, TSharedPtr<SWidget> Actions = nullptr);
}
