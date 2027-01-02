// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EEOSSanctionsSubsystem.h"
#include "Shared/EEOSNativeOperation.h"
#include "IEOSSDKManager.h"
#include "Shared/EEOSBlueprintLibrary.h"
#include "Shared/EEOSSettings.h"
#include "UnrealExtendedEOS.h"
#include "Async/EFCallContext.h"
#include "OnlineSubsystemUtils.h"

#include "eos_sanctions.h"
#include "eos_sanctions_types.h"
#include "eos_reports.h"
#include "eos_reports_types.h"
#include "eos_sdk.h"

namespace
{
	/** What EOS holds after a query that worked. False when it does not hand out every one of them. */
	bool ReadSanctions(const EOS_HSanctions Handle, const EOS_ProductUserId TargetUserId, TArray<FEEOSSanction>& OutSanctions)
	{
		if (!Handle) return false;
		EOS_Sanctions_GetPlayerSanctionCountOptions CountOptions = {};
		CountOptions.ApiVersion = EOS_SANCTIONS_GETPLAYERSANCTIONCOUNT_API_LATEST;
		CountOptions.TargetUserId = TargetUserId;
		const uint32_t Count = EOS_Sanctions_GetPlayerSanctionCount(Handle, &CountOptions);
		for (uint32_t Index = 0; Index < Count; ++Index)
		{
			EOS_Sanctions_CopyPlayerSanctionByIndexOptions CopyOptions = {};
			CopyOptions.ApiVersion = EOS_SANCTIONS_COPYPLAYERSANCTIONBYINDEX_API_LATEST;
			CopyOptions.TargetUserId = TargetUserId;
			CopyOptions.SanctionIndex = Index;
			EOS_Sanctions_PlayerSanction* Native = nullptr;
			if (EOS_Sanctions_CopyPlayerSanctionByIndex(Handle, &CopyOptions, &Native) != EOS_EResult::EOS_Success || !Native)
			{
				return false;
			}
			FEEOSSanction& Sanction = OutSanctions.AddDefaulted_GetRef();
			Sanction.SanctionId = ANSI_TO_TCHAR(Native->ReferenceId);
			Sanction.Action = ANSI_TO_TCHAR(Native->Action);
			Sanction.TimePlaced = FDateTime::FromUnixTimestamp(Native->TimePlaced);
			Sanction.bIsPermanent = Native->TimeExpires == 0;
			Sanction.TimeExpires = Native->TimeExpires > 0 ? FDateTime::FromUnixTimestamp(Native->TimeExpires) : FDateTime(0);
			EOS_Sanctions_PlayerSanction_Release(Native);
		}
		return true;
	}
}

void UEEOSSanctionsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UEEOSSanctionsSubsystem::Deinitialize()
{
	BeginEOSShutdown();
	Checks.Empty();
	LastCheckedPlayer.Empty();
	Super::Deinitialize();
}

void UEEOSSanctionsSubsystem::QueryActiveSanctions(const FString& TargetUserId)
{
	FCheckRequest Request;
	// Accept a bare PUID or a composite "<EpicAccountId>|<ProductUserId>" net-id string. Every answer
	// (including failures) carries the bare PUID for correlation; empty when unparseable.
	Request.ProductUserId = UEEOSBlueprintLibrary::ExtractProductUserId(TargetUserId);
	Request.CallContext = EFCallContext::GetActive();
	if (Request.ProductUserId.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSSanctionsSubsystem::QueryActiveSanctions — Target '%s' has no Product User ID"), *FEEOSNativeOperationLease::SafeField(TargetUserId));
		HandleCheckAnswer(Request, false, TArray<FEEOSSanction>(), TEXT("The target has no Product User ID."), /*bMayPass*/ false);
		return;
	}
	StartCheck(Request);
}

