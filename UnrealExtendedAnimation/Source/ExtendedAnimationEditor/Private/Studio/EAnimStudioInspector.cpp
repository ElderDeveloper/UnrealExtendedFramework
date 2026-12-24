// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"
#include "Studio/EAnimStudioRecords.h"
#include "Studio/EAnimStudioMotion.h"
#include "EAnimPhysics.h"
#include "Studio/EAnimStudioPhysics.h"

#include "Studio/EAnimStudioNative.h"
#include "Studio/EAnimStudioEdit.h"
#include "Studio/EAnimStudioTools.h"
#include "EAnimToolkit.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceConstant.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "Algo/AllOf.h"
#include "UObject/Package.h"
#include "PropertyCustomizationHelpers.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "ScopedTransaction.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"

namespace EAnimStudio::InspectorPrivate
{
	using FContext = TSharedRef<FStudioContext>;
	using FWidgetRef = TSharedRef<SWidget>;
	using EChange = EAnimEditor::EChange;
	constexpr uint32 Mint = 0x53dec1, Sub = 0xa6afbd;

	template<class T> T* ById(TArray<T>& Rows, FName Id)
	{
		return Rows.FindByPredicate([Id](const auto& Row){ return Row.Id == Id; });
	}

	template<class T> const T* ById(const TArray<T>& Rows, FName Id)
	{
		return Rows.FindByPredicate([Id](const auto& Row){ return Row.Id == Id; });
	}

	static double SourceSeconds(double Seconds,double Duration,bool bLoop)
	{
		return bLoop && Duration > 0. ? FMath::Fmod(Seconds,Duration) : Seconds;
	}

	static const FEAnimPlayback* Runtime(const FEAnimPreview& Preview)
	{
		if (Preview.Pinned.IsSet()) return Preview.PinnedWorld.IsValid() ? Preview.PinnedWorld->Inspect(Preview.Pinned) : nullptr;
		return Preview.Program ? &Preview.Player : nullptr;
	}

	static FWidgetRef Readout(TFunction<FString()> Read, uint32 Color = Mint)
	{
		return SNew(STextBlock).Font(Font()).ColorAndOpacity(Ink(Color)).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			.Text_Lambda([Read = MoveTemp(Read)]{ return FText::FromString(Read()); });
	}

	static FWidgetRef Field(const FString& Name, FWidgetRef Content, bool bLast = false)
	{
		// Suppress the trailing separator in a group while keeping its
		// last control on the same 33-pixel row grid.
		return Box(bLast ? 0x1e2126 : 0x26292e, Box(0x1e2126, SNew(SBox).MinDesiredHeight(32)
			[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(.43f).VAlign(VAlign_Center)[SNew(SBox).Padding(0,0,6,0)[Label(Name,12,0xb7bfca)]]
				+ SHorizontalBox::Slot().FillWidth(.57f).VAlign(VAlign_Center)[Content]]), FMargin(0,0,0,1));
	}

