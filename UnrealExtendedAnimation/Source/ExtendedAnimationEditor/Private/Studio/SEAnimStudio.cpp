// Copyright Moon Punch Games. All Rights Reserved.

#include "Studio/SEAnimStudio.h"

#include "Studio/EAnimStudioNative.h"
#include "Studio/EAnimStudioEdit.h"
#include "Studio/EAnimStudioLayout.h"
#include "Studio/EAnimStudioMotion.h"
#include "Studio/EAnimStudioTools.h"
#include "Studio/EAnimStudioPhysics.h"
#include "Studio/EAnimStudioRecords.h"
#include "AssetToolsModule.h"
#include "ContentBrowserModule.h"
#include "EAnimToolkit.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "Misc/TransactionObjectEvent.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Framework/Application/SlateApplication.h"
#include "IContentBrowserSingleton.h"
#include "Misc/MessageDialog.h"
#include "Motion/EAnimImporter.h"
#include "ScopedTransaction.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SOverlay.h"

namespace EAnimStudio
{
	static bool CanOpen(UObject* Object)
	{
		return IsValid(Object) && !Object->IsTemplate() && (Object->IsA<UEAnimMotionProgram>() || Object->IsA<UEAnimMotionBank>() ||
			Object->IsA<UEAnimRigBinding>() || Object->IsA<UEAnimQualityProfile>() || Object->IsA<UEAnimPart>());
	}

	static FName Home(UObject* Object)
	{
		if (Object->IsA<UEAnimMotionBank>()) return "bank";
		if (Object->IsA<UEAnimRigBinding>()) return "rig";
		if (Object->IsA<UEAnimPart>()) return "parts";
		if (Object->IsA<UEAnimQualityProfile>()) return "profile";
		return "graph";
	}
}

TSharedRef<SDockTab> SEAnimStudio::Spawn(const FSpawnTabArgs&)
{
	return SNew(SDockTab).TabRole(ETabRole::NomadTab)[SNew(SEAnimStudio)];
}

void SEAnimStudio::Construct(const FArguments& Args)
{
	bTesting = Args._Testing;
	const TWeakPtr<SEAnimStudio> Weak = SharedThis(this);
	C->MakeStage = [Weak]() -> TSharedRef<SWidget>
	{
		if (auto Studio = Weak.Pin()) return Studio->PreviewPanel();
		return SNullWidget::NullWidget;
	};
	C->Open = [Weak](UObject* Object) { if (auto S = Weak.Pin()) S->Open(Object); };
	C->Navigate = [Weak](FName Screen) { if (auto S = Weak.Pin()) S->Navigate(Screen); };
	C->Select = [Weak](FName List,FName Id) { if (auto S = Weak.Pin()) S->Select(List,Id); };
	C->Edit = [Weak](EAnimEditor::EChange Op) { if (auto S = Weak.Pin()) S->Edit(Op); };
	C->Refresh = [Weak]() { if (auto S = Weak.Pin()) S->bRecompile = true; };
	C->Rebuild = [Weak]() { if (auto S = Weak.Pin()) S->bRedraw = true; };
	C->Record = [Weak]() { if (auto S = Weak.Pin()) S->Record(); };
	C->Play = [Weak]() { if (auto S = Weak.Pin()) S->Play(); };
	C->Popup = [Weak](const FString& Name,TSharedRef<SWidget> Body) { if(auto S=Weak.Pin()) S->Popup(Name,Body,470); };
	C->ClosePopup = [Weak]() { if(auto S=Weak.Pin()) S->ClosePopup(); };
	C->UpdateImpact = [Weak]()
	{
		auto Studio = Weak.Pin();
		if (!Studio || Studio->C->Screen != "physics") return;
		Studio->ApplySelection();
		if (Studio->C->bSequence && !Studio->C->Preview->HasImpactSequence()) Studio->C->Status = Studio->C->Preview->Status;
		Studio->bRedraw = true;
		++Studio->C->Preview->CameraRequest;
	};
	C->Pick = [Weak]() { if (auto S = Weak.Pin()) S->Pick(); };
	C->Baseline = [Weak](const UObject* Object) -> const UObject*
	{
		const auto S = Weak.Pin();
		const auto* Item = S ? S->Documents.Find(const_cast<UObject*>(Object)) : nullptr;
		return Item ? Item->Baseline.Get() : nullptr;
	};
	C->Reimport = [Weak]() { if (auto S = Weak.Pin()) S->Reimport(); };
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[SAssignNew(Canvas,SBox)]
		+ SOverlay::Slot()[SAssignNew(OverlayPanel,SBox).Visibility(EVisibility::Collapsed)]
	];
	if (GEditor) GEditor->RegisterForUndo(this);
	FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this,&SEAnimStudio::OnChanged);
	if (!bTesting)
	{
		TArray<FAssetData> Selected;
		FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().GetSelectedAssets(Selected);
		for (const auto& Item : Selected)
		{
			if (EAnimEditor::AssetClasses().Contains(Item.GetClass()) && EAnimStudio::CanOpen(Item.GetAsset()))
			{
				Open(Item.GetAsset());
				break;
			}
		}
		FString Path;
		if (!C->Root && GConfig->GetString(TEXT("ExtendedAnimation.Studio"),TEXT("LastAsset"),Path,GEditorPerProjectIni))
		{
			const FSoftObjectPath Saved(Path);
			if (Saved.IsAsset() && FPackageName::DoesPackageExist(Saved.GetLongPackageName())) Open(Saved.TryLoad());
		}
	}
	if (!C->Root) C->Status = TEXT("Select or create an animation asset");
	RenderScreen();
}

