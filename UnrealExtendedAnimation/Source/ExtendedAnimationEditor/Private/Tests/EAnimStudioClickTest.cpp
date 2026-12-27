// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EAnimAssets.h"
#include "EAnimRecords.h"
#include "EAnimSubsystem.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "Input/HittestGrid.h"
#include "Layout/Children.h"
#include "Layout/WidgetPath.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/ObjectWriter.h"
#include "Studio/EAnimStudioAtlas.h"
#include "Studio/EAnimStudioNative.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SToolTip.h"
#include "Widgets/SWindow.h"

// Press every control the Atlas starter shows, one at a time, on a freshly
// opened document. Input goes through Slate's own pointer and key routing.
// Each asset edit must return to the exact source data through undo.
namespace EAnimStudioClicks
{
	constexpr int32 Width = 1440;
	constexpr int32 Height = 900;

	struct FControl
	{
		TSharedPtr<SWidget> Widget;
		TArray<TSharedPtr<SScrollBox>> Scrolls;
		FName Kind;
		FString Name;
		bool bEnabled = true;
	};

	static bool Is(const SWidget& Widget, const TCHAR* Type) { return Widget.GetTypeAsString().StartsWith(Type); }

	static FString TextOf(const TSharedRef<SWidget>& Widget)
	{
		if (Is(*Widget,TEXT("STextBlock"))) return StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
		FString Result;
		auto* Children = Widget->GetChildren();
		for (int32 I = 0; Children && I < Children->Num(); ++I)
		{
			const auto Child = Children->GetChildAt(I);
			if (!Child->GetVisibility().IsVisible()) continue;
			const FString Part = TextOf(Child);
			if (!Part.IsEmpty()) Result += (Result.IsEmpty() ? TEXT("") : TEXT(" ")) + Part;
		}
		return Result;
	}

	static FString TipOf(const SWidget& Widget)
	{
		const auto Tip = const_cast<SWidget&>(Widget).GetToolTip();
		return Tip ? StaticCastSharedPtr<SToolTip>(Tip)->GetTextTooltip().ToString() : FString();
	}

	// Chrome is shared by every screen. Exercise it once, on the graph.
	static void Collect(const TSharedRef<SWidget>& Widget, bool bChrome, bool bEnabled, TArray<TSharedPtr<SScrollBox>> Scrolls,
		FString& Caption, TArray<FControl>& Out)
	{
		if (!Widget->GetVisibility().IsVisible()) return;
		const FString Tag = Widget->GetTag().ToString();
		if (!bChrome && (Tag == TEXT("EAnimStudio.Header") || Tag == TEXT("EAnimStudio.Toolbar") ||
			Tag == TEXT("EAnimStudio.Navigation") || Tag == TEXT("EAnimStudio.Footer"))) return;
		bEnabled &= Widget->IsEnabled();
		if (Is(*Widget,TEXT("SScrollBox"))) Scrolls.Add(StaticCastSharedRef<SScrollBox>(Widget));
		if (Is(*Widget,TEXT("STextBlock")))
		{
			const FString Text = TextOf(Widget);
			if (!Text.IsEmpty()) Caption = Text;
		}
		static const TCHAR* const Kinds[] = {
			TEXT("SComboButton"), TEXT("SButton"), TEXT("SCheckBox"), TEXT("SSpinBox"), TEXT("SEditableText"), TEXT("SSlider"),
			TEXT("Motion::SStateBoard"), TEXT("Motion::STrackBoard"), TEXT("SRecordPlot"), TEXT("SLayerWeight"), TEXT("SMotionAtlasStrip")
		};
		// Content pickers belong to the engine and open their own browser.
		if (Is(*Widget,TEXT("SObjectPropertyEntryBox")) || Is(*Widget,TEXT("SDetailsView")) || Is(*Widget,TEXT("SStandaloneCustomizedValueWidget"))) return;
		if (!Is(*Widget,TEXT("SEditableTextBox")))
			for (const TCHAR* Kind : Kinds)
				if (Is(*Widget,Kind))
				{
					FString Name = TextOf(Widget);
					if (Name.IsEmpty()) Name = TipOf(*Widget);
					if (Kind != Kinds[1] || Name.IsEmpty()) Name = Caption + TEXT(" > ") + Name;
					Name.ReplaceInline(TEXT("\n"),TEXT(" "));
					Out.Add({Widget,MoveTemp(Scrolls),FName(Kind),Name.Left(90),bEnabled});
					return;
				}
		auto* Children = Widget->GetChildren();
		for (int32 I = 0; Children && I < Children->Num(); ++I)
			Collect(Children->GetChildAt(I),bChrome,bEnabled,Scrolls,Caption,Out);
	}

	static TArray<UObject*> Assets(UEAnimMotionProgram& Program)
	{
		TArray<UObject*> Objects{&Program,Program.Bank.Get(),Program.Quality.Get()};
		if (Program.Bank)
		{
			Objects.Add(Program.Bank->Rig.Get());
			for (const auto& Slot : Program.Bank->Parts) Objects.AddUnique(Slot.Part.Get());
		}
		Objects.Remove(nullptr);
		return Objects;
	}

