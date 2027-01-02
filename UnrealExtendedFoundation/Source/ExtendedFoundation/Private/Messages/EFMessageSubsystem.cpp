// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFMessageSubsystem.h"

#include "ExtendedFoundationModule.h"
#include "Messages/EFGameplayAction.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFPlayerNoticeComponent.h"
#include "GameFramework/Actor.h"
#include "Messages/EFGameplayTraceInternal.h"
#include "Messages/EFMessageRefusal.h"
#include "HAL/CriticalSection.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Subsystems/EFSubsystems.h"

namespace EFMessagesPrivate
{
	/** A listener that sends a message that reaches itself again would otherwise never stop. */
	constexpr int32 MaxBroadcastDepth = 16;
	constexpr int32 MaxRecentMessages = 64;

#if !UE_BUILD_SHIPPING
	int32 LogMessages = 0;
	FAutoConsoleVariableRef CVarLogMessages(
		TEXT("Extended.Messages.Log"),
		LogMessages,
		TEXT("1 logs every message sent through the Extended message bus (channel, payload type, listener count)."));

	/** Guards ReportedRefusals: a call from the wrong thread is a refusal too. */
	FCriticalSection RefusalMutex;
#endif
}

void FEFMessageListenerHandle::Unregister()
{
	if (UEFMessageSubsystem* Owner = Subsystem.Get())
	{
		Owner->UnregisterListener(*this);
	}
	Subsystem.Reset();
	Channel = FGameplayTag();
	Id = 0;
}

UEFMessageSubsystem* UEFMessageSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFMessageSubsystem>(WorldContextObject);
}

void UEFMessageSubsystem::Deinitialize()
{
	bClosed = true;
	ListenersByChannel.Reset();
	RecentMessages.Reset();
	OnAnyMessage.Clear();
	Super::Deinitialize();
}

bool UEFMessageSubsystem::Hears(const FListenerEntry& Entry, bool bExactLevel, const UScriptStruct* PayloadStruct)
{
	if (!bExactLevel && Entry.Match == EEFMessageMatch::ExactMatch)
	{
		return false;
	}
	if (Entry.bHasPayloadType)
	{
		const UScriptStruct* Wanted = Entry.PayloadType.Get();
		if (!Wanted || !PayloadStruct || !PayloadStruct->IsChildOf(Wanted))
		{
			return false;
		}
	}
	return true;
}

void UEFMessageSubsystem::BroadcastMessage(FGameplayTag Channel, const FInstancedStruct& Payload)
{
	BroadcastInternal(Channel, Payload, nullptr);
}

EEFMessageResult UEFMessageSubsystem::PublishFrom(const UObject* Source, FGameplayTag Channel, const FInstancedStruct& Payload)
{
	return BroadcastInternal(Channel, Payload, Source);
}

void UEFMessageSubsystem::WarnRefused(UEFMessageSubsystem* Bus, FGameplayTag Name, const UObject* Source, const TCHAR* Reason, const TCHAR* Help)
{
#if !UE_BUILD_SHIPPING
	if (Bus)
	{
		FScopeLock Lock(&EFMessagesPrivate::RefusalMutex);
		bool bKnown = false;
		Bus->ReportedRefusals.Add(TPair<FName, FName>(Name.GetTagName(), FName(Reason)), &bKnown);
		if (bKnown) return;
	}
	const FString From = Source ? TEXT(" from ") + Source->GetClass()->GetName() : FString();
	UE_LOG(LogExtendedFoundation, Warning, TEXT("Message %s%s was not sent (%s): %s.%s"),
		*Name.ToString(), *From, Reason, Help, Bus ? TEXT(" Repeats are not logged.") : TEXT(""));
#endif
}