SEAnimStudio::~SEAnimStudio()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
	if (GEditor) GEditor->UnregisterForUndo(this);
	C->Preview->Unpin();
}

void SEAnimStudio::OnChanged(UObject* Object,FPropertyChangedEvent& Change)
{
	if (Documents.Contains(Object) && !(Change.ChangeType & EPropertyChangeType::Interactive)) bRecompile = true;
}

bool SEAnimStudio::MatchesContext(const FTransactionContext&,const TArray<TPair<UObject*,FTransactionObjectEvent>>& Objects) const
{
	// Undoing a level edit must not recompile this document or drop a pinned PIE handle.
	return Objects.ContainsByPredicate([](const auto& Item)
	{
		const UObject* Object = Item.Key;
		return Object && (Object->IsA<UEAnimSettings>() || Object->IsA<UEAnimMotionProgram>() || Object->IsA<UEAnimMotionBank>() ||
			Object->IsA<UEAnimRigBinding>() || Object->IsA<UEAnimPart>() || Object->IsA<UEAnimQualityProfile>() ||
			Object->IsA<UEAnimBoardLayout>());
	});
}

void SEAnimStudio::PostUndo(bool bSuccess)
{
	if (bSuccess && C->Root) bRecompile = true;
}

void SEAnimStudio::Snapshot(UObject* Object)
{
	Object->SetFlags(RF_Transactional);
	auto& Item = Documents.FindOrAdd(Object);
	Item.Source.Reset(Object);
	Item.Baseline.Reset(DuplicateObject(Object,GetTransientPackage()));
	Item.Revision = EAnimEditor::AssetRevision(Object);
}

void SEAnimStudio::Open(UObject* Object)
{
	if (!EAnimStudio::CanOpen(Object)) return;
	EAnimEditor::CommitFocusedField();
	ClosePopup();
	Documents.Reset();
	C->CreatedPackages.Reset();
	Selections.Reset();
	SeenRows.Reset();
	C->PartSections.Reset();
	C->RoleSockets.Reset();
	C->TakeMarkers.Reset();
	C->Workload.Reset();
	C->ClothVertex=INDEX_NONE;
	C->ImpactStrength=35;
	C->bFullTakeover=false;
	C->bSequence=true;
	C->RecordFilters.Reset();
	C->RecordScroll.Reset();
	C->InspectorScroll.Reset();
	EAnimStudio::ResetTools(*C);
	Viewport.Reset();
	C->Root = Object;
	C->Capture.Reset();
	C->Preview = MakeShared<FEAnimPreview>();
	// Start with a clean surface when a mesh is bound. The bone toggle stays
	// available for inspecting the skeleton and for assets without geometry.
	auto* BoundBank = Cast<UEAnimMotionBank>(EAnimStudio::NativeAsset(Object,"bank"));
	C->Preview->bStudioBackdrop = true;
	C->Preview->bShowBones = !Object->IsA<UEAnimPart>() && (!BoundBank || BoundBank->Parts.IsEmpty());
	C->Screen = EAnimStudio::Home(Object);
	C->Id = NAME_None;
	C->List = EAnimStudio::ScreenList(Object,C->Screen);
	C->Joint = 0;
	bSolo = false;
	Refresh();
	if (!bTesting && Object->IsAsset()) GConfig->SetString(TEXT("ExtendedAnimation.Studio"),TEXT("LastAsset"),*Object->GetPathName(),GEditorPerProjectIni);
}

