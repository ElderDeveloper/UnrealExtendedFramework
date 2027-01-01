// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimSubsystem.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "EAnimMessages.h"
#endif
#include "Assets/EFAssetLoading.h"
#include "EAnimAssetLoading.h"
#include "Engine/World.h"
#include "Rendering/EAnimSurfaceComponent.h"
#include "Rendering/EAnimGarmentSurface.h"

void UEAnimSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	static int64 NextWorld = 0;
	WorldId = ++NextWorld;
}

void UEAnimSubsystem::Deinitialize()
{
	// Invalidate every handle before the first cancellation can call back.
	WorldId = 0;
	auto Retired = MoveTemp(Slots);
	FreeSlots.Reset();
	auto Requests = MoveTemp(InFlight);
	for (auto& Pair : Requests) if (Pair.Value) Pair.Value();
	Ready.Reset();
	const auto Result = FEFResult::Cancelled(TEXT("Animation"));
	Loads.CompleteAll(Result);
	for (auto& Slot : Retired)
		if (Slot && Slot->Serial)
		{
			Replies.Complete(Slot->Serial, Result);
			NotifyTerminal({Slot->Handle, Slot->Serial}, Result);
		}
	OnEvent.Clear();
	OnStarted.Clear();
	OnSeek.Clear();
	OnStep.Clear();
	OnTerminal.Clear();
	Super::Deinitialize();
}

TSharedPtr<UEAnimSubsystem::FSlot> UEAnimSubsystem::Find(FEAnimHandle Handle) const
{
	if (!WorldId || WorldId != Handle.World || !Slots.IsValidIndex(Handle.Slot)) return {};
	const auto& Slot = Slots[Handle.Slot];
	return Slot && Slot->Handle.Generation == Handle.Generation ? Slot : nullptr;
}

FEAnimHandle UEAnimSubsystem::Acquire(UEAnimMotionProgram* Program, EEAnimDriver Driver, FEFResult& Result)
{
	if (!WorldId || Slots.Num() - FreeSlots.Num() >= GetDefault<UEAnimSettings>()->MaxInstances)
	{
		Result = FEFResult::NotAvailable(TEXT("Animation"), TEXT("No free instance or world retired"));
		return {};
	}
	auto Slot = MakeShared<FSlot>();
	Result = Slot->Playback.Bind(Program);
	if (!Result.IsSuccess()) return {};
	const int32 Index = FreeSlots.Num() ? FreeSlots.Pop() : Slots.AddDefaulted();
	Slot->Handle = {WorldId, Index, ++Generation};
	Slot->Driver = Driver;
	Slots[Index] = Slot;
	return Slot->Handle;
}

void UEAnimSubsystem::ListHandles(TArray<FEAnimHandle>& Out) const
{
	Out.Reset();
	for (const auto& Slot : Slots) if (Slot) Out.Add(Slot->Handle);
}

const FEAnimPlayback* UEAnimSubsystem::Inspect(FEAnimHandle Handle) const
{
	auto Slot = Find(Handle);
	return Slot ? &Slot->Playback : nullptr;
}

FEAnimToken UEAnimSubsystem::Play(FEAnimHandle Handle, FName State)
{
	return PlayWithReply(Handle, State, nullptr);
}