	static FWidgetRef Section(FContext Context, const FString& Caption, FWidgetRef Content, bool bOpen = true, bool bInset = true)
	{
		const FName Key(*(Context->Screen.ToString() + TEXT(".") + Context->List.ToString() + TEXT(".") + Caption));
		auto Expanded = MakeShared<bool>(Context->InspectorSections.FindOrAdd(Key,bOpen));
		auto Down = Icon("down",Sub,13);
		auto Right = Icon("right",Sub,13);
		Down->SetVisibility(TAttribute<EVisibility>::CreateLambda([Expanded]{ return *Expanded ? EVisibility::Visible : EVisibility::Collapsed; }));
		Right->SetVisibility(TAttribute<EVisibility>::CreateLambda([Expanded]{ return *Expanded ? EVisibility::Collapsed : EVisibility::Visible; }));
		auto Toggle = SNew(SButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(12,0)).HAlign(HAlign_Fill).VAlign(VAlign_Center)
			.OnClicked_Lambda([Context,Key,Expanded]
			{
				*Expanded = !*Expanded;
				Context->InspectorSections.Add(Key,*Expanded);
				return FReply::Handled();
			})
			[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,2,0)[Down]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,2,0)[Right]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(Caption,12,0xe2e5e9,true)]];
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBorder).Padding(0,1).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor_Lambda([Expanded]{ return Ink(*Expanded ? 0x171a1e : 0x1e2126); })
				[SNew(SBorder).Padding(0).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
					.BorderBackgroundColor_Lambda([Expanded]{ return Ink(*Expanded ? 0x292d34 : 0x1e2126); })
					[SNew(SBox).HeightOverride(30.8f)[Toggle]]]]
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).Padding(bInset ? FMargin(13,5,13,9) : FMargin(0))
				.Visibility_Lambda([Expanded]{ return *Expanded ? EVisibility::Visible : EVisibility::Collapsed; })[Content]];
	}

	static FWidgetRef Badge(const FString& Text,uint32 Color=Sub)
	{
		static const FSlateRoundedBoxBrush Pill(Ink(0x272a2e),4.f);
		return SNew(SBorder).BorderImage(&Pill).Padding(6,2)[Label(Text,11,Color)];
	}

	static FWidgetRef Jump(const FString& Text, FName Glyph, TFunction<void()> Action, const FString& Hint = FString(), bool bAccent = false, const FString& Tooltip = FString())
	{
		return SNew(SBox).MinDesiredHeight(32)
			[SNew(SButton).ButtonStyle(ButtonStyle(0)).ToolTipText(FText::FromString(Tooltip)).ContentPadding(FMargin(8,2)).HAlign(HAlign_Fill).VAlign(VAlign_Center)
				.OnClicked_Lambda([Action = MoveTemp(Action)]{ Action(); return FReply::Handled(); })
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon(Glyph,bAccent ? Mint : Sub)]
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(Text,12,bAccent ? Mint : 0xe2e5e9,!Hint.IsEmpty())]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Hint.IsEmpty() ? Icon("right",Sub,12) : Badge(Hint)]]];
	}

	static FWidgetRef Choose(FName Current, TArray<FName> Options, TFunction<void(FName)> Select,
		bool bNone = false, const FString& Prompt = FString(), FName PromptIcon = NAME_None)
	{
		if (bNone) Options.Insert(NAME_None,0);
		FWidgetRef Caption = Label(Prompt.IsEmpty() ? Current.ToString() : Prompt,12,Prompt.IsEmpty() ? 0xe2e5e9 : Mint);
		if (!PromptIcon.IsNone())
			Caption = SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon(PromptIcon,Mint)]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Caption];
		auto Combo = SNew(SComboButton).ButtonStyle(ButtonStyle(0)).ContentPadding(Prompt.IsEmpty() ? FMargin(10,1,4,1) : FMargin(7,2))
			.ForegroundColor(Ink(0xe2e5e9))
			.HasDownArrow(Prompt.IsEmpty())
			.OnGetMenuContent_Lambda([Options = MoveTemp(Options), Select = MoveTemp(Select)]
			{
				FMenuBuilder Menu(true,nullptr);
				for (FName Option : Options)
					Menu.AddMenuEntry(FText::FromName(Option),FText::GetEmpty(),FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([Select,Option]{ Select(Option); })));
				return Menu.MakeWidget();
			})
			.ButtonContent()[Caption];
		if (!Prompt.IsEmpty()) return SNew(SBox).HeightOverride(32)[Combo];
		static const FSlateRoundedBoxBrush Input(Ink(0x15171b), 4.f, Ink(0x40464f), 1.f);
		return SNew(SBox).HeightOverride(28)[SNew(SBorder).BorderImage(&Input).Padding(1)[Combo]];
	}

	static void NavigateList(FContext Context, FName List, FName Key)
	{
		FName Screen = Context->Screen;
		if (Context->Asset == Context->Program)
		{
			if (List == "Inputs" || List == "Groups" || List == "States") Screen = "graph";
			else if (List == "Rules" && Screen == "graph") Screen = "graph";
			else
			{
				for (FName Candidate : Screens())
				{
					if (Candidate == "rig" || Candidate == "net" || Candidate == "replay") continue;
					if (ScreenList(Context->Asset, Candidate) == List) { Screen = Candidate; break; }
				}
			}
		}
		else if (Context->Asset == Context->Bank) Screen = List == "Parts" ? "parts" : "bank";
		if (Screen != Context->Screen) Context->Navigate(Screen);
		Context->Select(List, Key);
	}

	static FWidgetRef Selector(FContext Context)
	{
		auto Fields = SNew(SVerticalBox);
		const auto Lists = EAnimEditor::Lists(Context->Asset);
		if (!Lists.IsEmpty())
			Fields->AddSlot().AutoHeight()[Field(TEXT("List"),Choose(Context->List,Lists,[Context](FName Name){ NavigateList(Context, Name, NAME_None); }))];
		if (!Context->List.IsNone())
		{
			const auto Records = EAnimEditor::Ids(Context->Asset,Context->List);
			if (Records.Num())
				Fields->AddSlot().AutoHeight()[Field(TEXT("Selection"),Choose(Context->Id,Records,
					[Context,List=Context->List](FName Name){ Context->Select(List,Name); }))];
			if (IsImported(Context->Asset,Context->List)) return Fields;
			const auto Rows = RowOrder(Context->Asset,Context->List);
			const int32 Index = Rows.IndexOfByKey(Context->Id);
			const auto Up = Button(TEXT(""),[Context]{ Context->Edit(EChange::Earlier); },false,TEXT("Move earlier"),"up");
			const auto Down = Button(TEXT(""),[Context]{ Context->Edit(EChange::Later); },false,TEXT("Move later"),"down");
			Up->SetEnabled(Index > 0);
			Down->SetEnabled(Index != INDEX_NONE && Index+1 < Rows.Num());
			Fields->AddSlot().AutoHeight()[SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(3,3))
				+ SWrapBox::Slot()[Button(TEXT("Add"),[Context]{ Context->Edit(EChange::Add); },false,FString(),"plus")]
				+ SWrapBox::Slot()[Up]
				+ SWrapBox::Slot()[Down]];
		}
		return Fields;
	}

	// Use the document's stable ID to resolve an edit at commit time. No widget stores an array element pointer.
	template<class T, class F>
	static void Commit(FContext Context, TArray<T> UEAnimMotionProgram::* Rows, FName Id, const TCHAR* Caption, F Apply)
	{
		auto* Program = Context->Program;
		if (!IsValid(Program)) return;
		auto* Item = ById(Program->*Rows,Id);
		if (!Item) return;
		{
			const FScopedTransaction Tx(FText::FromString(Caption));
			Program->Modify();
			Apply(*Item);
			Program->PostEditChange();
		}
		Context->Refresh();
	}

	static FWidgetRef Heading(FName Glyph, const FString& Caption, const FString& Description)
	{
		static const FSlateRoundedBoxBrush Tile(Ink(0x28413f), 6.f);
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)
				[SNew(SBox).WidthOverride(31).HeightOverride(31)
					[SNew(SBorder).BorderImage(&Tile).Padding(0).HAlign(HAlign_Center).VAlign(VAlign_Center)[Icon(Glyph,Mint,18)]]]
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
				[SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[Label(Caption,15,0xf0f2f6,true)]
					+ SVerticalBox::Slot().AutoHeight().Padding(0,3,0,0)[Label(Description,11,Sub)]];
	}

	static const FCheckBoxStyle* CheckStyle()
	{
		static const FCheckBoxStyle Style = []
		{
			FCheckBoxStyle S;
			FSlateBrush On = *GlyphBrush("check-on");
			FSlateBrush Off = *GlyphBrush("check-off");
			On.SetImageSize(FVector2f(14));
			Off.SetImageSize(FVector2f(14));
			FSlateBrush HoverOff = Off;
			HoverOff.TintColor = Ink(Mint);
			FSlateBrush HoverOn = On;
			HoverOn.TintColor = FLinearColor(1.15f,1.15f,1.15f);
			const FSlateColor White(FLinearColor::White);
			S.SetForegroundColor(White).SetCheckedForegroundColor(White).SetBorderBackgroundColor(White)
				.SetHoveredForegroundColor(White).SetPressedForegroundColor(White)
				.SetCheckedHoveredForegroundColor(White).SetCheckedPressedForegroundColor(White)
				.SetCheckedImage(On).SetCheckedHoveredImage(HoverOn).SetCheckedPressedImage(On)
				.SetUncheckedImage(Off).SetUncheckedHoveredImage(HoverOff).SetUncheckedPressedImage(On)
				.SetPadding(FMargin(0));
			return S;
		}();
		return &Style;
	}

	static const FSpinBoxStyle* NumberStyle()
	{
		static const FSpinBoxStyle Style = []
		{
			auto S = FCoreStyle::Get().GetWidgetStyle<FSpinBoxStyle>("SpinBox");
			const FSlateRoundedBoxBrush Idle(Ink(0x15171b),4.f,Ink(0x40464f),1.f);
			const FSlateRoundedBoxBrush Focus(Ink(0x15171b),4.f,Ink(Mint),1.f);
			const FSlateRoundedBoxBrush Clear(FLinearColor::Transparent,0.f);
			S.SetBackgroundBrush(Idle).SetHoveredBackgroundBrush(Idle).SetActiveBackgroundBrush(Focus)
				.SetInactiveFillBrush(Clear).SetHoveredFillBrush(Clear).SetActiveFillBrush(Clear)
				.SetTextPadding(FMargin(7,3)).SetForegroundColor(Ink(0xe2e5e9));
			return S;
		}();
		return &Style;
	}

	static const FSliderStyle* RangeStyle()
	{
		static const FSliderStyle Style = []
		{
			auto S = FCoreStyle::Get().GetWidgetStyle<FSliderStyle>("Slider");
			const FSlateRoundedBoxBrush Bar(FLinearColor::Transparent,3.f);
			const FSlateRoundedBoxBrush Thumb(FLinearColor::White,7.5f,FVector2f(15.f));
			S.SetNormalThumbImage(Thumb).SetHoveredThumbImage(Thumb).SetNormalBarImage(Bar).SetHoveredBarImage(Bar).SetBarThickness(5.f);
			return S;
		}();
		return &Style;
	}

	static FWidgetRef WeightTrack(FWidgetRef Slider,TSharedRef<float> Value)
	{
		static const FSlateRoundedBoxBrush Track(Ink(0x3b3b3b),4.f,Ink(0x989897),1.f);
		static const FSlateRoundedBoxBrush Fill(Ink(Mint),4.f);
		return SNew(SOverlay)
			+ SOverlay::Slot().Padding(1,0).VAlign(VAlign_Center)
				[SNew(SBox).HeightOverride(8)
					[SNew(SBorder).BorderImage(&Track).Padding(1)
						[SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Value]{ return FMath::Clamp(*Value,0.f,1.f); }))
								[SNew(SBorder).BorderImage(&Fill).Padding(0)]
							+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([Value]{ return FMath::Clamp(1.f-*Value,0.f,1.f); }))
								[SNew(SSpacer)]]]]
			+ SOverlay::Slot()[Slider];
	}

	static FWidgetRef WeightControl(FWidgetRef Slider,TSharedRef<float> Value)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[WeightTrack(Slider,Value)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)
				[SNew(SBox).WidthOverride(32).HAlign(HAlign_Right)
					[SNew(STextBlock).Font(EAnimStudio::Motion::NumberFont(11,false)).ColorAndOpacity(Ink(Mint))
						.Text_Lambda([Value]{ return FText::FromString(FString::Printf(TEXT("%.0f%%"),100.f * *Value)); })]];
	}

	static FWidgetRef Motion(FContext Context, const FEAnimState& State, FWidgetRef Rename)
	{
		TArray<FName> Takes;
		if (Context->Bank) Takes = EAnimEditor::Ids(Context->Bank,"Takes");
		auto Clip = Choose(State.Clip,Takes,[Context,Id=State.Id](FName Key)
		{
			Commit(Context,&UEAnimMotionProgram::States,Id,TEXT("Set source take"),[Key](auto& Item){ Item.Clip = Key; });
		});
		auto Rate = SNew(SSpinBox<float>).Style(NumberStyle()).MinFractionalDigits(0).MinValue(0.f).MaxValue(1000.f).MaxSliderValue(3.f).Delta(.05f).Value(State.Rate).Font(Font())
			.OnValueCommitted_Lambda([Context,Id=State.Id,Old=State.Rate](float Value,ETextCommit::Type)
			{
				if (Value != Old) Commit(Context,&UEAnimMotionProgram::States,Id,TEXT("Set play rate"),[Value](auto& Item){ Item.Rate = Value; });
			});
		auto Loop = SNew(SCheckBox).Style(CheckStyle()).IsChecked(State.bLoop ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
			.OnCheckStateChanged_Lambda([Context,Id=State.Id](ECheckBoxState Check)
			{
				Commit(Context,&UEAnimMotionProgram::States,Id,TEXT("Change looping"),[Check](auto& Item){ Item.bLoop = Check == ECheckBoxState::Checked; });
			});
		auto Hold = SNew(SSpinBox<double>).Style(NumberStyle()).MinFractionalDigits(0).MinValue(0.).MaxSliderValue(2000.).Delta(1.).Value(State.HoldSeconds * 1000.).Font(Font())
			.ToolTipText(FText::FromString(TEXT("Keep this state for at least this long, in world time. Only a force stop can leave it earlier.")))
			.OnValueCommitted_Lambda([Context,Id=State.Id,Old=State.HoldSeconds](double Value,ETextCommit::Type)
			{
				if (!FMath::IsNearlyEqual(Value,Old * 1000.))
					Commit(Context,&UEAnimMotionProgram::States,Id,TEXT("Set minimum hold"),[Value](auto& Item){ Item.HoldSeconds = Value / 1000.; });
			});
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Name"),Rename)]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Source clip"),Clip)]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Play rate"),SNew(SBox).HeightOverride(27)[Rate])]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Loop"),Loop)]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Min hold · ms"),SNew(SBox).HeightOverride(27)[Hold],true)];
	}

	static FWidgetRef Blending(FContext Context, const FEAnimState& State)
	{
		auto Fields = SNew(SVerticalBox);
		auto* Program = Context->Program;
		auto* Layer = ById(Program->Layers,State.Layer);
		auto LayerPicker = Choose(State.Layer,EAnimEditor::Ids(Program,"Layers"),[Context,Id=State.Id](FName Key)
		{
			Commit(Context,&UEAnimMotionProgram::States,Id,TEXT("Assign animation layer"),[Key](auto& Item){ Item.Layer = Key; });
		},true);
		if (Layer)
		{
			auto Mask = Choose(Layer->Mask,EAnimEditor::Ids(Program,"Masks"),[Context,Id=Layer->Id](FName Key)
			{
				Commit(Context,&UEAnimMotionProgram::Layers,Id,TEXT("Change layer mask"),[Key](auto& Item){ Item.Mask = Key; });
			},true);
			Fields->AddSlot().AutoHeight()[Field(TEXT("Joint mask"),Mask)];
			auto Weight = MakeShared<float>(Layer->Weight);
			auto Finish = [Context,Id=Layer->Id,Weight]
			{
				auto* Existing = Context->Program ? ById(Context->Program->Layers,Id) : nullptr;
				if (Existing && !FMath::IsNearlyEqual(Existing->Weight,*Weight))
					Commit(Context,&UEAnimMotionProgram::Layers,Id,TEXT("Set layer weight"),[Weight](auto& Item){ Item.Weight = *Weight; });
			};
			auto Captured = MakeShared<bool>(false);
			auto Slider = SNew(SSlider).IndentHandle(false).Style(RangeStyle()).Value(Layer->Weight).SliderBarColor(Ink(Mint)).SliderHandleColor(Ink(Mint))
				.OnMouseCaptureBegin_Lambda([Captured]{ *Captured = true; })
				.OnControllerCaptureBegin_Lambda([Captured]{ *Captured = true; })
				.OnControllerCaptureEnd_Lambda([Captured,Finish]{ *Captured = false; Finish(); })
				.OnMouseCaptureEnd_Lambda([Captured,Finish]{ *Captured = false; Finish(); })
				.OnValueChanged_Lambda([Weight,Captured,Finish](float Value){ *Weight = Value; if (!*Captured) Finish(); });
			Fields->AddSlot().AutoHeight()[Field(TEXT("Weight"),WeightControl(Slider,Weight))];
		}
		if (!Layer)
		{
			Fields->AddSlot().AutoHeight()[Field(TEXT("Joint mask"),Label(TEXT("None"),12,Sub))];
			Fields->AddSlot().AutoHeight()[Field(TEXT("Weight"),Label(TEXT("Base pose"),12,Sub))];
		}
		Fields->AddSlot().AutoHeight()[Field(TEXT("Layer"),LayerPicker)];
		Fields->AddSlot().AutoHeight()[Jump(TEXT("Edit joint mask"),"mask",[Context,Key=Layer ? Layer->Mask : NAME_None]
		{
			Context->Navigate("mask");
			if (!Key.IsNone()) Context->Select("Masks",Key);
		})];
		Fields->AddSlot().AutoHeight()[Jump(TEXT("Edit source take"),"bank",[Context,Key=State.Clip]
		{
			Context->Navigate("bank");
			Context->Select("Takes",Key);
		})];
		return Fields;
	}

	static FWidgetRef Outgoing(FContext Context, FName Id)
	{
		auto Fields = SNew(SVerticalBox);
		for (const auto& Rule : Context->Program->Rules)
		{
			if (Rule.From != Id) continue;
			Fields->AddSlot().AutoHeight()[Jump(Rule.To.ToString(),"arrow",[Context,Key=Rule.Id]
			{
				Context->Select("Rules",Key);
			}, Rule.Trigger.ToString())];
		}
		TArray<FName> Targets;
		if (const auto* Source = ById(Context->Program->States,Id))
			for (const auto& State : Context->Program->States)
				if (State.Group == Source->Group) Targets.Add(State.Id);
		Fields->AddSlot().AutoHeight()[Choose(NAME_None,MoveTemp(Targets),[Context,Id](FName Target)
		{
			if (!Context->Program || Context->Asset != Context->Program || Context->Id != Id) return;
			const auto* From = ById(Context->Program->States,Id);
			const auto* To = ById(Context->Program->States,Target);
			if (!From || !To || From->Group != To->Group) return;
			EAnimStudio::Motion::OpenTransitionDialog(Context,NAME_None,Id,Target);
		},false,TEXT("Add transition"),"plus")];
		return Fields;
	}

	static FWidgetRef Inputs(FContext Context,FName FirstInput=NAME_None,FName FirstTrigger=NAME_None);

	static FWidgetRef RuleLinks(FContext Context, const FEAnimRule& Rule)
	{
		auto Fields = SNew(SVerticalBox);
		const auto LocalTime = [Context,Key=Rule.Id,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Context->Program)]() -> TOptional<double>
		{
			if (!Owner.IsValid() || Context->Program != Owner.Get() || Context->List != "Rules" || Context->Id != Key) return {};
			const auto* Current = ById(Owner->Rules,Key);
			return Current ? EAnimStudio::Motion::TriggerTime(*Context,*Current) : TOptional<double>();
		};
		auto AddTrigger = Jump(TEXT("Add trigger at playhead"),"plus",[Context,Key=Rule.Id,LocalTime]
		{
			const auto At = LocalTime();
			if (!At.IsSet()) return;
			const auto Added = EAnimEditor::TriggerAt(*Context->Program,Key,At.GetValue());
			if (!Added.IsNone()) { Context->Navigate("time"); Context->Select("Cues",Added); Context->Refresh(); }
		},FString(),true,TEXT("Add a cue at the active source state's local time. Requires a running source track in the local preview."));
		AddTrigger->SetEnabled(TAttribute<bool>::CreateLambda([LocalTime]{ return LocalTime().IsSet(); }));
		Fields->AddSlot().AutoHeight()[AddTrigger];
		Fields->AddSlot().AutoHeight()[Inputs(Context,Rule.Guard,Rule.Trigger)];
		for (bool bFrom : {true,false})
		{
			const FName Key = bFrom ? Rule.From : Rule.To;
			Fields->AddSlot().AutoHeight()[Jump(Key.ToString(),"graph",[Context,Key]
			{
				NavigateList(Context,"States",Key);
			},bFrom ? TEXT("From") : TEXT("To"))];
		}
		if (!Rule.Guard.IsNone())
		{
			Fields->AddSlot().AutoHeight()[Jump(Rule.Guard.ToString(),"settings",[Context,Key=Rule.Guard]
			{
				NavigateList(Context,"Inputs",Key);
			},TEXT("Guard"))];
		}
		return Fields;
	}

	static FWidgetRef Evaluation(FContext Context)
	{
		auto P = Context->Preview;
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("State"),Readout([P]
			{
				auto* Live = Runtime(*P);
				return Live ? Live->CurrentState().ToString() : FString(TEXT("—"));
			}))]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Source · ms"),Readout([P]
			{
				auto* Live = Runtime(*P);
				return Live ? FString::Printf(TEXT("%.1f"),1000. * Live->Time()) : FString(TEXT("—"));
			}))]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Sample row"),Readout([P]() -> FString
			{
				const auto* Live = Runtime(*P);
				const auto* Active = Live ? Live->State(Live->CurrentState()) : nullptr;
				const auto* Program = Live ? Live->GetProgram() : nullptr;
				const auto* Take = Active && Program && Program->Bank ? Program->Bank->FindTake(Active->Clip) : nullptr;
				int32 A = 0, B = 0;
				float Alpha = 0;
				if (!Take || !Take->Keys(Live->Time(),A,B,Alpha)) return TEXT("—");
				return FString::Printf(TEXT("%d → %d · %.2f"),A,B,Alpha);
			}))]
			+ SVerticalBox::Slot().AutoHeight()[Jump(TEXT("Inspect trace"),"replay",[Context]{ Context->Navigate("replay"); })];
	}

	static FWidgetRef Inputs(FContext Context,FName FirstInput,FName FirstTrigger)
	{
		auto P = Context->Preview;
		auto Fields = SNew(SVerticalBox);
		auto AddInput = [&](const FEAnimInput& Input)
		{
			auto Get = [P,Key=Input.Id,Default=Input.DefaultValue]
			{
				const auto* Live = Runtime(*P);
				return Live ? Live->Inputs.FindRef(Key,Default) : Default;
			};
			if (Input.Type == EEAnimInputType::Boolean)
			{
				Fields->AddSlot().AutoHeight()[Field(Input.Id.ToString(),SNew(SCheckBox).Style(CheckStyle())
					.IsChecked_Lambda([Get]{ return Get() > 0 ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([P,Key=Input.Id](ECheckBoxState State){ P->Issue(Key,State == ECheckBoxState::Checked ? 1.f : 0.f); }))];
			}
			else
			{
				const bool bInteger = Input.Type == EEAnimInputType::Integer;
				Fields->AddSlot().AutoHeight()[Field(Input.Id.ToString(),SNew(SSpinBox<float>).Style(NumberStyle()).Value_Lambda(Get)
					.Delta(bInteger ? 1.f : .01f).MaxFractionalDigits(bInteger ? 0 : 4).Font(Font())
					.OnValueCommitted_Lambda([P,Get,Key=Input.Id,bInteger](float Value,ETextCommit::Type)
					{
						if (bInteger) Value = FMath::RoundToFloat(Value);
						if (Get() != Value) P->Issue(Key,Value);
					}))];
			}
		};
		if (!FirstInput.IsNone())
			if (const auto* Guard = ById(Context->Program->Inputs,FirstInput)) AddInput(*Guard);
		auto Events = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4));
		TSet<FName> Shown;
		if (!FirstTrigger.IsNone())
		{
			Shown.Add(FirstTrigger);
			Events->AddSlot()[Button(FirstTrigger.ToString(),[P,FirstTrigger]{ P->Issue(FirstTrigger); },true,TEXT("Request transition at the playhead"),"bolt")];
		}
		for (const auto& Rule : Context->Program->Rules)
		{
			if (Rule.Trigger.IsNone() || Shown.Contains(Rule.Trigger)) continue;
			Shown.Add(Rule.Trigger);
			Events->AddSlot()[Button(Rule.Trigger.ToString(),[P,Trigger=Rule.Trigger]{ P->Issue(Trigger); },false,TEXT("Request transition at the playhead"),"bolt")];
		}
		Events->AddSlot()[Button(TEXT("Reset"),[P]{ P->ResetCommands(); },false,TEXT("Clear preview commands"),"undo")];
		Fields->AddSlot().AutoHeight().Padding(0,5)[Events];
		Fields->AddSlot().AutoHeight()[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink(Sub)).AutoWrapText(true)
			.Text_Lambda([P]
			{
				const auto* Live = Runtime(*P);
				return FText::FromString(Live ? Live->Explanation : FString());
			})];
		for (const auto& Input : Context->Program->Inputs)
			if (Input.Id != FirstInput) AddInput(Input);
		Fields->SetEnabled(TAttribute<bool>::CreateLambda([Context]{ return Context->bValid && !Context->Preview->Pinned.IsSet(); }));
		return Fields;
	}
	// Common native controls write through the selected asset. Only the stable ID and weak owner
	// survive a Slate event. Reallocation, undo and selection changes cannot leave stale row pointers.
	template<class Row>
	struct TRecordEdit
	{
		FContext Context;
		TWeakObjectPtr<UObject> Owner;
		FName List, Id;
		TFunction<Row*(UObject*)> Lookup;

		template<class Asset>
		TRecordEdit(FContext C,TArray<Row> Asset::* Rows)
			: Context(C), Owner(C->Asset), List(C->List), Id(C->Id), Lookup([Rows,Key=C->Id](UObject* Object) -> Row*
			{
				auto* Typed = Cast<Asset>(Object);
				return Typed ? ById(Typed->*Rows,Key) : nullptr;
			}) {}

		void Write(const FString& Property, TFunction<void(Row&)> Apply) const
		{
			auto* Object = Owner.Get();
			if (!Object || Context->Asset != Object || Context->List != List || Context->Id != Id) return;
			auto* Item = Lookup(Object);
			if (!Item) return;
			{
				const FScopedTransaction Tx(FText::FromString(TEXT("Edit ") + Property));
				Object->Modify();
				Apply(*Item);
				Object->PostEditChange();
			}
			Context->Refresh();
		}

		template<class T>
		TFunction<void(T)> Set(const FString& Property,T Row::* Member) const
		{
			return [Edit=*this,Property,Member](T Value)
			{
				const auto* Current = Edit.Owner.IsValid() ? Edit.Lookup(Edit.Owner.Get()) : nullptr;
				if (!Current || Current->*Member == Value) return;
				Edit.Write(Property,[Member,Value](Row& Item){ Item.*Member = Value; });
			};
		}
	};

	static FWidgetRef InputFrame(FWidgetRef Child)
	{
		return SNew(SBox).HeightOverride(27)[Child];
	}

	static FWidgetRef Numeric(double Current,TFunction<void(double)> Set,double Min,double Max,bool bInteger = false)
	{
		return SNew(SBox).HeightOverride(27)[SNew(SSpinBox<double>).Style(NumberStyle()).Value(Current).MinValue(Min).MaxValue(Max)
			.MaxFractionalDigits(bInteger ? 0 : 4).MinFractionalDigits(0).Delta(bInteger ? 1. : .01)
			.Font(Font()).OnValueCommitted_Lambda([Set=MoveTemp(Set),Current,bInteger](double Value,ETextCommit::Type Reason)
			{
				if (Reason == ETextCommit::OnCleared) return;
				if (bInteger) Value = FMath::RoundToDouble(Value);
				// The box shows four decimals and commits that text on blur. Leaving it untouched is no edit.
				if (FMath::IsFinite(Value) && !FMath::IsNearlyEqual(Value,Current,5.1e-5)) Set(Value);
			})];
	}

	static FWidgetRef WorldTime(FContext Context)
	{
		auto P = Context->Preview;
		return SNew(SBox).HeightOverride(28)
			[SNew(SSpinBox<double>).Style(NumberStyle()).Font(Font()).MinValue(0.).MaxValue(P->Span*1000.)
				.IsEnabled_Lambda([P]{ return !P->Pinned.IsSet(); })
				.Delta(1.).MaxFractionalDigits(2).MinFractionalDigits(0)
				.Value_Lambda([P]{ return P->Seconds*1000.; })
				.OnValueCommitted_Lambda([P](double Ms,ETextCommit::Type Reason)
				{
					if (Reason != ETextCommit::OnCleared && FMath::IsFinite(Ms)) P->Scrub(Ms/1000.);
				})];
	}

	static FWidgetRef Fraction(float Current,TFunction<void(float)> Set,TFunction<float()> LiveValue = {})
	{
		auto Value = MakeShared<float>(Current);
		auto Drag = MakeShared<bool>(false);
		auto Finish = [Set=MoveTemp(Set),Value,Current,LiveValue]
		{
			if (!FMath::IsNearlyEqual(*Value,LiveValue ? LiveValue() : Current)) Set(*Value);
		};
		auto Slider = SNew(SSlider).IndentHandle(false).Style(RangeStyle()).SliderBarColor(Ink(Mint)).SliderHandleColor(Ink(Mint))
			.Value_Lambda([Value,Drag,LiveValue]
			{
				if (!*Drag && LiveValue) *Value = FMath::Clamp(LiveValue(),0.f,1.f);
				return *Value;
			})
			.OnMouseCaptureBegin_Lambda([Drag]{ *Drag = true; })
			.OnControllerCaptureBegin_Lambda([Drag]{ *Drag = true; })
			.OnControllerCaptureEnd_Lambda([Drag,Finish]{ *Drag = false; Finish(); })
			.OnMouseCaptureEnd_Lambda([Drag,Finish]{ *Drag = false; Finish(); })
			.OnValueChanged_Lambda([Drag,Finish,Value](float W){ *Value = W; if (!*Drag) Finish(); });
		return WeightControl(Slider,Value);
	}

	struct FFields
	{
		FContext Context;
		TSharedRef<SVerticalBox> Parent;
		TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
		FFields(FContext C,TSharedRef<SVerticalBox> Body) : Context(C), Parent(Body) {}
		void Begin(const FString& Caption,bool bOpen = true)
		{
			Column = SNew(SVerticalBox);
			Parent->AddSlot().AutoHeight()[Section(Context,Caption,Column,bOpen)];
		}
		void Add(FWidgetRef W){ Column->AddSlot().AutoHeight()[W]; }
		void Show(const FString& Property,const FString& Text,uint32 Color = 0xe2e5e9,bool bLast = false)
		{
			Add(Field(Property,Label(Text,12,Color),bLast));
		}
		void Note(const FString& Text)
		{
			Column->AddSlot().AutoHeight().Padding(0,8,0,5)[SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Ink(0xacb6c5))
				.AutoWrapText(true).LineHeightPercentage(1.165f).Text(FText::FromString(Text))];
		}
		void Link(const FString& Caption,FName Screen,FName List = NAME_None,FName Id = NAME_None)
		{
			Parent->AddSlot().AutoHeight().Padding(2,0)[Jump(Caption,Screen,[C=Context,Screen,List,Id]
			{
				C->Navigate(Screen);
				if (!List.IsNone()) C->Select(List,Id);
			})];
		}
		void Go(const FString& Caption,FName Screen,FName List = NAME_None,FName Id = NAME_None)
		{
			Add(Jump(Caption,Screen,[C=Context,Screen,List,Id]
			{
				C->Navigate(Screen);
				if (!List.IsNone()) C->Select(List,Id);
			}));
		}
	};

	template<class Row>
	struct TFields : FFields
	{
		const Row& Data;
		TRecordEdit<Row> Edit;
		template<class Asset>
		TFields(FContext C,TSharedRef<SVerticalBox> Body,TArray<Row> Asset::* Rows,const Row& Current)
			: FFields(C,Body), Data(Current), Edit(C,Rows) {}

		void Name(const FString& Title,FName Row::* Member,FName Source=NAME_None,bool bOptional=true)
		{
			auto Set = Edit.Set(Title,Member);
			if (!Source.IsNone())
			{
				UObject* Choices = Context->Program;
				if (Source == "Joints" || Source == "Sockets") Choices = Context->Rig;
				if (Source == "Takes") Choices = Context->Bank;
				TArray<FName> Names = Choices ? EAnimEditor::Ids(Choices,Source) : TArray<FName>();
				Add(Field(Title,Choose(Data.*Member,Names,Set,bOptional)));
				return;
			}
			const FName Old = Data.*Member;
			Add(Field(Title,InputFrame(SNew(SEditableTextBox).Style(StudioTools::EntryStyle()).Padding(FMargin(7,3)).Font(Font()).ForegroundColor(Ink(0xe2e5e9))
				.Text(FText::FromString(Old.IsNone() ? FString() : Old.ToString()))
				.OnTextCommitted_Lambda([Old,Set](const FText& Text,ETextCommit::Type Reason)
				{
					FString Typed = Text.ToString().TrimStartAndEnd();
					if (Reason == ETextCommit::OnCleared || Typed.Len() >= NAME_SIZE) return;
					const FName NewName(*Typed);
					if (NewName != Old) Set(NewName);
				}))));
		}

		template<class T>
		void Enum(const FString& Title,T Row::* Member)
		{
			auto Set = Edit.Set(Title,Member);
			const UEnum* Type = StaticEnum<T>();
			TArray<FName> Options;
			for (int32 I=0; I<Type->NumEnums()-1; ++I) Options.Add(FName(*Type->GetNameStringByIndex(I)));
			Add(Field(Title,Choose(FName(*Type->GetNameStringByValue(int64(Data.*Member))),Options,[Set,Type](FName Choice)
			{
				for (int32 I=0; I<Type->NumEnums()-1; ++I)
					if (FName(*Type->GetNameStringByIndex(I)) == Choice) { Set(T(Type->GetValueByIndex(I))); break; }
			})));
		}

		void Check(const FString& Title,bool Row::* Member,bool bNegate=false)
		{
			auto Set = Edit.Set(Title,Member);
			Add(Field(Title,SNew(SCheckBox).Style(CheckStyle()).IsChecked((Data.*Member) != bNegate ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
				.OnCheckStateChanged_Lambda([Set,bNegate](ECheckBoxState State){ Set((State == ECheckBoxState::Checked) != bNegate); })));
		}

		template<class T>
		void Number(const FString& Title,T Row::* Member,double Min=-1.e9,double Max=1.e9,double Scale=1.)
		{
			auto Set = Edit.Set(Title,Member);
			Add(Field(Title,Numeric(double(Data.*Member)*Scale,[Set,Scale](double V){ Set(T(V/Scale)); },Min,Max,std::is_integral_v<T>)));
		}
		void Time(const FString& Title,double Row::* Member){ Number(Title,Member,0.,1.e9,1000.); }
		void Weight(const FString& Title,float Row::* Member){ Add(Field(Title,Fraction(Data.*Member,Edit.Set(Title,Member)))); }
		void Axis(const FString& Title,FVector Row::* Member,int32 AxisIndex)
		{
			Add(Field(Title,Numeric((Data.*Member)[AxisIndex],[Change=Edit,Title,Member,AxisIndex](double New)
			{
				Change.Write(Title,[Member,AxisIndex,New](Row& Item){ (Item.*Member)[AxisIndex]=New; });
			},-1.e8,1.e8)));
		}
	};

	static FWidgetRef AssetPicker(UClass* Class,const FString& Path,TFunction<void(const FAssetData&)> Set)
	{
		return SNew(SObjectPropertyEntryBox).AllowedClass(Class).DisplayThumbnail(false)
			.DisplayBrowse(false).DisplayUseSelected(false).ObjectPath(Path)
			.OnObjectChanged_Lambda([Set=MoveTemp(Set)](const FAssetData& Asset){ Set(Asset); });
	}

	static void RigFields(FContext C,TSharedRef<SVerticalBox> Body)
	{
		auto* Rig = C->Rig;
		if (!Rig) return;
		int32 Bone = INDEX_NONE;
		if (C->List == "Roles")
		{
			if (auto* Role = ById(Rig->Roles,C->Id))
			{
				TFields<FEAnimRole> Fields(C,Body,&UEAnimRigBinding::Roles,*Role);
				Fields.Begin(TEXT("Joint binding"));
				Fields.Name(TEXT("Source joint"),&FEAnimRole::Joint,"Joints");
				Fields.Check(TEXT("Required"),&FEAnimRole::bRequired);
				Fields.Add(SNew(SBox).MinDesiredHeight(33)[Jump(TEXT("Unbound test"),"valid",[C,Key=Role->Id]
				{
					if (!C->Rig || C->Id != Key) return;
					auto* Trial = DuplicateObject<UEAnimRigBinding>(C->Rig,GetTransientPackage());
					auto* Binding = ById(Trial->Roles,Key);
					if (!Binding) return;
					Binding->Joint = NAME_None;
					FString Error;
					C->Status = Trial->Validate(Error) ? Key.ToString() + TEXT(" can be omitted.") : Error;
				},FString(),false,TEXT("Validate a temporary copy with this role unbound."))]);
				Bone = Rig->FindJoint(Role->Joint);
				Fields.Begin(TEXT("Socket"));
				TArray<FName> Names;
				for (const auto& Socket : Rig->Sockets)
					if (!Role->Joint.IsNone() && Socket.Joint == Role->Joint) Names.Add(Socket.Id);
				if (!Names.IsEmpty())
				{
					FName Selected = C->RoleSockets.FindRef(Role->Id);
					if (!Names.Contains(Selected)) Selected = Names[0];
					const auto* Active = ById(Rig->Sockets,Selected);
					Fields.Add(Field(TEXT("Name"),Choose(Selected,Names,[C,Key=Role->Id](FName Id)
					{
						C->RoleSockets.Add(Key,Id);
						C->Rebuild();
					})));
					auto Adjust = [Edit=Fields.Edit,Selected,C](double New,bool bRotation)
					{
						Edit.Write(TEXT("socket transform"),[Selected,New,bRotation,C](auto& Binding)
						{
							if (C->Rig != C->Asset) return;
							auto* Item = ById(C->Rig->Sockets,Selected);
							if (!Item || Item->Joint != Binding.Joint) return;
							if (bRotation)
							{
								auto Angles = Item->Offset.Rotator();
								Angles.Yaw = New;
								Item->Offset.SetRotation(Angles.Quaternion());
							}
							else
							{
								auto Offset = Item->Offset.GetLocation();
								Offset.X = New;
								Item->Offset.SetLocation(Offset);
							}
						});
					};
					Fields.Add(Field(TEXT("Offset X · cm"),Numeric(Active->Offset.GetLocation().X,
						[Adjust](double New){ Adjust(New,false); },-1.e8,1.e8)));
					Fields.Add(Field(TEXT("Yaw · deg"),Numeric(Active->Offset.Rotator().Yaw,
						[Adjust](double New){ Adjust(New,true); },-180.,180.)));
					Fields.Add(Jump(TEXT("Edit socket"),"bone",[C,Selected]{ C->Select("Sockets",Selected); }));
					Fields.Column->AddSlot().AutoHeight().Padding(0,2,0,0)[Label(TEXT("Offsets are relative to the source joint."),12,0xacb6c5)];
				}
				else if (Bone == INDEX_NONE) Fields.Note(TEXT("Select a source joint to create a socket."));
				if (Bone != INDEX_NONE && Names.IsEmpty()) Fields.Add(Jump(TEXT("Add socket"),"plus",[C,Edit=Fields.Edit]
				{
					FName NewId;
					Edit.Write(TEXT("attachment socket"),[C,&NewId](auto& Binding)
					{
						if (!C->Rig || C->Rig->FindJoint(Binding.Joint) < 0) return;
						const FString Base = Binding.Id.ToString()+TEXT("_Socket");
						NewId = FName(*Base);
						for (int32 I=2; ById(C->Rig->Sockets,NewId); ++I)
							NewId = FName(*(Base+FString::FromInt(I)));
						auto& Added = C->Rig->Sockets.AddDefaulted_GetRef();
						Added.Id = NewId;
						Added.Joint = Binding.Joint;
					});
					if (!NewId.IsNone()) C->Select("Sockets",NewId);
				},FString(),false,TEXT("Create an attachment at this joint’s origin.")));
				if (Names.IsEmpty()) Fields.Add(Jump(TEXT("Edit sockets"),"rig",[C]{ C->Select("Sockets",NAME_None); }));
			}
		}
		else if (C->List == "Sockets")
		{
			if (auto* Socket = ById(Rig->Sockets,C->Id))
			{
				TFields<FEAnimSocket> Fields(C,Body,&UEAnimRigBinding::Sockets,*Socket);
				Fields.Begin(TEXT("Socket"));
				Fields.Name(TEXT("Joint"),&FEAnimSocket::Joint,"Joints",false);
				for (int32 I=0; I<3; ++I)
				{
					Fields.Add(Field(I == 0 ? TEXT("Offset X · cm") : I == 1 ? TEXT("Offset Y · cm") : TEXT("Offset Z · cm"),
						Numeric(Socket->Offset.GetLocation()[I],[Edit=Fields.Edit,I](double New)
						{
							Edit.Write(TEXT("socket offset"),[New,I](auto& Item)
							{
								FVector Offset = Item.Offset.GetLocation();
								Offset[I] = New;
								Item.Offset.SetLocation(Offset);
							});
						},-1.e8,1.e8)));
				}
				Fields.Add(Field(TEXT("Yaw · deg"),Numeric(Socket->Offset.Rotator().Yaw,[Edit=Fields.Edit](double New)
				{
					Edit.Write(TEXT("socket yaw"),[New](auto& Item)
					{
						auto Angles = Item.Offset.Rotator();
						Angles.Yaw = New;
						Item.Offset.SetRotation(Angles.Quaternion());
					});
				},-180.,180.)));
				Bone = Rig->FindJoint(Socket->Joint);
			}
		}
		else if (C->List == "Joints") Bone = Rig->FindJoint(C->Id);

		FFields Tree(C,Body);
		Tree.Begin(TEXT("Source hierarchy"));
		Tree.Show(TEXT("Preview rig"),Rig->GetName());
		if (Rig->Joints.IsValidIndex(Bone))
		{
			const auto& Joint = Rig->Joints[Bone];
			Tree.Show(TEXT("Parent"),Rig->Joints.IsValidIndex(Joint.Parent) ? Rig->Joints[Joint.Parent].Id.ToString() : TEXT("None"));
			Tree.Show(TEXT("Mirror"),Rig->Joints.IsValidIndex(Joint.Mirror) ? Rig->Joints[Joint.Mirror].Id.ToString() : TEXT("None"));
			Tree.Show(TEXT("Joint index"),FString::FromInt(Bone));
			const auto* Live = Runtime(*C->Preview);
			const auto* State = Live ? Live->State(Live->CurrentState()) : nullptr;
			const auto* Take = C->Bank ? C->Bank->FindTake(State ? State->Clip : C->Preview->Take) : nullptr;
			if (Take && Take->Presence.IsValidIndex(Bone))
			{
				auto Track = Label(Take->Presence[Bone] ? TEXT("Present") : TEXT("Rest pose"));
				Track->SetToolTipText(FText::FromName(Take->Id));
				Tree.Add(Field(TEXT("Track"),Track,true));
			}
			else Tree.Show(TEXT("Private"),Joint.bPrivate ? TEXT("Yes") : TEXT("No"));
		}
		Tree.Link(TEXT("Joint masks"),"mask");
		Tree.Link(TEXT("Validation"),"valid");
		if (Rig->Joints.IsValidIndex(Bone))
			Body->AddSlot().AutoHeight().Padding(2,0)[Jump(TEXT("Inspect joint"),"bone",[C,Key=Rig->Joints[Bone].Id]{ C->Select("Joints",Key); })];
		Body->AddSlot().AutoHeight().Padding(2,0)[Jump(TEXT("Semantic roles"),"rig",[C]{ C->Select("Roles",NAME_None); })];
	}

	static FWidgetRef MarkerTime(FContext C,FName Take,const FEAnimMarker& Marker,bool bEnd = false)
	{
		return Numeric((bEnd ? Marker.End : Marker.Time)*1000.,[C,Owner=TWeakObjectPtr<UEAnimMotionBank>(C->Bank),Take,Before=Marker,bEnd](double Ms)
		{
			auto After = Before;
			if (bEnd) After.End = Ms/1000.;
			else After.Time = Ms/1000.;
			EditTakeMarker(*C,Owner.Get(),Take,Before,After);
		},-1.e9,1.e9);
	}

	static void BankFields(FContext C,TSharedRef<SVerticalBox> Body,const FEAnimTake& Take)
	{
		TFields<FEAnimTake> F(C,Body,&UEAnimMotionBank::Takes,Take);
		F.Begin(TEXT("Source take"));
		F.Add(Field(TEXT("Asset"),AssetPicker(UAnimSequence::StaticClass(),Take.Source.ToSoftObjectPath().ToString(),[Edit=F.Edit](const FAssetData& Data)
		{
			const FSoftObjectPath Path = Data.IsValid() ? Data.GetSoftObjectPath() : FSoftObjectPath();
			Edit.Write(TEXT("source take"),[Path](auto& Row){ Row.Source = TSoftObjectPtr<UAnimSequence>(Path); });
		})));
		F.Time(TEXT("Crop in · ms"),&FEAnimTake::CropStart);
		// UE uses -1 seconds to track the end of the source, independent of reimport duration.
		F.Add(Field(TEXT("Crop out · ms"),Numeric(Take.CropEnd < 0 ? -1 : Take.CropEnd * 1000.,[Edit=F.Edit](double End)
		{
			Edit.Write(TEXT("crop end"),[End](auto& Row){ Row.CropEnd = End < 0 ? -1. : End / 1000.; });
		},-1.,1.e9)));
		F.Check(TEXT("Loop"),&FEAnimTake::bLoop);
		const FName Policy = Take.RootPolicy == EEAnimRootPolicy::Visual ? FName("Visual travel") :
			Take.RootPolicy == EEAnimRootPolicy::Extract ? FName("Extract travel") : FName("In place");
		F.Add(Field(TEXT("Root policy"),Choose(Policy,{FName("In place"),FName("Visual travel"),FName("Extract travel")},
			[Set=F.Edit.Set(TEXT("root policy"),&FEAnimTake::RootPolicy)](FName Name)
			{
				Set(Name == "Visual travel" ? EEAnimRootPolicy::Visual :
					Name == "Extract travel" ? EEAnimRootPolicy::Extract : EEAnimRootPolicy::InPlace);
			})));
		const int32 Selected = SelectedMarkerIndex(*C,Take);
		if (Take.Markers.IsValidIndex(Selected))
		{
			TArray<FName> Names;
			for (const auto& Item : Take.Markers) Names.Add(Item.Id);
			const auto& Marker = Take.Markers[Selected];
			F.Add(Field(Marker.Kind == EEAnimMarkerKind::Sync ? TEXT("Sync marker") : TEXT("Marker"),
				Choose(Marker.Id,Names,[C,Key=Take.Id,Owner=TWeakObjectPtr<UEAnimMotionBank>(C->Bank)](FName Id)
				{
					if (!Owner.IsValid() || C->Bank != Owner.Get() || C->Asset != C->Bank || C->Id != Key) return;
					C->TakeMarkers.Add(Key,Id);
					C->Rebuild();
				})));
			F.Add(Field(TEXT("Time · ms"),MarkerTime(C,Take.Id,Marker)));
			if (Marker.End >= 0) F.Add(Field(TEXT("End · ms"),MarkerTime(C,Take.Id,Marker,true)));
		}
		TArray<FString> Users;
		if (C->Program) for (const auto& S : C->Program->States) if (S.Clip == Take.Id) Users.Add(S.Id.ToString());
		if (!Users.IsEmpty()) F.Note(TEXT("Used by ") + FString::Join(Users,TEXT(", ")) + TEXT("."));
		F.Begin(TEXT("Bank settings"));
		F.Show(TEXT("Sample rate"),Take.Duration > 0 ? FString::Printf(TEXT("%.2f Hz"),Take.Intervals/Take.Duration) : TEXT("—"));
		F.Number(TEXT("Rows per page"),&FEAnimTake::RowsPerPage,1.,16384.);
		F.Note(TEXT("Reimport after source or crop changes. A crop end of −1 keeps the rest of the take."));
		F.Begin(TEXT("Timing manifest"));
		F.Show(TEXT("Intervals"),FString::FromInt(Take.Intervals));
		F.Show(TEXT("End key"),Take.bDuplicateEnd ? TEXT("Shared") : TEXT("Included"));
		const int32 PageCount = Take.RowsPerPage > 0 ? FMath::DivideAndRoundUp(Take.KeyCount,Take.RowsPerPage) : 0;
		F.Show(TEXT("Key pages"),PageCount > 1 ? FString::Printf(TEXT("P00 → P%02d"),PageCount-1) :
			PageCount == 1 ? FString(TEXT("P00")) : FString(TEXT("—")));
		F.Show(TEXT("Layout"),FString::FromInt(Take.Version));
		F.Go(TEXT("Renderer & pages"),"render");
		F.Begin(TEXT("Edit markers"),false);
		for (const auto& Marker : Take.Markers)
		{
			const auto ChangeMarker = [C,Owner=TWeakObjectPtr<UEAnimMotionBank>(C->Bank),TakeId=Take.Id,Before=Marker](const FEAnimMarker& After)
			{
				EditTakeMarker(*C,Owner.Get(),TakeId,Before,After);
			};
			F.Add(Field(TEXT("Marker"),InputFrame(SNew(SEditableTextBox).Style(StudioTools::EntryStyle()).Padding(FMargin(7,3)).Font(Font()).SelectAllTextWhenFocused(true)
				.Text(FText::FromName(Marker.Id))
				.OnTextCommitted_Lambda([C,Before=Marker,ChangeMarker](const FText& Text,ETextCommit::Type Reason)
				{
					if (Reason == ETextCommit::OnCleared) return;
					const FString Name = Text.ToString().TrimStartAndEnd();
					if (Name.IsEmpty() || Name.Len() >= NAME_SIZE)
					{
						C->Status = TEXT("Enter a nonempty marker name within Unreal’s name length limit.");
						C->Rebuild();
						return;
					}
					auto After = Before;
					After.Id = FName(*Name);
					ChangeMarker(After);
				}))));
			const auto* Kind = StaticEnum<EEAnimMarkerKind>();
			TArray<FName> Options;
			for (int32 K=0; K<Kind->NumEnums()-1; ++K) Options.Emplace(*Kind->GetNameStringByIndex(K));
			F.Add(Field(TEXT("Kind"),Choose(FName(*Kind->GetNameStringByValue(int64(Marker.Kind))),Options,[Before=Marker,ChangeMarker,Kind](FName Item)
			{
				const int64 Value = Kind->GetValueByNameString(Item.ToString());
				if (Value == INDEX_NONE) return;
				auto After = Before;
				After.Kind = EEAnimMarkerKind(Value);
				ChangeMarker(After);
			})));
			F.Add(Field(TEXT("Time · ms"),MarkerTime(C,Take.Id,Marker)));
			if (Marker.End >= 0) F.Add(Field(TEXT("End · ms"),MarkerTime(C,Take.Id,Marker,true)));
			F.Add(Jump(TEXT("Remove ") + Marker.Id.ToString(),"remove",[C,Owner=TWeakObjectPtr<UEAnimMotionBank>(C->Bank),TakeId=Take.Id,Marker]
			{
				RemoveTakeMarker(*C,Owner.Get(),TakeId,Marker);
			},FString(),false,TEXT("Remove this marker from the take.")));
		}
		F.Add(Jump(TEXT("Add marker"),"plus",[C,Edit=F.Edit]
		{
			Edit.Write(TEXT("new marker"),[C](auto& Row)
			{
				FName Key("Marker");
				for (int32 N=2; ById(Row.Markers,Key); ++N) Key = FName(*FString::Printf(TEXT("Marker%d"),N));
				auto& Added = Row.Markers.AddDefaulted_GetRef();
				Added.Id = Key;
				C->TakeMarkers.Add(Row.Id,Key);
				Added.Time = FMath::Clamp(C->Preview->Seconds,0.,FMath::Max(0.,Row.Duration));
			});
		},FString(),false,TEXT("Add an event at the playhead, clamped to this take.")));
	}

	static void MaskFields(FContext C,TSharedRef<SVerticalBox> Body,const FEAnimMask& Mask)
	{
		if (!C->Rig || C->Rig->Joints.IsEmpty()) return;
		const int32 Index = FMath::Clamp(C->Joint,0,C->Rig->Joints.Num()-1);
		const FName Joint = C->Rig->Joints[Index].Id;
		const float W = Mask.Weights.FindRef(Joint);
		TFields<FEAnimMask> F(C,Body,&UEAnimMotionProgram::Masks,Mask);
		F.Begin(TEXT("Paint · ") + Joint.ToString());
		F.Add(Field(TEXT("Weight"),Fraction(W,[Edit=F.Edit,Joint](float New)
		{
			Edit.Write(TEXT("joint weight"),[Joint,New](auto& Item){ Item.Weights.Add(Joint,New); });
		})));
		auto Paint = [C,Index,Joint,Key=Mask.Id](bool bFeather, bool bMirror, bool bClear)
		{
			if (!C->Program || !C->Rig || !C->Rig->Joints.IsValidIndex(Index) || C->Rig->Joints[Index].Id != Joint || Key != C->Id) return;
			const auto* Current = ById(C->Program->Masks,Key);
			if (Current && EAnimEditor::Paint(*C->Program,Key,Index,bClear ? 0 : Current->Weights.FindRef(Joint),bFeather,bMirror)) C->Refresh();
		};
		auto Tools = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(8,9));
		auto Tool = [&](const FString& Text,FName Glyph,TFunction<void()> Click,bool bNewLine = false)
		{
			Tools->AddSlot().ForceNewLine(bNewLine)[SNew(SButton).ButtonStyle(ButtonStyle(3)).ContentPadding(FMargin(9,6))
				.OnClicked_Lambda([Click]{ Click(); return FReply::Handled(); })
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)[Icon(Glyph)]
					+ SHorizontalBox::Slot().AutoWidth()[Label(Text)]]];
		};
		Tool(TEXT("Fill chain"),"layers",[Paint]{ Paint(false,false,false); });
		Tool(TEXT("Feather"),"layers",[Paint]{ Paint(true,false,false); });
		Tool(TEXT("Mirror"),"compare",[Paint]{ Paint(false,true,false); },true);
		Tool(TEXT("Exclude chain"),"minus",[Paint]{ Paint(false,false,true); });
		TArray<FName> Fingers;
		for (const auto& Bone : C->Rig->Joints)
		{
			bool bHand = false;
			int32 Parent = Bone.Parent;
			for (int32 Depth=0; Depth<24 && C->Rig->Joints.IsValidIndex(Parent); ++Depth)
			{
				const auto& Ancestor = C->Rig->Joints[Parent];
				const auto JointName = Ancestor.Id.ToString();
				if (JointName.Contains(TEXT("hand")) || JointName.Contains(TEXT("wrist")) || JointName.Contains(TEXT("palm")))
				{
					bHand = true;
					break;
				}
				Parent = Ancestor.Parent;
			}
			if (!bHand) continue;
			TArray<FString> Words;
			Bone.Id.ToString().ToLower().ParseIntoArray(Words,TEXT("_"),true);
			for (const auto& Word : Words)
			{
				if (Word == TEXT("thumb") || Word == TEXT("index") || Word == TEXT("middle") || Word == TEXT("ring") ||
					Word == TEXT("pinky") || Word == TEXT("little") || Word == TEXT("finger"))
				{
					Fingers.Add(Bone.Id);
					break;
				}
			}
		}
		if (!Fingers.IsEmpty()) Tool(FString::Printf(TEXT("Exclude fingers (%d)"),Fingers.Num()),"minus",[Edit=F.Edit,Fingers]
		{
			Edit.Write(TEXT("finger weights"),[Fingers](auto& Item){ for (FName Name : Fingers) Item.Weights.Add(Name,0.f); });
		});
		F.Add(Tools);
		F.Note(TEXT("Fill descendants at the selected weight. Feather reduces weight with depth. Mirror copies through reciprocal joint mappings."));
		F.Begin(TEXT("Contribution trace"));
		int32 Owners = 0;
		for (const auto& Layer : C->Program->Layers)
		{
			if (Layer.Mask != Mask.Id || Layer.bMuted) continue;
			if (Owners > 0) F.Begin(TEXT("Contribution · ") + Layer.Id.ToString(),false);
			const auto Before = [P=C->Preview,Key=Layer.Id]() -> float
			{
				const auto* Live = Runtime(*P);
				const auto* Active = Live ? Live->Layer(Key) : nullptr;
				if (!Active || Active->bMuted) return 0.f;
				for (const auto& Track : Live->GetTracks())
				{
					const auto* State = Live->State(Track.State);
					if (State && State->Layer == Key)
						return Active->Weight * (Active->ConfidenceInput.IsNone() ? 1.f :
							FMath::Clamp(Live->Inputs.FindRef(Active->ConfidenceInput),0.f,1.f));
				}
				return 0.f;
			};
			F.Add(Field(TEXT("Before mask"),Readout([Before]{ return FString::Printf(TEXT("%.0f%%"),Before()*100); },0xe2e5e9)));
			F.Add(Field(Layer.PeerSet.IsNone() ? TEXT("Admitted") : TEXT("Before peers"),Readout([Before,W]{ return FString::Printf(TEXT("%.0f%%"),Before()*W*100); },0xe2e5e9)));
			F.Add(Field(TEXT("Owner"),Readout([Before,W,Id=Layer.Id]{ return Before()*W > 0 ? Id.ToString() : FString(TEXT("Inactive")); },0xe2e5e9)));
			F.Show(TEXT("Composition"),ModeName(Layer.Mode));
			if (!Owners)
			{
				// A parent weight can affect an end effector. Report the nearest actual
				// constraint in this chain and sample its own joint, never the parent.
				const FEAnimConstraint* Nearest = nullptr;
				int32 Best = MAX_int32;
				for (const auto& Constraint : C->Program->Constraints)
				{
					int32 Bone = C->Rig->FindJoint(Constraint.Joint);
					for (int32 Depth=0; Depth<Best && Depth<C->Rig->Joints.Num() && C->Rig->Joints.IsValidIndex(Bone); ++Depth)
					{
						if (Bone == Index) { Best=Depth; Nearest=&Constraint; break; }
						Bone = C->Rig->Joints[Bone].Parent;
					}
				}
				if (Nearest)
				{
					auto Residual = Readout([P=C->Preview,Key=Nearest->Id]
					{
						const auto* Contact = P->Program ? ById(P->Program->Constraints,Key) : nullptr;
						const int32 End = Contact && P->Rig ? P->Rig->FindJoint(Contact->Joint) : INDEX_NONE;
						if (!Contact || !P->Pose.IsValidIndex(End)) return FString(TEXT("Unbound"));
						return FString::Printf(TEXT("%.1f cm"),FVector::Distance(P->Pose[End].GetLocation(),P->Goal(*Contact)));
					},0xe2e5e9);
					Residual->SetToolTipText(FText::FromString(Nearest->Id.ToString() + TEXT(" · ") + Nearest->Joint.ToString()));
					F.Add(Field(TEXT("IK error"),Residual));
				}
				else F.Show(TEXT("IK error"),TEXT("No constraint"),Sub);
			}
			TArray<FString> States;
			for (const auto& State : C->Program->States) if (State.Layer == Layer.Id) States.Add(State.Id.ToString());
			if (!States.IsEmpty()) F.Note(TEXT("Used by ") + FString::Join(States,TEXT(", ")) + TEXT("."));
			if (!Owners)
			{
				F.Link(TEXT("Layer stack"),"layers","Layers",Layer.Id);
				F.Link(TEXT("Rig binding"),"rig","Joints",Joint);
			}
			++Owners;
		}
		if (!Owners)
		{
			F.Note(TEXT("No enabled layer uses this mask."));
			F.Go(TEXT("Layer stack"),"layers");
			F.Go(TEXT("Rig binding"),"rig","Joints",Joint);
		}
	}

	static void RuleFields(FContext C,TSharedRef<SVerticalBox> Body,const FEAnimRule& Rule)
	{
		TFields<FEAnimRule> F(C,Body,&UEAnimMotionProgram::Rules,Rule);
		F.Begin(TEXT("Conditions"));
		// Refuse a route the compiler would reject, and keep the rule as it is.
		const auto Reroute = [C,Edit=F.Edit](const FString& Property,TFunctionRef<void(FEAnimRule&)> Apply)
		{
			const auto* Current = C->Program ? ById(C->Program->Rules,Edit.Id) : nullptr;
			if (!Current) return;
			FEAnimRule Next = *Current;
			Apply(Next);
			if (Next.From == Current->From && Next.To == Current->To && Next.Trigger == Current->Trigger) return;
			const bool bTaken = C->Program->Rules.ContainsByPredicate([&Next](const auto& R)
				{ return R.Id != Next.Id && R.From == Next.From && R.To == Next.To && R.Trigger == Next.Trigger; });
			if (Next.Trigger.IsNone() || bTaken)
			{
				C->Status = bTaken ? TEXT("This transition already exists. Choose another state or trigger.") : TEXT("A transition needs a trigger name.");
				C->Rebuild();
				return;
			}
			Edit.Write(Property,[Next](FEAnimRule& Item){ Item.From = Next.From; Item.To = Next.To; Item.Trigger = Next.Trigger; });
		};
		TArray<FName> Endpoints;
		const auto* Origin = ById(C->Program->States,Rule.From);
		for (const auto& State : C->Program->States)
			if (!Origin || State.Group == Origin->Group) Endpoints.Add(State.Id);
		F.Add(Field(TEXT("From"),Choose(Rule.From,Endpoints,[Reroute](FName Key){ Reroute(TEXT("From"),[Key](auto& R){ R.From = Key; }); })));
		F.Add(Field(TEXT("To"),Choose(Rule.To,Endpoints,[Reroute](FName Key){ Reroute(TEXT("To"),[Key](auto& R){ R.To = Key; }); })));
		TArray<FName> Triggers;
		for (const auto& Other : C->Program->Rules) if (!Other.Trigger.IsNone()) Triggers.AddUnique(Other.Trigger);
		for (const auto& Cue : C->Program->Cues) if (!Cue.Trigger.IsNone()) Triggers.AddUnique(Cue.Trigger);
		F.Add(Field(TEXT("Trigger"),InputFrame(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1)[SNew(SEditableTextBox).Style(StudioTools::EntryStyle()).Padding(FMargin(7,3)).Font(Font()).ForegroundColor(Ink(0xe2e5e9))
				.Text(FText::FromName(Rule.Trigger))
				.OnTextCommitted_Lambda([Reroute](const FText& Text,ETextCommit::Type Reason)
				{
					const FString Typed = Text.ToString().TrimStartAndEnd();
					if (Reason != ETextCommit::OnCleared && Typed.Len() < NAME_SIZE)
						Reroute(TEXT("Trigger"),[Key=FName(*Typed)](auto& R){ R.Trigger = Key; });
				})]
			+ SHorizontalBox::Slot().AutoWidth()[SNew(SComboButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(2,0)).ForegroundColor(Ink(0xe2e5e9))
				.ToolTipText(FText::FromString(TEXT("Choose an existing trigger")))
				.OnGetMenuContent_Lambda([Reroute,Triggers]
				{
					FMenuBuilder Menu(true,nullptr);
					for (const FName Key : Triggers)
						Menu.AddMenuEntry(FText::FromName(Key),FText::GetEmpty(),FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([Reroute,Key]{ Reroute(TEXT("Trigger"),[Key](auto& R){ R.Trigger = Key; }); })));
					return Menu.MakeWidget();
				})])));
		F.Name(TEXT("Guard"),&FEAnimRule::Guard,"Inputs");
		F.Number(TEXT("Priority"),&FEAnimRule::Priority);
		if (!Rule.Guard.IsNone()) F.Number(TEXT("Threshold"),&FEAnimRule::Threshold);
		else F.Show(TEXT("Guard test"),TEXT("Always"));
		F.Begin(TEXT("Timing · source ms"));
		if (const auto* Source = ById(C->Program->States,Rule.From))
		{
			const auto* Clip = C->Bank ? C->Bank->FindTake(Source->Clip) : nullptr;
			if (Clip)
			{
				auto Open = SNew(SButton).ButtonStyle(StudioTools::ChoiceStyle()).ContentPadding(FMargin(7,0))
					.HAlign(HAlign_Left).VAlign(VAlign_Center)
					.ToolTipText(FText::FromString(TEXT("Open this take and its source markers in the motion bank.")))
					.OnClicked_Lambda([C,Key=Clip->Id]
					{
						C->Navigate("bank");
						C->Select("Takes",Key);
						return FReply::Handled();
					})[Label(FString::Printf(TEXT("%.0f"),Clip->Duration*1000.))];
				F.Add(Field(TEXT("Duration"),SNew(SBox).HeightOverride(27)[Open]));
				const auto LocalClock = [P=C->Preview,Key=Rule.From,Duration=Clip->Duration,bLoop=Source->bLoop]() -> TOptional<double>
				{
					const auto* Live = Runtime(*P);
					const auto* Track = Live ? Live->GetTracks().FindByPredicate([Key](const auto& T){ return T.State == Key; }) : nullptr;
					if (!Track) return {};
					return SourceSeconds(Track->Seconds,Duration,bLoop)*1000.;
				};
				if (!C->Preview->Pinned.IsSet() && Source->Clock == EEAnimClock::Source && Source->Rate > 0 && Clip->Duration > 0.)
				{
					// Seek the real source track within its current cycle.
					auto Seek = SNew(SSpinBox<double>).Style(NumberStyle()).Font(Font())
						.MinValue(0.).MaxValue(Clip->Duration*1000.).Delta(1.).MinFractionalDigits(0).MaxFractionalDigits(2)
						.Value_Lambda([LocalClock]{ return LocalClock().Get(0.); })
						.ToolTipText(FText::FromString(TEXT("Seek within this occurrence of the active source state, in milliseconds.")))
						.Visibility_Lambda([LocalClock]{ return LocalClock().IsSet() ? EVisibility::Visible : EVisibility::Collapsed; })
						.OnValueCommitted_Lambda([C,LocalClock,Rate=Source->Rate](double Ms,ETextCommit::Type Kind)
						{
							const auto Before = LocalClock();
							if (Kind == ETextCommit::OnCleared || !Before.IsSet() || !FMath::IsFinite(Ms) || C->Preview->Pinned.IsSet()) return;
							const double SeekTime = C->Preview->Seconds + (Ms-Before.GetValue())*.001/Rate;
							if (SeekTime < 0. || SeekTime > C->Preview->Span)
							{
								C->Status = TEXT("This source time lies outside the current preview.");
								return;
							}
							C->Preview->Scrub(SeekTime);
						});
					auto Inactive = Label(TEXT("Inactive"),12,Sub);
					Inactive->SetVisibility(TAttribute<EVisibility>::CreateLambda([LocalClock]{ return LocalClock().IsSet() ? EVisibility::Collapsed : EVisibility::Visible; }));
					F.Add(Field(TEXT("Playhead"),SNew(SBox).HeightOverride(27)
						[SNew(SOverlay) + SOverlay::Slot()[Seek] + SOverlay::Slot().VAlign(VAlign_Center)[Inactive]]));
				}
				else F.Add(Field(TEXT("Playhead"),Readout([LocalClock]
				{
					const auto At = LocalClock();
					return At.IsSet() ? FString::Printf(TEXT("%.1f"),At.GetValue()) : FString(TEXT("Inactive"));
				},0xe2e5e9)));
			}
		}
		F.Time(TEXT("Open"),&FEAnimRule::Open);
		F.Time(TEXT("Close"),&FEAnimRule::Close);
		F.Note(Rule.Close > 0 && Rule.Close <= Rule.Open ? TEXT("Close must follow Open.") :
			TEXT("The rule applies from Open up to Close. 0 in Close keeps it open to the end of the take."));
		const auto* Cue = C->Program->Cues.FindByPredicate([&Rule](const auto& Row){ return Row.State == Rule.From && Row.Trigger == Rule.Trigger; });
		F.Add(SNew(SBox).HeightOverride(31)[Jump(TEXT("Edit source cues"),"time",[C,Id=Cue ? Cue->Id : NAME_None]
		{
			C->Navigate("time");
			if (!Id.IsNone()) C->Select("Cues",Id);
		})]);
		F.Begin(TEXT("Interruption"));
		const auto* Policies = StaticEnum<EEAnimInterrupt>();
		TArray<FName> Policy;
		for (int32 I=0; I<Policies->NumEnums()-1; ++I) Policy.Add(FName(*Policies->GetNameStringByIndex(I)));
		F.Add(Field(TEXT("Policy"),Choose(FName(*Policies->GetNameStringByValue(int64(Rule.Policy))),Policy,[C,Edit=F.Edit,Policies](FName Choice)
		{
			const auto* Current = C->Program ? ById(C->Program->Rules,Edit.Id) : nullptr;
			const auto Next = EEAnimInterrupt(Policies->GetValueByNameString(Choice.ToString()));
			if (!Current || Current->Policy == Next) return;
			if (C->bValid && Next == EEAnimInterrupt::Overlay)
			{
				// An overlay needs a target that can play on top. Ask the compiler about a copy, and keep the rule when it refuses.
				const TStrongObjectPtr<UEAnimMotionProgram> Trial(DuplicateObject(C->Program,GetTransientPackage()));
				ById(Trial->Rules,Edit.Id)->Policy = Next;
				if (const auto Result = Trial->Validate(); !Result.bSuccess)
				{
					C->Status = Result.Message;
					C->Rebuild();
					return;
				}
			}
			Edit.Set(TEXT("Policy"),&FEAnimRule::Policy)(Next);
		})));
		if (Rule.Policy == EEAnimInterrupt::Overlay)
			F.Note(TEXT("The source keeps playing. The target plays once on top, so give it an additive layer or a mask of its own."));
		if (Rule.Policy == EEAnimInterrupt::Queue) F.Time(TEXT("Queue · ms"),&FEAnimRule::QueueSeconds);
		if (Rule.Policy != EEAnimInterrupt::Reject)
		{
			F.Enum(TEXT("Curve"),&FEAnimRule::Curve);
			F.Time(TEXT("Blend · ms"),&FEAnimRule::BlendSeconds);
		}
		F.Begin(TEXT("Preview input"));
		F.Add(RuleLinks(C,Rule));
	}

	// A material must opt into the two surface parameters. Editing previews a
	// transient instance. Only Save variant creates and assigns a content asset.
	static bool FinishFields(FFields& F,FContext C,UEAnimPart& Part,FName Slot,const FEAnimSection& Section)
	{
		auto P=C->Preview;
		const FName Key=Section.Id;
		auto* Parent=Section.Material.Get();
		auto* Current=P->ResolveFinish(Slot,Key,Parent);
		FLinearColor Color;
		float Roughness=0.f;
		if (!Current || !Current->GetVectorParameterValue(FMaterialParameterInfo(TEXT("EAnim Accent")),Color)
			|| !Current->GetScalarParameterValue(FMaterialParameterInfo(TEXT("EAnim Roughness")),Roughness)) return false;
		const TWeakObjectPtr<UMaterialInterface> Base(Parent);
		const auto Paint=[C,P,Base,Slot,Key](FLinearColor Tint,float Value)
		{
			if (Base.IsValid() && P==C->Preview && !P->Pinned.IsSet())
			{
				P->SetFinish(Slot,Key,Base.Get(),Tint,Value);
				C->Rebuild();
			}
		};
		F.Add(Field(TEXT("Accent"),SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)
				[SNew(SBox).WidthOverride(18).HeightOverride(18)[Box(Color.ToFColor(true).ToPackedARGB() & 0xffffff,SNew(SSpacer))]]
			+ SHorizontalBox::Slot().FillWidth(1)[InputFrame(SNew(SEditableTextBox).Style(StudioTools::EntryStyle()).Padding(FMargin(7,3))
				.Font(Font()).SelectAllTextWhenFocused(true)
				.ToolTipText(FText::FromString(TEXT("Preview an sRGB hex color such as #DC661D.")))
				.Text(FText::FromString(TEXT("#")+Color.ToFColor(true).ToHex().Left(6)))
				.OnTextCommitted_Lambda([C,Paint,Roughness](const FText& Text,ETextCommit::Type Reason)
				{
					if (Reason==ETextCommit::OnCleared) return;
					FString Hex=Text.ToString().TrimStartAndEnd();
					Hex.RemoveFromStart(TEXT("#"));
					if (Hex.Len()!=6 || !Algo::AllOf(Hex,[](TCHAR Ch){return FChar::IsHexDigit(Ch);}))
					{
						C->Status=TEXT("Enter a six-digit RGB color.");
						C->Rebuild();
						return;
					}
					Paint(FLinearColor::FromSRGBColor(FColor::FromHex(Hex)),Roughness);
				}))]));
		F.Add(Field(TEXT("Roughness"),Fraction(Roughness,[Paint,Color](float V){ Paint(Color,V); })));
		if (Current==Parent) return true;
		F.Add(Jump(TEXT("Reset finish"),"undo",[P,C,Slot,Key]{ P->ResetFinish(Slot,Key); C->Rebuild(); }));
		F.Add(Jump(TEXT("Save variant"),"save",[C,Slot,Key,Base,Color,Roughness,Weak=TWeakObjectPtr<UEAnimPart>(&Part)]
		{
			if (!Weak.IsValid() || !Base.IsValid()) return;
			if (Base->HasAnyFlags(RF_Transient) || Base->GetOutermost()==GetTransientPackage())
			{
				C->Status=TEXT("Save the parent material in the Content Browser first.");
				return;
			}
			TStrongObjectPtr<UMaterialInstanceConstantFactoryNew> Factory(NewObject<UMaterialInstanceConstantFactoryNew>());
			Factory->InitialParent=Base.Get();
			Factory->bEditAfterNew=false;
			auto& Tools=FAssetToolsModule::GetModule().Get();
			auto* Variant=Cast<UMaterialInstanceConstant>(Tools.CreateAssetWithDialog(UMaterialInstanceConstant::StaticClass(),Factory.Get(),TEXT("ExtendedAnimationStudio")));
			if (!IsValid(Variant)) return;
			Variant->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("EAnim Accent")),Color);
			Variant->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("EAnim Roughness")),Roughness);
			Variant->PostEditChange();
			Variant->MarkPackageDirty();
			C->CreatedPackages.AddUnique(Variant->GetOutermost());
			if (SetSectionMaterial(*C,Slot,Weak.Get(),Key,Variant)) C->Preview->ResetFinish(Slot,Key);
			else C->Status=TEXT("Variant created. Select a section to assign the new material.");
		},FString(),true,TEXT("Create a material instance asset and assign it to the selected section.")));
		return true;
	}

	static void PartsFields(FContext C,TSharedRef<SVerticalBox> Body)
	{
		FFields F(C,Body);
		F.Begin(TEXT("Selected section"));
		UEAnimPart* Part = Cast<UEAnimPart>(C->Asset);
		FName SlotKey;
		TSharedPtr<SWidget> MeshPicker;
		if (!Part && C->Bank)
		{
			if (const auto* Slot = ById(C->Bank->Parts,C->Id))
			{
				TRecordEdit<FEAnimPartSlot> Edit(C,&UEAnimMotionBank::Parts);
				MeshPicker=AssetPicker(UEAnimPart::StaticClass(),Slot->Part.ToSoftObjectPath().ToString(),[Edit](const FAssetData& Data)
				{
					const auto Path = Data.IsValid() ? Data.GetSoftObjectPath() : FSoftObjectPath();
					Edit.Write(TEXT("part binding"),[Path](auto& Item){ Item.Part = TSoftObjectPtr<UEAnimPart>(Path); });
				});
				Part = Slot->Part.Get();
				SlotKey = Slot->Id;
			}
		}
		if (Part)
		{
			const FName Key = SlotKey.IsNone() ? C->Id : SelectedSection(*C,SlotKey,*Part);
			if (const auto* S = ById(Part->Sections,Key))
			{
				F.Add(Field(TEXT("Enabled"),SNew(SCheckBox).Style(CheckStyle())
					.ToolTipText(FText::FromString(TEXT("Show this section in the editor preview.")))
					.IsChecked_Lambda([P=C->Preview,SlotKey,Key]{ return P->SectionVisible(SlotKey,Key) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([C,SlotKey,Key](ECheckBoxState State)
					{
						C->Preview->SetSectionVisible(SlotKey,Key,State == ECheckBoxState::Checked);
						C->Rebuild();
					})));
				if (MeshPicker) F.Add(Field(TEXT("Mesh"),MeshPicker.ToSharedRef()));
				else F.Show(TEXT("Mesh"),Part->SourceMesh.IsNull() ? Part->GetName() : Part->SourceMesh.ToSoftObjectPath().GetAssetName());
				F.Add(Field(TEXT("Material"),AssetPicker(UMaterialInterface::StaticClass(),GetPathNameSafe(S->Material.Get()),
					[C,SlotKey,Key,Weak=TWeakObjectPtr<UEAnimPart>(Part)](const FAssetData& Data)
					{
						auto* Material = Cast<UMaterialInterface>(Data.GetAsset());
						if (Material || !Data.IsValid()) SetSectionMaterial(*C,SlotKey,Weak.Get(),Key,Material);
					})));
				F.Show(TEXT("Attachment"),SectionAttachment(*Part,*S));
				if (!FinishFields(F,C,*Part,SlotKey,*S))
				{
					if (!S->JointMap.IsEmpty()) F.Show(TEXT("Skin map"),FString::Printf(TEXT("%d joints"),S->JointMap.Num()));
					F.Show(TEXT("Triangles"),FString::FromInt(S->NumTriangles));
				}
			}
		}
		if (!Part && MeshPicker) F.Add(Field(TEXT("Mesh"),MeshPicker.ToSharedRef()));
		F.Begin(TEXT("Preview look"));
		if (!SlotKey.IsNone() && C->Bank)
		{
			F.Add(Field(TEXT("Slot"),Choose(SlotKey,EAnimEditor::Ids(C->Bank,"Parts"),[C](FName Key){ C->Select("Parts",Key); })));
			if (Part && !Part->Sections.IsEmpty())
			{
				TArray<FName> Keys;
				int32 Shown = 0;
				for (const auto& S : Part->Sections)
				{
					Keys.Add(S.Id);
					if (C->Preview->SectionVisible(SlotKey,S.Id)) ++Shown;
				}
				const ECheckBoxState State = Shown == 0 ? ECheckBoxState::Unchecked : Shown == Keys.Num() ? ECheckBoxState::Checked : ECheckBoxState::Undetermined;
				F.Add(Field(TEXT("Equipped"),SNew(SCheckBox).Style(CheckStyle()).IsChecked(State)
					.ToolTipText(FText::FromString(TEXT("Show or hide every section in this preview slot.")))
					.OnCheckStateChanged_Lambda([C,SlotKey,Keys](ECheckBoxState New)
					{
						for (FName Key : Keys) C->Preview->SetSectionVisible(SlotKey,Key,New == ECheckBoxState::Checked);
						C->Rebuild();
					})));
			}
		}
		if (Part)
		{
			F.Show(TEXT("LOD"),FString::FromInt(Part->LOD),0xe2e5e9,true);
		}
		else F.Note(TEXT("Open the assigned part to inspect its mesh, LOD and materials."));
		F.Begin(TEXT("Swap checks"));
		if (Part && C->Rig)
		{
			FString Message;
			const bool bOk = Part->Validate(*C->Rig,Message);
			F.Add(Field(TEXT("Rig binding"),SNew(SBox).HAlign(HAlign_Left)
				[Badge(bOk ? TEXT("Compatible") : TEXT("Blocked"),bOk ? Mint : 0xf78c90)]));
			if (!bOk) F.Note(Message);
			else F.Note(FString::Printf(TEXT("The selected part has %d sections and %d inverse binds. Check the rig and facial channels before changing the mesh."),
				Part->Sections.Num(),Part->InverseBinds.Num()));
		}
		F.Link(TEXT("Face & morphs"),"face");
		F.Link(TEXT("Rig binding"),"rig");
		if (!SlotKey.IsNone()) Body->AddSlot().AutoHeight().Padding(2,0)[Jump(Part ? TEXT("Open linked part") : TEXT("Load part"),"parts",[C,SlotKey]
		{
			auto* Row = C->Bank ? ById(C->Bank->Parts,SlotKey) : nullptr;
			if (auto* Loaded = Row ? Row->Part.LoadSynchronous() : nullptr) C->Open(Loaded);
		})];
		if (Part)
		{
			F.Begin(TEXT("Geometry"),false);
			F.Show(TEXT("Shape"),Part->Shape.ToString());
			F.Show(TEXT("Sections"),FString::FromInt(Part->Sections.Num()));
			const FName Segment=SlotKey.IsNone()?C->Id:SelectedSection(*C,SlotKey,*Part);
			if (const auto* Row=ById(Part->Sections,Segment)) F.Show(TEXT("Triangles"),FString::FromInt(Row->NumTriangles));
		}
		if (Part) F.Show(TEXT("Inverse binds"),FString::FromInt(Part->InverseBinds.Num()));
	}

	// Sampling all bodies can be expensive. Share a single capture among the
	// readouts and never retain an actor pointer across PIE teardown.
	struct FBodyReading
	{
		uint64 Frame = MAX_uint64;
		bool bConnected = false, bRecovering = false, bActive = false;
		FEAnimFallState State;
		void Update(FContext C)
		{
			if (Frame == GFrameCounter) return;
			Frame = GFrameCounter;
			auto* Component = C->Preview->Pinned.IsSet() ? PinnedPhysics(*C) : C->Preview->LocalPhysics();
			bConnected = Component != nullptr;
			bRecovering = Component && Component->IsRecovering();
			bActive = Component && Component->Capture(State);
		}
	};

	static void HandoffFields(FFields& F,FContext C)
	{
		auto Sample = MakeShared<FBodyReading>();
		F.Begin(TEXT("Handoff"));
		if (!C->Preview->Pinned.IsSet())
		{
			F.Add(Field(TEXT("Takeover"),Choose(C->bFullTakeover ? FName("Full body") : FName("Partial"),{"Partial","Full body"},[C](FName Mode)
			{
				C->Preview->EndFall();
				C->bFullTakeover = Mode == "Full body";
				C->Status = TEXT("Ready for local impact");
				if (C->UpdateImpact) C->UpdateImpact(); else C->Rebuild();
			})));
		}
		else F.Add(Field(TEXT("Takeover"),Readout([C,Sample]() -> FString
		{
			Sample->Update(C);
			if (!Sample->bConnected) return TEXT("No pinned actor");
			if (Sample->bRecovering) return TEXT("Recovering");
			if (!Sample->bActive) return TEXT("Inactive");
			return Sample->State.bSimulateRoot ? TEXT("Full") : TEXT("Partial");
		})));
		F.Add(Field(TEXT("Impulse · N·s"),SNew(SBox).HeightOverride(27)
			[SNew(SSpinBox<float>).Style(NumberStyle()).Font(Font()).MinValue(0.f).MaxValue(1000.f)
				.Value_Lambda([C]{ return C->ImpactStrength; }).Delta(1.f).MinFractionalDigits(0)
				.OnValueChanged_Lambda([C](float Value){ C->ImpactStrength = Value; })
				.OnValueCommitted_Lambda([C](float Value,ETextCommit::Type)
				{
					C->ImpactStrength = Value;
					if (C->bSequence && C->UpdateImpact) C->UpdateImpact();
				})
				.OnEndSliderMovement_Lambda([C](float Value)
				{
					C->ImpactStrength = Value;
					if (C->bSequence && C->UpdateImpact) C->UpdateImpact();
				})]));
		F.Add(Field(TEXT("Root owner"),Readout([C,Sample]() -> FString
		{
			if (C->Preview->HasImpactSequence())
			{
				const auto& Sequence = *C->Preview->ImpactSequence;
				const double Time = C->Preview->Seconds;
				return Sequence.bFull && Time >= Sequence.Hit && (Sequence.bBlocked || Time < Sequence.Sweep) ? TEXT("Body") : TEXT("Mover");
			}
			Sample->Update(C);
			if (!Sample->bConnected) return C->Preview->Pinned.IsSet() ? TEXT("—") : TEXT("Mover");
			return Sample->bActive && Sample->State.bSimulateRoot ? TEXT("Body") : TEXT("Mover");
		},0xe2e5e9)));
		for (bool bAngular : {false,true})
		{
			F.Add(Field(bAngular ? TEXT("World ω") : TEXT("Linear speed"),Readout([C,Sample,bAngular]() -> FString
			{
				if (C->Preview->HasImpactSequence())
				{
					const auto& Sequence = *C->Preview->ImpactSequence;
					const double Time = C->Preview->Seconds;
					const auto& Speed = Sequence.Frames[Sequence.Sample(Time)].Speed;
					if (!Speed.IsSet() || Time < Sequence.Hit || (Time >= Sequence.Sweep && !Sequence.bBlocked)) return TEXT("—");
					return FString::Printf(TEXT("%.2f %s"),bAngular ? Speed->Y : Speed->X,bAngular ? TEXT("rad/s") : TEXT("cm/s"));
				}
				Sample->Update(C);
				const auto* Pose = Sample->bActive ? Sample->State.Bodies.Find(C->Id) : nullptr;
				if (!Pose) return TEXT("—");
				return FString::Printf(TEXT("%.2f %s"),bAngular ? Pose->AngularRadians.Size() : Pose->Linear.Size(),bAngular ? TEXT("rad/s") : TEXT("cm/s"));
			},0xe2e5e9),bAngular));
		}
	}

	static void RecoveryFields(FFields& F,FContext C)
	{
		F.Begin(TEXT("Recovery"));
		if (!C->Preview->Pinned.IsSet())
		{
			F.Add(Field(TEXT("Blocked sweep"),SNew(SCheckBox).Style(CheckStyle())
				.ToolTipText(FText::FromString(TEXT("Place a blocking surface in the local capsule sweep. Clear to retry recovery.")))
				.IsChecked_Lambda([C]{ return C->Preview->bBlockRecovery ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([C](ECheckBoxState State){ C->Preview->bBlockRecovery = State==ECheckBoxState::Checked; if (!C->Preview->LocalPhysics() && C->UpdateImpact) C->UpdateImpact(); })));
			F.Add(Field(TEXT("Get-up"),Readout([C]() -> FString
			{
				if (C->Preview->RecoveryBlocked()) return TEXT("Retry later");
				const auto* Physics = C->Preview->LocalPhysics();
				if (Physics) return Physics->IsRecovering() ? TEXT("Blending") : TEXT("Simulating");
				if (C->Preview->HasImpactSequence())
				{
					const auto& Seq = *C->Preview->ImpactSequence;
					const double At = C->Preview->Seconds;
					if (At >= Seq.Sweep) return Seq.bBlocked ? TEXT("Blocked") : At < Seq.End ? TEXT("Blending") : TEXT("Recovered");
					if (At >= Seq.Hit) return TEXT("Simulating");
				}
				return C->Preview->bBlockRecovery ? TEXT("Obstacle enabled") : TEXT("Return to pose");
			},0xe2e5e9)));
			if (C->Preview->HasImpactSequence())
				F.Note(TEXT("Speeds measure the impulse on ") + C->Preview->ImpactSequence->Recipient.ToString() +
					TEXT(". Disable Impact sequence to test a hit on a program pose."));
			else F.Note(C->Program->Bodies.IsEmpty() ? TEXT("Bind a root and its children to preview an impulse. Full body allows a single root.") :
				TEXT("Impact runs Chaos on the selected pose. In Partial mode a root hit moves its first child. Scrub to reset."));
		}
		else F.Note(TEXT("The pinned actor controls takeover and recovery. Impact applies the impulse to its selected body."));
		F.Link(TEXT("Replay & compare"),"replay");
	}

	static void ProgramFields(FContext C,TSharedRef<SVerticalBox> Body)
	{
		auto* Program = C->Program;
		if (!Program) return;
		if (C->List == "Layers")
		{
			if (const auto* Layer = ById(Program->Layers,C->Id))
			{
				TFields<FEAnimLayer> F(C,Body,&UEAnimMotionProgram::Layers,*Layer);
				F.Begin(TEXT("Contribution"));
				F.Add(Field(TEXT("Enabled"),SNew(SCheckBox).Style(CheckStyle()).IsChecked(Layer->bMuted ? ECheckBoxState::Unchecked : ECheckBoxState::Checked)
					.OnCheckStateChanged_Lambda([C,Edit=F.Edit](ECheckBoxState State)
					{
						const auto* Existing = C->Program ? ById(C->Program->Layers,Edit.Id) : nullptr;
						if (!Existing) return;
						auto Next = *Existing;
						Next.bMuted = State != ECheckBoxState::Checked;
						if (FString Reason; !CanCompose(*C->Program,Next,Next.Mode,Reason))
						{
							C->Status = Reason;
							C->Rebuild();
							return;
						}
						Edit.Set(TEXT("Enabled"),&FEAnimLayer::bMuted)(Next.bMuted);
					})));
				F.Add(Field(TEXT("Composition"),Choose(FName(*ModeName(Layer->Mode)),
					{"Base","Override","Additive","Correction","Protect"},[C,Edit=F.Edit](FName Choice)
				{
					const auto* Existing = C->Program ? ById(C->Program->Layers,Edit.Id) : nullptr;
					const auto Mode = EEAnimLayerMode(StaticEnum<EEAnimLayerMode>()->GetValueByNameString(Choice.ToString()));
					if (!Existing || Existing->Mode == Mode) return;
					if (FString Reason; !CanCompose(*C->Program,*Existing,Mode,Reason))
					{
						C->Status = Reason;
						C->Rebuild();
						return;
					}
					Edit.Set(TEXT("layer composition"),&FEAnimLayer::Mode)(Mode);
				})));
				TArray<FName> Sources;
				for (const auto& State : Program->States)
					if (State.Layer == Layer->Id) Sources.Add(State.Id);
				if (Sources.IsEmpty()) F.Show(TEXT("Source"),TEXT("Unassigned"),Sub);
				else
				{
					const auto* Live = Runtime(*C->Preview);
					const auto* Track = Live ? Live->GetTracks().FindByPredicate([&Sources](const auto& T){ return Sources.Contains(T.State); }) : nullptr;
					const auto Active = Track ? Track->State : Sources[0];
					auto SourcePicker = Choose(Active,MoveTemp(Sources),[C](FName Key){ NavigateList(C,"States",Key); });
					SourcePicker->SetToolTipText(FText::FromString(TEXT("Open a state that contributes to this layer in the state graph.")));
					F.Add(Field(TEXT("Source"),SourcePicker));
				}
				F.Name(TEXT("Mask"),&FEAnimLayer::Mask,"Masks");
				F.Weight(TEXT("Weight"),&FEAnimLayer::Weight);
				F.Go(TEXT("Edit mask"),"mask","Masks",Layer->Mask);
				F.Begin(TEXT("Composition"));
				if (Layer->Mode == EEAnimLayerMode::Base || Layer->Mode == EEAnimLayerMode::Override || !Layer->PeerSet.IsNone()) F.Name(TEXT("Peer set"),&FEAnimLayer::PeerSet);
				F.Name(TEXT("Confidence"),&FEAnimLayer::ConfidenceInput,"Inputs");
				F.Number(TEXT("Priority"),&FEAnimLayer::Priority);
				if (Layer->Mode == EEAnimLayerMode::Correction) F.Note(TEXT("Runs after the additive layers. Faces and contacts may still move these joints."));
				if (Layer->Mode == EEAnimLayerMode::Protect) F.Note(TEXT("Runs last. Faces and contacts cannot rotate these joints. They still follow their parents."));
				F.Link(TEXT("Quality profile"),"profile");
			}
		}
		else if (C->List == "Masks")
		{
			if (const auto* Mask = ById(Program->Masks,C->Id)) MaskFields(C,Body,*Mask);
		}
		else if (C->List == "Cues")
		{
			if (auto* Cue = ById(Program->Cues,C->Id))
			{
				TFields<FEAnimCue> F(C,Body,&UEAnimMotionProgram::Cues,*Cue);
				F.Begin(TEXT("Local cue"));
				F.Check(TEXT("Enabled"),&FEAnimCue::bEnabled);
				const auto* State = ById(Program->States,Cue->State);
				const auto* Take = State && C->Bank ? C->Bank->FindTake(State->Clip) : nullptr;
				const double Duration = Take ? Take->Duration : 0.;
				const bool bLoop = State && State->bLoop;
				// A marker is a point cue that sends no trigger.
				F.Add(Field(TEXT("Type"),Choose(Cue->bWindow ? FName("Window") : Cue->Trigger.IsNone() ? FName("Marker") : FName("Trigger"),
					{FName("Trigger"),FName("Marker"),FName("Window")},[C,Edit=F.Edit,Duration](FName Type)
				{
					const auto* Current = C->Program ? ById(C->Program->Cues,Edit.Id) : nullptr;
					if (!Current) return;
					const bool bWindow = Type == "Window";
					FString Reason;
					if (!bWindow && !Current->Claim.IsNone()) Reason = TEXT("Clear the claim under Cue routing before changing this window.");
					if (bWindow && Current->Time >= Duration) Reason = TEXT("Move the cue before the end of the take to open a window.");
					if (!Reason.IsEmpty())
					{
						C->Status = Reason;
						C->Rebuild();
						return;
					}
					Edit.Write(TEXT("cue type"),[Type,bWindow,Duration](auto& Item)
					{
						Item.bWindow = bWindow;
						if (Type == "Marker") Item.Trigger = NAME_None;
						if (Type == "Trigger" && Item.Trigger.IsNone()) Item.Trigger = Item.Id;
						if (bWindow && (Item.End <= Item.Time || Item.End > Duration))
							Item.End = FMath::Min(Duration,Item.Time+.1);
					});
				})));
				F.Time(TEXT("At · ms"),&FEAnimCue::Time);
				if (Cue->bWindow) F.Time(TEXT("End · ms"),&FEAnimCue::End);
				if (State && State->Clock == EEAnimClock::Source && State->Rate > 0)
				{
					F.Add(Jump(TEXT("Go to cue"),"flag",[C,Key=State->Id,Time=Cue->Time,Rate=State->Rate,Duration,bLoop]
					{
						const auto* Track = C->Preview->Player.GetTracks().FindByPredicate([Key](const auto& T){ return T.State == Key; });
						if (!Track || C->Preview->Pinned.IsSet()) { C->Status = TEXT("Activate the cue state in the local preview."); return; }
						const double Local = SourceSeconds(Track->Seconds,Duration,bLoop);
						const double At = C->Preview->Seconds + (Time - Local) / Rate;
						if (At < 0. || At > C->Preview->Span)
						{
							C->Status = TEXT("This cue lies outside the current preview span.");
							return;
						}
						C->Preview->Scrub(At);
					}));
				}
				F.Go(TEXT("Check transitions"),"rules");
				F.Begin(TEXT("Take clocks"));
				F.Add(Field(TEXT("World · ms"),WorldTime(C)));
				F.Add(Field(TEXT("Source"),Readout([P=C->Preview,Key=Cue->State,Duration,bLoop]
				{
					const auto* Live = Runtime(*P);
					const auto* T = Live ? Live->GetTracks().FindByPredicate([Key](const auto& R){ return R.State == Key; }) : nullptr;
					return T ? FString::Printf(TEXT("%.0f ms"),SourceSeconds(T->Seconds,Duration,bLoop)*1000.) : FString(TEXT("Inactive"));
				},0xe2e5e9)));
				F.Add(Field(TEXT("Phase"),Readout([P=C->Preview,Key=Cue->State,Duration,bLoop]
				{
					const auto* Live = Runtime(*P);
					const auto* Track = Live ? Live->GetTracks().FindByPredicate([Key](const auto& Row){ return Row.State == Key; }) : nullptr;
					return Track && Duration>0. ? FString::Printf(TEXT("%.0f%%"),SourceSeconds(Track->Seconds,Duration,bLoop)*100./Duration) : FString(TEXT("—"));
				},0xe2e5e9)));
				F.Add(Field(TEXT("Claims"),Readout([P=C->Preview]
				{
					const auto* Live = Runtime(*P);
					return Live && !Live->Claims.IsEmpty() ? FString::JoinBy(Live->Claims,TEXT(", "),[](FName Id){ return Id.ToString(); }) : FString(TEXT("None"));
				})));
				F.Add(Field(TEXT("Active state"),Readout([P=C->Preview]
				{
					const auto* Live = Runtime(*P);
					return Live ? Live->CurrentState().ToString() : FString(TEXT("—"));
				},0xe2e5e9),true));
				F.Begin(TEXT("Interruption preview"));
				F.Add(Field(TEXT("At · ms"),WorldTime(C)));
				TArray<FName> Triggers;
				for (const auto& Rule : Program->Rules) if (!Rule.Trigger.IsNone()) Triggers.AddUnique(Rule.Trigger);
				const bool bHasTriggers = !Triggers.IsEmpty();
				auto Request = Choose(NAME_None,MoveTemp(Triggers),[P=C->Preview](FName Trigger){ P->Issue(Trigger); },false,
					bHasTriggers ? TEXT("Send trigger") : TEXT("No triggers"));
				Request->SetEnabled(TAttribute<bool>::CreateLambda([C,bHasTriggers]{ return bHasTriggers && C->bValid && !C->Preview->Pinned.IsSet(); }));
				Request->SetToolTipText(FText::FromString(TEXT("Send a preview request at this world time. Reset recorded commands in Preview inputs.")));
				F.Add(Field(TEXT("Input"),Request));
				F.Column->AddSlot().AutoHeight().Padding(0,8,0,5)[SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Ink(0xacb6c5))
					.AutoWrapText(true).LineHeightPercentage(1.165f).Text_Lambda([P=C->Preview]
					{
						const auto* Live = Runtime(*P);
						if (Live && !Live->Explanation.IsEmpty()) return FText::FromString(Live->Explanation);
						return FText::FromString(TEXT("Select a trigger to test interruption."));
					})];
				F.Add(Field(TEXT("Last input"),Readout([P=C->Preview]
				{
					if (P->Pinned.IsSet()) return FString(TEXT("Pinned actor"));
					for (int32 I=FMath::Min(P->Cursor,P->Commands.Num())-1; I>=0; --I)
					{
						const auto& Command = P->Commands[I];
						if (!Command.Value.IsSet()) return FString::Printf(TEXT("%s · %.0f ms"),*Command.Name.ToString(),Command.At*1000.);
					}
					return FString(TEXT("None"));
				},0xe2e5e9),true));
				F.Link(TEXT("Replay & compare"),"replay");
				F.Begin(TEXT("Cue routing"),false);
				F.Name(TEXT("State"),&FEAnimCue::State,"States",false);
				F.Name(TEXT("Trigger"),&FEAnimCue::Trigger);
				F.Name(TEXT("Claim"),&FEAnimCue::Claim);
				F.Check(TEXT("Mandatory"),&FEAnimCue::bMandatory);
			}
		}
		else if (C->List == "Constraints")
		{
			if (auto* K = ById(Program->Constraints,C->Id))
			{
				TFields<FEAnimConstraint> F(C,Body,&UEAnimMotionProgram::Constraints,*K);
				F.Begin(TEXT("Joint constraint"));
				F.Name(TEXT("Target joint"),&FEAnimConstraint::Joint,"Joints",false);
				F.Name(TEXT("Driver"),&FEAnimConstraint::Driver,"Joints");
				F.Number(TEXT("Limit · cm"),&FEAnimConstraint::MaxDistance,0.);
				F.Number(TEXT("Priority"),&FEAnimConstraint::Priority);
				F.Begin(TEXT("Shared warp target"));
				F.Axis(TEXT("Target X · cm"),&FEAnimConstraint::Target,0);
				F.Axis(TEXT("Target Y · cm"),&FEAnimConstraint::Target,1);
				F.Axis(TEXT("Target Z · cm"),&FEAnimConstraint::Target,2);
				F.Time(TEXT("Start · ms"),&FEAnimConstraint::WarpStart);
				F.Time(TEXT("End · ms"),&FEAnimConstraint::WarpEnd);
				F.Number(TEXT("Angle · deg"),&FEAnimConstraint::LimitDegrees,0.,180.);
				F.Check(TEXT("Plant"),&FEAnimConstraint::bPlant);
				F.Begin(TEXT("Contact solve"));
				F.Number(TEXT("Iterations"),&FEAnimConstraint::Iterations,1.,16.);
				F.Weight(TEXT("Grip weight"),&FEAnimConstraint::Weight);
				if (C->Rig)
				{
					const int32 Joint = C->Rig->FindJoint(K->Joint);
					F.Add(Field(TEXT("Accepted"),Readout([P=C->Preview,Joint]
					{
						if (!P->Pose.IsValidIndex(Joint)) return FString(TEXT("Unbound"));
						const auto Location = P->Pose[Joint].GetLocation();
						return FString::Printf(TEXT("%.1f, %.1f, %.1f cm"),Location.X,Location.Y,Location.Z);
					})));
					F.Add(Field(TEXT("Residual"),Readout([P=C->Preview,Joint,Key=K->Id]
					{
						const auto* Contact = P->Program ? ById(P->Program->Constraints,Key) : nullptr;
						if (!Contact || !P->Pose.IsValidIndex(Joint)) return FString(TEXT("Unbound"));
						return FString::Printf(TEXT("%.1f cm"),FVector::Distance(P->Pose[Joint].GetLocation(),P->Goal(*Contact)));
					},0xe2e5e9)));
				}
				F.Enum(TEXT("Deadline"),&FEAnimConstraint::Deadline);
				F.Go(TEXT("Action timeline"),"time");
			}
		}
		else if (C->List == "Roles")
		{
			if (auto* Role = ById(Program->Roles,C->Id))
			{
				TFields<FEAnimSceneRole> F(C,Body,&UEAnimMotionProgram::Roles,*Role);
				F.Begin(TEXT("Role binding"));
				F.Name(TEXT("State"),&FEAnimSceneRole::State,"States",false);
				F.Name(TEXT("Variant"),&FEAnimSceneRole::Variant);
				F.Name(TEXT("Socket"),&FEAnimSceneRole::Socket,"Sockets");
				F.Name(TEXT("Claim"),&FEAnimSceneRole::Claim);
				F.Check(TEXT("Required"),&FEAnimSceneRole::bRequired);
				F.Add(Field(TEXT("Admission"),Readout([P=C->Preview,Id=Role->Id,bRequired=Role->bRequired]() -> FString
				{
					if (!bRequired && P->Omitted.Contains(Id)) return TEXT("Omitted");
					if (P->Pinned.IsSet()) return TEXT("Pinned actor");
					if (!P->bShowRoles) return TEXT("Inactive");
					return P->Participants.Contains(Id) ? TEXT("Admitted") : TEXT("Not admitted");
				},0xe2e5e9),true));
				F.Begin(TEXT("Shared markers"));
				const auto* Source = ById(Program->States,Role->State);
				const auto* Take = Source && C->Bank ? C->Bank->FindTake(Source->Clip) : nullptr;
				TArray<FName> Markers;
				if (Take) for (const auto& Marker : Take->Markers) if (!Marker.Id.IsNone()) Markers.AddUnique(Marker.Id);
				const auto* Bound = Take ? ById(Take->Markers,Role->Marker) : nullptr;
				if (Bound)
				{
					auto Inspect = Jump(FString::Printf(TEXT("%.0f ms"),Role->Beat*1000.),"bank",[C,TakeId=Take->Id,Key=Bound->Id]
					{
						if (!C->Bank || !C->Bank->FindTake(TakeId)) return;
						C->TakeMarkers.Add(TakeId,Key);
						C->Navigate("bank");
						C->Select("Takes",TakeId);
					},FString(),false,TEXT("Edit this marker's time on its source take."));
					F.Add(Field(TEXT("Beat · ms"),SNew(SBox).HeightOverride(28)[SNew(SBorder)
						.BorderImage(&StudioTools::ChoiceStyle()->Normal).Padding(0)[Inspect]]));
				}
				else F.Time(TEXT("Beat · ms"),&FEAnimSceneRole::Beat);
				F.Add(Field(TEXT("Marker"),Choose(Role->Marker,MoveTemp(Markers),[C,Edit=F.Edit](FName Id)
				{
					// Scene admission requires the selected role's local beat to match the source marker.
					const auto* Current = C->Program ? ById(C->Program->Roles,Edit.Id) : nullptr;
					const auto* State = Current ? ById(C->Program->States,Current->State) : nullptr;
					const auto* Clip = State && C->Bank ? C->Bank->FindTake(State->Clip) : nullptr;
					const auto* Marker = Clip ? ById(Clip->Markers,Id) : nullptr;
					if (!Current || (!Marker && !Id.IsNone())) return;
					const double Beat = Marker ? Marker->Time : Current->Beat;
					if (Current->Marker == Id && Current->Beat == Beat) return;
					Edit.Write(TEXT("scene marker"),[Id,Beat](auto& Item){ Item.Marker=Id; Item.Beat=Beat; });
				},true)));
				// The scene clock transfers at the first admitted participant's beat. A
				// recipient's own clip may cross its matching marker at a different time.
				const auto* Giver = Program->Roles.FindByPredicate([P=C->Preview](const auto& R){ return R.bRequired || !P->Omitted.Contains(R.Id); });
				if (Giver)
				{
					const double Handoff = Giver->Beat;
					const auto End = C->Preview->SceneEnd(Handoff);
					F.Add(Field(TEXT("Branch"),Choose(End ? FName("Cancel") : FName("Continue"),{"Continue","Cancel"},[C,Handoff](FName Branch)
					{
						if ((Branch == "Cancel") == C->Preview->bCancelScene) return;
						CancelScene(*C,Branch == "Cancel" ? TOptional<double>(C->Preview->CancelAt.Get(Handoff)) : TOptional<double>());
					})));
					if (End) F.Add(Field(TEXT("Cancel · ms"),Numeric(*End*1000.,[C](double Ms){ CancelScene(*C,Ms*.001); },0.,C->Preview->Span*1000.)));
					auto Beats = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4,4));
					for (double Delta : {-0.001,0.,0.001})
					{
						const double At = Handoff+Delta;
						Beats->AddSlot()[SNew(SBox).HeightOverride(29)
							[SNew(SButton).ButtonStyle(ButtonStyle(3)).ContentPadding(FMargin(8,2))
								.ToolTipText(FText::FromString(TEXT("Cancel the scene at this time and look at that moment.")))
								.IsEnabled_Lambda([C,At]{ return C->bValid && !C->Preview->Pinned.IsSet() && At >= 0. && At <= C->Preview->Span; })
								.OnClicked_Lambda([C,At]{ CancelScene(*C,At,true); return FReply::Handled(); })
								[Label(FString::Printf(TEXT("%.0f ms"),At*1000.))]]];
					}
					F.Add(Beats);
					auto Resume = Jump(TEXT("Continue"),"undo",[C]{ CancelScene(*C,{}); },FString(),false,TEXT("Clear the cancellation."));
					Resume->SetEnabled(End.IsSet());
					F.Add(Resume);
					F.Column->AddSlot().AutoHeight().Padding(0,8,0,5)[SNew(STextBlock).Font(Font()).ColorAndOpacity(Ink(0xacb6c5))
						.AutoWrapText(true).LineHeightPercentage(1.165f).Text_Lambda([P=C->Preview,Expected=ExpectedTransfers(*C,Handoff)]
						{
							return FText::FromString(FString::Printf(TEXT("Test a cancellation before, on or after the giver’s transfer beat. Expected final transfers · %d. Current owner · %s"),
								Expected,P->SceneOwner.IsNone() ? TEXT("—") : *P->SceneOwner.ToString()));
						})];
				}
				F.Link(TEXT("Network replay"),"net");
				F.Begin(TEXT("Role options"),false);
				F.Check(TEXT("Align socket"),&FEAnimSceneRole::bAlignSocket);
				if (!Role->bRequired && !C->Preview->Pinned.IsSet())
				{
					F.Add(Field(TEXT("Include role"),SNew(SCheckBox).Style(CheckStyle())
						.IsChecked_Lambda([P=C->Preview,Key=Role->Id]{ return P->Omitted.Contains(Key) ? ECheckBoxState::Unchecked : ECheckBoxState::Checked; })
						.OnCheckStateChanged_Lambda([C,Key=Role->Id](ECheckBoxState State)
						{
							if (State == ECheckBoxState::Checked) C->Preview->Omitted.Remove(Key);
							else C->Preview->Omitted.Add(Key);
							// The shared clock ends with the last admitted take.
							C->Select(C->List,C->Id);
						})));
				}
			}
		}
		else if (C->List == "Bodies")
		{
			if (const auto* B = ById(Program->Bodies,C->Id))
			{
				TFields<FEAnimBody> F(C,Body,&UEAnimMotionProgram::Bodies,*B);
				F.Begin(TEXT("Body properties"));
				F.Name(TEXT("Joint"),&FEAnimBody::Joint,"Joints",false);
				F.Add(Field(TEXT("Shape"),Choose(FName(*ShapeName(B->Shape)),{"Box","Capsule","Sphere"},[C,Edit=F.Edit](FName Choice)
				{
					const auto* Existing = C->Program ? ById(C->Program->Bodies,Edit.Id) : nullptr;
					const auto Next = EEAnimShape(StaticEnum<EEAnimShape>()->GetValueByNameString(Choice.ToString()));
					if (Existing && Existing->Shape != Next) Edit.Write(TEXT("body shape"),[Next](auto& Row){ SetShape(Row,Next); });
				})));
				F.Number(TEXT("Mass · kg"),&FEAnimBody::Mass,.001);
				F.Show(TEXT("Constraint"),B->bRoot ? TEXT("Root") : B->Parent.ToString(),0xe2e5e9,B->bRoot);
				if (!B->bRoot)
				{
					F.Name(TEXT("Parent"),&FEAnimBody::Parent,"Bodies");
					F.Number(TEXT("Limit · deg"),&FEAnimBody::LimitDegrees,0.,180.);
				}
				HandoffFields(F,C);
				RecoveryFields(F,C);
				double StanceTime = 0.;
				if (const auto* Source = C->Preview->ImpactSource(StanceTime); Source && !C->Preview->Pinned.IsSet() && C->bSequence)
				{
					F.Begin(TEXT("Impact pose"),false);
					F.Add(Field(TEXT("Start from"),Choose(C->Preview->bUseImpactMarker ? FName("Marker") : FName("Bind pose"),
						{"Marker","Bind pose"},[C](FName Choice)
						{
							C->Preview->EndFall();
							C->Preview->bUseImpactMarker = Choice == "Marker";
							if (C->UpdateImpact) C->UpdateImpact();
						})));
					F.Show(TEXT("Take"),Source->Id.ToString());
					F.Show(TEXT("Impact stance"),FString::Printf(TEXT("%.1f ms"),1000.*StanceTime));
					F.Go(TEXT("Edit take"),"bank","Takes",Source->Id);
				}
				F.Begin(TEXT("Collision"),false);
				F.Name(TEXT("Profile"),&FEAnimBody::CollisionProfile);
				if (B->Shape == EEAnimShape::Box)
					for (int32 Axis = 0; Axis < 3; ++Axis)
						F.Add(Field(Axis == 0 ? TEXT("Extent X · cm") : Axis == 1 ? TEXT("Extent Y · cm") : TEXT("Extent Z · cm"),
							Numeric(B->Extent[Axis],[Change=F.Edit,Axis](double Size)
							{
								Change.Write(TEXT("box extent"),[Axis,Size](auto& Row){ Row.Extent[Axis] = Size; });
							},.001,1.e8)));
				else
				{
					const bool bCapsule = B->Shape == EEAnimShape::Capsule;
					F.Add(Field(TEXT("Radius · cm"),Numeric(B->Radius(),[Change=F.Edit,bCapsule](double Size)
					{
						Change.Write(TEXT("body radius"),[Size,bCapsule](auto& Row)
						{
							// The caps are half spheres, so a capsule is never shorter than it is wide.
							const int32 Axis = Row.LongAxis();
							const double Long = bCapsule ? FMath::Max(Size,Row.Extent[Axis]) : Size;
							Row.Extent = FVector(Size);
							Row.Extent[Axis] = Long;
						});
					},.001,1.e8)));
					if (bCapsule) F.Add(Field(TEXT("Half length · cm"),Numeric(B->Extent[B->LongAxis()],[Change=F.Edit](double Size)
					{
						Change.Write(TEXT("capsule length"),[Size](auto& Row){ Row.Extent[Row.LongAxis()] = FMath::Max(Size,Row.Radius()); });
					},.001,1.e8)));
				}
				F.Axis(TEXT("Pivot X · cm"),&FEAnimBody::Pivot,0);
				F.Axis(TEXT("Pivot Y · cm"),&FEAnimBody::Pivot,1);
				F.Axis(TEXT("Pivot Z · cm"),&FEAnimBody::Pivot,2);
			}
		}
		else if (C->List == "Channels")
		{
			if (const auto* Channel = ById(Program->Channels,C->Id))
			{
				TFields<FEAnimChannel> F(C,Body,&UEAnimMotionProgram::Channels,*Channel);
				F.Begin(TEXT("Channel binding"));
				F.Enum(TEXT("Type"),&FEAnimChannel::Type);
				if (!Channel->Joint.IsNone()) F.Name(TEXT("Target"),&FEAnimChannel::Joint,"Joints");
				if (!Channel->Shape.IsNone()) F.Name(TEXT("Shape"),&FEAnimChannel::Shape);
				if (!Channel->Parameter.IsNone()) F.Name(TEXT("Parameter"),&FEAnimChannel::Parameter);
				if (!Channel->Head.IsNone() && !C->Preview->Pinned.IsSet())
				{
					F.Add(Field(TEXT("Weight"),Fraction(FaceChannelValue(*C->Preview,Channel->Id),
						[P=C->Preview,Head=Channel->Head,Semantic=Channel->InputName()](float Value){ P->Issue(Semantic,Value,Head); },
						[P=C->Preview,Key=Channel->Id]{ return FaceChannelValue(*P,Key); }),true));
				}
				else F.Add(Field(TEXT("Weight"),Readout([P=C->Preview,Key=Channel->Id]
				{
					return FString::Printf(TEXT("%.0f%%"),100.f*FaceChannelValue(*P,Key));
				})));
				F.Begin(TEXT("Inputs"));
				TArray<FName> Heads;
				for (const auto& Item : Program->Channels) if (!Item.Head.IsNone()) Heads.AddUnique(Item.Head);
				const bool bHeadChoice = Heads.Num() > 1 || (!Heads.IsEmpty() && Channel->Head.IsNone());
				if (bHeadChoice)
					F.Add(Field(TEXT("Head"),Choose(Channel->Head,MoveTemp(Heads),F.Edit.Set(TEXT("channel head"),&FEAnimChannel::Head))));
				else F.Name(TEXT("Head"),&FEAnimChannel::Head);
				const FName Head = Channel->Head;
				const FName Semantic = Channel->InputName();
				auto Source = Readout([P=C->Preview,Head,Semantic,Age=Channel->MaxAge,Fade=Channel->FadeSeconds]() -> FString
				{
					const auto* Live = Runtime(*P);
					const auto* Face = Live ? Live->GetFace() : nullptr;
					if (P->Pinned.IsSet()) return TEXT("Pinned actor");
					if (!Face || Face->Head != Head) return TEXT("Inactive");
					const auto* Input = Face->Controls.Find(Semantic);
					if (!Input || Face->Clock < Input->Time || Face->Clock-Input->Time > Age+Fade) return TEXT("Authored");
					return Face->Clock-Input->Time <= Age ? TEXT("Preview input") : TEXT("Fading");
				},0xe2e5e9);
				if (Head.IsNone() || C->Preview->Pinned.IsSet()) F.Add(Field(TEXT("Provider"),Source));
				else
				{
					auto Providers = SNew(SComboButton).ButtonStyle(StudioTools::ChoiceStyle()).ContentPadding(FMargin(10,0,4,0))
						.ForegroundColor(Ink(0xe2e5e9))
						.OnGetMenuContent_Lambda([C,Head,Semantic,Key=Channel->Id]()
						{
							FMenuBuilder Menu(true,nullptr);
							Menu.AddMenuEntry(FText::FromString(TEXT("Use current weight")),FText::FromString(TEXT("Submit this channel at the preview clock.")),FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([C,Head,Semantic,Key]
								{
									if (C->Id != Key || C->Screen != "face" || C->Preview->Pinned.IsSet()) return;
									C->Preview->Issue(Semantic,FaceChannelValue(*C->Preview,Key),Head);
								})));
							Menu.AddMenuEntry(FText::FromString(TEXT("Clear channel inputs")),FText::FromString(TEXT("Remove preview commands for this head and semantic through the playhead. Keep future commands and the authored curve.")),FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([C,Head,Semantic,Key]
								{
									auto& P = C->Preview.Get();
									if (C->Id != Key || C->Screen != "face" || P.Pinned.IsSet()) return;
									const int32 Removed = P.Commands.RemoveAll([Head,Semantic,At=P.Seconds](const auto& Input)
									{
										return Input.At <= At && Input.Head == Head && Input.Name == Semantic;
									});
									if (!Removed) return;
									const bool bResume = P.bPlaying;
									P.Scrub(P.Seconds);
									P.bPlaying = bResume;
									C->Rebuild();
								})));
							return Menu.MakeWidget();
						}).ButtonContent()[Source];
					F.Add(Field(TEXT("Provider"),SNew(SBox).HeightOverride(28)[Providers]));
				}
				F.Add(Field(TEXT("Output"),Readout([P=C->Preview,Key=Channel->Id]
				{
					return FString::Printf(TEXT("%.0f%%"),FaceChannelValue(*P,Key)*100.f);
				},0xe2e5e9),true));
				F.Begin(TEXT("Morph layout"));
				F.Add(Field(TEXT("Active channels"),Readout([P=C->Preview,Head=Channel->Head]
				{
					int32 Active = 0;
					if (P->Program)
						for (const auto& Row : P->Program->Channels)
							if (Row.Head == Head && FaceChannelValue(*P,Row.Id)>UE_SMALL_NUMBER) ++Active;
					return FString::FromInt(Active);
				},0xe2e5e9)));
				int32 Count = 0;
				for (const auto& Row : Program->Channels) if (Row.Head == Channel->Head) ++Count;
				F.Show(TEXT("Head channels"),FString::FromInt(Count));
				F.Note(TEXT("Weight sends a preview input to this head. Use Provider to clear the channel or let its authored curve resume after the input fades."));
				F.Begin(TEXT("Routing & fallback"),false);
				if (bHeadChoice) F.Name(TEXT("Head name"),&FEAnimChannel::Head);
				F.Name(TEXT("Semantic"),&FEAnimChannel::Semantic);
				if (Channel->Joint.IsNone()) F.Name(TEXT("Joint"),&FEAnimChannel::Joint,"Joints");
				if (Channel->Shape.IsNone()) F.Name(TEXT("Shape"),&FEAnimChannel::Shape);
				if (Channel->Parameter.IsNone()) F.Name(TEXT("Parameter"),&FEAnimChannel::Parameter);
				F.Weight(TEXT("Fallback"),&FEAnimChannel::Fallback);
				F.Number(TEXT("Age · ms"),&FEAnimChannel::MaxAge,0.,1.e8,1000.);
				F.Number(TEXT("Fade · ms"),&FEAnimChannel::FadeSeconds,0.,1.e8,1000.);
				F.Note(TEXT("Edit the authored source curve and rotation axis under Advanced properties."));
			}
		}
		else if (C->List == "Garments")
		{
			if (auto* Garment = ById(Program->Garments,C->Id))
			{
				TFields<FEAnimGarment> F(C,Body,&UEAnimMotionProgram::Garments,*Garment);
				F.Begin(TEXT("Binding"));
				F.Name(TEXT("Driver"),&FEAnimGarment::Driver,"Joints");
				const int32 PinIndex = Garment->Pins.IsEmpty() ? INDEX_NONE :
					FMath::Max(0,Garment->Pins.IndexOfByPredicate([C](const auto& P){ return P.Vertex == C->ClothVertex; }));
				if (PinIndex != INDEX_NONE)
				{
					// Adjust one pin only. Zero weight makes it free while preserving
					// the driver and bind-space offset for a later reattachment.
					const auto& Pin = Garment->Pins[PinIndex];
					const int32 Vertex = Pin.Vertex;
					auto SetInfluence = [Edit=F.Edit,Vertex](float Weight)
					{
						Edit.Write(TEXT("pin influence"),[Vertex,Weight](auto& G)
						{
							if (auto* P = G.Pins.FindByPredicate([Vertex](const auto& Item){ return Item.Vertex == Vertex; })) P->Weight = Weight;
						});
					};
					const FName Policy = Pin.Weight >= 1.f ? FName("Pinned") : Pin.Weight <= 0.f ? FName("Free") : FName("Weighted");
					auto Control = Choose(Policy,{"Pinned","Free"},[SetInfluence,Policy](FName Name)
					{
						if (Name != Policy) SetInfluence(Name == "Pinned" ? 1.f : 0.f);
					});
					const FText Hint = FText::FromString(FString::Printf(TEXT("Vertex %d · %s. Set a fractional influence for a weighted pin."),Vertex,*Pin.Driver.ToString()));
					Control->SetToolTipText(Hint);
					F.Add(Field(TEXT("Policy"),Control));
					auto Influence = Fraction(Pin.Weight,SetInfluence);
					Influence->SetToolTipText(Hint);
					F.Add(Field(TEXT("Influence"),Influence,true));
				}
				else
				{
					F.Show(TEXT("Policy"),TEXT("Free"));
					F.Weight(TEXT("Stiffness"),&FEAnimGarment::Stiffness);
				}
				F.Begin(TEXT("Solver"));
				F.Show(TEXT("Provider"),TEXT("Extended Animation"));
				F.Show(TEXT("Pinned points"),FString::FromInt(Garment->Pins.Num()));
				if (!C->Preview->Pinned.IsSet())
				{
					auto Wind = Fraction(C->Preview->Wind,[C](float Value)
					{
						auto& P = C->Preview.Get();
						if (C->Screen != "cloth" || P.Pinned.IsSet()) return;
						P.Wind=Value;
						const bool bResume=P.bPlaying;
						P.Scrub(P.Seconds);
						P.bPlaying=bResume;
						C->Rebuild();
					});
					Wind->SetToolTipText(FText::FromString(TEXT("Preview wind acceleration on the selected garment, up to 12 m/s² along −X.")));
					F.Add(Field(TEXT("Wind"),Wind));
				}
				F.Number(TEXT("Render LOD"),&FEAnimGarment::RenderLOD,0.);
				F.Add(Field(TEXT("On teleport"),Choose(Garment->bResetOnTeleport ? FName("Reset") : FName("Transfer"),
					{"Reset","Transfer"},[Edit=F.Edit,bReset=Garment->bResetOnTeleport](FName Mode)
					{
						if (bReset != (Mode == "Reset")) Edit.Set(TEXT("teleport history"),&FEAnimGarment::bResetOnTeleport)(Mode == "Reset");
					}),true));
				F.Begin(TEXT("Mapping diagnostics"));
				auto Fabric = [P=C->Preview,Key=Garment->Id](int32 Mode) -> FString
				{
					const auto* Sample = P->Garments.Find(Key);
					if (!Sample || !Sample->Failure.IsNone() || Sample->Current.IsEmpty()) return TEXT("No sample");
					if (Mode == 2) return Sample->bReseeded ? TEXT("Reseeded") : Sample->bTransported ? TEXT("Transferred") : TEXT("Preserved");
					return FString::Printf(TEXT("%.2f cm"),Mode == 0 ? Sample->StretchCm : Sample->PenetrationCm);
				};
				// Measure actual seam ratios against the driver's scaled rest
				// vectors, retaining absolute solver error under Render map.
				auto Stretch = Readout([P=C->Preview,Key=Garment->Id]() -> FString
				{
					const auto* Sample = P->Garments.Find(Key);
					const auto* Binding = P->Program ? ById(P->Program->Garments,Key) : nullptr;
					if (!Sample || !Binding || !P->Rig || !Sample->Failure.IsNone() || Sample->Current.IsEmpty()) return TEXT("No sample");
					const int32 Joint = P->Rig->FindJoint(Binding->Driver);
					if (!Binding->Driver.IsNone() && !P->Pose.IsValidIndex(Joint)) return TEXT("Unbound");
					const FTransform Frame = P->Pose.IsValidIndex(Joint) ? P->Pose[Joint] : FTransform::Identity;
					double Longest = -1.;
					for (const auto& Seam : Binding->Seams)
					{
						if (!Binding->Rest.IsValidIndex(Seam.X) || !Binding->Rest.IsValidIndex(Seam.Y) ||
							!Sample->Current.IsValidIndex(Seam.X) || !Sample->Current.IsValidIndex(Seam.Y)) continue;
						const double Length = Frame.TransformVector(Binding->Rest[Seam.Y]-Binding->Rest[Seam.X]).Size();
						if (Length > UE_SMALL_NUMBER)
							Longest = FMath::Max(Longest,FVector::Distance(Sample->Current[Seam.X],Sample->Current[Seam.Y])/Length);
					}
					return Longest < 0 ? FString(TEXT("No seams")) : FString::Printf(TEXT("%.2f × rest"),Longest);
				},0xe2e5e9);
				Stretch->SetToolTipText(FText::FromString(TEXT("Largest current seam length divided by its rest length in the driver frame.")));
				F.Add(Field(TEXT("Stretch"),Stretch));
				F.Add(Field(TEXT("Penetration"),Readout([Fabric]{ return Fabric(1); },0xe2e5e9)));
				F.Add(Field(TEXT("History"),Readout([Fabric]{ return Fabric(2); },0xe2e5e9)));
				if (PinIndex != INDEX_NONE)
					F.Note(FString::Printf(TEXT("Editing pin %d. Click a vertex to toggle its pin. Shift-click another pin to edit its influence and driver."),Garment->Pins[PinIndex].Vertex));
				else F.Note(TEXT("Click a vertex to add a pin. Shift-click a pin to select its influence and driver."));
				F.Link(TEXT("Renderer & pages"),"render");
				if (!Garment->Pins.IsEmpty())
				{
					F.Begin(TEXT("Pin binding"));
					const auto& Pin = Garment->Pins[PinIndex];
					const int32 Vertex = Pin.Vertex;
					const FName Key = Garment->Id;
					TArray<FName> Vertices;
					Vertices.Reserve(Garment->Pins.Num());
					for (const auto& Binding : Garment->Pins) Vertices.Emplace(*FString::FromInt(Binding.Vertex));
					F.Add(Field(TEXT("Vertex"),Choose(Vertices[PinIndex],Vertices,[C,Key](FName Name)
					{
						if (C->Id != Key || C->Screen != "cloth") return;
						C->ClothVertex = FCString::Atoi(*Name.ToString());
						C->Rebuild();
					})));
					if (C->Rig)
					{
						F.Add(Field(TEXT("Driver"),Choose(Pin.Driver,EAnimEditor::Ids(C->Rig,"Joints"),[C,Key,Vertex,Owner=TWeakObjectPtr<UEAnimMotionProgram>(Program)](FName Driver)
						{
							if (!Owner.IsValid() || Owner.Get() != C->Program || C->Id != Key || C->Screen != "cloth") return;
							const auto* G = ById(C->Program->Garments,Key);
							const int32 Index = G ? G->Pins.IndexOfByPredicate([Vertex](const auto& P){ return P.Vertex == Vertex; }) : INDEX_NONE;
							if (Index >= 0 && EAnimEditor::RebindPin(*C->Program,Key,Index,Driver)) C->Refresh();
							else C->Status = TEXT("The pin requires a valid rest vertex and joint transform.");
						})));
					}
					F.Show(TEXT("Offset · cm"),Pin.Offset.ToCompactString());
				}
				F.Begin(TEXT("Render map"),false);
				if (PinIndex != INDEX_NONE) F.Weight(TEXT("Stiffness"),&FEAnimGarment::Stiffness);
				F.Show(TEXT("Colliders"),FString::FromInt(Garment->Colliders.Num()));
				F.Add(Field(TEXT("Seam error"),Readout([Fabric]{ return Fabric(0); },0xe2e5e9)));
				F.Show(TEXT("Vertices"),FString::FromInt(Garment->Rest.Num()));
				F.Show(TEXT("Triangles"),FString::FromInt(Garment->Triangles.Num()));
				F.Show(TEXT("Render map"),Garment->ValidateRenderMap() ? TEXT("Valid") : TEXT("Invalid"));
			}
		}
	}

	static void ProviderSetup(FContext C,TSharedRef<SVerticalBox> Body)
	{
		if (!C->Program) return;
		const FName Screen = C->Screen;
		if (Screen != "ik" && Screen != "scene" && Screen != "physics" && Screen != "face" && Screen != "cloth") return;
		FFields F(C,Body);
		auto AddRecord = [&](const FString& Caption)
		{
			F.Add(Jump(Caption,"plus",[C]{ C->Edit(EChange::Add); },FString(),true));
		};
		auto Joint = [&](const FString& Caption)
		{
			if (!C->Rig || C->Rig->Joints.IsEmpty()) { F.Note(TEXT("Bind a source rig to inspect joints.")); return; }
			const int32 Index = FMath::Clamp(C->Joint,0,C->Rig->Joints.Num()-1);
			const auto& J = C->Rig->Joints[Index];
			F.Add(Field(Caption,Choose(J.Id,EAnimEditor::Ids(C->Rig,"Joints"),[C](FName Name)
			{
				if (!C->Rig) return;
				C->Joint = C->Preview->InspectJoint = C->Rig->FindJoint(Name);
				C->Rebuild();
			})));
			F.Show(TEXT("Parent"),C->Rig->Joints.IsValidIndex(J.Parent) ? C->Rig->Joints[J.Parent].Id.ToString() : TEXT("None"));
			F.Go(TEXT("Inspect joint"),"rig","Joints",J.Id);
		};
		if (Screen == "ik")
		{
			F.Begin(TEXT("Joint constraint"));
			Joint(TEXT("Preview joint"));
			AddRecord(TEXT("Add constraint"));
			F.Begin(TEXT("Source pose"));
			for (int32 Axis=0; Axis<3; ++Axis)
			{
				F.Add(Field(Axis==0 ? TEXT("X · cm") : Axis==1 ? TEXT("Y · cm") : TEXT("Z · cm"),Readout([C,Axis]
				{
					return C->Preview->Pose.IsValidIndex(C->Joint) ? FString::Printf(TEXT("%.2f"),C->Preview->Pose[C->Joint].GetLocation()[Axis]) : FString(TEXT("—"));
				})));
			}
			F.Note(TEXT("The plot shows the current pose at selection time. Bind a constraint to edit its target and compare the requested and solved paths."));
			F.Go(TEXT("Action timeline"),"time");
		}
		else if (Screen == "scene")
		{
			F.Begin(TEXT("Role binding"));
			F.Show(TEXT("Roles"),FString::FromInt(C->Program->Roles.Num()));
			if (C->Rig)
			{
				F.Show(TEXT("Sockets"),FString::FromInt(C->Rig->Sockets.Num()));
				F.Go(TEXT("Edit sockets"),"rig","Sockets");
			}
			AddRecord(TEXT("Add role"));
			F.Begin(TEXT("Shared markers"));
			F.Note(TEXT("Choose each participant’s state, socket and claim, then set the source beat for the handoff."));
			F.Go(TEXT("Motion bank"),"bank");
			F.Go(TEXT("Network replay"),"net");
		}
		else if (Screen == "physics")
		{
			F.Begin(TEXT("Body properties"));
			const auto Fit = C->Rig ? FitBodies(*C->Rig) : TArray<FEAnimBody>();
			if (const auto* B = Fit.FindByPredicate([C](const auto& R){ return C->Rig->FindJoint(R.Joint)==C->Joint; }))
			{
				F.Show(TEXT("Joint"),B->Joint.ToString());
				F.Show(TEXT("Shape"),TEXT("Box · proposed"));
				F.Show(TEXT("Mass · kg"),FString::Printf(TEXT("%.2f"),B->Mass));
				F.Show(TEXT("Constraint"),B->bRoot ? TEXT("Root") : B->Parent.ToString());
			}
			else
			{
				Joint(TEXT("Preview joint"));
				AddRecord(TEXT("Add body"));
			}
			HandoffFields(F,C);
			RecoveryFields(F,C);
		}
		else if (Screen == "face")
		{
			F.Begin(TEXT("Channel binding"));
			Joint(TEXT("Preview joint"));
			AddRecord(TEXT("Add channel"));
			F.Begin(TEXT("Inputs"));
			F.Show(TEXT("Controls"),FString::FromInt(C->Program->Inputs.Num()));
			F.Go(TEXT("Program inputs"),"graph","Inputs");
			F.Begin(TEXT("Morph layout"));
			F.Show(TEXT("Channels"),FString::FromInt(C->Program->Channels.Num()));
			F.Note(TEXT("Assign a head and semantic input to drive a joint, shape or material parameter."));
			F.Go(TEXT("Parts & materials"),"parts");
		}
		else
		{
			F.Begin(TEXT("Binding"));
			Joint(TEXT("Preview joint"));
			AddRecord(TEXT("Add cloth binding"));
			F.Begin(TEXT("Solver"));
			F.Note(TEXT("Choose a driver and define rest vertices, seams and triangles. Select vertices in the pin map to anchor them."));
			F.Begin(TEXT("Mapping diagnostics"));
			F.Show(TEXT("Garments"),FString::FromInt(C->Program->Garments.Num()));
			F.Go(TEXT("Renderer & pages"),"render");
		}
	}

}