void SEAnimStudio::Resolve()
{
	C->Program = Cast<UEAnimMotionProgram>(C->Root);
	C->Bank = Cast<UEAnimMotionBank>(EAnimStudio::NativeAsset(C->Root,"bank"));
	C->Part = Cast<UEAnimPart>(C->Root);
	C->Rig = Cast<UEAnimRigBinding>(EAnimStudio::NativeAsset(C->Root,"rig"));
	C->Quality = Cast<UEAnimQualityProfile>(EAnimStudio::NativeAsset(C->Root,"profile"));
	C->Asset = EAnimStudio::NativeAsset(C->Root,C->Screen);
	TArray<UObject*> Linked{C->Root,C->Bank,C->Part,C->Rig,C->Quality};
	// Include unsaved template parts without synchronously loading unrelated soft references.
	if (C->Bank)
		for (const auto& Slot : C->Bank->Parts)
			if (UEAnimPart* Part = Slot.Part.Get(); Part && Part->GetOutermost()->IsDirty()) Linked.AddUnique(Part);
	for (auto It = Documents.CreateIterator(); It; ++It)
		if (!Linked.Contains(It.Key())) It.RemoveCurrent();
	for (UObject* LinkedAsset : Linked)
		if (IsValid(LinkedAsset) && !Documents.Contains(LinkedAsset)) Snapshot(LinkedAsset);
}

void SEAnimStudio::Navigate(FName Screen)
{
	if (!EAnimStudio::Screens().Contains(Screen)) return;
	EAnimEditor::CommitFocusedField();
	ClosePopup();
	bSolo = false;
	C->Preview->EndFall();
	const bool bWasBank = C->Screen == "bank";
	C->Preview->bBindPose = false;
	// The simulated page miss freezes the pose. Keep it on the screen that shows it.
	if (C->Preview->bPageMiss && Screen != "render") C->Preview->bPageMiss = false;
	Selections.Add(C->Screen,{C->List,C->Id});
	C->Screen = Screen;
	Resolve();
	const auto* Saved = Selections.Find(Screen);
	Select(Saved ? Saved->Key : EAnimStudio::ScreenList(C->Asset,Screen), Saved ? Saved->Value : NAME_None);
	if (Screen=="rig" && !Saved && C->Rig && C->List=="Roles")
	{
		// Begin at an attachment point when the rig has one. Subsequent
		// visits restore the selected record, including unbound roles.
		for (const auto& Role : C->Rig->Roles)
		{
			if (Role.Joint.IsNone() || !C->Rig->Sockets.ContainsByPredicate(
				[&Role](const auto& Socket){ return Socket.Joint == Role.Joint; })) continue;
			Select("Roles",Role.Id);
			break;
		}
	}
	if (Screen=="physics" && C->Rig && C->Program && C->Program->Bodies.IsEmpty())
	{
		const auto Fit=EAnimStudio::FitBodies(*C->Rig);
		if (!Fit.IsEmpty()) C->Joint=C->Preview->InspectJoint=C->Rig->FindJoint(Fit[0].Joint);
	}
	if (Screen=="mask" && !Saved)
	{
		C->Joint=EAnimStudio::InitialMaskJoint(*C);
		C->Preview->InspectJoint=C->Joint;
	}
	if (C->Program && C->Bank && !C->Preview->Pinned.IsSet() && bWasBank != (Screen == "bank"))
		Refresh();
	// Inspect skin bindings at rest on the asset screens. Playing, pinning
	// or seeking always takes precedence over the static pose.
	auto& Preview = *C->Preview;
	if ((Screen=="rig" || Screen=="parts") && Preview.Bank && !Preview.bPlaying && !Preview.Pinned.IsSet())
	{
		Preview.bBindPose=true;
		Preview.Evaluate();
	}
	++Preview.CameraRequest;
}

void SEAnimStudio::Select(FName List,FName Id)
{
	bReveal |= C->List != List || C->Id != Id;
	C->List = List;
	C->Id = Id;
	ApplySelection();
	bRedraw = true;
}

