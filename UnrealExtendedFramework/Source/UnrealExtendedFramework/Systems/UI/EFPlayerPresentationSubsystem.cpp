// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/UI/EFPlayerPresentationSubsystem.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "EFFrameworkMessages.h"
#endif

#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/UI/EFUISemantics.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/ScopeExit.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundMix.h"
#include "Styling/CoreStyle.h"
#include "Systems/Input/EFInputMappingComponent.h"
#include "Systems/Loading/EFLoadingScreenSubsystem.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SViewport.h"
#include "Widgets/Text/STextBlock.h"

namespace EFPlayerPresentation
{
	class SModal : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SModal) {}
			SLATE_DEFAULT_SLOT(FArguments, Content)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args, UEFPlayerPresentationSubsystem* InOwner, int64 InId, int32 InUser)
		{
			Owner = InOwner;
			Id = InId;
			User = InUser;
			ChildSlot
			[
				SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
				.BorderBackgroundColor(FLinearColor(0.f, 0.f, 0.f, .7f))
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				[Args._Content.Widget]
			];
		}
		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual FReply OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Event) override
		{
			if (Owner.IsValid() && static_cast<int32>(Event.GetUserIndex()) == User
				&& Owner->GetTopPlayerModal() == Id
				&& (Event.GetKey() == EKeys::Escape || Event.GetKey() == EKeys::Gamepad_FaceButton_Right))
			{
				if (!Event.IsRepeat()) Owner->PopPlayerModal(Id);
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}
		virtual FReply OnKeyDown(const FGeometry&, const FKeyEvent& Event) override
		{
			if (static_cast<int32>(Event.GetUserIndex()) != User) return FReply::Unhandled();
			const FKey Key = Event.GetKey();
			if (Key == EKeys::Tab || Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::Left || Key == EKeys::Right
				|| Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_DPad_Down
				|| Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_DPad_Right)
			{
				return FReply::Unhandled();
			}
			if (Owner.IsValid() && Owner->GetTopPlayerModal() == Id && !Event.IsRepeat()
				&& (Event.GetKey() == EKeys::Enter || Event.GetKey() == EKeys::Gamepad_FaceButton_Bottom))
			{
				Owner->HandlePresentationCommand(EFUISemantics::Accept);
			}
			return FReply::Handled();
		}
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }

	private:
		TWeakObjectPtr<UEFPlayerPresentationSubsystem> Owner;
		int64 Id = 0;
		int32 User = INDEX_NONE;
	};
}

void UEFPlayerPresentationSubsystem::BindLoading()
{
	if (Loading.IsValid() || bClosing) return;
	UGameInstance* Game = GetLocalPlayer()->GetGameInstance();
	if (auto* Screen = Game ? Game->GetSubsystem<UEFLoadingScreenSubsystem>() : nullptr)
	{
		ObserveLoading(*Screen);
	}
}

void UEFPlayerPresentationSubsystem::ObserveLoading(UEFLoadingScreenSubsystem& Screen)
{
	StopObservingLoading();
	Loading = &Screen;
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	if (auto* Bus = UEFMessageSubsystem::Get(&Screen))
	{
		// Treat messages as invalidations. Read the producer's state to reject fabricated or
		// superseded transitions and never let an old completion release a newer gate.
		const auto Receive = [this](FGameplayTag Channel, const FEFLoadingMessage& Message)
		{
			if (bClosing || !Loading.IsValid()) return;
			FEFLoadingTransition Snapshot;
			if (!Loading->FindLoadingTransition(Message.TransitionId, Snapshot) || Message.Phase != Snapshot.Phase) return;
			if (Channel == EFFrameworkMessages::LoadingFinished)
			{
				if (Snapshot.Phase == EEFLoadingPhase::Finished) TransitionFinished(Snapshot);
			}
			else PhaseChanged(Snapshot);
		};
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 18)
		LoadingPhases = Bus->RegisterListenerFrom<FEFLoadingMessage>(&Screen, EFFrameworkMessages::LoadingPhaseChanged, Receive, this);
		LoadingFinished = Bus->RegisterListenerFrom<FEFLoadingMessage>(&Screen, EFFrameworkMessages::LoadingFinished, Receive, this);
#else
		LoadingPhases = Bus->RegisterListener<FEFLoadingMessage>(EFFrameworkMessages::LoadingPhaseChanged,
			Receive, EEFMessageMatch::ExactMatch, this);
		LoadingFinished = Bus->RegisterListener<FEFLoadingMessage>(EFFrameworkMessages::LoadingFinished,
			Receive, EEFMessageMatch::ExactMatch, this);
#endif
	}
