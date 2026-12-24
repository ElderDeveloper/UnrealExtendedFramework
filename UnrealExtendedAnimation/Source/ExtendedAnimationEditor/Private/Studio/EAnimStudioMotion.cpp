// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimStudioMotion.h"

#include "EAnimStudioContext.h"
#include "EAnimStudioLayout.h"
#include "EAnimStudioRecords.h"
#include "EAnimPhysics.h"
#include "GameFramework/Actor.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "InputCoreTypes.h"
#include "Fonts/CompositeFont.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Misc/Paths.h"
#include "Widgets/Layout/SBorder.h"
#include "Misc/ConfigCacheIni.h"
#include "Rendering/DrawElements.h"
#include "Rendering/RenderingCommon.h"
#include "Rendering/SlateResourceHandle.h"
#include "Layout/Clipping.h"
#include "ScopedTransaction.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"

namespace EAnimStudio
{
namespace Motion
{
	using FPoint = FVector2f;
	constexpr uint32 Mint = 0x53dec1, Gold = 0xffbe66;

	// The ruler and readout use the prototype's fixed-width numerals.
	FSlateFontInfo NumberFont(float Pixels, bool bBold = false)
	{
#if PLATFORM_WINDOWS
		const auto Face = [](const TCHAR* File) -> TSharedPtr<const FCompositeFont>
		{
			const FString Path = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts") / File;
			if (!FPaths::FileExists(Path)) return nullptr;
			return MakeShared<FCompositeFont>("Regular", Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		};
		static const auto Regular = Face(TEXT("consola.ttf"));
		static const auto Bold = Face(TEXT("consolab.ttf"));
		if (const auto& Family = bBold ? Bold : Regular) return FSlateFontInfo(Family, Pixels*.75f, "Regular");
#endif
		return FCoreStyle::GetDefaultFontStyle("Mono", FMath::RoundToInt(Pixels*.75f));
	}

	FSlateFontInfo TitleFont(float Pixels)
	{
#if PLATFORM_WINDOWS
		static const FString Path = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts/segoeuib.ttf");
		static const auto Bold = FPaths::FileExists(Path)
			? MakeShared<FCompositeFont>("Regular", Path, EFontHinting::Default, EFontLoadingPolicy::LazyLoad).ToSharedPtr()
			: TSharedPtr<FCompositeFont>();
		if (Bold.IsValid()) return FSlateFontInfo(Bold, Pixels*.75f, "Regular");
#endif
		return Font(Pixels,true);
	}

	const FEAnimPlayback* Playback(const FEAnimPreview& P)
	{
		if (P.Pinned.IsSet()) return P.PinnedWorld.IsValid() ? P.PinnedWorld->Inspect(P.Pinned) : nullptr;
		return P.Program ? &P.Player : nullptr;
	}

	FString Short(const FString& Text, int32 Limit)
	{
		if (Limit < 1) return {};
		return Text.Len() > Limit ? Text.Left(Limit - 1) + TEXT("…") : Text;
	}

	// Paint and hit testing share the same graph-space coordinates, independent of editor DPI.
	struct FCanvas
	{
		const FGeometry& G;
		FSlateWindowElementList& Out;
		int32 Base;

		void Rect(int32 Z, FPoint At, FPoint Size, FLinearColor Color, int32 Radius = 0) const
		{
			if (Size.X <= 0 || Size.Y <= 0) return;
			static const FSlateRoundedBoxBrush Tiny(FLinearColor::White, 1.f);
			static const FSlateRoundedBoxBrush Inner(FLinearColor::White, 2.f);
			static const FSlateRoundedBoxBrush Small(FLinearColor::White, 3.f);
			static const FSlateRoundedBoxBrush Medium(FLinearColor::White, 6.f);
			static const FSlateRoundedBoxBrush Pill(FLinearColor::White);
			const FSlateBrush* Brush = Radius == 0 ? FCoreStyle::Get().GetBrush("WhiteBrush")
				: Radius == 1 ? &Tiny : Radius == 2 ? &Inner : Radius <= 3 ? &Small : Radius <= 6 ? &Medium : &Pill;
			FSlateDrawElement::MakeBox(Out, Base + Z, G.ToPaintGeometry(Size, FSlateLayoutTransform(At)),
				Brush, ESlateDrawEffect::None, Color);
		}

		void Line(int32 Z, const TArray<FPoint>& Points, uint32 RGB, float Width = 1.8f) const
		{
			FSlateDrawElement::MakeLines(Out, Base + Z, G.ToPaintGeometry(), Points,
				ESlateDrawEffect::None, Ink(RGB), true, Width);
		}

		void Text(int32 Z, FPoint At, const FString& Value, float Size, uint32 RGB, bool bBold = false, bool bNumber = false) const
		{
			if (Value.IsEmpty()) return;
			FSlateDrawElement::MakeText(Out, Base + Z, G.ToPaintGeometry(FPoint(240, 20), FSlateLayoutTransform(At)),
				Value, bNumber ? NumberFont(Size) : Font(Size,bBold), ESlateDrawEffect::None, Ink(RGB));
		}

		void Diamond(int32 Z, FPoint At, float Side, uint32 Color) const
		{
			const FPoint Size(Side, Side);
			const auto Child = G.MakeChild(Size, FSlateLayoutTransform(At - Size*.5f),
				FSlateRenderTransform(FQuat2D(UE_PI*.25f)), FPoint(.5f,.5f));
			FSlateDrawElement::MakeBox(Out, Base + Z, Child.ToPaintGeometry(),
				FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::NoPixelSnapping, Ink(Color));
		}

		void Arrow(int32 Z, FPoint At, FPoint Direction, uint32 RGB, float Length = 10.8f) const
		{
			const FPoint D = Direction.GetSafeNormal();
			const FPoint N(-D.Y,D.X);
			// Mirror the SVG six-unit marker with its anchor at x=5. The tip
			// extends one stroke past the path and the base is a full width.
			const FPoint BaseAt = At - D * (Length * 5.f/6.f);
			const auto Vertex = [&](FPoint P)
			{
				return FSlateVertex::Make<ESlateVertexRounding::Disabled>(G.GetAccumulatedRenderTransform(),
					P,FPoint(.5f,.5f),Ink(RGB).ToFColorSRGB());
			};
			const TArray<FSlateVertex> Vertices = {
				Vertex(At + D*(Length/6.f)), Vertex(BaseAt + N*(Length*.5f)), Vertex(BaseAt - N*(Length*.5f))
			};
			static const TArray<SlateIndex> Indices{0,1,2};
			const auto* White = FCoreStyle::Get().GetBrush("WhiteBrush");
			const auto& Resource = White->GetRenderingResource(FPoint(1,1),1.f);
			FSlateDrawElement::MakeCustomVerts(Out,Base+Z,Resource,Vertices,Indices,nullptr,0,0);
		}
	};

	struct FWire
	{
		FName Id;
		TArray<FPoint> Points;
		int32 Plug = 0;
		bool bLoop = false, bParallel = false;

		void Route(FPoint A, FPoint B, int32 Rank, bool bWrap)
		{
			Points.Reset();
			bLoop = A == B;
			bParallel = Rank > 0;
			const FPoint D = B - A;
			const FPoint Mid = (A + B) * .5f;
			FPoint U, V;
			if (A == B)
			{
				// Loop back below the node, including self-interrupts on a single state.
				A += FPoint(-30, 35);
				B += FPoint(30, 35);
				U = A + FPoint(-46, 52 + Rank * 42);
				V = B + FPoint(46, 52 + Rank * 42);
			}
			else if (Rank > 0)
			{
				const bool bAcross = FMath::Abs(D.X) > FMath::Abs(D.Y);
				const FPoint N = bAcross ? FPoint(0, 1) : FPoint(1, 0);
				const float Offset = bAcross ? 35.f : 76.f;
				A += N * Offset;
				B += N * Offset;
				const FPoint Control = Mid + N * (Offset + Rank * 70);
				U = A + (Control - A) * (2.f / 3.f);
				V = B + (Control - B) * (2.f / 3.f);
			}
			else if (bWrap && FMath::Abs(D.Y) > 145)
			{
				const float X = FMath::Max(579.f, FMath::Max(A.X, B.X) + 90);
				Points = {A + FPoint(77, 0), FPoint(X, A.Y), FPoint(X, A.Y + FMath::Sign(D.Y) * 49), FPoint(X, B.Y), B + FPoint(77, 0)};
				Plug = 2;
				return;
			}
			else if (FMath::Abs(D.Y) < 80 && FMath::Abs(D.X) > 154)
			{
				const FPoint Offset(FMath::Sign(D.X) * 77, 0);
				Points = {A + Offset, Mid, B - Offset};
				Plug = 1;
				return;
			}
			else
			{
				const float Sign = FMath::Sign(D.Y);
				A.Y += Sign * 35;
				B.Y -= Sign * 36;
				U = FPoint(A.X, Mid.Y + Sign * 15);
				V = FPoint(B.X, Mid.Y - Sign * 15);
			}
			constexpr int32 Steps = 48;
			Points.Reserve(Steps + 1);
			for (int32 I = 0; I <= Steps; ++I)
			{
				const float T = float(I) / Steps, S = 1 - T;
				Points.Add(A * (S*S*S) + U * (3*S*S*T) + V * (3*S*T*T) + B * (T*T*T));
			}
			Plug = Steps / 2;
		}

		bool ShowLabel(bool bFocused) const
		{
			return bFocused || bLoop || bParallel || (Points.Num() != 5 && FMath::Abs(Points.Last().Y - Points[0].Y) > 35);
		}

		FPoint LabelOffset(int32 Characters) const
		{
			// Keep the return wire's text inside the board and route short
			// horizontal connection names clear of their endpoint cards.
			const float Width = Characters * 6.5f;
			if (Points.Num() == 5) return Points[Plug] - FPoint(14 + Width,11);
			if (Points.Num() == 3) return Points[Plug] - FPoint(Width*.5f,57);
			return Points[Plug] + FPoint(13,-11);
		}

		bool Contains(FPoint P) const
		{
			if ((P - Points[Plug]).SizeSquared() < 121) return true;
			for (int32 I = 1; I < Points.Num(); ++I)
			{
				const FPoint Edge = Points[I] - Points[I - 1], Offset = P - Points[I - 1];
				const float T = FMath::Clamp((Offset | Edge) / FMath::Max(.0001f, Edge.SizeSquared()), 0.f, 1.f);
				if ((Offset - Edge * T).SizeSquared() < 81) return true;
			}
			return false;
		}
	};

	// A transition is authored in its own source state's time, which can
	// differ from both the playhead and the primary state's local clock.
	TOptional<double> TriggerTime(const FStudioContext& C, const FEAnimRule& Rule)
	{
		const auto& P = *C.Preview;
		if (!C.bValid || !C.Program || C.Asset != C.Program || !P.Program || !P.Bank || P.Pinned.IsSet() ||
			Rule.Trigger.IsNone() || Rule.Policy == EEAnimInterrupt::Reject) return {};
		const auto* Track = P.Player.GetTracks().FindByPredicate([&](const auto& Row){ return Row.State == Rule.From; });
		const auto* State = Track ? P.Player.State(Rule.From) : nullptr;
		const auto* Take = State ? P.Bank->FindTake(State->Clip) : nullptr;
		if (!Take || Take->Duration <= 0 || Track->bFinished) return {};
		const double At = State->bLoop ? FMath::Fmod(Track->Seconds, Take->Duration) : Track->Seconds;
		if (At < 0 || At > Take->Duration || (At == 0 && Rule.From == Rule.To)) return {};
		return At;
	}

	// The graph and the rules table share this draft. Never hold array pointers
	// while a dropdown is open or a document can be reloaded.
	struct FTransitionDraft
	{
		TWeakObjectPtr<UEAnimMotionProgram> Owner;
		FName From, To, Template;
		FString Trigger;
		FString Error;

		const FEAnimState* FindState(FName Id) const
		{
			const auto* P = Owner.Get();
			return P ? P->States.FindByPredicate([Id](const auto& State){ return State.Id == Id; }) : nullptr;
		}

		void SetFrom(FName Key)
		{
			From = Key;
			const auto* Source = FindState(Key);
			const auto* Target = FindState(To);
			if (!Source) { To = NAME_None; return; }
			if (Target && Target->Group == Source->Group && To != From) return;
			const auto* Other = Owner->States.FindByPredicate([Source](const auto& State)
			{
				return State.Group == Source->Group && State.Id != Source->Id;
			});
			To = Other ? Other->Id : From;
		}

		bool Create(FStudioContext& Context)
		{
			auto* Program = Owner.Get();
			if (!Program || Context.Program != Program || Context.Asset != Program || Context.Preview->Pinned.IsSet())
			{
				Error = TEXT("Reopen the motion program in the local preview.");
				return false;
			}
			const auto* Source = FindState(From);
			const auto* Target = FindState(To);
			if (!Source || !Target || Source->Group != Target->Group)
			{
				Error = TEXT("Choose two states in the same group.");
				return false;
			}
			const FString Text = Trigger.TrimStartAndEnd();
			if (Text.IsEmpty() || Text.Len() >= NAME_SIZE || Text.Equals(TEXT("None"),ESearchCase::IgnoreCase))
			{
				Error = TEXT("Enter a nonempty trigger name within Unreal’s name limit.");
				return false;
			}
			FEAnimRule Rule;
			if (!Template.IsNone())
			{
				const auto* Original = Program->Rules.FindByPredicate([this](const auto& R){ return R.Id == Template; });
				if (!Original) { Error = TEXT("The source transition has been removed."); return false; }
				Rule = *Original;
			}
			Rule.From = From;
			Rule.To = To;
			if (Template.IsNone()) EAnimEditor::SeedBlend(*Program,Rule);
			Rule.Trigger = FName(*Text);
			if (Program->Rules.ContainsByPredicate([&Rule](const auto& R)
				{ return R.From == Rule.From && R.To == Rule.To && R.Trigger == Rule.Trigger; }))
			{
				Error = TEXT("This transition already exists. Choose another trigger.");
				return false;
			}
			Rule.Id = "Transition";
			for (int32 N=2; Program->Rules.ContainsByPredicate([&Rule](const auto& R){ return R.Id == Rule.Id; }); ++N)
				Rule.Id = FName(*FString::Printf(TEXT("Transition %d"),N));
			{
				const FScopedTransaction Tx(NSLOCTEXT("EAnim","NewTransition","Create animation transition"));
				Program->Modify();
				Program->Rules.Add(Rule);
				Program->PostEditChange();
			}
			Context.List = "Rules";
			Context.Id = Rule.Id;
			return true;
		}
	};

	FName SelectedSource(const FStudioContext& C)
	{
		if (!C.Program) return NAME_None;
		if (C.List == "States" && C.Program->States.ContainsByPredicate([&C](const auto& S){ return S.Id == C.Id; })) return C.Id;
		if (C.List == "Rules")
			if (const auto* Rule = C.Program->Rules.FindByPredicate([&C](const auto& R){ return R.Id == C.Id; })) return Rule->From;
		return C.Program->Entry;
	}

	static FString LayoutSection(const UObject& Program) { return TEXT("ExtendedAnimation.Studio.Layout.") + Program.GetPathName(); }
	static FString NodeKey(FName Id) { return TEXT("State.") + Id.ToString().Replace(TEXT("="), TEXT("_")); }

	void RenameNode(const UObject& Program, FName Old, FName New)
	{
		FVector2D At;
		const FString Section = LayoutSection(Program);
		if (GConfig->GetVector2D(*Section,*NodeKey(Old),At,GEditorPerProjectIni))
			GConfig->SetVector2D(*Section,*NodeKey(New),At,GEditorPerProjectIni);
	}

	void AddState(TSharedRef<FStudioContext> C)
	{
		auto* Program = C->Program;
		if (!Program) { C->Pick(); return; }
		if (C->Asset != Program || C->Preview->Pinned.IsSet()) return;
		if (!Program->Bank || Program->Bank->Takes.IsEmpty())
		{
			C->Status = TEXT("Add a source take to the motion bank first.");
			if (Program->Bank) C->Navigate("bank");
			else C->Pick();
			return;
		}
		// A raw Add would leave Clip empty and Group unassigned. Create a
		// valid state in the selected action group in one undo transaction.
		FEAnimState State;
		State.Clip = Program->Bank->Takes[0].Id;
		if (const auto* Source = Program->States.FindByPredicate([Key=SelectedSource(*C)](const auto& S){ return S.Id == Key; }))
		{
			State.Group = Source->Group;
			State.Layer = Source->Layer;
			if (Program->Bank->FindTake(Source->Clip)) State.Clip = Source->Clip;
		}
		State.Id = "New state";
		for (int32 N=2; Program->States.ContainsByPredicate([&State](const auto& S){ return S.Id == State.Id; }); ++N)
			State.Id = FName(*FString::Printf(TEXT("New state %d"),N));
		{
			const FScopedTransaction Tx(NSLOCTEXT("EAnim","GraphState","Create animation state"));
			Program->Modify();
			if (Program->States.IsEmpty() || Program->Entry.IsNone()) Program->Entry = State.Id;
			Program->States.Add(State);
			Program->PostEditChange();
		}
		C->List = "States";
		C->Id = State.Id;
		C->Refresh();
	}

	void OpenTransitionDialog(TSharedRef<FStudioContext> C, FName TemplateId, FName From, FName To)
	{
		if (!C->Program) { C->Pick(); return; }
		if (!C->Popup || !C->ClosePopup || C->Asset != C->Program || C->Preview->Pinned.IsSet()) return;
		if (C->Program->States.IsEmpty())
		{
			C->Popup(TEXT("Add a state"),SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Label(TEXT("A transition needs a source and a destination."))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0).HAlign(HAlign_Right)
					[Button(TEXT("Add state"),[C]{ C->ClosePopup(); C->Navigate("graph"); AddState(C); },true,FString(),"plus")]);
			return;
		}
		auto Draft = MakeShared<FTransitionDraft>();
		Draft->Owner = C->Program;
		Draft->SetFrom(From.IsNone() ? SelectedSource(*C) : From);
		if (Draft->FindState(To)) Draft->To = To;
		if (Draft->From.IsNone()) Draft->SetFrom(C->Program->States[0].Id);
		if (!TemplateId.IsNone())
		{
			const auto* Original = C->Program->Rules.FindByPredicate([TemplateId](const auto& R){ return R.Id == TemplateId; });
			if (!Original) return;
			Draft->Template = TemplateId;
			Draft->From = Original->From;
			Draft->To = Original->To;
			Draft->Trigger = Original->Trigger.ToString() + TEXT(" copy");
		}
		static const FSlateRoundedBoxBrush Frame(Ink(0x15171b),4.f,Ink(0x40464f),1.f);
		const auto Field = [](const FString& Caption,TSharedRef<SWidget> Input)
		{
			return SNew(SBox).HeightOverride(39)
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(.4f).VAlign(VAlign_Center)[Label(Caption,12,0xb7bfca)]
					+ SHorizontalBox::Slot().FillWidth(.6f).VAlign(VAlign_Center)
						[SNew(SBox).HeightOverride(28)[SNew(SBorder).BorderImage(&Frame).Padding(1)[Input]]]];
		};
		const auto StatePicker = [Draft](bool bFrom)
		{
			return SNew(SComboButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(7,2))
				.OnGetMenuContent_Lambda([Draft,bFrom]
				{
					FMenuBuilder Menu(true,nullptr);
					const auto* Source = Draft->FindState(Draft->From);
					if (const auto* Program = Draft->Owner.Get())
						for (const auto& Row : Program->States)
						{
							if (!bFrom && (!Source || Source->Group != Row.Group)) continue;
							Menu.AddMenuEntry(FText::FromName(Row.Id),FText::FromName(Row.Clip),FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([Draft,bFrom,Id=Row.Id]
								{
									if (bFrom) Draft->SetFrom(Id); else Draft->To = Id;
									Draft->Error.Reset();
								})));
						}
					return Menu.MakeWidget();
				})
				.ButtonContent()[SNew(STextBlock).Font(Font()).ColorAndOpacity(Ink(0xe2e5e9))
					.Text_Lambda([Draft,bFrom]{ return FText::FromName(bFrom ? Draft->From : Draft->To); })];
		};
		const auto Create = [C,Draft]
		{
			if (!Draft->Create(*C)) return;
			C->ClosePopup();
			C->Refresh();
		};
		const auto Edit = SNew(SEditableTextBox).Font(Font()).ForegroundColor(Ink(0xe2e5e9)).ClearKeyboardFocusOnCommit(false)
			.OnTextCommitted_Lambda([Create](const FText&,ETextCommit::Type Reason){ if (Reason == ETextCommit::OnEnter) Create(); })
			.BackgroundColor(FLinearColor::Transparent).HintText(FText::FromString(TEXT("Enter a trigger")))
			.Text(FText::FromString(Draft->Trigger))
			.OnTextChanged_Lambda([Draft](const FText& Name){ Draft->Trigger=Name.ToString(); Draft->Error.Reset(); });
		const auto Choices = SNew(SComboButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(4,1))
			.ToolTipText(FText::FromString(TEXT("Choose an existing trigger")))
			.OnGetMenuContent_Lambda([Draft,Edit]
			{
				TArray<FName> Triggers;
				if (const auto* Program = Draft->Owner.Get())
				{
					for (const auto& R : Program->Rules) if (!R.Trigger.IsNone()) Triggers.AddUnique(R.Trigger);
					for (const auto& Cue : Program->Cues) if (!Cue.Trigger.IsNone()) Triggers.AddUnique(Cue.Trigger);
				}
				FMenuBuilder Menu(true,nullptr);
				for (const auto Id : Triggers)
					Menu.AddMenuEntry(FText::FromName(Id),FText(),FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([Draft,Edit,Id]{ Draft->Trigger=Id.ToString(); Draft->Error.Reset(); Edit->SetText(FText::FromName(Id)); })));
				return Menu.MakeWidget();
			});
		if (!C->Program->Rules.ContainsByPredicate([](const auto& R){ return !R.Trigger.IsNone(); }) &&
			!C->Program->Cues.ContainsByPredicate([](const auto& Cue){ return !Cue.Trigger.IsNone(); })) Choices->SetVisibility(EVisibility::Collapsed);
		C->Popup(TemplateId.IsNone() ? TEXT("New transition") : TEXT("Duplicate transition"),
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("From"),StatePicker(true))]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("To"),StatePicker(false))]
			+ SVerticalBox::Slot().AutoHeight()[Field(TEXT("Trigger"),SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[Edit]
				+ SHorizontalBox::Slot().AutoWidth()[Choices])]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,8,0,14)
				[SNew(STextBlock).Font(Font()).AutoWrapText(true)
					.ColorAndOpacity_Lambda([Draft]{return FSlateColor(Ink(Draft->Error.IsEmpty() ? 0xacb6c5 : 0xf18e9b));})
					.Text_Lambda([Draft]{return FText::FromString(Draft->Error.IsEmpty()
						? FString(TEXT("Use a different trigger to add another transition between the same states.")) : Draft->Error);})]
			+ SVerticalBox::Slot().AutoHeight()[Box(0x3b4049,SNew(SSpacer).Size(FVector2D(1,1)))]
			+ SVerticalBox::Slot().AutoHeight().Padding(0,12,0,0).HAlign(HAlign_Right)
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,6,0)[Button(TEXT("Cancel"),C->ClosePopup)]
					+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Create rule"),Create,true,FString(),"plus")]]);
		if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetKeyboardFocus(Edit,EFocusCause::SetDirectly);
	}

	void TriggerMenu(TSharedRef<SWidget> Owner, const FPointerEvent& Event, TSharedRef<FStudioContext> C, FName RuleId = NAME_None)
	{
		if (!C->Program) return;
		FMenuBuilder Menu(true, nullptr);
		const TWeakObjectPtr<UEAnimMotionProgram> Document(C->Program);
		const bool bSingle = !RuleId.IsNone();
		if (bSingle)
		{
			Menu.AddMenuEntry(NSLOCTEXT("EAnim", "EditLink", "Edit transition"), FText(), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([C, Document, RuleId]
				{
					if (!Document.IsValid() || C->Program != Document.Get()) return;
					C->Navigate("rules");
					C->Select("Rules", RuleId);
				})));
			if (!C->Preview->Pinned.IsSet())
				Menu.AddMenuEntry(FText::FromString(TEXT("Duplicate transition")), FText(), FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([C,Document,RuleId]
					{
						if (Document.IsValid() && C->Program == Document.Get()) OpenTransitionDialog(C,RuleId);
					})));
		}
		else
		{
			Menu.AddMenuEntry(NSLOCTEXT("EAnim", "ShowLinks", "Open transition rules"), FText(), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([C]{ C->Navigate("rules"); })));
		}

		Menu.BeginSection("TriggerAtTime", FText::FromString(FString::Printf(TEXT("Playhead · %.0f ms"), C->Preview->Seconds * 1000.)));
		TSet<TPair<FName,FName>> Listed;
		for (const auto& Rule : C->Program->Rules)
		{
			if (bSingle && Rule.Id != RuleId) continue;
			if (bSingle && C->bValid && !C->Preview->Pinned.IsSet() && !Rule.Trigger.IsNone())
			{
				Menu.AddMenuEntry(FText::FromString(TEXT("Preview ") + Rule.Trigger.ToString()), FText::FromString(TEXT("Send this trigger to the preview without editing the program.")), FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([C, Document, Trigger = Rule.Trigger]
					{
						if (Document.IsValid() && C->Program == Document.Get() && !C->Preview->Pinned.IsSet()) C->Preview->Issue(Trigger);
					})));
			}
			const auto At = TriggerTime(*C, Rule);
			// Triggers are broadcast. Don't offer duplicate identical cues.
			const TPair<FName,FName> Route(Rule.From, Rule.Trigger);
			if (!At.IsSet() || Listed.Contains(Route)) continue;
			Listed.Add(Route);
			const FString Label = FString::Printf(TEXT("Add %s · %s · %.0f ms"), *Rule.Trigger.ToString(), *Rule.From.ToString(), At.GetValue()*1000.);
			Menu.AddMenuEntry(FText::FromString(Label), FText::FromString(TEXT("Create a local cue at the displayed source time.")), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([C, Document, Id = Rule.Id, At]
				{
					if (!Document.IsValid() || C->Program != Document.Get()) return;
					const auto* Current = Document->Rules.FindByPredicate([Id](const auto& Row){ return Row.Id == Id; });
					if (!Current || TriggerTime(*C, *Current) != At) return;
					const FName Added = EAnimEditor::TriggerAt(*Document.Get(), Id, At.GetValue());
					if (Added.IsNone()) return;
					C->Navigate("time");
					C->Select("Cues", Added);
					C->Refresh();
				})));
		}
		if (Listed.IsEmpty())
		{
			Menu.AddMenuEntry(NSLOCTEXT("EAnim","NoSource","No eligible source at the playhead"),
				NSLOCTEXT("EAnim","NoSourceTip","Seek to a playing source state with an outgoing transition."), FSlateIcon(),
				FUIAction(FExecuteAction(),FCanExecuteAction::CreateLambda([]{ return false; })));
		}
		Menu.EndSection();
		FSlateApplication::Get().PushMenu(Owner, FWidgetPath(), Menu.MakeWidget(), Event.GetScreenSpacePosition(), FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu));
	}

	class SStateBoard final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SStateBoard) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, TSharedRef<FStudioContext> InContext)
		{
			C = InContext;
			SetClipping(EWidgetClipping::ClipToBounds);
			SetToolTipText(TAttribute<FText>::CreateSP(this, &SStateBoard::BoardTip));
			if (!C->Program) return;
			Section = LayoutSection(*C->Program);
			if (C->Program->Groups.Num() > 1 && !C->Program->States.ContainsByPredicate([](const auto& State){return State.Group.IsNone();}))
			{
				FName Target = C->List == "States" ? C->Id : C->Program->Entry;
				if (C->List == "Rules")
					if (const auto* Link = C->Program->Rules.FindByPredicate([&](const auto& Rule){ return Rule.Id == C->Id; })) Target = Link->From;
				if (const auto* Node = C->Program->States.FindByPredicate([&](const auto& State){ return State.Id == Target; })) FocusGroup = Node->Group;
			}
			if (HasGroups()) GConfig->GetBool(*Section,TEXT("AllGroups"),bAllGroups,GEditorPerProjectIni);
			Layout(true);
			FVector2D Offset;
			if (GConfig->GetVector2D(*Section, TEXT("Pan"), Offset, GEditorPerProjectIni)) Pan = FPoint(Offset);
			GConfig->GetFloat(*Section, TEXT("Zoom"), Zoom, GEditorPerProjectIni);
			Zoom = FMath::Clamp(Zoom, .25f, 3.f);
		}

		FText BoardTip() const
		{
			if (C->Program && !HoverNode.IsNone())
				if (const auto* State = C->Program->States.FindByPredicate([&](const auto& S){return S.Id == HoverNode;}))
					return FText::FromString(FString::Printf(TEXT("%s · %s"), *State->Id.ToString(), *State->Clip.ToString()));
			if (C->Program && !HoverRule.IsNone())
				if (const auto* Rule = C->Program->Rules.FindByPredicate([&](const auto& R){return R.Id == HoverRule;}))
					return FText::FromString(FString::Printf(TEXT("%s → %s · %s"), *Rule->From.ToString(), *Rule->To.ToString(), *Rule->Trigger.ToString()) + TEXT("\nRight-click to edit or preview this trigger."));
			return NSLOCTEXT("EAnim", "Board", "Drag states to arrange. Shift-drag to connect. Drag background to pan. Wheel to zoom. F fits the graph. Tab between states and transitions, then press Enter to select.");
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(340, 220); }
		virtual bool SupportsKeyboardFocus() const override { return true; }

		virtual FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
		{
			if (bConnect && DifferentGroup(From, HoverNode)) return FCursorReply::Cursor(EMouseCursor::SlashedCircle);
			if (bConnect || !C->Program) return FCursorReply::Cursor(EMouseCursor::Hand);
			if (HasMouseCapture()) return FCursorReply::Cursor(EMouseCursor::GrabHandClosed);
			return FCursorReply::Cursor(HoverNode.IsNone() && HoverRule.IsNone() ? EMouseCursor::GrabHand : EMouseCursor::Hand);
		}

		virtual void Tick(const FGeometry&, double, float) override
		{
			if (LastSerial != C->Preview->Serial)
			{
				LastSerial = C->Preview->Serial;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		void ChangeZoom(float By, FPoint Pivot = FPoint::ZeroVector)
		{
			const float Old = Zoom;
			Zoom = FMath::Clamp(Zoom + By, .25f, 3.f);
			Pan += Pivot * (1.f / Old - 1.f / Zoom);
			SaveView();
		}

		void Fit(bool bArrange)
		{
			if (bArrange && C->Program)
			{
				const auto Before = Nodes();
				Layout(false);
				UEAnimBoardLayout::Move(Section,Before,Nodes(),NSLOCTEXT("EAnimStudio","ArrangeStates","Arrange states"));
			}
			Reframe();
			Zoom = 1;
			Pan = FPoint::ZeroVector;
			SaveView();
		}

		bool HasGroups() const { return !FocusGroup.IsNone(); }

		void ToggleGroups()
		{
			if (!C->Program || !HasGroups()) return;
			Cancel();
			bAllGroups = !bAllGroups;
			GConfig->SetBool(*Section,TEXT("AllGroups"),bAllGroups,GEditorPerProjectIni);
			Layout(true);
			Fit(false);
		}

		void Connect()
		{
			if (!C->Program || C->Preview->Pinned.IsSet()) return;
			if (Positions.IsEmpty())
			{
				C->Status = TEXT("Add a state before creating a transition.");
				return;
			}
			if (bConnect) Cancel();
			else
			{
				bConnect = true;
				From = C->List == "States" && Positions.Contains(C->Id) ? C->Id : NAME_None;
			}
			Invalidate(EInvalidateWidgetReason::Paint);
		}

		FText Percent() const { return FText::FromString(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(100 * Zoom))); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FPoint Size(G.GetLocalSize());
			const FCanvas Background{G, Out, Layer};
			Background.Rect(0, FPoint::ZeroVector, Size, Ink(0x16181c));
			for (float X = 9; X < Size.X; X += 18)
				for (float Y = 9; Y < Size.Y; Y += 18)
					Background.Rect(1, FPoint(X-1, Y-1), FPoint(2,2), Ink(0x393e46));
			if (!C->Program || C->Program->States.IsEmpty())
			{
				Background.Text(2, FPoint(18, 18), C->Program ? TEXT("Add a state to begin") : TEXT("Select a motion program"), 13, 0xa6afbd);
				return Layer + 2;
			}

			const float Scale = FitScale(Size) * Zoom;
			const FGeometry Board = G.MakeChild(Extent, FSlateLayoutTransform(Scale, Size * .5f - (Center + Pan) * Scale));
			const FCanvas Draw{Board, Out, Layer + 2};
			const auto* Live = Playback(*C->Preview);
			if (const FPoint* Entry = Positions.Find(EntryState))
			{
				const FPoint End = *Entry - FPoint(78,0);
				Draw.Line(0, {FPoint(117,58), End}, 0x72808c);
				Draw.Arrow(1, End, End - FPoint(117,58), 0x788493);
				Draw.Rect(1, FPoint(38.5f,43.5f), FPoint(81,29), Ink(0x46776a), 14);
				Draw.Rect(2, FPoint(39.5f,44.5f), FPoint(79,27), Ink(0x293e3b), 14);
				Draw.Text(3, FPoint(65,49), TEXT("Entry"), 13, 0x7ce7cc);
			}
			for (const auto& Wire : Wires)
			{
				if (!C->Program->Rules.IsValidIndex(Wire.Key)) continue;
				const auto& R = C->Program->Rules[Wire.Key];
				const auto& Path = Wire.Value;
				const bool bSelected = C->List == "Rules" && C->Id == R.Id;
				const bool bLit = R.Policy != EEAnimInterrupt::Reject && Live && Live->GetTracks().ContainsByPredicate([&](const auto& Track){return Track.State == R.To;}) &&
					(R.Guard.IsNone() || Live->Inputs.FindRef(R.Guard) >= R.Threshold);
				const uint32 Color = bSelected ? Gold : HoverRule == R.Id || bLit ? 0x58d7bb : 0x788493;
				const FPoint At = Path.Points[Path.Plug];
				const FPoint Travel = Path.Points.Last() - Path.Points[0];
				const FPoint D = Path.Points.Num() == 5 ? FPoint(0,FMath::Sign(Travel.Y))
					: FMath::Abs(Travel.Y) > 35 ? FPoint(0,FMath::Sign(Travel.Y))
					: FPoint(FMath::Sign(Travel.X),0);
				const FPoint N(-D.Y, D.X);
				Draw.Line(0, Path.Points, Color, bSelected || bLit ? 2.3f : 1.8f);
				Draw.Arrow(1, Path.Points.Last(), Path.Points.Last() - Path.Points.Last(1), Color, bSelected || bLit ? 13.8f : 10.8f);
				const float Radius = HoverRule == R.Id ? 9.f : 9.5f;
				Draw.Rect(1, At - FPoint(10.5f,10.5f), FPoint(21,21), Ink(HoverRule == R.Id ? 0xffffff : Color), 10);
				Draw.Rect(2, At - FPoint(Radius,Radius), FPoint(2*Radius,2*Radius), Ink(0x282e36), 8);
				Draw.Line(3, {At - 3*D - 4*N, At + 2*D, At - 3*D + 4*N}, Color);
				if (Path.ShowLabel(bSelected || HoverRule == R.Id))
				{
					const FString Trigger = Short(R.Trigger.ToString(), 17);
					auto Typeface = Font(12);
					Typeface.OutlineSettings.OutlineSize = 2;
					Typeface.OutlineSettings.OutlineColor = Ink(0x16181c);
					FSlateDrawElement::MakeText(Out,Draw.Base+3,
						Board.ToPaintGeometry(FPoint(156,20),FSlateLayoutTransform(Path.LabelOffset(Trigger.Len()))),
						Trigger,Typeface,ESlateDrawEffect::None, Ink(bSelected ? Gold : 0xbbc5d0));
				}
			}
			const bool bIncompatible = bConnect && DifferentGroup(From, HoverNode);
			if (bConnect && Positions.Contains(From))
				Draw.Line(3, {Positions.FindRef(From), Pointer}, bIncompatible ? 0xf18e9b : Mint, 2);
			for (int32 I = 0; I < C->Program->States.Num(); ++I)
			{
				const auto& State = C->Program->States[I];
				if (!Positions.Contains(State.Id)) continue;
				const auto* Track = Live ? Live->GetTracks().FindByPredicate([&](const auto& Row){return Row.State == State.Id;}) : nullptr;
				PaintNode(Draw, State, Track, I);
			}
			if (bConnect)
			{
				Background.Rect(13, FPoint(8,8), FPoint(245,28), Ink(bIncompatible ? 0x453238 : 0x28423f), 3);
				Background.Text(14, FPoint(16,14), bIncompatible ? TEXT("Choose a state in the same group")
					: From.IsNone() ? TEXT("Pick a source state · Esc cancels")
					: TEXT("Pick a destination state · Esc cancels"), 12, bIncompatible ? 0xf18e9b : Mint);
			}
			return Layer + 14;
		}


		virtual FReply OnMouseWheel(const FGeometry& G, const FPointerEvent& Event) override
		{
			const FPoint Size(G.GetLocalSize());
			ChangeZoom(Event.GetWheelDelta() * .15f, (Local(G, Event) - Size * .5f) / FitScale(Size));
			return FReply::Handled();
		}

		virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& Event) override
		{
			const bool bLeft = Event.GetEffectingButton() == EKeys::LeftMouseButton;
			if (!C->Program)
			{
				if (bLeft) C->Pick();
				return FReply::Handled();
			}
			Anchor = Local(G, Event);
			Pointer = ToBoard(G, Anchor);
			const FName Node = HitNode(Pointer);
			if (bConnect)
			{
				if (!bLeft || Node.IsNone()) Cancel();
				else if (From.IsNone()) From = Node;
				else Complete(Node);
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().SetUserFocus(SharedThis(this));
			}
			if (!bLeft && Event.GetEffectingButton() != EKeys::MiddleMouseButton && Event.GetEffectingButton() != EKeys::RightMouseButton)
				return FReply::Unhandled();
			ButtonDown = Event.GetEffectingButton();
			Drag = bLeft ? Node : NAME_None;
			DragStart = Drag.IsNone() ? Pan : Positions.FindRef(Drag);
			bMoved = false;
			if (!Drag.IsNone() && Event.IsShiftDown() && !C->Preview->Pinned.IsSet())
			{
				bConnect = true;
				From = Drag;
			}
			return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));
		}

		virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& Event) override
		{
			const FPoint Mouse = Local(G, Event);
			Pointer = ToBoard(G, Mouse);
			bKeyTarget = false;
			const FName OldNode = HoverNode, OldRule = HoverRule;
			HoverNode = HitNode(Pointer);
			HoverRule = HoverNode.IsNone() ? HitRule(Pointer) : NAME_None;
			if (HasMouseCapture() && Event.IsMouseButtonDown(ButtonDown))
			{
				if ((Mouse - Anchor).SizeSquared() > 9) bMoved = true;
				if (bMoved && !bConnect)
				{
					const FPoint Delta = (Mouse - Anchor) / (FitScale(FPoint(G.GetLocalSize())) * Zoom);
					if (Drag.IsNone()) Pan = DragStart - Delta;
					else
					{
						Positions.Add(Drag, DragStart + Delta);
						Route();
					}
				}
			}
			if (OldNode != HoverNode || OldRule != HoverRule || bConnect || HasMouseCapture())
				Invalidate(EInvalidateWidgetReason::Paint);
			return FReply::Handled();
		}

		virtual void OnMouseLeave(const FPointerEvent& Event) override
		{
			SLeafWidget::OnMouseLeave(Event);
			if (!bKeyTarget) HoverNode = HoverRule = NAME_None;
			Invalidate(EInvalidateWidgetReason::Paint);
		}

		virtual FReply OnMouseButtonUp(const FGeometry& G, const FPointerEvent& Event) override
		{
			if (!HasMouseCapture() || Event.GetEffectingButton() != ButtonDown) return FReply::Unhandled();
			const FPoint P = ToBoard(G, Local(G, Event));
			if (bConnect && !bMoved)
			{
				// Shift-click selects. Only a drag to another state connects.
				const FName Node = Drag;
				Cancel();
				C->Select("States",Node);
			}
			else if (bConnect) Complete(HitNode(P));
			else if (bMoved)
			{
				if (Drag.IsNone()) SaveView();
				else UEAnimBoardLayout::Move(Section,{{Key(Drag),FVector2D(DragStart)}},{{Key(Drag),FVector2D(Positions.FindRef(Drag))}},
					NSLOCTEXT("EAnimStudio","MoveState","Move state"));
			}
			else if (ButtonDown == EKeys::RightMouseButton)
			{
				if (const FName Node = HitNode(P); !Node.IsNone()) NodeMenu(Node,Event);
				else if (const FName Rule = HitRule(P); !Rule.IsNone())
				{
					C->Preview->bPlaying = false;
					TriggerMenu(SharedThis(this), Event, C.ToSharedRef(), Rule);
				}
			}
			else if (ButtonDown == EKeys::LeftMouseButton)
			{
				bKeyTarget = false;
				if (!Drag.IsNone()) C->Select("States", Drag);
				else if (FName Rule = HitRule(P); !Rule.IsNone()) C->Select("Rules", Rule);
			}
			bMoved = false;
			Drag = NAME_None;
			return FReply::Handled().ReleaseMouseCapture();
		}

		virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override { Cancel(); }

		virtual void OnFocusLost(const FFocusEvent& Event) override
		{
			if (bKeyTarget)
			{
				HoverNode = HoverRule = NAME_None;
				bKeyTarget = false;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
			SLeafWidget::OnFocusLost(Event);
		}

		virtual FReply OnKeyDown(const FGeometry& G, const FKeyEvent& Event) override
		{
			if (Event.GetKey() == EKeys::Escape)
			{
				bKeyTarget = false;
				HoverNode = HoverRule = NAME_None;
				Cancel();
				return FReply::Handled().ReleaseMouseCapture();
			}
			if (Event.GetKey() == EKeys::F)
			{
				Fit(false);
				return FReply::Handled();
			}
			if (!C->Program || HasMouseCapture() || Event.IsControlDown() || Event.IsCommandDown() || Event.IsAltDown())
				return FReply::Unhandled();
			if (Event.GetKey() == EKeys::Tab)
			{
				// This is one Slate leaf, so expose the painted links and nodes
				// in program order, then let Tab continue to the next widget.
				struct FStop { FName Node, Rule; FPoint At; };
				TArray<FStop> Stops;
				Stops.Reserve(Wires.Num()+Positions.Num());
				if (!bConnect)
					for (int32 I = 0; I < C->Program->Rules.Num(); ++I)
						if (const auto* Wire = Wires.Find(I)) Stops.Add(FStop{NAME_None,Wire->Id,Wire->Points[Wire->Plug]});
				for (const auto& State : C->Program->States)
					if (const auto* At = Positions.Find(State.Id)) Stops.Add(FStop{State.Id,NAME_None,*At});
				const int32 CurrentIndex = bKeyTarget ? Stops.IndexOfByPredicate([&](const FStop& Row)
					{return HoverNode == Row.Node && HoverRule == Row.Rule;}) : INDEX_NONE;
				const int32 NextIndex = Event.IsShiftDown() ? (CurrentIndex == INDEX_NONE ? Stops.Num() : CurrentIndex)-1 : CurrentIndex+1;
				bKeyTarget = Stops.IsValidIndex(NextIndex);
				HoverNode = HoverRule = NAME_None;
				Invalidate(EInvalidateWidgetReason::Paint);
				if (!bKeyTarget) return FReply::Unhandled();
				const auto& Next = Stops[NextIndex];
				HoverNode = Next.Node;
				HoverRule = Next.Rule;
				Pointer = Next.At;
				const FPoint Size(G.GetLocalSize());
				const FPoint Half = Size * (.5f / (FitScale(Size) * Zoom));
				const FPoint Offset = Pointer - Center - Pan;
				if (FMath::Abs(Offset.X) + 76 > Half.X || FMath::Abs(Offset.Y) + 35 > Half.Y) Pan = Pointer - Center;
				return FReply::Handled();
			}
			if (bKeyTarget && (Event.GetKey() == EKeys::Enter || Event.GetKey() == EKeys::SpaceBar))
			{
				if (bConnect && !HoverNode.IsNone())
				{
					if (From.IsNone()) From = HoverNode;
					else Complete(HoverNode);
					Invalidate(EInvalidateWidgetReason::Paint);
				}
				else if (!HoverNode.IsNone()) C->Select("States", HoverNode);
				else if (!HoverRule.IsNone()) C->Select("Rules", HoverRule);
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

	private:
		TSharedPtr<FStudioContext> C;
		FString Section;
		TMap<FName,FPoint> Positions;
		TMap<int32, FWire> Wires;
		FPoint Pan = FPoint::ZeroVector, Center = FPoint(300,201), Extent = FPoint(600,402);
		FPoint Pointer = FPoint::ZeroVector, Anchor = FPoint::ZeroVector, DragStart = FPoint::ZeroVector;
		float Zoom = 1;
		uint64 LastSerial = 0;
		FName Drag, HoverNode, HoverRule, From, FocusGroup, EntryState;
		bool bAllGroups = false;
		FKey ButtonDown;
		bool bMoved = false, bConnect = false, bKeyTarget = false;

		static FString Key(FName Id) { return NodeKey(Id); }
		TMap<FString,FVector2D> Nodes() const
		{
			TMap<FString,FVector2D> Out;
			for (const auto& Node : Positions) Out.Add(Key(Node.Key),FVector2D(Node.Value));
			return Out;
		}
		void SaveView()
		{
			if (!Section.IsEmpty())
			{
				GConfig->SetVector2D(*Section, TEXT("Pan"), FVector2D(Pan), GEditorPerProjectIni);
				GConfig->SetFloat(*Section, TEXT("Zoom"), Zoom, GEditorPerProjectIni);
			}
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		void Cancel()
		{
			if (bMoved && !bConnect)
			{
				if (Drag.IsNone()) Pan = DragStart;
				else { Positions.Add(Drag, DragStart); Route(); }
			}
			Drag = From = NAME_None;
			bMoved = bConnect = false;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		bool DifferentGroup(FName Source, FName Target) const
		{
			if (!C->Program || Source.IsNone() || Target.IsNone()) return false;
			const auto* A = C->Program->States.FindByPredicate([&](const auto& S){ return S.Id == Source; });
			const auto* B = C->Program->States.FindByPredicate([&](const auto& S){ return S.Id == Target; });
			return A && B && A->Group != B->Group;
		}
		void Complete(FName To)
		{
			const FName Source = From;
			Cancel();
			if (!C->Program || To.IsNone() || Source.IsNone() || C->Preview->Pinned.IsSet()) return;
			const auto* Origin = C->Program->States.FindByPredicate([&](const auto& Node){ return Node.Id == Source; });
			const auto* Destination = C->Program->States.FindByPredicate([&](const auto& Node){ return Node.Id == To; });
			if (!Origin || !Destination) return;
			if (Origin->Group != Destination->Group)
			{
				C->Status = TEXT("Choose two states in the same group to add a transition.");
				return;
			}
			// Choose the trigger before anything is added.
			if (C->Popup && C->ClosePopup)
			{
				OpenTransitionDialog(C.ToSharedRef(),NAME_None,Source,To);
				return;
			}
			const FName Id = EAnimEditor::Connect(*C->Program, Source, To);
			if (Id.IsNone()) return;
			C->List = "Rules";
			C->Id = Id;
			C->Refresh();
		}

		void NodeMenu(FName Id,const FPointerEvent& Event)
		{
			const auto* Source = C->Program ? C->Program->States.FindByPredicate([Id](const auto& S){ return S.Id == Id; }) : nullptr;
			if (!Source) return;
			const auto Context = C.ToSharedRef();
			const TWeakObjectPtr<UEAnimMotionProgram> Owner(C->Program);
			const auto Current = [Context,Owner,Id]() -> const FEAnimState*
			{
				if (!Owner.IsValid() || Context->Program != Owner.Get() || Context->Screen != "graph") return nullptr;
				return Owner->States.FindByPredicate([Id](const auto& State){ return State.Id == Id; });
			};
			FMenuBuilder Menu(true,nullptr);
			Menu.AddMenuEntry(FText::FromString(TEXT("Inspect ") + Id.ToString()),FText(),FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([Context,Current]
				{
					if (const auto* State = Current()) Context->Select("States",State->Id);
				})));
			if (C->Bank && C->Bank->FindTake(Source->Clip))
				Menu.AddMenuEntry(FText::FromString(TEXT("Edit source take · ") + Source->Clip.ToString()),FText(),FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([Context,Current]
					{
						const auto* State = Current();
						if (!State || !Context->Bank || !Context->Bank->FindTake(State->Clip)) return;
						const FName Clip = State->Clip;
						Context->Navigate("bank");
						Context->Select("Takes",Clip);
					})));
			if (!Source->Layer.IsNone())
				Menu.AddMenuEntry(FText::FromString(TEXT("Edit layer · ") + Source->Layer.ToString()),FText(),FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([Context,Current]
					{
						const auto* State = Current();
						if (!State || State->Layer.IsNone()) return;
						const FName Layer = State->Layer;
						Context->Navigate("layers");
						Context->Select("Layers",Layer);
					})));
			if (!C->Preview->Pinned.IsSet())
				Menu.AddMenuEntry(FText::FromString(TEXT("New transition from ") + Id.ToString()),FText(),FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([Context,Current]
					{
						const auto* State = Current();
						if (!State || Context->Preview->Pinned.IsSet()) return;
						Context->Select("States",State->Id);
						OpenTransitionDialog(Context);
					})));
			FSlateApplication::Get().PushMenu(SharedThis(this),FWidgetPath(),Menu.MakeWidget(),Event.GetScreenSpacePosition(),FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu));
		}

		float FitScale(FPoint Size) const { return FMath::Max(.01f, FMath::Min(Size.X / Extent.X, Size.Y / Extent.Y)); }
		static FPoint Local(const FGeometry& G, const FPointerEvent& E) { return FPoint(G.AbsoluteToLocal(E.GetScreenSpacePosition())); }
		FPoint ToBoard(const FGeometry& G, FPoint P) const
		{
			const FPoint Size(G.GetLocalSize());
			return Center + Pan + (P - Size * .5f) / (FitScale(Size) * Zoom);
		}
		FName HitNode(FPoint P) const
		{
			if (C->Program)
			{
				for (int32 I = C->Program->States.Num() - 1; I >= 0; --I)
				{
					const FName Id = C->Program->States[I].Id;
					if (!Positions.Contains(Id)) continue;
					const FPoint Diff = Positions.FindRef(Id) - P;
					if (FMath::Abs(Diff.X) <= 76 && FMath::Abs(Diff.Y) <= 35) return Id;
				}
			}
			return NAME_None;
		}
		FName HitRule(FPoint P) const
		{
			for (const auto& Wire : Wires) if (Wire.Value.Contains(P)) return Wire.Value.Id;
			for (const auto& Wire : Wires)
			{
				const auto& Path = Wire.Value;
				const bool bFocused = HoverRule == Path.Id || (C->List == "Rules" && C->Id == Path.Id);
				if (!Path.ShowLabel(bFocused) || !C->Program || !C->Program->Rules.IsValidIndex(Wire.Key)) continue;
				const int32 Length = FMath::Min(17, int32(C->Program->Rules[Wire.Key].Trigger.GetStringLength()));
				const FPoint Delta = P - Path.LabelOffset(Length);
				if (Delta.X >= 0 && Delta.X <= Length*6.5f + 4 && Delta.Y >= 0 && Delta.Y < 20) return Path.Id;
			}
			return NAME_None;
		}

		void Layout(bool bRestore)
		{
			Positions.Reset();
			EntryState = C->Program->Entry;
			if (HasGroups() && !bAllGroups)
				for (const auto& Group : C->Program->Groups)
					if (Group.Id == FocusGroup) EntryState = Group.Entry;
			const FPoint Default[] = {{290,58},{108,201},{300,201},{492,201},{300,344},{108,344},{492,344}};
			for (const auto& State : C->Program->States)
			{
				if (HasGroups() && !bAllGroups && State.Group != FocusGroup) continue;
				const FName Id = State.Id;
				const int32 I = Positions.Num();
				FPoint Pos = I < 7 ? Default[I] : FPoint(108 + ((I-7)%3)*192, 461 + ((I-7)/3)*117);
				FVector2D Saved;
				if (bRestore && GConfig->GetVector2D(*Section, *Key(Id), Saved, GEditorPerProjectIni)) Pos = FPoint(Saved);
				Positions.Add(Id, Pos);
			}
			Route();
			Reframe();
		}
		void Reframe()
		{
			FPoint Min(0,0), Max(600,402);
			auto Include = [&](FPoint P, FPoint Margin)
			{
				Min.X = FMath::Min(Min.X, P.X - Margin.X);
				Min.Y = FMath::Min(Min.Y, P.Y - Margin.Y);
				Max.X = FMath::Max(Max.X, P.X + Margin.X);
				Max.Y = FMath::Max(Max.Y, P.Y + Margin.Y);
			};
			for (auto& Node : Positions) Include(Node.Value, FPoint(85,58));
			for (auto& Wire : Wires) for (FPoint P : Wire.Value.Points) Include(P, FPoint(14,14));
			Extent = Max - Min;
			Center = (Max + Min) * .5f;
		}
		void Route()
		{
			Wires.Reset();
			if (!C->Program) return;
			TMap<TPair<FName,FName>,int32> Ranks;
			for (int32 I = 0; I < C->Program->Rules.Num(); ++I)
			{
				const auto& R = C->Program->Rules[I];
				if (!Positions.Contains(R.From) || !Positions.Contains(R.To)) continue;
				const auto Pair = R.From.LexicalLess(R.To) ? TPair<FName,FName>(R.From, R.To) : TPair<FName,FName>(R.To, R.From);
				const int32 Rank = Ranks.FindOrAdd(Pair)++;
				auto& Path = Wires.Add(I);
				Path.Id = R.Id;
				Path.Route(Positions.FindRef(R.From), Positions.FindRef(R.To), Rank, R.To == EntryState);
			}
		}

		void PaintNode(const FCanvas& Draw, const FEAnimState& State, const FEAnimTrack* Track, int32 Index) const
		{
			const FPoint P = Positions.FindRef(State.Id) - FPoint(76,35);
			const bool bSelected = (C->List == "States" && C->Id == State.Id) || From == State.Id;
			const uint32 Border = HoverNode == State.Id ? 0xffffff : bSelected ? 0x54dec0 : Track ? 0x4da593 : 0x515965;
			constexpr uint32 Palette[] = {0x54d7bb, 0x81adff, 0x59ddc2, 0xb6a0f8, 0xfdb968};
			const uint32 Color = Palette[Index % 5];
			// SVG strokes straddle the node bounds. Draw the outline outward so a
			// selected frame does not shrink its body or overlap the progress bar.
			const float Half = bSelected ? 1.15f : HoverNode == State.Id ? 1.f : .6f;
			const FPoint Inset(Half,Half);
			for (int32 Pad = 5; Pad >= 1; Pad -= 2)
				Draw.Rect(4, P + FPoint(-Pad,4-Pad), FPoint(152+2*Pad,70+2*Pad), FLinearColor(0,0,0,.065f), 6);
			Draw.Rect(5, P - Inset, FPoint(152,70)+Inset*2, Ink(Border), 6);
			Draw.Rect(6, P + Inset, FPoint(152,70)-Inset*2, Ink(bSelected ? 0x243633 : 0x292e36), 6);
			FLinearColor Divider = Ink(Border);
			Divider.A = .5f;
			// Use a centered antialiased stroke so fractional DPI does not
			// round the divider onto a single side of the header boundary.
			FSlateDrawElement::MakeLines(Draw.Out, Draw.Base+7, Draw.G.ToPaintGeometry(),
				TArray<FPoint>{P+FPoint(0,34),P+FPoint(152,34)}, ESlateDrawEffect::None, Divider, true, 1.f);
			static const FName Glyphs[] = {"loop","clock","bolt","replay","move"};
			FSlateDrawElement::MakeBox(Draw.Out, Draw.Base + 7,
				Draw.G.ToPaintGeometry(FPoint(17,17),FSlateLayoutTransform(P+FPoint(10,8))),
				GlyphBrush(Glyphs[Index % 5]), ESlateDrawEffect::None, Ink(Color));
			Draw.Text(7, P + FPoint(34,6), Short(State.Id.ToString(),12), 15, 0xf5f7fb, true);
			FSlateDrawElement::MakeBox(Draw.Out, Draw.Base + 7,
				Draw.G.ToPaintGeometry(FPoint(11,12),FSlateLayoutTransform(P+FPoint(11,45))),
				GlyphBrush("play"), ESlateDrawEffect::None, Ink(Color));
			Draw.Text(7, P + FPoint(29,43), Short(State.Clip.ToString(),17), 12, 0xb4bfce);
			if (Track)
			{
				Draw.Rect(7, P + FPoint(133,13), FPoint(8,8), Ink(0x56e5c5), 8);
				const auto* Take = C->Program->Bank ? C->Program->Bank->FindTake(State.Clip) : nullptr;
				if (Take && Take->Duration > 0)
				{
					const double T = State.bLoop ? FMath::Fmod(Track->Seconds, Take->Duration) : Track->Seconds;
					Draw.Rect(7, P + FPoint(4,67), FPoint(144,3), Ink(0x3e5754), 3);
					Draw.Rect(8, P + FPoint(4,67), FPoint(144 * FMath::Clamp(T / Take->Duration, 0., 1.),3), Ink(Mint), 3);
				}
			}
		}
	};


	TSharedRef<SWidget> GlyphButton(FName Glyph, const FString& Tip, TFunction<void()> Action, uint32 Color = 0xcad0da)
	{
		return SNew(SBox).WidthOverride(28).HeightOverride(28)
			[SNew(SButton).Tag(Glyph).ButtonStyle(EAnimStudio::ButtonStyle(0))
				.ContentPadding(0).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.ToolTipText(FText::FromString(Tip))
				.OnClicked_Lambda([Action = MoveTemp(Action)]{ Action(); return FReply::Handled(); })
				[Icon(Glyph, Color)]];
	}

	TSharedRef<SWidget> GraphHeader(TSharedRef<FStudioContext> C, TSharedRef<SStateBoard> Board)
	{
		const auto Action = [Board,C](FName Glyph, const FString& Text, uint32 Color, TFunction<void()> OnClick, const FString& Tip)
		{
			return SNew(SBox).HeightOverride(28).IsEnabled_Lambda([C,Glyph]{return Glyph != "plus" || !C->Preview->Pinned.IsSet();})
				[SNew(SButton).ButtonStyle(EAnimStudio::ButtonStyle(0)).ContentPadding(FMargin(9,2)).VAlign(VAlign_Center)
					.ToolTipText(FText::FromString(Tip))
					.OnClicked_Lambda([OnClick = MoveTemp(OnClick)]{ OnClick(); return FReply::Handled(); })
					[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Icon(Glyph,Color)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
						[SNew(SBox).Padding(FMargin(7,0,0,0)).Visibility_Lambda([Board,Glyph]
						{
							const float Width = Board->GetCachedGeometry().GetLocalSize().X;
							return Width > 0 && Width < (Glyph == "table" ? 375.f : 320.f) ? EVisibility::Collapsed : EVisibility::Visible;
						})[Label(Text, Glyph == "table" ? 12.5f : 12.f, Color)]]]];
		};
		const auto Active = Box(Mint, Box(0x1e2126, SNew(SBox).WidthOverride(109).VAlign(VAlign_Center)
			[SNew(SButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(10,5,5,7)).HAlign(HAlign_Fill)
				.ToolTipText(FText::FromString(Board->HasGroups() ? TEXT("Toggle between this state group and all groups") : TEXT("Fit state graph")))
				.OnClicked_Lambda([Board]{ if (Board->HasGroups()) Board->ToggleGroups(); else Board->Fit(false); return FReply::Handled(); })
			[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon("graph", Mint)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(TEXT("State graph"))).Font(TitleFont(12)).ColorAndOpacity(Ink(0xffffff))]]]),
			FMargin(0,0,0,2));
		const auto Add = [C,Board]
		{
			AddState(C);
			if (C->Id != NAME_None && C->List == "States") Board->Fit(false);
		};
		return Box(0x25282f, SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[Active]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[Action("table", TEXT("Rules"), 0xcad0da, [C]
			{
				const FName SelectedRule = C->List == "Rules" ? C->Id : NAME_None;
				C->Navigate("rules");
				if (!SelectedRule.IsNone()) C->Select("Rules",SelectedRule);
			}, TEXT("Transition rules"))]
			+ SHorizontalBox::Slot()[SNew(SSpacer)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[Action("plus", TEXT("State"), Mint, Add, TEXT("Add state"))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,11,0)
			[Action("plus", TEXT("Transition"), 0xe2e5e9, [C,Board]
			{
				if (FSlateApplication::Get().GetModifierKeys().IsShiftDown()) Board->Connect();
				else OpenTransitionDialog(C);
			}, TEXT("Create a transition. Shift-click to pick endpoints on the graph."))]);
	}

	TSharedRef<SWidget> GraphControls(TSharedRef<SStateBoard> Board)
	{
		static const FSlateRoundedBoxBrush Border(Ink(0x22252c), 5.f, Ink(0x3f4652), 1.f);
		return SNew(SBorder).BorderImage(&Border).Padding(1)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[GlyphButton("minus", TEXT("Zoom out"), [Board]{ Board->ChangeZoom(-.15f); })]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[SNew(STextBlock).Font(Font(11.5f)).ColorAndOpacity(Ink(0xa6afbd)).Text(Board, &SStateBoard::Percent)]
			+ SHorizontalBox::Slot().AutoWidth()[GlyphButton("plus", TEXT("Zoom in"), [Board]{ Board->ChangeZoom(.15f); })]
			+ SHorizontalBox::Slot().AutoWidth()[GlyphButton("fit", TEXT("Fit graph"), [Board]{ Board->Fit(false); })]
			+ SHorizontalBox::Slot().AutoWidth()[GlyphButton("grid", TEXT("Arrange nodes"), [Board]{ Board->Fit(true); })]];
	}

	const FEAnimTake* ActiveTake(const FEAnimPreview& Preview)
	{
		if (const auto* Live = Playback(Preview))
		{
			const auto* State = Live->State(Live->CurrentState());
			const auto* Program = Live->GetProgram();
			return State && Program && Program->Bank ? Program->Bank->FindTake(State->Clip) : nullptr;
		}
		return Preview.Bank ? Preview.Bank->FindTake(Preview.Take) : nullptr;
	}

	double AdjacentSample(double World, double Source, double Frame, double Rate, int32 Direction)
	{
		if (Frame <= 0 || Rate <= 0) return World;
		// A seek can land between keys, or the state may begin off the
		// global frame grid. Move to the adjacent key in source space.
		const double Index = Source / Frame;
		const double Next = Direction < 0 ? FMath::CeilToDouble(Index - 1.e-7) - 1.
			: FMath::FloorToDouble(Index + 1.e-7) + 1.;
		return World + (Next * Frame - Source) / Rate;
	}

	// FEAnimScene::SourceSeconds maps from the shared scene through each
	// role's own transfer beat. Timeline painting and stepping use the same
	// inverse so asynchronous takes meet exactly at the transfer.
	struct FSceneClock
	{
		double Span, Beat, Duration, RoleBeat;

		double World(double Local) const
		{
			if (Local <= RoleBeat && RoleBeat > 0.) return Beat * Local / RoleBeat;
			return Beat + (Span-Beat) * (Local-RoleBeat) / FMath::Max(1.e-8,Duration-RoleBeat);
		}

		double Adjacent(double Time,int32 Intervals,int32 Direction) const
		{
			if (Intervals <= 0 || Duration <= 0. || Beat <= 0. || Beat > Span) return Time;
			const bool bBefore = Direction > 0 ? Time < Beat : Time <= Beat;
			const double Start = bBefore ? 0. : Beat;
			const double End = bBefore ? Beat : Span;
			const double A = bBefore ? 0. : RoleBeat;
			const double B = bBefore ? RoleBeat : Duration;
			if (B <= A || End <= Start) return Direction > 0 ? End : Start;
			const double Source = FMath::Lerp(A,B,(Time-Start)/(End-Start));
			// A transfer between sample keys is itself an important stop.
			return FMath::Clamp(AdjacentSample(Time,Source,Duration/Intervals,(B-A)/(End-Start),Direction),Start,End);
		}
	};

	bool StepScene(const FStudioContext& C,int32 Direction)
	{
		auto& P = *C.Preview;
		if (!P.Program || !P.Bank || (C.Screen != "scene" && C.Screen != "net")) return false;
		const FEAnimSceneRole *Lead = nullptr, *Selected = nullptr;
		int32 Members = 0;
		for (const auto& Role : P.Program->Roles)
		{
			if (!Role.bRequired && P.Omitted.Contains(Role.Id)) continue;
			if (!Lead) Lead = &Role;
			if (C.List == "Roles" && C.Id == Role.Id) Selected = &Role;
			++Members;
		}
		if (Members < 2 || !Lead || Lead->Beat <= 0. || Lead->Beat > P.Span) return false;
		const auto& Role = Selected ? *Selected : *Lead;
		const auto* State = P.Player.State(Role.State);
		const auto* Take = State ? P.Bank->FindTake(State->Clip) : nullptr;
		if (!Take || Take->Duration <= 0. || Take->Intervals < 1) return false;
		const FSceneClock Clock{P.Span,Lead->Beat,Take->Duration,Role.Beat};
		P.Scrub(Clock.Adjacent(P.Seconds,Take->Intervals,Direction));
		return true;
	}

	void Step(const TSharedRef<FStudioContext>& C, int32 Direction)
	{
		auto& P = C->Preview.Get();
		if (P.Pinned.IsSet()) return;
		if (!Direction) { P.Scrub(0); return; }
		if (C->Screen == "physics" && P.LocalPhysics()) return;
		if (P.HasImpactSequence())
		{
			P.Scrub(AdjacentSample(P.Seconds,P.Seconds,1./FEAnimPreview::FImpactSequence::Rate,1.,Direction));
			return;
		}
		if (StepScene(*C,Direction)) return;
		const auto* Take = ActiveTake(P);
		if (!Take || Take->Duration <= 0 || Take->Intervals < 1) return;
		double World = P.Seconds, Source = P.Seconds, Rate = 1.;
		if (P.Program)
		{
			const FEAnimPlayback* Clock = &P.Player;
			FEAnimPlayback Previous;
			// At a transition the new state starts at key zero. Look just
			// behind the cut for the previous state's cadence and phase.
			if (Direction < 0 && P.Seconds > 1.e-6 && P.Player.Time() < 1.e-9 &&
				Previous.Bind(P.Program.Get()).bSuccess && Previous.Start(P.Program->Entry))
			{
				int32 Next = 0;
				World -= 1.e-6;
				P.ReplayStep(Previous, Next, 0, World);
				Clock = &Previous;
			}
			const auto* State = Clock->State(Clock->CurrentState());
			if (!State || !P.Program->Bank) return;
			Take = P.Program->Bank->FindTake(State->Clip);
			if (!Take || Take->Duration <= 0 || Take->Intervals < 1) return;
			Source = Clock->Time();
			if (State->Clock == EEAnimClock::Distance || State->Rate == 0)
			{
				// The local preview has no distance feed. Keep its host clock
				// navigable without inventing motion on a stationary track.
				Source = World;
			}
			else if (State->Clock != EEAnimClock::External) Rate = State->Rate;
		}
		P.Scrub(AdjacentSample(World, Source, Take->Duration / Take->Intervals, Rate, Direction));
	}

	constexpr uint32 TrackColors[] = {0x57d6bd, 0x79a8ff, 0xbe9af7, 0xffbd64, 0xf18e9b};

	// A source window may appear several times on a looping track. Keep its authored
	// bounds as well as the mapping for the clicked occurrence until mouse-up.
	struct FSegment
	{
		int32 Lane;
		FName List, Id;
		FString Label;
		double Start, End;
		double Origin = 0, Rate = 1, Duration = 0;
		bool bEditable = false;
		FName Take;
		bool bUnderlay = false;
		FName SourceMarker;
		TArray<FName> Coincident;
		TArray<FName> Alternate;
		int32 FirstKey = INDEX_NONE, LastKey = INDEX_NONE;
		double Earliest = 0.;
		double World(double T) const { return Origin + T / Rate; }
		double Source(double T) const { return (T - Origin) * Rate; }
	};

	double DragTime(const FSegment& Row, double DeltaSeconds, bool bRight, bool bMoveWindow, bool bSnap)
	{
		if (bSnap && Row.List == "Cues") DeltaSeconds = FMath::RoundToDouble(DeltaSeconds * 100.) * .01;
		const double Bound = bRight ? Row.End : Row.Start;
		const double Start = bRight ? Row.Start + .0001 : Row.Earliest;
		const double End = bMoveWindow ? Row.Duration - (Row.End - Row.Start)
			: !bRight && Row.End > Row.Start ? Row.End - .0001 : Row.Duration;
		return End >= Start ? FMath::Clamp(Bound + DeltaSeconds * Row.Rate, Start, End) : Bound;
	}

	// An authored zero between two sounds is a boundary even when the
	// next sound begins on that key. A rest interval is never a sound.
	template<typename F>
	void FaceIntervals(const TArray<FRichCurveKey>& Keys,F Emit)
	{
		int32 First = INDEX_NONE;
		for (int32 I=1; I<Keys.Num(); ++I)
		{
			const auto& A = Keys[I-1];
			const auto& B = Keys[I];
			const bool bSilent = FMath::IsNearlyZero(A.Value)
				&& (A.InterpMode == RCIM_Constant || (FMath::IsNearlyZero(B.Value) &&
					(A.InterpMode != RCIM_Cubic || (FMath::IsNearlyZero(A.LeaveTangent) && FMath::IsNearlyZero(B.ArriveTangent)))));
			if (!bSilent && First == INDEX_NONE) First = I-1;
			if (First != INDEX_NONE && (bSilent || FMath::IsNearlyZero(B.Value) || I == Keys.Num()-1))
			{
				const int32 Last = bSilent ? I-1 : I;
				if (Last > First) Emit(First,Last);
				First = INDEX_NONE;
			}
		}
	}

	// Move a whole facial phrase or rescale its keys at either edge in
	// one edit. Always work on a copy, rejecting float collisions before
	// modifying the channel. Shared endpoints remain single curve keys.
	bool RetimeFace(TArray<FRichCurveKey>& Keys,const FSegment& Row,double Pending,bool bEnd,bool bShiftWindow)
	{
		if (!Keys.IsValidIndex(Row.FirstKey) || !Keys.IsValidIndex(Row.LastKey) || Row.FirstKey > Row.LastKey ||
			!FMath::IsFinite(Pending) || Pending == (bEnd ? Row.End : Row.Start)) return false;
		const double A = bEnd ? Row.Start : Pending;
		const double B = bShiftWindow ? Pending+(Row.End-Row.Start) : bEnd ? Pending : Row.End;
		const bool bPoint = Row.FirstKey == Row.LastKey;
		if (A < Row.Earliest || A > Row.Duration || (!bPoint && (B <= A || B > Row.Duration+1.e-8))) return false;
		const double Scale = bPoint ? 1. : (B-A)/(Row.End-Row.Start);
		for (int32 I=Row.FirstKey; I<=Row.LastKey; ++I)
		{
			auto& Key = Keys[I];
			Key.Time = float(A + (Key.Time-Row.Start)*Scale);
			if (!FMath::IsFinite(Key.Time) || (I && Key.Time <= Keys[I-1].Time)) return false;
			if (I > Row.FirstKey) Key.ArriveTangent = float(Key.ArriveTangent/Scale);
			if (I < Row.LastKey) Key.LeaveTangent = float(Key.LeaveTangent/Scale);
		}
		return !Keys.IsValidIndex(Row.LastKey+1) || Keys[Row.LastKey].Time < Keys[Row.LastKey+1].Time;
	}

	// Sample indices, not source seconds, identify a capture observation.
	// A seek can move source time backwards, and commands can share a time.
	struct FCaptureStrip
	{
		TWeakPtr<FEAnimCapture> Recording;
		TAttribute<int32> Selection;
		TFunction<void(int32)> Choose;
		TArray<int32> Visible;
		int32 Count = 0, DragSlot = INDEX_NONE;
		bool bSurface = false, bCompared = false;

		void Index(const FEAnimCapture& Capture)
		{
			Visible.Reset();
			Count = Capture.Samples.Num();
			bCompared = Capture.bCompared;
			for (int32 I=0; I<Count; ++I)
				if (!bSurface || Capture.Samples[I].bSurface) Visible.Add(I);
		}

		int32 Slot() const
		{
			if (Visible.IsValidIndex(DragSlot)) return DragSlot;
			return Visible.IndexOfByKey(Selection.Get(INDEX_NONE));
		}

		int32 At(double Position) const
		{
			return Visible.IsEmpty() ? INDEX_NONE : FMath::Clamp(FMath::FloorToInt(Position),0,Visible.Num()-1);
		}

		void Select(const FStudioContext& C,int32 Index)
		{
			const auto Active = Recording.Pin();
			if (!Active || Active != C.Capture || !Visible.IsValidIndex(Index) || !Choose) return;
			const int32 Sample = Visible[Index];
			if (!Active->Samples.IsValidIndex(Sample) || (bSurface && !Active->Samples[Sample].bSurface)) return;
			Choose(Sample);
		}

		FString Label() const
		{
			const int32 Index = Slot();
			return Visible.IsValidIndex(Index) ? FString::Printf(TEXT("#%d"),Visible[Index]) : FString(TEXT("—"));
		}
	};

	class STrackBoard final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(STrackBoard) {}
			SLATE_ATTRIBUTE(TOptional<double>, ObserverDelay)
			SLATE_ARGUMENT(TSharedPtr<FCaptureStrip>, CaptureStrip)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args, TSharedRef<FStudioContext> InContext)
		{
			C = InContext;
			ObserverDelay = Args._ObserverDelay;
			Capture = Args._CaptureStrip;
			SetClipping(EWidgetClipping::ClipToBounds);
			SetToolTipText(TAttribute<FText>::CreateSP(this, &STrackBoard::TrackTip));
			if (Capture) BuildCapture(); else RefreshTracks();
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(330,130); }
		virtual bool SupportsKeyboardFocus() const override { return Capture.IsValid(); }
		virtual FReply OnKeyDown(const FGeometry&,const FKeyEvent& Event) override
		{
			if (!Capture || Capture->Visible.IsEmpty() || Event.IsControlDown() || Event.IsCommandDown()) return FReply::Unhandled();
			const auto Key = Event.GetKey();
			const int32 Last = Capture->Visible.Num()-1;
			if (Key == EKeys::Left || Key == EKeys::Right)
				Capture->Select(*C,FMath::Clamp(Capture->Slot()+(Key == EKeys::Right ? 1 : -1),0,Last));
			else if (Key == EKeys::Home || Key == EKeys::End) Capture->Select(*C,Key == EKeys::Home ? 0 : Last);
			else return FReply::Unhandled();
			return FReply::Handled();
		}

		FText TrackTip() const
		{
			if (Capture)
			{
				if (Segments.IsValidIndex(Hover)) return FText::FromString(Segments[Hover].Label);
				return NSLOCTEXT("EAnim","SampleSeek","Drag to inspect a recorded sample. The live actor is unaffected.");
			}
			if (!Segments.IsValidIndex(Hover))
			{
				if (bLocalTrace) return NSLOCTEXT("EAnim","ImpactTrace","Time since impact. Click to leave the trace and seek the animation.");
				if (C->Screen == "time") return NSLOCTEXT("EAnim","LocalCueTrack","Right-click to add a trigger at the playhead. Drag a local cue or a window edge to retime it.");
				return NSLOCTEXT("EAnim","StudioTracks","Drag the ruler to scrub. Drag a cue or window to move it. Drag a window edge to resize. Click a block to select its source.");
			}
			const auto& Row = Segments[Hover];
			FString Tip = FString::Printf(TEXT("%s · %.0f"), *Row.Label, 1000. * Row.World(Row.Start));
			if (Row.End > Row.Start) Tip += FString::Printf(TEXT("–%.0f"), 1000. * Row.World(Row.End));
			Tip += TEXT(" ms");
			if (C->Screen == "net" && Row.Lane == 4 && PreviousDelay.IsSet())
				Tip += TEXT(" · User-selected local replay delay");
			if (Row.List == "Takes" && Row.Lane == 1)
				Tip += TEXT(" · Ctrl-click to snap to the nearest baked sample");
			if (!Row.SourceMarker.IsNone())
				Tip += TEXT(" · Ctrl-click to edit the marker on ") + Row.Take.ToString();
			else if (Row.List == "States" || Row.List == "Cues")
				Tip += TEXT(" · Ctrl-click to inspect the source record");
			if (!Row.Alternate.IsEmpty())
			{
				Tip += TEXT("\nActive cue · ") + Row.Id.ToString() + TEXT("\nSame offset on another branch · ") +
					FString::JoinBy(Row.Alternate,TEXT(", "),[](FName Id){ return Id.ToString(); });
			}
			if (!Row.Coincident.IsEmpty()) Tip += TEXT(" · Click to choose a cue");
			if (Row.bEditable)
			{
				Tip += Row.End > Row.Start ? TEXT(" · Drag to move or resize") : TEXT(" · Drag to move");
				if (Row.List == "Cues") Tip += TEXT(" · Shift for unsnapped timing");
				if (Row.List == "Channels" && Row.LastKey > Row.FirstKey)
					Tip += TEXT(" · Moves the underlying curve keys, including shared endpoints");
			}
			return FText::FromString(Tip);
		}

		void Rewind()
		{
			Step(C.ToSharedRef(), 0);
			if (bLocalTrace) RefreshTracks();
		}

		bool CanShowWarpWindows() const
		{
			return C->Screen == "ik" && C->Program && !C->Program->Constraints.IsEmpty();
		}

		bool WarpWindowsVisible() const { return bWarpWindows && CanShowWarpWindows(); }

		void ToggleWarpWindows()
		{
			bWarpWindows = !bWarpWindows;
			RefreshTracks();
		}

		bool Simulating() const { return !bPinned && C->Screen == "physics" && C->Preview->LocalPhysics(); }
		double ReadTime() const
		{
			if (Capture) return FMath::Max(0.,Capture->Slot()+.5);
			return bLocalTrace ? FMath::Max(0., PhysicsTime) : C->Preview->Seconds;
		}
		TSharedPtr<FCaptureStrip> Capture;
		double ReadSpan() const { return bLocalTrace ? FMath::Max(Span, FMath::CeilToDouble(PhysicsTime * 2.) * .5) : Span; }
		FText ClockLabel() const
		{
			if (Capture) return FText::FromString(Capture->bSurface ? TEXT("· Surface samples") : TEXT("· Capture"));
			if (C->Preview->HasImpactSequence()) return FText::FromString(TEXT("· Chaos replay"));
			if (bLocalTrace) return FText::FromString(Simulating() ? TEXT("· Physics") : TEXT("· Last impact"));
			return FText::FromString(bPinned ? TEXT("· Live PIE") : TEXT("· Preview take"));
		}

		virtual FCursorReply OnCursorQuery(const FGeometry& G, const FPointerEvent& E) const override
		{
			const FPoint P(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
			if (bPinned || P.X < GutterWidth(G.GetLocalSize().X)) return FCursorReply::Unhandled();
			bool bRight = false;
			const int32 Index = Hit(G, P, bRight);
			if (Segments.IsValidIndex(Index) && Segments[Index].bEditable) return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
			return FCursorReply::Cursor(EMouseCursor::Crosshairs);
		}

		virtual void Tick(const FGeometry&, double, float) override
		{
			if (Capture)
			{
				const auto File = Capture->Recording.Pin();
				if (File && (File->Samples.Num() != Capture->Count || File->bCompared != Capture->bCompared)) BuildCapture();
				const double NowAt = ReadTime();
				if (LastPosition != NowAt) { LastPosition = NowAt; Invalidate(EInvalidateWidgetReason::Paint); }
				return;
			}
			const auto& P = C->Preview.Get();
			const auto* Live = Playback(P);
			const FName Now = Live ? Live->CurrentState() : P.Take;
			if (P.Commands.Num() != CommandCount || P.Pinned.IsSet() != bPinned || (bPinned && Now != Current)
				|| P.Span != Span || P.Program.Get() != Snapshot.Get() || P.Take != TakeId
				|| !(P.Pinned == LastPin) || ObserverDelay.Get(TOptional<double>()) != PreviousDelay)
				RefreshTracks();
			if (C->Screen == "physics")
			{
				if (bPinned || P.LocalPhysics()) ObservePhysics(P);
				else if (bLocalTrace && (P.Seconds != LocalStart || P.bPlaying)) RefreshTracks();
			}
			if (LastPosition != P.Seconds)
			{
				LastPosition = P.Seconds;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle&, bool) const override
		{
			const FCanvas Draw{G, Out, Layer};
			const FPoint Size(G.GetLocalSize());
			const float Gutter = GutterWidth(Size.X);
			const bool bCompact = Gutter <= 75;
			const float H = Size.Y / 6, W = FMath::Max(1.f, Size.X - Gutter);
			const double DisplaySpan = ReadSpan();
			const auto X = [&](double Seconds){ return Gutter + W * FMath::Clamp(Seconds / DisplaySpan, 0., 1.); };
			Draw.Rect(0, FPoint::ZeroVector, Size, Ink(0x14161a));
			for (int32 I = 0; I < 6; ++I)
			{
				const float Y = I * H, Mid = Y + (H - 1) * .5f;
				Draw.Rect(1, FPoint(0,Y), FPoint(Size.X,H-1), Ink(!I ? 0x20242b : I % 2 ? 0x1b1e23 : 0x202329));
				if (I) Draw.Rect(2, FPoint(bCompact ? 5 : 10,Mid-3.5f), FPoint(7,7), Ink(TrackColors[I-1]), 1);
				const int32 MaxChars = bCompact ? 10 : Gutter < 100 ? 11 : Gutter < 120 ? 13 : 15;
				Draw.Text(2, FPoint((I ? 24 : 10) - (bCompact ? 5 : 0), Mid-9), Short(Names[I],MaxChars), bCompact ? 10.f : 11.5f, 0xc1cad6);
			}
			Draw.Rect(2, FPoint(Gutter-1,0), FPoint(1,Size.Y), Ink(0x101215));
			for (int32 I = 0; I < 32; ++I)
			{
				const float Left = Gutter + FMath::RoundToFloat(W * I / 32.f - .001f);
				Draw.Rect(2, FPoint(Left,H-6), FPoint(1,5), Ink(0x626b79));
				if (I % 4 == 0)
				{
					if (!bCompact || I % 8 == 0)
					{
						const double Milliseconds = FMath::RoundToDouble(DisplaySpan * 1000000. * I / 32.) * .001;
						const double Slot = DisplaySpan * I / 32.;
						if (!Capture) Draw.Text(2, FPoint(Left+3,H-(H<26 ? 17 : 20)), FString::Printf(TEXT("%g"), Milliseconds), 10, 0xa6afbd, false, true);
						else if (!Capture->Visible.IsEmpty() && (I == 0 || Capture->At(Slot) != Capture->At(Slot - DisplaySpan/(bCompact ? 4. : 8.))))
							Draw.Text(2, FPoint(Left+3,H-20), FString::FromInt(Capture->Visible[Capture->At(Slot)]), 10, 0xa6afbd, false, true);
					}
					for (int32 Rail = 1; Rail < 6; ++Rail)
						Draw.Rect(2, FPoint(Left,H*Rail), FPoint(1,H-1), Ink(Rail % 2 ? 0x292c31 : 0x2e3136));
				}
			}
			if (!bLocalTrace && H >= 17 && (IsHovered() || HasKeyboardFocus() || !C->Preview->Bank))
			{
				for (int32 I = 0; I < 5; ++I)
					if (!Hints[I].IsEmpty()) Draw.Text(3, FPoint(Gutter+8, H*(I+1.5f)-8), Short(Hints[I], int32((W-16)/6)), 11, 0xa6afbd);
			}
			// Keep the action highlight when Details is inspecting a layer,
			// marker or constraint. An explicit state selection takes precedence.
			const auto* Live = Playback(*C->Preview);
			const FName Highlight = !Capture && C->List == "States" && !C->Id.IsNone() ? C->Id : Live ? Live->CurrentState() : NAME_None;
			for (int32 I = 0; I < Segments.Num(); ++I)
			{
				const auto& Segment = Segments[I];
				const double Begin = I == Drag && !bEnd ? Pending : Segment.Start;
				const double End = I == Drag && bShiftWindow ? Pending + Segment.End - Segment.Start :
					I == Drag && bEnd ? Pending : Segment.End;
				const float Left = X(Segment.World(Begin));
				const float Top = (Segment.Lane + 1) * H;
				const uint32 RGB = TrackColors[Segment.Lane];
				const bool bSelected = Segment.Lane == 1 && Segment.List == "States" && Segment.Id == Highlight;
				const bool bHover = I == Hover || I == Drag;
				// CSS mixes the track color in sRGB (21% fill and a 60% border over it).
				static constexpr uint32 Fill[] = {0x24413f,0x2c374d,0x3a344c,0x483b2d,0x453238};
				static constexpr uint32 Edge[] = {0x439a8b,0x5a7bb8,0x8971b3,0xb6894e,0xac6973};
				const float FontSize = bCompact ? 10.f : 11.5f;
				if (End > Begin)
				{
					const float Width = FMath::Max(2.f, float(X(Segment.World(End)) - Left - 2));
					const float Border = bSelected ? 2.f : 1.f;
					const float BlockHeight = H - 7;
					// Keep the sync diamond readable when a contact spans it. The
					// contact strip expands to its full labeled window on hover.
					if (Segment.bUnderlay && !bHover)
					{
						Draw.Rect(3, FPoint(Left,Top+H-6), FPoint(Width,2), Ink(Edge[Segment.Lane]), 1);
						continue;
					}
					Draw.Rect(3, FPoint(Left,Top+3), FPoint(Width,BlockHeight), Ink(bHover ? RGB : Edge[Segment.Lane]), 3);
					if (bSelected)
						Draw.Rect(4, FPoint(Left+1,Top+4), FPoint(Width-2,BlockHeight-2), Ink(RGB), 2);
					Draw.Rect(5, FPoint(Left+Border,Top+3+Border), FPoint(Width-2*Border,BlockHeight-2*Border),
						Ink(Fill[Segment.Lane]) * (bHover ? 1.7f : 1.f), bSelected ? 1 : 2);
					if (bHover && Segment.bEditable)
					{
						Draw.Rect(6, FPoint(Left+1,Top+6), FPoint(2,BlockHeight-6), Ink(RGB), 1);
						Draw.Rect(6, FPoint(Left+Width-3,Top+6), FPoint(2,BlockHeight-6), Ink(RGB), 1);
					}
					if (H >= 17 && Width > 10)
					{
						const FGeometry Clip = G.MakeChild(FPoint(Width-8,BlockHeight), FSlateLayoutTransform(FPoint(Left+7,Top+3)));
						Out.PushClip(FSlateClippingZone(Clip));
						Draw.Text(6, FPoint(Left+7, Top+(H-1)*.5f-8.5f), Segment.Label, FontSize, RGB);
						Out.PopClip();
					}
				}
				else
				{
					const FPoint At(Left-1, Top + (H-1)*.5f);
					Draw.Diamond(7, At, bCompact ? 6.f : 8.f, bHover ? 0xffffff : RGB);
					const float Gap = bCompact ? 6.f : 10.f;
					const float TextWidth = Segment.Label.Len() * (bCompact ? 5.5f : 6.f);
					const float Offset = At.X + Gap + TextWidth > Size.X && At.X - Gap - TextWidth > Gutter
						? -Gap - TextWidth : Gap;
					Draw.Text(7, At+FPoint(Offset,-8), Segment.Label, bCompact ? 10.f : 11.f, RGB);
				}
			}
			const float Time = X(ReadTime());
			Draw.Rect(8, FPoint(FMath::Min(Time, Size.X-1),0), FPoint(1,Size.Y), Ink(Gold));
			Draw.Rect(8, FPoint(Time-5,0), FPoint(12,8), Ink(Gold));
			for (int32 I = 0; I < 5; ++I) Draw.Rect(8, FPoint(Time-5+I,8+I), FPoint(12-2*I,1), Ink(Gold));
			return Layer + 8;
		}


		virtual FReply OnMouseButtonDown(const FGeometry& G, const FPointerEvent& E) override
		{
			if (Capture)
			{
				const FPoint Click(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
				if (E.GetEffectingButton() != EKeys::LeftMouseButton || Click.X < GutterWidth(G.GetLocalSize().X)) return FReply::Unhandled();
				Capture->DragSlot = Capture->At(WorldTime(G,Click.X));
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this));
			}
			if (C->Preview->Pinned.IsSet()) return FReply::Unhandled();
			if (bLocalTrace || Simulating())
			{
				if (E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
				const FPoint At(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
				if (At.X < GutterWidth(G.GetLocalSize().X)) return FReply::Unhandled();
				// A local Chaos trace cannot be replayed from a pose. Seeking
				// exits takeover and returns to the actual motion program.
				C->Preview->Scrub(WorldTime(G, At.X));
				RefreshTracks();
				return FReply::Handled();
			}
			if (!C->Preview->Bank && E.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				C->Pick();
				return FReply::Handled();
			}
			const FPoint Pos(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
			if (Pos.X < GutterWidth(G.GetLocalSize().X)) return FReply::Unhandled();
			if (E.GetEffectingButton() == EKeys::LeftMouseButton && (E.IsControlDown() || E.IsCommandDown()))
			{
				bool bRight = false;
				const int32 Index = Hit(G,Pos,bRight);
				if (Segments.IsValidIndex(Index))
				{
					const auto& Row = Segments[Index];
					if (InspectMarker(Row)) return FReply::Handled();
					if (Row.List == "Takes" && Row.Lane == 1 && C->Bank)
					{
						const auto* Source = C->Bank->FindTake(Row.Id);
						if (Source && Source->Duration > 0. && Source->Intervals > 0)
						{
							const double Frame = Source->Duration / Source->Intervals;
							C->Preview->Scrub(Frame*FMath::RoundToDouble(WorldTime(G,Pos.X)/Frame));
							return FReply::Handled();
						}
					}
					if (C->Program && (Row.List == "States" || Row.List == "Cues"))
					{
						const FName List = Row.List, Id = Row.Id;
						C->Preview->bPlaying = false;
						C->Navigate(List == "States" ? "graph" : "time");
						C->Select(List,Id);
						return FReply::Handled();
					}
				}
			}
			if (E.GetEffectingButton() == EKeys::RightMouseButton && C->Screen == "time" && C->Program)
			{
				C->Preview->Scrub(WorldTime(G, Pos.X));
				TriggerMenu(SharedThis(this), E, C.ToSharedRef());
				return FReply::Handled();
			}
			if (E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			C->Preview->bPlaying = false;
			AnchorX = Pos.X;
			Drag = Hit(G, Pos, bEnd);
			DragBank = C->Bank;
			DragProgram = C->Program;
			bChanged = false;
			bShiftWindow = false;
			if (Segments.IsValidIndex(Drag))
			{
				const auto& Row = Segments[Drag];
				const double Down = WorldTime(G, AnchorX);
				const double Grip = 7. * Span / FMath::Max(1.f, float(G.GetLocalSize().X) - GutterWidth(G.GetLocalSize().X));
				bShiftWindow = Row.bEditable && Row.End > Row.Start && Down > Row.World(Row.Start) + Grip && Down < Row.World(Row.End) - Grip;
				if (bShiftWindow) bEnd = false;
				Pending = bEnd ? Row.End : Row.Start;
				// Clicking a block seeks through it. A marker's label is also a
				// pick target, so resolve it to the exact source crossing.
				C->Preview->Scrub(Row.End > Row.Start ? Down : Row.World(Row.Start));
			}
			else C->Preview->Scrub(WorldTime(G, Pos.X));
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		virtual FReply OnMouseMove(const FGeometry& G, const FPointerEvent& E) override
		{
			const FPoint Pos(G.AbsoluteToLocal(E.GetScreenSpacePosition()));
			bool bAtEnd = false;
			const int32 Index = Hit(G, Pos, bAtEnd);
			if (Index != Hover)
			{
				Hover = Index;
				Invalidate(EInvalidateWidgetReason::Paint);
			}
			if (!HasMouseCapture() || !E.IsMouseButtonDown(EKeys::LeftMouseButton)) return FReply::Unhandled();
			if (Capture)
			{
				Capture->DragSlot = Capture->At(WorldTime(G,Pos.X));
				Invalidate(EInvalidateWidgetReason::Paint);
				return FReply::Handled();
			}
			if (FMath::Abs(Pos.X - AnchorX) > 2) bChanged = true;
			const double At = WorldTime(G, Pos.X);
			if (!Segments.IsValidIndex(Drag) || !Segments[Drag].bEditable)
			{
				if (bChanged || Drag == INDEX_NONE) C->Preview->Scrub(At);
			}
			else if (bChanged)
			{
				const auto& Item = Segments[Drag];
				// Use pointer displacement so a grab on the text or just inside
				// the handle cannot jump to the mouse. Cue snapping is in world
				// milliseconds, then converted through this occurrence's clock.
				const double Delta = (Pos.X - AnchorX) * Span / FMath::Max(1.f, float(G.GetLocalSize().X) - GutterWidth(G.GetLocalSize().X));
				Pending = DragTime(Item, Delta, bEnd, bShiftWindow, !E.IsShiftDown());
				C->Preview->Scrub(Item.World(Pending));
			}
			Invalidate(EInvalidateWidgetReason::Paint);
			return FReply::Handled();
		}
		virtual void OnMouseLeave(const FPointerEvent& E) override
		{
			SLeafWidget::OnMouseLeave(E);
			Hover = INDEX_NONE;
			Invalidate(EInvalidateWidgetReason::Paint);
		}
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& E) override
		{
			if (!HasMouseCapture() || E.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
			if (Capture)
			{
				Capture->Select(*C,Capture->DragSlot);
				return FReply::Handled().ReleaseMouseCapture();
			}
			if (Segments.IsValidIndex(Drag) && !C->Preview->Pinned.IsSet())
			{
				const FSegment Row = Segments[Drag];
				Drag = INDEX_NONE;
				if (bChanged && Row.bEditable) Commit(Row);
				else if (!bChanged && !Row.Coincident.IsEmpty())
				{
					FMenuBuilder Menu(true,nullptr);
					for (const auto Id : Row.Coincident)
						Menu.AddMenuEntry(Row.Alternate.Contains(Id) ? FText::FromString(Id.ToString()+TEXT(" · alternate branch")) : FText::FromName(Id), FText(), FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([Context=C,Document=TWeakObjectPtr<UEAnimMotionProgram>(C->Program),Id]
							{
								if (!Document.IsValid() || Context->Program != Document.Get() || Context->Asset != Document.Get()) return;
								if (Document->Cues.ContainsByPredicate([Id](const auto& Cue){ return Cue.Id == Id; })) Context->Select("Cues",Id);
							})));
					FSlateApplication::Get().PushMenu(SharedThis(this),FWidgetPath(),Menu.MakeWidget(),E.GetScreenSpacePosition(),FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu));
				}
				else if (!bChanged && Row.bEditable && Row.List.IsNone() && Row.Take == C->Id && C->List == "Takes" &&
					DragBank.IsValid() && C->Bank == DragBank.Get() && C->Asset == C->Bank)
				{
					C->TakeMarkers.Add(Row.Take,Row.Id);
					C->Rebuild();
				}
				else if (!bChanged && C->Asset && !Row.List.IsNone() &&
					(Row.List == C->List || (C->Screen == "graph" && Row.List == "States")) &&
					EAnimEditor::Ids(C->Asset, Row.List).Contains(Row.Id))
					C->Select(Row.List, Row.Id);
			}
			return FReply::Handled().ReleaseMouseCapture();
		}
		virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override
		{
			if (Capture) Capture->DragSlot = INDEX_NONE;
			Drag = INDEX_NONE;
			Invalidate(EInvalidateWidgetReason::Paint);
		}

	private:
		TSharedPtr<FStudioContext> C;
		TWeakObjectPtr<UEAnimMotionProgram> Snapshot;
		TWeakObjectPtr<UEAnimMotionBank> DragBank;
		TWeakObjectPtr<UEAnimMotionProgram> DragProgram;
		TAttribute<TOptional<double>> ObserverDelay;
		TOptional<double> PreviousDelay;
		FEAnimHandle LastPin;
		int32 RootInterval = INDEX_NONE, DriveInterval = INDEX_NONE, RecoveryInterval = INDEX_NONE;
		int64 LastImpact = -1;
		double PhysicsTime = -1, LocalStart = 0;
		bool bLocalTrace = false;
		int32 MotionInterval = INDEX_NONE;
		TWeakObjectPtr<UEAnimPhysics> ObservedPhysics;
		TArray<FSegment> Segments;
		FString Names[6], Hints[5];
		int32 CommandCount = 0, Drag = INDEX_NONE, Hover = INDEX_NONE;
		bool bPinned = false, bChanged = false, bEnd = false, bWarpWindows = false, bShiftWindow = false;
		FName Current, TakeId;
		float AnchorX = 0;
		double Span = 1, Pending = 0, LastPosition = -1;

		float GutterWidth(float Width) const
		{
			// Match the workspace breakpoints, including compact docked editors.
			return Width <= 390 ? 75.f : C->DetailsWidth <= 220 ? 88.f : C->DetailsWidth <= 254 ? 105.f : 123.f;
		}

		double WorldTime(const FGeometry& G, float X) const
		{
			const float Gutter = GutterWidth(G.GetLocalSize().X);
			return FMath::Min(Span, ReadSpan() * FMath::Clamp((X - Gutter) / FMath::Max(1.f, float(G.GetLocalSize().X) - Gutter), 0.f, 1.f));
		}
		int32 Hit(const FGeometry& G, FPoint P, bool& bRight) const
		{
			const FPoint Size(G.GetLocalSize());
			const int32 Lane = FMath::FloorToInt(6 * P.Y / FMath::Max(Size.Y, 1.f)) - 1;
			const float Gutter = GutterWidth(Size.X);
			const double Scale = (Size.X - Gutter) / ReadSpan();
			int32 Best = INDEX_NONE;
			double Gap = DBL_MAX;
			for (int32 I = Segments.Num()-1; I >= 0; --I)
			{
				const auto& Row = Segments[I];
				if (Row.Lane != Lane) continue;
				// A compact contact strip under a sync key should not intercept
				// clicks on the diamond or its label higher up in the lane.
				if (Row.bUnderlay && I != Hover && P.Y < Size.Y*(Lane+2)/6.f-9.f) continue;
				const double A = Gutter + Scale * Row.World(Row.Start);
				const double B = Row.End > Row.Start ? Gutter + Scale * Row.World(Row.End) : A;
				if (A == B)
				{
					const double Width = Row.Label.Len() * (Gutter <= 75 ? 5.5 : 6.);
					const double Pad = Gutter <= 75 ? 6. : 10.;
					const bool bFlipped = A - 1 + Pad + Width > Size.X && A - 1 - Pad - Width > Gutter;
					if (P.X < A - (bFlipped ? Pad + Width + 1 : 7) || P.X > A + (bFlipped ? 7 : Pad + Width)) continue;
				}
				else if (P.X < A-7 || P.X > B+7) continue;
				const double L = FMath::Abs(A-P.X), R = FMath::Abs(B-P.X);
				if (FMath::Min(L,R) >= Gap) continue;
				bRight = R < L;
				Best = I;
				Gap = FMath::Min(L,R);
			}
			return Best;
		}

		bool InspectMarker(const FSegment& Row)
		{
			if (Row.SourceMarker.IsNone() || !C->Bank || !C->Select || !C->Navigate) return false;
			const FName TakeIdToOpen = Row.Take, MarkerId = Row.SourceMarker;
			const auto* Take = C->Bank->FindTake(TakeIdToOpen);
			if (!Take || !Take->Markers.ContainsByPredicate([MarkerId](const auto& M){ return M.Id == MarkerId; })) return false;
			C->Preview->bPlaying = false;
			C->TakeMarkers.Add(TakeIdToOpen, MarkerId);
			C->Navigate("bank");
			C->Select("Takes",TakeIdToOpen);
			return true;
		}

		void Commit(const FSegment& Row)
		{
			const auto Apply = [&](auto& Source)
			{
				double& Time = bEnd ? Source.End : Source.Time;
				if (Time == Pending || Time != (bEnd ? Row.End : Row.Start) || (bShiftWindow && Source.End != Row.End)) return;
				{
					const FScopedTransaction Tx(NSLOCTEXT("EAnim","RetimeMarker","Retime animation marker"));
					C->Asset->Modify();
					if (bShiftWindow) Source.End = FMath::Min(Row.Duration, Pending + (Row.End - Row.Start));
					Time = Pending;
					C->Asset->PostEditChange();
				}
				if (Row.List == "Cues" && C->List == Row.List) C->Id = Row.Id;
				C->Refresh();
			};
			if (Row.List == "Channels")
			{
				auto* Program = DragProgram.Get();
				if (!Program || C->Program != Program || C->Asset != Program || C->Screen != "face" ||
					!Snapshot.IsValid() || C->Preview->Program.Get() != Snapshot.Get() || C->Preview->Pinned.IsSet()) return;
				const auto Match = [&Row](const auto& Item){ return Item.Id == Row.Id; };
				auto* Channel = Program->Channels.FindByPredicate(Match);
				const auto* Before = Snapshot->Channels.FindByPredicate(Match);
				if (!Channel || !Before || Channel->Curve.ExternalCurve || Before->Curve.ExternalCurve) return;
				auto* Curve = Channel->Curve.GetRichCurve();
				const auto* Displayed = Before->Curve.GetRichCurveConst();
				if (!Curve || !Displayed || Displayed->GetConstRefOfKeys() != Curve->GetConstRefOfKeys()) return;
				auto Keys = Curve->GetConstRefOfKeys();
				if (!RetimeFace(Keys,Row,Pending,bEnd,bShiftWindow)) return;
				{
					const FScopedTransaction Tx(NSLOCTEXT("EAnim","RetimeFace","Retime facial animation"));
					Program->Modify();
					Curve->SetKeys(Keys);
					Program->PostEditChange();
				}
				C->List = "Channels";
				C->Id = Row.Id;
				C->Refresh();
				return;
			}
			if (Row.List == "Cues")
			{
				auto* Program = Cast<UEAnimMotionProgram>(C->Asset);
				if (!Program) return;
				if (auto* Cue = Program->Cues.FindByPredicate([&](const auto& R){return R.Id == Row.Id;})) Apply(*Cue);
			}
			else if (auto* Bank = DragBank.Get())
			{
				const auto* Take = Bank->Takes.FindByPredicate([&](const auto& T){ return T.Id == Row.Take; });
				const auto* Marker = Take ? Take->Markers.FindByPredicate([&](const auto& M){ return M.Id == Row.Id; }) : nullptr;
				if (!Marker || Marker->Time != Row.Start || Marker->End != Row.End) return;
				auto Next = *Marker;
				if (bEnd) Next.End = Pending;
				else Next.Time = Pending;
				if (bShiftWindow) Next.End = FMath::Min(Row.Duration,Pending + (Row.End-Row.Start));
				EditTakeMarker(*C,Bank,Row.Take,*Marker,Next);
			}
		}

		void Add(int32 Lane, FName List, FName Id, double Start, double End, FString Text = {})
		{
			Segments.Add(FSegment{Lane, List, Id, Text.IsEmpty() ? Id.ToString() : MoveTemp(Text), Start, End});
		}

		void SourceRows(const UEAnimMotionProgram* Program, const FEAnimState* State, const FEAnimTake& T,
			double Origin, double Rate, double ActiveFrom, double ActiveTo)
		{
			if (Rate <= 0 || T.Duration <= 0) return;
			const bool bProgram = Program && State;
			const auto Insert = [&](int32 Lane, FName List, FName Id, const FString& Text, double A, double B, bool bCanEdit)
			{
				FSegment Item{Lane, List, Id, Text, A, B, Origin, Rate, T.Duration, bCanEdit && !bPinned, T.Id};
				if (Item.World(A) < ActiveFrom - .00001 || Item.World(A) > ActiveTo + .00001) return;
				if (bProgram && List.IsNone()) Item.SourceMarker = Id;
				if (B > A && Item.World(A) >= ActiveTo - 1.e-9) return;
				if (B > A && Item.World(B) > ActiveTo + .00001)
				{
					Item.End = Item.Source(ActiveTo);
					Item.bEditable = false;
				}
				// Contacts from concurrent clips can overlap. Display the union for
				// each effector on the read-only program lane. Bank handles stay separate.
				if (bProgram && Lane == 4 && List.IsNone() && Item.End > Item.Start)
				{
					for (int32 I = Segments.Num() - 1; I >= 0; --I)
					{
						const FSegment& Other = Segments[I];
						if (Other.Lane != Lane || !Other.List.IsNone() || Other.Id != Id || Other.End <= Other.Start) continue;
						if (Other.World(Other.End) < Item.World(Item.Start) || Other.World(Other.Start) > Item.World(Item.End)) continue;
						Item.Start = FMath::Min(Item.Start, Item.Source(Other.World(Other.Start)));
						Item.End = FMath::Max(Item.End, Item.Source(Other.World(Other.End)));
						Segments.RemoveAt(I);
					}
				}
				Segments.Add(MoveTemp(Item));
			};
			if (bProgram)
			{
				for (const auto& Cue : Program->Cues)
				{
					if (!Cue.bEnabled || Cue.State != State->Id) continue;
					// Trigger-only cues belong to the action timeline. Marker rows show the take’s events.
					const double End = Cue.bWindow ? Cue.End : -1.;
					// A claim already has its own editable block. Drawing the same
					// window again can obscure an impulse at the state boundary.
					if (!Cue.Claim.IsNone()) Insert(2, "Cues", Cue.Id, Cue.Claim.ToString(), Cue.Time, End, C->Asset == C->Program);
					if (Cue.Claim.IsNone() && (C->Screen == "time" || Cue.Trigger.IsNone()))
						Insert(C->Screen == "time" ? 4 : 3, "Cues", Cue.Id, Cue.Id.ToString(), Cue.Time, End, C->Asset == C->Program);
				}
			}
			for (const auto& Mark : T.Markers)
			{
				const bool bContact = Mark.Kind == EEAnimMarkerKind::Contact;
				if (bProgram && bContact && C->Screen == "time") continue;
				const int32 Lane = bProgram ? (bContact ? 4 : 3) : 2;
				if (bProgram && Lane == 4 && (C->Screen == "scene" || C->Screen == "net" ||
					WarpWindowsVisible())) continue;
				Insert(Lane, NAME_None, Mark.Id, Mark.Id.ToString(), Mark.Time, Mark.End, !bProgram && C->Asset == C->Bank);
			}
		}

		// Advance an independent player across actual command and source boundaries.
		// Never advance or mutate the live preview, nor predict future PIE commands.
		void BuildProgram(const FEAnimPreview& P)
		{
			FEAnimPlayback Runtime;
			if (!Runtime.Bind(P.Program.Get()).bSuccess || !Runtime.Start(P.Program->Entry)) return;
			int32 Next = 0;
			P.ReplayStep(Runtime, Next, 0, 0);
			const auto& Tracks = Runtime.GetTracks();
			if (Tracks.IsEmpty()) return;
			int32 BaseTrack = 0, Overlay = 1;
			if (Tracks.Num() > 1)
			{
				// When a parallel loop sends the primary action its triggers, show
				// that loop as the timing reference. Otherwise use the base override.
				const FName Primary = Runtime.State(Tracks[0].State)->Group;
				TSet<FName> ActionTriggers;
				for (const auto& Rule : P.Program->Rules)
					if (const auto* From = Runtime.State(Rule.From); From && From->Group == Primary && Rule.Policy != EEAnimInterrupt::Reject)
						ActionTriggers.Add(Rule.Trigger);
				TSet<FName> Drivers;
				for (const auto& Cue : P.Program->Cues)
					if (Cue.bEnabled && ActionTriggers.Contains(Cue.Trigger)) Drivers.Add(Cue.State);
				int64 Lowest = MAX_int64;
				for (int32 I = 0; I < Tracks.Num(); ++I)
				{
					const auto* State = Runtime.State(Tracks[I].State);
					if (I > 0 && State->bLoop && State->Rate > 0 && Drivers.Contains(State->Id))
					{
						BaseTrack = I;
						break;
					}
					const auto* Binding = P.Program->Layers.FindByPredicate([&](const auto& Row){ return Row.Id == State->Layer; });
					if (Binding && Binding->Mode > EEAnimLayerMode::Override) continue;
					const int64 Priority = Binding ? Binding->Rank() : MIN_int64;
					if (Priority < Lowest)
					{
						Lowest = Priority;
						BaseTrack = I;
					}
				}
				Overlay = BaseTrack == 0 ? 1 : 0;
				const FEAnimState* Selected = C->List == "States" ? Runtime.State(C->Id) : nullptr;
				for (int32 I = 0; I < Tracks.Num(); ++I)
					if (I != BaseTrack && Selected && Runtime.State(Tracks[I].State)->Group == Selected->Group) Overlay = I;
				const auto* Main = Runtime.State(Tracks[BaseTrack].State);
				Names[1] = Main->Group.IsNone() ? TEXT("Base") : Short(Main->Group.ToString(), 15);
				const auto* Other = Runtime.State(Tracks[Overlay].State);
				Names[2] = Other->Group.IsNone() ? TEXT("States") : Short(Other->Group.ToString(), 15);
			}

			// Each group runs on its own source clock. The first two rows follow the
			// base and selected overlay, while cue and contact lanes include all groups.
			struct FWindow { FName State; double Begin, Source, Previous; bool bFinished; };
			TArray<FWindow> Windows;
			for (const auto& Track : Tracks)
				Windows.Add(FWindow{Track.State, 0, Track.Seconds, Track.Seconds, Track.bFinished});
			double World = 0;
			for (int32 Pass = 0; World < Span && Pass < 4096; ++Pass)
			{
				const double Wake = Runtime.NextWake();
				double To = FMath::Min(Span, World + (Wake > 1.e-8 ? Wake : FMath::Max(Span/512, 1./120)));
				if (P.Commands.IsValidIndex(Next)) To = FMath::Min(To, P.Commands[Next].At);
				for (const auto& Track : Tracks)
				{
					const auto* S = Runtime.State(Track.State);
					if (!S || !S->bLoop || S->Rate <= 0 || S->Clock == EEAnimClock::Distance) continue;
					const auto* T = P.Program->Bank->FindTake(S->Clip);
					if (!T || T->Duration <= 0) continue;
					const double Phase = FMath::Fmod(Track.Seconds, T->Duration);
					const double Left = T->Duration - Phase;
					To = FMath::Min(To, World + (Left < 1.e-9 ? T->Duration : Left) / (S->Clock == EEAnimClock::External ? 1. : S->Rate));
				}
				if (To <= World) break;
				P.ReplayStep(Runtime, Next, World, To);
				for (int32 I = 0; I < Tracks.Num() && I < Windows.Num(); ++I)
				{
					auto& Window = Windows[I];
					const auto& Track = Tracks[I];
					const auto* S = Runtime.State(Window.State);
					const auto* T = S ? P.Program->Bank->FindTake(S->Clip) : nullptr;
					if (!T || T->Duration <= 0) continue;
					const double Rate = S->Clock == EEAnimClock::Distance ? 0. : S->Clock == EEAnimClock::External ? 1. : S->Rate;
					const bool bLooped = S->bLoop && FMath::FloorToDouble(Window.Previous / T->Duration + 1.e-9)
						< FMath::FloorToDouble(Track.Seconds / T->Duration + 1.e-9);
					if (Window.State != Track.State || Track.Seconds < Window.Previous || Track.bFinished != Window.bFinished
						|| bLooped || To >= Span || Runtime.Finished())
					{
						if (!Window.bFinished)
						{
							if (Tracks.Num() == 1)
							{
								Add(0, NAME_None, S->Clip, Window.Begin, To);
								Add(1, "States", S->Id, Window.Begin, To);
							}
							else if (I == BaseTrack || I == Overlay)
								Add(I == BaseTrack ? 0 : 1, "States", S->Id, Window.Begin, To);
							if (Rate > 0)
							{
								double Phase = FMath::Fmod(Window.Source, T->Duration);
								if (T->Duration - Phase < 1.e-9) Phase = 0;
								SourceRows(P.Program.Get(), S, *T, Window.Begin - Phase/Rate, Rate, Window.Begin, To);
							}
						}
						Window = FWindow{Track.State, To, Track.Seconds, Track.Seconds, Track.bFinished};
					}
					Window.Previous = Track.Seconds;
				}
				World = To;
				if (Runtime.Finished()) break;
			}
			for (const auto& Command : P.Commands)
				Add(3, NAME_None, Command.Name, Command.At, -1);
		}

		bool BuildScene(const FEAnimPreview& P)
		{
			if (!P.Program || !P.Bank || bPinned || (C->Screen != "scene" && C->Screen != "net")) return false;
			TArray<const FEAnimSceneRole*> Roles;
			for (const auto& Role : P.Program->Roles)
				if (Role.bRequired || !P.Omitted.Contains(Role.Id)) Roles.Add(&Role);
			// Keep the actual source tracks in view until a second role is
			// assigned. The last lane remains available for transfer guidance.
			if (Roles.Num() < 2) return false;
			const auto& Giver = *Roles[0];
			const auto& Receiver = *Roles[1];
			const double Beat = Giver.Beat;
			if (Beat <= 0 || Beat > Span) return false;
			Names[1] = TEXT("Scene");
			Names[2] = Short(Giver.Id.ToString(), 15);
			Names[3] = Short(Receiver.Id.ToString(), 15);
			Names[4] = TEXT("Transfer");
			Names[5] = TEXT("Contact");
			if (Beat > 0) Add(0, "Roles", Giver.Id, 0, Beat);
			if (Beat < Span) Add(0, "Roles", Receiver.Id, Beat, Span);
			const FName Transfer = !Giver.Marker.IsNone() ? Giver.Marker : !Giver.Socket.IsNone() ? Giver.Socket : Receiver.Id;
			Add(3, "Roles", Giver.Id, Beat, -1., Transfer.ToString());
			const int32 TransferIndex = Segments.Num()-1;
			for (int32 I = 0; I < 2; ++I)
			{
				const auto& Role = *Roles[I];
				const auto* State = P.Player.State(Role.State);
				const auto* Take = State ? P.Bank->FindTake(State->Clip) : nullptr;
				if (!Take) continue;
				// Inverse of FEAnimScene::SourceSeconds for this participant's
				// transfer beat. Do not distribute a marker evenly over the take.
				const FSceneClock Clock{Span,Beat,Take->Duration,Role.Beat};
				if (I == 0 && !Role.Marker.IsNone())
				{
					Segments[TransferIndex].Take = Take->Id;
					Segments[TransferIndex].SourceMarker = Role.Marker;
				}
				const auto LinkMarker = [&](FSegment& Row,FName MarkerId)
				{
					Row.Take = Take->Id;
					Row.SourceMarker = MarkerId;
				};
				// Mark the handoff on each participant's lane. Display the
				// attachment socket while that role owns the transfer.
				const FName Owned = Role.Socket.IsNone() ? State->Id : Role.Socket;
				const FName Before = I == 0 ? Owned : State->Id;
				const FName After = I == 1 ? Owned : State->Id;
				// Socket and state may share an id. Still expose the ownership
				// change in both role lanes when alignment is authored.
				if (Before == After && !Role.bAlignSocket)
					Add(I + 1, "Roles", Role.Id, 0, Span, State->Id.ToString());
				else
				{
					const FString Lead = I == 1 && Role.bAlignSocket ? TEXT("Align") : Before.ToString();
					const FString Tail = I == 0 && Role.bAlignSocket ? TEXT("Withdraw") : After.ToString();
					if (Beat > 0) Add(I + 1, "Roles", Role.Id, 0, Beat, Lead);
					if (Beat < Span) Add(I + 1, "Roles", Role.Id, Beat, Span, Tail);
				}
				// A ranged event on the lead take describes a shared scene phase.
				// The second take can narrow its role's active intervals. A take
				// without phase markers still shows the actual ownership windows.
				const int32 PhaseLane = I == 0 ? 0 : I + 1;
				bool bPhases = false;
				for (const auto& Marker : Take->Markers)
				{
					if (Marker.Kind != EEAnimMarkerKind::Event || Marker.End <= Marker.Time) continue;
					const double Begin = Clock.World(Marker.Time), End = Clock.World(Marker.End);
					if (End <= Begin) continue;
					if (!bPhases)
						Segments.RemoveAll([PhaseLane](const FSegment& Item){return Item.Lane == PhaseLane;});
					bPhases = true;
					Add(PhaseLane, "Roles", Role.Id, Begin, End, Marker.Id.ToString());
					LinkMarker(Segments.Last(),Marker.Id);
				}
				for (const auto& Marker : Take->Markers)
				{
					if (Marker.Kind != EEAnimMarkerKind::Contact) continue;
					const double Begin = Clock.World(Marker.Time);
					const double End = Marker.End > Marker.Time ? Clock.World(Marker.End) : -1.;
					if (End >= 0. && End <= Begin) continue;
					// A shared contact can be keyed on both takes. Deduplicate it
					// after mapping to scene time, keeping the inspected role pickable.
					auto* Existing = Segments.FindByPredicate([&](const FSegment& Row)
					{
						return Row.Lane == 4 && Row.Label == Marker.Id.ToString() &&
							FMath::IsNearlyEqual(Row.Start, Begin) && FMath::IsNearlyEqual(Row.End, End);
					});
					if (!Existing)
					{
						Add(4, "Roles", Role.Id, Begin, End, Marker.Id.ToString());
						LinkMarker(Segments.Last(),Marker.Id);
					}
					else if (C->Id == Role.Id)
					{
						Existing->Id = Role.Id;
						LinkMarker(*Existing,Marker.Id);
					}
				}
			}
			if (const auto End = P.SceneEnd(Beat); End && *End < Span)
			{
				// Nothing on the scene clock happens after a cancellation. On the beat, the cancellation wins.
				Segments.RemoveAll([Stop=*End](const FSegment& Row){ return Row.Start >= Stop; });
				for (auto& Row : Segments) if (Row.End > *End) Row.End = *End;
				Add(0, NAME_None, NAME_None, *End, Span, TEXT("Cancelled"));
			}
			return true;
		}

		void BuildCapture()
		{
			Segments.Reset();
			Hover = Drag = INDEX_NONE;
			const auto File = Capture->Recording.Pin();
			if (!File) return;
			Capture->Index(*File);
			Span = FMath::Max(1,Capture->Visible.Num());
			Names[0] = TEXT("Sample");
			Names[1] = TEXT("State");
			Names[2] = Capture->bSurface ? TEXT("Surface") : TEXT("Tracks");
			Names[3] = Capture->bSurface ? TEXT("Resident pages") : TEXT("Claims");
			Names[4] = TEXT("Events");
			Names[5] = Capture->bSurface ? TEXT("Upload") : File->bCompared ? TEXT("Compare") : TEXT("Windows");
			int32 Last[5] = {INDEX_NONE,INDEX_NONE,INDEX_NONE,INDEX_NONE,INDEX_NONE};
			const auto SortedNames = [](const TSet<FName>& Values)
			{
				TArray<FString> Text;
				for (FName Id : Values) Text.Add(Id.ToString());
				Text.Sort();
				return FString::Join(Text,TEXT(" / "));
			};
			for (int32 I=0; I<Capture->Visible.Num(); ++I)
			{
				const auto& Sample = File->Samples[Capture->Visible[I]];
				const auto Block = [&](int32 Lane,const FString& Text)
				{
					if (Text.IsEmpty()) return;
					const int32 Index = Last[Lane];
					if (Segments.IsValidIndex(Index) && Segments[Index].End == I && Segments[Index].Label == Text)
					{
						Segments[Index].End = I+1;
						return;
					}
					Last[Lane] = Segments.Num();
					Add(Lane,NAME_None,NAME_None,I,I+1,Text);
				};
				Block(0,Sample.State.ToString());
				if (Capture->bSurface)
				{
					const auto& Surface = Sample.Surface;
					Block(1,Surface.bFallback ? TEXT("Fallback") : Surface.bPaged ? TEXT("Paged") : TEXT("Direct"));
					Block(2,FString::FromInt(Sample.Pages.Resident));
					Block(4,Surface.bReused ? FString(TEXT("Reused")) : FString::Printf(TEXT("%d B"),Surface.UploadBytes));
				}
				else
				{
					TArray<FString> States;
					for (const auto& Track : Sample.Tracks)
						if (Track.State != Sample.State) States.Add(Track.State.ToString());
					Block(1,FString::Join(States,TEXT(" / ")));
					Block(2,SortedNames(Sample.Claims));
					if (File->bCompared)
					{
						if (!Sample.Difference.IsEmpty()) Block(4,Sample.Difference);
						else if (!Sample.DirectState.IsNone() && !Sample.AdaptiveState.IsNone()) Block(4,TEXT("Matched"));
					}
					else Block(4,SortedNames(Sample.Windows));
				}
				TArray<FString> Events;
				if (Sample.bSeek) Events.Add(TEXT("Seek"));
				if (!Sample.Step.Trigger.IsNone()) Events.Add(Sample.Step.Trigger.ToString());
				for (const auto& Event : Sample.Events) Events.AddUnique(Event.Id.ToString());
				if (!Events.IsEmpty()) Add(3,NAME_None,NAME_None,I+.5,-1,FString::Join(Events,TEXT(" / ")));
			}
			Invalidate(EInvalidateWidgetReason::Paint);
		}

		void BuildFace(const FEAnimPreview& P)
		{
			if (!P.Program || bPinned || C->Screen != "face") return;
			const auto& Channels = P.Program->Channels;
			if (Channels.IsEmpty())
			{
				if (!Segments.ContainsByPredicate([](const auto& Row){ return Row.Lane == 4; }))
				{
					Names[5]=TEXT("Face");
					Hints[4]=TEXT("Add a facial channel to author keys");
				}
				return;
			}
			Names[1] = TEXT("Body");
			Names[2] = TEXT("Speech");
			Names[3] = TEXT("Gaze");
			Names[4] = TEXT("Cue");
			Names[5] = TEXT("Blink");
			// This view follows the selected head line. Body take events do
			// not represent expression cues on that line.
			Segments.RemoveAll([](const auto& S){return S.Lane != 0;});
			const auto* Selected = Channels.FindByPredicate([&](const auto& R){return R.Id == C->Id;});
			const FName Head = Selected ? Selected->Head : Channels[0].Head;
			for (const auto& Channel : Channels)
			{
				if (Channel.Head != Head) continue;
				const auto* Curve = Channel.Curve.GetRichCurveConst();
				const int32 Lane = Channel.Type == EEAnimFaceType::Speech || Channel.Type == EEAnimFaceType::Jaw ? 1
					: Channel.Type == EEAnimFaceType::Gaze ? 2 : Channel.Type == EEAnimFaceType::Blink ? 4 : 3;
				if (!Curve || !Curve->GetNumKeys()) continue;
				const auto& Keys = Curve->GetConstRefOfKeys();
				const auto Emit = [&](int32 First,int32 Last)
				{
					const bool bPoint = First == Last;
					const double A = Keys[First].Time, B = Keys[Last].Time;
					if (B < 0. || A > Span || (!bPoint && (B <= A || B <= 0. || A >= Span))) return;
					const double Begin = FMath::Max(0.,A), End = bPoint ? -1. : FMath::Min(Span,B);
					const FName Caption = Channel.Semantic.IsNone() ? Channel.Id : Channel.Semantic;
					Add(Lane,"Channels",Channel.Id,Begin,End,Caption.ToString());
					auto& Row = Segments.Last();
					Row.FirstKey = First;
					Row.LastKey = Last;
					Row.Earliest = First ? FMath::Max(0.,double(Keys[First-1].Time)+.0001) : 0.;
					Row.Duration = Keys.IsValidIndex(Last+1) ? FMath::Min(Span,double(Keys[Last+1].Time)-.0001) : Span;
					Row.bEditable = C->bValid && C->Asset == C->Program && !Channel.Curve.ExternalCurve &&
						A >= Row.Earliest && B <= Row.Duration+1.e-7;
				};
				if (Keys.Num() == 1)
				{
					Emit(0,0);
					continue;
				}
				if (Channel.Type == EEAnimFaceType::Expression)
				{
					// The expression lane marks actual peaks, not every neutral key.
					for (int32 I = 0; I < Keys.Num(); ++I)
					{
						const auto& Key = Keys[I];
						if (Key.Value <= 0.f || (I > 0 && Key.Value <= Keys[I-1].Value)) continue;
						if (I+1 < Keys.Num() && Key.Value < Keys[I+1].Value) continue;
						Emit(I,I);
					}
				}
				else FaceIntervals(Keys,Emit);
			}
		}

		static FString RootPolicyLabel(EEAnimRootPolicy Policy)
		{
			return Policy == EEAnimRootPolicy::Extract ? TEXT("Extract travel")
				: Policy == EEAnimRootPolicy::Visual ? TEXT("Visual travel") : TEXT("Keep local");
		}

		void BuildTake(const FEAnimTake& T)
		{
			Names[1] = TEXT("Clip");
			Names[2] = TEXT("Keys");
			Names[3] = TEXT("Sync");
			Names[4] = TEXT("Playback");
			Names[5] = TEXT("Root");
			if (T.Duration <= 0) return;
			Add(0, "Takes", T.Id, 0, T.Duration);
			// Each interval starts at a baked key. Resolve its page through the
			// importer API so duplicate-end loops and terminal keys agree with sampling.
			if (T.RowsPerPage > 0 && T.KeyCount > 0)
			{
				const int32 Intervals = FMath::Max(T.Intervals, 1);
				for (int32 First = 0; First < Intervals; First += T.RowsPerPage)
				{
					const int32 Last = FMath::Min(First + T.RowsPerPage, Intervals);
					const double Start = First * T.Duration / Intervals, End = Last * T.Duration / Intervals;
					FEAnimKeyAddress A, B;
					float Alpha = 0;
					if (T.Addresses((Start + End)*.5, A, B, Alpha))
						Add(1, "Takes", T.Id, Start, End, FString::Printf(TEXT("Page %02d"), A.Page));
				}
				// The last key may occupy a page of its own. It is a point, not
				// a full interval. Looping takes wrap the terminal lookup to zero.
				FEAnimKeyAddress LastKey, NextKey;
				float LastAlpha = 0.f;
				if (!T.bLoop && T.KeyCount > 1 && (T.KeyCount-1)%T.RowsPerPage == 0 &&
					T.Addresses(T.Duration,LastKey,NextKey,LastAlpha))
					Add(1,"Takes",T.Id,T.Duration,-1.,FString::Printf(TEXT("Page %02d"),LastKey.Page));
			}
			SourceRows(nullptr, nullptr, T, 0, 1, 0, T.Duration);
			for (auto& Window : Segments)
			{
				if (Window.Lane != 2 || Window.End <= Window.Start) continue;
				Window.bUnderlay = T.Markers.ContainsByPredicate([&](const FEAnimMarker& M)
				{
					return M.End <= M.Time && M.Time >= Window.Start && M.Time <= Window.End;
				});
			}
			Add(3, "Takes", T.Id, 0, T.Duration, T.bLoop ? TEXT("Cyclic") : TEXT("One-shot"));
			Add(4, "Takes", T.Id, 0, T.Duration, RootPolicyLabel(T.RootPolicy));
		}

		void PreparePhysics(const FEAnimPreview& P)
		{
			RootInterval = DriveInterval = RecoveryInterval = MotionInterval = INDEX_NONE;
			PhysicsTime = -1;
			LastImpact = -1;
			ObservedPhysics.Reset();
			Names[1] = TEXT("Motion");
			Names[2] = TEXT("Root");
			Names[3] = bPinned || bLocalTrace ? TEXT("Drive") : TEXT("Layer");
			Names[4] = bPinned || bLocalTrace ? TEXT("Impact") : TEXT("Markers");
			Names[5] = TEXT("Recovery");
			if (bLocalTrace)
			{
				// The impact preview advances while the motion program is paused.
				// Never mix its elapsed time with the program's source windows.
				Names[0] = TEXT("Impact · ms");
				Segments.Reset();
				return;
			}
			if (P.HasImpactSequence())
			{
				const auto& Track = *P.ImpactSequence;
				const double Release = Track.bBlocked ? Track.End : Track.Sweep;
				Segments.Reset();
				Names[2] = TEXT("Root");
				Names[3] = TEXT("Drive");
				Names[4] = TEXT("Impact");
				Add(0,NAME_None,NAME_None,0.,Track.Hit,TEXT("Rest pose"));
				if (!Track.bBlocked) Add(0,NAME_None,NAME_None,Track.Sweep,Track.End,TEXT("Get up"));
				Add(1,NAME_None,NAME_None,0.,Track.Hit,TEXT("Mover"));
				Add(1,NAME_None,NAME_None,Track.Hit,Release,Track.bFull ? TEXT("Simulation") : TEXT("Mover"));
				if (!Track.bBlocked) Add(1,NAME_None,NAME_None,Track.Sweep,Track.End,TEXT("Mover"));
				Add(2,"Bodies",Track.Recipient,Track.Hit,Release,Track.Recipient.ToString());
				Add(3,"Bodies",Track.Body,Track.Hit,-1.,TEXT("Impulse"));
				Add(3,NAME_None,NAME_None,Track.Sweep,-1.,TEXT("Sweep"));
				Add(4,NAME_None,NAME_None,Track.Sweep,Track.End,Track.bBlocked ? TEXT("Blocked") : TEXT("Blend"));
				return;
			}
			// While editing, show the authored take policy and layer bindings.
			const auto Schedule = MoveTemp(Segments);
			Segments.Reset();
			// Consecutive states can share the same layer or root policy. Draw
			// a continuous interval until a real policy or layer change.
			int32 LastRoot = INDEX_NONE, LastLayer = INDEX_NONE;
			const auto Extend = [&](int32 Lane, int32& Index, const FSegment& Row, const FString& Label)
			{
				if (Segments.IsValidIndex(Index) && Segments[Index].Label == Label && FMath::IsNearlyEqual(Segments[Index].End, Row.Start))
				{
					Segments[Index].End = Row.End;
					return;
				}
				Index = Segments.Num();
				Add(Lane, NAME_None, NAME_None, Row.Start, Row.End, Label);
			};
			for (const auto& Row : Schedule)
			{
				if (Row.Lane == 0) { Segments.Add(Row); continue; }
				if (bPinned || !P.Program || !P.Bank) continue;
				if (Row.Lane == 3) { Segments.Add(Row); continue; }
				if (Row.Lane != 1 || Row.List != "States") continue;
				const auto* State = P.Player.State(Row.Id);
				const auto* Take = State ? P.Bank->FindTake(State->Clip) : nullptr;
				if (!Take) continue;
				Extend(1, LastRoot, Row, RootPolicyLabel(Take->RootPolicy));
				if (!State->Layer.IsNone()) Extend(2, LastLayer, Row, State->Layer.ToString());
			}
		}

		void ObservePhysics(const FEAnimPreview& P)
		{
			auto* Player = P.PinnedComponent.Get();
			auto* Actor = Player && Player->Program == C->Program ? Player->GetOwner() : nullptr;
			auto* Physics = bPinned ? (Actor ? Actor->FindComponentByClass<UEAnimPhysics>() : nullptr) : P.LocalPhysics();
			const double At = bPinned ? FMath::Clamp(P.Seconds, 0., Span) : P.LocalPhysicsSeconds();
			if (ObservedPhysics.Get() != Physics || At < PhysicsTime || (!bPinned && !bLocalTrace))
			{
				bLocalTrace = !bPinned && Physics;
				LocalStart = P.Seconds;
				PreparePhysics(P);
				ObservedPhysics = Physics;
			}
			if (!Physics || (PhysicsTime == At && !bLocalTrace)) return;
			FEAnimFallState State;
			const bool bActive = Physics->Capture(State);
			if (At == PhysicsTime && (!bActive || State.LastImpact == LastImpact)) return;
			// A panel rebuild may join a takeover already in progress.
			// Only the first impulse has a known origin at elapsed time zero.
			const double Begin = bLocalTrace && PhysicsTime < 0 && bActive && State.LastImpact == 1 && !P.RecoveryBlocked() ? 0. : At;
			const auto Observe = [&](int32 Lane, int32& Index, const FString& Text)
			{
				if (Segments.IsValidIndex(Index))
				{
					Segments[Index].End = At;
					if (Segments[Index].Label == Text) return;
				}
				Index = INDEX_NONE;
				if (Text.IsEmpty()) return;
				Index = Segments.Num();
				Add(Lane, NAME_None, NAME_None, Begin, At, Text);
			};
			if (bLocalTrace)
				Observe(0, MotionInterval, Physics->OwnsRoot() ? FString() : P.Player.CurrentState().ToString());
			Observe(1, RootInterval, Physics->OwnsRoot() ? TEXT("Simulation") : bLocalTrace ? TEXT("Animation") : TEXT("Mover"));
			Observe(2, DriveInterval, bActive ? FString::Printf(TEXT("%d bodies"), State.Bodies.Num()) : FString());
			const bool bBlocked = bLocalTrace && P.RecoveryBlocked();
			const bool bBlend = Physics->IsRecovering();
			if (bLocalTrace && RecoveryInterval == INDEX_NONE && (bBlocked || bBlend))
				Add(3, NAME_None, NAME_None, At, -1., TEXT("Sweep"));
			Observe(4, RecoveryInterval, bBlocked ? TEXT("Retry") : bBlend ? TEXT("Blend") : TEXT(""));
			if (bActive && (LastImpact >= 0 || bLocalTrace) && State.LastImpact > 0 && State.LastImpact > LastImpact)
				Add(3, NAME_None, NAME_None, Begin, -1., FString::Printf(TEXT("Impulse %lld"), State.LastImpact));
			LastImpact = bActive ? State.LastImpact : -1;
			PhysicsTime = At;
			Invalidate(EInvalidateWidgetReason::Paint);
		}

		// Show authored alternatives together only when the start and end
		// states and local crossing agree. This is a second selection target,
		// never an event added to playback or the recorded dispatch stream.
		void LinkAlternate(FSegment& Row,const UEAnimMotionProgram& Program)
		{
			const auto* Cue = Program.Cues.FindByPredicate([&](const auto& Q){ return Q.Id == Row.Id; });
			if (!Cue || Cue->Trigger.IsNone() || Row.Origin <= 0.) return;
			const auto* Exit = Program.Rules.FindByPredicate([&](const auto& R)
				{ return R.From == Cue->State && R.Trigger == Cue->Trigger && R.Policy != EEAnimInterrupt::Reject; });
			if (!Exit) return;
			const auto* Active = Segments.FindByPredicate([&](const auto& S)
				{ return S.List == "States" && S.Id == Cue->State && FMath::IsNearlyEqual(S.Start,Row.Origin,1.e-6); });
			if (!Active) return;
			const auto* Previous = Segments.FindByPredicate([&](const auto& S)
				{ return S.Lane == Active->Lane && S.List == "States" && FMath::IsNearlyEqual(S.End,Active->Start,1.e-6); });
			if (!Previous) return;
			for (const auto& Branch : Program.Rules)
			{
				if (Branch.From != Previous->Id || Branch.To == Cue->State || Branch.Policy == EEAnimInterrupt::Reject) continue;
				const auto* Other = Program.States.FindByPredicate([&](const auto& S){ return S.Id == Branch.To; });
				if (!Other || Other->Clock != EEAnimClock::Source || Other->Rate <= 0) continue;
				for (const auto& Option : Program.Cues)
				{
					if (Option.State != Branch.To || !Option.bEnabled || Option.bWindow || Option.Trigger.IsNone() ||
						!FMath::IsNearlyEqual(Option.Time/Other->Rate,Row.Start/Row.Rate,1.e-6) || Row.Coincident.Contains(Option.Id)) continue;
					if (!Program.Rules.ContainsByPredicate([&](const auto& R)
						{ return R.From == Other->Id && R.To == Exit->To && R.Trigger == Option.Trigger && R.Policy != EEAnimInterrupt::Reject; })) continue;
					Row.Coincident.AddUnique(Row.Id);
					Row.Coincident.Add(Option.Id);
					Row.Alternate.Add(Option.Id);
					if (C->Id == Option.Id) Row.bEditable = false;
					Row.Label += TEXT(" / ") + Option.Id.ToString();
				}
			}
		}

		void StackCues()
		{
			// A pair of simultaneous local triggers has one marker on the
			// ruler. Keep all source IDs so a click still selects any record.
			TMap<int64, int32> AtTime;
			for (int32 I = 0; I < Segments.Num(); ++I)
			{
				auto& Row = Segments[I];
				if (Row.Lane != 4 || Row.List != "Cues" || Row.End > Row.Start) continue;
				const int64 Stamp = FMath::RoundToInt64(Row.World(Row.Start) * 1.e6);
				if (const int32* First = AtTime.Find(Stamp))
				{
					auto& Stack = Segments[*First];
					Stack.Coincident.AddUnique(Stack.Id);
					Stack.Coincident.AddUnique(Row.Id);
					if (Stack.Id != Row.Id) Stack.Label += TEXT(" / ") + Row.Label;
					if (Row.Id == C->Id) Stack.Id = Row.Id;
					Stack.bEditable = false;
					Segments.RemoveAt(I);
					--I;
				}
				else AtTime.Add(Stamp, I);
			}
			if (bPinned || !C->Preview->Program) return;
			for (const auto& Entry : AtTime)
			{
				auto& Marker = Segments[Entry.Value];
				if (Marker.Coincident.IsEmpty()) LinkAlternate(Marker,*C->Preview->Program);
			}
		}

		void UpdateObserver()
		{
			if (C->Screen != "net" || !PreviousDelay.IsSet()) return;
			const double Delay = FMath::Clamp(PreviousDelay.GetValue(), 0., Span);
			Segments.RemoveAll([](const FSegment& Segment){return Segment.Lane == 4;});
			Names[5] = TEXT("Observer");
			if (Delay > 0) Add(4, NAME_None, NAME_None, 0, Delay, TEXT("Waiting"));
			if (Delay < Span) Add(4, NAME_None, NAME_None, Delay, Span, TEXT("Local replay"));
		}

		void RefreshTracks()
		{
			bLocalTrace = false;
			PreviousDelay = ObserverDelay.Get(TOptional<double>());
			Drag = Hover = INDEX_NONE;
			bShiftWindow = false;
			const auto& P = C->Preview.Get();
			Snapshot = P.Program.Get();
			LastPin = P.Pinned;
			CommandCount = P.Commands.Num();
			bPinned = P.Pinned.IsSet();
			TakeId = P.Take;
			Span = FMath::Max(.0001, P.Span);
			const auto* Live = Playback(P);
			const auto* T = ActiveTake(P);
			Current = Live ? Live->CurrentState() : P.Take;
			Segments.Reset();
			for (auto& Hint : Hints) Hint.Reset();
			Names[0] = bPinned ? TEXT("Source · ms") : TEXT("World · ms");
			Names[1] = TEXT("Motion");
			Names[2] = Live ? TEXT("States") : TEXT("Samples");
			Names[3] = Live ? TEXT("Claims") : TEXT("Windows");
			Names[4] = TEXT("Markers");
			Names[5] = Live && C->Screen == "time" ? TEXT("Local cues") : TEXT("Contacts");
			if (BuildScene(P))
			{
				UpdateObserver();
				Invalidate(EInvalidateWidgetReason::Paint);
				return;
			}
			if (Live && Live->GetProgram())
			{
				const auto* Program = Live->GetProgram();
				if (bPinned && T)
				{
					Add(0, NAME_None, T->Id, 0, T->Duration);
					Add(1, "States", Current, 0, T->Duration);
					SourceRows(Program, Live->State(Current), *T, 0, 1, 0, T->Duration);
				}
				else if (P.Program && P.Program->Bank)
				{
					BuildProgram(P);
					BuildFace(P);
				}
				if (C->Screen == "scene" || C->Screen == "net")
				{
					Names[5] = TEXT("Role beats");
					if (Program->Roles.IsEmpty() && !Segments.ContainsByPredicate([](const auto& Row){ return Row.Lane == 4; }))
						Hints[4] = TEXT("Assign two roles for transfer timing");
					for (const auto& Role : Program->Roles) Add(4, "Roles", Role.Id, Role.Beat, -1);
				}
				if (WarpWindowsVisible())
				{
					Names[5] = TEXT("Warp windows");
					for (const auto& Constraint : Program->Constraints) Add(4, "Constraints", Constraint.Id, Constraint.WarpStart, Constraint.WarpEnd);
				}
			}
			else if (T) BuildTake(*T);
			if (C->Screen == "physics" && Live) PreparePhysics(P);
			if (!bPinned && !P.HasImpactSequence() && C->Screen == "physics" && Live) Hints[4] = TEXT("Run an impact to inspect recovery");
			if (C->Screen == "time")
			{
				StackCues();
				if (!bPinned && Live && !Segments.ContainsByPredicate([](const auto& Row){return Row.Lane == 4;}))
					Hints[4] = TEXT("Right-click to add a trigger");
			}
			if (!P.Bank && !bPinned) Hints[0] = TEXT("Choose a motion program or bank");
			UpdateObserver();
			Invalidate(EInvalidateWidgetReason::Paint);
		}
	};


	TSharedRef<SWidget> Transport(TSharedRef<FStudioContext> C, TSharedRef<STrackBoard> Lanes)
	{
		if (const auto Review = Lanes->Capture)
		{
			const auto Move = [C,Review](int32 By)
			{
				const int32 Desired = FMath::Clamp(Review->Slot()+By,0,FMath::Max(0,Review->Visible.Num()-1));
				Review->Select(*C,Desired);
			};
			return SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[GlyphButton("back",TEXT("First recorded sample"),[C,Review]{ Review->Select(*C,0); })]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[GlyphButton("leftStep",TEXT("Previous recorded sample"),[Move]{Move(-1);})]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[GlyphButton("step",TEXT("Next recorded sample"),[Move]{Move(1);})]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[GlyphButton("right",TEXT("Last recorded sample"),[C,Review]{ Review->Select(*C,Review->Visible.Num()-1); })];
		}
		const auto Play = SNew(SOverlay)
			+ SOverlay::Slot()
			[SNew(SBox).Visibility_Lambda([C]{return C->Preview->bPlaying ? EVisibility::Collapsed : EVisibility::Visible;})
				[GlyphButton("play", TEXT("Play"), [C]{ C->Play(); }, Mint)]]
			+ SOverlay::Slot()
			[SNew(SBox).Visibility_Lambda([C]{return C->Preview->bPlaying ? EVisibility::Visible : EVisibility::Collapsed;})
				[GlyphButton("pause", TEXT("Pause"), [C]{ C->Play(); }, Mint)]];
		static const FSlateRoundedBoxBrush LoopActive(Ink(0x28423f), 4.f);
		const auto Loop = SNew(SOverlay)
			+ SOverlay::Slot()
			[SNew(SBox).Visibility_Lambda([C]{return C->bLoop ? EVisibility::Visible : EVisibility::Collapsed;})
				[SNew(SBorder).BorderImage(&LoopActive).Padding(0)[GlyphButton("loop", TEXT("Disable loop"), [C]{ C->bLoop = false; }, Mint)]]]
			+ SOverlay::Slot()
			[SNew(SBox).Visibility_Lambda([C]{return C->bLoop ? EVisibility::Collapsed : EVisibility::Visible;})
				[GlyphButton("loop", TEXT("Loop playback"), [C]{ C->bLoop = true; })]];
		return SNew(SHorizontalBox).IsEnabled_Lambda([C]{return !C->Preview->Pinned.IsSet() && C->Preview->Bank.IsValid();})
			+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[GlyphButton("back", TEXT("Return to start"), [Lanes]{ Lanes->Rewind(); })]
			+ SHorizontalBox::Slot().AutoWidth()
			[SNew(SHorizontalBox).IsEnabled_Lambda([C]{ return C->Screen != "physics" || !C->Preview->LocalPhysics(); })
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[GlyphButton("leftStep", TEXT("Previous sample"), [C]{ Step(C,-1); })]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[Play]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[GlyphButton("step", TEXT("Next sample"), [C]{ Step(C,1); })]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2,0)[Loop]];
	}

	TSharedRef<SWidget> TimelineHeader(TSharedRef<FStudioContext> C, TSharedRef<STrackBoard> Lanes)
	{
		const auto Speed = SNew(SButton).ButtonStyle(EAnimStudio::ButtonStyle(0))
			.Visibility_Lambda([Lanes]{
				const float Width = Lanes->GetCachedGeometry().GetLocalSize().X;
				return Lanes->Capture || (Width > 0 && Width < 360) ? EVisibility::Collapsed : EVisibility::Visible;
			})
			.IsEnabled_Lambda([C]{return !C->Preview->Pinned.IsSet();})
			.ToolTipText(FText::FromString(TEXT("Change playback speed")))
			.OnClicked_Lambda([C]
			{
				C->Rate = C->Rate == 1. ? 1.5 : C->Rate == 1.5 ? 2. : C->Rate == 2. ? .25 : C->Rate * 2.;
				return FReply::Handled();
			})
			[SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,7,0)[Icon("clock")]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,5,0)
				[SNew(STextBlock).Font(Font(12)).ColorAndOpacity(Ink(0xcad0da))
					.Text_Lambda([C]{return FText::FromString(FString::Printf(TEXT("%g×"), C->Rate));})]];
		static const FSlateRoundedBoxBrush ClockBorder(Ink(0x15181c), 4.f, Ink(0x373c44), 1.f);
		const auto Readout = SNew(SBorder).BorderImage(&ClockBorder).Padding(FMargin(8,5,8,7))
			[SNew(STextBlock).Font(NumberFont(12, true)).ColorAndOpacity(Ink(Gold)).Justification(ETextJustify::Right)
				.Text_Lambda([Lanes]{return FText::FromString(Lanes->Capture ? Lanes->Capture->Label() : FString::Printf(TEXT("%.0f ms"), Lanes->ReadTime()*1000.));})];
		const auto WhenWide = [Lanes]
		{
			const float Width = Lanes->GetCachedGeometry().GetLocalSize().X;
			return Width > 0 && Width < 553 ? EVisibility::Collapsed : EVisibility::Visible;
		};
		return Box(0x25282f, SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10,0,4,0)[Icon("time")]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[SNew(SBox).Padding(FMargin(0,0,0,2)).Visibility_Lambda([Lanes]{
				const float Width = Lanes->GetCachedGeometry().GetLocalSize().X;
				return Width > 0 && Width < 430 ? EVisibility::Collapsed : EVisibility::Visible;
			})[SNew(STextBlock).Text(FText::FromString(TEXT("Timeline"))).Font(TitleFont(12)).ColorAndOpacity(Ink(0xe2e5e9))]]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0,4,2)
			[SNew(STextBlock).Visibility_Lambda(WhenWide).Font(Font(11.5f)).ColorAndOpacity(Ink(0xa6afbd))
				.Text(Lanes, &STrackBoard::ClockLabel)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0,8,0)
			[Box(0x3d4148, SNew(SSpacer).Size(FVector2D(1,19)))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Transport(C, Lanes)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(2,0,4,0)[Readout]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,0,2)
			[SNew(STextBlock).Visibility_Lambda(WhenWide).Font(Font(11.5f)).ColorAndOpacity(Ink(0xa6afbd))
				.Text_Lambda([Lanes]{return FText::FromString(Lanes->Capture ? FString::Printf(TEXT("· %d samples"),Lanes->Capture->Visible.Num()) : FString::Printf(TEXT("/ %.0f ms"), Lanes->ReadSpan()*1000.));})]
			+ SHorizontalBox::Slot()[SNew(SSpacer)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[SNew(SBox).Visibility(Lanes->CanShowWarpWindows() ? EVisibility::Visible : EVisibility::Collapsed)
				[GlyphButton("ik", TEXT("Switch between contact markers and constraint warp windows"), [Lanes]{ Lanes->ToggleWarpWindows(); })]]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4,0)[Speed]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,10,0)
			[SNew(SBox).IsEnabled(C->Screen != "time")[GlyphButton("fit", TEXT("Open action timeline"), [C]{ C->Navigate("time"); })]]);
	}
}

	TSharedRef<SWidget> Graph(TSharedRef<FStudioContext> C)
	{
		const auto Board = SNew(Motion::SStateBoard, C);
		return SNew(SVerticalBox).Clipping(EWidgetClipping::ClipToBounds)
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(40)[Box(0x101216,Motion::GraphHeader(C, Board),FMargin(0,0,0,1))]]
			+ SVerticalBox::Slot()
			[SNew(SOverlay)
				+ SOverlay::Slot()[Board]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(9)[Motion::GraphControls(Board)]];
	}

	TSharedRef<SWidget> Timeline(TSharedRef<FStudioContext> C)
	{
		return Timeline(C, TAttribute<TOptional<double>>());
	}

	TSharedRef<SWidget> Timeline(TSharedRef<FStudioContext> C, TAttribute<int32> Sample, TFunction<void(int32)> SelectSample)
	{
		if (!C->Capture || C->Capture->Samples.IsEmpty() || !SelectSample) return Timeline(C);
		auto Strip = MakeShared<Motion::FCaptureStrip>();
		Strip->Recording = C->Capture;
		Strip->Selection = MoveTemp(Sample);
		Strip->Choose = MoveTemp(SelectSample);
		Strip->bSurface = C->Screen == "render";
		const auto Lanes = SNew(Motion::STrackBoard, C).CaptureStrip(Strip);
		return SNew(SVerticalBox).Clipping(EWidgetClipping::ClipToBounds)
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(40)[Box(0x101216,Motion::TimelineHeader(C, Lanes),FMargin(0,0,0,1))]]
			+ SVerticalBox::Slot()[Lanes];
	}

	TSharedRef<SWidget> Timeline(TSharedRef<FStudioContext> C, TAttribute<TOptional<double>> ObserverDelay)
	{
		const auto Lanes = SNew(Motion::STrackBoard, C).ObserverDelay(ObserverDelay);
		return SNew(SVerticalBox).Clipping(EWidgetClipping::ClipToBounds)
			+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(40)[Box(0x101216,Motion::TimelineHeader(C, Lanes),FMargin(0,0,0,1))]]
			+ SVerticalBox::Slot()[Lanes];
	}
}