void SEAnimStudio::ApplySelection()
{
	auto& P = *C->Preview;
	if (C->Asset && !C->List.IsNone())
	{
		const auto Rows = EAnimEditor::Ids(C->Asset,C->List);
		auto& Seen = SeenRows.FindOrAdd({C->Asset->GetClass()->GetFName(),C->List});
		if (!Rows.Contains(C->Id))
		{
			// A rename, its undo or a removal keeps the selection on the same row.
			const int32 Last = Seen.IndexOfByKey(C->Id);
			C->Id = Rows.Num() ? Rows[FMath::Clamp(Last,0,Rows.Num()-1)] : NAME_None;
		}
		Seen = Rows;
		if (C->List == "Joints") C->Joint = FMath::Max(0,Rows.IndexOfByKey(C->Id));
		if (C->Screen == "rig" && C->Rig)
		{
			auto Inspect = [this](const auto& Items)
			{
				if (const auto* Item = Items.FindByPredicate([this](const auto& Row){ return Row.Id == C->Id; }))
					C->Joint = C->Rig->FindJoint(Item->Joint);
			};
			if (C->List == "Roles") Inspect(C->Rig->Roles);
			if (C->List == "Sockets") Inspect(C->Rig->Sockets);
		}
		if (C->List == "Takes" && !P.Program && P.Bank && !P.Pinned.IsSet())
		{
			if (const auto* Selected = P.Bank->FindTake(C->Id))
			{
				P.Span = FMath::Max(.001,Selected->Duration);
				if (P.Take != C->Id) { P.Take = C->Id; P.Scrub(0); }
			}
		}
	}
	else C->Id = NAME_None;
	if (P.bFrameCloth != (C->Screen == "cloth"))
	{
		P.bFrameCloth = C->Screen == "cloth";
		++P.CameraRequest;
	}
	P.ActiveGarment = P.bFrameCloth ? C->Id : NAME_None;
	if (P.bFrameFace != (C->Screen == "face"))
	{
		P.bFrameFace = C->Screen == "face";
		++P.CameraRequest;
	}
	P.InspectJoint = C->Joint;
	const bool bHadSequence = P.ImpactSequence.IsValid();
	P.bInspectBodies = C->Screen=="physics";
	if (C->bValid && C->bSequence && P.bInspectBodies && !P.Pinned.IsSet() && C->List == "Bodies")
		P.RecordImpact(C->Id,C->ImpactStrength,C->bFullTakeover);
	else P.ImpactSequence.Reset();
	if (P.bInspectBodies && C->Rig && C->Program)
		for (const auto& B : C->Program->Bodies) if (B.Id==C->Id) P.InspectJoint=C->Rig->FindJoint(B.Joint);
	P.Mask = C->List == "Masks" ? C->Id : NAME_None;
	const bool bHadRoles = P.bShowRoles;
	P.bShowRoles = C->Screen == "scene" || C->Screen == "net";
	// Losing a role is a fault of the network page. The context scene keeps its own branch.
	if (C->Screen != "net") P.bLoseRole = false;
	if ((bHadRoles || P.bShowRoles || bHadSequence || P.HasImpactSequence()) && P.Program && P.Bank && !P.Pinned.IsSet())
	{
		// A short handoff should end when its last participating take ends.
		// Restore the regular program clock when leaving the paired views.
		double End = 0.;
		int32 Participants = 0;
		if (P.bShowRoles)
			for (const auto& Role : P.Program->Roles)
			{
				if (!Role.bRequired && P.Omitted.Contains(Role.Id)) continue;
				const auto* State = P.Player.State(Role.State);
				const auto* Take = State ? P.Bank->FindTake(State->Clip) : nullptr;
				if (!Take || Take->Duration <= 0.) continue;
				End = FMath::Max(End, Take->Duration);
				++Participants;
			}
		if (Participants < 2)
		{
			End = 1.;
			for (const auto& Take : P.Bank->Takes) End = FMath::Max(End, Take.Duration);
		}
		if (P.HasImpactSequence()) End = P.ImpactSequence->End;
		P.Span = End;
		if (P.Seconds > End)
		{
			const bool bResume = P.bPlaying;
			P.Scrub(End);
			P.bPlaying = bResume;
			return;
		}
	}
	if (P.Rig) P.Evaluate();
}

void SEAnimStudio::CompileDocument()
{
	EAnimEditor::CommitFocusedField();
	if (!C->Root) { Pick(); return; }
	Refresh();
	if (C->bValid) C->Status = TEXT("Compiled. All document checks passed.");
	if (!C->bValid && C->Root && GetDefault<UEAnimSettings>()->bOpenDiagnosticsOnFailure)
	{
		EAnimStudio::ClearValidationScan(*C);
		Navigate("valid");
	}
}