	static uint32 Digest(UEAnimMotionProgram& Program)
	{
		uint32 Result = 0;
		for (UObject* Object : Assets(Program))
			if (Object)
			{
				TArray<uint8> Bytes;
				FObjectWriter Writer(Object,Bytes);
				Result = FCrc::MemCrc32(Bytes.GetData(),Bytes.Num(),Result);
			}
		return Result;
	}

	static uint32 SettingsDigest()
	{
		TArray<uint8> Bytes;
		FObjectWriter Writer(GetMutableDefault<UEAnimSettings>(),Bytes);
		return FCrc::MemCrc32(Bytes.GetData(),Bytes.Num());
	}

	static FString View(const EAnimStudio::FStudioContext& C)
	{
		const auto& P = *C.Preview;
		return FString::Printf(TEXT("%s/%s/%s j%d t%.3f x%.2f loop%d play%d bones%d bind%d seq%d full%d face%d cloth%d mask%d yaw%.0f wind%.2f cmd%d light%d"),
			*C.Screen.ToString(),*C.List.ToString(),*C.Id.ToString(),C.Joint,P.Seconds,C.Rate,C.bLoop,P.bPlaying,P.bShowBones,P.bBindPose,
			C.bSequence,C.bFullTakeover,P.bSoloFace,P.bSoloCloth,P.bShadeMask,P.CameraYaw,P.Wind,P.Commands.Num(),P.bCameraLighting);
	}

	// A studio in its own window on the null desktop, with a mouse and keyboard.
	class FInput : public IAutomationLatentCommand
	{
	public:
		explicit FInput(FAutomationTestBase& InTest)
			: Test(InTest), Studio(SNew(SEAnimStudio).Testing(true)),
			  Window(SNew(SWindow).Title(FText::FromString(TEXT("Extended Animation input"))).ClientSize(FVector2D(Width,Height))
				.AdjustInitialSizeAndPositionForDPIScale(false).SaneWindowPlacement(false).LayoutBorder(FMargin(0))
				.UserResizeBorder(FMargin(0)).SizingRule(ESizingRule::FixedSize).CreateTitleBar(false).FocusWhenFirstShown(false)[Studio])
		{
			Defaults.Reset(DuplicateObject(GetMutableDefault<UEAnimSettings>(),GetTransientPackage()));
			FSlateApplication::Get().AddWindow(Window);
		}

		virtual ~FInput() override
		{
			RestoreSettings();
			if (FSlateApplication::IsInitialized())
			{
				Release();
				FSlateApplication::Get().DismissAllMenus();
				FSlateApplication::Get().RequestDestroyWindow(Window);
			}
		}

	protected:
		bool MakeProgram()
		{
			Program.Reset(NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transient));
			FString Error;
			if (EAnimStudio::CreateAtlas(*Program,Error)) return true;
			Test.AddError(Error);
			return false;
		}

		void RestoreSettings()
		{
			auto* Live = GetMutableDefault<UEAnimSettings>();
			for (TFieldIterator<FProperty> It(UEAnimSettings::StaticClass()); It; ++It) It->CopyCompleteValue_InContainer(Live,Defaults.Get());
		}

		static FPointerEvent Pointer(FVector2D At, bool bDown, FKey Button, const FModifierKeysState& Keys = FModifierKeysState())
		{
			static const TSet<FKey> Down{EKeys::LeftMouseButton}, Up;
			return FPointerEvent(FSlateApplication::CursorUserIndex,FSlateApplication::CursorPointerIndex,At,At,bDown ? Down : Up,Button,0.f,Keys);
		}

		// Slate rereads the cursor every frame. Without this a held button loses its hover state.
		void Move(FVector2D At)
		{
			FSlateApplication::Get().SetCursorPos(At);
			FSlateApplication::Get().ProcessMouseMoveEvent(Pointer(At,Held.IsSet(),EKeys::Invalid));
		}

		bool Press(FVector2D At, const TSharedPtr<SWidget>& Expected, const FModifierKeysState& Keys = FModifierKeysState(), bool bMenu = false)
		{
			const FWidgetPath Path(Window->GetHittestGrid().GetBubblePath(At,0.f,false,FSlateApplication::CursorUserIndex));
			if (!bMenu && (!Path.IsValid() || (Expected && !Path.ContainsWidget(Expected.Get())))) return false;
			Move(At);
			FSlateApplication::Get().ProcessMouseButtonDownEvent(nullptr,Pointer(At,true,EKeys::LeftMouseButton,Keys));
			Held = At;
			HeldKeys = Keys;
			return true;
		}

		void Release()
		{
			if (!Held.IsSet()) return;
			const FVector2D At = Held.GetValue();
			Held.Reset();
			FSlateApplication::Get().ProcessMouseButtonUpEvent(Pointer(At,false,EKeys::LeftMouseButton,HeldKeys));
		}