EEFMessageResult UEFMessageSubsystem::BroadcastInternal(FGameplayTag Channel, const FInstancedStruct& Payload, const UObject* Source, bool bNotice)
{
	if (!IsInGameThread())
	{
		WarnRefused(this, Channel, nullptr, TEXT("NotOnGameThread"), TEXT("send it from the game thread"));
		return EEFMessageResult::Unavailable;
	}
	if (bClosed) return EEFMessageResult::Unavailable;  // the game is ending

	const UScriptStruct* PayloadStruct = Payload.GetScriptStruct();
	const FEFMessageContract* Contract = EFMessages::Find(Channel.GetTagName());
	const FName OwnerName = Contract ? Contract->Owner : NAME_None;
	const auto Reject = [&](EEFMessageResult Result, const TCHAR* Reason, const TCHAR* Help = nullptr)
	{
		if (Help) WarnRefused(this, Channel, Source, Reason, Help);
#if !UE_BUILD_SHIPPING
		if (EFGameplayTrace::IsEnabled())
		{
			EFGameplayTrace::FDispatch Rejected(this, nullptr, IsValid(Source) ? Source : nullptr, Channel,
				PayloadStruct, OwnerName, 0, Current ? Current->PublicationId : 0);
			EFGameplayTrace::Record(this, Rejected.Id, TEXT("Bus"), EEFTraceOutcome::Rejected, Reason);
		}
#endif
		return Result;
	};

	if (!Channel.IsValid())
	{
		UE_LOG(LogExtendedFoundation, Warning, TEXT("BroadcastMessage: the channel is empty; the message was not sent."));
		return Reject(EEFMessageResult::InvalidChannel, TEXT("InvalidChannel"));
	}
	if (BroadcastDepth >= EFMessagesPrivate::MaxBroadcastDepth)
	{
		UE_LOG(LogExtendedFoundation, Error, TEXT("BroadcastMessage: %s was sent from listeners nested %d deep; it was dropped to stop a loop."),
			*Channel.ToString(), BroadcastDepth);
		return Reject(EEFMessageResult::DepthLimit, TEXT("BroadcastDepthLimit"));
	}
	if (!Contract)
	{
		if (bRequireRegisteredChannels)
			return Reject(EEFMessageResult::Unregistered, TEXT("Unregistered"),
				TEXT("no loaded module registers this channel, and bRequireRegisteredChannels is on"));
		UE_LOG(LogExtendedFoundation, Verbose, TEXT("Unregistered project message: %s"), *Channel.ToString());
	}
	else if (!Contract->Accepts(PayloadStruct))
	{
		FString Help;
#if !UE_BUILD_SHIPPING
		const UScriptStruct* Expected = Contract->Resolve ? Contract->Resolve() : nullptr;
		Help = FString::Printf(TEXT("it carries %s, but this channel takes %s"),
			PayloadStruct ? *PayloadStruct->GetName() : TEXT("no payload"), Expected ? *Expected->GetName() : TEXT("no payload"));
#endif
		return Reject(EEFMessageResult::WrongPayload, TEXT("WrongPayload"), *Help);
	}

	if (Source && !IsValid(Source))
		return Reject(EEFMessageResult::Unavailable, TEXT("InvalidSource"), TEXT("its source is being destroyed"));
	const UWorld* SourceWorld = Source ? Source->GetWorld() : nullptr;
	if (Source)
	{
		const UGameInstance* SourceGame = EF::GetGameInstance(Source);
		if ((SourceGame && SourceGame != GetGameInstance()) ||
			(SourceWorld && SourceWorld != GetWorld()))
			return Reject(EEFMessageResult::WrongWorld, TEXT("WrongWorld"), TEXT("its source belongs to another game or world"));
	}

	if (!bNotice && PayloadStruct && PayloadStruct->IsChildOf(FEFPlayerNotice::StaticStruct()))
		return Reject(EEFMessageResult::Unauthorized, TEXT("NoticeRequiresOwnerRoute"),
			TEXT("only UEFPlayerNoticeComponent::SendPlayerNotice sends player notices"));
	const FEFGameplayAction* Action = nullptr;
	if (Channel == EFGameplayActions::Channel)
	{
		// The generic API must enforce exactly the same trust boundary as PublishGameplayAction.
		Action = Payload.GetPtr<FEFGameplayAction>();
		const UWorld* World = GetWorld();
		FEFMessageRefusal Refusal;
		if (!Action) Refusal = { TEXT("WrongPayload"), TEXT("this channel takes EFGameplayAction") };
		else Refusal = EFGameplayActions::Validate(*Action, World);
		if (!Refusal && World->GetGameInstance() != GetGameInstance())
			Refusal = { TEXT("WrongWorld"), TEXT("the world of this game is not set up yet") };
		if (Refusal)
		{
			WarnRefused(this, Action ? Action->ActionTag : Channel, Source, Refusal.Reason, Refusal.Help);
			return Reject(EEFMessageResult::InvalidAction, TEXT("InvalidAction"));
		}
	}
	else if (Contract && Contract->bAuthorityOnly)
	{
		const AActor* Actor = Cast<AActor>(Source);
		if (!SourceWorld || SourceWorld->GetNetMode() == NM_Client ||
			SourceWorld->GetGameInstance() != GetGameInstance() || (Actor && !Actor->HasAuthority()))
			return Reject(EEFMessageResult::Unauthorized, TEXT("AuthorityRequired"), SourceWorld
				? TEXT("only the server may send it")
				: TEXT("only the server may send it, and it names no source in a world. Use PublishFrom"));
	}

	FEFMessageRecord Record;
	Record.Channel = Channel;
	Record.PayloadType = PayloadStruct ? PayloadStruct->GetFName() : NAME_None;
	Record.OwnerModule = OwnerName;
	Record.SourceClass = Source ? Source->GetClass()->GetFName() : NAME_None;
	Record.PublicationId = ++NextPublication;
	Record.ParentPublicationId = Current ? Current->PublicationId : 0;
	Record.TimeSeconds = FPlatformTime::Seconds();
	TGuardValue<const FEFMessageRecord*> Guard(Current, &Record);
	++BroadcastDepth;
	ON_SCOPE_EXIT { --BroadcastDepth; };

#if !UE_BUILD_SHIPPING
	TOptional<EFGameplayTrace::FDispatch> Dispatch;
	if (EFGameplayTrace::IsEnabled())
	{
		Dispatch.Emplace(this, Action, Source, Channel, PayloadStruct, OwnerName, Record.PublicationId, Record.ParentPublicationId);
	}
#endif

	// Collect first, call after: listeners may add or remove listeners while they run.
	struct FMatch
	{
		FGameplayTag ListenerChannel;
		int64 Id;
	};
	TArray<FMatch, TInlineAllocator<8>> Matches;
	bool bFoundDeadOwner = false;

	FGameplayTag Level = Channel;
	bool bExactLevel = true;
	while (Level.IsValid())
	{
		if (const TArray<FListenerEntry>* Entries = ListenersByChannel.Find(Level))
		{
			for (const FListenerEntry& Entry : *Entries)
			{
				if (Entry.IsExpired())
				{
					bFoundDeadOwner = true;
					continue;
				}
				if ((!Entry.bHasSource || Entry.Source.Get() == Source) && Hears(Entry, bExactLevel, PayloadStruct))
				{
					Matches.Add({ Level, Entry.Id });
				}
			}
		}
		Level = Level.RequestDirectParent();
		bExactLevel = false;
	}

	int32 Delivered = 0;
	for (const FMatch& Match : Matches)
	{
		TArray<FListenerEntry>* Entries = ListenersByChannel.Find(Match.ListenerChannel);
		FListenerEntry* Entry = Entries ? Entries->FindByPredicate([&Match](const FListenerEntry& Candidate) { return Candidate.Id == Match.Id; }) : nullptr;
		if (!Entry || !Entry->Callback)
		{
			continue;  // removed by an earlier listener of this message
		}
		if (Entry->IsExpired())
		{
			bFoundDeadOwner = true;
			continue;  // an earlier listener destroyed the owner or source
		}

		// Copy: the callback may remove its own listener, which would free the entry it lives in.
		const FListener Callback = Entry->Callback;
		Callback(Channel, Payload);
		++Delivered;
	}

#if !UE_BUILD_SHIPPING
	if (Dispatch.IsSet() && Dispatch->Id)
	{
		Dispatch->SetDelivered(Delivered);
		EFGameplayTrace::Record(this, Dispatch->Id, TEXT("Bus"), Delivered ? EEFTraceOutcome::Accepted : EEFTraceOutcome::Skipped,
			Delivered ? FString::Printf(TEXT("Delivered to %d listener(s)"), Delivered) : FString(TEXT("NoListeners")));
	}
#endif
	if (bClosed) return EEFMessageResult::Unavailable;
	Record.ListenerCount = Delivered;
	RecordMessage(Record);
	OnAnyMessage.Broadcast(Channel, Payload);

	if (bFoundDeadOwner)
	{
		PruneDeadListeners();
	}
	return EEFMessageResult::Sent;
}

