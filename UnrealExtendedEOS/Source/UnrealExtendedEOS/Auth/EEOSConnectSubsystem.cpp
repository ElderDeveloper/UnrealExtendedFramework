// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EEOSConnectSubsystem.h"
#include "Auth/EEOSAuthSubsystem.h"
#include "Shared/EEOSNativeOperation.h"
#include "Engine/GameInstance.h"
#include "OnlineSubsystemUtils.h"
#include "Shared/EEOSBlueprintLibrary.h"
#include "UnrealExtendedEOS.h"

#include "eos_connect.h"
#include "eos_connect_types.h"
#include "eos_sdk.h"

/** Keeps the originating SDK platform alive until the terminal callback; UObject ownership stays weak. */
struct FEEOSConnectCallbackContext
{
	TWeakObjectPtr<UEEOSConnectSubsystem> Self;
	TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform;
	FEEOSRequestContext Context;
	FEEOSNativeOperationLease Lease;
	int64 RequestId = 0;
	FName Operation;
	/** A transfer only: the product user that is gone afterwards, and the one that stays. */
	FString DiscardedProductUserId;
	FString PreservedProductUserId;
};

void UEEOSConnectSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LastIdentityGeneration = CaptureEOSContext().Generation;
	ConnectWatcher = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEEOSConnectSubsystem::TickConnectIdentity), 0.5f);
}

void UEEOSConnectSubsystem::Deinitialize()
{
	BeginEOSShutdown(); bShuttingDown = true;
	if (ConnectWatcher.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(ConnectWatcher);
	ConnectWatcher.Reset(); CancelSDKMutation();
	CachedContinuanceToken = nullptr;
	if (UEEOSAuthSubsystem* Auth = GetAuth()) Auth->OnConnectLoginComplete.RemoveDynamic(this, &UEEOSConnectSubsystem::HandleAuthConnectLoginComplete);
	ActiveDeviceLogin = NAME_None;
	Super::Deinitialize();
}

UEEOSAuthSubsystem* UEEOSConnectSubsystem::GetAuth() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetSubsystem<UEEOSAuthSubsystem>() : nullptr;
}

bool UEEOSConnectSubsystem::ConnectLogin()
{
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("ConnectLogin"));
		OnConnectLoginComplete.Broadcast(false, TEXT(""));
		return false;
	}

	const FString ProductUserId = GetProductUserId();
	if (!ProductUserId.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::ConnectLogin — Connected with Product User ID: %s"), *FEEOSNativeOperationLease::SafeField(ProductUserId));
		OnConnectLoginComplete.Broadcast(true, ProductUserId);
		return true;
	}

	UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::ConnectLogin — No Connect session (no Product User ID) found, please login via Auth first"));
	OnConnectLoginComplete.Broadcast(false, TEXT(""));
	return false;
}

// ── Device ID logins ─────────────────────────────────────────────────────────
//
// The engine's online subsystem has no Device ID login, so these run through the auth subsystem, which talks to the SDK.
// It runs one Connect login at a time: once it has accepted ours, its next completion is ours.

bool UEEOSConnectSubsystem::CreateDeviceId()
{
	return StartDeviceLogin(TEXT("CreateDeviceId"), TEXT("Player"));
}

bool UEEOSConnectSubsystem::LoginWithDeviceId(const FString& DisplayName)
{
	return StartDeviceLogin(TEXT("LoginWithDeviceId"), DisplayName);
}