void UEEOSSanctionsSubsystem::StartCheck(const FCheckRequest& Request)
{
	const TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform = GetOwningEOSPlatform();
	const EOS_HSanctions SanctionsHandle = Platform.IsValid() ? EOS_Platform_GetSanctionsInterface(*Platform) : nullptr;
	if (!SanctionsHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("QueryActiveSanctions"), TEXT("CapabilityUnavailable"));
		HandleCheckAnswer(Request, false, TArray<FEEOSSanction>(), TEXT("EOS is not available."), /*bMayPass*/ false);
		return;
	}

	// The asking user is optional for this query, so a user without a PUID just leaves it null.
	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	const IOnlineIdentityPtr Identity = EOSSub ? EOSSub->GetIdentityInterface() : nullptr;
	const FUniqueNetIdPtr LocalUserId = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : nullptr;
	const FString LocalPUIDStr = LocalUserId.IsValid() ? UEEOSBlueprintLibrary::ExtractProductUserId(LocalUserId->ToString()) : FString();

	// EOS_ProductUserId_FromString performs NO validation; QueryActiveSanctions checked the string.
	EOS_Sanctions_QueryActivePlayerSanctionsOptions Options = {};
	Options.ApiVersion = EOS_SANCTIONS_QUERYACTIVEPLAYERSANCTIONS_API_LATEST;
	Options.TargetUserId = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*Request.ProductUserId));
	Options.LocalUserId = LocalPUIDStr.IsEmpty() ? nullptr : EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*LocalPUIDStr));

	struct FQueryContext
	{
		TWeakObjectPtr<UEEOSSanctionsSubsystem> Self;
		TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform;
		FCheckRequest Request;
	};
	EOS_Sanctions_QueryActivePlayerSanctions(SanctionsHandle, &Options, new FQueryContext{ this, Platform, Request },
		[](const EOS_Sanctions_QueryActivePlayerSanctionsCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			const TUniquePtr<FQueryContext> Ctx(static_cast<FQueryContext*>(Data->ClientData));
			UEEOSSanctionsSubsystem* Self = Ctx ? Ctx->Self.Get() : nullptr;
			if (!Self) return;

			// What EOS says about a player does not depend on who asked, so a login that changed meanwhile is no
			// reason to drop it. The request kept the platform that holds the answer.
			TArray<FEEOSSanction> Sanctions;
			if (Data->ResultCode != EOS_EResult::EOS_Success)
			{
				const FString Error = ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode));
				Self->HandleCheckAnswer(Ctx->Request, false, Sanctions, Error, FEEOSResult::Failure(Error, Error).ToEFResult().bRetryable);
			}
			else if (ReadSanctions(EOS_Platform_GetSanctionsInterface(*Ctx->Platform), Data->TargetUserId, Sanctions))
			{
				Self->HandleCheckAnswer(Ctx->Request, true, Sanctions, FString(), false);
			}
			else
			{
				// Leaving the sanction out would let a banned player pass for clean.
				Self->HandleCheckAnswer(Ctx->Request, false, TArray<FEEOSSanction>(), TEXT("A sanction could not be read."), /*bMayPass*/ true);
			}
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSSanctionsSubsystem::QueryActiveSanctions — Querying sanctions for '%s' (retry %d)..."),
		*FEEOSNativeOperationLease::SafeField(Request.ProductUserId), Request.Retries);
}