FEAnimToken UEAnimSubsystem::PlayWithReply(FEAnimHandle Handle, FName State, FReply Callback)
{
	auto Slot = Find(Handle);
	if (!Slot || (!State.IsNone() && !Slot->Playback.State(State)))
	{
		if (Callback) Callback(FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Stale handle or invalid state")));
		return {};
	}
	const int64 Previous = Slot->Serial;
	if (!Slot->Playback.Start(State))
	{
		if (Callback) Callback(FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Invalid entry")));
		return {};
	}
	Slot->bPaused = false;
	Slot->Serial = Replies.Add(MoveTemp(Callback));
	const FEAnimToken Token{Handle, Slot->Serial};
	if (Previous)
	{
		const auto Result = FEFResult::Cancelled(TEXT("Animation"));
		Replies.Complete(Previous, Result);
		NotifyTerminal({Handle, Previous}, Result);
	}
	if (Find(Handle) && Slot->Serial == Token.Serial)
	{
		const FName InitialState = State.IsNone() ? Slot->Playback.GetProgram()->Entry : State;
		OnStarted.Broadcast(Token, InitialState);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		// A local listener may have retired or replaced the slot synchronously.
		if (!Find(Handle) || Slot->Serial != Token.Serial) return Token;
		if (auto* Bus = UEFMessageSubsystem::Get(this))
		{
			FEAnimStartedMessage Message;
			Message.Token = Token;
			Message.State = InitialState;
			Bus->PublishFrom(this, EAnimMessages::Started, Message);
		}
#endif
	}
	Dispatch(Token);
	return Token;
}

bool UEAnimSubsystem::Finish(FEAnimToken Token, const FEFResult& Result)
{
	auto Slot = Find(Token.Handle);
	if (!Slot || !Token.Serial || Slot->Serial != Token.Serial) return false;
	Slot->Serial = 0;
	Slot->Playback.Windows.Reset();
	Slot->Playback.Claims.Reset();
	Replies.Complete(Token.Serial, Result);
	NotifyTerminal(Token, Result);
	return true;
}

bool UEAnimSubsystem::Release(FEAnimHandle Handle)
{
	auto Slot = Find(Handle);
	if (!Slot) return false;
	Slots[Handle.Slot].Reset();
	FreeSlots.Add(Handle.Slot);
	if (Slot->Serial)
	{
		auto Result = FEFResult::Cancelled(TEXT("Animation"));
		Replies.Complete(Slot->Serial, Result);
		NotifyTerminal({Handle, Slot->Serial}, Result);
	}
	return true;
}

bool UEAnimSubsystem::Stop(FEAnimToken Token)
{
	return Finish(Token, FEFResult::Cancelled(TEXT("Animation")));
}

bool UEAnimSubsystem::Pause(FEAnimToken Token, bool bPaused)
{
	auto Slot = Find(Token.Handle);
	if (!Slot || !Token.Serial || Token.Serial != Slot->Serial) return false;
	Slot->bPaused = bPaused;
	return true;
}

bool UEAnimSubsystem::Seek(FEAnimToken Token, double Seconds)
{
	auto Slot = Find(Token.Handle);
	if (!Slot || !Token.Serial || Token.Serial != Slot->Serial || !FMath::IsFinite(Seconds) || Seconds < 0) return false;
	Slot->Playback.Seek(Seconds);
	OnSeek.Broadcast(Token, Seconds);
	return true;
}

void UEAnimSubsystem::NotifyTerminal(FEAnimToken Token, const FEFResult& Result)
{
	OnTerminal.Broadcast(Token, Result);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	// World teardown keeps local completion semantics, but has no live playback context.
	if (!WorldId) return;
	if (auto* Bus = UEFMessageSubsystem::Get(this))
	{
		FEAnimTerminalMessage Message;
		Message.Token = Token;
		Message.Result = Result;
		Bus->PublishFrom(this, EAnimMessages::Terminal, Message);
	}
#endif
}

void UEAnimSubsystem::Dispatch(FEAnimToken Token)
{
	auto Slot = Find(Token.Handle);
	if (!Slot || !Token.Serial || Token.Serial != Slot->Serial) return;
	auto Pending = MoveTemp(Slot->Playback.Events);
	for (const auto& Event : Pending)
	{
		if (!Find(Token.Handle) || Slot->Serial != Token.Serial) return;
		OnEvent.Broadcast(Token, Event);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		// Either callback can immediately start a new playback in this slot.
		if (!Find(Token.Handle) || Slot->Serial != Token.Serial) return;
		if (auto* Bus = UEFMessageSubsystem::Get(this))
		{
			FEAnimMarkerMessage Message;
			Message.Token = Token;
			Message.Marker = Event;
			Bus->PublishFrom(this, EAnimMessages::Marker, Message);
		}
#endif
	}
}

bool UEAnimSubsystem::StepSlot(FEAnimStep Step, EEAnimDriver Driver)
{
	auto Slot = Find(Step.Handle);
	if (!Slot || Slot->Driver != Driver || Slot->bStepping || !Slot->Serial || Step.Seconds < 0 ||
		!FMath::IsFinite(Step.Seconds) || !FMath::IsFinite(Step.PresentationSeconds) ||
		!(Step.Distance >= 0) || !FMath::IsFinite(Step.Distance) ||
		!(Step.ExternalTime >= 0) || !FMath::IsFinite(Step.ExternalTime)) return false;
	TGuardValue<bool> Guard(Slot->bStepping, true);
	const FEAnimToken Token{Step.Handle, Slot->Serial};
	if (Slot->bPaused) return true;
	if (!Slot->Playback.Submit(Step.Inputs)) return false;
	if (!Step.Trigger.IsNone())
	{
		Slot->Playback.Trigger(Step.Trigger);
		Dispatch(Token);
		if (!Find(Token.Handle) || Slot->Serial != Token.Serial) return true;
	}
	Slot->Playback.AdvanceClocks(Step.Seconds, Step.PresentationSeconds < 0 ? Step.Seconds : Step.PresentationSeconds,
		Step.Distance, Step.ExternalTime);
	OnStep.Broadcast(Token, Step);
	Dispatch(Token);
	if (Slot->Playback.Finished()) Finish(Token, FEFResult::Success(TEXT("Animation")));
	return true;
}

bool UEAnimSubsystem::Submit(FEAnimStep Step) { return StepSlot(MoveTemp(Step), EEAnimDriver::Program); }
bool UEAnimSubsystem::SubmitFace(FEAnimToken Token, FName Head, int64 LineSerial, double PresentationSeconds,
	const TMap<FName,float>& Values, float Confidence)
{
	const auto Slot = Find(Token.Handle);
	return Slot && Token.Serial && Slot->Serial == Token.Serial && !Slot->bPaused &&
		Slot->Playback.SubmitFace(Head, LineSerial, PresentationSeconds, Values, Confidence);
}
bool UEAnimSubsystem::Advance(FEAnimHandle Handle, double Seconds)
{
	FEAnimStep Step;
	Step.Handle = Handle;
	Step.Seconds = Seconds;
	return Submit(MoveTemp(Step));
}

bool UEAnimSubsystem::AdvanceComponent(FEAnimHandle Handle, double Seconds)
{
	FEAnimStep Step;
	Step.Handle = Handle;
	Step.Seconds = Seconds;
	return StepSlot(MoveTemp(Step), EEAnimDriver::Component);
}

int32 UEAnimSubsystem::AdvanceBatch(const TArray<FEAnimStep>& Steps)
{
	TSet<int32> Advanced;
	for (const auto& Step : Steps)
		if (!Advanced.Contains(Step.Handle.Slot) && StepSlot(Step, EEAnimDriver::Batch)) Advanced.Add(Step.Handle.Slot);
	return Advanced.Num();
}

int32 UEAnimSubsystem::EvaluateBatch(TConstArrayView<FEAnimHandle> Handles, TArray<TArray<FTransform>>& Poses, bool bShare) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ExtendedAnimation_EvaluateBatch);
	FEAnimPoseCache Cache;
	Poses.Reset(Handles.Num());
	int32 Evaluated = 0;
	for (const auto& Handle : Handles)
	{
		auto& Out = Poses.AddDefaulted_GetRef();
		const auto* Playback = Inspect(Handle);
		if (Playback && Playback->Evaluate(Out, bShare ? &Cache : nullptr)) ++Evaluated;
	}
	return Evaluated;
}

