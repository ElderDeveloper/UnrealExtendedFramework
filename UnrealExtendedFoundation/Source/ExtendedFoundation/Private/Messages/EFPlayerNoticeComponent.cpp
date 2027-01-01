// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFPlayerNoticeComponent.h"
#include "Messages/EFMessageCatalog.h"
#include "Messages/EFMessageSubsystem.h"
#include "EFNoticePolicy.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformTime.h"
#include "Misc/Crc.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EFPlayerNotice, "Extended.Message.PlayerNotice");

namespace EFNotices
{
	// The key selects an already configured local route. No remote tag, class, user ID or blob is decoded.
	static uint32 Key(FGameplayTag Channel)
	{
		return FCrc::StrCrc32(*Channel.ToString().ToLower());
	}

	static bool IsAllowed(FGameplayTag Channel)
	{
		const auto* Contract = EFMessages::Find(Channel.GetTagName());
		return Channel.IsValid() && Contract && Contract->Version == EFNoticePolicy::Version &&
			!Contract->bAuthorityOnly && !Contract->bAllowEmpty && !Contract->bAllowDerived &&
			Contract->Resolve && Contract->Resolve() == FEFPlayerNotice::StaticStruct();
	}
}

UEFPlayerNoticeComponent::UEFPlayerNoticeComponent()
{
	// No RPC or replicated component by default. Enable replication on the opted-in controller component.
	SetIsReplicatedByDefault(false);
}

void UEFPlayerNoticeComponent::OnRegister()
{
	Super::OnRegister();
	// Initial replicated properties may notify the local controller before BeginPlay.
	Routes.Reset();
	if (!bEnablePlayerNotices || !GetIsReplicated() || !Cast<APlayerController>(GetOwner()) ||
		AllowedChannels.Num() > EFNoticePolicy::MaxChannels) return;
	for (FGameplayTag Channel : AllowedChannels)
	{
		const uint32 Key = EFNotices::Key(Channel);
		if (!EFNotices::IsAllowed(Channel) || Routes.Contains(Key))
		{
			Routes.Reset();
			return;
		}
		Routes.Add(Key, Channel);
	}
}

void UEFPlayerNoticeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Routes.Reset();
	Sent.Reset();
	Received.Reset();
	Submitted = 0;
	Super::EndPlay(EndPlayReason);
}

bool UEFPlayerNoticeComponent::SendPlayerNotice(FGameplayTag Channel, int64 Sequence, int32 Value)
{
	if (!IsInGameThread() || !IsRegistered() || !bEnablePlayerNotices || !GetIsReplicated()) return false;
	auto* Player = Cast<APlayerController>(GetOwner());
	if (!IsValid(Player) || !Player->HasAuthority() || Player->GetNetMode() == NM_Client ||
		(!Player->IsLocalController() && !Player->GetNetConnection())) return false;
	const uint32 Key = EFNotices::Key(Channel);
	const FGameplayTag* Route = Routes.Find(Key);
	if (!EFNoticePolicy::Accept(bEnablePlayerNotices, Route && *Route == Channel && EFNotices::IsAllowed(Channel),
		EFNoticePolicy::Version, Sequence, Sent.FindRef(Key)) ||
		!EFNoticePolicy::Reserve(FPlatformTime::Seconds(), WindowStarted, Submitted)) return false;

	const int64 Previous = Sent.FindRef(Key);
	Sent.Add(Key, Sequence); // Reserve before calling any code that could re-enter.
	if (Player->IsLocalController())
	{
		if (DeliverLocal(Key, EFNoticePolicy::Version, Sequence, Value)) return true;
		if (Sent.FindRef(Key) == Sequence) Sent.Add(Key, Previous);
		return false;
	}
	ClientReceiveNotice(Key, EFNoticePolicy::Version, Sequence, Value);
	return true;
}

bool UEFPlayerNoticeComponent::ReceiveReplicatedNotice(FGameplayTag Channel, int64 Sequence, int32 Value)
{
	if (!IsInGameThread() || !bEnablePlayerNotices) return false;
	const uint32 Key = EFNotices::Key(Channel);
	const FGameplayTag* Route = Routes.Find(Key);
	return Route && *Route == Channel && DeliverLocal(Key, EFNoticePolicy::Version, Sequence, Value);
}

void UEFPlayerNoticeComponent::ClientReceiveNotice_Implementation(uint32 ChannelKey, uint8 Version, int64 Sequence, int32 Value)
{
	DeliverLocal(ChannelKey, Version, Sequence, Value);
}

bool UEFPlayerNoticeComponent::DeliverLocal(uint32 Key, uint8 Version, int64 Sequence, int32 Value)
{
	auto* Player = Cast<APlayerController>(GetOwner());
	const FGameplayTag* Route = Routes.Find(Key);
	if (!IsRegistered() || !IsValid(Player) || !Player->IsLocalController() || !GetIsReplicated() ||
		!EFNoticePolicy::Accept(bEnablePlayerNotices, Route && EFNotices::IsAllowed(*Route),
			Version, Sequence, Received.FindRef(Key))) return false;
	UEFMessageSubsystem* Bus = UEFMessageSubsystem::Get(Player);
	if (!Bus) return false;
	const int64 Previous = Received.FindRef(Key);
	Received.Add(Key, Sequence);
	FEFPlayerNotice Notice;
	Notice.Recipient = Player;
	Notice.Sequence = Sequence;
	Notice.Value = Value;
	const auto Result = Bus->BroadcastInternal(*Route, FInstancedStruct::Make(Notice), Player, true);
	if (Result == EEFMessageResult::Sent) return true;
	// Never overwrite a newer successful nested delivery or resurrect state after EndPlay.
	if (Received.FindRef(Key) == Sequence) Received.Add(Key, Previous);
	return false;
}