#endif
	if (!LoadingPhases.IsValid() || !LoadingFinished.IsValid())
	{
		LoadingPhases.Unregister();
		LoadingFinished.Unregister();
		Screen.OnLoadingPhaseChangedNative.AddUObject(this, &UEFPlayerPresentationSubsystem::PhaseChanged);
		Screen.OnLoadingTransitionFinishedNative.AddUObject(this, &UEFPlayerPresentationSubsystem::TransitionFinished);
	}
	// A player may join in the middle of a transition.
	PhaseChanged(Screen.GetActiveLoadingTransition());
}

void UEFPlayerPresentationSubsystem::StopObservingLoading()
{
	LoadingPhases.Unregister();
	LoadingFinished.Unregister();
	if (Loading.IsValid())
	{
		Loading->OnLoadingPhaseChangedNative.RemoveAll(this);
		Loading->OnLoadingTransitionFinishedNative.RemoveAll(this);
	}
	Loading.Reset();
}

void UEFPlayerPresentationSubsystem::ConfigureTransitionUI(bool bOfferRetry, FEFInputMappingSpec ModalInput, USoundMix* MusicDuckMix)
{
	if (bClosing) return;
	if (bMixPushed && DuckMix != MusicDuckMix)
	{
		UGameplayStatics::PopSoundMixModifier(GetLocalPlayer(), DuckMix);
		bMixPushed = false;
	}
	DuckMix = MusicDuckMix;
	ModalMapping = ModalInput;
	bRetryEnabled = bOfferRetry;
	if (!bOfferRetry)
	{
		PendingRetry = 0;
		DismissObsoleteRetry();
	}
	BindLoading();
	UpdateAudio();
}

void UEFPlayerPresentationSubsystem::BeginCinematicAudio()
{
	bCinematic = true;
	UpdateAudio();
}

void UEFPlayerPresentationSubsystem::EndCinematicAudio()
{
	bCinematic = false;
	UpdateAudio();
}

void UEFPlayerPresentationSubsystem::UpdateAudio()
{
	ULocalPlayer* Player = GetLocalPlayer();
	const bool bRequested = !bClosing && DuckMix && (bCinematic || LoadingId != 0);
	UGameInstance* Game = bRequested ? Player->GetGameInstance() : nullptr;
	const bool bWanted = Game && Game->GetFirstGamePlayer() == Player && Player->GetWorld();
	if (bWanted == bMixPushed) return;
	if (bWanted) UGameplayStatics::PushSoundMixModifier(Player, DuckMix);
	else UGameplayStatics::PopSoundMixModifier(Player, DuckMix);
	bMixPushed = bWanted;
}

void UEFPlayerPresentationSubsystem::PhaseChanged(const FEFLoadingTransition& Transition)
{
	if (bClosing || Transition.Phase == EEFLoadingPhase::Finished || Transition.TransitionId <= LastFinishedId
		|| Transition.TransitionId <= LoadingId) return;
	LoadingId = Transition.TransitionId;
	PendingRetry = 0;
	CloseWindows();
	UpdateAudio();
}

void UEFPlayerPresentationSubsystem::TransitionFinished(const FEFLoadingTransition& Transition)
{
	if (bClosing || Transition.TransitionId <= LastFinishedId || Transition.TransitionId < LoadingId) return;
	LastFinishedId = Transition.TransitionId;
	LoadingId = 0;
	// Invalid requests can finish before emitting Preparing. Retire any older retry in that case too.
	PendingRetry = 0;
	DismissObsoleteRetry();
	if (bClosing || LastFinishedId != Transition.TransitionId || LoadingId) return;
	UpdateAudio();
	if (bRetryEnabled && !Transition.Result.IsSuccess() && !Transition.Result.IsCancelled())
	{
		PendingRetry = Transition.TransitionId;
		RetryDeadline = FPlatformTime::Seconds() + 10.0;
		ScheduleDelivery();
	}
}