// Numeric sliders share the same track, thumb and keyboard step in the
// authoring and profiling panels. Only commit a panel rebuild after a drag.
TSharedRef<SWidget> EAnimStudio::IntegerSlider(int32 Value,int32 Low,int32 High,TFunction<void(int32)> Change,
	TFunction<void()> Finish,const FString& Tip)
{
	check(High>Low);
	const auto Ratio=MakeShared<float>(float(FMath::Clamp(Value,Low,High)-Low)/float(High-Low));
	auto Capturing=MakeShared<bool>(false);
	auto End=[Capturing,Finish]
	{
		*Capturing=false;
		if (Finish) Finish();
	};
	auto Slider=SNew(SSlider).IndentHandle(false).Style(InspectorPrivate::RangeStyle()).MinValue(float(Low)).MaxValue(float(High))
		.Value(float(Value)).StepSize(1.f).MouseUsesStep(true).SliderHandleColor(Ink(0x53dec1))
		.ToolTipText(FText::FromString(Tip))
		.OnMouseCaptureBegin_Lambda([Capturing]{ *Capturing=true; })
		.OnControllerCaptureBegin_Lambda([Capturing]{ *Capturing=true; })
		.OnControllerCaptureEnd_Lambda(End).OnMouseCaptureEnd_Lambda(End)
		.OnValueChanged_Lambda([Change,Ratio,Capturing,Finish,Low,High](float New)
		{
			const int32 Next=FMath::Clamp(FMath::RoundToInt(New),Low,High);
			*Ratio=float(Next-Low)/float(High-Low);
			Change(Next);
			if (!*Capturing && Finish) Finish();
		});
	return InspectorPrivate::WeightTrack(Slider,Ratio);
}

