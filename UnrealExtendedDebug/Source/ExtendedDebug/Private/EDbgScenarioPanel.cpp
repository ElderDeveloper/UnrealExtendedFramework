// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgScenarioPanel.h"

#if EXTENDED_DEBUG_ENABLED

#include "EDbgPlaytest.h"
#include "EDbgSubsystem.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace EDbgScenarioPanel
{
	enum class ECommand
	{
		Load, Save, New, Run, Validate, Cancel, Back, Next, Up, Down, Remove, Add, Wait, Set, Clear, Timeout, Repeat,
		SetArrival, ClearArrival, Record, Replay, Stop, TrimStart, TrimEnd, LoadClip, SaveClip
	};

	class SScenarioEditor : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SScenarioEditor) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, UEDbgSubsystem* InDebug)
		{
			Debug = InDebug;
			Session = InDebug->GetPlaytest();
			const TSharedRef<SVerticalBox> Body = SNew(SVerticalBox);
			auto Row = [&Body]()
			{
				const TSharedRef<SHorizontalBox> Bar = SNew(SHorizontalBox);
				Body->AddSlot().AutoHeight().Padding(0, 2)[Bar];
				return Bar;
			};
			auto Button = [this](const TSharedRef<SHorizontalBox>& Bar, const TCHAR* Label, ECommand Command)
			{
				Bar->AddSlot().AutoWidth().Padding(0, 0, 3, 0)
				[
					SNew(SButton).Text(FText::FromString(Label)).OnClicked(this, &SScenarioEditor::Execute, Command)
				];
			};
			auto Input = [](const TSharedRef<SHorizontalBox>& Bar, TSharedPtr<SEditableTextBox>& Box, const TCHAR* Hint)
			{
				Bar->AddSlot().FillWidth(1).Padding(0, 0, 3, 0)[SAssignNew(Box, SEditableTextBox).HintText(FText::FromString(Hint))];
			};
			auto Bar = Row();
			Input(Bar, IdBox, TEXT("Scenario or clip ID"));
			Button(Bar, TEXT("Load"), ECommand::Load);
			Button(Bar, TEXT("New"), ECommand::New);
			Button(Bar, TEXT("Save copy"), ECommand::Save);
			Button(Bar, TEXT("Validate"), ECommand::Validate);
			Button(Bar, TEXT("Run"), ECommand::Run);
			Button(Bar, TEXT("Cancel"), ECommand::Cancel);
			auto TraceOption = [this, &Body](const TCHAR* Label, const TCHAR* File, auto Getter, auto Setter)
			{
				Body->AddSlot().AutoHeight().Padding(0, 3)
				[
					SNew(SCheckBox)
					.IsEnabled_Lambda([Weak = Session]()
					{
						const auto Test = Weak.Pin();
						return Test && Test->IsConfigured() && !Test->IsRunning();
					})
					.IsChecked_Lambda([Weak = Session, Getter]()
					{
						const auto Test = Weak.Pin();
						return Test && (Test.Get()->*Getter)() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
					})
					.OnCheckStateChanged_Lambda([Weak = Session, Setter](ECheckBoxState State)
					{
						if (const auto Test = Weak.Pin()) (Test.Get()->*Setter)(State == ECheckBoxState::Checked);
					})
					.ToolTipText(FText::FromString(FString::Printf(
						TEXT("Save %s with this profile's run reports. Review actor and asset names before sharing."), File)))
					[SNew(STextBlock).Text(FText::FromString(Label))]
				];
			};
			TraceOption(TEXT("Save Gameplay Event Inspector trace locally"), TEXT("gameplay-trace.json"),
				&FEDbgPlaytest::IsGameplayTraceEnabled, &FEDbgPlaytest::SetGameplayTraceEnabled);
			TraceOption(TEXT("Save asset trace locally"), TEXT("asset-trace.json"),
				&FEDbgPlaytest::IsAssetTraceEnabled, &FEDbgPlaytest::SetAssetTraceEnabled);
			Body->AddSlot().AutoHeight().Padding(0, 4)[SNew(STextBlock).AutoWrapText(true).Text(this, &SScenarioEditor::Preview)];
			Bar = Row();
			Button(Bar, TEXT("Previous"), ECommand::Back);
			Button(Bar, TEXT("Next"), ECommand::Next);
			Button(Bar, TEXT("Move up"), ECommand::Up);
			Button(Bar, TEXT("Move down"), ECommand::Down);
			Button(Bar, TEXT("Remove"), ECommand::Remove);
			Button(Bar, TEXT("Wait on/off"), ECommand::Wait);
			Button(Bar, TEXT("Repeats +"), ECommand::Repeat);
			Bar = Row();
			Input(Bar, ActionBox, TEXT("Action ID"));
			Button(Bar, TEXT("Append action"), ECommand::Add);
			Input(Bar, TimeoutBox, TEXT("Deadline in ms"));
			Button(Bar, TEXT("Set timeout"), ECommand::Timeout);
			Bar = Row();
			Input(Bar, ArrivalBox, TEXT("Approved arrival map ID"));
			Button(Bar, TEXT("Set arrival"), ECommand::SetArrival);
			Button(Bar, TEXT("Clear arrival"), ECommand::ClearArrival);
			Bar = Row();
			Input(Bar, ProbeBox, TEXT("Observation ID"));
			Input(Bar, ExpectedBox, TEXT("true, false or integer"));
			Button(Bar, TEXT("Set check"), ECommand::Set);
			Button(Bar, TEXT("Remove check"), ECommand::Clear);
			Body->AddSlot().AutoHeight().Padding(0, 8, 0, 2)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("Game actions  |  Esc stops a run or recording")))
			];
			Bar = Row();
			Button(Bar, TEXT("Record"), ECommand::Record);
			Button(Bar, TEXT("Stop"), ECommand::Stop);
			Button(Bar, TEXT("Replay"), ECommand::Replay);
			Button(Bar, TEXT("Trim first"), ECommand::TrimStart);
			Button(Bar, TEXT("Trim last"), ECommand::TrimEnd);
			Button(Bar, TEXT("Load clip"), ECommand::LoadClip);
			Button(Bar, TEXT("Save clip"), ECommand::SaveClip);
			Body->AddSlot().AutoHeight().Padding(0, 6)[SNew(STextBlock).AutoWrapText(true).Text(this, &SScenarioEditor::Status)];
			ChildSlot[SNew(SScrollBox) + SScrollBox::Slot()[Body]];
		}

	private:
		FText Preview() const
		{
			const auto Test = Session.Pin();
			if (!Test || !Test->IsConfigured()) return FText::FromString(TEXT("No project test bindings for this game instance."));
			const auto& Plan = Test->EditDraft();
			FString Text = FString::Printf(TEXT("%s  |  %s  |  %s  |  %d repeats\n"), *Plan.Id, *Plan.Map, *Plan.Profile, Plan.Repeats);
			if (Plan.Steps.IsValidIndex(Selected))
			{
				const auto& Step = Plan.Steps[Selected];
				Text += FString::Printf(TEXT("Block %d/%d  %s  %d ms  %s  %s\n"), Selected + 1, Plan.Steps.Num(),
					*Step.Action, Step.TimeoutMs, Step.bWait ? TEXT("wait for checks") : TEXT("check once"), *Step.ArrivalMap);
				for (const auto& Pair : Step.Expect) Text += Pair.Key + TEXT(" = ") + Pair.Value.ToString() + TEXT("    ");
			}
			else Text += TEXT("Load a scenario or enter a new ID, then append a project action.");
			return FText::FromString(Text);
		}

		FText Status() const
		{
			const auto Test = Session.Pin();
			if (!Test) return FText::GetEmpty();
			const double Now = FPlatformTime::Seconds();
			if (Now >= RefreshAt)
			{
				const auto& Clip = Test->GetRecording();
				FString Text = FString::Printf(TEXT("%s\n%d inputs  %s\n"), *Message, Clip.Num(), *Test->GetInputStatus());
				if (!Clip.IsEmpty()) Text += FString::Printf(TEXT("%s to %s  |  %d ms\n"), *Clip[0].Action, *Clip.Last().Action, Clip.Last().Milliseconds);
				Cached = FText::FromString(Text + Test->Describe() + TEXT("\n") + Test->Timeline());
				RefreshAt = Now + 0.2;
			}
			return Cached;
		}

		FReply Execute(ECommand Command)
		{
			const auto Test = Session.Pin();
			if (!Debug.IsValid() || !Test) return FReply::Handled();
			// Running a scenario or starting a clip closes this menu during the click callback.
			const auto KeepAlive = SharedThis(this);
			(void)KeepAlive;
			RefreshAt = 0.0;
			Message.Reset();
			if (Command == ECommand::Cancel) Test->Cancel();
			else if (!Test->IsConfigured()) Message = TEXT("The project must configure a test profile first.");
			else Apply(*Test, Command);
			return FReply::Handled();
		}

		void Apply(FEDbgPlaytest& Test, ECommand Command)
		{
			const FString Name = IdBox->GetText().ToString().TrimStartAndEnd();
			const int32 Player = Debug->GetSelectedPlayerIndex();
			auto& Plan = Test.EditDraft();
			const auto& Policy = Test.GetPolicy();
			const int32 Count = Test.GetRecording().Num();
			switch (Command)
			{
			case ECommand::Load:
				if (Test.Load(Name, Plan, Message)) Selected = 0;
				return;
			case ECommand::Save:
				if (Test.SaveCopy(Plan, Name, Message)) { Plan.Id = Name; Message = TEXT("Saved a new scenario."); }
				return;
			case ECommand::New:
				if (!EDbgScenario::IsIdentifier(Name)) { Message = TEXT("Enter a new scenario ID."); return; }
				Plan = FEDbgScenario();
				Plan.Id = Name;
				Plan.Map = Policy.Map;
				Plan.Profile = Policy.Profile;
				Selected = 0;
				return;
			case ECommand::Run: Test.Start(Plan, Player, Message); return;
			case ECommand::Validate:
				if (EDbgScenario::Validate(EDbgScenario::Serialize(Plan), Policy, Message)) Message = TEXT("Valid for the current project bindings.");
				return;
			case ECommand::Record:
				if (!Test.BeginRecording(Player)) Message = TEXT("Check the map, input mapping and active session.");
				return;
			case ECommand::Replay:
				if (!Test.Replay(Player)) Message = TEXT("Check the recording, selected player and map.");
				return;
			case ECommand::Stop: Test.StopInput(); return;
			case ECommand::LoadClip: Test.LoadRecording(Name, Message); return;
			case ECommand::SaveClip:
				if (Test.SaveRecording(Name, Message)) Message = TEXT("Saved a new clip.");
				return;
			case ECommand::TrimStart:
			case ECommand::TrimEnd:
				if (!Test.Trim(Command == ECommand::TrimStart ? 1 : 0, Count - (Command == ECommand::TrimEnd ? 2 : 1)))
					Message = TEXT("Keep at least one input and stop playback first.");
				return;
			case ECommand::Repeat: Plan.Repeats = Plan.Repeats % 10 + 1; return;
			case ECommand::Add:
			{
				const FString Key = ActionBox->GetText().ToString();
				if (!Policy.Actions.Contains(Key) || Plan.Steps.Num() >= 32) { Message = TEXT("Check the action ID and 32-block limit."); return; }
				Selected = Plan.Steps.AddDefaulted();
				Plan.Steps[Selected].Action = Key;
				return;
			}
			default: break;
			}
			if (!Plan.Steps.IsValidIndex(Selected)) { Message = TEXT("Select or add a block first."); return; }
			auto& Step = Plan.Steps[Selected];
			if (Command == ECommand::Back || Command == ECommand::Next || Command == ECommand::Up || Command == ECommand::Down)
			{
				const int32 Index = Selected + ((Command == ECommand::Back || Command == ECommand::Up) ? -1 : 1);
				if (!Plan.Steps.IsValidIndex(Index)) return;
				if (Command == ECommand::Up || Command == ECommand::Down) Plan.Steps.Swap(Selected, Index);
				Selected = Index;
			}
			else if (Command == ECommand::Remove)
			{
				Plan.Steps.RemoveAt(Selected);
				Selected = FMath::Max(0, Selected - 1);
			}
			else if (Command == ECommand::Wait) Step.bWait = !Step.bWait;
			else if (Command == ECommand::ClearArrival) Step.ArrivalMap.Reset();
			else if (Command == ECommand::SetArrival)
			{
				const FString Destination = ArrivalBox->GetText().ToString().TrimStartAndEnd();
				const FString* Allowed = Policy.ArrivalMaps.Find(Destination);
				if (Allowed && Allowed->Equals(Destination, ESearchCase::CaseSensitive))
					Step.ArrivalMap = Destination;
				else Message = TEXT("Choose the exact map ID registered by the project.");
			}
			else if (Command == ECommand::Timeout)
			{
				int32 Milliseconds = 0;
				const FString Value = TimeoutBox->GetText().ToString().TrimStartAndEnd();
				if (LexTryParseString(Milliseconds, *Value) && Milliseconds >= 1 && Milliseconds <= 30000
					&& FString::FromInt(Milliseconds) == Value)
					Step.TimeoutMs = Milliseconds;
				else Message = TEXT("Use 1 to 30000 milliseconds.");
			}
			else
			{
				const FString Key = ProbeBox->GetText().ToString();
				const auto* Type = Policy.Observations.Find(Key);
				const FString Value = ExpectedBox->GetText().ToString();
				int32 Integer = 0;
				if (Command == ECommand::Clear) Step.Expect.Remove(Key);
				else if (!Type || (Step.Expect.Num() >= 8 && !Step.Expect.Contains(Key))) Message = TEXT("Check the observation ID and eight-check limit.");
				else if (*Type == EEDbgObservationType::Boolean && (Value == TEXT("true") || Value == TEXT("false")))
					Step.Expect.Add(Key, FEDbgValue::Boolean(Value == TEXT("true")));
				else if (*Type == EEDbgObservationType::Int32 && LexTryParseString(Integer, *Value) && FString::FromInt(Integer) == Value)
					Step.Expect.Add(Key, FEDbgValue::Integer(Integer));
				else Message = TEXT("Use the registered value type.");
			}
		}

		TWeakObjectPtr<UEDbgSubsystem> Debug;
		TWeakPtr<FEDbgPlaytest> Session;
		TSharedPtr<SEditableTextBox> IdBox, ActionBox, ProbeBox, ExpectedBox, TimeoutBox, ArrivalBox;
		int32 Selected = 0;
		FString Message;
		mutable FText Cached;
		mutable double RefreshAt = 0.0;
	};
}

TSharedRef<SWidget> MakeEDbgScenarioPanel(UEDbgSubsystem* Debug)
{
	return SNew(EDbgScenarioPanel::SScenarioEditor, Debug);
}

#endif
