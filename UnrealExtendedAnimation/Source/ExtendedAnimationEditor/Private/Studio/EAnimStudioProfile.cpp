// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"
#include "Studio/EAnimStudioTools.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SSlider.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"

namespace EAnimStudio
{
	// Preview requests only. No actors are spawned, and no measurements are
	// published to the PIE recording or the runtime scheduler.
	struct FStudioWorkload
	{
		int32 Rate = 60, Instances = 5000, Visible = 60, Shadows = 8, Private = 20;
		int32 Camera() const { return FMath::RoundToInt(Instances * Visible / 100.); }
		int32 ShadowOnly() const { return FMath::Min(Instances - Camera(),FMath::RoundToInt(Instances * Shadows / 100.)); }
		int32 Demand() const { return Camera() + ShadowOnly(); }
		int32 PrivatePoses() const { return FMath::RoundToInt(Demand() * Private / 100.); }

		// The requested workload is the baseline for inspection. A fully
		// cached reference cannot meet a request for any private poses.
		int32 RequestedStrategy() const
		{
			return !Demand() ? INDEX_NONE : PrivatePoses() == Demand() ? 0 : PrivatePoses() == 0 ? 1 : 2;
		}
		bool SupportsLoad(int32 Index) const
		{
			if (Index == 0) return true;
			if (Index == 1) return PrivatePoses() == 0;
			return Index == 2 && PrivatePoses() < Demand();
		}

		static constexpr int32 Frames = 5;
		TWeakObjectPtr<UEAnimQualityProfile> Limits;
		TWeakObjectPtr<UEAnimMotionProgram> Source;
		TUniquePtr<FEAnimPreview> Trial;
		FEAnimPoseCache Caches[2];
		TSharedPtr<Quality::FWorkloadTrace> Trace = MakeShared<Quality::FWorkloadTrace>();
		TWeakPtr<FEAnimCapture> ViewedRecording;
		bool bAutomatic = true, bViewRecording = false;
		TArray<FTransform> Reference, Output;
		TArray<double> Costs[3];
		int32 Frame = 0, Strategy = 0, Pose = 0;
		double StartTime = 0, Elapsed[3]{}, Block[3]{};
		FString Error;
		TArray<FEAnimPreview::FInput> MeasuredInputs;

		bool InputsMatch(const FEAnimPreview& Preview) const
		{
			if (MeasuredInputs.Num() != Preview.Commands.Num()) return false;
			for (int32 Index = 0; Index < MeasuredInputs.Num(); ++Index)
			{
				const auto& A = MeasuredInputs[Index];
				const auto& B = Preview.Commands[Index];
				if (A.At != B.At || A.Name != B.Name || A.Head != B.Head || A.Value != B.Value) return false;
			}
			return true;
		}

		void Reset()
		{
			Trial.Reset();
			MeasuredInputs.Reset();
			for (auto& Cache : Caches) Cache = {};
			Trace = MakeShared<Quality::FWorkloadTrace>();
			bAutomatic = true;
			Reference.Empty();
			Output.Empty();
			Error.Reset();
			for (auto& Series : Costs) Series.Reset();
			Frame = Strategy = Pose = 0;
			StartTime = 0;
			for (int32 Index = 0; Index < 3; ++Index) Elapsed[Index] = Block[Index] = 0;
		}
		bool Fail(const FString& Message)
		{
			Reset();
			bAutomatic = false;
			Error = Message;
			return false;
		}

		void Begin(const FEAnimPreview& Preview)
		{
			Reset();
			if (!Demand()) { Fail(TEXT("Include at least one camera or shadow pose.")); return; }
			if (!Preview.Program || Preview.Pinned.IsSet())
			{
				Fail(TEXT("Open a compiled motion program and unpin PIE to measure local poses."));
				return;
			}
			bAutomatic = false;
			// Every plotted sample spans the same number of poses. End each
			// series cleanly at the frame boundary, including prime loads.
			for (int32 Size = FMath::Min(32,Demand()); Size > 0; --Size)
				if (Demand() % Size == 0) { Trace->GroupSize = Size; break; }
			Trace->GroupsPerFrame = Demand()/Trace->GroupSize;
			Trace->Plan = RequestedStrategy();
			Source = Preview.Program.Get();
			Trial = MakeUnique<FEAnimPreview>();
			MeasuredInputs = Preview.Commands;
			Trial->Commands = MeasuredInputs;
			auto& Player = Trial->Player;
			const auto Bound = Player.Bind(Source.Get());
			if (!Bound.bSuccess) { Fail(Bound.ToString()); return; }
			if (!Player.Start(Source->Entry)) { Fail(TEXT("Cannot start the compiled entry state.")); return; }
			StartTime = Preview.Seconds;
		}