void SEAnimStudio::Refresh()
{
	bRecompile = false;
	bRedraw = true;
	if (C->Root && !IsValid(C->Root))
	{
		C->Root = nullptr;
		C->Preview = MakeShared<FEAnimPreview>();
		Viewport.Reset();
	}
	Resolve();
	auto& P = *C->Preview;
	const double Time = P.Seconds;
	const bool bResume = P.bPlaying;
	const bool bPinned = P.Pinned.IsSet();
	UObject* Source = C->Bank && C->Screen == "bank" ? C->Bank : C->Root;
	C->bValid = Source && P.Compile(Source,C->List == "Takes" ? C->Id : P.Take);
	if (C->bValid && Time > 0)
	{
		P.Scrub(Time);
		P.bPlaying = bResume;
	}
	if (bPinned && !P.Pinned.IsSet() && C->Notice.IsEmpty())
		C->Notice = TEXT("The document changed, so this tab returned to its local preview.");
	C->Status = !C->Notice.IsEmpty() ? C->Notice : C->Root ? P.Status : TEXT("Select or create an animation asset");
	C->Notice.Reset();
	const FString Compiled = P.Status;
	ApplySelection();
	// Recording an impact can fail for a reason only the preview knows.
	if (P.bInspectBodies && C->bValid && C->bSequence && !P.HasImpactSequence() && P.Status != Compiled) C->Status = P.Status;
}

void SEAnimStudio::Play()
{
	auto& P = *C->Preview;
	if (P.Pinned.IsSet()) { C->Status = TEXT("Unpin the PIE instance to control playback"); return; }
	if (!C->bValid || !P.Bank) { C->Status = P.Status.IsEmpty() ? TEXT("Open a bank or program to play") : P.Status; return; }
	P.EndFall();
	if (!P.bPlaying && (P.Seconds >= P.Span || (P.Program && !P.HasImpactSequence() && P.Player.Finished()))) P.Scrub(0);
	P.bBindPose = false;
	P.bPlaying = !P.bPlaying;
	C->Status = P.bPlaying ? TEXT("Playing") : TEXT("Paused");
	bRedraw = true;
}

void SEAnimStudio::Record()
{
	auto& P = *C->Preview;
	if (!P.Pinned.IsSet()) P.PinNext();
	if (!P.Pinned.IsSet()) { EAnimStudio::CapturePreview(C); return; }
	auto NewCapture = MakeShared<FEAnimCapture>();
	if (!NewCapture->Begin(P.PinnedWorld.Get(),P.Pinned,P.PinnedComponent.Get()))
	{
		C->Status = TEXT("Choose a live compatible PIE playback component");
		return;
	}
	C->Capture = NewCapture;
	C->Status = NewCapture->Status();
	bRedraw = true;
}

void SEAnimStudio::Tick(const FGeometry& Geometry, double Now, float Delta)
{
	SCompoundWidget::Tick(Geometry,Now,Delta);
	const auto Size = Geometry.GetLocalSize();
	if (Size.X > 0 && Size.Y > 0 && (Width != Size.X || Height != Size.Y))
	{
		Width = Size.X;
		Height = Size.Y;
		bRedraw = true;
	}
	const bool bGone = C->Root && !IsValid(C->Root);
	// Enter finishes a field. Number boxes would keep the keyboard and commit again on the way out,
	// so replace the field and give the shortcuts back to the studio.
	if (bEntered) bRedraw = true;
	const bool bHold = !bGone && HoldsInput();
	if (bGone || (bRecompile && !bHold)) Refresh();
	auto& P = *C->Preview;
	if (P.Pinned.IsSet() && !P.PinnedWorld.IsValid())
	{
		// Play In Editor closed under this tab. Keep the recording and return to the document.
		if (C->Capture) C->Capture->bEnded = true;
		P.Unpin();
		if (P.Program || P.Bank) P.Scrub(P.Seconds);
		C->Status = TEXT("The play session ended. This tab returned to its local preview.");
		bRedraw = true;
	}
	// Scrubbing, stepping and seeking stop playback outside this function.
	if (bWasPlaying && !P.bPlaying && C->Status == TEXT("Playing")) C->Status = TEXT("Paused");
	const bool bPlayingNow = P.bPlaying;
	const double Step = C->Rate * Delta;
	if (bPlayingNow && P.Seconds + Step >= P.Span && !C->bLoop && !P.Pinned.IsSet()) P.Scrub(P.Span);
	else if (P.LocalPhysics()) { P.Step(Step); C->Status = P.Status; }
	else P.Step(Step);
	if (bPlayingNow && (P.Seconds >= P.Span || !P.bPlaying))
	{
		if (C->bLoop)
		{
			P.Scrub(0);
			P.bPlaying = true;
		}
		else { P.bPlaying = false; C->Status = TEXT("Stopped"); bRedraw = true; }
	}
	bWasPlaying = P.bPlaying;
	if (bRedraw && !bHold) RenderScreen();
	KeepFocus();
	if (RevealFrames > 0 && !--RevealFrames)
		if (const auto Rows = RevealedRows.Pin()) C->RecordScroll.Add(C->Screen,Rows->GetScrollOffset());
}