void UEEOSSanctionsSubsystem::HandleCheckAnswer(const FCheckRequest& Request, bool bWorked, const TArray<FEEOSSanction>& Sanctions, const FString& Error, bool bMayPass)
{
	if (IsEOSShuttingDown()) return;

	const FString Player = FEEOSNativeOperationLease::SafeField(Request.ProductUserId);
	if (!bWorked && bMayPass && Request.Retries < GetEOSSettings()->SanctionCheckRetries)
	{
		FCheckRequest Next = Request;
		++Next.Retries;
		const float Pause = FMath::Pow(2.0f, static_cast<float>(Next.Retries));
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSSanctionsSubsystem: The sanction check of '%s' failed (%s); it is repeated in %.0f seconds"), *Player, *Error, Pause);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this, Next](float)
		{
			if (!IsEOSShuttingDown()) StartCheck(Next);
			return false;
		}), Pause);
		return;
	}

	if (bWorked)
	{
		UE_LOG(LogExtendedEOS, Log, TEXT("EEOSSanctionsSubsystem: '%s' has %d active sanctions"), *Player, Sanctions.Num());
	}
	else
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSSanctionsSubsystem: The sanction check of '%s' failed: %s"), *Player, *Error);
	}

	FEEOSSanctionCheck Result;
	if (Request.ProductUserId.IsEmpty())
	{
		Result.Error = Error;
	}
	else
	{
		FEEOSSanctionCheck& Check = Checks.FindOrAdd(Request.ProductUserId);
		Check.ProductUserId = Request.ProductUserId;
		Check.bSuccess = bWorked;
		Check.Error = Error;
		if (bWorked)
		{
			Check.Sanctions = Sanctions;
			Check.LastSuccessUtc = FDateTime::UtcNow();
			LastCheckedPlayer = Request.ProductUserId;
		}
		Result = GetSanctionCheck(Request.ProductUserId);
	}

	EFCallContext::FScope CallScope(Request.CallContext);
	OnSanctionCheckCompleted.Broadcast(Result);
	OnSanctionsQueried.Broadcast(bWorked, Request.ProductUserId, Result.Sanctions);
}

void UEEOSSanctionsSubsystem::SendPlayerReport(const FString& TargetUserId, const FString& Reason, const FString& Message)
{
	SendPlayerReportWithCategory(TargetUserId, TEXT("Other"), Reason, Message);
}