bool UEAnimSubsystem::QuerySocket(FEAnimHandle Handle, FName Socket, FTransform& Transform) const
{
	const auto* P = Inspect(Handle);
	return P && P->Socket(Socket, Transform);
}

int64 UEAnimSubsystem::Preload(TSoftObjectPtr<UEAnimMotionProgram> Asset, FReply Callback)
{
	if (!WorldId)
	{
		if (Callback) Callback(FEFResult::Cancelled(TEXT("Animation")));
		return 0;
	}
	const int64 Id = Loads.Add(MoveTemp(Callback));
	const int64 Lifetime = WorldId;
	InFlight.Add(Id);
	auto Complete = [Weak = TWeakObjectPtr<UEAnimSubsystem>(this), Id, Asset, Lifetime]()
	{
		auto* Self = Weak.Get();
		if (!Self || Self->WorldId != Lifetime || !Self->InFlight.Contains(Id)) return;
		UEAnimMotionProgram* P = EFAssets::TryResolve(Asset);
		if (P) Self->Ready.Add(Id, TStrongObjectPtr<UEAnimMotionProgram>(P));
		Self->InFlight.Remove(Id);
		Self->Loads.Complete(Id, P ? FEFResult::Success(TEXT("Animation")) :
			FEFResult::InvalidArgument(TEXT("Animation"), TEXT("Missing program")));
	};
	if (Asset.IsValid() || Asset.IsNull()) Complete();
	else
	{
		auto Cancel = EAnimAssetLoading::Request(this, TEXT("Animation.Program"), UEAnimMotionProgram::StaticClass(),
			{Asset.ToSoftObjectPath()}, Complete);
		if (!Cancel) Complete();
		else if (auto* Pending = InFlight.Find(Id)) *Pending = MoveTemp(Cancel);
		else Cancel();
	}
	return Id;
}