void SEAnimStudio::Edit(EAnimEditor::EChange Op,FName Target)
{
	using namespace EAnimEditor;
	if (!C->Asset || C->List.IsNone() || !Lists(C->Asset).Contains(C->List)) return;
	const auto Refuse = [this](const FString& Reason){ C->Status = Reason; bRedraw = true; };
	if (C->Preview->Pinned.IsSet()) return Refuse(TEXT("Return to the local preview before editing records."));
	if (EAnimStudio::IsImported(C->Asset,C->List))
		return Refuse(C->List == "Joints" ? TEXT("Joints come from the source mesh. Change the mesh and reimport the rig.") :
			TEXT("Sections come from the source mesh. Change the mesh and reimport the part."));
	const bool bRule = C->List == "Rules" && C->Program && C->Asset == C->Program;
	if (bRule && (Op == EChange::Add || Op == EChange::Duplicate))
	{
		EAnimStudio::Motion::OpenTransitionDialog(C,Op == EChange::Duplicate ? C->Id : NAME_None);
		return;
	}
	const auto Added = [this](FName Id)
	{
		// A filter could hide the new row. Start on its name, as a new record is rarely final.
		C->RecordFilters.Remove(C->Screen);
		C->Id = Id;
		bReveal = bNameNext = bRecompile = true;
	};
	if (Op == EChange::Add && C->List == "States" && C->Program && C->Asset == C->Program)
	{
		const int32 Before = C->Program->States.Num();
		EAnimStudio::Motion::AddState(C);
		if (C->Program && C->Program->States.Num() > Before) Added(C->Id);
		return;
	}
	if (Op == EChange::Add || Op == EChange::Duplicate)
	{
		const FName Selected = C->Id;
		if (Op == EChange::Duplicate && !Ids(C->Asset,C->List).Contains(Selected)) return;
		const FScopedTransaction Tx(Op == EChange::Add ? NSLOCTEXT("EAnimStudio","AddRecord","Add animation record") :
			NSLOCTEXT("EAnimStudio","CopyRecord","Duplicate animation record"));
		const FName Id = Change(C->Asset,C->List,Selected,Op);
		if (Id == Selected) return;
		C->Notice = EAnimStudio::SeedRecord(*C,C->List,Id,Op == EChange::Duplicate ? Selected : NAME_None,Selected);
		Added(Id);
		return;
	}
	if (Op == EChange::Earlier || Op == EChange::Later)
	{
		C->RecordFilters.Remove(C->Screen);
		if (C->List == "Layers" && C->Program && C->Asset == C->Program)
		{
			FString Reason;
			if (!EAnimStudio::MoveLayer(*C->Program,C->Id,Op == EChange::Earlier ? -1 : 1,Reason) && !Reason.IsEmpty()) return Refuse(Reason);
		}
		else
		{
			const auto Rows = Ids(C->Asset,C->List);
			const int32 From = Rows.IndexOfByKey(C->Id), To = From + (Op == EChange::Earlier ? -1 : 1);
			if (C->List == "Bodies" && C->Program && C->Asset == C->Program && Rows.IsValidIndex(From) && Rows.IsValidIndex(To) &&
				C->Program->Bodies[FMath::Max(From,To)].Parent == C->Program->Bodies[FMath::Min(From,To)].Id)
				return Refuse(TEXT("A body must stay below its parent."));
			Change(C->Asset,C->List,C->Id,Op);
		}
		bReveal = bRecompile = true;
		return;
	}
	const FLinks LinksToRow = Links(C->Asset,C->List,C->Id,C->Program);
	if (!LinksToRow.Blocker.IsEmpty() && (Op == EChange::Remove || !LinksToRow.bRemovalOnly)) return Refuse(LinksToRow.Blocker);
	if (Op == EChange::Remove)
	{
		if (Target.IsNone() && !LinksToRow.Descriptions.IsEmpty())
		{
			auto Options = SNew(SWrapBox).UseAllottedSize(true);
			int32 Choices = 0;
			auto AddOption = [this,Options,&Choices](FName Id)
			{
				++Choices;
				Options->AddSlot()[EAnimStudio::Button(Id.IsNone()?TEXT("Remove dependent links"):Id.ToString(),[this,Id]()
				{
					ClosePopup();
					Edit(EChange::Remove,Id.IsNone()?C->Id:Id);
				})];
			};
			if (!LinksToRow.bNeedsReplacement) AddOption(NAME_None);
			for (FName Id : Ids(C->Asset,C->List)) if (Id != C->Id) AddOption(Id);
			Popup(TEXT("Reassign references before deletion"),SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[EAnimStudio::Label(FString::Join(LinksToRow.Descriptions,TEXT("\n")))]
				+ SVerticalBox::Slot().AutoHeight()[Choices ? TSharedRef<SWidget>(Options) : EAnimStudio::Label(
					FString::Printf(TEXT("%s is still in use. Add another record to take its place first."),*C->Id.ToString()))]);
			return;
		}
		if (Target == C->Id) Target = NAME_None;
		const FString Question = TEXT("Remove ") + C->Id.ToString() +
			(Target.IsNone() ? FString(TEXT("?")) : TEXT(" and reassign links to ") + Target.ToString() + TEXT("?"));
		if (FMessageDialog::Open(EAppMsgType::YesNo,FText::FromString(Question)) != EAppReturnType::Yes) return;
	}
	const FName Result = Change(C->Asset,C->List,C->Id,Op,Target,&LinksToRow);
	if (Op == EChange::Rename && !Result.IsEqual(Target,ENameCase::CaseSensitive)) return Refuse(TEXT("Use a unique, nonempty name"));
	// Links in other documents changed with this record. Save them together.
	int32 Others = 0;
	const auto Track = [this,&Others](UObject* Object)
	{
		if (Object == C->Asset || Documents.Contains(Object) || !Object->GetOutermost()->IsDirty()) return;
		C->CreatedPackages.AddUnique(Object->GetOutermost());
		++Others;
	};
	for (auto* Program : LinksToRow.Programs) Track(Program);
	for (auto* Bank : LinksToRow.Banks) Track(Bank);
	if (Op == EChange::Rename && C->List == "States" && C->Program) EAnimStudio::Motion::RenameNode(*C->Program,C->Id,Result);
	if (Others) C->Notice = FString::Printf(TEXT("%d linked asset%s changed too. Save writes them with this document."),Others,Others == 1 ? TEXT("") : TEXT("s"));
	C->Id = Result;
	bRecompile = true;
}