void UEEOSSanctionsSubsystem::SendPlayerReportWithCategory(const FString& TargetUserId, const FString& Category, const FString& Reason, const FString& Message)
{
	// Normalize the reported player up front — every broadcast (including
	// failures) carries the bare PUID for correlation; empty when unparseable.
	const FString ReportedPUIDStr = UEEOSBlueprintLibrary::ExtractProductUserId(TargetUserId);

	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("SendPlayerReport"));
		OnPlayerReportSent.Broadcast(false, ReportedPUIDStr);
		return;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("SendPlayerReport"), TEXT("CapabilityUnavailable"));
		OnPlayerReportSent.Broadcast(false, ReportedPUIDStr);
		return;
	}

	EOS_HReports ReportsHandle = EOS_Platform_GetReportsInterface(PlatformHandle);
	if (!ReportsHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("SendPlayerReport"), TEXT("CapabilityUnavailable"));
		OnPlayerReportSent.Broadcast(false, ReportedPUIDStr);
		return;
	}

	// Get local reporter user ID (identity interface may be absent — fail observably)
	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	IOnlineIdentityPtr Identity = EOSSub ? EOSSub->GetIdentityInterface() : nullptr;
	FUniqueNetIdPtr LocalUserId = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : nullptr;
	if (!LocalUserId.IsValid())
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("SendPlayerReport"), TEXT("CapabilityUnavailable"));
		OnPlayerReportSent.Broadcast(false, ReportedPUIDStr);
		return;
	}

	// ToString() is the composite "<EpicAccountId>|<ProductUserId>" — extract the PUID halves.
	// EOS_ProductUserId_FromString performs NO validation, so guard on the strings instead.
	const FString ReporterPUIDStr = UEEOSBlueprintLibrary::ExtractProductUserId(LocalUserId->ToString());
	if (ReporterPUIDStr.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSSanctionsSubsystem::SendPlayerReport — Logged-in user has no Product User ID (no Connect session)"));
		OnPlayerReportSent.Broadcast(false, ReportedPUIDStr);
		return;
	}

	if (ReportedPUIDStr.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSSanctionsSubsystem::SendPlayerReport — Target '%s' has no Product User ID"), *FEEOSNativeOperationLease::SafeField(TargetUserId));
		OnPlayerReportSent.Broadcast(false, FString());
		return;
	}

	EOS_ProductUserId ReporterPUID = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*ReporterPUIDStr));
	EOS_ProductUserId ReportedPUID = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*ReportedPUIDStr));

	// Map category string to EOS report category
	EOS_EPlayerReportsCategory EosCategory = EOS_EPlayerReportsCategory::EOS_PRC_Other;
	if (Category.Equals(TEXT("Cheating"), ESearchCase::IgnoreCase))
	{
		EosCategory = EOS_EPlayerReportsCategory::EOS_PRC_Cheating;
	}
	else if (Category.Equals(TEXT("Exploiting"), ESearchCase::IgnoreCase))
	{
		EosCategory = EOS_EPlayerReportsCategory::EOS_PRC_Exploiting;
	}
	else if (Category.Equals(TEXT("OffensiveProfile"), ESearchCase::IgnoreCase))
	{
		EosCategory = EOS_EPlayerReportsCategory::EOS_PRC_OffensiveProfile;
	}
	else if (Category.Equals(TEXT("VerbalAbuse"), ESearchCase::IgnoreCase))
	{
		EosCategory = EOS_EPlayerReportsCategory::EOS_PRC_VerbalAbuse;
	}
	else if (Category.Equals(TEXT("Scamming"), ESearchCase::IgnoreCase))
	{
		EosCategory = EOS_EPlayerReportsCategory::EOS_PRC_Scamming;
	}
	else if (Category.Equals(TEXT("Spamming"), ESearchCase::IgnoreCase))
	{
		EosCategory = EOS_EPlayerReportsCategory::EOS_PRC_Spamming;
	}

	// Build message string — combine Reason and Message
	FString CombinedMessage = FString::Printf(TEXT("[%s] %s"), *Reason, *Message);
	FTCHARToUTF8 MessageAnsi(*CombinedMessage);

	EOS_Reports_SendPlayerBehaviorReportOptions Options = {};
	Options.ApiVersion = EOS_REPORTS_SENDPLAYERBEHAVIORREPORT_API_LATEST;
	Options.ReporterUserId = ReporterPUID;
	Options.ReportedUserId = ReportedPUID;
	Options.Category = EosCategory;
	Options.Message = MessageAnsi.Get();
	Options.Context = nullptr; // Optional JSON context

	struct FReportContext
	{
		TWeakObjectPtr<UEEOSSanctionsSubsystem> Self;
		FString ReportedPuid; // bare PUID — broadcast for correlation
		int64 CallContext = 0; // EFCallContext of the caller; active again while the result is broadcast
	};

	FReportContext* Context = new FReportContext();
	Context->Self = this;
	Context->ReportedPuid = ReportedPUIDStr;
	Context->CallContext = EFCallContext::GetActive();

	EOS_Reports_SendPlayerBehaviorReport(ReportsHandle, &Options, Context,
		[](const EOS_Reports_SendPlayerBehaviorReportCompleteCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FReportContext> Ctx(static_cast<FReportContext*>(Data->ClientData));
			if (!Ctx) return;

			// Whether the report went out is the answer, whoever is logged in by now.
			UEEOSSanctionsSubsystem* Self = Ctx->Self.Get();
			if (!Self || Self->IsEOSShuttingDown()) return;
			EFCallContext::FScope CallScope(Ctx->CallContext);

			bool bSuccess = (Data->ResultCode == EOS_EResult::EOS_Success);
			if (bSuccess)
			{
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSSanctionsSubsystem: Player report sent successfully for '%s'"), *FEEOSNativeOperationLease::SafeField(Ctx->ReportedPuid));
			}
			else
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSSanctionsSubsystem::SendPlayerReport — Failed for '%s': %s"),
					*FEEOSNativeOperationLease::SafeField(Ctx->ReportedPuid), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			}
			Self->OnPlayerReportSent.Broadcast(bSuccess, Ctx->ReportedPuid);
		});

	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSSanctionsSubsystem::SendPlayerReport — Reporting '%s' [%s]: %s"), *FEEOSNativeOperationLease::SafeField(TargetUserId), *FEEOSNativeOperationLease::SafeField(Category), TEXT("[payload omitted]"));
}