bool UEFPlayerPresentationSubsystem::IsLoading() const
{
	return LoadingId != 0 || (Loading.IsValid() && Loading->IsLoadingScreenVisible());
}

int64 UEFPlayerPresentationSubsystem::GetTopPlayerModal() const
{
	return Windows.IsEmpty() ? 0 : Windows.Last().Id;
}

int64 UEFPlayerPresentationSubsystem::PushPlayerModal(UUserWidget* Widget)
{
	if (bClosing || bMutating || IsLoading() || !IsValid(Widget) || Widget->GetOwningLocalPlayer() != GetLocalPlayer()
		|| Widget->IsInViewport() || Widget->GetParent()) return 0;
	BindLoading();
	const TSharedRef<SWidget> Content = Widget->TakeWidget();
	if (Content->GetParentWidget().IsValid()) return 0;
	return PushLayer(Content, 0);
}

int64 UEFPlayerPresentationSubsystem::PushLayer(const TSharedRef<SWidget>& Content, int64 RetryId)
{
	if (bClosing || bMutating || IsLoading() || !FSlateApplication::IsInitialized() || Windows.Num() >= 32) return 0;
	ULocalPlayer* Player = GetLocalPlayer();
	UGameInstance* Game = Player->GetGameInstance();
	UGameViewportClient* Viewport = Game ? Game->GetGameViewportClient() : nullptr;
	const TSharedPtr<FSlateUser> User = Player->GetSlateUser();
	if (!User.IsValid() || !Viewport || !Viewport->GetGameViewportWidget().IsValid()) return 0;

	FWindow Entry;
	Entry.Id = NextWindowId++;
	Entry.RetryId = RetryId;
	Entry.UserIndex = User->GetUserIndex();
	Entry.Viewport = Viewport;
	Entry.PreviousFocus = FSlateApplication::Get().GetUserFocusedWidget(Entry.UserIndex);
	Entry.Layer = SNew(EFPlayerPresentation::SModal, this, Entry.Id, Entry.UserIndex)[Content];
	const int64 Id = Entry.Id;
	bool bFocused = false;
	ON_SCOPE_EXIT
	{
		if (bCloseRequested) CloseWindows();
		else DismissObsoleteRetry();
	};
	{
		TGuardValue<bool> Guard(bMutating, true);
		if (ModalMapping.IsValid())
		{
			APlayerController* PC = Player->GetPlayerController(GetWorld());
			if (!PC || !PC->IsLocalController()) return 0;
			auto* Input = PC->FindComponentByClass<UEFInputMappingComponent>();
			if (!Input && PC->GetPawn()) Input = PC->GetPawn()->FindComponentByClass<UEFInputMappingComponent>();
			if (!Input || !Input->ApplyInputMappingOverride(this, {ModalMapping}, Entry.Mapping)) return 0;
			Entry.Input = Input;
			// Apply registers a ticket even if a higher priority context wins or the player is gone.
			// A mapping-change listener can also synchronously start travel or destroy the component.
			if (!Entry.Input.IsValid() || !Input->IsInputMappingOverrideApplied(Entry.Mapping)
				|| bClosing || bCloseRequested || IsLoading() || !Entry.Viewport.IsValid()
				|| (RetryId && (!bRetryEnabled || RetryId != PendingRetry)))
			{
				if (Entry.Input.IsValid()) Input->ReleaseInputMappingOverride(Entry.Mapping);
				return 0;
			}
		}
		if (!Windows.IsEmpty()) Windows.Last().Layer->SetVisibility(EVisibility::Collapsed);
		Windows.Add(Entry);
		Viewport->AddViewportWidgetForPlayer(Player, Entry.Layer.ToSharedRef(), 9000 + Windows.Num());
		if (Entry.Layer->GetParentWidget().IsValid())
		{
			auto& App = FSlateApplication::Get();
			bFocused = (Content->SupportsKeyboardFocus() && App.SetUserFocus(Entry.UserIndex, Content, EFocusCause::SetDirectly))
				|| App.SetUserFocus(Entry.UserIndex, Entry.Layer, EFocusCause::SetDirectly);
		}
	}
	// Applying an input mapping can synchronously trigger travel through a project delegate.
	if (bClosing || IsLoading() || bCloseRequested)
	{
		CloseWindows();
		return 0;
	}
	if (!bFocused || (RetryId && (!bRetryEnabled || RetryId != PendingRetry)))
	{
		PopPlayerModal(Id);
		return 0;
	}
	return Id;
}