bool UEEOSConnectSubsystem::StartDeviceLogin(FName Operation, const FString& DisplayName)
{
	if (bShuttingDown || !ActiveDeviceLogin.IsNone())
	{
		RejectOperation(Operation, EEOSOperationCode::Busy, TEXT("Another admitted request already owns this operation."));
		return false;
	}
	UEEOSAuthSubsystem* Auth = GetAuth();
	if (!Auth)
	{
		FinishDeviceLogin(Operation, false, FString(), TEXT("The EOS auth subsystem is not available."));
		return false;
	}

	// Bound before the call: a login that cannot start answers within it.
	ActiveDeviceLogin = Operation;
	Auth->OnConnectLoginComplete.AddUniqueDynamic(this, &UEEOSConnectSubsystem::HandleAuthConnectLoginComplete);
	const bool bStarted = Auth->ConnectLoginWithDeviceId(DisplayName);
	if (ActiveDeviceLogin.IsNone()) return bStarted;
	if (!bStarted)
	{
		// Refused without an answer: another login or logout has the identity.
		ActiveDeviceLogin = NAME_None;
		Auth->OnConnectLoginComplete.RemoveDynamic(this, &UEEOSConnectSubsystem::HandleAuthConnectLoginComplete);
		RejectOperation(Operation, EEOSOperationCode::Busy, TEXT("Another plugin identity operation is pending."));
		return false;
	}
	BeginOperation(Operation);
	return true;
}

void UEEOSConnectSubsystem::HandleAuthConnectLoginComplete(bool bSuccess, const FString& ProductUserId, const FString& ErrorMessage)
{
	if (bShuttingDown || ActiveDeviceLogin.IsNone()) return;
	const FName Operation = ActiveDeviceLogin;
	ActiveDeviceLogin = NAME_None;
	if (UEEOSAuthSubsystem* Auth = GetAuth()) Auth->OnConnectLoginComplete.RemoveDynamic(this, &UEEOSConnectSubsystem::HandleAuthConnectLoginComplete);
	FinishDeviceLogin(Operation, bSuccess, ProductUserId, ErrorMessage);
}

void UEEOSConnectSubsystem::FinishDeviceLogin(FName Operation, bool bSuccess, const FString& ProductUserId, const FString& Error)
{
	const auto Outcome = CompleteOperation(Operation, bSuccess, bSuccess ? EEOSOperationCode::Succeeded : EEOSOperationCode::NativeFailure,
		bSuccess ? FString(TEXT("Device login completed.")) : Error.IsEmpty() ? FString(TEXT("The device login was canceled.")) : Error, ProductUserId);
	FEEOSOutcomeDispatchScope Dispatch(this, Outcome);
	if (bSuccess)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::%s — Signed in with a Device ID: %s"), *Operation.ToString(), *FEEOSNativeOperationLease::SafeField(ProductUserId));
	}
	else
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::%s — Failed: %s"), *Operation.ToString(), *FEEOSNativeOperationLease::SafeField(Error));
	}
	if (Operation == TEXT("CreateDeviceId")) OnDeviceIdCreated.Broadcast(bSuccess);
	else OnConnectLoginComplete.Broadcast(bSuccess, ProductUserId);
	OnOperationCompleted.Broadcast(Outcome);
}