void UEEOSSanctionsSubsystem::AppealSanction(const FString& SanctionId, EEOSSanctionAppealType AppealType, const FString& AppealMessage)
{
	if (!IsEOSAvailable())
	{
		LogEOSUnavailable(TEXT("AppealSanction"));
		OnSanctionAppealSent.Broadcast(false, SanctionId);
		return;
	}

	EOS_HPlatform PlatformHandle = GetPlatformHandle();
	if (!PlatformHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("AppealSanction"), TEXT("CapabilityUnavailable"));
		OnSanctionAppealSent.Broadcast(false, SanctionId);
		return;
	}

	EOS_HSanctions SanctionsHandle = EOS_Platform_GetSanctionsInterface(PlatformHandle);
	if (!SanctionsHandle)
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("AppealSanction"), TEXT("CapabilityUnavailable"));
		OnSanctionAppealSent.Broadcast(false, SanctionId);
		return;
	}

	// Get local user ID (identity interface may be absent — fail observably)
	IOnlineSubsystem* EOSSub = GetEOSOnlineSubsystem();
	IOnlineIdentityPtr Identity = EOSSub ? EOSSub->GetIdentityInterface() : nullptr;
	FUniqueNetIdPtr LocalUserId = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : nullptr;
	if (!LocalUserId.IsValid())
	{
		FEEOSNativeOperationLease::ReportRepeated(GetOwningEOSInstanceName(), TEXT("AppealSanction"), TEXT("CapabilityUnavailable"));
		OnSanctionAppealSent.Broadcast(false, SanctionId);
		return;
	}

	// ToString() is the composite "<EpicAccountId>|<ProductUserId>" — extract the PUID half.
	// EOS_ProductUserId_FromString performs NO validation, so guard on the string instead.
	const FString LocalPUIDStr = UEEOSBlueprintLibrary::ExtractProductUserId(LocalUserId->ToString());
	if (LocalPUIDStr.IsEmpty())
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSSanctionsSubsystem::AppealSanction — Logged-in user has no Product User ID (no Connect session)"));
		OnSanctionAppealSent.Broadcast(false, SanctionId);
		return;
	}
	EOS_ProductUserId LocalPUID = EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*LocalPUIDStr));

	// Map our appeal type to the EOS SDK reason code
	EOS_ESanctionAppealReason EosReason = EOS_ESanctionAppealReason::EOS_SAR_Invalid;
	switch (AppealType)
	{
	case EEOSSanctionAppealType::IncorrectSanction:   EosReason = EOS_ESanctionAppealReason::EOS_SAR_IncorrectSanction; break;
	case EEOSSanctionAppealType::CompromisedAccount:  EosReason = EOS_ESanctionAppealReason::EOS_SAR_CompromisedAccount; break;
	case EEOSSanctionAppealType::UnfairPunishment:    EosReason = EOS_ESanctionAppealReason::EOS_SAR_UnfairPunishment; break;
	case EEOSSanctionAppealType::AppealForForgiveness: EosReason = EOS_ESanctionAppealReason::EOS_SAR_AppealForForgiveness; break;
	}

	FTCHARToUTF8 ReferenceIdAnsi(*SanctionId);

	EOS_Sanctions_CreatePlayerSanctionAppealOptions Options = {};
	Options.ApiVersion = EOS_SANCTIONS_CREATEPLAYERSANCTIONAPPEAL_API_LATEST;
	Options.LocalUserId = LocalPUID;
	Options.Reason = EosReason;
	Options.ReferenceId = ReferenceIdAnsi.Get();

	struct FAppealContext
	{
		TWeakObjectPtr<UEEOSSanctionsSubsystem> Self;
		FString SanctionId; // appealed sanction ReferenceId — broadcast for correlation
		int64 CallContext = 0; // EFCallContext of the caller; active again while the result is broadcast
	};

	FAppealContext* Context = new FAppealContext();
	Context->Self = this;
	Context->SanctionId = SanctionId;
	Context->CallContext = EFCallContext::GetActive();

	EOS_Sanctions_CreatePlayerSanctionAppeal(SanctionsHandle, &Options, Context,
		[](const EOS_Sanctions_CreatePlayerSanctionAppealCallbackInfo* Data)
		{
			if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode)) return;
			TUniquePtr<FAppealContext> Ctx(static_cast<FAppealContext*>(Data->ClientData));
			if (!Ctx) return;

			UEEOSSanctionsSubsystem* Self = Ctx->Self.Get();
			if (!Self || Self->IsEOSShuttingDown()) return;
			EFCallContext::FScope CallScope(Ctx->CallContext);

			bool bSuccess = (Data->ResultCode == EOS_EResult::EOS_Success);
			if (bSuccess)
			{
				UE_LOG(LogExtendedEOS, Log, TEXT("EEOSSanctionsSubsystem: Sanction appeal submitted for '%s'"),
					ANSI_TO_TCHAR(Data->ReferenceId));
			}
			else
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSSanctionsSubsystem::AppealSanction — Failed for '%s': %s"),
					*FEEOSNativeOperationLease::SafeField(Ctx->SanctionId), ANSI_TO_TCHAR(EOS_EResult_ToString(Data->ResultCode)));
			}
			Self->OnSanctionAppealSent.Broadcast(bSuccess, Ctx->SanctionId);
		});

	// NOTE: AppealMessage is NOT transmitted — the EOS SDK appeal API has no
	// message field (EOS_Sanctions_CreatePlayerSanctionAppealOptions carries only
	// LocalUserId, Reason and ReferenceId). Logged locally for audit purposes.
	UE_LOG(LogExtendedEOS, Log, TEXT("EEOSSanctionsSubsystem::AppealSanction — Appealing sanction '%s' (type=%d). AppealMessage (local log only, not sent): %s"),
		*FEEOSNativeOperationLease::SafeField(SanctionId), static_cast<int32>(AppealType), TEXT("[payload omitted]"));
}