bool UEFPlayerPresentationSubsystem::PopPlayerModal(int64 WindowId)
{
	if (bMutating || WindowId <= 0 || WindowId != GetTopPlayerModal()) return false;
	ON_SCOPE_EXIT
	{
		if (bCloseRequested) CloseWindows();
		else DismissObsoleteRetry();
	};
	TGuardValue<bool> Guard(bMutating, true);
	FWindow Entry = Windows.Pop();
	auto* Viewport = Entry.Viewport.Get();
	if (Viewport) Viewport->RemoveViewportWidgetForPlayer(GetLocalPlayer(), Entry.Layer.ToSharedRef());
	if (!Windows.IsEmpty()) Windows.Last().Layer->SetVisibility(EVisibility::Visible);
	if (Entry.Input.IsValid()) Entry.Input->ReleaseInputMappingOverride(Entry.Mapping);
	if (!bClosing && FSlateApplication::IsInitialized())
	{
		auto& App = FSlateApplication::Get();
		const auto Prior = Entry.PreviousFocus.Pin();
		if (!Prior || !App.SetUserFocus(Entry.UserIndex, Prior, EFocusCause::SetDirectly))
		{
			if (!Windows.IsEmpty()) App.SetUserFocus(Entry.UserIndex, Windows.Last().Layer, EFocusCause::SetDirectly);
			else if (Entry.Viewport.IsValid()) App.SetUserFocus(Entry.UserIndex, Entry.Viewport->GetGameViewportWidget(), EFocusCause::SetDirectly);
		}
	}
	return true;
}

void UEFPlayerPresentationSubsystem::DismissObsoleteRetry()
{
	if (bMutating || Windows.IsEmpty()) return;
	const int64 Retry = Windows.Last().RetryId;
	if (Retry && (!bRetryEnabled || Retry != LastFinishedId)) PopPlayerModal(GetTopPlayerModal());
}

void UEFPlayerPresentationSubsystem::CloseWindows()
{
	bCloseRequested = bMutating;
	if (!bMutating)
	{
		while (!Windows.IsEmpty() && PopPlayerModal(GetTopPlayerModal())) {}
	}
}

bool UEFPlayerPresentationSubsystem::HandlePresentationCommand(FName Command)
{
	if (Windows.IsEmpty()) return false;
	const int64 Retry = Windows.Last().RetryId;
	if (Command == EFUISemantics::Back) return PopPlayerModal(GetTopPlayerModal());
	if (Command != EFUISemantics::Accept || Retry <= 0 || !PopPlayerModal(GetTopPlayerModal())) return false;
	if (!bClosing && bRetryEnabled && Retry == LastFinishedId && !IsLoading()) OnRetryRequested.Broadcast(Retry);
	return true;
}

bool UEFPlayerPresentationSubsystem::QueuePlayerNotice(FName Key, const FText& Message, int32 Priority, int64 TransitionId)
{
	return OnPlayerNotice.IsBound() && Enqueue(Key, Message, Priority, TransitionId);
}

bool UEFPlayerPresentationSubsystem::Enqueue(FName Key, const FText& Message, int32 Priority, int64 TransitionId)
{
	if (bClosing || Key.IsNone() || Message.IsEmpty() || TransitionId < 0 || Pending.Num() >= 64) return false;
	auto Same = [Key, TransitionId](const auto& Item) { return Item.Key == Key && Item.TransitionId == TransitionId; };
	if (TransitionId > 0 && (Pending.ContainsByPredicate(Same) || Delivered.ContainsByPredicate(Same))) return false;
	const int32 Before = Pending.IndexOfByPredicate([Priority](const FNotice& Item) { return Item.Priority < Priority; });
	Pending.Insert(FNotice{Key, Message, Priority, TransitionId}, Before == INDEX_NONE ? Pending.Num() : Before);
	ScheduleDelivery();
	return true;
}