TSharedRef<SWidget> SEAnimStudio::Inspector()
{
	using namespace EAnimStudio;
	using namespace EAnimStudio::InspectorPrivate;
	auto Context = C;
	auto* Program = Context->Program;
	const FName List = Context->List, Id = Context->Id;
	const bool bGraph = Context->Screen == "graph";
	const auto* State = Program && List == "States" ? ById(Program->States,Id) : nullptr;
	const auto* Rule = Program && List == "Rules" ? ById(Program->Rules,Id) : nullptr;
	auto Panel = SNew(SVerticalBox);
	auto Info = Button(TEXT(""),[this]{ Guide(); },false,TEXT("Open the screen guide"),"info");
	Panel->AddSlot().AutoHeight()[PanelTitle("detail",TEXT("Details"),Info)];
	if (!Context->Asset)
	{
		Panel->AddSlot().AutoHeight().Padding(13)[Heading(Context->Screen,Title(Context->Screen).ToString(),TEXT("No linked asset"))];
		Panel->AddSlot().AutoHeight().HAlign(HAlign_Center)[Button(TEXT("Open asset"),Context->Pick,true,FString(),"folder")];
		return Box(0x1e2126,Panel);
	}

	auto Body = SNew(SVerticalBox);
	const bool bSelected = !List.IsNone() && !Id.IsNone();
	FString Caption = bSelected ? Id.ToString() : Context->Asset->GetName();
	FString Description = List.IsNone() ? Title(Context->Screen).ToString() : List.ToString();
	if (bSelected && Context->Asset == Context->Rig && List == "Roles")
	{
		if (const auto* Binding = ById(Context->Rig->Roles,Id)) Description = TEXT("Joint binding · ") + Binding->Joint.ToString();
	}
	if (bSelected && Context->Asset == Context->Bank && List == "Takes")
	{
		if (const auto* Take = ById(Context->Bank->Takes,Id)) Description = FString::Printf(TEXT("Take · %.0f ms"),Take->Duration*1000.);
	}
	if (bSelected && Program && Context->Asset == Program)
	{
		if (List == "Layers")
		{
			if (const auto* Layer = ById(Program->Layers,Id))
				Description = ModeName(Layer->Mode) + TEXT(" · ") +
					(Layer->Mask.IsNone() ? FString(TEXT("Full body")) : Layer->Mask.ToString());
		}
		else if (List == "Masks")
		{
			if (const auto* Mask = ById(Program->Masks,Id))
				Description = FString::Printf(TEXT("Joint mask · %d weights"),Mask->Weights.Num());
		}
		else if (List == "Cues")
		{
			if (const auto* Cue = ById(Program->Cues,Id)) Description = TEXT("Preview cue · ") + Cue->State.ToString();
		}
		else if (List == "Constraints")
		{
			if (const auto* Constraint = ById(Program->Constraints,Id)) Description = TEXT("Constraint · ") + Constraint->Joint.ToString();
		}
		else if (List == "Roles")
		{
			if (const auto* Role = ById(Program->Roles,Id)) Description = TEXT("Scene role · ") + Role->State.ToString();
		}
		else if (List == "Channels")
		{
			if (const auto* Channel = ById(Program->Channels,Id))
			{
				const FName Target = !Channel->Joint.IsNone() ? Channel->Joint : !Channel->Shape.IsNone() ? Channel->Shape : Channel->Parameter;
				Description = TEXT("Face channel · ") + (Target.IsNone() ? Channel->InputName() : Target).ToString();
			}
		}
		else if (List == "Garments")
		{
			if (const auto* Garment = ById(Program->Garments,Id)) Description = TEXT("Cloth binding · ") + Garment->Driver.ToString();
		}
	}
	if (List == "Parts" && Context->Bank && bSelected)
	{
		const auto* Slot = ById(Context->Bank->Parts,Id);
		if (const auto* Part = Slot ? Slot->Part.Get() : nullptr)
		{
			const FName Key = SelectedSection(*Context,Id,*Part);
			if (!Key.IsNone())
			{
				Caption = Key.ToString();
				Description = TEXT("Part · ") + Id.ToString();
			}
		}
	}
	if (Program && List == "Bodies")
	{
		if (const auto* Binding = ById(Program->Bodies,Id))
		{
			Caption = FName::NameToDisplayString(Id.ToString(),false);
			Description = TEXT("Collision body · ") + Binding->Joint.ToString();
		}
	}
	if (State) Description = Program->Entry == Id ? TEXT("Entry state") :
		FString::Printf(TEXT("State · %d"),Program->States.IndexOfByPredicate([Id](const auto& Row){return Row.Id==Id;}));
	if (Rule)
	{
		Caption = Rule->From.ToString() + TEXT(" → ") + Rule->To.ToString();
		Description = TEXT("Transition · ") + Id.ToString();
	}
	if (!bSelected && !List.IsNone())
	{
		Caption = Title(Context->Screen).ToString();
		Description = TEXT("No selection");
		if (List == "Bodies" && Program && Program->Bodies.IsEmpty() && Context->Rig)
		{
			const auto Fit=FitBodies(*Context->Rig);
			if (const auto* Proposal=Fit.FindByPredicate([Context](const auto& Row){ return Context->Rig->FindJoint(Row.Joint)==Context->Joint; }))
			{
				Caption=FName::NameToDisplayString(Proposal->Joint.ToString(),false);
				Description=TEXT("Proposed body · ") + Proposal->Joint.ToString();
			}
		}
	}
	Body->AddSlot().AutoHeight().Padding(14,13,14,14.2f)[Heading(State ? FName("bolt") : Rule ? FName("graph") : Context->Screen,Caption,Description)];
	if (!bSelected && List=="Bodies" && Context->Rig && Program && Program->Bodies.IsEmpty())
	{
		const auto Fit=FitBodies(*Context->Rig);
		TArray<FName> Choices;
		for (const auto& Proposal : Fit) Choices.Add(Proposal.Joint);
		if (Context->Rig->Joints.IsValidIndex(Context->Joint) && Choices.Contains(Context->Rig->Joints[Context->Joint].Id))
			Body->AddSlot().AutoHeight().Padding(13,0,13,9)[Field(TEXT("Proposal"),Choose(Context->Rig->Joints[Context->Joint].Id,Choices,[Context](FName Id)
			{
				if (!Context->Rig) return;
				Context->Joint=Context->Preview->InspectJoint=Context->Rig->FindJoint(Id);
				Context->Rebuild();
			}))];
	}
	if (bSelected && (bGraph || Rule))
	{
		auto ToolsRow = SNew(SHorizontalBox);
		if (State)
		{
			auto Entry = Button(Program->Entry == Id ? TEXT("Entry") : TEXT("Set entry"),[Context,Id]
			{
				if (!Context->Program || Context->Program->Entry == Id || !ById(Context->Program->States,Id)) return;
				{
					const FScopedTransaction Tx(FText::FromString(TEXT("Set animation entry state")));
					Context->Program->Modify();
					Context->Program->Entry = Id;
					Context->Program->PostEditChange();
				}
				Context->Refresh();
			},false,TEXT("Start the program here"),"flag");
			Entry->SetEnabled(Program->Entry != Id);
			ToolsRow->AddSlot().AutoWidth()[Entry];
		}
		ToolsRow->AddSlot().FillWidth(1)[SNew(SSpacer)];
		ToolsRow->AddSlot().AutoWidth()[Button(Width > 1180 ? TEXT("Duplicate") : TEXT(""),[Context]{ Context->Edit(EChange::Duplicate); },false,TEXT("Duplicate selection"),"copy")];
		ToolsRow->AddSlot().AutoWidth()[Button(TEXT(""),[Context]{ Context->Edit(EChange::Remove); },false,TEXT("Remove selection"),"remove")];
		Body->AddSlot().AutoHeight().Padding(10,0,10,9)[ToolsRow];
	}

	TWeakPtr<SEAnimStudio> Weak = SharedThis(this);
	auto Rename = SNew(SEditableTextBox).Style(StudioTools::EntryStyle()).Padding(FMargin(7,3)).Font(Font()).Text(FText::FromName(Id)).SelectAllTextWhenFocused(true).ForegroundColor(Ink(0xe2e5e9))
		.OnTextCommitted_Lambda([Weak,List,Id,Owner=TWeakObjectPtr<UObject>(Context->Asset)](const FText& Text,ETextCommit::Type Reason)
		{
			auto Studio = Weak.Pin();
			if (!Studio || Reason == ETextCommit::OnCleared || !Owner.IsValid() ||
				Studio->C->Asset != Owner.Get() || Studio->C->List != List || Studio->C->Id != Id) return;
			const FString Typed = Text.ToString().TrimStartAndEnd();
			if (Typed.IsEmpty() || Typed.Len() >= NAME_SIZE || Typed.Equals(TEXT("None"),ESearchCase::IgnoreCase))
			{
				Studio->C->Status = TEXT("Choose a nonempty record name within Unreal's name length limit.");
				Studio->bRedraw = true;
				return;
			}
			const FName NewId(*Typed);
			if (!NewId.IsEqual(Id,ENameCase::CaseSensitive))
			{
				const FName Selected = List == "Parts" ? Studio->C->PartSections.FindRef(Id) : NAME_None;
				Studio->Edit(EChange::Rename,NewId);
				if (List == "Parts" && Studio->C->Id == NewId)
				{
					auto& P = *Studio->C->Preview;
					TSet<FName> Hidden;
					if (P.HiddenSections.RemoveAndCopyValue(Id,Hidden))
					{
						P.HiddenSections.Add(NewId,MoveTemp(Hidden));
						++P.AppearanceRevision;
					}
				}
				if (!Selected.IsNone() && Studio->C->Id == NewId)
				{
					Studio->C->PartSections.Remove(Id);
					Studio->C->PartSections.Add(NewId,Selected);
				}
			}
		});

	if (State)
	{
		Body->AddSlot().AutoHeight()[Section(Context,TEXT("Motion"),InspectorPrivate::Motion(Context,*State,InputFrame(Rename)))];
		Body->AddSlot().AutoHeight()[Section(Context,TEXT("Layer blending"),Blending(Context,*State))];
		Body->AddSlot().AutoHeight()[Section(Context,TEXT("Outgoing transitions"),Outgoing(Context,Id))];
	}
	else if (bSelected && !Rule && !IsImported(Context->Asset,List))
	{
		Body->AddSlot().AutoHeight().Padding(13,0,13,9)[Field(List == "Parts" ? TEXT("Slot ID") : TEXT("Name"),InputFrame(Rename),true)];
	}
	if (bGraph && (List == "Inputs" || List == "Groups"))
		Body->AddSlot().AutoHeight()[Section(Context,TEXT("Program records"),Selector(Context))];

	// The property editor owns the actual UPROPERTY handles, asset pickers and nested arrays.
	auto NativeDetails = SNew(SBox).MinDesiredHeight(180).MaxDesiredHeight(460)
		[EAnimEditor::SelectionDetails(Context->Asset,List,Id)];
	if (Rule)
	{
		RuleFields(Context,Body,*Rule);
		Body->AddSlot().AutoHeight().Padding(13,0)[Field(TEXT("Rule ID"),InputFrame(Rename),true)];
	}
	else if (bSelected && !State)
	{
		if (Context->Screen == "rig") RigFields(Context,Body);
		else if (Context->Screen == "bank" && Context->Bank)
		{
			if (auto* Take = ById(Context->Bank->Takes,Id)) BankFields(Context,Body,*Take);
		}
		else if (Context->Screen == "parts") PartsFields(Context,Body);
		else ProgramFields(Context,Body);
	}
	if (!bSelected) ProviderSetup(Context,Body);
	if (Program && !Rule && (bGraph || Context->Screen == "time"))
	{
		Body->AddSlot().AutoHeight()[Section(Context,TEXT("Live evaluation"),Evaluation(Context))];
		Body->AddSlot().AutoHeight()[Section(Context,TEXT("Preview inputs"),Inputs(Context))];
	}
	if (!(bGraph && (List == "Inputs" || List == "Groups")))
		Body->AddSlot().AutoHeight()[Section(Context,TEXT("Records"),Selector(Context),!bSelected)];
	const bool bShowNative = List == "Inputs" || List == "Groups" || List == "Joints" || List == "Sections";
	Body->AddSlot().AutoHeight()[Section(Context,bSelected ? TEXT("Advanced properties") : TEXT("Asset properties"),NativeDetails,bShowNative,false)];
	const FName ScrollKey(*(Context->Screen.ToString() + TEXT(".") + List.ToString()));
	Panel->AddSlot().FillHeight(1)[ScrollPanel(Body,Context->InspectorScroll.FindRef(ScrollKey),
		[Context,ScrollKey](float Offset){ Context->InspectorScroll.Add(ScrollKey,Offset); })];
	return Box(0x1e2126,Panel);
}