void SEAnimStudio::Reimport()
{
	if (!C->Asset) return;
	FScopedTransaction Tx(NSLOCTEXT("EAnimStudio","Import","Reimport animation source"));
	FString Error;
	bool bOk = false;
	if (auto* Rig = Cast<UEAnimRigBinding>(C->Asset)) bOk = FEAnimImporter::Reimport(*Rig,Error);
	else if (C->Part) bOk = FEAnimImporter::Reimport(*C->Part,Error);
	else if (C->Bank) bOk = FEAnimImporter::Reimport(*C->Bank,Error);
	if (!bOk) { Tx.Cancel(); C->Status = Error; return; }
	bRecompile = true;
}

void SEAnimStudio::Save(bool bAs)
{
	EAnimEditor::CommitFocusedField();
	if (bRecompile) Refresh();
	if (!C->Root) { Pick(); return; }
	if (bAs)
	{
		TArray<UObject*> Copies;
		FEditorFileUtils::SaveAssetsAs({C->Asset ? C->Asset : C->Root},Copies);
		if (Copies.Num()) Open(Copies[0]);
		return;
	}
	TArray<UPackage*> Dirty;
	for (const auto& Pair : Documents)
	{
		auto* Package = Pair.Key->GetOutermost();
		if (!Package->IsDirty() || Package == GetTransientPackage()) continue;
		if (EAnimEditor::AssetRevision(Pair.Key) != Pair.Value.Revision)
		{
			C->Status = Pair.Key->GetName() + TEXT(" changed on disk. Reload or Save As to keep both revisions.");
			return;
		}
		Dirty.AddUnique(Package);
	}
	// Include this document's starter dependencies and material variants.
	C->CreatedPackages.RemoveAll([](const auto& Package){ return !Package.IsValid() || !Package->IsDirty(); });
	for (const auto& Package : C->CreatedPackages) Dirty.AddUnique(Package.Get());
	if (Dirty.IsEmpty()) { C->Status = TEXT("No unsaved changes"); return; }
	const auto Result = FEditorFileUtils::PromptForCheckoutAndSave(Dirty,true,Dirty.Num()>1);
	for (auto& Pair : Documents)
		if (Dirty.Contains(Pair.Key->GetOutermost()) && !Pair.Key->GetOutermost()->IsDirty()) Snapshot(Pair.Key);
	C->CreatedPackages.RemoveAll([](const auto& Package){ return !Package.IsValid() || !Package->IsDirty(); });
	const bool bUnsaved = Dirty.ContainsByPredicate([](const UPackage* Item){ return IsValid(Item) && Item->IsDirty(); });
	C->Status = Result == FEditorFileUtils::PR_Success && !bUnsaved ? TEXT("Saved") : TEXT("Save incomplete");
	bRedraw = true;
}