bool UEEOSConnectSubsystem::DeleteDeviceId()
{
	if (bShuttingDown) return false;
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("DeleteDeviceId"));
		OnDeviceIdDeleted.Broadcast(false);
		return false;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("DeleteDeviceId"), TEXT("CapabilityUnavailable"));
		OnDeviceIdDeleted.Broadcast(false);
		return false;
	}

	EOS_HConnect ConnectHandle = EOS_Platform_GetConnectInterface(PlatformHandle);
	if (!ConnectHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("DeleteDeviceId"), TEXT("CapabilityUnavailable"));
		OnDeviceIdDeleted.Broadcast(false);
		return false;
	}

	EOS_Connect_DeleteDeviceIdOptions Options = {};
	Options.ApiVersion = EOS_CONNECT_DELETEDEVICEID_API_LATEST;

	// Store weak ref for the static callback — the EOS platform outlives this subsystem
	TWeakObjectPtr<UEEOSConnectSubsystem> WeakThis(this);
	auto* Context = BeginSDKMutation(TEXT("DeleteDeviceId"));
	if (!Context) return false;
	EOS_Connect_DeleteDeviceId(ConnectHandle, &Options, Context,
		[](const EOS_Connect_DeleteDeviceIdCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FEEOSConnectCallbackContext> Ctx(static_cast<FEEOSConnectCallbackContext*>(Data->ClientData));
			UEEOSConnectSubsystem* Self = Ctx.IsValid() ? Ctx->Self.Get() : nullptr;
			if (!Self || Self->bShuttingDown || Self->ActiveSDKMutation != Ctx->RequestId) return;
			if (!Self->IsEOSContextCurrent(Ctx->Context))
			{ Self->LogCallbackDisposition(Ctx->Operation, Ctx->RequestId, TEXT("StaleGeneration"), Ctx->Context.Generation); Ctx->Lease.Reset(); Self->CancelSDKMutation(); return; }
			Ctx->Lease.Reset();
			const auto Outcome = Self->FinishSDKMutation(Data->ResultCode == EOS_EResult::EOS_Success, ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			FEEOSOutcomeDispatchScope Dispatch(Self, Outcome);

			const bool bSuccess = (Data->ResultCode == EOS_EResult::EOS_Success);
			if (bSuccess)
			{
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::DeleteDeviceId — Device ID deleted successfully"));
			}
			else
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::DeleteDeviceId — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			}
			Self->OnDeviceIdDeleted.Broadcast(bSuccess); Self->OnOperationCompleted.Broadcast(Outcome);
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::DeleteDeviceId — Deleting device ID..."));
	return true;
}

bool UEEOSConnectSubsystem::LinkAccount(EEOSExternalCredentialType CredentialType, const FString& Token)
{
	if (bShuttingDown) return false;
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("LinkAccount"));
		OnAccountLinked.Broadcast(false);
		return false;
	}

	if (!CachedContinuanceToken)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::LinkAccount — No ContinuanceToken available. "
			"A ContinuanceToken is obtained when a Connect login returns EOS_InvalidUser. "
			"Listen for OnInvalidUserDetected and call LinkAccount within that flow."));
		OnAccountLinked.Broadcast(false);
		return false;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("LinkAccount"), TEXT("CapabilityUnavailable"));
		OnAccountLinked.Broadcast(false);
		return false;
	}

	EOS_HConnect ConnectHandle = EOS_Platform_GetConnectInterface(PlatformHandle);
	if (!ConnectHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("LinkAccount"), TEXT("CapabilityUnavailable"));
		OnAccountLinked.Broadcast(false);
		return false;
	}

	// Get current user's Product User ID (may be null if linking creates a new user)
	EOS_ProductUserId LocalPUID = nullptr;
	if (const FString LocalProductUserId = GetLocalProductUserId(); !LocalProductUserId.IsEmpty())
	{
		LocalPUID = EOS_ProductUserId_FromString(TCHAR_TO_UTF8(*LocalProductUserId));
	}

	// The ContinuanceToken is single-use — consume it NOW (move into a local and clear
	// the cache before the SDK call) so a fresh token stored mid-flight by a new
	// EOS_InvalidUser login can never be clobbered when this call's callback lands (m4).
	const EOS_ContinuanceToken ConsumedToken = CachedContinuanceToken;


	EOS_Connect_LinkAccountOptions Options = {};
	Options.ApiVersion = EOS_CONNECT_LINKACCOUNT_API_LATEST;
	Options.ContinuanceToken = ConsumedToken;
	Options.LocalUserId = LocalPUID;

	auto* Context = BeginSDKMutation(TEXT("LinkAccount"));
	if (!Context) return false;
	CachedContinuanceToken = nullptr;
	EOS_Connect_LinkAccount(ConnectHandle, &Options, Context,
		[](const EOS_Connect_LinkAccountCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FEEOSConnectCallbackContext> Ctx(static_cast<FEEOSConnectCallbackContext*>(Data->ClientData));
			UEEOSConnectSubsystem* Self = Ctx.IsValid() ? Ctx->Self.Get() : nullptr;
			if (!Self || Self->bShuttingDown || Self->ActiveSDKMutation != Ctx->RequestId) return;
			if (!Self->IsEOSContextCurrent(Ctx->Context))
			{ Self->LogCallbackDisposition(Ctx->Operation, Ctx->RequestId, TEXT("StaleGeneration"), Ctx->Context.Generation); Ctx->Lease.Reset(); Self->CancelSDKMutation(); return; }
			Ctx->Lease.Reset();
			const auto Outcome = Self->FinishSDKMutation(Data->ResultCode == EOS_EResult::EOS_Success, ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			FEEOSOutcomeDispatchScope Dispatch(Self, Outcome);

			// The consumed ContinuanceToken was already cleared from the cache at call
			// time (single-use, m4) — do NOT clear the member here: it may already hold
			// a fresh token stored by a newer EOS_InvalidUser login.

			const bool bSuccess = (Data->ResultCode == EOS_EResult::EOS_Success);
			if (bSuccess)
			{
				char PUIDBuffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
				int32_t BufferSize = sizeof(PUIDBuffer);
				EOS_ProductUserId_ToString(Data->LocalUserId, PUIDBuffer, &BufferSize);
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::LinkAccount — Account linked successfully. PUID: %s"), *FEEOSNativeOperationLease::SafeField(ANSI_TO_TCHAR(PUIDBuffer)));
			}
			else
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::LinkAccount — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			}
			Self->OnAccountLinked.Broadcast(bSuccess); Self->OnOperationCompleted.Broadcast(Outcome);
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::LinkAccount — Linking account (type=%d) with ContinuanceToken..."), static_cast<int32>(CredentialType));
	return true;
}

bool UEEOSConnectSubsystem::UnlinkAccount(EEOSExternalCredentialType CredentialType)
{
	if (bShuttingDown) return false;
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("UnlinkAccount"));
		OnAccountUnlinked.Broadcast(false);
		return false;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("UnlinkAccount"), TEXT("CapabilityUnavailable"));
		OnAccountUnlinked.Broadcast(false);
		return false;
	}

	EOS_HConnect ConnectHandle = EOS_Platform_GetConnectInterface(PlatformHandle);
	if (!ConnectHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("UnlinkAccount"), TEXT("CapabilityUnavailable"));
		OnAccountUnlinked.Broadcast(false);
		return false;
	}

	// EOS unlinks the account that the local player signed in with.
	const FString ProductUserIdStr = GetLocalProductUserId();
	if (ProductUserIdStr.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::UnlinkAccount — Nobody is signed in with a Product User ID (no Connect session)"));
		OnAccountUnlinked.Broadcast(false);
		return false;
	}
	EOS_ProductUserId ProductUserId = EOS_ProductUserId_FromString(TCHAR_TO_UTF8(*ProductUserIdStr));

	EOS_Connect_UnlinkAccountOptions Options = {};
	Options.ApiVersion = EOS_CONNECT_UNLINKACCOUNT_API_LATEST;
	Options.LocalUserId = ProductUserId;

	auto* Context = BeginSDKMutation(TEXT("UnlinkAccount"));
	if (!Context) return false;
	EOS_Connect_UnlinkAccount(ConnectHandle, &Options, Context,
		[](const EOS_Connect_UnlinkAccountCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FEEOSConnectCallbackContext> Ctx(static_cast<FEEOSConnectCallbackContext*>(Data->ClientData));
			UEEOSConnectSubsystem* Self = Ctx.IsValid() ? Ctx->Self.Get() : nullptr;
			if (!Self || Self->bShuttingDown || Self->ActiveSDKMutation != Ctx->RequestId) return;
			if (!Self->IsEOSContextCurrent(Ctx->Context))
			{ Self->LogCallbackDisposition(Ctx->Operation, Ctx->RequestId, TEXT("StaleGeneration"), Ctx->Context.Generation); Ctx->Lease.Reset(); Self->CancelSDKMutation(); return; }
			Ctx->Lease.Reset();
			const auto Outcome = Self->FinishSDKMutation(Data->ResultCode == EOS_EResult::EOS_Success, ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			FEEOSOutcomeDispatchScope Dispatch(Self, Outcome);

			const bool bSuccess = (Data->ResultCode == EOS_EResult::EOS_Success);
			if (bSuccess)
			{
				// EOS has logged the player out along with it.
				char PUIDBuffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
				int32_t BufferSize = sizeof(PUIDBuffer);
				EOS_ProductUserId_ToString(Data->LocalUserId, PUIDBuffer, &BufferSize);
				if (UEEOSAuthSubsystem* Auth = Self->GetAuth()) Auth->ReplaceOwnConnectLogin(ANSI_TO_TCHAR(PUIDBuffer), FString());
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::UnlinkAccount — Account unlinked successfully"));
			}
			else
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::UnlinkAccount — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			}
			Self->OnAccountUnlinked.Broadcast(bSuccess); Self->OnOperationCompleted.Broadcast(Outcome);
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::UnlinkAccount — Unlinking account (type=%d)..."), static_cast<int32>(CredentialType));
	return true;
}

bool UEEOSConnectSubsystem::TransferDeviceIdAccount(const FString& DeviceIdProductUserId, const FString& ExternalProductUserId, bool bKeepExternalAccountProgression)
{
	if (bShuttingDown) return false;
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("TransferDeviceIdAccount"));
		OnDeviceIdAccountTransferred.Broadcast(false, TEXT(""));
		return false;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("TransferDeviceIdAccount"), TEXT("CapabilityUnavailable"));
		OnDeviceIdAccountTransferred.Broadcast(false, TEXT(""));
		return false;
	}

	EOS_HConnect ConnectHandle = EOS_Platform_GetConnectInterface(PlatformHandle);
	if (!ConnectHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("TransferDeviceIdAccount"), TEXT("CapabilityUnavailable"));
		OnDeviceIdAccountTransferred.Broadcast(false, TEXT(""));
		return false;
	}

	// Accept either bare PUIDs or composite net-id strings; extraction is a no-op for bare ids.
	// EOS_ProductUserId_FromString performs NO validation, so guard on the strings instead.
	const FString DevicePUIDStr = UEEOSBlueprintLibrary::ExtractProductUserId(DeviceIdProductUserId);
	if (DevicePUIDStr.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::TransferDeviceIdAccount — Invalid Device ID Product User ID: %s"), *FEEOSNativeOperationLease::SafeField(DeviceIdProductUserId));
		OnDeviceIdAccountTransferred.Broadcast(false, TEXT(""));
		return false;
	}

	const FString ExternalPUIDStr = UEEOSBlueprintLibrary::ExtractProductUserId(ExternalProductUserId);
	if (ExternalPUIDStr.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::TransferDeviceIdAccount — Invalid external-account Product User ID: %s"), *FEEOSNativeOperationLease::SafeField(ExternalProductUserId));
		OnDeviceIdAccountTransferred.Broadcast(false, TEXT(""));
		return false;
	}

	const EOS_ProductUserId DeviceUserId = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*DevicePUIDStr));
	const EOS_ProductUserId ExternalUserId = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*ExternalPUIDStr));

	// Contract per eos_connect_types.h (EOS_Connect_TransferDeviceIdAccountOptions):
	// - PrimaryLocalUserId:      the logged-in user already associated with a REAL external account;
	//                            its keychain is preserved and receives the Device ID credentials.
	// - LocalDeviceUserId:       the logged-in user originally created via the anonymous Device ID login.
	// - ProductUserIdToPreserve: which of those two keeps its game progression; the other is
	//                            discarded forever.
	EOS_Connect_TransferDeviceIdAccountOptions Options = {};
	Options.ApiVersion = EOS_CONNECT_TRANSFERDEVICEIDACCOUNT_API_LATEST;
	Options.PrimaryLocalUserId = ExternalUserId;
	Options.LocalDeviceUserId = DeviceUserId;
	Options.ProductUserIdToPreserve = bKeepExternalAccountProgression ? ExternalUserId : DeviceUserId;

	auto* Context = BeginSDKMutation(TEXT("TransferDeviceIdAccount"));
	if (!Context) return false;
	Context->DiscardedProductUserId = bKeepExternalAccountProgression ? DevicePUIDStr : ExternalPUIDStr;
	Context->PreservedProductUserId = bKeepExternalAccountProgression ? ExternalPUIDStr : DevicePUIDStr;
	EOS_Connect_TransferDeviceIdAccount(ConnectHandle, &Options, Context,
		[](const EOS_Connect_TransferDeviceIdAccountCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FEEOSConnectCallbackContext> Ctx(static_cast<FEEOSConnectCallbackContext*>(Data->ClientData));
			UEEOSConnectSubsystem* Self = Ctx.IsValid() ? Ctx->Self.Get() : nullptr;
			if (!Self || Self->bShuttingDown || Self->ActiveSDKMutation != Ctx->RequestId) return;
			if (!Self->IsEOSContextCurrent(Ctx->Context))
			{ Self->LogCallbackDisposition(Ctx->Operation, Ctx->RequestId, TEXT("StaleGeneration"), Ctx->Context.Generation); Ctx->Lease.Reset(); Self->CancelSDKMutation(); return; }
			Ctx->Lease.Reset();
			const auto Outcome = Self->FinishSDKMutation(Data->ResultCode == EOS_EResult::EOS_Success, ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			FEEOSOutcomeDispatchScope Dispatch(Self, Outcome);

			if (Data->ResultCode == EOS_EResult::EOS_Success)
			{
				// Data->LocalUserId is the ProductUserIdToPreserve — it now owns the only
				// valid session; the other PUID is gone forever.
				FString PreservedPUID;
				char PUIDBuffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1];
				int32_t BufferSize = sizeof(PUIDBuffer);
				if (EOS_ProductUserId_ToString(Data->LocalUserId, PUIDBuffer, &BufferSize) == EOS_EResult::EOS_Success)
				{
					PreservedPUID = ANSI_TO_TCHAR(PUIDBuffer);
				}
				else
				{
					// m5: the transfer DID succeed — broadcast success with an empty
					// preserved id rather than leaving state un-updated (documented edge
					// in the header).
					UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::TransferDeviceIdAccount — Transfer succeeded but the preserved Product User ID could not be stringified; broadcasting success with an empty PreservedProductUserId"));
				}
				if (UEEOSAuthSubsystem* Auth = Self->GetAuth()) Auth->ReplaceOwnConnectLogin(Ctx->DiscardedProductUserId, Ctx->PreservedProductUserId);
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::TransferDeviceIdAccount — Transfer successful, preserved PUID: %s"), *FEEOSNativeOperationLease::SafeField(PreservedPUID));
				Self->OnDeviceIdAccountTransferred.Broadcast(true, PreservedPUID); Self->OnOperationCompleted.Broadcast(Outcome);
			}
			else
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSConnectSubsystem::TransferDeviceIdAccount — Failed: %s"), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
				Self->OnDeviceIdAccountTransferred.Broadcast(false, TEXT("")); Self->OnOperationCompleted.Broadcast(Outcome);
			}
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem::TransferDeviceIdAccount — Transferring Device ID login '%s' into external account user '%s' (preserving %s)..."),
		*FEEOSNativeOperationLease::SafeField(DevicePUIDStr), *FEEOSNativeOperationLease::SafeField(ExternalPUIDStr), bKeepExternalAccountProgression ? TEXT("external-account progression") : TEXT("device-id progression"));
	return true;
}

