// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/EAnimStudioTools.h"
#include "Studio/EAnimStudioContext.h"
#include "Studio/EAnimStudioEdit.h"
#include "Studio/EAnimStudioMotion.h"
#include "Studio/EAnimStudioNative.h"
#include "EAnimToolkit.h"
#include "EAnimScheduler.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/Layout/SBorder.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Misc/FileHelper.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Engine/World.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "RenderTimer.h"
#include "Engine/Engine.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/ScopedSlowTask.h"
#include "Motion/EAnimPages.h"
#include "Rendering/DrawElements.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "ISettingsModule.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Input/SComboButton.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SCompoundWidget.h"
#include "Styling/AppStyle.h"
#include "UObject/UObjectIterator.h"

namespace EAnimEditor { bool IsPreviewScene(); }

namespace EAnimStudio
{
	// FEAnimScene observers are global. Keep diagnostic replicas in one
	// Studio window out of every other window's PIE capture.
	static thread_local bool bStudioWireDiagnostic = false;

	struct FStudioToolState
	{
		struct FCheck
		{
			FAssetData Data;
			FString Reason;
			bool bPassed;
			TWeakObjectPtr<UObject> Object;
			FString Group, Rule, Condition;
			FName Route, List, Record;
		};
		TArray<FCheck> Checks;
		FString Scan;
		int32 CheckPage = 0, Errors = 0;
		bool bErrorsOnly = false;
		struct FLimits
		{
			int32 Queue, Instances, Trace;
			EEAnimStudioTarget Target;
			EEAnimStudioIntegration Integration;
			TSoftObjectPtr<UEAnimQualityProfile> Profile;
			bool bDiagnostics;
		};
		TOptional<FLimits> UnsavedLimits;
		int32 LastTraceCapacity = 0;

		struct FMeasure
		{
			int32 Count = 0;
			double Direct = 0, Shared = 0;
			bool bMatch = false, bPreview = false;
			double Playhead = 0;
			TWeakObjectPtr<UEAnimMotionProgram> Program;
			bool bShared = false, bFeasible = false;
			FString Decision;
		} Batch;
		TArray<double> History, GPUHistory;
		double EditorGame = -1, EditorRender = -1, EditorGPU = -1;
		uint64 LastEditorFrame = 0;
		int32 SampleLimit = 240, SampleStride = 1, PoseCount = 8;
		void ClearHistory()
		{
			History.Reset();
			GPUHistory.Reset();
			EditorGame = EditorRender = EditorGPU = -1;
			LastRevision = LastEditorFrame = 0;
		}
		TWeakObjectPtr<UEAnimSurfaceComponent> Cell;
		uint64 LastRevision = 0;
		bool bFrozen = false, bEditorTrace = false;

		struct FPacket
		{
			FEAnimSnapshot Update;
			UPTRINT Endpoint;
			bool bBaseline;
			EEAnimDelivery Result;
			double Stamp;
		};
		TArray<FPacket> Packets;
		TWeakPtr<FStudioContext> Studio;
		enum class EReplayMode { Delay, Loss, Duplicate, Reorder, LateJoin, SlotReuse, RoleLoss };
		EReplayMode Mode = EReplayMode::Delay;
		float DelayMs = 120;
		TOptional<double> TransferTime;
		// When a late observer joins the running scene, in seconds on its clock.
		double JoinAt = .56;
		TWeakObjectPtr<UEAnimMotionProgram> TrialProgram;
		bool bListening = false;
		struct FWireTrial
		{
			FEAnimSnapshot Host, Immediate, Delayed;
			// The preview time that this trial shows. A cancelled host stops before it.
			double At = 0;
			int32 Bytes = 0, Accepted = 0, Rejected = 0;
		};
		TOptional<FWireTrial> WireTrial;
		int32 Packet = 0, Frame = 0;
		TWeakPtr<FEAnimCapture> ViewedCapture, LocalCapture;
		TArray<double> PreviewTimes;
		FString FaultTest;
		bool bFaultDetected = false;
		bool bRecordedSurface = false;
		TOptional<FEAnimPassTrace> PinnedPass;
		enum class ETraceView { All, Scene, Capture, History, CameraCuts, Unverified };
		ETraceView TraceView = ETraceView::All;
		TWeakObjectPtr<UEAnimMotionBank> PageBank;
		FName InspectedTake;
		int32 PageOffset = 0;
		FDelegateHandle Listener;
		FString WireResult;
		void Observe(const FEAnimSnapshot& Update, const void* Source, bool bBaseline, EEAnimDelivery Result)
		{
			if (bStudioWireDiagnostic || !bListening || !GEditor || !GEditor->PlayWorld || EAnimEditor::IsPreviewScene()) return;
			const auto Document = Studio.Pin();
			if (!Document || Document->Screen != "net" || Packets.Num() >= 1024) return;
			Packet = Packets.Add(FPacket{Update, reinterpret_cast<UPTRINT>(Source), bBaseline, Result, FPlatformTime::Seconds()});
		}
		~FStudioToolState()
		{
			if (Listener.IsValid()) FEAnimScene::OnObserved().Remove(Listener);
		}
	};

	// Record commands through the same subsystem delegates as a gameplay
	// capture. Use the editor world's program driver, never the preview's
	// mutable player or an actor from a play session. Only this handle ticks.
	bool CapturePreview(TSharedRef<FStudioContext> C)
	{
		auto Reject = [C](const FString& Message)
		{
			C->Status = Message;
			return false;
		};
		const auto& P = *C->Preview;
		// Capturing again replaces an earlier local recording, never a play session's.
		if (C->Capture && C->ToolState && C->ToolState->LocalCapture.Pin() == C->Capture) C->Capture.Reset();
		if (P.Pinned.IsSet() || C->Capture)
			return Reject(TEXT("Release the current recording or pinned handle before capturing the preview."));
		if (!C->bValid || !P.Program || !C->Program)
			return Reject(TEXT("Open a valid motion program to capture its local preview, or pin a compatible PIE handle."));
		if (P.Commands.ContainsByPredicate([](const auto& Command){ return !Command.Head.IsNone(); }))
			return Reject(TEXT("This stream contains facial inputs. Clear them before recording a program command fixture."));
		// Bound the synchronous CPU comparison. Do not discard late input
		// changes or collapse commands issued at the same playhead time.
		if (P.Commands.Num() > 120)
			return Reject(TEXT("Preview capture supports up to 120 input changes. Shorten the command stream or capture in PIE."));
		const double End = FMath::Max(P.Span,P.Commands.IsEmpty() ? 0. : P.Commands.Last().At);
		if (!FMath::IsFinite(End) || End <= 0. || End > 60.)
			return Reject(TEXT("Use PIE for a recording longer than one minute."));
		UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		auto* Host = EditorWorld && EditorWorld->WorldType == EWorldType::Editor ?
			EditorWorld->GetSubsystem<UEAnimSubsystem>() : nullptr;
		if (!Host) return Reject(TEXT("The editor world has no animation subsystem. Open an editor level and try again."));

		FEFResult Result;
		const FEAnimHandle Handle = Host->Acquire(P.Program.Get(), EEAnimDriver::Program, Result);
		if (!Handle.IsSet()) return Reject(Result.ToString());
		ON_SCOPE_EXIT { Host->Release(Handle); };
		auto Recording = MakeShared<FEAnimCapture>();
		if (!Recording->Begin(Host,Handle)) return Reject(TEXT("Could not freeze the compiled program for recording."));
		Recording->Snapshot->Source = P.Source;
		// Begin registers weak delegates on a persistent editor subsystem.
		// Detach this observer before releasing the temporary handle.
		ON_SCOPE_EXIT
		{
			Host->OnStarted.RemoveAll(&Recording.Get());
			Host->OnEvent.RemoveAll(&Recording.Get());
			Host->OnStep.RemoveAll(&Recording.Get());
			Host->OnSeek.RemoveAll(&Recording.Get());
		};
		const auto Play = Host->Play(Handle,P.Program->Entry);
		if (!Play.Serial || Recording->Samples.Num() != 1)
			return Reject(TEXT("The preview program could not enter its initial state."));

		TArray<double> Times{0.};
		double Time = 0.;
		int32 Next = 0;
		const int32 Intervals = FMath::Clamp(FMath::CeilToInt(End * 30.),1,120);
		for (int32 Frame = 1; Frame <= Intervals; )
		{
			const auto* Player = Host->Inspect(Handle);
			if (!Player) return Reject(TEXT("The local playback handle was released during recording."));
			if (Player->Finished()) break;
			const double Boundary = Frame == Intervals ? End : End * Frame / Intervals;
			const auto* Command = P.Commands.IsValidIndex(Next) && P.Commands[Next].At <= Boundary ? &P.Commands[Next] : nullptr;
			FEAnimStep Step;
			Step.Handle = Handle;
			double To = Boundary;
			if (Command && Command->At <= Time)
			{
				if (Command->Value.IsSet()) Step.Inputs.Add(Command->Name,Command->Value.GetValue());
				else Step.Trigger = Command->Name;
				++Next;
				To = Time;
			}
			else if (Command) To = Command->At;
			else
			{
				++Frame;
				if (To <= Time) continue;
			}
			Step.Seconds = To - Time;
			Step.ExternalTime = Player->Time() + Step.Seconds;
			if (!Host->Submit(MoveTemp(Step)) || Recording->Samples.Num() != Times.Num()+1)
				return Reject(TEXT("A preview command was rejected or the CPU pose capture limit was reached."));
			Times.Add(To);
			Time = To;
		}
		Recording->Replay(false);
		if (!Recording->bCompared) return Reject(TEXT("The local recording could not be replayed on the frozen program."));
		Recording->Snapshot->Report.ReplaceInline(TEXT("First PIE divergence"),TEXT("First preview divergence"),ESearchCase::CaseSensitive);
		if (!C->ToolState) C->ToolState = MakeShared<FStudioToolState>();
		auto& State = *C->ToolState;
		C->Capture = Recording;
		State.ViewedCapture = Recording;
		State.LocalCapture = Recording;
		State.PreviewTimes = MoveTemp(Times);
		State.FaultTest.Reset();
		State.bRecordedSurface = false;
		State.Frame = Recording->FirstMismatch;
		if (State.Frame < 0)
		{
			State.Frame = 0;
			while (State.PreviewTimes.IsValidIndex(State.Frame+1) && State.PreviewTimes[State.Frame+1] <= P.Seconds)
				++State.Frame;
		}
		C->Status = FString::Printf(TEXT("Local preview recorded · %d samples · %.3f s · %d/%d input changes · %s"),
			Recording->Samples.Num(),Time,Next,P.Commands.Num(),Recording->FirstMismatch < 0 ? TEXT("Matched") : TEXT("Diverged"));
		C->Rebuild();
		return true;
	}

	namespace StudioTools
	{
		constexpr uint32 Mint = 0x53dec1, Muted = 0xa6afbd, Text = 0xe2e5e9, Rose = 0xfa7e8d;
		constexpr uint32 Gold = 0xf5ba63, Blue = 0x7bb6ff, Back = 0x1d2025, Row = 0x242830, Well = 0x22262d;
		using FCtx = TSharedRef<FStudioContext>;
		using FState = FStudioToolState;
		using FColumn = TSharedRef<SVerticalBox>;

		static FString N(int64 Value) { return FString::Printf(TEXT("%lld"), Value); }
		static FString Ms(double Value) { return FString::Printf(TEXT("%.3f ms"), Value); }
		static FString MiB(int64 Value) { return FString::Printf(TEXT("%.2f MiB"), Value / 1048576.); }

		static void Add(FColumn To, TSharedRef<SWidget> Widget, FMargin Pad = FMargin(0))
		{
			To->AddSlot().AutoHeight().Padding(Pad)[Widget];
		}

		static void Note(FColumn To, FString Body, uint32 Color = 0xacb6c5, float Top = 9)
		{
			auto Widget = Label(Body, 12, Color);
			Widget->SetAutoWrapText(true);
			Widget->SetLineHeightPercentage(1.16f);
			Add(To, Widget, FMargin(13, Top, 13, 6));
		}

		static void Sub(FColumn To, const FString& Title, float Top = 16)
		{
			Add(To, SNew(SBox).HeightOverride(17).VAlign(VAlign_Center)[Label(Title, 12, 0xf0f2f6, true)], FMargin(12, Top, 12, 7));
		}

		const FButtonStyle* ChoiceStyle()
		{
			static const FButtonStyle Style = FButtonStyle()
				.SetNormal(FSlateRoundedBoxBrush(Ink(0x15171b),4.f,Ink(0x40464f),1.f))
				.SetHovered(FSlateRoundedBoxBrush(Ink(0x191c21),4.f,Ink(0x566071),1.f))
				.SetPressed(FSlateRoundedBoxBrush(Ink(0x15171b),4.f,Ink(Mint),1.f))
				.SetNormalPadding(0).SetPressedPadding(0);
			return &Style;
		}