void SEAnimStudio::Restore()
{
	UObject* Target = C->Asset ? C->Asset : C->Root;
	if (auto* Item = Documents.Find(Target))
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo,NSLOCTEXT("EAnimStudio","Restore","Restore this asset to its last saved or opened version?")) == EAppReturnType::Yes)
			EAnimEditor::RestoreSnapshot(Target,Item->Baseline.Get());
	}
}

void SEAnimStudio::Diff()
{
	EAnimEditor::CommitFocusedField();
	UObject* Target = C->Asset ? C->Asset : C->Root;
	if (auto* Item = Documents.Find(Target))
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().DiffAssets(
			Item->Baseline.Get(),Target,FRevisionInfo::InvalidRevision(),FRevisionInfo::InvalidRevision());
	else Pick();
}

FReply SEAnimStudio::OnPreviewKeyDown(const FGeometry&,const FKeyEvent& Key)
{
	if (Key.GetKey() == EKeys::Enter && Canvas->HasFocusedDescendants())
	{
		const auto Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
		bEntered |= Focus && Focus->GetTypeAsString() == TEXT("SEditableText");
	}
	return FReply::Unhandled();
}

FReply SEAnimStudio::OnKeyDown(const FGeometry& Geometry,const FKeyEvent& Key)
{
	const auto K = Key.GetKey();
	const bool Ctrl = Key.IsControlDown() || Key.IsCommandDown();
	const auto Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
	const FString FocusType = Focus ? Focus->GetTypeAsString() : FString();
	const bool bTyping = FocusType.StartsWith(TEXT("SEditableText")) || FocusType.StartsWith(TEXT("SMultiLineEditableText"));
	if (K == EKeys::Escape) { ClosePopup(); bSolo = false; bRedraw = true; }
	else if (OverlayPanel->GetVisibility() == EVisibility::Visible) return FReply::Unhandled();
	// A field keeps its own keys. The document commands still work from inside it.
	else if (bTyping && (!Ctrl || K == EKeys::D)) return FReply::Unhandled();
	else if (Ctrl && K == EKeys::K) ScreensMenu();
	else if (Ctrl && K == EKeys::S) Save(Key.IsShiftDown());
	else if (Ctrl && K == EKeys::O) Pick();
	else if (Ctrl && K == EKeys::Enter) CompileDocument();
	else if (Ctrl && K == EKeys::Z && GEditor && !Key.IsShiftDown()) GEditor->UndoTransaction();
	else if (Ctrl && (K == EKeys::Y || K == EKeys::Z) && GEditor) GEditor->RedoTransaction();
	else if ((Ctrl && K == EKeys::D) || K == EKeys::Delete)
	{
		if (EAnimStudio::ShowsRecords(C->Screen)) Edit(Ctrl ? EAnimEditor::EChange::Duplicate : EAnimEditor::EChange::Remove);
	}
	else if (K == EKeys::SpaceBar) { if (EAnimStudio::CanPlay(C->Screen)) Play(); }
	else if (!Ctrl && K == EKeys::B) { C->Preview->bShowBones = !C->Preview->bShowBones; ++C->Preview->Serial; bRedraw = true; }
	else if (!Ctrl && K == EKeys::F) { if (EAnimStudio::HasPreview(C->Screen)) { bSolo = !bSolo; bRedraw = true; } }
	else if (K == EKeys::Left || K == EKeys::Right) EAnimStudio::Motion::Step(C,K == EKeys::Right ? 1 : -1);
	else if (K == EKeys::Home) C->Preview->Scrub(0);
	else if (K == EKeys::End) C->Preview->Scrub(C->Preview->Span);
	else return SCompoundWidget::OnKeyDown(Geometry,Key);
	return FReply::Handled();
}