void UEFPlayerPresentationSubsystem::ScheduleDelivery()
{
	if (!DeliveryTicker.IsValid())
	{
		DeliveryTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &UEFPlayerPresentationSubsystem::Deliver), 0.1f);
	}
}

bool UEFPlayerPresentationSubsystem::Deliver(float)
{
	if (bClosing) return false;
	BindLoading();
	if (!OnPlayerNotice.IsBound()) Pending.Reset();
	if (!PendingRetry && Pending.IsEmpty())
	{
		DeliveryTicker.Reset();
		return false;
	}
	if (IsLoading()) return true;
	if (PendingRetry > 0 && FPlatformTime::Seconds() >= RetryDeadline)
	{
		const int64 Failed = PendingRetry;
		PendingRetry = 0;
		OnRetryUnavailable.Broadcast(Failed);
	}
	else if (!Windows.IsEmpty()) return true;
	else if (PendingRetry > 0)
	{
		const int64 Failed = PendingRetry;
		const auto Accept = [Weak = TWeakObjectPtr<UEFPlayerPresentationSubsystem>(this), Failed]()
		{
			if (Weak.IsValid() && Weak->PendingRetry == 0 && !Weak->Windows.IsEmpty() && Weak->Windows.Last().RetryId == Failed)
				Weak->HandlePresentationCommand(EFUISemantics::Accept);
			return FReply::Handled();
		};
		const auto RetryButton = SNew(SButton).Text(LOCTABLE("ExtendedFramework", "Loading.Retry")).OnClicked_Lambda(Accept);
		const auto Dialog = SNew(SBox).MaxDesiredWidth(500.f)
			[SNew(SBorder).Padding(24.f)
				[SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 16)
					[SNew(STextBlock).Text(LOCTABLE("ExtendedFramework", "Loading.Failure")).AutoWrapText(true)]
					+ SVerticalBox::Slot().AutoHeight()[RetryButton]]];
		if (PushLayer(Dialog, Failed) != 0 && !Windows.IsEmpty() && Windows.Last().RetryId == Failed)
		{
			PendingRetry = 0;
			FSlateApplication::Get().SetUserFocus(Windows.Last().UserIndex, RetryButton, EFocusCause::SetDirectly);
		}
	}
	else if (!Pending.IsEmpty() && OnPlayerNotice.IsBound())
	{
		const FNotice Next = Pending[0];
		Pending.RemoveAt(0);
		if (Next.TransitionId > 0)
		{
			if (Delivered.Num() >= 64) Delivered.RemoveAt(0);
			Delivered.Add(FDelivered{Next.Key, Next.TransitionId});
		}
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		FEFNoticeDeliveredMessage Notice;
		if (const UGameInstance* Game = GetLocalPlayer()->GetGameInstance())
			Notice.LocalPlayerIndex = Game->GetLocalPlayers().IndexOfByKey(GetLocalPlayer());
		Notice.TransitionId = Next.TransitionId;
		Notice.Key = Next.Key;
#endif
		OnPlayerNotice.Broadcast(Next.Key, Next.Message, Next.TransitionId);
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
		if (!bClosing && Notice.LocalPlayerIndex != INDEX_NONE)
		{
			if (auto* Bus = UEFMessageSubsystem::Get(GetLocalPlayer()))
				Bus->PublishFrom(this, EFFrameworkMessages::NoticeDelivered, Notice);
		}
#endif
	}
	if (!OnPlayerNotice.IsBound()) Pending.Reset();
	if (!bClosing && (PendingRetry || !Pending.IsEmpty())) return true;
	DeliveryTicker.Reset();
	return false;
}

void UEFPlayerPresentationSubsystem::Deinitialize()
{
	bClosing = true;
	StopObservingLoading();
	if (DeliveryTicker.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(DeliveryTicker);
	DeliveryTicker.Reset();
	CloseWindows();
	UpdateAudio();
	Pending.Reset();
	Delivered.Reset();
	Super::Deinitialize();
}