bool UEAnimSubsystem::CancelPreload(int64 Request)
{
	if (Ready.Remove(Request)) return true;
	TFunction<void()> Pending;
	if (!InFlight.RemoveAndCopyValue(Request, Pending)) return false;
	if (Pending) Pending();
	Loads.Complete(Request, FEFResult::Cancelled(TEXT("Animation")));
	return true;
}

UEAnimMotionProgram* UEAnimSubsystem::Loaded(int64 Request) const
{
	const auto* P = Ready.Find(Request);
	return P ? P->Get() : nullptr;
}

UEAnimPlaybackComponent::UEAnimPlaybackComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

FEFResult UEAnimPlaybackComponent::Bind()
{
	UEAnimSubsystem* WorldRuntime = GetWorld() ? GetWorld()->GetSubsystem<UEAnimSubsystem>() : nullptr;
	if (!WorldRuntime) return FEFResult::NotAvailable(TEXT("Animation"), TEXT("No world"));
	FEFResult Result;
	auto* Source = Program.Get();
	if (!Source && Bank)
	{
		Source = NewObject<UEAnimMotionProgram>(this);
		Source->Bank = Bank;
		Source->PopulateFromBank();
	}
	const auto NewHandle = WorldRuntime->Acquire(Source, EEAnimDriver::Component, Result);
	if (!Result.IsSuccess()) return Result;
	const auto OldHandle = Active.Handle;
	Active = {NewHandle, 0};
	GarmentState.Reset();
	bSurfacePaused = false;
	Runtime = WorldRuntime;
	WorldRuntime->Release(OldHandle);
	if (Active.Handle == NewHandle) PrepareSurface(Source->Bank);
	return Result;
}

void UEAnimPlaybackComponent::PrepareSurface(UEAnimMotionBank* Source)
{
#if !UE_SERVER
	SurfaceError.Reset();
	bLoadingParts = false;
	if (CancelParts) CancelParts();
	CancelParts = nullptr;
	if (!Surface || !FApp::CanEverRender() || Source->Parts.IsEmpty() || GetNetMode() == NM_DedicatedServer) return;
	TArray<FSoftObjectPath> Paths;
	for (const auto& Slot : Source->Parts) Paths.Add(Slot.Part.ToSoftObjectPath());
	bLoadingParts = true;
	const auto Handle = Active.Handle;
	auto Complete = [Weak = TWeakObjectPtr<UEAnimPlaybackComponent>(this), Handle]()
	{
		auto* Self = Weak.Get();
		if (!Self || !Self->Runtime.IsValid() || Self->Active.Handle != Handle || !Self->bLoadingParts) return;
		Self->bLoadingParts = false;
		Self->CancelParts = nullptr;
		const auto* P = Self->Runtime->Inspect(Handle);
		if (!P || !Self->Surface) return;
		auto* Assets = P->GetProgram()->Bank.Get();
		TArray<UEAnimPart*> Parts;
		for (const auto& Slot : Assets->Parts) Parts.Add(EFAssets::TryResolve(Slot.Part));
		if (Self->Surface->Configure(Assets, Parts, Self->SurfaceError) && Self->Active.Serial) Self->Present(true);
	};
	auto Cancel = EAnimAssetLoading::Request(this, TEXT("Animation.Parts"), UEAnimPart::StaticClass(), MoveTemp(Paths), Complete);
	if (!Cancel) Complete();
	else if (bLoadingParts && Active.Handle == Handle) CancelParts = MoveTemp(Cancel);
	else Cancel();
#endif
}

bool UEAnimPlaybackComponent::Play(FName State)
{
	if ((!Runtime.IsValid() || !Runtime->Inspect(Active.Handle)) && !Bind().IsSuccess()) return false;
	const auto Next = Runtime->Play(Active.Handle, State);
	if (!Next.Serial) return false;
	Active = Next;
	bSurfacePaused = false;
	Present(true);
	return true;
}

bool UEAnimPlaybackComponent::Pause(bool bPaused)
{
	if (!Runtime.IsValid() || !Runtime->Pause(Active, bPaused)) return false;
	bSurfacePaused = bPaused;
	return true;
}
bool UEAnimPlaybackComponent::Stop() { return Runtime.IsValid() && Runtime->Stop(Active); }
bool UEAnimPlaybackComponent::Seek(double Seconds)
{
	if (!Runtime.IsValid() || !Runtime->Seek(Active, Seconds)) return false;
	Present(true);
	return true;
}

void UEAnimPlaybackComponent::BeginPlay()
{
	Super::BeginPlay();
	if (bAutoPlay) Play(NAME_None);
}

void UEAnimPlaybackComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	bLoadingParts = false;
	if (CancelParts) CancelParts();
	CancelParts = nullptr;
	if (Runtime.IsValid()) Runtime->Release(Active.Handle);
	Active = {};
	Runtime.Reset();
	GarmentState.Reset();
	Super::EndPlay(Reason);
}

void UEAnimPlaybackComponent::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaSeconds, TickType, TickFunction);
	if (Runtime.IsValid() && Runtime->AdvanceComponent(Active.Handle, DeltaSeconds)) Present(false, bSurfacePaused ? 0 : DeltaSeconds);
}

void UEAnimPlaybackComponent::Present(bool bReset, double DeltaSeconds)
{
#if !UE_SERVER
	if (!Surface || bLoadingParts || !Runtime.IsValid() || !FApp::CanEverRender()) return;
	const auto* P = Runtime->Inspect(Active.Handle);
	if (!P) return;
	FEAnimSurfaceFrame Frame;
	if (!P->BuildSurfaceFrame(Frame)) return;
	Frame.bResetHistory = bReset;
	const FEAnimGarment* Mapped = nullptr;
	for (const auto& Garment : P->GetProgram()->Garments)
	{
		if (Garment.RenderMap.IsEmpty()) continue;
		if (Mapped)
		{
			SurfaceError = TEXT("One mapped garment per presentation component is supported.");
			return;
		}
		Mapped = &Garment;
	}
	if (Mapped)
	{
		if (!GarmentState) GarmentState = MakeShared<FEAnimFabric>();
		if (bReset) GarmentState->Reset();
		const bool bTeleported = LastTeleport != Surface->GetTeleportSerial();
		LastTeleport = Surface->GetTeleportSerial();
		TArray<FTransform> Pose;
		if (Frame.ComponentPose.IsEmpty() && !P->Evaluate(Pose))
		{
			SurfaceError = TEXT("Could not evaluate authoritative garment pins.");
			return;
		}
		const auto& Bones = Frame.ComponentPose.IsEmpty() ? Pose : Frame.ComponentPose;
		if (!GarmentState->Simulate(*Mapped, *P->GetProgram()->Bank->Rig, Bones, DeltaSeconds, GarmentColliders, bTeleported))
		{
			SurfaceError = TEXT("Invalid garment drivers, constraints or simulation time.");
			return;
		}
		if (!FEAnimGarmentSurface::Apply(*Mapped, *GarmentState, Frame, SurfaceError)) return;
	}
	else GarmentState.Reset();
	if (!Surface->SubmitFrame(Frame, SurfaceError)) return;
	if (const FEAnimFace* Face = P->GetFace())
	{
		for (const auto& Pair : Face->Parameters) Surface->SetScalarParameterValueOnMaterials(Pair.Key, Pair.Value);
	}
#endif
}

bool FEAnimPlayback::BuildSurfaceFrame(FEAnimSurfaceFrame& Frame) const
{
	Frame = {};
	if (!Program.IsValid() || Tracks.IsEmpty()) return false;
	if (Face && Face->Shapes.Num())
	{
		const auto Shape = Face->Shapes.CreateConstIterator();
		Frame.MorphId = Shape.Key();
		Frame.Morph = Shape.Value();
	}
	const auto* Base = State(CurrentState());
	if (!Base || !Base->Layer.IsNone() || Tracks.Num() > 2 || !Outgoing.IsEmpty() ||
		!Program->Constraints.IsEmpty() || !Program->Channels.IsEmpty())
		return Evaluate(Frame.ComponentPose);
	for (const auto& T : Tracks)
	{
		const auto* S = State(T.State);
		if (!S) return false;
		const auto* L = Layer(S->Layer);
		// Normalized peer groups are composed once on CPU and delivered as a
		// finished palette so both renderer modes use exactly the same channels.
		if (L && !L->PeerSet.IsNone()) return Evaluate(Frame.ComponentPose);
		if (Influence(L) <= 0) continue;
		if (Frame.Base.IsNone()) { Frame.Base = S->Clip; Frame.BaseSeconds = T.Seconds; }
		else
		{
			if (!Frame.Overlay.IsNone()) return false;
			Frame.Overlay = S->Clip;
			Frame.OverlaySeconds = T.Seconds;
			Frame.Weight = Influence(L);
			if (L) { Frame.Mask = Weights(L->Mask); Frame.bAdditive = L->Mode == EEAnimLayerMode::Additive; }
		}
	}
	return !Frame.Base.IsNone();
}