		// Each Slate activation runs at most a bounded slice. Measure only
		// Evaluate calls. Frame-to-frame idle time and verification are excluded.
		bool Slice()
		{
			if (!Trial) return false;
			const double Deadline = FPlatformTime::Seconds() + .0015;
			auto& Player = Trial->Player;
			do
			{
				if (Strategy == 0 && Pose == 0)
				{
					const double To = StartTime + double(Frame) / Rate;
					const double From = Trial->Seconds;
					Trial->Seconds = FMath::Min(To, From + .1);
					Trial->ReplayStep(Player, Trial->Cursor, From, Trial->Seconds);
					if (Trial->Seconds < To) continue;
					if (!Player.Evaluate(Reference) || Reference.IsEmpty()) return Fail(TEXT("Cannot evaluate the reference pose."));
				}
				const bool bShared = Strategy == 1 || (Strategy == 2 && Pose >= PrivatePoses());
				const double BeginTime = FPlatformTime::Seconds();
				const bool bValid = Player.Evaluate(Output,bShared ? &Caches[Strategy - 1] : nullptr);
				const double TimeMs = 1000. * (FPlatformTime::Seconds() - BeginTime);
				Elapsed[Strategy] += TimeMs;
				Block[Strategy] += TimeMs;
				if (!bValid || Output.Num() != Reference.Num()) return Fail(TEXT("A strategy failed to return the full pose."));
				for (int32 Index = 0; Index < Output.Num(); ++Index)
					if (!Output[Index].Equals(Reference[Index],1.e-5))
						return Fail(FString::Printf(TEXT("Divergent joint %d on frame %d."),Index,Frame));
				// Interleave strategies so a long trial samples each under
				// comparable editor load. Each strategy has its own cache.
				if (++Strategy < 3) continue;
				Strategy = 0;
				if (++Pose % Trace->GroupSize == 0)
				{
					for (int32 Index = 0; Index < 3; ++Index)
					{
						Trace->Costs[Index].Add(Block[Index]);
						Block[Index] = 0;
					}
				}
				if (Pose == Demand())
				{
					for (int32 Index = 0; Index < 3; ++Index)
					{
						Costs[Index].Add(Elapsed[Index]);
						Elapsed[Index] = 0;
					}
					Pose = 0;
					for (auto& Cache : Caches) Cache = {};
					if (++Frame == Frames)
					{
						for (auto& Series : Costs) Series.Sort();
						// Only compare candidates that actually honor the requested
						// private work. If none fit, keep inspecting the requested
						// mix and show the CPU deficit without endorsing a plan.
						if (Limits.IsValid())
						{
							const double Cap = FMath::Min(double(Limits->GameThreadMs),1000./Rate);
							for (int32 Index = 0; Index < 3; ++Index)
								if (SupportsLoad(Index) && Costs[Index][Frames/2] <= Cap &&
									Costs[Index][Frames/2] < Costs[Trace->Plan][Frames/2]) Trace->Plan = Index;
						}
						Trial.Reset();
						return false;
					}
				}
			} while (FPlatformTime::Seconds() < Deadline);
			return true;
		}
	};

	class SWorkloadPanel final : public SCompoundWidget
	{
		TWeakPtr<FStudioContext> Owner;
		// The timer wakes an idle editor. Tick is the single execution
		// point, including when the widget lives in a virtual window.
		EActiveTimerReturnType KeepAwake(double,float)
		{
			const auto Doc = Owner.Pin();
			return Doc && (Doc->Screen == "profile" || Doc->Screen == "crowd") && Doc->Workload && Doc->Workload->Trial ?
				EActiveTimerReturnType::Continue : EActiveTimerReturnType::Stop;
		}
	public:
		SLATE_BEGIN_ARGS(SWorkloadPanel) {}
		SLATE_END_ARGS()
		virtual void Tick(const FGeometry& Geometry,double Now,float Delta) override
		{
			SCompoundWidget::Tick(Geometry,Now,Delta);
			const auto Doc = Owner.Pin();
			if (!Doc || (Doc->Screen != "profile" && Doc->Screen != "crowd") || !Doc->Workload || !Doc->Workload->Trial) return;
			auto& Load = *Doc->Workload;
			if (Load.Source.Get() != Doc->Preview->Program.Get() || Doc->Preview->Pinned.IsSet() || !Doc->bValid) Load.Reset();
			if (!Load.Slice()) Doc->Rebuild();
		}
		void Construct(const FArguments&, TSharedRef<FStudioContext> Doc, TSharedRef<SWidget> Content)
		{
			Owner = Doc;
			ChildSlot[Content];
			if (Doc->Workload->Trial)
				RegisterActiveTimer(0.f,FWidgetActiveTimerDelegate::CreateSP(this,&SWorkloadPanel::KeepAwake));
		}
	};
}

namespace EAnimStudio::Quality
{
	constexpr uint32 Light = 0xe2e5e9, Teal = 0x53dec1, Dim = 0xa6afbd, Alert = 0xf78c90;
	using FStack = TSharedRef<SVerticalBox>;

	static void Put(FStack Stack, TSharedRef<SWidget> Widget, FMargin Padding = FMargin(0))
	{
		Stack->AddSlot().AutoHeight().Padding(Padding)[Widget];
	}

	static void Note(FStack Stack, FString Message, uint32 Color = Dim)
	{
		auto Line = Label(Message, 12, Color);
		Line->SetAutoWrapText(true);
		Line->SetLineHeightPercentage(1.165f);
		Put(Stack, Line, FMargin(13, 8, 13, 5));
	}

	static void Row(FStack Stack, std::initializer_list<FString> Cells, uint32 Accent = 0, bool bSelected = false, TFunction<void()> Inspect = {},
		TFunction<FString(int32)> Progress = {})
	{
		constexpr float Candidates[] = {25.3f,18.8f,18.8f,10.7f,26.4f};
		constexpr float Outputs[] = {35.3f,18.8f,19.6f,26.3f};
		auto Content = SNew(SHorizontalBox);
		int32 Index = 0;
		for (const auto& Cell : Cells)
		{
			const bool bLast = Index == int32(Cells.size())-1;
			const uint32 Color = !Accent ? 0xaab4c3 : bSelected && Index == 0 ? Teal : bLast ? Accent : Light;
			auto Value = Label(Cell, Accent ? 12 : 11, Color);
			if (Progress && (Index == 1 || Index == 2))
				Value->SetText(TAttribute<FText>::CreateLambda([Progress,Index](){ return FText::FromString(Progress(Index)); }));
			Content->AddSlot().FillWidth(Cells.size() == 5 ? Candidates[Index] : Outputs[Index]).VAlign(VAlign_Center).Padding(10, 2)
				[Cells.size() == 5 && bLast && Accent ? StudioTools::Badge(Cell, Color) : StaticCastSharedRef<SWidget>(Value)];
			++Index;
		}
		auto Band = Box(Accent ? bSelected ? 0x263d3d : 0x1d2025 : 0x242830, SNew(SBox).HeightOverride(Accent ? 36.88f : 35.f)[Content]);
		if (bSelected) Band = Box(Teal,Band,FMargin(2,0,0,0));
		if (Inspect)
			Band = SNew(SButton).ContentPadding(0).HAlign(HAlign_Fill).ButtonStyle(ButtonStyle(0))
				.ToolTipText(FText::FromString(TEXT("Inspect this evaluation strategy and its pose requirements.")))
				.OnClicked_Lambda([Inspect](){ Inspect(); return FReply::Handled(); })[Band];
		Put(Stack, Box(0x343840,Band,FMargin(0,0,0,1)));
	}