		const FEditableTextBoxStyle* EntryStyle()
		{
			static const FEditableTextBoxStyle Style = []()
			{
				auto Base = FAppStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
				Base.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Ink(0x15171b),4.f,Ink(0x40464f),1.f));
				Base.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Ink(0x191c21),4.f,Ink(0x566071),1.f));
				Base.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Ink(0x15171b),4.f,Ink(Mint),1.f));
				Base.SetForegroundColor(Ink(Text));
				return Base;
			}();
			return &Style;
		}

		static void Property(FColumn To, const FString& Key, TSharedRef<SWidget> Widget, uint32 Background = 0x1e2126, float Inset = 13, bool bLast = false)
		{
			Add(To, Box(bLast ? Background : Background==Well ? 0x2a2e34 : 0x26292e, Box(Background, SNew(SBox).MinDesiredHeight(32).VAlign(VAlign_Center)
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(.43f).VAlign(VAlign_Center)[Label(Key, 12, 0xb7bfca)]
					+ SHorizontalBox::Slot().FillWidth(.57f).VAlign(VAlign_Center)[Widget]]), FMargin(0,0,0,1)), FMargin(Inset,0));
		}

		static void Field(FColumn To, const FString& Key, const FString& Value, uint32 Color = Text)
		{
			auto Val = Label(Value, 12, Color);
			Val->SetAutoWrapText(true);
			Property(To, Key, Val);
		}

		TSharedRef<SWidget> ToolAction(const FString& Title, FName Glyph, TFunction<void()> Action, bool bOutline)
		{
			return SNew(SBox).MinDesiredHeight(29).HAlign(HAlign_Left)
				[SNew(SButton).ButtonStyle(ButtonStyle(bOutline ? 3 : 0))
					.ContentPadding(FMargin(8,3)).VAlign(VAlign_Center)
					.OnClicked_Lambda([Action](){ Action(); return FReply::Handled(); })
					[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon(Glyph, 0xcbd3de)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Label(Title, 12.f)]]];
		}

		static TSharedRef<SWidget> Bar(std::initializer_list<TSharedRef<SWidget>> Buttons)
		{
			auto Strip = SNew(SHorizontalBox);
			for (const auto& B : Buttons) Strip->AddSlot().AutoWidth().Padding(3,0).VAlign(VAlign_Center)[B];
			return Strip;
		}

		void Jump(FCtx C, FColumn To, FName Id, const FString& Title)
		{
			Add(To, SNew(SBox).HeightOverride(32)
				[SNew(SButton).ButtonStyle(ButtonStyle(0)).ContentPadding(FMargin(9,0)).HAlign(HAlign_Fill).VAlign(VAlign_Center)
					.OnClicked_Lambda([C,Id](){ C->Navigate(Id); return FReply::Handled(); })
					[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,7,0)[Icon(Id,0xd1d7e0)]
						+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Label(Title,12.f)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Icon("right",Muted,12)]]]);
		}

		void Header(FColumn To, FName Glyph, const FString& Title, const FString& Caption)
		{
			static const FSlateRoundedBoxBrush Tile(Ink(0x28413f),6.f);
			Add(To, SNew(SBox).MinDesiredHeight(65).VAlign(VAlign_Center)
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(14,0,10,0)
					[SNew(SBox).WidthOverride(31).HeightOverride(31)[SNew(SBorder).Padding(0)
						.HAlign(HAlign_Center).VAlign(VAlign_Center).BorderImage(&Tile)[Icon(Glyph,Mint,18)]]]
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,0,12,0)
					[SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[Label(Title,15,0xf0f2f6,true)]
						+ SVerticalBox::Slot().AutoHeight().Padding(0,2,0,0)[Label(Caption,12,Muted)]]]);
		}

		FColumn Section(FCtx C, FColumn To, const FString& Title)
		{
			const FName Key(*(C->Screen.ToString() + TEXT(".") + Title));
			const auto Expanded = MakeShared<bool>(C->InspectorSections.FindRef(Key,true));
			auto Down = Icon("down", Muted,12);
			auto Right = Icon("right", Muted,12);
			Down->SetVisibility(TAttribute<EVisibility>::CreateLambda([Expanded]() { return *Expanded ? EVisibility::Visible : EVisibility::Collapsed; }));
			Right->SetVisibility(TAttribute<EVisibility>::CreateLambda([Expanded]() { return !*Expanded ? EVisibility::Visible : EVisibility::Collapsed; }));
			auto Toggle = SNew(SButton).ButtonStyle(ButtonStyle(0)).HAlign(HAlign_Fill).VAlign(VAlign_Center).ContentPadding(FMargin(11,0))
				.OnClicked_Lambda([C, Key, Expanded]()
				{
					*Expanded = !*Expanded;
					C->InspectorSections.Add(Key,*Expanded);
					return FReply::Handled();
				})
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Down]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Right]
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(4,0)[Label(Title,12,0xf0f2f6,true)]];
			// Secondary settings sit alongside navigation links below the main inspector.
			if (Key == "crowd.Trace settings" || Key == "settings.Playback limits" || Key == "profile.Advanced limits") Add(To,SNew(SBox).HeightOverride(32)[Toggle]);
			else Add(To, Box(0x171a1e, Box(0x292d34, SNew(SBox).HeightOverride(30.8f)[Toggle]), FMargin(0,1)));
			auto Content = SNew(SVerticalBox);
			Add(To, SNew(SBox).Padding(0,5,0,9)
				.Visibility_Lambda([Expanded](){ return *Expanded ? EVisibility::Visible : EVisibility::Collapsed; })[Content]);
			return Content;
		}

		TSharedRef<SWidget> DetailsTitle(FCtx C)
		{
			auto Info = Button(TEXT(""), [C]() { C->Navigate("valid"); }, false, TEXT("Open animation diagnostics"), "info");
			if (C->Screen == "valid")
				Info = Button(TEXT(""), [C]() { C->Navigate("settings"); }, false, TEXT("Open project settings"), "info");
			return PanelTitle("detail", TEXT("Details"), Info);
		}

		TSharedRef<SWidget> Badge(const FString& Value, uint32 Color)
		{
			static const FSlateRoundedBoxBrush Fill(Ink(0x272a2e),4.f);
			return SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Center)
				[SNew(SBorder).BorderImage(&Fill).Padding(FMargin(6,2))[Label(Value,11,Color)]];
		}

		static void Line(FColumn To, FString Title, FString Status, uint32 Color = Mint, FName Glyph = NAME_None)
		{
			auto Strip = SNew(SHorizontalBox);
			if (!Glyph.IsNone()) Strip->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,8,0)[Icon(Glyph)];
			Strip->AddSlot().FillWidth(1).VAlign(VAlign_Center)[Label(Title, 12, Muted)];
			Strip->AddSlot().AutoWidth().VAlign(VAlign_Center)[Badge(Status, Color)];
			Add(To, Box(0x353940,Box(Back,SNew(SBox).HeightOverride(39)[Strip],FMargin(12,0)),FMargin(0,0,0,1)));
		}

		enum class EGrid { Signal, Pass, Page, Validation, Evidence, Network, Candidates, Module };

		static void Table(FColumn To, std::initializer_list<FString> Cells, uint32 Accent = 0,
			TFunction<void()> Action = {}, EGrid Kind = EGrid::Signal, bool bSelected = false)
		{
			static constexpr float Widths[][5] = {
				{27.4f,20.7f,20.7f,31.2f}, {36.1f,19.4f,21.1f,23.4f}, {16.4f,29.6f,25,29.f}, {28.8f,14.6f,44.f,12.6f}, {26.8f,55,18.2f},
				{34.5f,31.4f,34.1f}, {25.3f,18.8f,18.8f,10.7f,26.4f}, {48,26.6f,25.4f}
			};
			auto Strip = SNew(SHorizontalBox);
			int32 Index = 0;
			const int32 Count = int32(Cells.size());
			for (const FString& Value : Cells)
			{
				const bool bEnd = Index == Count-1;
				const bool bBadge = bEnd && Accent && Kind != EGrid::Network && Kind != EGrid::Page &&
					Kind != EGrid::Module && Kind != EGrid::Evidence;
				const bool bOwner = Kind == EGrid::Network && Index == 1 && Value != TEXT("—");
				auto Cell = Label(Value, Accent ? 12 : 11, !Accent ? 0xaab4c3 : (bSelected && !Index) || bOwner ? Mint : bEnd && Kind != EGrid::Network ? Accent : Text);
				Cell->SetAutoWrapText(true);
				const float Weight = Widths[int32(Kind)][Index++];
				Strip->AddSlot().FillWidth(Weight > 0 ? Weight : 20.f).Padding(10,4).VAlign(VAlign_Center)
					[bBadge ? Badge(Value,Accent) : StaticCastSharedRef<SWidget>(Cell)];
			}
			// Fractional line heights let Slate round the cumulative row boundaries.
			const float RowHeight = Kind==EGrid::Validation ? 37.88f :
				Kind==EGrid::Evidence || Kind==EGrid::Module ? 36.83f :
				Kind==EGrid::Pass ? 36.86f : 36.9f;
			const float HeadingHeight = Kind==EGrid::Signal ? 35.56f : 35.f;
			auto Band = SNew(SBox).MinDesiredHeight(Accent ? RowHeight : HeadingHeight)[Strip];
			auto Fill = SNew(SBorder).BorderImage(FAppStyle::GetBrush("WhiteBrush")).Padding(0).BorderBackgroundColor(Ink(Accent ? bSelected ? 0x263d3d : Back : Row))[Band];
			TSharedRef<SWidget> Content = Fill;
			if (Action)
			{
				auto Pick = SNew(SButton).ContentPadding(0).HAlign(HAlign_Fill).ButtonStyle(ButtonStyle(0))
					.OnClicked_Lambda([Action]() { Action(); return FReply::Handled(); })[Fill];
				TWeakPtr<SButton> Weak = Pick;
				Fill->SetBorderBackgroundColor(TAttribute<FSlateColor>::CreateLambda([Weak,bSelected]() -> FSlateColor
				{
					const auto B = Weak.Pin();
					return Ink(B && B->IsHovered() ? 0x30343c : bSelected ? 0x263d3d : Back);
				}));
				Content = Pick;
			}
			if (bSelected) Content = Box(Mint,Content,FMargin(2,0,0,0));
			Add(To,Box(0x343840,Content,FMargin(0,0,0,1)));
		}

		static TSharedRef<SWidget> Tile(TSharedRef<SWidget> Content, FMargin Pad = FMargin(13))
		{
			static const FSlateRoundedBoxBrush Face(Ink(Well),5.f,Ink(0x3f4652),1.f);
			return SNew(SBorder).BorderImage(&Face).Padding(Pad)[Content];
		}

		static void Card(TSharedRef<SHorizontalBox> Strip, const FString& Caption, TSharedRef<SWidget> Value)
		{
			Strip->AddSlot().FillWidth(1).Padding(6,0)
			[SNew(SBox).HeightOverride(85)[Tile(SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Label(Caption,12,Muted)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)[Value])]];
		}

		static void Stats(FColumn To, std::initializer_list<TPair<FString,FString>> Items)
		{
			auto Strip = SNew(SHorizontalBox);
			int32 Index = 0;
			for (const auto& Item : Items)
				Card(Strip, Item.Key, Label(Item.Value,23,Index++ == 0 ? Text : Mint,true));
			Add(To, Strip, FMargin(8,14));
		}

		struct FPage
		{
			FColumn Main = SNew(SVerticalBox);
			FColumn Details = SNew(SVerticalBox);
			FColumn Side = Details;

			void Group(FCtx C, const FString& Title) { Side = Section(C,Details,Title); }
			TSharedPtr<SWidget> Actions, View;

			TSharedRef<SWidget> Build(FCtx C, FName Id, FString Title)
			{
				auto Body = SNew(SHorizontalBox);
				auto Workspace = SNew(SVerticalBox).Tag("EAnimStudio.Workspace");
				Body->AddSlot().FillWidth(1)[Workspace];
				auto Panel=Box(0x14171a, SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()[PanelTitle(Id, Title, Actions)]
					+ SVerticalBox::Slot().FillHeight(1)[Box(Back, ScrollPanel(Main,C,TEXT("tool")))]);
				Workspace->AddSlot().FillHeight(1)[View ? SplitPreview(C,View.ToSharedRef(),Panel) : Panel];
				if ((Id == "net" || Id == "replay" || Id == "render") && C->TimelineHeight > 0)
				{
					const auto State = C->ToolState;
					const bool bSurface = Id=="render" && State->bRecordedSurface;
					const bool bRecording = C->Capture && !C->Capture->Samples.IsEmpty() && (Id=="replay" || bSurface);
					const auto Tracks = bRecording ? Timeline(C,
						TAttribute<int32>::CreateLambda([State]{return State->Frame;}),
						[C,State,bSurface,Recording=TWeakPtr<FEAnimCapture>(C->Capture),Id](int32 Sample)
						{
							const auto Source = Recording.Pin();
							if (!Source || C->Capture!=Source || C->Screen!=Id || C->ToolState!=State ||
								!Source->Samples.IsValidIndex(Sample) || Sample==State->Frame ||
								(bSurface && (!State->bRecordedSurface || !Source->Samples[Sample].bSurface))) return;
							State->PinnedPass.Reset();
							State->Frame=Sample;
							C->Rebuild();
						}) : Id == "net" ? Timeline(C, TAttribute<TOptional<double>>::CreateLambda([State]()
						{
							return TOptional<double>(State->Mode == FState::EReplayMode::LateJoin ? State->JoinAt : State->DelayMs / 1000.);
						})) : Timeline(C);
					Workspace->AddSlot().AutoHeight().Padding(0,3,0,0)[SNew(SBox).Tag("EAnimStudio.Timeline").HeightOverride(C->TimelineHeight)[Tracks]];
				}
				Body->AddSlot().AutoWidth().Padding(3,0,0,0)
				[SNew(SBox).Tag("EAnimStudio.Details").WidthOverride(C->DetailsWidth)
					[Box(0x1e2126, SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()[DetailsTitle(C)]
						+ SVerticalBox::Slot().FillHeight(1)[ScrollPanel(Details,C,TEXT("toolDetails"))])]];
				return Body;
			}
		};

		static const FCheckBoxStyle* SwitchStyle()
		{
			static const FCheckBoxStyle Value = []()
			{
				FCheckBoxStyle Style;
				FSlateBrush On = *GlyphBrush("check-on");
				FSlateBrush Off = *GlyphBrush("check-off");
				On.SetImageSize(FVector2f(14));
				Off.SetImageSize(FVector2f(14));
				Style.SetCheckedImage(On).SetCheckedHoveredImage(On).SetCheckedPressedImage(On)
					.SetUncheckedImage(Off).SetUncheckedHoveredImage(Off).SetUncheckedPressedImage(Off).SetPadding(0);
				return Style;
			}();
			return &Value;
		}

		// Keep the open document when it already links the asset. Opening another root drops its
		// undo view, captures and unsaved links.
		static void Show(FCtx C, UObject* Target, FName Route)
		{
			if (auto* Part = Cast<UEAnimPart>(Target); Part && Part != C->Root && C->Bank)
				if (const auto* Slot = C->Bank->Parts.FindByPredicate([Part](const auto& Row){ return Row.Part.Get() == Part; }))
				{
					const FName Id = Slot->Id;
					C->Navigate("parts");
					C->Select("Parts",Id);
					return;
				}
			if (Target != C->Root && NativeAsset(C->Root,Route) != Target) C->Open(Target);
			C->Navigate(Route);
		}

		static void Inspect(FCtx C, FState::FCheck Check)
		{
			UObject* Target = Check.Object.IsValid() ? Check.Object.Get() : Check.Data.GetAsset();
			if (!Target) { C->Status = TEXT("The selected asset could not be loaded."); return; }
			if (!Check.Route.IsNone())
			{
				Show(C,Target,Check.Route);
				if (!Check.Record.IsNone()) C->Select(Check.List,Check.Record);
				return;
			}
			if (Target->IsA<UEAnimPageSet>() || Target->IsA<UEAnimMotionPage>())
			{
				if (GEditor) GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Target);
				return;
			}
			FName List, Id;
			if (!Check.bPassed) Target = EAnimEditor::FindIssue(Target, Check.Reason, List, Id);
			if (!Target) return;
			FName Route = "graph";
			if (Target->IsA<UEAnimRigBinding>()) Route = "rig";
			else if (Target->IsA<UEAnimMotionBank>()) Route = List == "Parts" ? "parts" : "bank";
			else if (Target->IsA<UEAnimQualityProfile>()) Route = "profile";
			else if (Target->IsA<UEAnimPart>()) Route = "parts";
			else
			{
				static const TMap<FName,FName> Routes = {{"Cues","time"},{"Rules","rules"},{"Layers","layers"},
					{"Constraints","ik"},{"Roles","scene"},{"Masks","mask"},{"Garments","cloth"},{"Bodies","physics"},{"Channels","face"}};
				if (const FName* Destination = Routes.Find(List)) Route = *Destination;
			}
			Show(C,Target,Route);
			if (!List.IsNone() && !Id.IsNone() && EAnimEditor::Lists(C->Asset ? C->Asset : Target).Contains(List)) C->Select(List, Id);
		}

		static void Validate(FCtx C, bool bProject)
		{
			EAnimEditor::CommitFocusedField();
			auto& State = *C->ToolState;
			if (!bProject)
			{
				if (!IsValid(C->Root)) { C->Pick(); return; }
				State.Scan.Reset();
				State.CheckPage = 0;
				C->Rebuild();
				return;
			}
			FARFilter Filter;
			for (const UClass* Class : EAnimEditor::AssetClasses()) Filter.ClassPaths.Add(Class->GetClassPathName());
			auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			TArray<FAssetData> Assets;
			Registry.GetAssets(Filter, Assets);
			Assets.Sort([](const FAssetData& A, const FAssetData& B){ return A.PackageName.LexicalLess(B.PackageName); });
			State.Checks.Reset();
			State.Errors = State.CheckPage = 0;
			State.Scan = TEXT("Project assets");
			FScopedSlowTask Progress(Assets.Num(), FText::FromString(TEXT("Validating Extended Animation assets")));
			Progress.MakeDialogDelayed(.5f, true);
			for (const auto& Data : Assets)
			{
				if (Progress.ShouldCancel()) { State.Scan += TEXT(" · partial scan"); break; }
				Progress.EnterProgressFrame(1);
				auto& Check = State.Checks.AddDefaulted_GetRef();
				Check.Data = Data;
				UObject* Asset = Data.GetAsset();
				Check.bPassed = Asset && EAnimEditor::Validate(Asset, Check.Reason);
				if (!Asset) Check.Reason = TEXT("Could not load asset");
				Check.Group = Data.AssetName.ToString();
				Check.Rule = Data.AssetClassPath.GetAssetName().ToString();
				Check.Condition = TEXT("Asset validation");
				if (!Check.bPassed) ++State.Errors;
			}
			C->Rebuild();
		}

		// Only inspect the open document and already loaded links automatically.
		// Loading packages and scanning the project require Run checks.
		static void InspectDocument(FCtx C)
		{
			auto& State = *C->ToolState;
			State.Checks.Reset();
			State.Errors = 0;
			auto CheckAsset = [&State](UObject* Asset, FString Source, FString Rule, FString Condition)
			{
				if (!IsValid(Asset)) return;
				auto& Check = State.Checks.AddDefaulted_GetRef();
				Check.Object = Asset;
				Check.Group = Source;
				Check.Rule = Rule;
				Check.Condition = Condition;
				Check.bPassed = EAnimEditor::Validate(Asset, Check.Reason);
				if (!Check.bPassed) ++State.Errors;
			};
			CheckAsset(C->Rig, TEXT("Rig binding"), TEXT("Rig"), TEXT("Joint hierarchy, roles and sockets"));
			CheckAsset(C->Bank, TEXT("Motion bank"), TEXT("Bank"), TEXT("Take ranges and baked channels"));
			CheckAsset(C->Part, TEXT("Parts & materials"), TEXT("Part"), TEXT("Geometry and section mappings"));
			if (C->Bank)
			{
				for (const auto& Slot : C->Bank->Parts)
					CheckAsset(Slot.Part.Get(), TEXT("Parts & materials"), Slot.Id.ToString(), TEXT("Part geometry and binding"));
			}
			// Inspect these links separately so a failed rig or earlier program error
			// does not hide the first broken transition or cue in the open document.
			if (const auto* Program = C->Program)
			{
				TMap<FName,const FEAnimState*> ByState;
				for (const auto& Item : Program->States) ByState.Add(Item.Id,&Item);
				auto AddLink = [&State,C](FString Name, FName Route, FName List, FString Condition, TOptional<FName> Failure)
				{
					auto& Check = State.Checks.AddDefaulted_GetRef();
					Check.Group = Name;
					Check.Rule = List.ToString();
					Check.Condition = Condition;
					Check.Object = C->Program;
					Check.Route = Route;
					Check.List = List;
					Check.Record = Failure.IsSet() ? Failure.GetValue() : NAME_None;
					Check.bPassed = !Failure.IsSet();
					if (!Check.bPassed)
					{
						Check.Reason = Check.Record.ToString() + TEXT(" · ") + Condition;
						++State.Errors;
					}
				};
				if (Program->Rules.Num())
				{
					TOptional<FName> Invalid;
					for (const auto& Rule : Program->Rules)
					{
						const auto* From = ByState.FindRef(Rule.From);
						const auto* To = ByState.FindRef(Rule.To);
						if (!From || !To || From->Group != To->Group) { Invalid = Rule.Id; break; }
					}
					AddLink(TEXT("Transition rules"),"rules","Rules",TEXT("State endpoints and group membership"),Invalid);
				}
				if (Program->Cues.Num())
				{
					TOptional<FName> Invalid;
					for (const auto& Cue : Program->Cues)
					{
						const auto* Owner = ByState.FindRef(Cue.State);
						const auto* Take = Owner && C->Bank ? C->Bank->FindTake(Owner->Clip) : nullptr;
						if (!Take || !(Cue.Time >= 0 && Cue.Time <= Take->Duration) ||
							(Cue.bWindow && !(Cue.End > Cue.Time && Cue.End <= Take->Duration)))
						{
							Invalid = Cue.Id;
							break;
						}
					}
					AddLink(TEXT("Action timeline"),"time","Cues",TEXT("Cue times inside the owning take"),Invalid);
				}
			}
			// Program validation already includes contacts and scene role checks. Only
			// probe IK separately when validation could have stopped before reaching it.
			CheckAsset(C->Program, TEXT("Motion program"), TEXT("Program"), TEXT("State links, contact chains and scene roles"));
			if (IsValid(C->Program) && C->Rig && C->Program->Constraints.Num() && !State.Checks.Last().bPassed)
			{
				const auto Result = FEAnimContacts::Validate(*C->Rig, C->Program->Constraints);
				if (!Result.bSuccess && Result.ToString() != State.Checks.Last().Reason)
				{
					auto& Check = State.Checks.AddDefaulted_GetRef();
					Check.Group = TEXT("IK & warping");
					Check.Rule = TEXT("Contacts");
					Check.Condition = TEXT("Constraint drivers and contact chains");
					Check.Object = C->Program;
					Check.bPassed = false;
					Check.Reason = Result.ToString();
					++State.Errors;
				}
			}
			CheckAsset(C->Quality, TEXT("Quality profile"), TEXT("Budget"), TEXT("Execution limits and resource budgets"));
		}

		static FString BuildTarget()
		{
#if PLATFORM_WINDOWS && PLATFORM_64BITS
			const FString Platform = TEXT("Win64");
#else
			const FString Platform = FPlatformProperties::PlatformName();
#endif
			const FString RHIName = GDynamicRHI ? GDynamicRHI->GetName() : TEXT("No RHI");
			return Platform + TEXT(" · ") + RHIName.Replace(TEXT("D3D"), TEXT("DX"));
		}

		static bool SeparateServerPayload()
		{
			return !GetDefault<UEAnimMotionPage>()->NeedsLoadForServer() &&
				!GetDefault<UEAnimPageSet>()->NeedsLoadForServer() && !GetDefault<UEAnimPart>()->NeedsLoadForServer();
		}

		static void BeginDefaults(FCtx C)
		{
			auto* Settings=GetDefault<UEAnimSettings>();
			if (!C->ToolState->UnsavedLimits)
				C->ToolState->UnsavedLimits=FState::FLimits{Settings->MaxQueuedRequests,Settings->MaxInstances,Settings->TraceCapacity,
					Settings->StudioTarget,Settings->StudioIntegration,Settings->DefaultQualityProfile,Settings->bOpenDiagnosticsOnFailure};
			C->Status=TEXT("Unsaved defaults · applied to this editor session");
			C->Rebuild();
		}

		static FString TargetName(EEAnimStudioTarget Value)
		{
			switch (Value)
			{
			case EEAnimStudioTarget::Win64DX12: return TEXT("Win64 · DX12");
			case EEAnimStudioTarget::Win64Vulkan: return TEXT("Win64 · Vulkan");
			case EEAnimStudioTarget::Server: return TEXT("Server");
			default: return BuildTarget();
			}
		}

		static FString IntegrationName(EEAnimStudioIntegration Value, bool bDisplay)
		{
			switch (Value)
			{
			case EEAnimStudioIntegration::PoseSearch: return bDisplay?TEXT("Pose search"):TEXT("PoseSearch");
			case EEAnimStudioIntegration::LiveLink: return bDisplay?TEXT("Live Link"):TEXT("LiveLink");
			case EEAnimStudioIntegration::Sequencer: return TEXT("Sequencer");
			default: return bDisplay ? TEXT("Foundation only") : TEXT("UnrealExtendedFoundation");
			}
		}

		// Choose an evidence target independently of the RHI running this editor.
		// Never claim a shader cook or switch the running renderer from this menu.
		static TSharedRef<SWidget> TargetDisplay(FCtx C)
		{
			auto* Settings=GetMutableDefault<UEAnimSettings>();
			return SNew(SBox).HeightOverride(28)
				[SNew(SComboButton).ButtonStyle(ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
					.ToolTipText(FText::FromString(TEXT("Validation and release checklist target. Current editor · ")+BuildTarget()))
					.OnGetMenuContent_Lambda([C,Settings]()
					{
						FMenuBuilder Menu(true,nullptr);
						for (auto Mode : {EEAnimStudioTarget::Current,EEAnimStudioTarget::Win64DX12,EEAnimStudioTarget::Win64Vulkan,EEAnimStudioTarget::Server})
						{
							const FString Caption=Mode==EEAnimStudioTarget::Current ? TEXT("Current editor · ")+BuildTarget() : TargetName(Mode);
							Menu.AddMenuEntry(FText::FromString(Caption),FText(),FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([C,Settings,Mode]()
								{
									if (Settings->StudioTarget==Mode) return;
									BeginDefaults(C);
									Settings->StudioTarget=Mode;
								})));
						}
						Menu.AddMenuSeparator();
						Menu.AddMenuEntry(FText::FromString(TEXT("Project rendering settings")),FText(),FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([]()
							{
								FModuleManager::LoadModuleChecked<ISettingsModule>("Settings").ShowViewer("Project","Engine","Rendering");
							})));
						Menu.AddMenuEntry(FText::FromString(TEXT("Renderer & pages")),FText(),FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([C](){ C->Navigate("render"); })));
						return Menu.MakeWidget();
					}).ButtonContent()[Label(TargetName(Settings->StudioTarget))]];
		}

		static TSharedRef<SWidget> IntegrationDisplay(FCtx C)
		{
			auto* Settings=GetMutableDefault<UEAnimSettings>();
			return SNew(SBox).HeightOverride(27)
				[SNew(SComboButton).ButtonStyle(ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
					.ToolTipText(FText::FromString(TEXT("Inspect optional integration dependencies without enabling modules.")))
					.OnGetMenuContent_Lambda([C,Settings]()
					{
						FMenuBuilder Menu(true,nullptr);
						for (auto Mode : {EEAnimStudioIntegration::Foundation,EEAnimStudioIntegration::PoseSearch,
							EEAnimStudioIntegration::LiveLink,EEAnimStudioIntegration::Sequencer})
						{
							Menu.AddMenuEntry(FText::FromString(IntegrationName(Mode,true)),FText(),FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([C,Settings,Mode]()
								{
									if (Settings->StudioIntegration==Mode) return;
									BeginDefaults(C);
									Settings->StudioIntegration=Mode;
								})));
						}
						return Menu.MakeWidget();
					}).ButtonContent()[Label(IntegrationName(Settings->StudioIntegration,true))]];
		}

		static TSharedRef<SWidget> Validation(FCtx C)
		{
			auto State = C->ToolState;
			FPage P;
			if (State->Scan.IsEmpty()) InspectDocument(C);
			P.Actions = ToolAction(TEXT("Run checks"), "check", [C](){ Validate(C, true); }, true);
			const int32 Count = State->Checks.Num();
			const auto Source = State->Scan.IsEmpty() ? FString(TEXT("Current asset checks")) : State->Scan;
			Line(P.Main, Source, State->Errors ? N(State->Errors) + TEXT(" errors") : Count ? N(Count) + TEXT(" groups clear") : TEXT("No results"),
				State->Errors ? Rose : Count ? Mint : Muted);
			Table(P.Main, {TEXT("Source"), TEXT("Rule"), TEXT("Condition"), TEXT("Result")}, 0, {}, EGrid::Validation);
			const int32 Offset = State->CheckPage * 40;
			int32 Shown = 0;
			for (const auto& Check : State->Checks)
			{
				if (State->bErrorsOnly && Check.bPassed) continue;
				if (Shown++ < Offset) continue;
				if (Shown > Offset + 40) break;
				Table(P.Main, {Check.Group, Check.Rule, Check.bPassed ? Check.Condition : Check.Reason, Check.bPassed ? TEXT("Pass") : TEXT("Error")},
					Check.bPassed ? Mint : Rose, [C, Check]() { Inspect(C, Check); }, EGrid::Validation);
			}
			if (!Shown) Note(P.Main, Count ? TEXT("No errors in the scanned assets.") : TEXT("Choose an animation asset or run checks across the project."));
			if (Offset > 0) Add(P.Main, Button(TEXT("Previous 40"), [C, State]() { --State->CheckPage; C->Rebuild(); }));
			if (Shown > Offset + 40) Add(P.Main, Button(TEXT("Next 40"), [C, State]() { ++State->CheckPage; C->Rebuild(); }));
			Sub(P.Main, TEXT("Cook and release evidence"));
			Table(P.Main, {TEXT("Target"), TEXT("Required check"), TEXT("Evidence")}, 0, {}, EGrid::Evidence);
			Table(P.Main, {TEXT("Editor"), TEXT("Asset validation"), Count ? N(Count) + TEXT(" checked") : TEXT("Pending")}, Text, {}, EGrid::Evidence);
			const auto Target=GetDefault<UEAnimSettings>()->StudioTarget;
			if (Target==EEAnimStudioTarget::Server)
				Table(P.Main,{TEXT("Server"),TEXT("Dedicated server build and cook"),TEXT("Pending")},Text,
					[C](){ C->Navigate("settings"); },EGrid::Evidence);
			else
				Table(P.Main,{TargetName(Target),TEXT("Shader cook and pass capture"),TEXT("Pending")},Text,
					[C](){ C->Navigate("render"); },EGrid::Evidence);
			Table(P.Main, {TEXT("Server"), TEXT("Part and page loading policy"), SeparateServerPayload() ? TEXT("Client only") : TEXT("Check policy")},
				SeparateServerPayload() ? Text : Gold,[C](){ C->Navigate("settings"); },EGrid::Evidence);
			Table(P.Main, {TEXT("Blank project"), TEXT("Verify required plugins in isolation"), TEXT("Pending")}, Text, [C](){ C->Navigate("settings"); }, EGrid::Evidence);
			Note(P.Main, TEXT("Select a check to open its source. Cook and release checks require independent runs for each target."),0xacb6c5,22);
			Header(P.Details,"valid",TEXT("Asset checks"),Source);
			P.Group(C, TEXT("Diagnostics"));
			if (!State->Errors) Add(P.Side, Label(Count ? TEXT("No rule failed in this scan.") : TEXT("Run checks to validate assets."),12,Muted), FMargin(13,5,13,0));
			int32 Limit = 0;
			for (const auto& Check : State->Checks)
			{
				if (Check.bPassed) continue;
				Note(P.Side, Check.Group + TEXT("\n") + Check.Reason, Rose);
				if (++Limit == 4) break;
			}
			Add(P.Side, Bar({ToolAction(TEXT("Current"),"folder",[C](){ Validate(C,false); },false),
				ToolAction(State->bErrorsOnly ? TEXT("Show all") : TEXT("Errors only"),"find",[State,C]()
				{ State->bErrorsOnly = !State->bErrorsOnly; State->CheckPage = 0; C->Rebuild(); },false)}), FMargin(5,0));
			P.Group(C, TEXT("Target"));
			Property(P.Side,TEXT("Build"),TargetDisplay(C));
			Field(P.Side,TEXT("Compiler"),C->bValid ? TEXT("Ready") : TEXT("Unavailable"));
			const auto Capture = C->Capture;
			const bool bLocal = Capture && State->LocalCapture.Pin() == Capture;
			const FString Review = !Capture ? TEXT("Pending") : !Capture->bCompared ? TEXT("Compare") :
				(bLocal ? FString(TEXT("Local")) : FString(TEXT("PIE"))) +
				(Capture->FirstMismatch < 0 ? TEXT(" · matched") : TEXT(" · mismatch"));
			Property(P.Side,TEXT("Runtime checks"),SNew(SButton).ButtonStyle(ButtonStyle(0)).ContentPadding(0)
				.ToolTipText(FText::FromString(TEXT("Open Replay & compare to check actual CPU playback.")))
				.OnClicked_Lambda([C](){ C->Navigate("replay"); return FReply::Handled(); })[Label(Review)]);
			Jump(C, P.Details, "settings", TEXT("Project settings"));
			Jump(C, P.Details, "rig", TEXT("Rig binding"));
			return P.Build(C, "valid", TEXT("Validation"));
		}

		static TSharedRef<SWidget> Settings(FCtx C)
		{
			FPage P;
			auto* Settings = GetMutableDefault<UEAnimSettings>();
			auto Save = [C, Settings]()
			{
				EAnimEditor::CommitFocusedField();
				const bool bSaved = Settings->TryUpdateDefaultConfigFile();
				if (bSaved) C->ToolState->UnsavedLimits.Reset();
				C->Status = bSaved ? TEXT("Saved Extended Animation defaults to DefaultGame.ini") :
					TEXT("Could not save defaults. Check that DefaultGame.ini is writable.");
				C->Rebuild();
			};
			Sub(P.Main, TEXT("Project defaults"),10);
			auto Fields = SNew(SVerticalBox);
			auto SetLimit = [Settings,C](int32 UEAnimSettings::*Member,int32 Limit)
			{
				if (Settings->*Member == Limit || !C->ToolState) return;
				BeginDefaults(C);
				if (Member == &UEAnimSettings::TraceCapacity && Settings->TraceCapacity > 0)
					C->ToolState->LastTraceCapacity = Settings->TraceCapacity;
				Settings->*Member = Limit;
			};
			auto Setting = [Settings,SetLimit](FColumn Stack,const FString& Title,int32 UEAnimSettings::*Member,int32 Minimum,bool bCompact)
			{
				Property(Stack,Title,SNew(SBox).HeightOverride(27)
					[SNew(SNumericEntryBox<int32>).MinValue(Minimum).Font(Font()).EditableTextBoxStyle(EntryStyle())
						.Value_Lambda([Settings, Member]() { return TOptional<int32>(Settings->*Member); })
						.OnValueCommitted_Lambda([SetLimit,Member,Minimum](int32 Value,ETextCommit::Type)
						{
							SetLimit(Member,FMath::Max(Minimum,Value));
						})],bCompact ? 0x1e2126 : Well,bCompact ? 13 : 0);
			};
			const auto Target = BuildTarget();
			Property(Fields,TEXT("Default target"),TargetDisplay(C),Well,0);
			const auto ProfilePath=Settings->DefaultQualityProfile.ToSoftObjectPath();
			Property(Fields,TEXT("Default quality profile"),SNew(SBox).HAlign(HAlign_Left)
				[SNew(SButton).ButtonStyle(ButtonStyle(0)).ContentPadding(0)
				.ToolTipText(FText::FromString(TEXT("Choose the profile assigned to new programs without an authored profile.")))
				.OnClicked_Lambda([C,Settings]()
				{
					auto Picker=SNew(SObjectPropertyEntryBox)
						.AllowedClass(UEAnimQualityProfile::StaticClass()).AllowClear(true).DisplayThumbnail(false)
						.ObjectPath_Lambda([Settings](){return Settings->DefaultQualityProfile.ToSoftObjectPath().ToString();})
						.OnObjectChanged_Lambda([C,Settings](const FAssetData& Data)
						{
							const FSoftObjectPath Path=Data.IsValid() ? Data.GetSoftObjectPath() : FSoftObjectPath();
							if (Settings->DefaultQualityProfile.ToSoftObjectPath()==Path) return;
							BeginDefaults(C);
							Settings->DefaultQualityProfile=TSoftObjectPtr<UEAnimQualityProfile>(Path);
						});
					auto Contents=SNew(SVerticalBox);
					Note(Contents,TEXT("New programs inherit this profile. Templates with an authored profile keep their own. Clear the selection for no default."));
					Add(Contents,Picker,FMargin(13,6));
					Add(Contents,ToolAction(TEXT("Done"),"check",C->ClosePopup,true),FMargin(13,8));
					C->Popup(TEXT("Default quality profile"),Contents);
					return FReply::Handled();
				})[Label(ProfilePath.IsNull()?FString(TEXT("Choose profile")):ProfilePath.GetAssetName())]],Well,0);
			// This is a read-only runtime asset policy, independent of cook evidence.
			Property(Fields,TEXT("Separate server payload"),SNew(SBox).HAlign(HAlign_Left)
				.ToolTipText(FText::FromString(TEXT("Read only. Part, page set and page assets declare their server loading policy in NeedsLoadForServer.")))
				[Icon(SeparateServerPayload() ? "check-on" : "check-off",0xffffff,14)],Well,0);
			Property(Fields,TEXT("Integration preview"),IntegrationDisplay(C),Well,0);
			Property(Fields,TEXT("Open diagnostics on failure"),SNew(SBox).HAlign(HAlign_Left)
				[SNew(SCheckBox).Style(SwitchStyle())
					.ToolTipText(FText::FromString(TEXT("Show the current document checks when Compile or Ctrl Enter fails.")))
					.IsChecked_Lambda([Settings](){return Settings->bOpenDiagnosticsOnFailure ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;})
					.OnCheckStateChanged_Lambda([C,Settings](ECheckBoxState Value)
					{
						BeginDefaults(C);
						Settings->bOpenDiagnosticsOnFailure=Value==ECheckBoxState::Checked;
					})],Well,0);
			Add(P.Main, Tile(Fields), FMargin(14));
			Sub(P.Main, TEXT("Module layout"));
			Table(P.Main, {TEXT("Module"), TEXT("Load phase"), TEXT("Scope")},0,{},EGrid::Module);
			auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedAnimation"));
			int32 Loaded = 0;
			if (Plugin)
			{
				for (const auto& Module : Plugin->GetDescriptor().Modules)
				{
					const bool bLoaded = FModuleManager::Get().IsModuleLoaded(Module.Name);
					Loaded += bLoaded;
					Table(P.Main, {Module.Name.ToString(), ELoadingPhase::ToString(Module.LoadingPhase),
						FString(EHostType::ToString(Module.Type)) + (bLoaded ? TEXT("") : TEXT(" · Unloaded"))}, bLoaded ? Text : Gold,{},EGrid::Module);
				}
			}
			else Note(P.Main, TEXT("Unable to read the UnrealExtendedAnimation descriptor."), Rose);
			Note(P.Main, TEXT("Integration preview reports availability without enabling plugins. The target selects validation evidence and leaves the active RHI unchanged."),0xacb6c5,22);
			Header(P.Details,"settings",TEXT("Extended Animation"),TEXT("Project settings"));
			P.Group(C, TEXT("Dependencies"));
			if (Plugin) for (const auto& Dependency : Plugin->GetDescriptor().Plugins)
			{
				auto Found = IPluginManager::Get().FindPlugin(Dependency.Name);
				Field(P.Side, Dependency.bOptional ? TEXT("Optional") : TEXT("Required"), Dependency.Name == TEXT("UnrealExtendedFoundation") ? FString(TEXT("Foundation")) : Dependency.Name,
					Found && Found->IsEnabled() ? Text : Gold);
			}
			const auto Integration=Settings->StudioIntegration;
			const FString Dependency=IntegrationName(Integration,false);
			const auto Optional=IPluginManager::Get().FindPlugin(Dependency);
			const bool bLoaded=FModuleManager::Get().IsModuleLoaded(FName(*Dependency));
			const bool bEnabled=Optional && Optional->IsEnabled();
			Field(P.Side,TEXT("Preview"),IntegrationName(Integration,true));
			Field(P.Side,TEXT("Status"),bLoaded ? TEXT("Module loaded") : bEnabled ? TEXT("Enabled") :
				Optional ? TEXT("Disabled") : TEXT("Unavailable"),bLoaded || bEnabled ? Mint : Gold);
			Field(P.Side,TEXT("Editor"),Target);
			P.Group(C, TEXT("Project defaults"));
			Add(P.Side, ToolAction(TEXT("Save defaults"),"save",Save,true), FMargin(13,0));
			if (C->ToolState->UnsavedLimits)
				Add(P.Side,ToolAction(TEXT("Revert defaults"),"undo",[C,Settings]()
				{
					if (!C->ToolState->UnsavedLimits) return;
					const auto Saved = C->ToolState->UnsavedLimits.GetValue();
					Settings->MaxQueuedRequests = Saved.Queue;
					Settings->MaxInstances = Saved.Instances;
					Settings->TraceCapacity = Saved.Trace;
					Settings->StudioTarget = Saved.Target;
					Settings->StudioIntegration = Saved.Integration;
					Settings->DefaultQualityProfile = Saved.Profile;
					Settings->bOpenDiagnosticsOnFailure = Saved.bDiagnostics;
					C->ToolState->UnsavedLimits.Reset();
					C->Status = TEXT("Restored defaults from before the current edits");
					C->Rebuild();
				},false),FMargin(13,2));
			Add(P.Side, ToolAction(TEXT("Open Project Settings"),"settings",[Settings]()
			{
				EAnimEditor::CommitFocusedField();
				Settings->OpenInEditor();
			},false), FMargin(13,2));
			if (C->Status.Contains(TEXT("defaults"))) Note(P.Side,C->Status);
			else Note(P.Side,TEXT("Save writes authoring, playback and diagnostic defaults to the project configuration."));
			Jump(C, P.Details, "valid", TEXT("Validation"));
			C->InspectorSections.FindOrAdd("settings.Playback limits",false);
			P.Group(C,TEXT("Playback limits"));
			Setting(P.Side,TEXT("Maximum instances"),&UEAnimSettings::MaxInstances,1,true);
			Setting(P.Side,TEXT("Queue limit"),&UEAnimSettings::MaxQueuedRequests,1,true);
			Property(P.Side,TEXT("Record history"),SNew(SBox).HAlign(HAlign_Left)
				[SNew(SCheckBox).Style(SwitchStyle())
					.ToolTipText(FText::FromString(TEXT("Enable playback history for newly bound players. Set the entry count under Playback limits.")))
					.IsChecked_Lambda([Settings](){ return Settings->TraceCapacity > 0 ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([SetLimit,C](ECheckBoxState Value)
					{
						SetLimit(&UEAnimSettings::TraceCapacity,Value == ECheckBoxState::Checked ?
							C->ToolState->LastTraceCapacity > 0 ? C->ToolState->LastTraceCapacity : 128 : 0);
					})]);
			Setting(P.Side,TEXT("Trace capacity"),&UEAnimSettings::TraceCapacity,0,true);
			Note(P.Side,TEXT("Trace capacity applies when a player binds. Zero disables history."));
			Field(P.Side,TEXT("Plugin version"),Plugin ? Plugin->GetDescriptor().VersionName : FString(TEXT("Unavailable")));
			Field(P.Side,TEXT("Modules loaded"),N(Loaded));
			return P.Build(C, "settings", TEXT("Project settings"));
		}

		static void Pin(FCtx C)
		{
			C->Preview->PinNext();
			C->Status = C->Preview->Status;
			C->Rebuild();
		}

		static void SampleSelector(FColumn To, int32 Index, int32 Count, TFunction<void(int32)> Change)
		{
			if (Count < 2) return;
			auto Value = MakeShared<int32>(Index);
			Add(To, SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[Button(TEXT("‹"), [Change, Index]() { Change(FMath::Max(0, Index - 1)); })]
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(10,0)
				[SNew(SSlider).Value(float(Index) / (Count - 1)).StepSize(1.f / (Count - 1)).SliderHandleColor(Ink(Mint))
					.OnValueChanged_Lambda([Value, Count](float At){ *Value = FMath::RoundToInt(At * (Count - 1)); })
					.OnMouseCaptureEnd_Lambda([Value, Change]() { Change(*Value); })
					.OnControllerCaptureEnd_Lambda([Value, Change]() { Change(*Value); })]
				+ SHorizontalBox::Slot().AutoWidth()
				[Button(TEXT("›"), [Change, Count, Index]() { Change(FMath::Min(Count - 1, Index + 1)); })], FMargin(12,6));
		}

		// Re-run a prefix against a deliberately altered expectation. The original
		// observations, timing results and exported fixture must stay untouched.
		static void CheckFault(FCtx C, bool bEvent)
		{
			auto State = C->ToolState;
			if (!C->Capture && !CapturePreview(C)) return;
			auto Capture = C->Capture;
			if (!Capture || !Capture->Snapshot || !Capture->bCompared || Capture->Samples.IsEmpty()) return;
			State->bFaultDetected = false;
			int32 At = INDEX_NONE;
			for (int32 Step = 0; Step < Capture->Samples.Num(); ++Step)
			{
				const int32 Candidate = (State->Frame + Step) % Capture->Samples.Num();
				const auto& Sample = Capture->Samples[Candidate];
				if (bEvent ? Sample.Events.Num() > 0 : Sample.Pose.Num() > 0) { At = Candidate; break; }
			}
			if (At == INDEX_NONE)
			{
				State->FaultTest = bEvent ? TEXT("This play did not dispatch any events.") : TEXT("No CPU poses were captured.");
				C->Rebuild();
				return;
			}
			if (Capture->FirstMismatch >= 0 && Capture->FirstMismatch <= At)
			{
				State->Frame = Capture->FirstMismatch;
				State->FaultTest = TEXT("Resolve the existing divergence before injecting a fault.");
				C->Rebuild();
				return;
			}
			FEAnimCapture Probe;
			Probe.bEnded = true;
			Probe.Snapshot = Capture->Snapshot;
			Probe.Token = Capture->Token;
			Probe.InitialState = Capture->InitialState;
			Probe.InitialInputs = Capture->InitialInputs;
			Probe.Samples.Append(Capture->Samples.GetData(), At+1);
			auto& Expected = Probe.Samples.Last();
			FString Fault;
			if (bEvent)
			{
				Fault = TEXT("Omitted event ") + Expected.Events.Last().Id.ToString();
				Expected.Events.Pop();
			}
			else
			{
				const int32 Joint = FMath::Clamp(C->Joint,0,Expected.Pose.Num()-1);
				Fault = TEXT("Offset joint ") + N(Joint) + TEXT(" by 1 cm");
				Expected.Pose[Joint].AddToTranslation(FVector(1,0,0));
			}
			{
				TGuardValue<FString> SaveReport(Probe.Snapshot->Report, FString());
				Probe.Replay(false);
			}
			const FString& Difference = Expected.Difference;
			State->bFaultDetected = Probe.bCompared && Probe.FirstMismatch == At &&
				(bEvent ? Difference == TEXT("Event count") : Difference.StartsWith(TEXT("Joint ")));
			State->Frame = At;
			if (State->bRecordedSurface) State->PinnedPass.Reset();
			State->FaultTest = TEXT("Test copy · sample ") + N(At) + TEXT("\n") + Fault + TEXT("\n") +
				(State->bFaultDetected ? TEXT("Detected · ") : TEXT("Not detected · ")) + Difference;
			C->Rebuild();
		}

		static TSharedRef<SWidget> FaultSelector(FCtx C)
		{
			return SNew(SBox).HeightOverride(28)[SNew(SComboButton).ButtonStyle(ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
				.ToolTipText(FText::FromString(TEXT("Capture if needed and test divergence detection on a copy. Export always uses the original capture.")))
				.OnGetMenuContent_Lambda([C]()
				{
					FMenuBuilder Menu(true,nullptr);
					Menu.AddMenuEntry(FText::FromString(TEXT("Missing event")),FText::FromString(TEXT("Omit one expected event at the next dispatch.")),
						FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([C]() { CheckFault(C,true); })));
					Menu.AddMenuEntry(FText::FromString(TEXT("Joint drift")),FText::FromString(TEXT("Offset one expected joint by 1 cm.")),
						FSlateIcon(),FUIAction(FExecuteAction::CreateLambda([C]() { CheckFault(C,false); })));
					Menu.AddMenuEntry(FText::FromString(TEXT("Clear result")),FText(),FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([C]() { C->ToolState->FaultTest.Reset(); C->Rebuild(); })));
					return Menu.MakeWidget();
				})
				.ButtonContent()[Label(TEXT("Test a copy"))]];
		}

		static void CompareRecording(FEAnimCapture& Recording, bool bLocal, bool bExport)
		{
			FString Json;
			Recording.Replay(bExport, bExport && bLocal ? &Json : nullptr);
			if (!bLocal || !Recording.Snapshot) return;
			FString& Report = Recording.Snapshot->Report;
			Report.ReplaceInline(TEXT("First PIE divergence"),TEXT("First preview divergence"),ESearchCase::CaseSensitive);
			if (!Recording.bCompared) Report = TEXT("The local recording could not be replayed on its frozen program.");
			if (!bExport || !Recording.bCompared) return;
			// Preserve the fixture schema, original asset path, clock and real engine
			// frame counters. Explicitly identify a CPU-only editor-world recording.
			TSharedPtr<FJsonObject> Out;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json),Out) || !Out)
			{
				Report += TEXT("\nCould not read the generated preview fixture.");
				return;
			}
			Out->SetStringField(TEXT("captureSource"),TEXT("Local program preview"));
			Out->SetStringField(TEXT("clock"),TEXT("Editor subsystem command time, seconds"));
			Out->SetStringField(TEXT("ageBasis"),TEXT("No rendered frames or GPU telemetry in local preview"));
			FString Fixture;
			const FString File = FPaths::ProjectSavedDir() / TEXT("ExtendedAnimation") / FGuid::NewGuid().ToString() + TEXT(".json");
			const bool bSaved = FJsonSerializer::Serialize(Out.ToSharedRef(),TJsonWriterFactory<>::Create(&Fixture)) &&
				FFileHelper::SaveStringToFile(Fixture,*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			Report += bSaved ? TEXT("\n") + File : TEXT("\nWrite failed");
		}

		// A single playhead inspection uses the current player's evaluated
		// pose and a freshly primed cache. It is never a recorded play and
		// contributes no samples to the profiler, scheduler or export.
		static void InspectPose(FCtx C,FPage& P)
		{
			const auto& Preview = *C->Preview;
			const auto& Player = Preview.Player;
			const int32 Index = FMath::Clamp(C->Joint,0,FMath::Max(0,Preview.Rig->Joints.Num()-1));
			const double Time = Preview.Seconds;
			TArray<FTransform> Reference,Shared;
			FEAnimPoseCache Cache;
			TArray<FTransform> Warm;
			const bool bPrimed = Player.Evaluate(Warm,&Cache);
			const double Start = FPlatformTime::Seconds();
			const bool bReference = Player.Evaluate(Reference);
			const double Middle = FPlatformTime::Seconds();
			const bool bShared = bPrimed && Player.Evaluate(Shared,&Cache);
			const double End = FPlatformTime::Seconds();
			const bool bValid = bReference && bShared && Reference.Num() == Shared.Num() && Reference.Num() == Warm.Num() &&
				Reference.Num() == Preview.Rig->Joints.Num() && Reference.IsValidIndex(Index);
			double Peak = 0;
			int32 FirstMismatch = INDEX_NONE;
			for (int32 i = 0; bValid && i < Reference.Num(); ++i)
			{
				Peak = FMath::Max(Peak,FVector::Distance(Reference[i].GetLocation(),Shared[i].GetLocation()));
				if (FirstMismatch == INDEX_NONE && (!Reference[i].Equals(Shared[i],1.e-5) || !Reference[i].Equals(Warm[i],1.e-5)))
					FirstMismatch = i;
			}
			auto Meters = SNew(SHorizontalBox);
			auto Reading = [Meters,bValid](const FString& Title, double Value, const FString& Unit, uint32 Color)
			{
				Card(Meters,Title,SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()[Label(bValid ? FString::Printf(TEXT("%.3f"),Value) : FString(TEXT("—")),23,Color,true)]
					+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Bottom).Padding(6,0,0,4)[Label(Unit,12,Muted)]);
			};
			Reading(TEXT("Direct · CPU"),(Middle-Start)*1000.,TEXT("ms"),Text);
			Reading(TEXT("Shared · CPU"),(End-Middle)*1000.,TEXT("ms"),Mint);
			Reading(TEXT("Peak joint error"),Peak,TEXT("cm"),FirstMismatch < 0 ? Mint : Rose);
			Add(P.Main,Meters,FMargin(8,14));
			Table(P.Main,{TEXT("Signal"),TEXT("Direct"),TEXT("Shared"),TEXT("Compare")});
			const bool bMatch = bValid && FirstMismatch < 0;
			Table(P.Main,{TEXT("Joints"),N(Reference.Num()),N(Shared.Num()),bValid ? TEXT("Exact") : TEXT("Unavailable")},bValid ? Mint : Gold);
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const FString Joint = bValid ? Preview.Rig->Joints[Index].Id.ToString() : TEXT("Joint");
				const FString Name = Joint + (Axis == 0 ? TEXT(" · X") : Axis == 1 ? TEXT(" · Y") : TEXT(" · Z"));
				const double A = bValid ? Reference[Index].GetLocation()[Axis] : 0.;
				const double B = bValid ? Shared[Index].GetLocation()[Axis] : 0.;
				const bool bClose = bValid && FMath::IsNearlyEqual(A,B,1.e-5);
				Table(P.Main,{Name,bValid ? FString::Printf(TEXT("%.3f cm"),A) : FString(TEXT("—")),
					bValid ? FString::Printf(TEXT("%.3f cm"),B) : FString(TEXT("—")),
					!bValid ? TEXT("Unavailable") : A == B ? TEXT("Exact") : bClose ? TEXT("Within tolerance") : TEXT("Mismatch")},
					!bValid ? Gold : bClose ? Mint : Rose,[C](){ C->Navigate("rig"); });
			}
			auto Review = SNew(SVerticalBox);
			const FString Result = !bValid ? FString(TEXT("Pose unavailable")) : bMatch ? FString(TEXT("No divergence in joint transforms")) :
				TEXT("First differing joint · ") + Preview.Rig->Joints[FirstMismatch].Id.ToString();
			Add(Review,Label(Result,12,bMatch ? Mint : Rose,true));
			Add(Review,Label(TEXT("One preview pose per CPU path. The shared evaluation uses a warm cache. Capture a play to inspect commands and events."),12,Muted),FMargin(0,10,0,7));
			Add(Review,Bar({ToolAction(TEXT("Inspect comparison time"),"flag",[C,Time](){ C->Preview->Scrub(Time); C->Rebuild(); },true),
				ToolAction(TEXT("Capture preview"),"replay",[C](){ CapturePreview(C); },false),
				ToolAction(TEXT("Read now"),"redo",[C](){ C->Rebuild(); },false)}));
			Add(P.Main,Tile(Review),FMargin(14));
			Field(P.Side,TEXT("Strategy"),TEXT("Exact shared"));
			Field(P.Side,TEXT("Joints reused"),N(Cache.Reused));
			Field(P.Side,TEXT("Capture source"),TEXT("Local preview"));
			Note(P.Side,TEXT("Capture freezes the program and timed inputs. Faults run on a copy of the recording."));
			P.Group(C,TEXT("Fixture"));
			Add(P.Side,ToolAction(TEXT("Export fixture"),"download",[C]()
			{
				if (!CapturePreview(C)) return;
				CompareRecording(*C->Capture,true,true);
				C->Status = C->Capture->Snapshot->Report;
				C->Rebuild();
			},true),FMargin(13,0));
			Note(P.Side,TEXT("Capture this preview and write commands, events and measured CPU costs to Saved/ExtendedAnimation as JSON."));
		}

		static TSharedRef<SWidget> Replay(FCtx C)
		{
			FPage P;
			auto State = C->ToolState;
			const auto Capture = C->Capture;
			const int32 Count = Capture ? Capture->Samples.Num() : 0;
			const bool bLocal = Capture && State->LocalCapture.Pin() == Capture;
			const bool bCanRecord = !Capture && !C->Preview->Pinned.IsSet() && C->bValid && C->Program && C->Preview->Program && C->Preview->Rig;
			const auto Handle = Capture ? Capture->Token.Handle : C->Preview->Pinned;
			const FString Caption = Handle.IsSet() ? FString::Printf(TEXT("World %lld / slot %d / generation %lld"), Handle.World,
				Handle.Slot, Handle.Generation) : bCanRecord ? TEXT("Local preview  /  ") + C->Program->GetName() : TEXT("No PIE handle selected");
			P.Actions = ToolAction(bLocal ? TEXT("Clear capture") : Capture ? TEXT("Unpin") : TEXT("Capture"), "replay", [C, Capture,bLocal]()
			{
				if (Capture)
				{
					C->Capture.Reset();
					if (!bLocal) C->Preview->Unpin();
					C->Status = bLocal ? TEXT("Local recording cleared") : TEXT("Unpinned");
				}
				else C->Record();
				C->Rebuild();
			}, true);
			Line(P.Main, Caption, bLocal ? TEXT("Local recording") : Capture ? Capture->bEnded ? TEXT("Pinned capture") : Count ? TEXT("Recording") :
				TEXT("Armed") : TEXT("Ready"), Blue, "lock");
			State->Frame = FMath::Clamp(State->Frame,0,FMath::Max(0,Count-1));
			Header(P.Details,"replay", Count ? Capture->Samples[State->Frame].State.ToString() :
				bCanRecord ? C->Preview->Player.CurrentState().ToString() : C->Program ? C->Program->GetName() : TEXT("Replay & compare"),
				bCanRecord ? FString::Printf(TEXT("Preview pose · %.0f ms"),C->Preview->Seconds * 1000.) :
				bLocal && State->PreviewTimes.IsValidIndex(State->Frame) ? TEXT("Local preview · ") + Ms(State->PreviewTimes[State->Frame] * 1000.) :
				N(Count) + TEXT(" recorded samples"));
			P.Group(C, TEXT("Replay"));
			Field(P.Side,TEXT("Compare"),bCanRecord ? TEXT("Direct vs shared") : TEXT("Direct vs adaptive"));
			if (!Capture && (!bCanRecord || (GEditor && GEditor->PlayWorld)))
			{
				auto PinHandle = ToolAction(TEXT("Pin next"),"lock",[C]() { Pin(C); },true);
				PinHandle->SetEnabled(TAttribute<bool>::CreateLambda([](){ return GEditor && GEditor->PlayWorld.Get() != nullptr; }));
				PinHandle->SetToolTipText(FText::FromString(TEXT("Start PIE to cycle eligible live playback handles.")));
				Property(P.Side,TEXT("Handle"),PinHandle);
			}
			if (bCanRecord || (Capture && Capture->bCompared))
			{
				Property(P.Side,TEXT("Inject fault"),FaultSelector(C));
				if (!State->FaultTest.IsEmpty()) Note(P.Side,State->FaultTest,State->bFaultDetected ? Mint : Gold);
			}
			auto Run = [C, Capture,bLocal](bool bExport)
			{
				if (!Capture) return;
				C->ToolState->FaultTest.Reset();
				if (C->ToolState->bRecordedSurface) C->ToolState->PinnedPass.Reset();
				CompareRecording(*Capture,bLocal,bExport);
				if (Capture->FirstMismatch >= 0) C->ToolState->Frame = Capture->FirstMismatch;
				if (Capture->Snapshot) C->Status = Capture->Snapshot->Report;
				C->Rebuild();
			};
			auto Choose = [State,C](int32 Frame)
			{
				if (State->bRecordedSurface) State->PinnedPass.Reset();
				State->Frame = Frame;
				C->Rebuild();
			};
			if (Count)
			{
				State->Frame = FMath::Clamp(State->Frame, 0, Count-1);
				const auto& Sample = Capture->Samples[State->Frame];
				if (Sample.bSurface)
				{
					Property(P.Side,TEXT("Packet"),ToolAction(TEXT("Inspect surface"),"render",[C,State]()
					{
						State->bRecordedSurface = true;
						State->PinnedPass.Reset();
						C->Navigate("render");
					},true));
					if (Sample.PoseAgeMs >= 0) Field(P.Side,TEXT("Pose age"),Ms(Sample.PoseAgeMs));
				}
				if (Capture->bCompared)
				{
					Stats(P.Main, {{TEXT("Direct · 2 poses"), Ms(Sample.DirectMs)}, {TEXT("Shared · 2 poses"), Ms(Sample.SharedMs)},
						{TEXT("Adaptive · 1 pose"), Ms(Sample.AdaptiveMs)}});
					Table(P.Main, {TEXT("Signal"),TEXT("Direct"),TEXT("Adaptive"),TEXT("Compare")});
					auto Compare = [&P](FString Name, FString A, FString B, FString Expected)
					{
						const bool bSame = A == Expected && B == Expected;
						Table(P.Main, {Name, A, B, bSame ? TEXT("Exact") : TEXT("Mismatch")}, bSame ? Mint : Rose);
					};
					Compare(TEXT("State"), Sample.DirectState.ToString(), Sample.AdaptiveState.ToString(), Sample.State.ToString());
					Compare(TEXT("Event count"), N(Sample.DirectEvents), N(Sample.AdaptiveEvents), N(Sample.Events.Num()));
					Compare(TEXT("Joints"), N(Sample.DirectJoints), N(Sample.AdaptiveJoints), N(Sample.Pose.Num()));
					Table(P.Main, {TEXT("Strategy"), TEXT("Direct"), Sample.bShared ? TEXT("Shared") : TEXT("Direct"),
						Sample.bFeasible ? TEXT("Feasible") : TEXT("Deficit")}, Sample.bFeasible ? Mint : Gold);
					auto Review = SNew(SVerticalBox);
					const int32 Mismatch = Capture->FirstMismatch;
					Add(Review,Label(Mismatch < 0 ? TEXT("No divergence in recorded signals") :
						TEXT("First divergence · sample ") + N(Mismatch),12,Mismatch < 0 ? Mint : Rose,true));
					Add(Review,Label(Mismatch >= 0 ? Capture->Samples[Mismatch].Difference :
						TEXT("Direct, shared and adaptive replay matched the recorded states, events and joint transforms."),12,Muted),FMargin(0,8,0,6));
					auto Actions = SNew(SHorizontalBox);
					if (bLocal && !C->Preview->Pinned.IsSet())
						Actions->AddSlot().AutoWidth()[ToolAction(TEXT("Inspect comparison time"),"flag",[C,State]()
						{
							if (!State->PreviewTimes.IsValidIndex(State->Frame)) return;
							C->Preview->Scrub(State->PreviewTimes[State->Frame]);
							C->Status = TEXT("Local recording · inspected on the current program timeline");
							C->Rebuild();
						},true)];
					if (bLocal && State->PreviewTimes.Num() == Count && !C->Preview->Pinned.IsSet())
						Actions->AddSlot().AutoWidth()[ToolAction(TEXT("Sample at playhead"),"replay",[C,State,Choose]()
						{
							// Preserve authored order at coincident inputs. The last
							// event at this time is the visible state of the play.
							int32 First = 0, Last = State->PreviewTimes.Num();
							while (First < Last)
							{
								const int32 Mid = First + (Last-First)/2;
								if (State->PreviewTimes[Mid] <= C->Preview->Seconds + 1.e-7) First = Mid+1;
								else Last = Mid;
							}
							Choose(FMath::Max(0,First-1));
						},false)];
					if (Mismatch >= 0)
						Actions->AddSlot().AutoWidth()[ToolAction(TEXT("Inspect first divergence"),"flag",[Choose,Mismatch](){ Choose(Mismatch); },true)];
					Actions->AddSlot().AutoWidth()[ToolAction(TEXT("Compare again"),"replay",[Run](){ Run(false); },false)];
					Add(Review,Actions);
					Add(P.Main,Tile(Review),FMargin(14,14,14,5));
					if (!Sample.Difference.IsEmpty()) Note(P.Main, Sample.Difference, Rose);
					Field(P.Side,TEXT("Strategy"),Sample.bShared ? TEXT("Exact shared") : TEXT("Direct"));
					Field(P.Side, TEXT("Decision"), Sample.Decision.ToString());
				}
				else
				{
					Stats(P.Main, {{TEXT("Samples"),N(Count)}, {TEXT("CPU poses"), MiB(Capture->PoseBytes)}, {TEXT("Evaluate"), Ms(Sample.EvaluateMs)}});
					Note(P.Main, TEXT("Compare ends recording and evaluates the exact captured commands on direct, shared and adaptive CPU paths."));
				}
				Line(P.Main, TEXT("Sample ") + N(State->Frame) + TEXT("  ·  engine frame ") + N(Sample.Frame), Ms(Sample.SourceSeconds * 1000), Blue);
				SampleSelector(P.Main, State->Frame, Count, Choose);
				Sub(P.Main, TEXT("Recorded inputs and dispatch"));
				Table(P.Main, {TEXT("State"), TEXT("Trigger"), TEXT("Tracks"), TEXT("Events")});
				Table(P.Main, {Sample.State.ToString(),Sample.Step.Trigger.ToString(),N(Sample.Tracks.Num()),N(Sample.Events.Num())}, Text);
				if (!State->Frame)
					for (const auto& Input : Capture->InitialInputs) Field(P.Main, Input.Key.ToString(), FString::SanitizeFloat(Input.Value));
				for (const auto& Input : Sample.Step.Inputs) Field(P.Main, Input.Key.ToString(), FString::SanitizeFloat(Input.Value));
				for (const auto& Track : Sample.Tracks) Field(P.Main, Track.State.ToString(), Ms(Track.Seconds * 1000.),Blue);
				for (const auto& Claim : Sample.Claims) Field(P.Main, TEXT("Claim"), Claim.ToString());
				for (const auto& Window : Sample.Windows) Field(P.Main, TEXT("Window"), Window.ToString());
				for (const auto& Event : Sample.Events) Field(P.Main, Event.Id.ToString(), Ms(Event.Seconds * 1000), Mint);
				for (const auto& Contact : Sample.Contacts) Field(P.Main, Contact.Key.ToString(), FString::Printf(TEXT("%.4f cm"), Contact.Value));
				if (Capture->bEnded && Capture->Snapshot) Note(P.Main, Capture->Snapshot->Report);
				Field(P.Side, TEXT("Capture source"), bLocal ? TEXT("Local preview") : TEXT("PIE commands"));
				Field(P.Side, TEXT("Play token"), N(Capture->Token.Serial));
				Field(P.Side, TEXT("Initial state"), Capture->InitialState.ToString());
				if (!Capture->bCompared) Add(P.Side, Button(TEXT("Stop and compare"), [Run]() { Run(false); }, true), FMargin(12, 8));
				P.Group(C, TEXT("Fixture"));
				Add(P.Side, ToolAction(TEXT("Export fixture"),"download",[Run]() { Run(true); },true), FMargin(13,0));
				Note(P.Side, TEXT("Export runs comparison and writes commands, expected signals, diagnostics and pass readings to Saved/ExtendedAnimation."));
			}
			else if (bCanRecord) InspectPose(C,P);
			else
			{
				Stats(P.Main, {{TEXT("Direct · 2 poses"),TEXT("—")}, {TEXT("Shared · 2 poses"),TEXT("—")}, {TEXT("Adaptive · 1 pose"),TEXT("—")}});
				Table(P.Main, {TEXT("Signal"),TEXT("Direct"),TEXT("Adaptive"),TEXT("Compare")});
				for (const TCHAR* Signal : {TEXT("State"), TEXT("Event count"), TEXT("Joints"), TEXT("Strategy")})
					Table(P.Main,{Signal,TEXT("—"),TEXT("—"),TEXT("Awaiting play")},Muted);
				auto Instructions = SNew(SVerticalBox);
				Add(Instructions, Label(Capture ? TEXT("Waiting for the next play") : TEXT("Capture a play"),12,Mint,true));
				auto Tip = Label(TEXT("Start PIE, pin a compatible handle and choose Capture. Start another play on that handle to record its commands."),12,Muted);
				Tip->SetAutoWrapText(true);
				Add(Instructions, Tip, FMargin(0,10,0,7));
				if (C->Program)
					Add(Instructions, Bar({ToolAction(TEXT("Inspect program"),"graph",[C](){ C->Navigate("graph"); },true),
						ToolAction(TEXT("Choose an asset"),"folder",C->Pick,false)}));
				else Add(Instructions, ToolAction(TEXT("Choose an asset"), "folder", C->Pick, true));
				Add(P.Main, Tile(Instructions),FMargin(14));
				Field(P.Side,TEXT("Strategy"),TEXT("CPU scheduler"));
				Field(P.Side,TEXT("Playback"),C->Preview->Pinned.IsSet() ? TEXT("Pinned PIE instance") : TEXT("No instance pinned"));
				Field(P.Side,TEXT("Capture source"),TEXT("PIE commands"));
				Note(P.Side,TEXT("Capture freezes a copy of the program, rig and bank at the time of arming."));
				P.Group(C,TEXT("Fixture"));
				auto Export = ToolAction(TEXT("Export fixture"),"download",[Run](){ Run(true); },true);
				Export->SetEnabled(false);
				Export->SetToolTipText(FText::FromString(TEXT("Record a play before exporting a fixture.")));
				Add(P.Side,Export,FMargin(13,0));
				Note(P.Side,TEXT("Record at least one play to export commands, expected events and measurements as JSON."));
			}
			if (bLocal) Note(P.Side,N(Count) + TEXT(" editor-world samples · CPU only. The timeline shows the current draft."));
			else if (Capture) Note(P.Side, Capture->Status());
			else if (!C->Preview->Status.IsEmpty() && C->Preview->Status != TEXT("Compiled")) Note(P.Side,C->Preview->Status);
			Jump(C, P.Details, "graph", TEXT("State graph"));
			Jump(C, P.Details, "crowd", TEXT("Crowd profiler"));
			return P.Build(C, "replay", TEXT("Replay & compare"));
		}

		static TArray<UEAnimSurfaceComponent*> Surfaces()
		{
			TArray<UEAnimSurfaceComponent*> Cells;
			for (TObjectIterator<UEAnimSurfaceComponent> It; It; ++It)
				if (It->IsRegistered() && It->GetWorld() && It->GetWorld()->WorldType == EWorldType::PIE) Cells.Add(*It);
			Cells.Sort([](const auto& A, const auto& B){ return A.GetPathName() < B.GetPathName(); });
			return Cells;
		}

		static void AttachSurface(FCtx C, UEAnimSurfaceComponent* Target)
		{
			auto State = C->ToolState;
			if (State->Cell.Get() == Target && !State->Cell.IsStale()) return;
			if (C->Preview->TracedSurface.Get() != Target) C->Preview->StopTrace();
			State->Cell = Target;
			if (!State->bRecordedSurface) State->PinnedPass.Reset();
			State->ClearHistory();
			State->Batch = {};
			State->bFrozen = false;
		}

		static void ChooseCell(FCtx C, bool bNext)
		{
			const auto Cells = Surfaces();
			int32 Index = Cells.IndexOfByKey(C->ToolState->Cell.Get());
			if (!bNext && C->Preview->PinnedComponent.IsValid())
				Index = Cells.IndexOfByKey(C->Preview->PinnedComponent->Surface.Get());
			AttachSurface(C,Cells.IsEmpty() ? nullptr : Cells[bNext ? (Index + 1) % Cells.Num() : FMath::Max(Index,0)]);
		}

		static TSharedRef<SWidget> NextCell(FCtx C)
		{
			return SNew(SBox).HeightOverride(28)[SNew(SComboButton).ButtonStyle(ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
				.ToolTipText(FText::FromString(TEXT("Choose a registered PIE surface by world and actor.")))
				.OnGetMenuContent_Lambda([C]()
				{
					FMenuBuilder Menu(true,nullptr);
					const auto Cells = Surfaces();
					if (Cells.IsEmpty())
						Menu.AddMenuEntry(FText::FromString(TEXT("No PIE surface · choose an animation asset")),FText(),FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([C](){ C->Pick(); })));
					else
					{
						Menu.AddMenuEntry(FText::FromString(TEXT("Next surface")),FText(),FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([C](){ ChooseCell(C,true); C->Rebuild(); })));
						Menu.AddMenuSeparator();
						for (auto* Cell : Cells)
						{
							const TWeakObjectPtr<UEAnimSurfaceComponent> WeakCell(Cell);
							Menu.AddMenuEntry(FText::FromString(Cell->GetPathName()),FText(),FSlateIcon(),
								FUIAction(FExecuteAction::CreateLambda([C,WeakCell]()
								{
									if (WeakCell.IsValid() && WeakCell->IsRegistered()) AttachSurface(C,WeakCell.Get());
									C->Rebuild();
								})));
						}
					}
					return Menu.MakeWidget();
				})
				.ButtonContent()[Label(C->ToolState->Cell.IsValid() ? C->ToolState->Cell->GetName() : TEXT("No surface"))]];
		}

		static TSharedRef<STextBlock> Live(TFunction<FString()> Value, int32 Size = 12, uint32 Color = Text)
		{
			return SNew(STextBlock).Font(Font(Size, Size > 12)).ColorAndOpacity(Ink(Color))
				.Text_Lambda([Value]() { return FText::FromString(Value()); });
		}

		class SPlot final : public SLeafWidget
		{
			TSharedPtr<FState> Model;
			TSharedPtr<const Quality::FWorkloadTrace> Workload;
			int32 LastDrawn = INDEX_NONE;
		public:
			SLATE_BEGIN_ARGS(SPlot) {}
			SLATE_END_ARGS()
			void Construct(const FArguments&, TSharedPtr<FState> InState, TSharedPtr<const Quality::FWorkloadTrace> InWorkload)
			{
				Model = InState;
				Workload = InWorkload;
			}
			virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(120, 126); }
			virtual void Tick(const FGeometry&, double, float) override
			{
				if (Workload && LastDrawn != Workload->Costs[0].Num())
				{
					LastDrawn = Workload->Costs[0].Num();
					Invalidate(EInvalidateWidgetReason::Paint);
				}
				if (Model->bFrozen) return;
				double Cost = -1;
				if (Model->Cell.IsValid())
				{
					const auto Values = Model->Cell->ReadSurfaceStats();
					if (Values.Revision == Model->LastRevision || !Values.Revision) return;
					Model->LastRevision = Values.Revision;
					Cost = Values.PackMilliseconds;
				}
				else
				{
					if (Model->Cell.IsStale() || (Model->LastEditorFrame &&
						GFrameCounter - Model->LastEditorFrame < uint64(Model->SampleStride))) return;
					Model->LastEditorFrame = GFrameCounter;
					// No cell selected. These are process-wide engine counters for
					// the editor, separate from PIE batch and surface measurements.
					auto Milliseconds = [](uint32 Cycles)
					{
						return Cycles > 0 ? double(FPlatformTime::ToMilliseconds(Cycles)) : -1.;
					};
					Model->EditorGame = Milliseconds(GGameThreadTime);
					Model->EditorRender = Milliseconds(GRenderThreadTime);
					Model->EditorGPU = Milliseconds(GDynamicRHI && !GUsingNullRHI ? RHIGetGPUFrameCycles() : 0);
					Cost = Model->EditorGame;
					if (Cost < 0 && Model->EditorGPU < 0) return;
					if (Model->GPUHistory.Num() >= Model->SampleLimit) Model->GPUHistory.RemoveAt(0, 1, EAllowShrinking::No);
					Model->GPUHistory.Add(Model->EditorGPU);
				}
				if (Model->History.Num() >= (Model->Cell.IsValid() ? 240 : Model->SampleLimit)) Model->History.RemoveAt(0, 1, EAllowShrinking::No);
				Model->History.Add(Cost);
				Invalidate(EInvalidateWidgetReason::Paint);
			}
			virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out,
				int32 Layer, const FWidgetStyle&, bool) const override
			{
				const FVector2f Size(G.GetLocalSize());
				for (int32 i = 1; i < 4; ++i)
				{
					// Snap the grid to the plot, independent of trace antialiasing.
					const float Y = FMath::RoundToFloat(Size.Y * i / 4.f);
					auto Rule = [&](float At, uint32 Color)
					{
						FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(Size.X,1.f),
							FSlateLayoutTransform(FVector2f(0,At))), FAppStyle::GetBrush("WhiteBrush"), ESlateDrawEffect::None, Ink(Color));
					};
					Rule(Y,0x3a4350);
					if (i <= 2) Rule(Y-1.f,i == 2 ? 0x282d36 : 0x2e343e);
					if (i >= 2) Rule(Y+1.f,i == 2 ? 0x282d36 : 0x2e343e);
				}
				const auto& Values = Workload ? Workload->Costs[Workload->Peer()] : Model->History;
				const auto& Other = Workload ? Workload->Costs[0] : Model->GPUHistory;
				if (Values.Num() < 2) return Layer;
				const int32 Start = Workload ? Values.Num()-Workload->Window() : 0;
				// Use a common zero-based time scale. Keep room above and
				// below both traces so small readings clear the chart labels.
				double Peak = UE_SMALL_NUMBER;
				for (int32 i = Start; i < Values.Num(); ++i) Peak = FMath::Max(Peak,Values[i]);
				for (int32 i = Start; i < Other.Num(); ++i) Peak = FMath::Max(Peak,Other[i]);
				auto DrawSeries = [&](const TArray<double>& Series, uint32 Color)
				{
					if (Series.Num()-Start < 2) return;
					TArray<FVector2f> Points;
					auto Flush = [&]()
					{
						if (Points.Num() > 1) FSlateDrawElement::MakeLines(Out, Layer+1, G.ToPaintGeometry(), MoveTemp(Points),
							ESlateDrawEffect::None, Ink(Color), true, Workload ? 3.f : 2.f);
						Points.Reset();
					};
					for (int32 i = Start; i < Series.Num(); ++i)
					{
						if (Series[i] < 0) { Flush(); continue; }
						Points.Emplace(Size.X*(i-Start)/(Series.Num()-Start-1), Size.Y * (.9f - .78f*float(Series[i]/Peak)));
					}
					Flush();
				};
				DrawSeries(Other,0x57d6bd);
				DrawSeries(Values,0x79a8ff);
				return Layer+1;
			}
		};

		static UWorld* PlaybackWorld(FCtx C)
		{
			if (C->ToolState->Cell.IsValid()) return C->ToolState->Cell->GetWorld();
			if (C->Preview->PinnedWorld.IsValid()) return C->Preview->PinnedWorld->GetWorld();
			return GEditor ? GEditor->PlayWorld.Get() : nullptr;
		}

		static void Measure(FCtx C)
		{
			auto State = C->ToolState;
			auto& Batch = State->Batch;
			Batch = {};
			UWorld* World = PlaybackWorld(C);
			auto* Subsystem = World && World->WorldType == EWorldType::PIE ? World->GetSubsystem<UEAnimSubsystem>() : nullptr;
			TArray<FEAnimHandle> Handles;
			if (Subsystem) Subsystem->ListHandles(Handles);
			Handles.RemoveAll([Subsystem](const FEAnimHandle& H)
			{
				const auto* Runtime = Subsystem->Inspect(H);
				return !Runtime || !Runtime->GetProgram();
			});
			const bool bLocal = !World && C->bValid && C->Preview->Program && !C->Preview->Pinned.IsSet();
			if (bLocal || !Handles.IsEmpty())
			{
				// Local poses are repeated evaluations of the current preview
				// player. Never register them as actors, PIE handles or GPU data.
				Batch.bPreview = bLocal;
				Batch.Count = bLocal ? State->PoseCount : Handles.Num();
				if (bLocal)
				{
					Batch.Playhead = C->Preview->Seconds;
					Batch.Program = C->Preview->Program.Get();
				}
				auto Evaluate = [&](TArray<TArray<FTransform>>& Poses, bool bShare)
				{
					if (!bLocal) return Subsystem->EvaluateBatch(Handles,Poses,bShare);
					FEAnimPoseCache Cache;
					Poses.Reserve(Batch.Count);
					int32 Completed = 0;
					for (int32 i = 0; i < Batch.Count; ++i)
						if (C->Preview->Player.Evaluate(Poses.AddDefaulted_GetRef(),bShare ? &Cache : nullptr)) ++Completed;
					return Completed;
				};
				TArray<TArray<FTransform>> Direct, Shared;
				const double Begin = FPlatformTime::Seconds();
				const int32 A = Evaluate(Direct,false);
				const double Middle = FPlatformTime::Seconds();
				const int32 B = Evaluate(Shared,true);
				Batch.Direct = 1000. * (Middle - Begin);
				Batch.Shared = 1000. * (FPlatformTime::Seconds() - Middle);
				Batch.bMatch = A == Batch.Count && B == A && Direct.Num() == A && Shared.Num() == B;
				for (int32 i = 0; Batch.bMatch && i < Direct.Num(); ++i)
				{
					Batch.bMatch = Direct[i].Num() == Shared[i].Num();
					for (int32 j = 0; Batch.bMatch && j < Direct[i].Num(); ++j)
						Batch.bMatch = Direct[i][j].Equals(Shared[i][j], 1.e-5);
				}

				// Price the same immutable set of handles just measured. This
				// observation does not change the running world's sharing policy.
				FEAnimMeasurements Trial;
				Trial.Revision = (bLocal ? C->Preview->Source : World->GetPathName()) + TEXT("_") + N(GFrameCounter);
				Trial.Population = Batch.Count;
				Trial.Direct.Name = TEXT("Direct");
				Trial.Shared.Name = TEXT("ExactShared");
				Trial.Direct.bAvailable = A == Batch.Count;
				Trial.Shared.bAvailable = B == Batch.Count;
				Trial.Shared.bAccurate = Batch.bMatch;
				Trial.Direct.Cost.Game = Batch.Direct;
				Trial.Shared.Cost.Game = Batch.Shared;
				const auto* Limits = C->Quality ? C->Quality : GetDefault<UEAnimQualityProfile>();
				FEAnimScheduler Observer;
				const auto Plan = Observer.Select(Trial,Trial.Revision,Batch.Count,*Limits,true);
				Batch.bFeasible = Plan.bMeasured && !Plan.Decision.Indices.IsEmpty();
				Batch.bShared = Plan.bPredictedShared;
				Batch.Decision = Batch.bFeasible ? (Batch.bShared ? TEXT("Exact shared") : TEXT("Direct")) : Plan.Reason.ToString();
			}
			else if (World) C->Status = TEXT("No bound playback handles in the PIE world.");
			else { C->Pick(); return; }
			C->Rebuild();
		}

		static TSharedRef<SWidget> Crowd(FCtx C)
		{
			FPage P;
			auto State = C->ToolState;
			if (!State->Cell.IsValid()) ChooseCell(C, false);
			const auto Cell = State->Cell;
			const bool bLocal = !PlaybackWorld(C);
			const bool bLoad = bLocal && C->Quality && C->bValid && C->Preview->Program && !C->Preview->Pinned.IsSet();
			auto TraceActions = Bar({ToolAction(State->bFrozen ? TEXT("Resume") : TEXT("Freeze"),State->bFrozen ? "play" : "pause",
				[C,State](){ State->bFrozen = !State->bFrozen; C->Rebuild(); },false),
				ToolAction(TEXT("Reset trace"),"replay",[C, State]() { State->ClearHistory(); C->Rebuild(); },true)});
			if (!bLoad) Line(P.Main,Cell.IsValid() ? TEXT("PIE surface submission  ·  selected cell") : TEXT("Editor frame timings  ·  all systems, no PIE surface selected"),
				Cell.IsValid() ? Cell->GetName() : TEXT("Editor"), Mint, "info");
			if (bLoad)
			{
				Quality::CrowdLoad(C,P.Main,P.Details);
				P.Actions = Quality::LoadActions(C);
			}
			else
			{
				P.Actions = TraceActions;
				auto Strip = SNew(SHorizontalBox);
				auto Meter = [Strip, Cell](FString Key, TFunction<FString(const FEAnimSurfaceStats&)> Read, uint32 Color = Text)
				{
					Card(Strip,Key,Live([Cell, Read]() -> FString { return Cell.IsValid() ? Read(Cell->ReadSurfaceStats()) : FString(TEXT("—")); },23,Color));
				};
				if (Cell.IsValid())
				{
					Meter(TEXT("Instances"), [](const auto& V) { return N(V.Instances); });
					Meter(TEXT("Private poses"), [](const auto& V) { return N(V.PrivatePoses); });
					Meter(TEXT("Pose demand"), [](const auto& V) { return N(V.Poses); },Mint);
					Meter(TEXT("Pack · CPU"), [](const auto& V) { return Ms(V.PackMilliseconds); });
				}
				else
				{
					auto FrameMeter = [State,Strip](FString Caption, double FState::*Member, uint32 Color)
					{
						Card(Strip,Caption,SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth()[Live([State,Member]()->FString
							{
								const double Value = State.Get()->*Member;
								if (Value < 0) return TEXT("—");
								return Value < .01 ? FString(TEXT("<0.01")) : FString::Printf(TEXT("%.2f"),Value);
							},23,Color)]
							+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(6,0,0,4)[Label(TEXT("ms"),12,Muted)]);
					};
					FrameMeter(TEXT("Game thread"),&FState::EditorGame,Text);
					FrameMeter(TEXT("Render thread"),&FState::EditorRender,Text);
					FrameMeter(TEXT("GPU"),&FState::EditorGPU,Mint);
					Card(Strip,TEXT("Observed frames"),Live([State](){return N(State->History.Num());},23,Text));
				}
				Add(P.Main, Strip, FMargin(8,14));
			}
			const auto Trace = bLoad ? Quality::WorkloadTrace(C) : TSharedPtr<const Quality::FWorkloadTrace>();
			const auto Workload = State->bEditorTrace ? TSharedPtr<const Quality::FWorkloadTrace>() : Trace;
			const FString TraceTitle = Workload ?
				FString::Printf(TEXT("CPU evaluation  ·  %d %s per sample"),Workload->GroupSize,Workload->GroupSize == 1 ? TEXT("pose") : TEXT("poses")) :
				Cell.IsValid() ? TEXT("Surface packet history") : TEXT("Editor frame history");
			const FString Secondary = Workload ? (Workload->Peer() == 2 ? TEXT("Hybrid") : TEXT("Shared")) : Cell.IsValid() ? TEXT("Pack CPU") : TEXT("CPU");
			auto Chart = SNew(SVerticalBox);
			Add(Chart,SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[Label(TraceTitle,12,Text,true)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Label(Workload ? TEXT("Direct") : Cell.IsValid() ? TEXT("") : TEXT("GPU"),12,0x57d6bd)]
				+ SHorizontalBox::Slot().AutoWidth()[Label(Secondary,12,0x79a8ff)]);
			Add(Chart,SNew(SBox).HeightOverride(180)[SNew(SPlot, State, Workload)],FMargin(5,2));
			Add(Chart, SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)[Live([State,Workload,Secondary]() -> FString
				{
					const auto& Source = Workload ? Workload->Costs[Workload->Peer()] : State->History;
					TArray<double> Data;
					if (Workload && Workload->Window() > 0) Data.Append(Source.GetData()+Source.Num()-Workload->Window(),Workload->Window());
					else Data = Source;
					Data.RemoveAll([](double Cost){ return Cost < 0; });
					if (Data.IsEmpty()) return Workload ? TEXT("Measuring synchronized batches…") :
						State->Cell.IsValid() ? TEXT("Waiting for new PIE surface packets.") : TEXT("Waiting for editor CPU timing.");
					Data.Sort();
					return Secondary + TEXT(" p95  ·  ") + Ms(Data[FMath::CeilToInt(.95 * Data.Num())-1]) + TEXT("        p99  ·  ") +
						Ms(Data[FMath::CeilToInt(.99 * Data.Num())-1]) + TEXT("        Peak  ·  ") + Ms(Data.Last());
				}, 12, Muted)]
				+ SHorizontalBox::Slot().AutoWidth()[Live([State,Workload]()
				{
					return Workload ? TEXT("Latest samples  ·  ") + N(Workload->Window()) :
						TEXT("Samples  ·  ") + N(State->History.Num());
				},12,Muted)]);
			Add(P.Main,SNew(SBox).HeightOverride(244)[Tile(Chart)],FMargin(14));
			if (bLoad)
			{
				Quality::CrowdCandidates(C,P.Main);
				C->InspectorSections.FindOrAdd("crowd.Trace settings",false);
				P.Group(C,TEXT("Trace settings"));
				if (Trace)
				{
					Property(P.Side,TEXT("Show chart"),ToolAction(Workload ? TEXT("Editor frames") : TEXT("CPU workload"),
						"crowd",[C,State](){ State->bEditorTrace = !State->bEditorTrace; C->Rebuild(); },true));
					if (Workload)
						Property(P.Side,TEXT("Compare with"),ToolAction(Workload->Peer() == 2 ? TEXT("Shared") : TEXT("Hybrid"),
							"replay",[C,Workload](){ Quality::InspectStrategy(C,Workload->Peer() == 2 ? 1 : 2); },true));
				}
				Note(P.Side,TEXT("The controls below affect the editor-wide frame trace only."));
				Add(P.Side,TraceActions,FMargin(5,0));
				Property(P.Side,TEXT("Game thread"),Live([State](){ return State->EditorGame < 0 ? FString(TEXT("—")) : Ms(State->EditorGame); }));
				Property(P.Side,TEXT("Render thread"),Live([State](){ return State->EditorRender < 0 ? FString(TEXT("—")) : Ms(State->EditorRender); }));
				Property(P.Side,TEXT("GPU"),Live([State](){ return State->EditorGPU < 0 ? FString(TEXT("—")) : Ms(State->EditorGPU); }));
			}
			else
			{
				if (State->Batch.bPreview != bLocal || (bLocal && State->Batch.Program.Get() != C->Preview->Program.Get()))
					State->Batch = {};
				Sub(P.Main, TEXT("Candidate comparison"));
				Table(P.Main, {TEXT("Strategy"), TEXT("CPU · ms"), TEXT("GPU · ms"), bLocal ? TEXT("Poses") : TEXT("Handles"), TEXT("Decision")},0,{},EGrid::Candidates);
				const auto& B = State->Batch;
				Table(P.Main, {TEXT("Direct"), B.Count ? Ms(B.Direct) : TEXT("—"), TEXT("—"), B.Count ? N(B.Count) : TEXT("—"),
					B.Count ? TEXT("Reference") : TEXT("Pending")}, B.Count ? Blue : Muted, {}, EGrid::Candidates);
				Table(P.Main, {TEXT("Exact shared"), B.Count ? Ms(B.Shared) : TEXT("—"), TEXT("—"), B.Count ? N(B.Count) : TEXT("—"),
					!B.Count ? TEXT("Pending") : B.bMatch ? TEXT("Match") : TEXT("Failed")}, !B.Count ? Muted : B.bMatch ? Mint : Rose,{},EGrid::Candidates);
				Table(P.Main, {bLocal ? C->Preview->Program && C->bValid ? TEXT("Compare preview") : TEXT("Choose program") :
					TEXT("Compare PIE handles"), B.bFeasible ? Ms(B.bShared ? B.Shared : B.Direct) : TEXT("—"),
					TEXT("—"), B.Count ? N(B.Count) : TEXT("—"), B.Count ? B.Decision : TEXT("Run comparison")},
					B.Count && !B.bFeasible ? Gold : Mint, [C](){ Measure(C); }, EGrid::Candidates, true);
				if (bLocal)
					Note(P.Main, B.Count ? TEXT("Current program · ") + N(B.Count) + TEXT(" CPU evaluations per strategy at ") + Ms(B.Playhead*1000.) +
						TEXT(". Editor frame timings include all systems.") : TEXT("Compare a batch of poses at the preview playhead. Editor frame timings include all systems."),0xacb6c5,22);
				else Note(P.Main, TEXT("Compare PIE handles measures all bound handles in the selected world. Surface packet timings apply only to the selected cell."),0xacb6c5,22);
				Header(P.Details,"crowd",TEXT("Crowd sweep"),Cell.IsValid() ? TEXT("Budget preview · PIE") : TEXT("Editor baseline"));
				P.Group(C, TEXT("Population"));
			}
			Property(P.Side,TEXT("Surface"),NextCell(C));
			if (Cell.IsValid())
			{
				Property(P.Side,TEXT("Instances"),Live([Cell]()->FString { return Cell.IsValid() ? N(Cell->ReadSurfaceStats().Instances) : TEXT("—"); }));
				Property(P.Side,TEXT("Private poses"),Live([Cell]()->FString { return Cell.IsValid() ? N(Cell->ReadSurfaceStats().PrivatePoses) : TEXT("—"); }));
			}
			else
			{
				auto Control = [C,State](int32 FState::*Member, int32 Low, int32 High, FString Hint)
				{
					const bool bCount=Member==&FState::PoseCount;
					return SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
						[IntegerSlider(State.Get()->*Member,Low,High,[State,Member,bCount](int32 Next)
						{
							if (Next==State.Get()->*Member) return;
							State.Get()->*Member=Next;
							if (bCount) State->Batch={};
							else State->ClearHistory();
						},[C,bCount]{ if (bCount) C->Rebuild(); },Hint)]
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
							[SNew(SBox).WidthOverride(36).HAlign(HAlign_Right)[Live([State,Member](){ return N(State.Get()->*Member); },12,Mint)]];
				};
				if (!bLoad && bLocal && C->Preview->Program && C->bValid)
				{
					Property(P.Side,TEXT("Preview poses"),Control(&FState::PoseCount,2,32,TEXT("Poses per CPU evaluation strategy. Choose Compare preview to measure.")));
				}
				Property(P.Side,TEXT("History"),Control(&FState::SampleLimit,30,240,TEXT("Editor samples to retain. Changing this resets the trace.")));
				Property(P.Side,TEXT("Frame stride"),Control(&FState::SampleStride,1,12,TEXT("Editor frames per sample. Changing this resets the trace.")));
			}
			Note(P.Side, Cell.IsValid() ? Cell->GetPathName() : TEXT("Start PIE and select a surface to measure up to 240 packet revisions."));
			if (bLoad)
			{
				Jump(C,P.Details,"render",TEXT("Renderer & pages"));
				return Quality::WithWorkload(C,P.Build(C,"crowd",TEXT("Crowd profiler")));
			}
			P.Group(C, TEXT("Resource limits"));
			if (C->Quality) Quality::BudgetFields(P.Side,C);
			else Note(P.Side, TEXT("Select a quality profile to view timing and memory limits."));
			Jump(C, P.Details, "profile", TEXT("Quality profile"));
			Jump(C, P.Details, "replay", TEXT("Replay & compare"));
			Jump(C, P.Details, "render", TEXT("Renderer & pages"));
			return P.Build(C, "crowd", TEXT("Crowd profiler"));
		}

		static FString TraceViewName(FState::ETraceView View)
		{
			using EView = FState::ETraceView;
			switch (View)
			{
			case EView::Scene: return TEXT("Scene views");
			case EView::Capture: return TEXT("Capture views");
			case EView::History: return TEXT("Previous reads");
			case EView::CameraCuts: return TEXT("Camera cuts");
			case EView::Unverified: return TEXT("Unverified");
			default: return TEXT("All passes");
			}
		}

		static TSharedRef<SWidget> TraceViewPicker(FCtx C)
		{
			using EView = FState::ETraceView;
			auto State = C->ToolState;
			return SNew(SBox).HeightOverride(28)[SNew(SComboButton).ButtonStyle(ChoiceStyle())
				.ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
				.OnGetMenuContent_Lambda([C,State]()
				{
					FMenuBuilder Menu(true,nullptr);
					for (EView View : {EView::All,EView::Scene,EView::Capture,EView::History,EView::CameraCuts,EView::Unverified})
						Menu.AddMenuEntry(FText::FromString(TraceViewName(View)),FText(),FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([C,State,View]()
							{
								State->TraceView = View;
								State->PinnedPass.Reset();
								C->Rebuild();
							})));
					return Menu.MakeWidget();
				}).ButtonContent()[Label(TraceViewName(State->TraceView))]];
		}

		static TSharedRef<SWidget> Renderer(FCtx C)
		{
			FPage P;
			auto State = C->ToolState;
			if (!State->Cell.IsValid()) ChooseCell(C, false);
			auto Cell = State->Cell;
			// A recorded surface is tied to one play sample and survives PIE teardown.
			// Do not consult the current world for any of the captured readback fields.
			const auto Capture = C->Capture;
			const auto* Recorded = Capture && State->bRecordedSurface && Capture->Samples.IsValidIndex(State->Frame) &&
				Capture->Samples[State->Frame].bSurface ? &Capture->Samples[State->Frame] : nullptr;
			const int32 FirstSurface = Capture ? Capture->Samples.IndexOfByPredicate([](const auto& Sample){ return Sample.bSurface; }) : INDEX_NONE;
			if (State->bRecordedSurface && !Recorded) State->PinnedPass.Reset();
			State->bRecordedSurface = Recorded != nullptr;
			const bool bTracing = Cell.IsValid() && C->Preview->TracedSurface == Cell;
			auto ToggleTrace = [C, Cell, bTracing]()
			{
				C->Preview->StopTrace();
				if (!bTracing && Cell.IsValid())
				{
					C->Preview->TracedSurface = Cell;
					C->Preview->bOwnsTrace = !Cell->bTracePasses;
					if (!Cell->bTracePasses)
					{
						Cell->bTracePasses = true;
						if (Cell->IsRegistered()) Cell->MarkRenderStateDirty();
					}
				}
				C->Rebuild();
			};
			const auto Stats = Recorded ? Recorded->Surface : Cell.IsValid() ? Cell->ReadSurfaceStats() : FEAnimSurfaceStats{};
			const auto Pages = Recorded ? Recorded->Pages : Cell.IsValid() ? Cell->ReadPageStats() : FEAnimPageStats{};
			TArray<FEAnimPassTrace> Passes;
			if (Recorded) Passes = Recorded->Passes;
			else if (Cell.IsValid()) Cell->ReadPasses(Passes);
			const bool bObserved = Recorded || Cell.IsValid();
			const int32 TotalPasses = Passes.Num();
			Passes.RemoveAll([View=State->TraceView](const FEAnimPassTrace& Pass)
			{
				using EView = FState::ETraceView;
				switch (View)
				{
				case EView::Scene: return Pass.bCapture;
				case EView::Capture: return !Pass.bCapture;
				case EView::History: return !Pass.bReadsPrevious;
				case EView::CameraCuts: return !Pass.bCameraCut;
				case EView::Unverified: return Pass.bVerified;
				default: return false;
				}
			});
			const FString SurfaceName = Recorded ? TEXT("Recorded sample ") + N(State->Frame) : Cell.IsValid() ? Cell->GetName() : TEXT("PIE surface");
			Line(P.Main, bObserved ? SurfaceName + TEXT("  ·  revision ") + N(Stats.Revision) : SurfaceName,
				Stats.Revision ? Stats.bFallback ? TEXT("Fallback") : Stats.bPaged ? TEXT("Paged") : TEXT("Full bank") :
				bObserved ? TEXT("No submission") : TEXT("Not attached"), !Stats.Revision || Stats.bFallback ? Gold : Mint);
			Sub(P.Main, TEXT("Pass reads"));
			Table(P.Main, {TEXT("View / pass"), TEXT("Current"), TEXT("Previous"), TEXT("Output")},0,{},EGrid::Pass);
			const int32 Start = FMath::Max(0, Passes.Num() - 16);
			if (Passes.IsEmpty() && TotalPasses)
				Note(P.Main,TEXT("No retained pass matches the selected filter."));
			else if (Passes.IsEmpty())
			{
				// These are trace channels, not reported passes. Never infer an epoch from
				// the latest CPU packet while a view readback is still outstanding.
				for (const TCHAR* Channel : {TEXT("Capture views"), TEXT("Scene views"), TEXT("Camera cuts"), TEXT("Previous positions")})
					Table(P.Main,{Channel,TEXT("—"),TEXT("—"),TEXT("No trace")},Muted,{},EGrid::Pass);
				Table(P.Main,{TEXT("Surface packet"),Stats.Revision ? N(Stats.Revision) : TEXT("—"),TEXT("—"),
					Stats.Revision ? TEXT("Submitted") : TEXT("No trace")}, Stats.Revision ? Mint : Muted,{},EGrid::Pass);
			}
			for (int32 i = Passes.Num() - 1; i >= Start; --i)
			{
				const auto& Pass = Passes[i];
				const FString View = Pass.bCapture ? TEXT("Capture ") : TEXT("Scene ");
				Table(P.Main, {View + N(Pass.ViewKey) + TEXT(" · ") + Pass.Shader.ToString(), N(Pass.Epoch) + TEXT(" / ") + N(Pass.Revision),
					Pass.bReadsPrevious ? N(Pass.PreviousEpoch) + TEXT(" / ") + N(Pass.PreviousRevision) : TEXT("—"),
					Pass.bVerified ? Pass.bCameraCut ? TEXT("Camera cut") : TEXT("Verified") : TEXT("Unverified")}, Pass.bVerified ? Mint : Gold,
					[State,C,Pass]()
					{
						State->PinnedPass = Pass;
						C->Rebuild();
					},EGrid::Pass,State->PinnedPass.IsSet() && State->PinnedPass.GetValue().Serial == Pass.Serial);
			}
			FName BakedTake;
			FString PageName,PageSource;
			if (bObserved)
			{
				Sub(P.Main,TEXT("Page residency"));
				Table(P.Main, {TEXT("State"),TEXT("Pages"),TEXT("Read leases"),TEXT("Count")});
				Table(P.Main, {TEXT("Requested"), N(Pages.Requested), TEXT("Active"), N(Pages.ActiveReads)}, Blue);
				Table(P.Main, {TEXT("Loaded"), N(Pages.Loaded), TEXT("Issued"), N(Pages.Reads)}, Text);
				Table(P.Main, {TEXT("Uploading"), N(Pages.Uploading), TEXT("Released"), N(Pages.Released)}, Text);
				Table(P.Main, {TEXT("Resident"), N(Pages.Resident), TEXT("Conflicts"), N(Pages.TicketConflicts)}, Pages.TicketConflicts ? Rose : Mint);
				Table(P.Main, {TEXT("Retiring"), N(Pages.Retiring), TEXT("Early reads"), N(Pages.PrematureReads)}, Pages.PrematureReads ? Rose : Mint);
				Table(P.Main, {TEXT("Failed"), N(Pages.Failed), TEXT("Discarded uploads"), N(Pages.Discarded)}, Pages.Failed ? Rose : Muted);
				Note(P.Main, TEXT("Page counts and fence completions belong to the shared world pool. Reads show the latest 16 retained pass records."));
			}
			else
			{
				auto* Bank = C->Bank;
				if (State->PageBank.Get() != Bank)
				{
					State->PageBank = Bank;
					State->PageOffset = 0;
					State->InspectedTake = NAME_None;
				}
				const auto* Take = Bank ? Bank->FindTake(State->InspectedTake) : nullptr;
				if (!Take && Bank) Take = Bank->FindTake(C->Preview->Take);
				if (!Take && Bank && Bank->Takes.Num()) Take = &Bank->Takes[0];
				BakedTake = Take ? Take->Id : NAME_None;
				Sub(P.Main, Take ? TEXT("Baked pages · ") + Bank->GetName() : FString(TEXT("Page residency")));
				Table(P.Main,{TEXT("Page"),TEXT("State"),TEXT("Keys"),TEXT("Retention")},0,{},EGrid::Page);
				if (Take && Take->RowsPerPage > 0 && Take->KeyCount > 0)
				{
					const int32 Total = 1 + (Take->KeyCount-1) / Take->RowsPerPage;
					const int32 Offset = State->PageOffset < Total ? State->PageOffset : 0;
					FEAnimKeyAddress Lower, Upper;
					float Blend = 0;
					if (!Take->Addresses(C->Preview->SourceTime(Take->Id),Lower,Upper,Blend)) Lower = Upper = FEAnimKeyAddress{};
					else
					{
						PageName = FString::Printf(TEXT("P%02d"),Lower.Page);
						PageSource = TEXT("Baked take · ") + Take->Id.ToString();
					}
					// Only inspect matching, already loaded page sets. A resolved
					// UObject reference makes no claim about GPU residency.
					const FEAnimPageTable* PageTable = nullptr;
					for (TObjectIterator<UEAnimPageSet> It; It; ++It)
					{
						if (It->Bank.Get() != Bank) continue;
						const auto* Candidate = It->Tables.Find(Take->Id);
						if (Candidate && Candidate->DerivedKey == Take->DerivedKey && Candidate->Pages.Num() == Total)
						{
							PageTable = Candidate;
							break;
						}
					}
					// Keep UI construction bounded even for long clips split into single-row pages.
					const int32 Last = Offset + FMath::Min(24,Total - Offset);
					for (int32 Page = Offset; Page < Last; ++Page)
					{
						const int64 FirstKey = int64(Page)*Take->RowsPerPage;
						const int64 LastKey = FMath::Min<int64>(FirstKey + Take->RowsPerPage - 1,Take->KeyCount - 1);
						const bool bLower = Lower.Page == Page, bUpper = Upper.Page == Page;
						const FString Role = bLower && bUpper ? TEXT("Both keys") : bLower ? TEXT("Lower key") :
							bUpper ? TEXT("Upper key") : TEXT("—");
						FString Status = TEXT("Baked");
						if (PageTable)
						{
							const auto& Ref = PageTable->Pages[Page];
							const auto* Loaded = Ref.Asset.Get();
							Status = !Loaded ? Ref.Asset.IsNull() ? TEXT("Missing asset") : TEXT("Soft reference") :
								Loaded->PageIndex == Page && Loaded->PayloadCRC == Ref.CRC && Loaded->DerivedKey == Take->DerivedKey ?
								TEXT("Asset loaded") : TEXT("Stale asset");
						}
						Table(P.Main,{FString::Printf(TEXT("P%02d"),Page),Status,N(FirstKey) + TEXT(" – ") + N(LastKey),Role},
							Text,[C,Id=Take->Id, FirstKey]()
							{
								C->Navigate("bank");
								C->Select("Takes",Id);
								const auto* Selected = C->Bank ? C->Bank->FindTake(Id) : nullptr;
								if (Selected && Selected->Intervals > 0 && !C->Preview->Pinned.IsSet())
									C->Preview->Scrub(double(FirstKey)*Selected->Duration/Selected->Intervals);
							},EGrid::Page,bLower || bUpper);
					}
					if (Offset > 0) Add(P.Main,Button(TEXT("Previous pages"),[C,State,Offset](){ State->PageOffset = FMath::Max(Offset-24,0); C->Rebuild(); }));
					if (Last < Total) Add(P.Main,Button(TEXT("Next pages"),[C,State,Last](){ State->PageOffset = Last; C->Rebuild(); }));
					if (Lower.Page != INDEX_NONE)
					{
						auto KeyRow = [&](const TCHAR* Name, const FEAnimKeyAddress& Key, float Weight)
						{
							const int64 Address = int64(Key.Page) * Take->RowsPerPage + Key.Row;
							Table(P.Main,{Name,FString::Printf(TEXT("P%02d · row %d"),Key.Page,Key.Row),N(Address),
								FString::Printf(TEXT("%.1f%% weight"),Weight*100.f)},Text,
								[C,State,Page=Key.Page](){ State->PageOffset = (Page/24)*24; C->Rebuild(); },EGrid::Page);
						};
						KeyRow(TEXT("Lower key"),Lower,1.f - Blend);
						KeyRow(TEXT("Upper key"),Upper,Blend);
					}
				}
				else Note(P.Main, TEXT("Open a baked motion bank for logical key addresses, or start PIE with a paged surface."));
			}
			Header(P.Details,"render",bObserved ? SurfaceName : PageName.IsEmpty() ? TEXT("Surface capture") : PageName,
				bObserved ? TEXT("Revision ") + N(Stats.Revision) : PageSource.IsEmpty() ? FString(TEXT("Waiting for PIE")) : PageSource);
			P.Group(C,TEXT("Capture"));
			if (bObserved) Property(P.Side,TEXT("Filter"),TraceViewPicker(C));
			if (FirstSurface != INDEX_NONE)
			{
				Property(P.Side,TEXT("Source"),ToolAction(Recorded ? TEXT("Return to live") : TEXT("Use recording"), "replay",[State,C,Capture,FirstSurface]()
				{
					State->PinnedPass.Reset();
					State->bRecordedSurface = !State->bRecordedSurface;
					if (State->bRecordedSurface && (!Capture->Samples.IsValidIndex(State->Frame) || !Capture->Samples[State->Frame].bSurface))
						State->Frame = FirstSurface;
					C->Rebuild();
				},true));
			}
			if (Recorded)
			{
				TArray<int32> Observed;
				for (int32 Index = 0; Index < Capture->Samples.Num(); ++Index)
					if (Capture->Samples[Index].bSurface) Observed.Add(Index);
				SampleSelector(P.Side,Observed.IndexOfByKey(State->Frame),Observed.Num(),[C,State,Observed](int32 Index)
				{
					State->Frame = Observed[Index];
					State->PinnedPass.Reset();
					C->Rebuild();
				});
				Field(P.Side,TEXT("Engine frame"),N(Recorded->Frame));
			}
			else
			{
				Property(P.Side,TEXT("Surface"),NextCell(C));
				auto Trace = ToolAction(bTracing ? TEXT("Detach trace") : TEXT("Trace passes"),"eye",ToggleTrace,true);
				Trace->SetEnabled(Cell.IsValid());
				Trace->SetToolTipText(FText::FromString(TEXT("Attach to a PIE surface to retain pass-specific render records.")));
				if (Cell.IsValid()) Property(P.Side,TEXT("Tracing"),Trace);
				else Field(P.Side,TEXT("Tracing"),TEXT("No surface"),Muted);
				Property(P.Side,TEXT("Snapshot"),ToolAction(TEXT("Read now"),"redo",[C,State,BakedTake]()
				{
					const auto* Take = C->Bank ? C->Bank->FindTake(BakedTake) : nullptr;
					float Blend = 0;
					FEAnimKeyAddress Lower, Upper;
					if (Take && Take->Addresses(C->Preview->SourceTime(BakedTake),Lower,Upper,Blend))
						State->PageOffset = (Lower.Page / 24) * 24;
					C->Rebuild();
				},Cell.IsValid()));
			}
			if (bObserved)
			{
				if (State->PinnedPass.IsSet())
				{
					const auto& Pass = State->PinnedPass.GetValue();
					P.Group(C,TEXT("Pinned pass · ") + N(Pass.Serial));
					Field(P.Side,TEXT("Shader"),Pass.Shader.ToString());
					Field(P.Side,TEXT("View"),N(Pass.ViewKey));
					Field(P.Side,TEXT("Epoch"),N(Pass.Epoch));
					Field(P.Side,TEXT("Revision"),N(Pass.Revision));
					if (Pass.bReadsPrevious) Field(P.Side,TEXT("Previous"),N(Pass.PreviousEpoch) + TEXT(" / ") + N(Pass.PreviousRevision));
					Field(P.Side,TEXT("Instances"),N(Pass.Instances));
					Field(P.Side,TEXT("Poses"),N(Pass.Poses));
					Field(P.Side,TEXT("Triangles"),N(Pass.Triangles));
					Field(P.Side,TEXT("Vertices"),N(Pass.Vertices));
					Field(P.Side,TEXT("Draw"),Pass.bIndirect ? TEXT("Indirect") : TEXT("Direct"));
					Field(P.Side,TEXT("GPU Scene"),Pass.bGPUScene ? TEXT("Yes") : TEXT("No"));
					Field(P.Side,TEXT("Working set"),MiB(Pass.WorkingBytes));
					Add(P.Side,ToolAction(TEXT("Unpin pass"),"close",[C,State](){ State->PinnedPass.Reset(); C->Rebuild(); },true),FMargin(12,5));
				}
				P.Group(C,TEXT("Submission"));
				if (!Recorded) Note(P.Side, Cell->GetPathName());
				Field(P.Side, TEXT("Packing"), Ms(Stats.PackMilliseconds));
				Field(P.Side, TEXT("Upload"), N(Stats.UploadBytes) + TEXT(" B"));
				Field(P.Side, TEXT("Palette"), N(Stats.PaletteBytes) + TEXT(" B"));
				Field(P.Side, TEXT("Reserved"), MiB(Pages.ReservedBytes));
				Field(P.Side, TEXT("Uploads"), N(Pages.Uploaded) + TEXT(" / ") + N(Pages.Issued));
				Field(P.Side, TEXT("Pass records"), N(Passes.Num()) + TEXT(" / ") + N(TotalPasses));
				Field(P.Side, TEXT("Texture"), MiB(Stats.TextureBytes));
				if (!Recorded) Field(P.Side, TEXT("Surface cache"), MiB(Cell->SurfaceCacheBudgetBytes));
			}
			else
			{
				const int32 NumTakes = C->Bank ? C->Bank->Takes.Num() : 0;
				if (NumTakes > 1)
					Property(P.Side,TEXT("Baked take"),SNew(SBox).HeightOverride(28)[SNew(SComboButton).ButtonStyle(ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
						.OnGetMenuContent_Lambda([C,State,BakedTake]()
						{
							FMenuBuilder Menu(true,nullptr);
							if (C->Bank && !C->Bank->Takes.IsEmpty())
							{
								auto SelectTake = [C,State](FName Id)
								{
									State->InspectedTake = Id;
									State->PageOffset = 0;
									C->Rebuild();
								};
								const auto& Takes = C->Bank->Takes;
								const int32 Index = Takes.IndexOfByPredicate([BakedTake](const auto& T){return T.Id == BakedTake;});
								const FName Next = Takes[(Index + 1) % Takes.Num()].Id;
								Menu.AddMenuEntry(FText::FromString(TEXT("Next take")),FText(),FSlateIcon(),
									FUIAction(FExecuteAction::CreateLambda([SelectTake,Next](){ SelectTake(Next); })));
								Menu.AddMenuSeparator();
								for (const auto& Take : Takes)
									Menu.AddMenuEntry(FText::FromName(Take.Id),FText(),FSlateIcon(),
										FUIAction(FExecuteAction::CreateLambda([SelectTake,Id=Take.Id](){ SelectTake(Id); })));
							}
							return Menu.MakeWidget();
						}).ButtonContent()[Label(BakedTake.ToString())]]);
				else if (NumTakes == 1) Field(P.Side,TEXT("Baked take"),C->Bank->Takes[0].Id.ToString());
				else Property(P.Side,TEXT("Motion bank"),ToolAction(TEXT("Choose asset"),"folder",C->Pick,true));
				if (!BakedTake.IsNone())
					Property(P.Side,TEXT("Key read"),Live([C,BakedTake]() -> FString
					{
						const auto* Take = C->Bank ? C->Bank->FindTake(BakedTake) : nullptr;
						FEAnimKeyAddress Lower,Upper;
						float Blend = 0;
						if (!Take || !Take->Addresses(C->Preview->SourceTime(BakedTake),Lower,Upper,Blend)) return TEXT("—");
						return Lower.Page==Upper.Page ? FString::Printf(TEXT("P%02d · %d → %d"),Lower.Page,Lower.Row,Upper.Row) :
							FString::Printf(TEXT("P%02d → P%02d · %.0f%%"),Lower.Page,Upper.Page,Blend*100.f);
					},12,Mint));
				if (C->Preview->Program && !C->Preview->Pinned.IsSet())
					Property(P.Side,TEXT("Page miss"),SNew(SBox).HAlign(HAlign_Left)[SNew(SCheckBox).Style(SwitchStyle())
						.ToolTipText(FText::FromString(TEXT("Hold the last published pose while the clock advances, as a late page upload would. Leaving this screen turns it off.")))
						.IsChecked_Lambda([C]{ return C->Preview->bPageMiss ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([C](ECheckBoxState Value)
						{
							C->Preview->bPageMiss = Value == ECheckBoxState::Checked;
							C->Preview->Evaluate();
							C->Status = C->Preview->bPageMiss ? TEXT("Simulated page miss. The pose holds while the clock advances.") : TEXT("Page uploads resumed.");
						})]);
				Note(P.Side,TEXT("Read now jumps to the current baked page. GPU residency and render passes require a PIE surface."));
			}
			Jump(C, P.Details, "bank", TEXT("Motion bank"));
			Jump(C, P.Details, "valid", TEXT("Validation"));
			return P.Build(C, "render", TEXT("Renderer & pages"));
		}

		static FString Result(EEAnimDelivery Value)
		{
			switch (Value)
			{
			case EEAnimDelivery::Accepted: return TEXT("Accepted");
			case EEAnimDelivery::Stale: return TEXT("Stale");
			case EEAnimDelivery::NeedBaseline: return TEXT("Needs baseline");
			default: return TEXT("Invalid");
			}
		}

		static FString ModeName(FState::EReplayMode Mode)
		{
			switch (Mode)
			{
			case FState::EReplayMode::Loss: return TEXT("Loss");
			case FState::EReplayMode::Duplicate: return TEXT("Duplicate");
			case FState::EReplayMode::Reorder: return TEXT("Reorder");
			case FState::EReplayMode::LateJoin: return TEXT("Late join");
			case FState::EReplayMode::SlotReuse: return TEXT("Slot reuse");
			case FState::EReplayMode::RoleLoss: return TEXT("Role loss");
			default: return TEXT("Delay");
			}
		}

		static FString ModeHelp(FState::EReplayMode Mode)
		{
			switch (Mode)
			{
			case FState::EReplayMode::Loss: return TEXT("The newest update is lost. The observer keeps the revision before it.");
			case FState::EReplayMode::Duplicate: return TEXT("The newest update arrives twice. The observer discards the repeat and never transfers twice.");
			case FState::EReplayMode::Reorder: return TEXT("The two newest updates swap. The observer ignores the older revision.");
			case FState::EReplayMode::LateJoin: return TEXT("The observer joins a running scene. One baseline gives it the current owner.");
			case FState::EReplayMode::SlotReuse: return TEXT("A new scene takes the slot of an ended one and starts at revision one. A late update of the old life is ignored.");
			case FState::EReplayMode::RoleLoss: return TEXT("The host loses the giver and cancels the scene. On the transfer beat, the cancellation wins.");
			default: return TEXT("The observer applies each committed revision after the transport delay.");
			}
		}

		// Losing a role ends the previewed scene too, so the stage and this trial agree.
		static void SetMode(FCtx C,FState::EReplayMode Mode)
		{
			auto State = C->ToolState;
			State->Mode = Mode;
			State->WireTrial.Reset();
			State->WireResult.Reset();
			C->Preview->bLoseRole = Mode == FState::EReplayMode::RoleLoss;
			if (!C->Preview->Pinned.IsSet()) C->Preview->Scrub(C->Preview->Seconds);
			C->Rebuild();
		}

		static void ReplayPackets(FCtx C, bool bSkip)
		{
			auto State = C->ToolState;
			if (!State->Packets.IsValidIndex(State->Packet) || State->bListening) return;
			const auto& Selected = State->Packets[State->Packet];
			const double Cutoff = Selected.Stamp - State->DelayMs / 1000.;
			TArray<int32> Stream;
			for (int32 i = 0; i <= State->Packet; ++i)
			{
				const auto& Packet = State->Packets[i];
				if (Packet.Update.Entity == Selected.Update.Entity && Packet.Endpoint == Selected.Endpoint &&
					Packet.Stamp <= Cutoff) Stream.Add(i);
			}
			// The recorded packet buffer remains immutable. Only the local delivery
			// order changes, using captured wall time for the observer's cutoff.
			if (Stream.Num())
			{
				if (bSkip || State->Mode == FState::EReplayMode::Loss) Stream.Pop();
				else if (State->Mode == FState::EReplayMode::Duplicate)
				{
					const int32 Repeat = Stream.Last();
					Stream.Add(Repeat);
				}
				else if (State->Mode == FState::EReplayMode::Reorder && Stream.Num() > 1)
					Stream.Swap(Stream.Num()-1,Stream.Num()-2);
			}
			if (Stream.IsEmpty())
			{
				State->WireResult = TEXT("No packet has reached this observer at the selected time.");
				C->Rebuild();
				return;
			}
			TArray<TPair<FEAnimSnapshot,bool>> Updates;
			for (int32 i : Stream) Updates.Emplace(State->Packets[i].Update,State->Packets[i].bBaseline);
			if (!bSkip && State->Mode == FState::EReplayMode::LateJoin)
			{
				Updates.RemoveAt(0,Updates.Num()-1);
				Updates[0].Value = true;
			}
			else if (!bSkip && State->Mode == FState::EReplayMode::SlotReuse)
			{
				const auto Old = Updates[0].Key;
				for (auto& Update : Updates) ++Update.Key.Life;
				Updates.Emplace(Old,false);
			}
			else if (!bSkip && State->Mode == FState::EReplayMode::RoleLoss && !Updates.Last().Key.bTerminal)
			{
				auto Lost = Updates.Last().Key;
				++Lost.Revision;
				Lost.bTerminal = true;
				Lost.Windows.Reset();
				Updates.Emplace(MoveTemp(Lost),false);
			}
			TGuardValue<bool> Guard(bStudioWireDiagnostic,true);
			FEAnimReplica Replica;
			int32 Applied = 0, Rejected = 0, Bytes = 0;
			for (const auto& Packet : Updates)
			{
				TArray<uint8> Wire;
				FEAnimSnapshot Decoded;
				if (!Packet.Key.Encode(Wire) || !FEAnimSnapshot::Decode(Wire, Decoded))
				{
					State->WireResult = TEXT("Wire codec rejected revision ") + N(Packet.Key.Revision);
					C->Rebuild();
					return;
				}
				Bytes += Wire.Num();
				auto Delivery = Replica.Receive(Decoded, Packet.Value, FTransform::Identity, [](const FTransform&){});
				if (Delivery == EEAnimDelivery::Accepted) ++Applied;
				else ++Rejected;
			}
			State->WireResult = FString::Printf(TEXT("%d bytes · %d accepted · %d rejected\nOwner %s · revision %lld"),
				Bytes, Applied, Rejected, *Replica.Get().Owner.ToString(), Replica.Get().Revision);
			C->Rebuild();
		}

		static TSharedRef<SWidget> ModePicker(FCtx C)
		{
			auto State = C->ToolState;
			return SNew(SBox).HeightOverride(28)[SNew(SComboButton).ButtonStyle(ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
				.ToolTipText(FText::FromString(TEXT("Apply a delivery rule to the final eligible update during local replay.")))
				.OnGetMenuContent_Lambda([C]()
				{
					FMenuBuilder Menu(true, nullptr);
					for (auto Mode : {FState::EReplayMode::Delay, FState::EReplayMode::Loss, FState::EReplayMode::Duplicate, FState::EReplayMode::Reorder,
						FState::EReplayMode::LateJoin, FState::EReplayMode::SlotReuse, FState::EReplayMode::RoleLoss})
						Menu.AddMenuEntry(FText::FromString(ModeName(Mode)), FText::FromString(ModeHelp(Mode)), FSlateIcon(),
							FUIAction(FExecuteAction::CreateLambda([C, Mode](){ SetMode(C,Mode); })));
					return Menu.MakeWidget();
				})
				.ButtonContent()[Label(ModeName(State->Mode))]];
		}

		static const FEAnimSceneRole* PreviewGiver(FCtx C)
		{
			if (!C->Program) return nullptr;
			return C->Program->Roles.FindByPredicate([&](const FEAnimSceneRole& Role)
			{
				return Role.bRequired || !C->Preview->Omitted.Contains(Role.Id);
			});
		}

		// Exercise admission, authority, serialization and delivery on the
		// authored roles. This diagnostic uses the preview clock only. It never
		// appends to the observed wire stream or advances gameplay entities.
		static void TrialAtPlayhead(FCtx C,bool bNotify = true)
		{
			auto State = C->ToolState;
			State->WireTrial.Reset();
			const auto& Preview = *C->Preview;
			if (!C->bValid || !Preview.Program || Preview.Pinned.IsSet() || State->bListening || !State->Packets.IsEmpty()) return;
			TGuardValue<bool> Guard(bStudioWireDiagnostic,true);
			const auto* Giver = PreviewGiver(C);
			TMap<FName,FGuid> Members;
			TMap<FName,FName> Variants;
			TArray<FName> Roles;
			for (const auto& Role : Preview.Program->Roles)
			{
				if (!Role.bRequired && Preview.Omitted.Contains(Role.Id)) continue;
				Roles.Add(Role.Id);
				Members.Add(Role.Id,FGuid::NewGuid());
				const FName* Offered = Preview.OfferedVariants.Find(Role.Id);
				Variants.Add(Role.Id,Offered ? *Offered : Role.Variant);
			}
			if (!Giver || Roles.Num() < 2)
			{
				C->Status = TEXT("Admit two compatible roles to run the local transfer.");
				return;
			}
			const auto Entity = FGuid::NewGuid();
			FEAnimStage Authority;
			FState::FWireTrial Trial;
			struct FSent { FEAnimSnapshot Update; double At; bool bBaseline; };
			const auto Send = [&Trial](const FEAnimSnapshot& Update,double At,bool bBaseline,TArray<FSent>& Out)
			{
				TArray<uint8> Wire;
				FEAnimSnapshot Decoded;
				if (!Update.Encode(Wire) || !FEAnimSnapshot::Decode(Wire,Decoded)) return false;
				Trial.Bytes += Wire.Num();
				Out.Add({MoveTemp(Decoded),At,bBaseline});
				return true;
			};
			const auto Fail = [&](const TCHAR* Reason){ C->Status = Reason; };
			const double Beat = State->TransferTime.Get(Giver->Beat);
			const bool bReuse = State->Mode == FState::EReplayMode::SlotReuse;
			TArray<FSent> Old, Sent;
			if (bReuse)
			{
				// Play and end one scene in this slot, so its last update is still in flight when the next begins.
				FEAnimSnapshot Ended;
				if (!Authority.Admit(*Preview.Program,Members,Variants,Entity,1,1,Roles[0],Roles[1],Beat).bSuccess ||
					!Authority.AdvanceTo(Entity,0.,false,Ended) || !Send(Ended,0.,true,Old) || !Authority.AdvanceTo(Entity,0.,true,Ended))
					return Fail(TEXT("The authority rejected the scene that held this slot before."));
			}
			const auto Check = Authority.Admit(*Preview.Program,Members,Variants,Entity,bReuse ? 2 : 1,1,Roles[0],Roles[1],Beat);
			if (!Check.bSuccess) { C->Status = Check.ToString(); return; }
			FEAnimReplica Immediate, Delayed;
			const double Time = Trial.At = Preview.Seconds;
			const double Cutoff = Time - State->DelayMs * .001;
			const bool bLate = State->Mode == FState::EReplayMode::LateJoin;
			const double Join = FMath::Clamp(State->JoinAt,0.,Preview.Span);
			TArray<double> Instants{0.};
			for (const double At : {Beat,Cutoff,bLate ? Join : 0.})
				if (At > 0 && At < Time) Instants.AddUnique(At);
			Instants.AddUnique(Time);
			Instants.Sort();
			// The host stops at a cancellation. Skip a transfer that falls on the same instant.
			const auto End = Preview.SceneEnd(Beat);
			const bool bEnded = End && *End <= Time;
			if (bEnded)
			{
				Instants.RemoveAll([Stop=*End](double At){ return At >= Stop; });
				Instants.Add(*End);
			}
			for (int32 i = 0; i < Instants.Num(); ++i)
			{
				const bool bLast = bEnded && i+1 == Instants.Num();
				const bool bAdvanced = bLast && Preview.bLoseRole ? Authority.RemoveMember(Members.FindChecked(Roles[0]),Trial.Host,*End) :
					Authority.AdvanceTo(Entity,Instants[i],bLast,Trial.Host);
				if (!bAdvanced || !Send(Trial.Host,Instants[i],i==0,Sent))
					return Fail(TEXT("The authority or snapshot codec rejected this transfer."));
				if (Immediate.Receive(Sent.Last().Update,i==0,FTransform::Identity,[](const FTransform&){}) != EEAnimDelivery::Accepted)
					return Fail(TEXT("The local replica rejected the authority update."));
			}
			TArray<TPair<FEAnimSnapshot,bool>> Eligible;
			if (bLate)
			{
				// The host answers a join with its newest state. Everything before it never reaches this observer.
				const int32 First = Time < Join ? INDEX_NONE : Sent.FindLastByPredicate([Join](const auto& P){ return P.At <= Join; });
				for (int32 i = First; Sent.IsValidIndex(i); ++i)
					if (i == First || Sent[i].At <= Cutoff) Eligible.Emplace(Sent[i].Update,i == First);
			}
			else for (const auto& Packet : Sent)
				if (Packet.At <= Cutoff) Eligible.Emplace(Packet.Update,Packet.bBaseline);
			if (bReuse)
			{
				Eligible.Insert(TPair<FEAnimSnapshot,bool>(Old[0].Update,true),0);
				if (Eligible.Num() > 1) Eligible.Insert(TPair<FEAnimSnapshot,bool>(Old[0].Update,false),2);
			}
			if (Eligible.Num())
			{
				if (State->Mode == FState::EReplayMode::Loss) Eligible.Pop();
				else if (State->Mode == FState::EReplayMode::Duplicate)
				{
					const auto Copy = Eligible.Last();
					Eligible.Add(Copy);
				}
				else if (State->Mode == FState::EReplayMode::Reorder && Eligible.Num() > 1)
					Eligible.Swap(Eligible.Num()-2,Eligible.Num()-1);
			}
			for (const auto& Packet : Eligible)
			{
				if (Delayed.Receive(Packet.Key,Packet.Value,FTransform::Identity,[](const FTransform&){}) == EEAnimDelivery::Accepted)
					++Trial.Accepted;
				else ++Trial.Rejected;
			}
			Trial.Immediate = Immediate.Get();
			Trial.Delayed = Delayed.Get();
			State->WireTrial = MoveTemp(Trial);
			if (bNotify)
			{
				C->Status = TEXT("Local transfer diagnostic · ") + ModeName(State->Mode);
				C->Rebuild();
			}
		}

		// Refresh only the local delivery rows while the user scrubs. The
		// stage and its Slate controls must keep their input capture.
		class SLocalTransport final : public SCompoundWidget
		{
			TWeakPtr<FStudioContext> Document;
			double LastSample = 0;
			void Draw(FCtx C)
			{
				const auto& Trial = C->ToolState->WireTrial.GetValue();
				const auto Rows = SNew(SVerticalBox);
				const bool bLate = C->ToolState->Mode == FState::EReplayMode::LateJoin;
				auto Endpoint = [Rows,bLate](const FString& Name,const FEAnimSnapshot& Snapshot,const FString& Clock)
				{
					const bool bArrived = Snapshot.Entity.IsValid();
					Table(Rows,{Name,bArrived ? Snapshot.Owner.ToString() : TEXT("—"),bArrived ? Clock : bLate ? TEXT("Waiting to join") : TEXT("Awaiting baseline")},
						bArrived ? Mint : Muted,{},EGrid::Network);
				};
				Endpoint(TEXT("Host"),Trial.Host,TEXT("Authority"));
				Endpoint(TEXT("Replica"),Trial.Immediate,TEXT("Local"));
				Endpoint(TEXT("Observer"),Trial.Delayed,FString::Printf(TEXT("%.0f ms"),Trial.Delayed.Time * 1000.));
				Add(Rows,SNew(SBox).MinDesiredHeight(59).VAlign(VAlign_Center)
					[Label(TEXT("Local wire test · ") + N(Trial.Bytes) + TEXT(" bytes · observer accepted ") +
						N(Trial.Accepted) + TEXT(" · rejected ") + N(Trial.Rejected),12,Muted)],FMargin(14,0));
				Note(Rows,ModeHelp(C->ToolState->Mode));
				Add(Rows,Box(0x353940,Box(Back,SNew(SBox).HeightOverride(39).VAlign(VAlign_Center)
					[SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("Committed transfers"),12,Muted)]
						+ SHorizontalBox::Slot().AutoWidth()[Label(Trial.Host.bCommitted ? TEXT("1") : TEXT("0"),12,Text,true)]],
					FMargin(12,0)),FMargin(0,0,0,1)));
				ChildSlot[Rows];
			}
		public:
			SLATE_BEGIN_ARGS(SLocalTransport) {}
			SLATE_END_ARGS()
			void Construct(const FArguments&,FCtx C) { Document=C; Draw(C); }
			virtual void Tick(const FGeometry&, double Now, float) override
			{
				const auto C = Document.Pin();
				if (!C || C->Screen != "net" || !C->ToolState || !C->ToolState->WireTrial ||
					C->ToolState->bListening || C->Preview->Pinned.IsSet() || Now - LastSample < .12 ||
					C->Preview->Seconds == C->ToolState->WireTrial->At) return;
				LastSample = Now;
				TrialAtPlayhead(C.ToSharedRef(),false);
				if (C->ToolState->WireTrial) Draw(C.ToSharedRef());
				else C->Rebuild();
			}
		};

		static TSharedRef<SWidget> Network(FCtx C)
		{
			FPage P;
			auto State = C->ToolState;
			State->Studio = C;
			if (State->TrialProgram.Get() != C->Preview->Program.Get() || State->TrialProgram.IsStale())
			{
				State->TrialProgram = C->Preview->Program.Get();
				State->TransferTime.Reset();
			}
			// Another page leaves the lost role behind. Take it up again before the trial runs.
			if (const bool bLose = State->Mode == FState::EReplayMode::RoleLoss; C->Preview->bLoseRole != bLose)
			{
				C->Preview->bLoseRole = bLose;
				if (!C->Preview->Pinned.IsSet()) C->Preview->Scrub(C->Preview->Seconds);
			}
			if (!State->bListening && State->Packets.IsEmpty() && C->Preview->Participants.Num() >= 2 && !C->Preview->Pinned.IsSet())
				TrialAtPlayhead(C,false);
			else State->WireTrial.Reset();
			if (!State->Listener.IsValid())
				State->Listener = FEAnimScene::OnObserved().AddSP(State.ToSharedRef(), &FState::Observe);
			auto Record = [C, State]()
			{
				if (!State->bListening)
				{
					State->Packets.Reset();
					State->WireTrial.Reset();
					State->WireResult.Reset();
					State->Packet = 0;
				}
				State->bListening = !State->bListening;
				C->Rebuild();
			};
			auto InspectBeat = [C, State]()
			{
				if (!State->bListening && State->Packets.IsValidIndex(State->Packet))
				{
					const auto& Selected = State->Packets[State->Packet].Update;
					for (int32 Index = 0; Index < State->Packets.Num(); ++Index)
					{
						const auto& Candidate = State->Packets[Index].Update;
						if (Candidate.Entity != Selected.Entity || Candidate.Life != Selected.Life || Candidate.Serial != Selected.Serial ||
							Candidate.Time < Selected.Beat) continue;
						State->Packet = Index;
						State->WireResult.Reset();
						C->Rebuild();
						return;
					}
					C->Status = TEXT("Transfer beat was not reached in this capture.");
					return;
				}
				const auto* Giver = PreviewGiver(C);
				if (!Giver) { C->Navigate("scene"); return; }
				if (!C->Preview->Pinned.IsSet())
				{
					C->Preview->Scrub(State->TransferTime.Get(Giver->Beat));
					if (!State->bListening) TrialAtPlayhead(C);
				}
			};
			P.Actions = ToolAction(TEXT("Go to beat"), "flag", InspectBeat, false);
			P.View = C->MakeStage();
			Add(P.Main,Box(0x353940,Box(Back,SNew(SBox).HeightOverride(39).VAlign(VAlign_Center)
				[SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1)[Live([State](){ return State->WireTrial ? FString::Printf(TEXT("Local · %.0f ms"),State->WireTrial->At*1000.) :
						N(State->Packets.Num()) +
						(State->bListening ? State->Packets.Num() == 1024 ? TEXT(" packets · full, press Stop") : TEXT(" packets · recording") : TEXT(" packets")); })]
					+ SHorizontalBox::Slot().AutoWidth()[Live([State]()->FString
					{
						if (State->WireTrial)
						{
							const auto& Host = State->WireTrial->Host;
							return (Host.bTerminal ? TEXT("Cancelled · life ") : TEXT("Life ")) + N(Host.Life) + TEXT(" · r") + N(Host.Revision);
						}
						if (!State->Packets.IsValidIndex(State->Packet)) return TEXT("No active stream");
						const auto& S = State->Packets[State->Packet].Update;
						return TEXT("Life ") + N(S.Life) + TEXT(" · r") + N(S.Revision);
					},11,Muted)]], FMargin(12,0)),FMargin(0,0,0,1)));
			Table(P.Main, {TEXT("Endpoint"), TEXT("Owner"), TEXT("Clock")},0,{},EGrid::Network);
			Header(P.Details,"net",TEXT("Snapshot replay"),(State->WireTrial ? TEXT("Local wire test · v") : TEXT("Wire schema · v")) + N(FEAnimSnapshot::Schema));
			P.Group(C,TEXT("Transport"));
			Property(P.Side,TEXT("Fault"),ModePicker(C));
			Property(P.Side,TEXT("Delay · ms"),SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[IntegerSlider(FMath::RoundToInt(State->DelayMs),0,300,[State](int32 Delay)
					{
						State->DelayMs = float(Delay);
						State->WireResult.Reset();
					},[C](){ C->Rebuild(); },TEXT("Delay delivery to the diagnostic observer in milliseconds."))]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[SNew(SBox).WidthOverride(36).HAlign(HAlign_Right)[Live([State](){ return N(FMath::RoundToInt(State->DelayMs)); },12,Mint)]],0x1e2126,13,true);
			if (State->Mode == FState::EReplayMode::LateJoin)
				Property(P.Side,TEXT("Join · ms"),SNew(SBox).HeightOverride(27)
					[SNew(SNumericEntryBox<double>).Font(Font()).EditableTextBoxStyle(EntryStyle()).MinFractionalDigits(0).MinValue(0.)
						.MaxValue(C->Preview->Span * 1000.).Value(TOptional<double>(State->JoinAt * 1000.))
						.ToolTipText(FText::FromString(TEXT("When the observer joins, in milliseconds on the scene clock.")))
						.OnValueCommitted_Lambda([C,State](double Value,ETextCommit::Type)
						{
							if (!FMath::IsFinite(Value)) return;
							State->JoinAt = FMath::Clamp(Value*.001,0.,C->Preview->Span);
							C->Rebuild();
						})]);
			auto RecordAction = ToolAction(State->bListening ? TEXT("Stop") : TEXT("Record PIE"),"replay",Record,false);
			if (!State->Packets.IsEmpty() && !State->bListening)
			{
				const auto& Packet = State->Packets[State->Packet];
				const auto& Update = Packet.Update;
				TArray<UPTRINT> Endpoints;
				for (int32 i = State->Packet; i >= 0; --i)
				{
					const auto& Other = State->Packets[i];
					const auto& Value = Other.Update;
					if (Value.Entity != Update.Entity || Value.Life != Update.Life || Value.Serial != Update.Serial ||
						Other.Result != EEAnimDelivery::Accepted || Endpoints.Contains(Other.Endpoint)) continue;
					Endpoints.Add(Other.Endpoint);
					Table(P.Main, {Other.Endpoint ? TEXT("Replica ") + N(Endpoints.Num()) : TEXT("Host"),
						Value.Owner.ToString(), Ms(Value.Time * 1000)}, Other.Endpoint ? Blue : Mint,{},EGrid::Network);
				}
				Line(P.Main, TEXT("Packet ") + N(State->Packet) + TEXT("  ·  r") + N(Update.Revision), Result(Packet.Result),
					Packet.Result == EEAnimDelivery::Accepted ? Mint : Gold);
				SampleSelector(P.Main, State->Packet, State->Packets.Num(), [C, State](int32 Index)
				{
					State->Packet = Index;
					State->WireResult.Reset();
					C->Rebuild();
				});
				Field(P.Main, TEXT("Committed"), Update.bCommitted ? TEXT("Yes") : TEXT("No"));
				Field(P.Main, TEXT("Terminal"), Update.bTerminal ? TEXT("Yes") : TEXT("No"));
				Field(P.Main, TEXT("Input acknowledged"), N(Update.AcknowledgedInput));
				Sub(P.Main, TEXT("Role membership"));
				for (const auto& Pair : Update.Members) Field(P.Main, Pair.Key.ToString(), Pair.Value.ToString(), Pair.Key == Update.Owner ? Mint : Text);
				Add(P.Side,RecordAction,FMargin(13,4));
				Note(P.Side, Update.Entity.ToString());
				Field(P.Side, TEXT("Life / play"), N(Update.Life) + TEXT(" / ") + N(Update.Serial));
				Field(P.Side, TEXT("Delivery"), Packet.bBaseline ? TEXT("Baseline") : TEXT("Update"));
				Field(P.Side, TEXT("Endpoint"), Packet.Endpoint ? TEXT("Replica") : TEXT("Authority"));
				P.Group(C, TEXT("Shared markers"));
				Field(P.Side, TEXT("Beat"), Ms(Update.Beat * 1000));
				Field(P.Side, TEXT("Branch"), Update.Branch.ToString());
				Field(P.Side, TEXT("Transfer"), Update.Giver.ToString() + TEXT(" → ") + Update.Recipient.ToString());
				Add(P.Side, Button(TEXT("Replay through packet"), [C]() { ReplayPackets(C, false); }, true), FMargin(12, 8));
				Add(P.Side, Button(TEXT("Replay without last"), [C]() { ReplayPackets(C, true); }), FMargin(12, 5));
				if (!State->WireResult.IsEmpty()) Note(P.Side, State->WireResult, Mint);
				if (C->bValid && C->Program)
					Add(P.Side, Button(TEXT("Inspect program at packet time"), [C, At = Update.Time](){ C->Preview->Unpin(); C->Preview->Scrub(At); }), FMargin(12,5));
			}
			else
			{
				if (State->WireTrial) Add(P.Main,SNew(SLocalTransport,C));
				else
				{
					Table(P.Main,{TEXT("Host"),TEXT("—"),TEXT("Awaiting authority")},Muted,{},EGrid::Network);
					Table(P.Main,{TEXT("Replica"),TEXT("—"),TEXT("Awaiting baseline")},Muted,{},EGrid::Network);
					auto Stage = SNew(SHorizontalBox);
					Stage->AddSlot().FillWidth(34.5f).Padding(10,0).VAlign(VAlign_Center)[Label(TEXT("Program preview"))];
					Stage->AddSlot().FillWidth(31.4f).Padding(10,0).VAlign(VAlign_Center)
						[Live([C]() -> FString { return C->Preview->SceneOwner.IsNone() ? FString(TEXT("—")) : C->Preview->SceneOwner.ToString(); },12,Mint)];
					Stage->AddSlot().FillWidth(34.1f).Padding(10,0).VAlign(VAlign_Center)
						[Live([C]() -> FString { return C->bValid && C->Program ? Ms(C->Preview->Seconds * 1000.) : FString(TEXT("—")); })];
					Add(P.Main,Box(0x343840,Box(Back,SNew(SBox).HeightOverride(37)[Stage]),FMargin(0,0,0,1)));
					Add(P.Main,SNew(SBox).MinDesiredHeight(59).VAlign(VAlign_Center)
						[Label(PreviewGiver(C) && !State->bListening && !C->Preview->Pinned.IsSet() ?
							// Without two admitted roles there is nothing to transfer. Show why.
							C->Preview->Report.IsEmpty() ? FString(TEXT("Admit two scene roles to test a local transfer, or record live scene packets in PIE.")) :
								TEXT("The local handoff was not admitted. ") + C->Preview->Report.Replace(TEXT("\n"),TEXT(" ")) :
							TEXT("Record PIE while a scene runs. Stop to inspect packets and replay the wire stream."),12,Muted)],FMargin(14,0));
					Add(P.Main,Box(0x353940,Box(Back,SNew(SBox).HeightOverride(39).VAlign(VAlign_Center)
						[SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(1)[Label(TEXT("Committed transfers · program preview"),12,Muted)]
							+ SHorizontalBox::Slot().AutoWidth()[Live([C]()->FString
							{
								const auto* Giver = PreviewGiver(C);
								if (!Giver || C->Preview->SceneOwner.IsNone()) return TEXT("—");
								return C->Preview->SceneOwner == Giver->Id ? TEXT("0") : TEXT("1");
							})]],FMargin(12,0)),FMargin(0,0,0,1)));
				}
				P.Group(C,TEXT("Shared markers"));
				const auto* Role = PreviewGiver(C);
				const bool bCanTest = !State->bListening && Role && !C->Preview->Pinned.IsSet() && C->bValid && C->Preview->Program;
				if (bCanTest)
				{
					const double Beat = State->TransferTime.Get(Role->Beat);
					Property(P.Side,TEXT("Transfer · ms"),SNew(SBox).HeightOverride(27)
						[SNew(SNumericEntryBox<double>).Font(Font()).EditableTextBoxStyle(EntryStyle()).MinFractionalDigits(0).MinValue(.001)
							.MaxValue(C->Preview->Span * 1000.).Value(TOptional<double>(Beat * 1000.))
							.ToolTipText(FText::FromString(TEXT("Override the local diagnostic beat in milliseconds. The program's marker stays unchanged.")))
							.OnValueCommitted_Lambda([C,State](double Value,ETextCommit::Type)
							{
								if (!FMath::IsFinite(Value) || Value <= 0.) return;
								const auto* ActiveRole = PreviewGiver(C);
								if (!ActiveRole) return;
								const double NewTime = FMath::Min(C->Preview->Span,Value*.001);
								if (FMath::IsNearlyEqual(NewTime,ActiveRole->Beat,1.e-7)) State->TransferTime.Reset();
								else State->TransferTime = NewTime;
								C->Rebuild();
							})]);
					const bool bLost = C->Preview->bLoseRole;
					const auto End = C->Preview->SceneEnd(Beat);
					if (bLost) Field(P.Side,TEXT("Branch"),TEXT("Forced cancellation"));
					else Property(P.Side,TEXT("Branch"),SNew(SBox).HeightOverride(28)[SNew(SComboButton).ButtonStyle(ChoiceStyle()).ContentPadding(FMargin(12,0,5,0)).ForegroundColor(Ink(Text))
						.ToolTipText(FText::FromString(TEXT("Let the scene finish, or cancel it on the host at a chosen time.")))
						.OnGetMenuContent_Lambda([C,Beat]()
						{
							FMenuBuilder Menu(true,nullptr);
							for (bool bCancel : {false,true})
								Menu.AddMenuEntry(FText::FromString(bCancel ? TEXT("Cancel") : TEXT("Continue")),FText(),FSlateIcon(),
									FUIAction(FExecuteAction::CreateLambda([C,Beat,bCancel]()
									{
										CancelScene(*C,bCancel ? TOptional<double>(C->Preview->CancelAt.Get(Beat)) : TOptional<double>());
									})));
							return Menu.MakeWidget();
						}).ButtonContent()[Label(End ? TEXT("Cancel") : TEXT("Continue"))]]);
					// A lost role shares the branch's time, without choosing that branch.
					const auto Stop = [C,bLost](double At,bool bSeek)
					{
						if (!bLost) { CancelScene(*C,At,bSeek); return; }
						C->Preview->CancelAt = FMath::Clamp(At,0.,C->Preview->Span);
						C->Preview->Scrub(bSeek ? *C->Preview->CancelAt : C->Preview->Seconds);
						C->Rebuild();
					};
					if (End) Property(P.Side,bLost ? TEXT("Role loss · ms") : TEXT("Cancel · ms"),SNew(SBox).HeightOverride(27)
						[SNew(SNumericEntryBox<double>).Font(Font()).EditableTextBoxStyle(EntryStyle()).MinFractionalDigits(0).MinValue(0.)
							.MaxValue(C->Preview->Span * 1000.).Value(TOptional<double>(*End * 1000.))
							.OnValueCommitted_Lambda([Stop](double Value,ETextCommit::Type){ if (FMath::IsFinite(Value)) Stop(Value*.001,false); })]);
					auto Times = SNew(SHorizontalBox);
					for (const int32 Offset : {-1,0,1})
					{
						const double At = FMath::Clamp(Beat + Offset * .001, 0., C->Preview->Span);
						Times->AddSlot().AutoWidth().Padding(1,0)
							[SNew(SButton).ButtonStyle(ButtonStyle(3)).ContentPadding(FMargin(8,5))
								.ToolTipText(FText::FromString(TEXT("Cancel the scene at this time and look at that moment.")))
								.OnClicked_Lambda([Stop,At](){ Stop(At,true); return FReply::Handled(); })
								[Label(FString::Printf(TEXT("%.0f ms"),At*1000.),12)]];
					}
					Add(P.Side,Times,FMargin(12,3));
					auto Resume = ToolAction(TEXT("Continue"),"replay",[C,bLost]()
					{
						C->Preview->bCancelScene = false;
						SetMode(C,bLost ? FState::EReplayMode::Delay : C->ToolState->Mode);
					},false);
					Resume->SetEnabled(End.IsSet());
					Resume->SetToolTipText(FText::FromString(TEXT("Clear the cancellation and the lost role.")));
					Add(P.Side,Bar({Resume,RecordAction}),FMargin(10,0));
					if (State->TransferTime)
						Add(P.Side,ToolAction(TEXT("Restore authored beat"),"undo",[C,State](){ State->TransferTime.Reset(); C->Rebuild(); },false),FMargin(12,0));
					Note(P.Side,FString::Printf(TEXT("Test a cancellation before, on or after the transfer. Timing changes affect only the local test. Expected final transfers · %d."),
						ExpectedTransfers(*C,Beat)));
				}
				else
				{
					Field(P.Side,TEXT("Transfer · ms"),Role ? FString::SanitizeFloat(Role->Beat*1000.,0) : TEXT("No role"));
					Field(P.Side,TEXT("Marker"),Role ? Role->Marker.ToString() : TEXT("—"));
					Add(P.Side,RecordAction,FMargin(13,1));
					Note(P.Side,TEXT("Delay and faults apply only to the local replay of captured packets."));
				}
			}
			Jump(C, P.Details, "scene", TEXT("Context scenes"));
			Jump(C, P.Details, "replay", TEXT("Replay & compare"));
			return P.Build(C, "net", TEXT("Network replay"));
		}

		class SLiveTools final : public SCompoundWidget
		{
			TSharedPtr<FStudioContext> Context;
			int32 LastCount = INDEX_NONE;
			bool bWasEnded = false;
			double LastDraw = 0, LastPreview = 0, LastInspection = 0;
			// Hovering is fine. A held button, an open menu or a field being typed in is not.
			static bool HoldsInput()
			{
				auto& Slate = FSlateApplication::Get();
				const auto Focus = Slate.GetKeyboardFocusedWidget();
				return !Slate.GetPressedMouseButtons().IsEmpty() || Slate.AnyMenusVisible() ||
					(Focus && Focus->GetTypeAsString() == TEXT("SEditableText"));
			}
		public:
			SLATE_BEGIN_ARGS(SLiveTools) {}
			SLATE_END_ARGS()
			void Construct(const FArguments&, FCtx C)
			{
				Context = C;
				LastPreview = C->Preview->Seconds;
				ChildSlot[C->Screen == "render" ? Renderer(C) : C->Screen == "crowd" ? Crowd(C) : Replay(C)];
			}
			virtual void Tick(const FGeometry&, double Now, float) override
			{
				const auto& Preview = *Context->Preview;
				const auto& ToolsState = Context->ToolState;
				const bool bLocalPose = Context->Screen == "replay" && !Context->Capture && Context->Program && Preview.Program;
				const bool bLocalPage = Context->Screen == "render" && ToolsState && !ToolsState->bRecordedSurface &&
					!ToolsState->Cell.IsValid() && Context->Bank;
				// Refresh just the readout panel, leaving the live timeline and
				// its pointer capture intact. Recorded samples remain pinned.
				if ((bLocalPose || bLocalPage) && Context->bValid && !Preview.Pinned.IsSet() &&
					LastPreview != Preview.Seconds && Now - LastInspection > .2 && !HoldsInput())
				{
					LastPreview = Preview.Seconds;
					LastInspection = Now;
					ChildSlot[bLocalPose ? Replay(Context.ToSharedRef()) : Renderer(Context.ToSharedRef())];
				}
				if (Context->Screen == "render" || Context->Screen == "crowd")
				{
					auto State = Context->ToolState;
					if (!State || Now - LastDraw < 1. || (Context->Screen == "render" && State->bRecordedSurface)) return;
					LastDraw = Now;
					if (State->Cell.IsValid() && State->Cell->IsRegistered()) return;
					const bool bLost = State->Cell.IsValid() || State->Cell.IsStale();
					if (!bLost && (!GEditor || !GEditor->PlayWorld)) return;
					ChooseCell(Context.ToSharedRef(),false);
					if (bLost || State->Cell.IsValid()) Context->Rebuild();
					return;
				}
				if (Context->Screen != "replay") return;
				const auto Cap = Context->Capture;
				if (!Cap || (Cap->Samples.Num() == LastCount && Cap->bEnded == bWasEnded) || Now - LastDraw < .5) return;
				LastDraw = Now;
				LastCount = Cap->Samples.Num();
				bWasEnded = Cap->bEnded;
				ChildSlot[Replay(Context.ToSharedRef())];
			}
		};
	}

	void ResetTools(FStudioContext& C)
	{
		const auto Previous = MoveTemp(C.ToolState);
		C.ToolState.Reset();
		if (!Previous || (!Previous->UnsavedLimits && Previous->LastTraceCapacity <= 0)) return;
		C.ToolState = MakeShared<FStudioToolState>();
		C.ToolState->UnsavedLimits = Previous->UnsavedLimits;
		C.ToolState->LastTraceCapacity = Previous->LastTraceCapacity;
	}

	void ClearValidationScan(FStudioContext& C)
	{
		if (!C.ToolState) return;
		C.ToolState->Scan.Reset();
		C.ToolState->CheckPage=0;
		C.ToolState->bErrorsOnly=false;
	}

	TSharedRef<SWidget> Tools(TSharedRef<FStudioContext> C)
	{
		using namespace StudioTools;
		if (!C->ToolState) C->ToolState = MakeShared<FStudioToolState>();
		if (C->ToolState->ViewedCapture.Pin() != C->Capture || (!C->Capture && C->ToolState->bRecordedSurface))
		{
			C->ToolState->ViewedCapture = C->Capture;
			C->ToolState->LocalCapture.Reset();
			C->ToolState->PreviewTimes.Reset();
			C->ToolState->Frame = 0;
			C->ToolState->FaultTest.Reset();
			if (C->ToolState->bRecordedSurface) C->ToolState->PinnedPass.Reset();
			C->ToolState->bRecordedSurface = false;
		}
		if (C->Screen == "settings") return Settings(C);
		if (C->Screen == "valid") return Validation(C);
		if (C->Screen == "net") return Network(C);
		return SNew(SLiveTools, C);
	}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Studio/EAnimStudioAtlas.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimStudioTransferTest, "UnrealExtendedAnimation.Editor.Studio.LocalTransfer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEAnimStudioTransferTest::RunTest(const FString&)
{
	using namespace EAnimStudio;
	using EMode = FStudioToolState::EReplayMode;
	TStrongObjectPtr<UEAnimMotionProgram> Program(NewObject<UEAnimMotionProgram>(GetTransientPackage(),NAME_None,RF_Transient));
	FString Message;
	if (!CreateAtlas(*Program,Message)) { AddError(Message); return false; }
	auto C = MakeShared<FStudioContext>();
	C->Root = C->Program = Program.Get();
	C->Asset = Program.Get();
	C->Bank = Program->Bank.Get();
	C->Rig = C->Bank->Rig.Get();
	C->Screen = "net";
	C->Rebuild = []{};
	C->ToolState = MakeShared<FStudioToolState>();
	C->Preview->bShowRoles = true;
	C->bValid = C->Preview->Compile(Program.Get(),NAME_None);
	if (!TestTrue(TEXT("The paired scene compiles"),C->bValid)) return false;
	// Both roles meet at 450 ms, and the observer runs 120 ms behind.
	const auto Run = [&](EMode Mode,double At)
	{
		StudioTools::SetMode(C,Mode);
		C->Preview->Scrub(At);
		StudioTools::TrialAtPlayhead(C,false);
		if (!C->ToolState->WireTrial) AddError(C->Status);
		return C->ToolState->WireTrial.Get(FStudioToolState::FWireTrial());
	};
	auto T = Run(EMode::Delay,.5);
	TestTrue(TEXT("The observer lags the host"),T.Host.Owner == "Receiver" && T.Delayed.Owner == "Giver" && T.Rejected == 0);
	T = Run(EMode::Duplicate,.8);
	TestTrue(TEXT("A repeat is rejected once"),T.Delayed.Owner == "Receiver" && T.Rejected == 1);

	T = Run(EMode::LateJoin,.5);
	TestTrue(TEXT("A late observer waits"),!T.Delayed.Entity.IsValid() && T.Accepted == 0 && T.Host.bCommitted);
	T = Run(EMode::LateJoin,.56);
	TestTrue(TEXT("One baseline gives it the current owner"),T.Delayed.Owner == "Receiver" && T.Delayed.Time == .56 && T.Accepted == 1 && T.Rejected == 0);
	T = Run(EMode::LateJoin,.8);
	TestTrue(TEXT("Then it follows with the delay"),FMath::IsNearlyEqual(T.Delayed.Time,.68,1.e-7) && T.Accepted == 2 && T.Rejected == 0);

	T = Run(EMode::SlotReuse,.05);
	TestTrue(TEXT("The observer still holds the old life"),T.Host.Life == 2 && T.Delayed.Life == 1);
	T = Run(EMode::SlotReuse,.8);
	TestTrue(TEXT("The new life wins and the late old update is ignored"),T.Delayed.Life == 2 && T.Delayed.Owner == "Receiver" && T.Rejected == 1);

	T = Run(EMode::RoleLoss,.8);
	TestTrue(TEXT("On the beat, the cancellation wins"),T.Host.bTerminal && !T.Host.bCommitted && T.Host.Time == .45 && T.Host.Owner == "Giver");
	TestTrue(TEXT("The stage agrees"),C->Preview->SceneOwner == "Giver" && ExpectedTransfers(*C,.45) == 0);
	C->Preview->CancelAt = .5;
	T = Run(EMode::RoleLoss,.8);
	TestTrue(TEXT("A later loss keeps the transfer"),T.Host.bTerminal && T.Host.bCommitted && T.Host.Time == .5 && ExpectedTransfers(*C,.45) == 1);
	TestTrue(TEXT("The observer hears of the end"),T.Delayed.bTerminal && T.Delayed.Owner == "Receiver");

	StudioTools::SetMode(C,EMode::Delay);
	TestFalse(TEXT("Leaving the fault continues the scene"),C->Preview->SceneEnd(.45).IsSet());
	CancelScene(*C,.449,true);
	TestTrue(TEXT("The branch moves the playhead"),C->Preview->Seconds == .449 && C->Preview->SceneOwner == "Giver");
	T = Run(EMode::Delay,.8);
	TestTrue(TEXT("The chosen branch cancels before the transfer"),T.Host.bTerminal && !T.Host.bCommitted && T.At == .8);
	CancelScene(*C,{});
	T = Run(EMode::Delay,.8);
	TestTrue(TEXT("Continue clears it"),!T.Host.bTerminal && T.Host.bCommitted);
	return true;
}
#endif