FString UEEOSConnectSubsystem::GetProductUserId() const
{
	const FString ProductUserId = GetLocalProductUserId();
	return IsProductUserConnected(ProductUserId) ? ProductUserId : FString();
}

bool UEEOSConnectSubsystem::IsConnected() const
{
	return !GetProductUserId().IsEmpty();
}

FString UEEOSConnectSubsystem::GetDeviceIdDisplayName() const
{
	const UEEOSAuthSubsystem* Auth = GetAuth();
	return Auth ? Auth->GetDeviceIdDisplayName() : FString();
}

bool UEEOSConnectSubsystem::HasContinuanceToken() const
{
	return CaptureEOSContext().Generation == LastIdentityGeneration && CachedContinuanceToken != nullptr;
}

void UEEOSConnectSubsystem::StoreContinuanceToken(EOS_ContinuanceToken Token)
{
	CachedContinuanceToken = Token;
	LastIdentityGeneration = CaptureEOSContext().Generation; // It belongs to the login of this moment.
	if (Token)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSConnectSubsystem: ContinuanceToken stored — LinkAccount is now available"));
		OnInvalidUserDetected.Broadcast(true);
	}
}

FEEOSConnectCallbackContext* UEEOSConnectSubsystem::BeginSDKMutation(FName Operation)
{
	const auto Context = CaptureEOSContext();
	if (bShuttingDown || !Context.Platform.IsValid() || !Context.Identity.IsValid())
	{ RejectOperation(Operation, EEOSOperationCode::UnsupportedCapability, TEXT("Owning identity/platform unavailable.")); return nullptr; }
	if (!SDKMutationLease.TryAcquire(Context.Identity.Get(), TEXT("Identity0"), this, Operation))
	{ RejectOperation(Operation, EEOSOperationCode::Busy, TEXT("Another mutation owns the native identity.")); return nullptr; }
	SDKMutationContext = Context; ActiveSDKOperation = Operation;
	ActiveSDKMutation = BeginOperation(Operation, FString(), SDKMutationLease.GetRequestId());
	return new FEEOSConnectCallbackContext{this, Context.Platform, Context, SDKMutationLease, ActiveSDKMutation, Operation};
}
FEEOSOperationOutcome UEEOSConnectSubsystem::FinishSDKMutation(bool bSuccess, const FString& SDKResult, bool bCanceled)
{
	const auto Outcome = CompleteOperation(ActiveSDKOperation, bSuccess, bCanceled ? EEOSOperationCode::Canceled : bSuccess ? EEOSOperationCode::Succeeded : EEOSOperationCode::NativeFailure,
		bCanceled ? TEXT("Original identity/platform retired; SDK result unobserved.") : bSuccess ? TEXT("Connect mutation completed.") : TEXT("Connect mutation failed."),
		FString(), FString(), bCanceled ? EEOSResultSource::Plugin : EEOSResultSource::SDKCallback, SDKResult);
	SDKMutationLease.Reset(); ActiveSDKMutation = 0; ActiveSDKOperation = NAME_None; return Outcome;
}
void UEEOSConnectSubsystem::CancelSDKMutation()
{
	if (!ActiveSDKMutation) return;
	const FName Operation = ActiveSDKOperation;
	const auto Outcome = FinishSDKMutation(false, FString(), true);
	if (bShuttingDown) return;
	FEEOSOutcomeDispatchScope Dispatch(this, Outcome);
	if (Operation == TEXT("DeleteDeviceId")) OnDeviceIdDeleted.Broadcast(false);
	else if (Operation == TEXT("LinkAccount")) OnAccountLinked.Broadcast(false);
	else if (Operation == TEXT("UnlinkAccount")) OnAccountUnlinked.Broadcast(false);
	else if (Operation == TEXT("TransferDeviceIdAccount")) OnDeviceIdAccountTransferred.Broadcast(false, FString());
	OnOperationCompleted.Broadcast(Outcome);
}
bool UEEOSConnectSubsystem::TickConnectIdentity(float)
{
	if (bShuttingDown) return false;
	const auto Context = CaptureEOSContext();
	if (LastIdentityGeneration != Context.Generation)
	{
		LastIdentityGeneration = Context.Generation;
		CachedContinuanceToken = nullptr;
	}
	if (ActiveSDKMutation && !IsEOSContextCurrent(SDKMutationContext)) CancelSDKMutation();
	return true;
}