	static void Meter(TSharedRef<SHorizontalBox> Bar, const FString& Caption, TFunction<FString()> Value, const FString& Unit, bool bActive = false)
	{
		static const FSlateRoundedBoxBrush Tile(Ink(0x22262d), 5.f, Ink(0x3f4652), 1.f);
		Bar->AddSlot().FillWidth(1).Padding(6, 0)[SNew(SBox).HeightOverride(85)[SNew(SBorder).BorderImage(&Tile).Padding(13)
			[SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Label(Caption, 12, Dim)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[SNew(STextBlock).Font(Font(23,true)).ColorAndOpacity(Ink(bActive ? Teal : Light))
						.Text_Lambda([Value](){ return FText::FromString(Value()); })]
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Bottom).Padding(6,0,0,4)[Label(Unit, 12, Dim)]]]]];
	}

	static void Control(FStack Stack, const FString& Title, TSharedRef<SWidget> Body, bool bLast = false)
	{
		auto Row = SNew(SBox).HeightOverride(bLast ? 33 : 32)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(.43f).VAlign(VAlign_Center)[Label(Title,12,0xb7bfca)]
			+ SHorizontalBox::Slot().FillWidth(.57f).VAlign(VAlign_Center)[Body]];
		Put(Stack, Row, FMargin(13,0));
		if (!bLast) Put(Stack,Box(0x26292e,SNew(SBox).HeightOverride(1)),FMargin(13,0));
	}

	template<typename T>
	static void EditValue(FStack Stack, TSharedRef<FStudioContext> Context, FString Name, T UEAnimQualityProfile::*Member, FName Key, bool bLast = false)
	{
		const TWeakObjectPtr<UEAnimQualityProfile> Target = Context->Quality;
		Control(Stack, Name, SNew(SBox).HeightOverride(bLast ? 27 : 26)
				[SNew(SNumericEntryBox<T>).MinValue(T(0)).Font(Font(12)).EditableTextBoxStyle(StudioTools::EntryStyle()).MinFractionalDigits(0)
					.Value_Lambda([Target, Member]() { return Target.IsValid() ? TOptional<T>(Target.Get()->*Member) : TOptional<T>(); })
					.OnValueCommitted_Lambda([Context, Target, Member, Key](T Value, ETextCommit::Type)
					{
						auto* Asset = Target.Get();
						// Typed text bypasses the box's own minimum.
						if (FMath::IsFinite(double(Value))) Value = FMath::Max(T(0),Value);
						if (!Asset || Context->Quality != Asset || Asset->*Member == Value || !FMath::IsFinite(double(Value))) return;
						auto* Property = Asset->GetClass()->FindPropertyByName(Key);
						if (!Property) return;
						const FScopedTransaction Change(NSLOCTEXT("EAnimStudio", "EditLimits", "Edit animation quality profile"));
						Asset->Modify();
						Asset->PreEditChange(Property);
						Asset->*Member = Value;
						FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
						Asset->PostEditChangeProperty(Event);
						Context->Refresh();
					})], bLast);
	}

	void BudgetFields(FStack DetailsStack, TSharedRef<FStudioContext> C)
	{
		EditValue(DetailsStack, C, TEXT("CPU · ms"), &UEAnimQualityProfile::GameThreadMs, "GameThreadMs");
		EditValue(DetailsStack, C, TEXT("Render · ms"), &UEAnimQualityProfile::RenderThreadMs, "RenderThreadMs");
		EditValue(DetailsStack, C, TEXT("GPU · ms"), &UEAnimQualityProfile::GpuMs, "GpuMs");
		EditValue(DetailsStack, C, TEXT("Upload · MiB"), &UEAnimQualityProfile::UploadMiB, "UploadMiB");
		EditValue(DetailsStack, C, TEXT("Pages · MiB"), &UEAnimQualityProfile::ResidentMiB, "ResidentMiB");
	}

	static void Binding(FStack Stack, TSharedRef<FStudioContext> Context)
	{
		auto* Program = Context->Program;
		if (!Program)
		{
			Put(Stack, Button(TEXT("Choose a profile"), [Context]() { Context->Pick(); }), FMargin(12,6));
			return;
		}
		Note(Stack, TEXT("Profile bound to ") + Program->GetName());
		const TWeakObjectPtr<UEAnimMotionProgram> Target = Program;
		Put(Stack, SNew(SObjectPropertyEntryBox)
			.AllowedClass(UEAnimQualityProfile::StaticClass())
			.ObjectPath_Lambda([Target]() { return Target.IsValid() ? GetPathNameSafe(Target->Quality.Get()) : FString(); })
			.OnObjectChanged_Lambda([Target, Context](const FAssetData& Data)
			{
				auto* Asset = Target.Get();
				auto* Chosen = Cast<UEAnimQualityProfile>(Data.GetAsset());
				if (!Asset || Asset != Context->Program || Asset->Quality == Chosen) return;
				const FScopedTransaction Change(NSLOCTEXT("EAnimStudio", "SetQuality", "Assign animation quality profile"));
				auto* Property = Asset->GetClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UEAnimMotionProgram,Quality));
				if (!Property) return;
				Asset->Modify();
				Asset->PreEditChange(Property);
				Asset->Quality = Chosen;
				FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
				Asset->PostEditChangeProperty(Event);
				Context->Refresh();
			}), FMargin(12, 4));
	}

	static FString Number(double Value) { return FString::SanitizeFloat(Value, 0); }

	// The highlighted row describes the strategy being inspected. Budget
	// verdicts remain pending until the editor has replayed an actual capture.
	static void PendingStrategies(FStack Stack, int32 Focus)
	{
		const TCHAR* Names[] = { TEXT("Direct"), TEXT("Exact shared"), TEXT("Hybrid") };
		const TCHAR* Notes[] = {
			TEXT("Direct evaluates every requested pose independently."),
			TEXT("Exact shared reuses matching poses across the entire load."),
			TEXT("Hybrid bypasses sharing for private poses.")
		};
		Stack->ClearChildren();
		TWeakPtr<SVerticalBox> Target = Stack;
		for (int32 Index = 0; Index < int32(UE_ARRAY_COUNT(Names)); ++Index)
		{
			Row(Stack,{Names[Index],TEXT("—"),TEXT("—"),TEXT("—"),TEXT("Pending")},Dim,Index == Focus,[Target,Index]()
			{
				if (auto Panel = Target.Pin()) PendingStrategies(Panel.ToSharedRef(),Index);
			});
		}
		auto Help = Label(FString(Notes[Focus]) + TEXT(" Run the CPU test to compare the three strategies on identical input."),12,Dim);
		Help->SetAutoWrapText(true);
		Put(Stack,Help,FMargin(14,22,14,19));
	}


	using FSetting = int32 FStudioWorkload::*;
	static void Choice(FStack Stack, TSharedRef<FStudioContext> Doc, const FString& Title, FSetting Member, TArray<int32> Values)
	{
		auto Load = Doc->Workload;
		Control(Stack,Title,SNew(SBox).HeightOverride(28)
			[SNew(SComboButton).ButtonStyle(StudioTools::ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Light))
				.OnGetMenuContent_Lambda([Doc,Load,Member,Values]()
				{
					FMenuBuilder Menu(true,nullptr);
					for (int32 Value : Values)
					{
						Menu.AddMenuEntry(FText::AsNumber(Value),FText(),FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([Doc,Load,Member,Value]()
						{
							if (Load.Get()->*Member == Value) return;
							Load->Reset();
							Load.Get()->*Member = Value;
							Doc->Rebuild();
						})));
					}
					return Menu.MakeWidget();
				})
				.ButtonContent()[Label(FString::FromInt(Load.Get()->*Member))]]);
	}

	static void Percent(FStack Stack, TSharedRef<FStudioContext> Doc, const FString& Title, FSetting Member)
	{
		auto Load = Doc->Workload;
		Control(Stack,Title,SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
			[IntegerSlider(Load.Get()->*Member,0,100,[Load,Member](int32 Next)
			{
				if (Load.Get()->*Member!=Next)
				{
					Load->Reset();
					Load.Get()->*Member=Next;
				}
			},[Doc]{ Doc->Rebuild(); })]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[SNew(SBox).WidthOverride(36).HAlign(HAlign_Right)
				[SNew(STextBlock).Font(Font(11)).ColorAndOpacity(Ink(Teal))
					.Text_Lambda([Load,Member](){ return FText::FromString(FString::FromInt(Load.Get()->*Member) + TEXT("%")); })]]);
	}

	static FString Count(int32 Value)
	{
		return Value < 1000 ? FString::FromInt(Value) : FString::Printf(TEXT("%d,%03d"),Value / 1000,Value % 1000);
	}

	static void Benchmark(FStack Body, TSharedRef<FStudioContext> Doc)
	{
		auto Load = Doc->Workload;
		const bool bDone = Load->Frame == FStudioWorkload::Frames;
		const double Cap = FMath::Min(double(Doc->Quality->GameThreadMs),1000. / Load->Rate);
		Row(Body,{TEXT("Strategy"),bDone ? TEXT("CPU · median") : TEXT("CPU · elapsed"),bDone ? TEXT("CPU budget") : TEXT("Timed poses"),TEXT("Bypass"),TEXT("Decision")});
		const TCHAR* Names[] = { TEXT("Direct"), TEXT("Exact shared"), TEXT("Hybrid") };
		const int32 Middle = FStudioWorkload::Frames / 2;
		const int32 Focus = Load->Trace->Focus();
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const int32 Bypass = Index == 0 ? Load->Demand() : Index == 1 ? 0 : Load->PrivatePoses();
			const FString Time = bDone ? FString::Printf(TEXT("%.3f ms"),Load->Costs[Index][Middle]) : TEXT("—");
			const bool bOver = bDone && Load->Costs[Index][Middle] > Cap;
			const FString Usage = bDone && Cap > 0. ? FString::Printf(TEXT("%.1f%%"),100.*Load->Costs[Index][Middle]/Cap) : TEXT("—");
			TFunction<FString(int32)> Progress;
			if (!bDone)
			{
				Progress = [Load,Index](int32 Column) -> FString
				{
					const int32 Poses = Load->Frame*Load->Demand() + Load->Pose + (Load->Strategy > Index ? 1 : 0);
					if (Column == 2) return Count(Poses);
					if (!Poses) return TEXT("—");
					double Measured = Load->Elapsed[Index];
					for (double Cost : Load->Costs[Index]) Measured += Cost;
					return FString::Printf(TEXT("%.3f ms"),Measured);
				};
			}
			const bool bEligible = Load->SupportsLoad(Index);
			const bool bSelected = bEligible && bDone && !bOver && Load->Trace->Plan == Index;
			Row(Body,{Names[Index],Time,Usage,Count(Bypass),
				!bEligible ? TEXT("Reference only") : !bDone ? TEXT("Measuring") : bOver ? TEXT("Over budget") :
					bSelected ? TEXT("Selected") : TEXT("Higher CPU")},
				!bDone || !bEligible ? Dim : bOver ? Alert : bSelected ? Teal : Dim, Focus == Index,
				[Doc,Index]() { InspectStrategy(Doc,Index); },MoveTemp(Progress));
		}
		if (Load->Trial)
		{
			Put(Body,SNew(STextBlock).Font(Font()).ColorAndOpacity(Ink(Dim)).Text_Lambda([Load]()
			{
				const int32 Total = Load->Demand() * 3 * FStudioWorkload::Frames;
				const int32 Done = (Load->Frame * Load->Demand() + Load->Pose) * 3 + Load->Strategy;
				return FText::FromString(TEXT("Measuring CPU poses  ·  ") + Count(Done) + TEXT(" / ") + Count(Total));
			}),FMargin(14,22,14,19));
		}
		else
		{
			const int32 Private = Load->PrivatePoses();
			const FString Explanation = !Load->SupportsLoad(Focus) ? TEXT("Reference only. This path does not honor the private pose count.") :
				FString::Printf(TEXT("%s · %d private poses required. All poses matched."),Names[Focus],Private);
			auto Help = Label(Explanation + FString::Printf(TEXT(" CPU limit %.2f ms at %d Hz. GPU and actor overhead excluded."),Cap,Load->Rate),12,Dim);
			Help->SetAutoWrapText(true);
			Put(Body,Help,FMargin(14,22,14,19));
		}
	}

	static void Compare(FStack Body, TSharedRef<FStudioContext> Context)
	{
		const auto* Limits = Context->Quality;
		const auto Capture = Context->Capture;
		Put(Body, Label(TEXT("Candidate comparison"), 12, Light, true), FMargin(12, 2, 0, 8));
		const bool bLocal = !Context->Workload->bViewRecording && (Context->Workload->Trial || Context->Workload->Frame > 0);
		if (bLocal) Benchmark(Body,Context);
		else Row(Body, {TEXT("Strategy"),Capture && Capture->bCompared ? TEXT("CPU · p95") : TEXT("CPU · ms"),TEXT("GPU · ms"),TEXT("Samples"),TEXT("Decision")});
		if (!bLocal && Capture && Capture->bCompared && Capture->Samples.Num())
		{
			TArray<double> Direct, Shared, Adaptive;
			for (const auto& Sample : Capture->Samples)
			{
				Direct.Add(Sample.DirectMs);
				Shared.Add(Sample.SharedMs);
				Adaptive.Add(Sample.AdaptiveMs);
			}
			Direct.Sort();
			Shared.Sort();
			Adaptive.Sort();
			const int32 Percentile = FMath::CeilToInt(.95 * Direct.Num()) - 1;
			auto Candidate = [Body, Limits, Capture, Percentile](FString Name, const TArray<double>& Costs, bool bLower)
			{
				const bool bAffordable = Costs[Percentile] <= Limits->GameThreadMs;
				const bool bEqual = Capture->FirstMismatch == INDEX_NONE;
				Row(Body, {Name, FString::Printf(TEXT("%.4f ms"), Costs[Percentile]), TEXT("—"), FString::FromInt(Costs.Num()),
					!bEqual ? TEXT("Divergence") : bAffordable ? TEXT("Within") : TEXT("Over budget")},
					bAffordable && bEqual ? Teal : Alert, bLower && bAffordable && bEqual);
			};
			Candidate(TEXT("Direct"), Direct, Direct[Percentile] < Shared[Percentile]);
			Candidate(TEXT("Exact shared"), Shared, Shared[Percentile] < Direct[Percentile]);
			Candidate(TEXT("Adaptive · 1 pose"),Adaptive,false);
			Note(Body, TEXT("Direct and shared measure two synchronized copies. Adaptive measures one pose. GPU timing needs a separate profiler."));
		}
		else if (!bLocal)
		{
			auto Pending = SNew(SVerticalBox);
			PendingStrategies(Pending,Context->Workload->RequestedStrategy() == INDEX_NONE ? 0 : Context->Workload->RequestedStrategy());
			Put(Body,Pending);
		}
		Put(Body, Label(TEXT("Approved outputs"), 12, Light, true), FMargin(12, 18.91f, 0, 8));
		Row(Body, {TEXT("Output"), TEXT("Metric"), TEXT("Limit"), TEXT("Recorded peak")});
		double Age = -1, Contact = -1;
		if (Capture) for (const auto& Sample : Capture->Samples)
		{
			Age = FMath::Max(Age, Sample.PoseAgeMs);
			for (const auto& Pair : Sample.Contacts) Contact = FMath::Max(Contact, Pair.Value);
		}
		auto Reading = [](double Value, const FString& Unit) -> FString
		{
			return Value >= 0 ? Number(Value) + Unit : TEXT("—");
		};
		Row(Body, {TEXT("Surface"), TEXT("Pose age"), Number(Limits->MaxAgeMs) + TEXT(" ms"), Reading(Age,TEXT(" ms"))},
			Age < 0 ? Dim : Age <= Limits->MaxAgeMs ? Teal : Alert);
		Row(Body, {TEXT("Contact"), TEXT("Distance / angle"), Number(Limits->ContactCm) + TEXT(" cm / ") + Number(Limits->ContactDegrees) + TEXT("°"),
			Reading(Contact,TEXT(" cm")) + TEXT(" / —")}, Contact < 0 ? Dim : Contact <= Limits->ContactCm ? Teal : Alert);
		Row(Body, {TEXT("Raster"),TEXT("Silhouette / velocity"),
			Number(Limits->SilhouettePx) + TEXT(" px / ") + Number(Limits->VelocityPx) + TEXT(" px"), TEXT("— / —")}, Dim);
		if (Capture && Capture->Snapshot)
			Note(Body, TEXT("Captured source  ·  ") + Capture->Snapshot->Source + (Age >= 0 ? TEXT("\nPose age measures the CPU step to the next observed packet.") : TEXT("")));
	}
	static void PrepareWorkload(TSharedRef<FStudioContext> C)
	{
		const auto* Limits = C->Quality;
		if (!C->Workload || C->Workload->Limits.Get() != Limits)
		{
			C->Workload = MakeShared<FStudioWorkload>();
			C->Workload->Limits = C->Quality;
		}
		const auto Load = C->Workload;
		if (Load->Source.Get() != C->Preview->Program.Get() || Load->Source.IsStale() ||
			((Load->Trial || Load->Frame > 0) && (!Load->InputsMatch(*C->Preview) || C->Preview->Pinned.IsSet() || !C->bValid)))
		{
			Load->Reset();
			Load->Source = C->Preview->Program.Get();
		}
		if (!C->Capture || !C->Capture->bCompared)
		{
			Load->ViewedRecording.Reset();
			Load->bViewRecording = false;
		}
		else if (Load->ViewedRecording.Pin() != C->Capture)
		{
			Load->ViewedRecording = C->Capture;
			Load->bViewRecording = true;
		}
		if (Load->bAutomatic && C->bValid && C->Program && C->Preview->Program && !C->Preview->Pinned.IsSet() &&
			Limits && Limits->Validate().bSuccess && Load->Demand() > 0 && (C->Screen == "crowd" || !Load->bViewRecording))
		{
			// Start exactly once for this compiled source and workload. The
			// panel continues in short slices while either profiler is open.
			Load->Begin(*C->Preview);
			Load->Slice();
		}
	}

	void InspectStrategy(TSharedRef<FStudioContext> C, int32 Strategy)
	{
		if (!C->Workload || Strategy < 0 || Strategy > 2) return;
		auto& Trace = *C->Workload->Trace;
		Trace.Inspected = Trace.Inspected == Strategy ? INDEX_NONE : Strategy;
		C->Rebuild();
	}

	TSharedPtr<const FWorkloadTrace> WorkloadTrace(TSharedRef<FStudioContext> C)
	{
		if (!C->Workload || (!C->Workload->Trial && !C->Workload->Frame)) return {};
		return C->Workload->Trace;
	}

	TSharedRef<SWidget> LoadActions(TSharedRef<FStudioContext> C)
	{
		auto Actions = SNew(SHorizontalBox);
		const auto Load = C->Workload;
		const auto Result = C->Quality->Validate();
		const bool bProgram = C->bValid && C->Program && C->Preview->Program.IsValid();
		auto Run = StudioTools::ToolAction(Load->Trial ? TEXT("Cancel test") : C->Screen == "crowd" ? TEXT("Compare preview") : TEXT("Run CPU test"),
			Load->Trial ? FName("close") : FName("play"), [Context=C,Load]()
			{
				if (Load->Trial)
				{
					Load->Reset();
					Load->bAutomatic = false;
					Load->bViewRecording = Context->Capture && Context->Capture->bCompared;
				}
				else
				{
					Load->bViewRecording = false;
					Load->Begin(*Context->Preview);
				}
				Context->Rebuild();
			},false);
		Run->SetEnabled(Load->Trial || (Result.bSuccess && bProgram && !C->Preview->Pinned.IsSet() && Load->Demand() > 0));
		Run->SetToolTipText(FText::FromString(TEXT("Evaluate five frames of the compiled preview from the current playhead. Compares uncached, shared and mixed CPU pose evaluation. No actors are spawned.")));
		if (C->Screen == "profile" && C->Capture && C->Capture->bCompared && (Load->Trial || Load->Frame > 0))
		{
			Actions->AddSlot().AutoWidth().Padding(0,0,6,0)[StudioTools::ToolAction(Load->bViewRecording ? TEXT("View workload") : TEXT("View recording"),
				"replay",[Context=C,Load](){ Load->bViewRecording = !Load->bViewRecording; Context->Rebuild(); },true)];
		}
		Actions->AddSlot().AutoWidth().Padding(0,0,6,0)[Run];
		Actions->AddSlot().AutoWidth()[StudioTools::ToolAction(TEXT("Reset load"),"replay",[Context=C]()
		{
			Context->Workload.Reset();
			Context->Rebuild();
		},true)];
		return Actions;
	}

	static void LoadMeters(FStack BodyStack, TSharedRef<FStudioContext> C)
	{
		const auto Load = C->Workload;
		auto Meters = SNew(SHorizontalBox);
		Meter(Meters,TEXT("Camera"),[Load](){ return Count(Load->Camera()); },TEXT("poses"));
		Meter(Meters,TEXT("Shadow only"),[Load](){ return Count(Load->ShadowOnly()); },TEXT("poses"));
		Meter(Meters,TEXT("Pose demand"),[Load](){ return Count(Load->Demand()); },TEXT("total"),true);
		Meter(Meters,TEXT("Frame budget"),[Load](){ return FString::Printf(TEXT("%.2f"),1000. / Load->Rate); },TEXT("ms"));
		Put(BodyStack,Meters,FMargin(8,14));
	}

	static void ResourceLimits(FStack DetailsStack, TSharedRef<FStudioContext> C)
	{
		auto Resources = StudioTools::Section(C,DetailsStack,TEXT("Resource limits"));
		Choice(Resources,C,TEXT("Frame rate"),&FStudioWorkload::Rate,{30,60,120});
		EditValue(Resources,C,TEXT("CPU · ms"),&UEAnimQualityProfile::GameThreadMs,"GameThreadMs");
		EditValue(Resources,C,TEXT("GPU · ms"),&UEAnimQualityProfile::GpuMs,"GpuMs");
		EditValue(Resources,C,TEXT("Pages · MiB"),&UEAnimQualityProfile::ResidentMiB,"ResidentMiB",true);
	}

	static void PopulationFields(FStack DetailsStack, TSharedRef<FStudioContext> C)
	{
		auto Population = StudioTools::Section(C,DetailsStack,TEXT("Population"));
		Choice(Population,C,TEXT("Instances"),&FStudioWorkload::Instances,{2,8,16,32,64,128,256,512,1000,5000,10000});
		Percent(Population,C,TEXT("In view"),&FStudioWorkload::Visible);
		Percent(Population,C,TEXT("Shadow only"),&FStudioWorkload::Shadows);
		Percent(Population,C,TEXT("Private pose"),&FStudioWorkload::Private);
		Note(Population,TEXT("Shadow-only poses use off-camera slots. Private poses bypass the cache in Hybrid."));
	}

	static void WorkloadBanner(FStack BodyStack,TSharedRef<FStudioContext> C,const FString& Description,bool bRecorded)
	{
		const auto& Load = *C->Workload;
		const int32 Plan = Load.Trace->Plan;
		const bool bValid = C->Quality->Validate().bSuccess;
		const bool bOver = !bRecorded && Load.Frame == Load.Frames && Plan != INDEX_NONE &&
			Load.Costs[Plan][Load.Frames/2] > FMath::Min(double(C->Quality->GameThreadMs),1000./Load.Rate);
		const TCHAR* Status = !bValid ? TEXT("Invalid") : bRecorded ? TEXT("Recording") : bOver ? TEXT("Over budget") :
			Load.Trial ? TEXT("Measuring") : Plan == 0 ? TEXT("Direct") : Plan == 1 ? TEXT("Exact shared") :
			Plan == 2 ? TEXT("Hybrid") : TEXT("Valid");
		const uint32 Color = bOver || !bValid ? Alert : Teal;
		Put(BodyStack, Box(0x353940, Box(0x1d2025, SNew(SBox).HeightOverride(39).VAlign(VAlign_Center)[SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Icon("info")]
			+ SHorizontalBox::Slot().FillWidth(1)[Label(Description,12,Dim)]
			+ SHorizontalBox::Slot().AutoWidth()[StudioTools::Badge(Status,Color)]],
			FMargin(12,0)), FMargin(0,0,0,1)));
	}

	void CrowdLoad(TSharedRef<FStudioContext> C,FStack Body,FStack Details)
	{
		PrepareWorkload(C);
		const auto Load = C->Workload;
		WorkloadBanner(Body,C,TEXT("Local CPU workload  ·  synchronized pose evaluation"),false);
		if (!Load->Error.IsEmpty()) Note(Body,Load->Error,Alert);
		LoadMeters(Body,C);
		StudioTools::Header(Details,"crowd",TEXT("Crowd sweep"),FString::Printf(TEXT("Budget preview · %d Hz"),Load->Rate));
		PopulationFields(Details,C);
		ResourceLimits(Details,C);
		StudioTools::Jump(C,Details,"profile",TEXT("Quality profile"));
		StudioTools::Jump(C,Details,"replay",TEXT("Replay & compare"));
	}

	void CrowdCandidates(TSharedRef<FStudioContext> C,FStack Body)
	{
		Put(Body,Label(TEXT("Candidate comparison"),12,Light,true),FMargin(12,16.55f,0,8));
		if (C->Workload->Trial || C->Workload->Frame > 0) Benchmark(Body,C);
		else
		{
			Row(Body,{TEXT("Strategy"),TEXT("CPU · ms"),TEXT("GPU · ms"),TEXT("Samples"),TEXT("Decision")});
			auto Pending = SNew(SVerticalBox);
			PendingStrategies(Pending,C->Workload->RequestedStrategy() == INDEX_NONE ? 0 : C->Workload->RequestedStrategy());
			Put(Body,Pending);
		}
	}

	TSharedRef<SWidget> WithWorkload(TSharedRef<FStudioContext> C,TSharedRef<SWidget> Content)
	{
		return SNew(SWorkloadPanel,C,Content);
	}
}