FEFMessageListenerHandle UEFMessageSubsystem::RegisterListener(FGameplayTag Channel, FListener Callback, EEFMessageMatch Match,
	const UScriptStruct* PayloadType, const UObject* Owner)
{
	return AddListener(Channel, MoveTemp(Callback), Match, PayloadType, Owner, nullptr);
}

FEFMessageListenerHandle UEFMessageSubsystem::RegisterListenerFrom(const UObject* Source, FGameplayTag Channel,
	FListener Callback, const UObject* Owner, EEFMessageMatch Match, const UScriptStruct* PayloadType)
{
	if (!IsInGameThread() || bClosed || !IsValid(Source) || EF::GetGameInstance(Source) != GetGameInstance()) return {};
	return AddListener(Channel, MoveTemp(Callback), Match, PayloadType, Owner, Source);
}

FEFMessageListenerHandle UEFMessageSubsystem::AddListener(FGameplayTag Channel, FListener Callback, EEFMessageMatch Match,
	const UScriptStruct* PayloadType, const UObject* Owner, const UObject* Source)
{
	FEFMessageListenerHandle Handle;
	if (!IsInGameThread() || bClosed) return Handle;
	if (!Channel.IsValid() || !Callback)
	{
		UE_LOG(LogExtendedFoundation, Warning, TEXT("RegisterListener: %s; no listener was added."),
			Channel.IsValid() ? TEXT("the callback is empty") : TEXT("the channel is empty"));
		return Handle;
	}

	FListenerEntry& Entry = ListenersByChannel.FindOrAdd(Channel).AddDefaulted_GetRef();
	Entry.Id = ++LastListenerId;
	Entry.Match = Match;
	Entry.PayloadType = PayloadType;
	Entry.bHasPayloadType = PayloadType != nullptr;
	Entry.Owner = Owner;
	Entry.bHasOwner = Owner != nullptr;
	Entry.Source = Source;
	Entry.bHasSource = Source != nullptr;
	Entry.Callback = MoveTemp(Callback);

	Handle.Subsystem = this;
	Handle.Channel = Channel;
	Handle.Id = Entry.Id;
	return Handle;
}