FEEOSSanctionCheck UEEOSSanctionsSubsystem::GetSanctionCheck(const FString& TargetUserId) const
{
	FEEOSSanctionCheck Result;
	Result.ProductUserId = UEEOSBlueprintLibrary::ExtractProductUserId(TargetUserId);
	if (const FEEOSSanctionCheck* Check = Checks.Find(Result.ProductUserId))
	{
		Result = *Check;
		const FDateTime Now = FDateTime::UtcNow();
		Result.Sanctions.RemoveAll([&Now](const FEEOSSanction& Sanction) { return !Sanction.IsActive(Now); });
		Result.Status = Result.Sanctions.Num() > 0 ? EEOSSanctionStatus::Sanctioned
			: Result.bSuccess ? EEOSSanctionStatus::Clean : EEOSSanctionStatus::Unknown;
	}
	return Result;
}

bool UEEOSSanctionsSubsystem::IsPlayerSanctioned(const FString& TargetUserId) const
{
	return GetSanctionCheck(TargetUserId).Status == EEOSSanctionStatus::Sanctioned;
}

TArray<FEEOSSanction> UEEOSSanctionsSubsystem::GetPlayerSanctions(const FString& TargetUserId) const
{
	return GetSanctionCheck(TargetUserId).Sanctions;
}

bool UEEOSSanctionsSubsystem::GetPlayerSanctionById(const FString& TargetUserId, const FString& SanctionId, FEEOSSanction& OutSanction) const
{
	for (const FEEOSSanction& Sanction : GetPlayerSanctions(TargetUserId))
	{
		if (Sanction.SanctionId == SanctionId)
		{
			OutSanction = Sanction;
			return true;
		}
	}
	return false;
}

int32 UEEOSSanctionsSubsystem::GetPlayerSanctionCount(const FString& TargetUserId) const
{
	return GetPlayerSanctions(TargetUserId).Num();
}

TArray<FEEOSSanction> UEEOSSanctionsSubsystem::GetCachedSanctions() const
{
	return GetPlayerSanctions(LastCheckedPlayer);
}

bool UEEOSSanctionsSubsystem::HasActiveSanctions() const
{
	return IsPlayerSanctioned(LastCheckedPlayer);
}

bool UEEOSSanctionsSubsystem::GetSanctionById(const FString& SanctionId, FEEOSSanction& OutSanction) const
{
	return GetPlayerSanctionById(LastCheckedPlayer, SanctionId, OutSanction);
}

int32 UEEOSSanctionsSubsystem::GetSanctionCount() const
{
	return GetPlayerSanctionCount(LastCheckedPlayer);
}