TSharedRef<SWidget> SEAnimStudio::Profile()
{
	using namespace EAnimStudio;
	using namespace EAnimStudio::Quality;
	auto BodyStack = SNew(SVerticalBox);
	auto DetailsStack = SNew(SVerticalBox);
	const auto* Limits = C->Quality;
	PrepareWorkload(C);
	const auto Load = C->Workload;
	TSharedPtr<SWidget> Actions;
	if (Limits)
	{
		const auto Result = Limits->Validate();
		const bool bProgram = C->bValid && C->Program && C->Preview->Program.IsValid();
		Actions = LoadActions(C);

		const FString Description = Load->bViewRecording ? TEXT("Recorded comparison  ·  CPU timing per sample") :
			!bProgram ? TEXT("Open a motion program with this profile to measure CPU poses.") :
			C->Preview->Pinned.IsSet() ? TEXT("Unpin the PIE instance in Replay & compare to measure a local workload.") :
			!Load->Demand() ? TEXT("Increase the in-view or shadow-only population to request poses.") :
			TEXT("Local workload  ·  synchronized CPU pose evaluation");
		WorkloadBanner(BodyStack,C,Description,Load->bViewRecording);
		if (!Result.bSuccess) Note(BodyStack, Result.ToString(), Alert);
		if (!Load->Error.IsEmpty()) Note(BodyStack,Load->Error,Alert);
		LoadMeters(BodyStack,C);
		Compare(BodyStack,C);
		StudioTools::Header(DetailsStack,"profile",Limits->GetName(),FString::Printf(TEXT("Budget preview · %d Hz"),Load->Rate));
		ResourceLimits(DetailsStack,C);
		auto Tolerances = StudioTools::Section(C, DetailsStack, TEXT("Quality contract"));
		EditValue(Tolerances, C, TEXT("Grip · cm"), &UEAnimQualityProfile::ContactCm, "ContactCm");
		EditValue(Tolerances, C, TEXT("Pose age · ms"), &UEAnimQualityProfile::MaxAgeMs, "MaxAgeMs");
		Note(Tolerances,TEXT("Keep output requirements fixed when comparing plans. Record a new play after editing a profile."));
		PopulationFields(DetailsStack,C);
	}
	else
	{
		StudioTools::Header(DetailsStack,"profile",TEXT("Quality profile"),TEXT("No profile bound"));
		Note(BodyStack,TEXT("Select a Quality Profile or assign one to the active motion program to edit resource limits and tolerances."));
	}
	StudioTools::Jump(C,DetailsStack,"crowd",TEXT("Crowd profiler"));
	StudioTools::Jump(C,DetailsStack,"replay",TEXT("Replay & compare"));
	if (Limits)
	{
		C->InspectorSections.FindOrAdd("profile.Advanced limits",false);
		auto Advanced = StudioTools::Section(C,DetailsStack,TEXT("Advanced limits"));
		EditValue(Advanced,C,TEXT("Render · ms"),&UEAnimQualityProfile::RenderThreadMs,"RenderThreadMs");
		EditValue(Advanced,C,TEXT("Upload · MiB"),&UEAnimQualityProfile::UploadMiB,"UploadMiB");
		EditValue(Advanced,C,TEXT("Grip · °"),&UEAnimQualityProfile::ContactDegrees,"ContactDegrees");
		EditValue(Advanced,C,TEXT("Silhouette · px"),&UEAnimQualityProfile::SilhouettePx,"SilhouettePx");
		EditValue(Advanced,C,TEXT("Velocity · px"),&UEAnimQualityProfile::VelocityPx,"VelocityPx");
		Put(Advanced,StudioTools::ToolAction(TEXT("Validate"),"check",[Context=C]() { Context->Refresh(); },true),FMargin(12,4));
	}
	Binding(StudioTools::Section(C,DetailsStack,TEXT("Binding")),C);
	auto ResultPanel = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1)
		[Box(0x1d2025, SNew(SVerticalBox).Tag("EAnimStudio.Workspace")
			+ SVerticalBox::Slot().AutoHeight()[PanelTitle("profile",TEXT("Quality profile"),Actions)]
			+ SVerticalBox::Slot().FillHeight(1)[ScrollPanel(BodyStack,C,TEXT("tool"))])]
		+ SHorizontalBox::Slot().AutoWidth().Padding(3,0,0,0)
		[SNew(SBox).Tag("EAnimStudio.Details").WidthOverride(C->DetailsWidth)[Box(0x1e2126, SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[StudioTools::DetailsTitle(C)]
			+ SVerticalBox::Slot().FillHeight(1)[ScrollPanel(DetailsStack,C,TEXT("toolDetails"))])]];
	return WithWorkload(C,ResultPanel);
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioWorkloadTest,"UnrealExtendedAnimation.Editor.StudioWorkload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioWorkloadTest::RunTest(const FString& Parameters)
{
	EAnimStudio::FStudioWorkload Load;
	TestEqual(TEXT("Initial camera demand"),Load.Camera(),3000);
	TestEqual(TEXT("Initial shadow demand"),Load.ShadowOnly(),400);
	TestEqual(TEXT("Initial private demand"),Load.PrivatePoses(),680);
	TestEqual(TEXT("Mixed demand requests a mixed cache path"),Load.RequestedStrategy(),2);
	TestFalse(TEXT("An entirely shared path cannot honor private poses"),Load.SupportsLoad(1));
	Load.Private = 0;
	TestEqual(TEXT("No private poses requests sharing"),Load.RequestedStrategy(),1);
	TestTrue(TEXT("Sharing is eligible without private work"),Load.SupportsLoad(1));
	Load.Shadows = 95;
	TestEqual(TEXT("No camera pose is counted twice"),Load.Demand(),Load.Instances);
	Load.Private = 100;
	TestEqual(TEXT("Private-only workload bypasses sharing"),Load.PrivatePoses(),Load.Demand());
	TestEqual(TEXT("Private-only workload requests direct evaluation"),Load.RequestedStrategy(),0);
	TestFalse(TEXT("A private-only workload has no shareable poses"),Load.SupportsLoad(2));

	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>());
	TStrongObjectPtr<UEAnimPart> Part(NewObject<UEAnimPart>());
	FString Error;
	if (!EAnimEditor::FillExample(*Program,*NewObject<UEAnimRigBinding>(),*NewObject<UEAnimMotionBank>(),*Part,true,Error))
	{
		AddError(Error);
		return false;
	}
	Program->Inputs.AddDefaulted_GetRef().Id = "Speed";
	FEAnimPreview Preview;
	if (!TestTrue(TEXT("Compile program for local measurement"),Preview.Compile(Program.Get(),NAME_None))) return false;
	Preview.Scrub(.375);
	const double Clock = Preview.Player.Time();
	const auto Pose = Preview.Pose;
	Load.Rate = 120;
	Load.Instances = 200;
	Load.Visible = Load.Shadows = 0;
	Load.Begin(Preview);
	TestFalse(TEXT("Reject empty workloads"),Load.Trial.IsValid());
	Load.Visible = 75;
	Load.Shadows = 15;
	Load.Private = 50;
	Load.Begin(Preview);
	if (!TestTrue(TEXT("Begin a real CPU trial"),Load.Trial.IsValid())) return false;
	for (int32 Iteration = 0; Iteration < 500 && Load.Slice(); ++Iteration) {}
	if (!TestEqual(TEXT("Every evaluated pose matched"),Load.Frame,Load.Frames))
	{
		if (!Load.Error.IsEmpty()) AddError(Load.Error);
		return false;
	}
	for (int32 Strategy = 0; Strategy < 3; ++Strategy)
	{
		const auto& Costs = Load.Costs[Strategy];
		const auto& Series = Load.Trace->Costs[Strategy];
		TestEqual(TEXT("Chart includes a complete frame of batches"),Load.Trace->Window()*Load.Trace->GroupSize,Load.Demand());
		TestEqual(TEXT("All strategies cover five frames"),Costs.Num(),Load.Frames);
		TestEqual(TEXT("Every requested pose is plotted once"),Series.Num()*Load.Trace->GroupSize,Load.Demand()*Load.Frames);
		double FrameMs = 0, BatchMs = 0;
		for (double Cost : Costs)
		{
			TestTrue(TEXT("Finite CPU sample"),FMath::IsFinite(Cost) && Cost >= 0);
			FrameMs += Cost;
		}
		for (double Cost : Series) BatchMs += Cost;
		TestTrue(TEXT("Plotted batches reconcile to total measured CPU"),FMath::IsNearlyEqual(FrameMs,BatchMs,1.e-6));
	}
	TestEqual(TEXT("Hybrid inspection plots private and shared work"),Load.Trace->Peer(),2);
	Load.Trace->Inspected = 1;
	TestEqual(TEXT("Inspection follows the selected reference"),Load.Trace->Peer(),1);
	TestEqual(TEXT("Inspecting the shared reference does not replace the mixed plan"),Load.Trace->Plan,2);
	TestEqual(TEXT("Unchanged authoring clock"),Preview.Player.Time(),Clock);
	if (!TestEqual(TEXT("Unchanged pose extent"),Preview.Pose.Num(),Pose.Num())) return false;
	for (int32 Joint = 0; Joint < Pose.Num(); ++Joint)
		TestTrue(TEXT("Unchanged preview pose"),Pose[Joint].Equals(Preview.Pose[Joint],1.e-7));
	TestTrue(TEXT("Measured inputs still match"),Load.InputsMatch(Preview));
	Preview.Issue("Speed",.5f);
	TestFalse(TEXT("Edited preview inputs invalidate old measurements"),Load.InputsMatch(Preview));
	Load.Begin(Preview);
	Load.Reset();
	TestFalse(TEXT("Canceled workload cannot continue"),Load.Slice());
	TestTrue(TEXT("Canceled workload discards measurements"),Load.Costs[0].IsEmpty() && Load.Trace->Costs[0].IsEmpty());
	return true;
}
#endif