void UEFMessageSubsystem::UnregisterListener(FEFMessageListenerHandle& Handle)
{
	if (Handle.IsValid() && Handle.Subsystem.Get() == this)
	{
		RemoveListener(Handle.Channel, Handle.Id);
	}
	Handle.Subsystem.Reset();
	Handle.Channel = FGameplayTag();
	Handle.Id = 0;
}

void UEFMessageSubsystem::RemoveListener(FGameplayTag Channel, int64 Id)
{
	if (TArray<FListenerEntry>* Entries = ListenersByChannel.Find(Channel))
	{
		Entries->RemoveAll([Id](const FListenerEntry& Entry) { return Entry.Id == Id; });
		if (Entries->Num() == 0)
		{
			ListenersByChannel.Remove(Channel);
		}
	}
}

void UEFMessageSubsystem::PruneDeadListeners()
{
	for (auto It = ListenersByChannel.CreateIterator(); It; ++It)
	{
		It.Value().RemoveAll([](const FListenerEntry& Entry) { return Entry.IsExpired(); });
		if (It.Value().Num() == 0)
		{
			It.RemoveCurrent();
		}
	}
}

int32 UEFMessageSubsystem::CountListeners(FGameplayTag Channel) const
{
	int32 Count = 0;
	FGameplayTag Level = Channel;
	bool bExactLevel = true;
	while (Level.IsValid())
	{
		if (const TArray<FListenerEntry>* Entries = ListenersByChannel.Find(Level))
		{
			for (const FListenerEntry& Entry : *Entries)
			{
				// Source and payload are unknown until publication.
				if ((bExactLevel || Entry.Match == EEFMessageMatch::PartialMatch) && !Entry.IsExpired())
				{
					++Count;
				}
			}
		}
		Level = Level.RequestDirectParent();
		bExactLevel = false;
	}
	return Count;
}

void UEFMessageSubsystem::RecordMessage(const FEFMessageRecord& Record)
{
	if (RecentMessages.Num() >= EFMessagesPrivate::MaxRecentMessages)
	{
		RecentMessages.RemoveAt(0, RecentMessages.Num() - EFMessagesPrivate::MaxRecentMessages + 1, EAllowShrinking::No);
	}
	RecentMessages.Add(Record);
#if !UE_BUILD_SHIPPING
	if (EFMessagesPrivate::LogMessages != 0)
	{
		UE_LOG(LogExtendedFoundation, Display, TEXT("Message %s (%s) -> %d listener(s)"),
			*Record.Channel.ToString(), *Record.PayloadType.ToString(), Record.ListenerCount);
	}
#endif
}