#if WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioMotionTest, "UnrealExtendedAnimation.Editor.StudioMotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FEAnimStudioMotionTest::RunTest(const FString& Parameters)
{
	using namespace EAnimStudio;
	using namespace EAnimStudio::Motion;
	TestTrue(TEXT("Next sample aligns to the new state's local grid"),
		FMath::IsNearlyEqual(AdjacentSample(.649, .149, .05, 1., 1), .65));
	TestTrue(TEXT("Previous sample accounts for play rate"),
		FMath::IsNearlyEqual(AdjacentSample(.579, .158, .05, 2., -1), .575));
	TestTrue(TEXT("A seek landing exactly on a key advances one sample"),
		FMath::IsNearlyEqual(AdjacentSample(.65, .15, .05, 1., 1), .7));
	const FSegment Cue{4, "Cues", "Trigger", TEXT("Trigger"), .15, .35, .1, 2., .8, true};
	TestTrue(TEXT("Ten-millisecond cue snapping uses the world clock"),
		FMath::IsNearlyEqual(DragTime(Cue, .018, false, true, true), .19));
	TestTrue(TEXT("Unsnapped timing respects the source playback rate"),
		FMath::IsNearlyEqual(DragTime(Cue, .018, false, true, false), .186));
	TestTrue(TEXT("A shifted window keeps its duration against the source end"),
		FMath::IsNearlyEqual(DragTime(Cue, 1., false, true, true), .6));
	TestTrue(TEXT("End handle cannot invert a cue window"),
		DragTime(Cue, -1., true, false, true) > Cue.Start);
	{
		TArray<FRichCurveKey> Keys{
			FRichCurveKey(.1f,0.f), FRichCurveKey(.2f,.8f), FRichCurveKey(.3f,0.f),
			FRichCurveKey(.4f,1.f), FRichCurveKey(.5f,0.f), FRichCurveKey(.7f,0.f),
			FRichCurveKey(.8f,.6f), FRichCurveKey(.9f,0.f)};
		TArray<FIntPoint> Phrases;
		FaceIntervals(Keys,[&Phrases](int32 First,int32 Last){ Phrases.Emplace(First,Last); });
		TestTrue(TEXT("Adjacent facial envelopes share a boundary and omit the rest"),
			Phrases.Num() == 3 && Phrases[0] == FIntPoint(0,2) && Phrases[1] == FIntPoint(2,4) && Phrases[2] == FIntPoint(5,7));
		FSegment Phrase{1,"Channels","voice",TEXT("voice"),Keys[2].Time,Keys[4].Time,0.,1.,.6999,true};
		Phrase.FirstKey = 2;
		Phrase.LastKey = 4;
		Phrase.Earliest = .2001;
		TestFalse(TEXT("A face gesture cannot cross a previous key"),RetimeFace(Keys,Phrase,.1,false,true));
		TestTrue(TEXT("Stretch a real facial envelope"),RetimeFace(Keys,Phrase,.6,true,false));
		TestTrue(TEXT("The peak retimes proportionally without changing its value"),
			FMath::IsNearlyEqual(Keys[3].Time,.45f,1.e-6f) && Keys[3].Value == 1.f && Keys[5].Time == .7f);
	}
	FWire Loop;
	Loop.Route(FPoint(108,201), FPoint(108,201), 0, false);
	TestTrue(TEXT("Self-transition can be picked below the node"), Loop.Contains(FPoint(108,275)));
	FWire Reverse;
	Reverse.Route(FPoint(300,201), FPoint(108,201), 1, false);
	TestTrue(TEXT("Parallel transition has its own pick target"), Reverse.Contains(FPoint(204,271)));
	TestFalse(TEXT("Parallel hit area excludes primary route"), Reverse.Contains(FPoint(204,201)));
	TestTrue(TEXT("Parallel and restart paths expose trigger labels"), Reverse.ShowLabel(false) && Loop.ShowLabel(false));

	// Different source durations and beats must agree with the real scene's
	// piecewise playback mapping on both sides of the ownership transfer.
	const FSceneClock Clock{1.2,.45,1.,.6};
	FEAnimScene Scene;
	Scene.Snapshot.Beat = Clock.Beat;
	FEAnimSceneRole Role;
	Role.Beat = Clock.RoleBeat;
	for (double World : {0.,.2,.45,.72,1.2})
	{
		Scene.Snapshot.Time = World;
		const double LocalTime = Scene.SourceSeconds(Role,Clock.Duration,Clock.Span);
		TestTrue(TEXT("Scene timeline round-trips runtime source time"),FMath::IsNearlyEqual(Clock.World(LocalTime),World));
	}
	TestTrue(TEXT("Previous sample follows the recipient's approach"),FMath::IsNearlyEqual(Clock.Adjacent(.45,10,-1),.375));
	TestTrue(TEXT("Next sample follows the recipient's withdrawal"),FMath::IsNearlyEqual(Clock.Adjacent(.45,10,1),.6375));
	const FSceneClock OffGrid{1.,.45,1.,.56};
	TestTrue(TEXT("An off-grid transfer is a stepping stop"), FMath::IsNearlyEqual(OffGrid.Adjacent(.44,10,1),.45));
	const FSceneClock Held{1.,.45,1.,1.};
	TestTrue(TEXT("A role held at the final key steps to the transfer"),FMath::IsNearlyEqual(Held.Adjacent(.8,10,-1),.45));

	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program, *NewObject<UEAnimRigBinding>(), *NewObject<UEAnimMotionBank>(),
		*NewObject<UEAnimPart>(), true, Error))
	{
		AddError(Error);
		return false;
	}
	auto Doc = MakeShared<FStudioContext>();
	Doc->Asset = Doc->Program = Program.Get();
	Doc->Bank = Program->Bank.Get();
	Doc->Id = Program->States[1].Id;
	if (!TestTrue(TEXT("Compiled actual preview"), Doc->Preview->Compile(Program.Get(), NAME_None))) return false;
	Doc->bValid = true;
	const auto* Restart = Program->Rules.FindByPredicate([](const auto& Rule){ return Rule.From == Rule.To; });
	if (!TestNotNull(TEXT("Parallel group has a restart transition"), Restart)) return false;
	TestFalse(TEXT("A zero-time self-trigger cannot be authored"), TriggerTime(*Doc, *Restart).IsSet());
	Doc->Preview->Scrub(.2);
	Doc->Preview->Issue(Restart->Trigger);
	Doc->Preview->Scrub(.3);
	const auto Local = TriggerTime(*Doc, *Restart);
	TestTrue(TEXT("Trigger creation uses the interrupted group's source clock"),
		Local.IsSet() && FMath::IsNearlyEqual(Local.GetValue(), .1));
	Doc->Preview->ResetCommands();
	{
		// Each observation is independently addressable, even when several
		// samples share one source time or the capture includes a seek.
		auto Strip = MakeShared<FCaptureStrip>();
		Doc->Capture = MakeShared<FEAnimCapture>();
		Doc->Capture->Samples.AddDefaulted(4);
		Doc->Capture->Samples[1].bSurface = true;
		Doc->Capture->Samples[2].bSeek = true;
		Doc->Capture->Samples[3].bSurface = true;
		Strip->Recording = Doc->Capture;
		int32 Selected = 1;
		Strip->Selection = TAttribute<int32>::CreateLambda([&Selected]{return Selected;});
		Strip->Choose = [&Selected](int32 Index){Selected = Index;};
		Strip->Index(*Doc->Capture);
		TestEqual(TEXT("Replay includes seeks and simultaneous commands"),Strip->Visible.Num(),4);
		Strip->bSurface = true;
		const auto Lanes = SNew(STrackBoard,Doc).CaptureStrip(Strip);
		TestEqual(TEXT("Render strip contains recorded surfaces only"),Strip->Visible.Num(),2);
		const auto G = FGeometry::MakeRoot(FVector2f(1123,180),FSlateLayoutTransform());
		const double Start = Doc->Preview->Seconds;
		Lanes->OnKeyDown(G,FKeyEvent(EKeys::Right,FModifierKeysState(),uint32(0),false,0,0));
		TestEqual(TEXT("Render next keeps the original source sample index"),Selected,3);
		TestEqual(TEXT("Recorded sample selection never seeks the actor"),Doc->Preview->Seconds,Start);
		Doc->Capture.Reset();
		Strip->Select(*Doc,0);
		TestEqual(TEXT("Stale capture actions are ignored"),Selected,3);
	}
	const TSet<FKey> Buttons{EKeys::LeftMouseButton};
	const auto Click = [&](FVector2f At)
	{
		return FPointerEvent(0, At, At, Buttons, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
	};
	{
		const auto Lanes = SNew(STrackBoard, Doc);
		const auto G = FGeometry::MakeRoot(FVector2f(1123,180), FSlateLayoutTransform());
		const FReply Reply = Lanes->OnMouseButtonDown(G, Click(FVector2f(623,10)));
		TestTrue(TEXT("Ruler handles pointer input"), Reply.IsEventHandled());
		TestTrue(TEXT("Ruler seeks real clock"), FMath::IsNearlyEqual(Doc->Preview->Seconds, Doc->Preview->Span * .5));
		Lanes->OnMouseButtonDown(G, Click(FVector2f(873,45)));
		TestTrue(TEXT("Clicking a track block also seeks"), FMath::IsNearlyEqual(Doc->Preview->Seconds, Doc->Preview->Span * .75));
		TestEqual(TEXT("Transport readout follows the real seek clock"), Lanes->ReadTime(), Doc->Preview->Seconds);
		TestEqual(TEXT("Ruler span follows the active preview"), Lanes->ReadSpan(), Doc->Preview->Span);
		Doc->DetailsWidth = 254;
		const auto Compact = FGeometry::MakeRoot(FVector2f(705,180), FSlateLayoutTransform());
		Lanes->OnMouseButtonDown(Compact, Click(FVector2f(255,10)));
		TestTrue(TEXT("Compact ruler uses its painted label gutter"), FMath::IsNearlyEqual(Doc->Preview->Seconds, Doc->Preview->Span * .25));
		Doc->DetailsWidth = 282;
		Step(Doc, 0);
		TestEqual(TEXT("Rewind"), Doc->Preview->Seconds, 0.);
		Step(Doc, 1);
		TestTrue(TEXT("Step by baked sample"), Doc->Preview->Seconds > 0);
	}
	{
		bool bRefresh = false;
		Doc->Refresh = [&]{ bRefresh = true; };
		const auto Board = SNew(SStateBoard, Doc);
		const auto G = FGeometry::MakeRoot(FVector2f(600,402), FSlateLayoutTransform());
		const int32 Before = Program->Rules.Num();
		FName FocusedList, FocusedId;
		Doc->Select = [&](FName List, FName Id){ FocusedList = List; FocusedId = Id; };
		const auto Press = [&](FKey Key)
		{
			return Board->OnKeyDown(G,FKeyEvent(Key,FModifierKeysState(),uint32(0),false,0,0)).IsEventHandled();
		};
		TestTrue(TEXT("Navigate a painted graph by keyboard"), Press(EKeys::Tab) && Press(EKeys::Enter));
		TestTrue(TEXT("Keyboard activation selects a real graph record"), !FocusedList.IsNone() && !FocusedId.IsNone());
		Press(EKeys::Escape);
		Board->Connect();
		Board->OnMouseButtonDown(G, Click(FVector2f(290,58)));
		TestTrue(TEXT("A cross-group edge is rejected with feedback"), !Doc->Status.IsEmpty() && Program->Rules.Num() == Before);
		Board->Connect();
		const FReply Reply = Board->OnMouseButtonDown(G, Click(FVector2f(108,201)));
		TestTrue(TEXT("Connection consumes the click"), Reply.IsEventHandled());
		TestEqual(TEXT("One new transition"), Program->Rules.Num(), Before+1);
		TestTrue(TEXT("Selection and compilation follow the edit"), bRefresh && Doc->List == "Rules" && Doc->Id == Program->Rules.Last().Id);

		if (GEditor)
		{
			const FString Layout = LayoutSection(*Program), Node = NodeKey(Program->States[0].Id);
			const auto Saved = [&]{ FVector2D At(0,0); GConfig->GetVector2D(*Layout,*Node,At,GEditorPerProjectIni); return At; };
			const FVector2D Placed(410,333);
			UEAnimBoardLayout::Move(Layout,{{Node,FVector2D(290,58)}},{{Node,Placed}},INVTEXT("Move state"));
			const auto Arranged = SNew(SStateBoard,Doc);
			Arranged->Fit(true);
			TestFalse(TEXT("Arrange moves the state"),Saved() == Placed);
			GEditor->UndoTransaction();
			TestTrue(TEXT("Undo puts it back"),Saved() == Placed);
			GEditor->UndoTransaction();
			TestTrue(TEXT("Undo reaches the drag before it"),Saved() == FVector2D(290,58));
			GEditor->RedoTransaction();
			TestTrue(TEXT("Redo follows the same steps"),Saved() == Placed);
			GConfig->EmptySection(*Layout,GEditorPerProjectIni);
		}

		FTransitionDraft Draft;
		Draft.Owner = Program.Get();
		Draft.SetFrom(Program->States[1].Id);
		Draft.To = Program->States[0].Id;
		Draft.Trigger = TEXT("Interrupted");
		TestFalse(TEXT("Dialog blocks endpoints in different groups"),Draft.Create(*Doc));
		Draft.To = Draft.From;
		Draft.Trigger = TEXT("   ");
		TestFalse(TEXT("Dialog blocks empty triggers"),Draft.Create(*Doc));
		Draft.Trigger = TEXT("  Interrupted  ");
		Draft.Template = Program->Rules.Last().Id;
		TestTrue(TEXT("Dialog creates a new named restart"),Draft.Create(*Doc));
		TestEqual(TEXT("Selection follows the new rule"),Doc->Id,Program->Rules.Last().Id);
		TestEqual(TEXT("Trigger is normalized"),Program->Rules.Last().Trigger,FName("Interrupted"));
		TestFalse(TEXT("The same trigger cannot create a second identical edge"),Draft.Create(*Doc));
		TestEqual(TEXT("Rejected drafts do not mutate the program"),Program->Rules.Num(),Before+2);
		const int32 StateCount = Program->States.Num();
		const FName ExpectedGroup = Program->States[1].Group;
		bRefresh = false;
		AddState(Doc);
		TestTrue(TEXT("New graph state selects and refreshes"),bRefresh && Doc->List == "States" &&
			Doc->Id == Program->States.Last().Id && Program->States.Num() == StateCount+1);
		TestEqual(TEXT("New graph state inherits the selected action group"),Program->States.Last().Group,ExpectedGroup);
		TestNotNull(TEXT("New graph state references a real source"),Program->Bank->FindTake(Program->States.Last().Clip));
		TestTrue(TEXT("Graph edits leave the program compilable"),Program->Validate().IsSuccess());
	}
	return true;
}
#endif