		static void Type(const FString& Text)
		{
			for (const TCHAR Letter : Text) FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Letter,FModifierKeysState(),0,false));
		}

		static void Key(FKey Which, bool bControl = false)
		{
			const FModifierKeysState Keys(false,false,bControl,false,false,false,false,false,false);
			const uint32 Code = Which == EKeys::Enter ? 13 : Which == EKeys::Tab ? 9 : Which == EKeys::SpaceBar ? 32 : 0;
			FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(Which,Keys,0,false,Code,Code));
			FSlateApplication::Get().ProcessKeyUpEvent(FKeyEvent(Which,Keys,0,false,Code,Code));
		}

		static TSharedPtr<SEditableText> FocusedText()
		{
			const auto Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
			return Focus && Is(*Focus,TEXT("SEditableText")) ? StaticCastSharedPtr<SEditableText>(Focus) : nullptr;
		}

		FAutomationTestBase& Test;
		TSharedRef<SEAnimStudio> Studio;
		TSharedRef<SWindow> Window;
		TStrongObjectPtr<UEAnimMotionProgram> Program;
		TStrongObjectPtr<UEAnimSettings> Defaults;
		TOptional<FVector2D> Held;
		FModifierKeysState HeldKeys;
	};

	class FPressEverything final : public FInput
	{
	public:
		FPressEverything(FAutomationTestBase& InTest, FName InScreen) : FInput(InTest), Screen(InScreen) {}

		virtual bool Update() override
		{
			if (Wait > 0) { --Wait; return false; }
			auto& Slate = FSlateApplication::Get();
			const auto Doc = Studio->Document();
			switch (Phase)
			{
			case 0:
			{
				if (!Program && !MakeProgram()) return true;
				if (bReopen)
				{
					// A section folded by one press would hide its fields from the rest.
					if (Sections.Num()) Doc->InspectorSections = Sections;
					Doc->Open(Program.Get());
					Doc->Navigate(Screen);
					if (!Doc->Preview->bBindPose) Doc->Preview->Scrub(Doc->Preview->Program ? .64 : .14);
				}
				return Next(1,bReopen ? 2 : 0);
			}
			case 1:
			{
				if (Sections.IsEmpty() && Doc->InspectorSections.Num())
				{
					// Open every section except the engine's property view.
					Sections = Doc->InspectorSections;
					for (auto& Item : Sections) Item.Value = !Item.Key.ToString().EndsWith(TEXT("Advanced properties"));
					return Next(0,0);
				}
				if (!Find()) return Finish();
				for (const auto& Scroll : Control.Scrolls) Scroll->ScrollDescendantIntoView(Control.Widget,false);
				return Next(2,1);
			}
			case 2:
			{
				if (!Find()) return Finish();
				static const TCHAR* const Skipped[] = {TEXT("Save"),TEXT("Restore"),TEXT("Diff"),TEXT("Open Project Settings"),TEXT("Rendering settings"),TEXT("Open prototype")};
				Baseline = Digest(*Program);
				// A field that commits a second time when it loses the keyboard shows up here.
				if (const FString Late = Clean && Baseline != Clean ? Difference() : FString(); !Late.IsEmpty())
					Test.AddError(FString::Printf(TEXT("%s: the document changed again after %s · %s"),*Screen.ToString(),*Last,*Late));
				if (Baseline != Clean)
				{
					Copies.Reset();
					for (UObject* Object : Assets(*Program)) Copies.Emplace(DuplicateObject(Object,GetTransientPackage()));
				}
				Clean = Baseline;
				Last = Control.Name;
				Settings = SettingsDigest();
				Before = View(*Doc);
				Chosen.Reset();
				bool bSkip = false;
				for (const TCHAR* Word : Skipped) bSkip |= Control.Name.Contains(Word,ESearchCase::CaseSensitive);
				if (bSkip || !Control.bEnabled)
				{
					Lines.Add(FString::Printf(TEXT("%s\t%s\t%s\t%s"),*Screen.ToString(),*Control.Kind.ToString(),*Control.Name,bSkip ? TEXT("skipped") : TEXT("disabled")));
					++Index;
					return Next(1,0);
				}
				if (!Capture(Pixels)) return true;
				const auto& Geometry = Control.Widget->GetTickSpaceGeometry();
				const FVector2D Size = Geometry.GetLocalSize();
				const float Across = Control.Kind == "SSlider" || Control.Kind == "SLayerWeight" || Control.Kind == "Motion::STrackBoard" ||
					Control.Kind == "SMotionAtlasStrip" ? .35f : .5f;
				if (!Press(Geometry.LocalToAbsolute(FVector2D(Size.X*Across,Size.Y*.5)),Control.Widget))
				{
					Report(TEXT("UNREACHABLE"));
					++Index;
					return Next(0,0);
				}
				// Holding a rebuilt widget would keep its field alive and let it commit twice.
				Control.Widget.Reset();
				Control.Scrolls.Reset();
				return Next(3,2);
			}
			case 3:
				// A real press spans several frames. A rebuild in between would lose the click.
				Release();
				return Next(4,2);
			case 4:
			{
				if (Slate.AnyMenusVisible())
				{
					TArray<TSharedPtr<SWidget>> Options;
					TArray<TSharedRef<SWindow>> Windows;
					Slate.GetAllVisibleWindowsOrdered(Windows);
					for (const auto& Any : Windows) Entries(Any,Options);
					if (Options.IsEmpty()) Chosen = TEXT("[menu]");
					else
					{
						const auto Option = Option_(Options);
						Chosen = TEXT("[") + TextOf(Option.ToSharedRef()) + TEXT("]");
						const auto& Geometry = Option->GetTickSpaceGeometry();
						if (!Press(Geometry.LocalToAbsolute(Geometry.GetLocalSize()*.5),nullptr,FModifierKeysState(),true)) Chosen += TEXT(" unreachable");
					}
				}
				else if (const auto Field = Control.Kind == "SEditableText" || Control.Kind == "SSpinBox" ? FocusedText() : nullptr)
				{
					const FString Old = Field->GetText().ToString();
					Chosen = Replacement(Old);
					Field->SelectAllText();
					Type(Chosen);
					Key(EKeys::Enter);
					Chosen = Old + TEXT(" -> ") + Chosen;
				}
				return Next(5,1);
			}
			case 5:
				Release();
				return Next(6,2);
			case 6:
			{
				if (Chosen.IsEmpty() || Chosen == TEXT("[menu]")) Slate.DismissAllMenus();
				// Leave the hover state before comparing the painted result.
				Move(Window->GetPositionInScreen()+FVector2D(Width-500,Height-12));
				return Next(7,1);
			}
			default:
			{
				TArray<FColor> After;
				if (!Capture(After)) return true;
				int32 Changed = 0;
				for (int32 I = 0; I < After.Num() && I < Pixels.Num(); ++I)
				{
					const FColor A = Pixels[I], B = After[I];
					Changed += FMath::Abs(A.R-B.R)+FMath::Abs(A.G-B.G)+FMath::Abs(A.B-B.B) > 24;
				}
				const FString Now = View(*Doc);
				const bool bEdited = Digest(*Program) != Baseline, bSettings = SettingsDigest() != Settings;
				FString Result;
				if (bEdited) Result += TEXT("EDIT ");
				if (bSettings) Result += TEXT("SETTINGS ");
				if (Now != Before) Result += TEXT("VIEW ");
				if (!Doc->bValid) Result += TEXT("INVALID ");
				if (Doc->Root != Program.Get() && !Control.Name.StartsWith(TEXT("Open linked")))
				{
					Result += TEXT("REPLACED ");
					Test.AddError(FString::Printf(TEXT("%s: %s replaces the open document"),*Screen.ToString(),*Control.Name));
				}
				if (Result.IsEmpty() && Changed < 12) Result = TEXT("NOTHING ");
				if (bEdited)
				{
					int32 Steps = 0;
					while (Digest(*Program) != Baseline && Steps < 4 && GEditor->UndoTransaction()) ++Steps;
					const bool bBack = Digest(*Program) == Baseline;
					Result += bBack ? FString::Printf(TEXT("undo%d "),Steps) : FString(TEXT("NOT-UNDONE "));
					if (!bBack || Steps != 1)
						Test.AddError(FString::Printf(TEXT("%s: %s %s takes %d undo steps%s"),*Screen.ToString(),*Control.Name,*Chosen,Steps,bBack ? TEXT("") : TEXT(" and still differs")));
					if (!bBack) { Program.Reset(); Clean = 0; }
				}
				// Popup menus are separate windows. Prove that the press reached the entry.
				if (Chosen.StartsWith(TEXT("[")) && Chosen != TEXT("[menu]") && Slate.AnyMenusVisible())
					Test.AddError(FString::Printf(TEXT("%s: the menu of %s stayed open after %s"),*Screen.ToString(),*Control.Name,*Chosen));
				Report(FString::Printf(TEXT("%spx%d | %s | %s%s"),*Result,Changed,*Doc->Status.Left(110),
					Now == Before ? TEXT("") : *Now,Result.Contains(TEXT("NOTHING")) ? TEXT(" <<<") : TEXT("")));
				bReopen = bEdited || bSettings || Now != Before || Changed >= 12;
				Slate.DismissAllMenus();
				RestoreSettings();
				Doc->ClosePopup();
				++Index;
				return Next(0,0);
			}
			}
		}

	private:
		bool Next(int32 InPhase, int32 Frames) { Phase = InPhase; Wait = Frames; return false; }

		bool Find()
		{
			TArray<FControl> Controls;
			FString Caption;
			Collect(Studio,Screen == "graph",true,{},Caption,Controls);
			if (!Controls.IsValidIndex(Index)) return false;
			Control = Controls[Index];
			return true;
		}

		bool Finish()
		{
			const FString Path = FPaths::ProjectSavedDir() / TEXT("ExtendedAnimation/Clicks") / (Screen.ToString() + TEXT(".tsv"));
			FFileHelper::SaveStringArrayToFile(Lines,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			Test.AddInfo(FString::Printf(TEXT("%s: %d controls"),*Screen.ToString(),Index));
			if (!Index) Test.AddError(Screen.ToString() + TEXT(" shows no controls"));
			return true;
		}

		void Report(const FString& Result)
		{
			Lines.Add(FString::Printf(TEXT("%s\t%s\t%s\t%s\t%s"),*Screen.ToString(),*Control.Kind.ToString(),*Control.Name,*Chosen,*Result));
		}

		bool Capture(TArray<FColor>& Out)
		{
			FIntVector Size;
			if (FSlateApplication::Get().TakeScreenshot(Studio,Out,Size) && Size.X == Width && Size.Y == Height) return true;
			Test.AddError(TEXT("Could not read the Slate surface"));
			return false;
		}

		// Name the property a late commit reached.
		FString Difference() const
		{
			TArray<FString> Names;
			const auto Objects = Assets(*Program);
			for (int32 I = 0; I < Objects.Num() && I < Copies.Num(); ++I)
				for (TFieldIterator<FProperty> It(Objects[I]->GetClass()); It; ++It)
				{
					if (Copies[I]->GetClass() != Objects[I]->GetClass() || It->Identical_InContainer(Objects[I],Copies[I].Get())) continue;
					FString Old, New;
					It->ExportText_InContainer(0,Old,Copies[I].Get(),nullptr,nullptr,PPF_None);
					It->ExportText_InContainer(0,New,Objects[I],nullptr,nullptr,PPF_None);
					// Curves recreate their internal key handles without changing a value.
					if (Old == New) continue;
					int32 At = 0;
					while (At < Old.Len() && At < New.Len() && Old[At] == New[At]) ++At;
					Names.Add(Objects[I]->GetClass()->GetName() / It->GetName() + TEXT(" ") + Old.Mid(FMath::Max(0,At-50),90) + TEXT(" => ") + New.Mid(FMath::Max(0,At-50),90));
				}
			return FString::Join(Names,TEXT("; "));
		}

		static void Entries(const TSharedRef<SWidget>& Widget, TArray<TSharedPtr<SWidget>>& Out)
		{
			if (!Widget->GetVisibility().IsVisible() || !Widget->IsEnabled()) return;
			if (Is(*Widget,TEXT("SMenuEntryButton"))) { Out.Add(Widget); return; }
			auto* Children = Widget->GetChildren();
			for (int32 I = 0; Children && I < Children->Num(); ++I) Entries(Children->GetChildAt(I),Out);
		}

		// Prefer an entry that differs from the value already shown.
		TSharedPtr<SWidget> Option_(const TArray<TSharedPtr<SWidget>>& Options) const
		{
			for (int32 I = Options.Num()-1; I >= 0; --I)
				if (const FString Text = TextOf(Options[I].ToSharedRef()); !Text.IsEmpty() && !Control.Name.EndsWith(TEXT("> ") + Text)) return Options[I];
			return Options.Last();
		}

		static FString Replacement(const FString& Old)
		{
			if (Old.IsEmpty()) return TEXT("zz");
			if (Old.StartsWith(TEXT("#"))) return TEXT("#3366CC");
			FString Number = Old;
			Number.RemoveFromEnd(TEXT("%"));
			if (!Number.IsNumeric()) return Old + TEXT("_x");
			const double Value = FCString::Atod(*Number);
			return Value ? FString::SanitizeFloat(FMath::RoundToDouble(Value*50.)/100.,0) : TEXT("1");
		}

		FName Screen;
		FControl Control;
		TArray<FString> Lines;
		TArray<FColor> Pixels;
		TArray<TStrongObjectPtr<UObject>> Copies;
		TMap<FName,bool> Sections;
		FString Before, Chosen, Last;
		uint32 Baseline = 0, Settings = 0, Clean = 0;
		int32 Index = 0, Phase = 0, Wait = 0;
		bool bReopen = true;
	};

	// The hand-offs a person makes between fields, buttons and shortcuts.
	class FHandOffs final : public FInput
	{
	public:
		explicit FHandOffs(FAutomationTestBase& InTest) : FInput(InTest)
		{
			const auto Doc = [this]{ return Studio->Document(); };
			const auto Expect = [this](const TCHAR* What, bool bResult){ Test.TestTrue(What,bResult); };
			const auto State = [this](FName Id){ return Program->States.FindByPredicate([Id](const auto& S){ return S.Id == Id; }); };
			const auto Step = [this](TFunction<void()> Do, int32 Frames = 3){ Steps.Add({MoveTemp(Do),Frames}); };
			const auto Click = [this,Step](const TCHAR* Kind, const TCHAR* Name, bool bShift = false)
			{
				Step([this,Kind,Name]
				{
					for (const auto& C : Controls())
						if (Named(C,Kind,Name)) { for (const auto& Scroll : C.Scrolls) Scroll->ScrollDescendantIntoView(C.Widget,false); break; }
				},2);
				Step([this,Kind,Name,bShift]{ PressNamed(Kind,Name,bShift); });
				Step([this]{ Release(); });
			};
			Step([this]
			{
				Studio->Document()->Open(Program.Get());
				Studio->Document()->Select("States","Strike");
				Studio->Document()->Preview->Scrub(.64);
			},8);

			// A field commits as the next control is pressed. That press must still count.
			Click(TEXT("SSpinBox"),TEXT("Play rate"));
			Step([this]{ Retype(TEXT("0.5")); });
			Step([this]{ Baseline = Program->States.Num(); },0);
			Click(TEXT("SButton"),TEXT("Duplicate"));
			Step([=,this]
			{
				Expect(TEXT("Typed play rate is committed by the next click"),FMath::IsNearlyEqual(State("Strike")->Rate,.5f));
				Expect(TEXT("The click after typing is not lost"),Program->States.Num() == Baseline+1);
				while (Program->States.Num() > Baseline && GEditor->UndoTransaction()) {}
				GEditor->UndoTransaction();
				Expect(TEXT("Both edits undo"),State("Strike") && FMath::IsNearlyEqual(State("Strike")->Rate,1.f));
				Doc()->Select("States","Strike");
			},6);

			// Tab carries the keyboard to the next field through the rebuild.
			Click(TEXT("SEditableText"),TEXT("Name"));
			Step([this]{ Retype(TEXT("Slash")); });
			Step([this]{ Key(EKeys::Tab); },6);
			Step([=,this]
			{
				Expect(TEXT("Tab commits the name"),State("Slash") != nullptr);
				Expect(TEXT("The renamed state stays selected"),Doc()->Id == "Slash");
				Expect(TEXT("Rules follow the rename"),!Program->Rules.ContainsByPredicate([](const auto& R){ return R.From == "Strike" || R.To == "Strike"; }));
				Expect(TEXT("Tab leaves the keyboard inside the editor"),Studio->HasFocusedDescendants());
				GEditor->UndoTransaction();
			},6);
			Step([=,this]{ Expect(TEXT("Undoing a rename keeps the record selected"),Doc()->Id == "Strike"); },0);

			// Enter ends a field. The shortcuts must work straight away.
			Step([this]{ Studio->Document()->Select("States","Strike"); },6);
			Click(TEXT("SEditableText"),TEXT("Name"));
			Step([this]{ Retype(TEXT("Cut")); Key(EKeys::Enter); },6);
			Step([this]{ Key(EKeys::SpaceBar); });
			Step([=,this]
			{
				Expect(TEXT("Enter commits the name"),State("Cut") != nullptr);
				Expect(TEXT("Space plays after a committed field"),Doc()->Preview->bPlaying);
				Expect(TEXT("The toolbar offers Pause while playing"),Shows(TEXT("SButton"),TEXT("Pause")));
				Key(EKeys::Home);
			},4);
			Step([=,this]
			{
				Expect(TEXT("Seeking stops playback"),!Doc()->Preview->bPlaying);
				Expect(TEXT("The toolbar offers Play again"),Shows(TEXT("SButton"),TEXT("Play")) && !Shows(TEXT("SButton"),TEXT("Pause")));
				GEditor->UndoTransaction();
			},6);

			// A number box ends the same way: one commit, a fresh compile and working shortcuts.
			Step([this]{ Studio->Document()->Select("States","Strike"); Start = Digest(*Program); },6);
			Click(TEXT("SSpinBox"),TEXT("Play rate"));
			Step([this]{ Retype(TEXT("0.5")); Key(EKeys::Enter); },6);
			Step([=,this]
			{
				Expect(TEXT("Enter commits the number"),FMath::IsNearlyEqual(State("Strike")->Rate,.5f));
				Expect(TEXT("The preview compiled the new number"),Doc()->Preview->Program && Doc()->Preview->Program->States.ContainsByPredicate(
					[](const auto& S){ return S.Id == "Strike" && FMath::IsNearlyEqual(S.Rate,.5f); }));
				Expect(TEXT("The number box gives the keyboard back"),!FocusedText() && Studio->HasKeyboardFocus());
				Doc()->Select("States","Guard");
			},6);
			Step([=,this]
			{
				GEditor->UndoTransaction();
				Expect(TEXT("The number was committed once"),Digest(*Program) == Start);
			},6);

			// Prototype shortcuts: B for bones, F for the large preview.
			Step([=,this]{ bBefore = Doc()->Preview->bShowBones; Doc()->Navigate("layers"); },6);
			Step([this]{ Key(EKeys::B); });
			Step([=,this]{ Expect(TEXT("B toggles the skeleton"),Doc()->Preview->bShowBones != bBefore); Key(EKeys::B); Key(EKeys::F); },5);
			Step([=,this]{ Expect(TEXT("F enlarges the preview"),!Shows(TEXT("SButton"),TEXT("Add layer"))); Key(EKeys::F); },5);
			Step([=,this]{ Expect(TEXT("F restores the workspace"),Shows(TEXT("SButton"),TEXT("Add layer"))); Doc()->Navigate("valid"); },6);
			Step([this]{ Key(EKeys::SpaceBar); });
			Step([=,this]{ Expect(TEXT("Space respects the disabled Play button"),!Doc()->Preview->bPlaying); });

			// Shift-click selects a state. It must not connect the state to itself.
			Step([=,this]{ Doc()->Navigate("graph"); Doc()->Select("States","Guard"); Baseline = Program->Rules.Num(); },6);
			Click(TEXT("Motion::SStateBoard"),TEXT(""),true);
			Step([=,this]{ Expect(TEXT("Shift-click adds no transition"),Program->Rules.Num() == Baseline); Doc()->ClosePopup(); },4);

			// A second capture replaces the first, and both show their result.
			for (int32 Pass = 0; Pass < 2; ++Pass)
			{
				Step([=,this]{ Doc()->Navigate("graph"); },6);
				Click(TEXT("SButton"),TEXT("Capture"));
				Step([=,this]{ Expect(TEXT("Capture opens the replay it recorded"),Doc()->Screen == "replay" && Doc()->Capture.IsValid()); },4);
			}
			Step([=,this]{ Doc()->Open(Program.Get()); },6);

			// A refresh must not throw a scrolled panel back to its top.
			Step([=,this]{ Doc()->Navigate("profile"); },8);
			Step([this]
			{
				const FVector2D At = Window->GetPositionInScreen()+FVector2D(Width-120,Height-120);
				static const TSet<FKey> None;
				Move(At);
				FSlateApplication::Get().ProcessMouseWheelOrGestureEvent(FPointerEvent(FSlateApplication::CursorUserIndex,FSlateApplication::CursorPointerIndex,
					At,At,None,EKeys::Invalid,-3.f,FModifierKeysState()),nullptr);
			},30);
			Step([=,this]
			{
				Scrolled = Doc()->InspectorScroll.FindRef("profile.toolDetails");
				Expect(TEXT("The wheel scrolls Details"),Scrolled > 0.f);
				Doc()->Rebuild();
			},8);
			Step([=,this]{ Expect(TEXT("A refresh keeps the scroll position"),FMath::IsNearlyEqual(DetailsOffset(),Scrolled,1.f)); },0);

			// The hold belongs to the state. The blend belongs to one transition, and leaves its neighbours alone.
			Step([=,this]{ Doc()->Navigate("graph"); Doc()->Select("States","Strike"); Start = Digest(*Program); },6);
			Click(TEXT("SSpinBox"),TEXT("Min hold"));
			Step([this]{ Retype(TEXT("120")); Key(EKeys::Enter); },6);
			Step([=,this]
			{
				Expect(TEXT("The hold is committed in milliseconds"),FMath::IsNearlyEqual(State("Strike")->HoldSeconds,.12));
				GEditor->UndoTransaction();
				Expect(TEXT("One undo clears it"),Digest(*Program) == Start);
				Doc()->Navigate("rules");
				Doc()->Select("Rules","Ready");
			},8);
			Click(TEXT("SSpinBox"),TEXT("Blend"));
			Step([this]{ Retype(TEXT("250")); Key(EKeys::Enter); },6);
			Step([=,this]
			{
				int32 Changed = 0;
				for (const auto& R : Program->Rules) Changed += FMath::IsNearlyEqual(R.BlendSeconds,.25);
				const auto* Ready = Program->Rules.FindByPredicate([](const auto& R){ return R.Id == "Ready"; });
				Expect(TEXT("Only the selected transition blends longer"),Changed == 1 && Ready && FMath::IsNearlyEqual(Ready->BlendSeconds,.25));
				GEditor->UndoTransaction();
				Expect(TEXT("The blend undoes in one step"),Digest(*Program) == Start);
			},6);

			// An overlay needs a target that can play on top. Until then the rule stays as it is.
			Step([=,this]{ Doc()->Navigate("rules"); Doc()->Select("Rules",Program->Rules[0].Id); Start = Digest(*Program); },6);
			Step([=,this]
			{
				Program->Rules[0].Policy = EEAnimInterrupt::Overlay;
				Expect(TEXT("The sample's attack cannot be an overlay"),!Program->Validate().bSuccess);
				Program->Rules[0].Policy = EEAnimInterrupt::Replace;
				Expect(TEXT("The rule is unchanged"),Digest(*Program) == Start);
			},0);

			// Cancel the scene after and before its beat, then let it continue.
			Step([=,this]{ Doc()->Navigate("scene"); Doc()->Select("Roles","Giver"); Doc()->Preview->Scrub(.64); },8);
			Click(TEXT("SButton"),TEXT("451 ms"));
			Step([=,this]
			{
				Expect(TEXT("The button cancels after the transfer"),Doc()->Preview->bCancelScene && Doc()->Preview->SceneOwner == "Receiver" &&
					FMath::IsNearlyEqual(Doc()->Preview->Seconds,.451));
			},5);
			Click(TEXT("SButton"),TEXT("449 ms"));
			Step([=,this]{ Doc()->Preview->Scrub(.7); Expect(TEXT("Before the beat, the giver keeps the prop"),Doc()->Preview->SceneOwner == "Giver"); },5);
			Click(TEXT("SButton"),TEXT("Continue"));
			Step([=,this]{ Expect(TEXT("Continue clears the cancellation"),!Doc()->Preview->bCancelScene && Doc()->Preview->SceneOwner == "Receiver"); },4);

			// A free marker leaves the take in one step, and one undo brings it back.
			Step([=,this]
			{
				Doc()->Navigate("bank");
				Doc()->Select("Takes","Sword_Strike");
				Baseline = Program->Bank->FindTake("Sword_Strike")->Markers.Num();
				Start = Digest(*Program);
			},6);
			Click(TEXT("SButton"),TEXT("Edit markers"));
			Step([this]{},4);
			Click(TEXT("SButton"),TEXT("Remove Impact"));
			Step([=,this]
			{
				Expect(TEXT("The marker is gone"),Program->Bank->FindTake("Sword_Strike")->Markers.Num() == Baseline-1 && Doc()->bValid);
				GEditor->UndoTransaction();
				Expect(TEXT("One undo restores it"),Digest(*Program) == Start);
			},6);

			// Hidden records stay out of reach of the record shortcuts.
			for (const FName Screen : {FName("net"),FName("replay"),FName("render")})
			{
				Step([=,this]{ Doc()->Navigate(Screen); Baseline = int32(Digest(*Program)); },6);
				Step([this]{ Key(EKeys::D,true); },4);
				Step([=,this]{ Expect(*(TEXT("Ctrl+D leaves hidden records alone on ") + Screen.ToString()),int32(Digest(*Program)) == Baseline); },0);
			}

			// Adding a record keeps the document compiling on every list screen.
			for (const FName Screen : {FName("rig"),FName("parts"),FName("graph"),FName("layers"),FName("mask"),FName("time"),FName("ik"),FName("scene"),FName("physics"),FName("face"),FName("cloth")})
				for (const EAnimEditor::EChange Edit : {EAnimEditor::EChange::Add,EAnimEditor::EChange::Duplicate})
				{
					const FString What = Screen.ToString() + (Edit == EAnimEditor::EChange::Add ? TEXT(" add") : TEXT(" duplicate"));
					Step([=,this]
					{
						Doc()->Navigate(Screen);
						Baseline = EAnimEditor::Ids(Doc()->Asset,Doc()->List).Num();
						Start = Digest(*Program);
						Doc()->Edit(Edit);
					},5);
					Step([=,this]
					{
						Test.TestEqual(What + TEXT(" creates one record"),EAnimEditor::Ids(Doc()->Asset,Doc()->List).Num(),Baseline+1);
						// A new garment has no size until its grid is created, and says so.
						const bool bGrid = Screen == "cloth" && Edit == EAnimEditor::EChange::Add;
						if (bGrid) Test.TestTrue(What + TEXT(" asks for a grid"),Doc()->Status.Contains(TEXT("Create grid")));
						else if (!Doc()->bValid) Test.AddError(What + TEXT(" breaks the program: ") + Doc()->Status);
						if (Digest(*Program) != Start) GEditor->UndoTransaction();
						Test.TestTrue(What + TEXT(" undoes in one step"),Digest(*Program) == Start);
					},5);
				}
		}

		virtual bool Update() override
		{
			if (!Program && !MakeProgram()) return true;
			if (Wait > 0) { --Wait; return false; }
			if (!Steps.IsValidIndex(Index)) return true;
			const auto Current = Steps[Index++];
			Current.Key();
			Wait = Current.Value;
			return false;
		}

	private:
		TArray<FControl> Controls() const
		{
			TArray<FControl> Out;
			FString Caption;
			Collect(Studio,true,true,{},Caption,Out);
			return Out;
		}

		bool Shows(const TCHAR* Kind, const FString& Name) const
		{
			return Controls().ContainsByPredicate([&](const auto& C){ return C.Kind == Kind && (C.Name == Name || C.Name.StartsWith(Name + TEXT(" "))); });
		}

		// The scroll offset of the painted Details panel.
		float DetailsOffset() const
		{
			for (const auto& C : Controls())
				if (C.Scrolls.Num() && C.Widget->GetTickSpaceGeometry().GetAbsolutePosition().X > Window->GetPositionInScreen().X+Width-280)
					return C.Scrolls[0]->GetScrollOffset();
			return 0.f;
		}

		static bool Named(const FControl& C, const TCHAR* Kind, const FString& Name)
		{
			return C.Kind == Kind && C.bEnabled && (Name.IsEmpty() || C.Name == Name || C.Name.StartsWith(Name + TEXT(" ")));
		}

		void PressNamed(const TCHAR* Kind, const FString& Name, bool bShift)
		{
			for (const auto& C : Controls())
			{
				if (!Named(C,Kind,Name)) continue;
				const auto& Geometry = C.Widget->GetTickSpaceGeometry();
				const FModifierKeysState Keys(bShift,false,false,false,false,false,false,false,false);
				if (Press(Geometry.LocalToAbsolute(Geometry.GetLocalSize()*.5),C.Widget,Keys)) return;
			}
			Test.AddError(FString::Printf(TEXT("No reachable %s named %s on %s"),Kind,*Name,*Studio->Document()->Screen.ToString()));
		}

		void Retype(const FString& Text)
		{
			const auto Field = FocusedText();
			if (!Field) { Test.AddError(TEXT("No text field has the keyboard for ") + Text); return; }
			Field->SelectAllText();
			Type(Text);
		}

		TArray<TPair<TFunction<void()>,int32>> Steps;
		int32 Index = 0, Wait = 0, Baseline = 0;
		uint32 Start = 0;
		float Scrolled = 0.f;
		bool bBefore = false;
	};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FEAnimStudioClickTest, "UnrealExtendedAnimation.Editor.StudioInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

void FEAnimStudioClickTest::GetTests(TArray<FString>& OutNames, TArray<FString>& OutCommands) const
{
	TArray<FName> Names = EAnimStudio::Screens();
	Names.Insert("handoffs",0);
	for (const FName Name : Names)
	{
		OutNames.Add(Name.ToString());
		OutCommands.Add(Name.ToString());
	}
}

bool FEAnimStudioClickTest::RunTest(const FString& Parameters)
{
	// Only the null desktop used by an offscreen run may receive this input.
	if (!FParse::Param(FCommandLine::Get(),TEXT("EAnimStudioInput")) || !FParse::Param(FCommandLine::Get(),TEXT("RenderOffScreen")) || GUsingNullRHI)
	{
		AddInfo(TEXT("Input sweep skipped. Pass -EAnimStudioInput -RenderOffScreen to press every control."));
		return true;
	}
	if (Parameters == TEXT("handoffs")) AddCommand(new EAnimStudioClicks::FHandOffs(*this));
	else AddCommand(new EAnimStudioClicks::FPressEverything(*this,FName(*Parameters)));
	return true;
}

#endif
