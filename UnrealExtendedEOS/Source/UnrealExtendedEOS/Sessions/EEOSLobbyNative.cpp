// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

// The C++ only part of UEEOSLobbySubsystem: what it does with the EOS SDK itself.

#include "EEOSLobbyNative.h"

#include "Async/Async.h"
#include "EEOSCapacity.h"
#include "EEOSLobbySubsystem.h"
#include "EEOSSearchCoordinator.h"
#include "HAL/PlatformTime.h"
#include "IEOSSDKManager.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Misc/ScopeExit.h"
#include "OnlineSubsystem.h"
#include "Shared/EEOSBlueprintLibrary.h"
#include "Shared/EEOSNativeOperation.h"
#include "UnrealExtendedEOS.h"

#include "eos_lobby.h"
#include "eos_sdk.h"

namespace EEOSLobbyNativePrivate
{
	/** Owner tag FindLobbyById uses with the shared UEEOSSearchCoordinator. */
	const FName LookupOwner(TEXT("EEOSLobbyLookup"));

	/** EOS ends every request at some point. This is for the day it does not. */
	constexpr double MaxLookupSeconds = 120.0;

	/** EOS ticks on the game thread, except where a project ticks its platform elsewhere. */
	template <typename FunctionType>
	void OnGameThread(FunctionType&& Function)
	{
		if (IsInGameThread())
		{
			Function();
		}
		else
		{
			AsyncTask(ENamedThreads::GameThread, Forward<FunctionType>(Function));
		}
	}

	EOS_ProductUserId ToUser(const FString& ProductUserId)
	{
		return EOS_ProductUserId_FromString(TCHAR_TO_ANSI(*ProductUserId));
	}

	FString ToText(EOS_ProductUserId User)
	{
		char Buffer[EOS_PRODUCTUSERID_MAX_LENGTH + 1] = {};
		int32_t Length = sizeof(Buffer);
		return User && EOS_ProductUserId_ToString(User, Buffer, &Length) == EOS_EResult::EOS_Success ? FString(UTF8_TO_TCHAR(Buffer)) : FString();
	}

	FString ToText(EOS_EResult Result)
	{
		return ANSI_TO_TCHAR(EOS_EResult_ToString(Result));
	}

	EOS_ELobbyPermissionLevel ToPermissionLevel(EEOSLobbyPermission Permission)
	{
		switch (Permission)
		{
		case EEOSLobbyPermission::Public:   return EOS_ELobbyPermissionLevel::EOS_LPL_PUBLICADVERTISED;
		case EEOSLobbyPermission::Presence: return EOS_ELobbyPermissionLevel::EOS_LPL_JOINVIAPRESENCE;
		default:                            return EOS_ELobbyPermissionLevel::EOS_LPL_INVITEONLY;
		}
	}

	/** Whether the plugin's users may write Key: short enough, and not one the online subsystem keeps for itself. */
	bool IsWritableKey(const FString& Key)
	{
		return !Key.IsEmpty() && FTCHARToUTF8(*Key).Length() <= EOS_LOBBYMODIFICATION_MAX_ATTRIBUTE_LENGTH && !EEOSCapacity::IsReservedAttribute(FName(*Key));
	}

	// Reading

	/** Adds an attribute the SDK copied to OutAttributes as text, and releases it. */
	void TakeAttribute(EOS_Lobby_Attribute* Attribute, TMap<FString, FString>& OutAttributes)
	{
		if (!Attribute)
		{
			return;
		}
		const EOS_Lobby_AttributeData* Data = Attribute->Data;
		const FString Key = Data && Data->Key ? FString(UTF8_TO_TCHAR(Data->Key)).ToUpper() : FString();
		if (IsWritableKey(Key))
		{
			switch (Data->ValueType)
			{
			case EOS_EAttributeType::EOS_AT_STRING:
				OutAttributes.Add(Key, Data->Value.AsUtf8 ? FString(UTF8_TO_TCHAR(Data->Value.AsUtf8)) : FString());
				break;
			case EOS_EAttributeType::EOS_AT_BOOLEAN:
				OutAttributes.Add(Key, Data->Value.AsBool == EOS_TRUE ? TEXT("true") : TEXT("false"));
				break;
			case EOS_EAttributeType::EOS_AT_INT64:
				OutAttributes.Add(Key, FString::Printf(TEXT("%lld"), static_cast<long long>(Data->Value.AsInt64)));
				break;
			case EOS_EAttributeType::EOS_AT_DOUBLE:
				OutAttributes.Add(Key, FString::SanitizeFloat(Data->Value.AsDouble));
				break;
			default:
				break;
			}
		}
		EOS_Lobby_Attribute_Release(Attribute);
	}

	FEEOSLobbyDetails ReadDetails(EOS_HLobbyDetails Details)
	{
		FEEOSLobbyDetails Lobby;

		EOS_LobbyDetails_CopyInfoOptions InfoOptions = {};
		InfoOptions.ApiVersion = EOS_LOBBYDETAILS_COPYINFO_API_LATEST;
		EOS_LobbyDetails_Info* Info = nullptr;
		if (EOS_LobbyDetails_CopyInfo(Details, &InfoOptions, &Info) == EOS_EResult::EOS_Success && Info)
		{
			Lobby.LobbyId = UTF8_TO_TCHAR(Info->LobbyId);
			Lobby.OwnerId = ToText(Info->LobbyOwnerUserId);
			Lobby.Permission = EEOSCapacity::ReadPermission(Info->PermissionLevel);
			Lobby.MaxMembers = static_cast<int32>(Info->MaxMembers);
			Lobby.AvailableSlots = static_cast<int32>(Info->AvailableSlots);
		}
		if (Info)
		{
			EOS_LobbyDetails_Info_Release(Info);
		}

		EOS_LobbyDetails_GetAttributeCountOptions CountOptions = {};
		CountOptions.ApiVersion = EOS_LOBBYDETAILS_GETATTRIBUTECOUNT_API_LATEST;
		const uint32 NumAttributes = EOS_LobbyDetails_GetAttributeCount(Details, &CountOptions);
		for (uint32 Index = 0; Index < NumAttributes; ++Index)
		{
			EOS_LobbyDetails_CopyAttributeByIndexOptions Options = {};
			Options.ApiVersion = EOS_LOBBYDETAILS_COPYATTRIBUTEBYINDEX_API_LATEST;
			Options.AttrIndex = Index;
			EOS_Lobby_Attribute* Attribute = nullptr;
			EOS_LobbyDetails_CopyAttributeByIndex(Details, &Options, &Attribute);
			TakeAttribute(Attribute, Lobby.Attributes);
		}

		// Only for a lobby the user is in; for others EOS counts the members and names none.
		EOS_LobbyDetails_GetMemberCountOptions MemberCountOptions = {};
		MemberCountOptions.ApiVersion = EOS_LOBBYDETAILS_GETMEMBERCOUNT_API_LATEST;
		const uint32 NumMembers = EOS_LobbyDetails_GetMemberCount(Details, &MemberCountOptions);
		for (uint32 Index = 0; Index < NumMembers; ++Index)
		{
			EOS_LobbyDetails_GetMemberByIndexOptions MemberOptions = {};
			MemberOptions.ApiVersion = EOS_LOBBYDETAILS_GETMEMBERBYINDEX_API_LATEST;
			MemberOptions.MemberIndex = Index;
			const EOS_ProductUserId User = EOS_LobbyDetails_GetMemberByIndex(Details, &MemberOptions);
			const FString UserText = ToText(User);
			if (UserText.IsEmpty())
			{
				continue;
			}
			FEEOSLobbyMember& Member = Lobby.Members.AddDefaulted_GetRef();
			Member.ProductUserId = UserText;

			EOS_LobbyDetails_GetMemberAttributeCountOptions MemberAttributeCountOptions = {};
			MemberAttributeCountOptions.ApiVersion = EOS_LOBBYDETAILS_GETMEMBERATTRIBUTECOUNT_API_LATEST;
			MemberAttributeCountOptions.TargetUserId = User;
			const uint32 NumMemberAttributes = EOS_LobbyDetails_GetMemberAttributeCount(Details, &MemberAttributeCountOptions);
			for (uint32 AttributeIndex = 0; AttributeIndex < NumMemberAttributes; ++AttributeIndex)
			{
				EOS_LobbyDetails_CopyMemberAttributeByIndexOptions Options = {};
				Options.ApiVersion = EOS_LOBBYDETAILS_COPYMEMBERATTRIBUTEBYINDEX_API_LATEST;
				Options.TargetUserId = User;
				Options.AttrIndex = AttributeIndex;
				EOS_Lobby_Attribute* Attribute = nullptr;
				EOS_LobbyDetails_CopyMemberAttributeByIndex(Details, &Options, &Attribute);
				TakeAttribute(Attribute, Member.Attributes);
			}
		}
		return Lobby;
	}

	// Writing

	/** Fills Data for the SDK. The converted strings must live until the call that takes Data. */
	EOS_Lobby_AttributeData MakeAttribute(const FTCHARToUTF8& Key, const FTCHARToUTF8& Value)
	{
		EOS_Lobby_AttributeData Data = {};
		Data.ApiVersion = EOS_LOBBY_ATTRIBUTEDATA_API_LATEST;
		Data.Key = Key.Get();
		Data.Value.AsUtf8 = Value.Get();
		Data.ValueType = EOS_EAttributeType::EOS_AT_STRING;
		return Data;
	}

	EOS_EResult WriteLobbyAttribute(EOS_HLobbyModification Modification, const FString& Key, const FString& Value)
	{
		const FTCHARToUTF8 KeyText(*Key);
		if (Value.IsEmpty())
		{
			EOS_LobbyModification_RemoveAttributeOptions Options = {};
			Options.ApiVersion = EOS_LOBBYMODIFICATION_REMOVEATTRIBUTE_API_LATEST;
			Options.Key = KeyText.Get();
			return EOS_LobbyModification_RemoveAttribute(Modification, &Options);
		}
		const FTCHARToUTF8 ValueText(*Value);
		const EOS_Lobby_AttributeData Data = MakeAttribute(KeyText, ValueText);
		EOS_LobbyModification_AddAttributeOptions Options = {};
		Options.ApiVersion = EOS_LOBBYMODIFICATION_ADDATTRIBUTE_API_LATEST;
		Options.Attribute = &Data;
		Options.Visibility = EOS_ELobbyAttributeVisibility::EOS_LAT_PUBLIC;
		return EOS_LobbyModification_AddAttribute(Modification, &Options);
	}

	EOS_EResult WriteMemberAttribute(EOS_HLobbyModification Modification, const FString& Key, const FString& Value)
	{
		const FTCHARToUTF8 KeyText(*Key);
		if (Value.IsEmpty())
		{
			EOS_LobbyModification_RemoveMemberAttributeOptions Options = {};
			Options.ApiVersion = EOS_LOBBYMODIFICATION_REMOVEMEMBERATTRIBUTE_API_LATEST;
			Options.Key = KeyText.Get();
			return EOS_LobbyModification_RemoveMemberAttribute(Modification, &Options);
		}
		const FTCHARToUTF8 ValueText(*Value);
		const EOS_Lobby_AttributeData Data = MakeAttribute(KeyText, ValueText);
		EOS_LobbyModification_AddMemberAttributeOptions Options = {};
		Options.ApiVersion = EOS_LOBBYMODIFICATION_ADDMEMBERATTRIBUTE_API_LATEST;
		Options.Attribute = &Data;
		Options.Visibility = EOS_ELobbyAttributeVisibility::EOS_LAT_PUBLIC;
		return EOS_LobbyModification_AddMemberAttribute(Modification, &Options);
	}

	/** Puts Changes on Modification. Stops at the first one the SDK does not take. */
	EOS_EResult WriteChanges(EOS_HLobbyModification Modification, const FEEOSLobbyChanges& Changes)
	{
		EOS_EResult Result = EOS_EResult::EOS_Success;
		if (Changes.Permission.IsSet())
		{
			EOS_LobbyModification_SetPermissionLevelOptions Options = {};
			Options.ApiVersion = EOS_LOBBYMODIFICATION_SETPERMISSIONLEVEL_API_LATEST;
			Options.PermissionLevel = ToPermissionLevel(Changes.Permission.GetValue());
			Result = EOS_LobbyModification_SetPermissionLevel(Modification, &Options);
		}
		if (Result == EOS_EResult::EOS_Success && Changes.MaxMembers.IsSet())
		{
			EOS_LobbyModification_SetMaxMembersOptions Options = {};
			Options.ApiVersion = EOS_LOBBYMODIFICATION_SETMAXMEMBERS_API_LATEST;
			Options.MaxMembers = static_cast<uint32>(FMath::Max(Changes.MaxMembers.GetValue(), 1));
			Result = EOS_LobbyModification_SetMaxMembers(Modification, &Options);
		}
		for (const TPair<FString, FString>& Pair : Changes.Attributes)
		{
			if (Result == EOS_EResult::EOS_Success)
			{
				Result = WriteLobbyAttribute(Modification, Pair.Key, Pair.Value);
			}
		}
		for (const TPair<FString, FString>& Pair : Changes.MemberAttributes)
		{
			if (Result == EOS_EResult::EOS_Success)
			{
				Result = WriteMemberAttribute(Modification, Pair.Key, Pair.Value);
			}
		}
		return Result;
	}

	/** Puts Changes on the online subsystem's own copy of a set of attributes. */
	void MirrorAttributes(const TMap<FString, FString>& Changes, FSessionSettings& Settings)
	{
		for (const TPair<FString, FString>& Pair : Changes)
		{
			const FName Key(*Pair.Key);
			if (Pair.Value.IsEmpty())
			{
				Settings.Remove(Key);
			}
			else
			{
				Settings.Add(Key, FOnlineSessionSetting(Pair.Value, EOnlineDataAdvertisementType::ViaOnlineService));
			}
		}
	}

	/** Keeps what a pending SDK request needs. The platform must outlive its callback. */
	struct FRequest
	{
		TWeakObjectPtr<UEEOSLobbySubsystem> Subsystem;
		TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform;
		TFunction<void(UEEOSLobbySubsystem& Subsystem, EOS_EResult Result)> OnDone;
	};

	/** The callback of every request made here; they differ in their data only. */
	template <typename DataType>
	void EOS_CALL HandleRequestDone(const DataType* Data)
	{
		if (!Data || !EOS_EResult_IsOperationComplete(Data->ResultCode))
		{
			return;
		}
		// The platform goes with the request, on the thread that ticks it.
		const TUniquePtr<FRequest> Request(static_cast<FRequest*>(Data->ClientData));
		OnGameThread([Subsystem = Request->Subsystem, OnDone = MoveTemp(Request->OnDone), Result = Data->ResultCode]
		{
			if (UEEOSLobbySubsystem* Self = Subsystem.Get())
			{
				OnDone(*Self, Result);
			}
		});
	}
}

// ── Searching ────────────────────────────────────────────────────────────────

TArray<FOnlineSessionSearchResult> UEEOSLobbySubsystem::GetNativeSearchResults() const
{
	return LobbySearch.IsValid() ? LobbySearch->SearchResults : TArray<FOnlineSessionSearchResult>();
}

bool UEEOSLobbySubsystem::FindLobbyById(const FString& LobbyId, FOnLobbyLookup OnDone)
{
	IOnlineSubsystem* OSS = bShuttingDown ? nullptr : GetEOSOnlineSubsystem();
	const IOnlineSessionPtr Sessions = OSS ? OSS->GetSessionInterface() : IOnlineSessionPtr();
	const IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	const FUniqueNetIdPtr Local = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : FUniqueNetIdPtr();
	const FUniqueNetIdPtr Target = Sessions.IsValid() && !LobbyId.IsEmpty() ? Sessions->CreateSessionIdFromString(LobbyId) : FUniqueNetIdPtr();
	UEEOSSearchCoordinator* Coordinator = GetSearchCoordinator();
	if (!Coordinator || !Local.IsValid() || !Local->IsValid() || !Target.IsValid() || !Target->IsValid())
	{
		OnDone(nullptr);
		return true;
	}
	if (!Coordinator->TryAcquire(EEOSLobbyNativePrivate::LookupOwner, Sessions, this, TEXT("FindLobbyById")))
	{
		return false;
	}

	const uint64 Token = ++LookupToken;
	LookupStartSeconds = FPlatformTime::Seconds();
	PendingLookup = MoveTemp(OnDone);
	const bool bStarted = Sessions->FindSessionById(*Local, *Target, *Local,
		FOnSingleSessionResultCompleteDelegate::CreateUObject(this, &UEEOSLobbySubsystem::HandleLobbyLookup, Token));
	if (!bStarted)
	{
		HandleLobbyLookup(0, false, FOnlineSessionSearchResult(), Token);
	}
	return true;
}

void UEEOSLobbySubsystem::HandleLobbyLookup(int32 LocalUserNum, bool bWasSuccessful, const FOnlineSessionSearchResult& Result, uint64 Token)
{
	if (Token != LookupToken || LookupStartSeconds == 0.0)
	{
		return;
	}
	const FOnLobbyLookup OnDone = MoveTemp(PendingLookup);
	EndLobbyLookup();
	const bool bFound = bWasSuccessful && Result.IsValid();
	UE_LOG(LogExtendedEOS, Verbose, TEXT("EEOSLobbySubsystem: Lookup by id %s"), bFound ? TEXT("found the lobby") : TEXT("found nothing"));
	if (OnDone && !bShuttingDown)
	{
		OnDone(bFound ? &Result : nullptr);
	}
}

void UEEOSLobbySubsystem::CancelLobbyLookup()
{
	// The engine mixes up two searches that run at the same time (see UEEOSSearchCoordinator). The next one
	// waits until this one ends after all, or for ExpireLobbyLookup.
	PendingLookup = nullptr;
}

void UEEOSLobbySubsystem::ExpireLobbyLookup()
{
	if (LookupStartSeconds > 0.0 && FPlatformTime::Seconds() - LookupStartSeconds > EEOSLobbyNativePrivate::MaxLookupSeconds)
	{
		UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSLobbySubsystem: EOS never answered a lookup by id"));
		const FOnLobbyLookup OnDone = MoveTemp(PendingLookup);
		EndLobbyLookup();
		if (OnDone)
		{
			OnDone(nullptr);
		}
	}
}

void UEEOSLobbySubsystem::EndLobbyLookup()
{
	PendingLookup = nullptr;
	LookupStartSeconds = 0.0;
	++LookupToken;
	if (UEEOSSearchCoordinator* Coordinator = GetSearchCoordinator())
	{
		// Does nothing while the slot belongs to another search.
		Coordinator->Release(EEOSLobbyNativePrivate::LookupOwner);
	}
}

bool UEEOSLobbySubsystem::IsSearchBusy() const
{
	// The lease the search coordinator and the look before a join take.
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const IOnlineSessionPtr Sessions = OSS ? OSS->GetSessionInterface() : IOnlineSessionPtr();
	return Sessions.IsValid() && FEEOSNativeOperationLease::DescribeOwner(Sessions.Get(), TEXT("Search")).RequestId != 0;
}

// ── The current lobby ────────────────────────────────────────────────────────

FString UEEOSLobbySubsystem::GetLocalLobbyUserId() const
{
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : IOnlineIdentityPtr();
	const FUniqueNetIdPtr Local = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : FUniqueNetIdPtr();
	return Local.IsValid() && Local->IsValid() ? UEEOSBlueprintLibrary::ExtractProductUserId(Local->ToString()) : FString();
}

bool UEEOSLobbySubsystem::IsLobbyChanging() const
{
	if (IsMembershipOperationInFlight())
	{
		return true;
	}
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const IOnlineSessionPtr Sessions = OSS ? OSS->GetSessionInterface() : IOnlineSessionPtr();
	const FNamedOnlineSession* Native = Sessions.IsValid() ? Sessions->GetNamedSession(GetLobbySessionName()) : nullptr;
	return Native && (Native->SessionState == EOnlineSessionState::Creating || Native->SessionState == EOnlineSessionState::Destroying);
}

bool UEEOSLobbySubsystem::ReadLobby(FEEOSLobbyDetails& OutLobby) const
{
	const EOS_HPlatform Platform = GetPlatformHandle();
	const EOS_HLobby Lobby = Platform ? EOS_Platform_GetLobbyInterface(Platform) : nullptr;
	const FString LocalUser = GetLocalLobbyUserId();
	if (!Lobby || LocalUser.IsEmpty() || CurrentLobbyId.IsEmpty() || !IsInLobby())
	{
		return false;
	}

	const FTCHARToUTF8 LobbyId(*CurrentLobbyId);
	EOS_Lobby_CopyLobbyDetailsHandleOptions Options = {};
	Options.ApiVersion = EOS_LOBBY_COPYLOBBYDETAILSHANDLE_API_LATEST;
	Options.LobbyId = LobbyId.Get();
	Options.LocalUserId = EEOSLobbyNativePrivate::ToUser(LocalUser);
	EOS_HLobbyDetails Details = nullptr;
	if (EOS_Lobby_CopyLobbyDetailsHandle(Lobby, &Options, &Details) != EOS_EResult::EOS_Success || !Details)
	{
		return false;
	}
	OutLobby = EEOSLobbyNativePrivate::ReadDetails(Details);
	EOS_LobbyDetails_Release(Details);
	return OutLobby.Members.Num() > 0;
}

FEEOSOperationOutcome UEEOSLobbySubsystem::MakeRequestOutcome(FName Operation, EEOSOperationCode Code, const FString& Message, const FString& SDKResult) const
{
	FEEOSOperationOutcome Outcome;
	Outcome.RequestId = FEEOSNativeOperationLease::NextRequestId();
	Outcome.Operation = Operation;
	Outcome.Code = Code;
	Outcome.bSuccess = Code == EEOSOperationCode::Succeeded;
	Outcome.Source = SDKResult.IsEmpty() ? EEOSResultSource::Plugin : EEOSResultSource::SDKCallback;
	Outcome.Message = Message;
	Outcome.SDKResult = SDKResult;
	Outcome.CurrentId = CurrentLobbyId;
	Outcome.Phase = TEXT("Complete");
	Outcome.CompletedUtc = Outcome.LastTransitionUtc = FDateTime::UtcNow();
	return Outcome;
}

void UEEOSLobbySubsystem::ApplyLobbyChanges(const FEEOSLobbyChanges& Changes, FOnLobbyRequest OnDone)
{
	static const FName Operation(TEXT("ApplyLobbyChanges"));
	const TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform = GetOwningEOSPlatform();
	const EOS_HLobby Lobby = Platform.IsValid() ? EOS_Platform_GetLobbyInterface(*Platform) : nullptr;
	FEEOSLobbyDetails Known;
	if (bShuttingDown || !Lobby || !ReadLobby(Known))
	{
		OnDone(MakeRequestOutcome(Operation, EEOSOperationCode::InvalidTarget, TEXT("The user is in no lobby.")));
		return;
	}

	// What is not there cannot be removed.
	FEEOSLobbyChanges Needed = Changes;
	const FString LocalUser = GetLocalLobbyUserId();
	const FEEOSLobbyMember* Me = Known.Members.FindByPredicate([&LocalUser](const FEEOSLobbyMember& Member) { return Member.ProductUserId == LocalUser; });
	const auto KeepNeeded = [](TMap<FString, FString>& Attributes, const TMap<FString, FString>* Existing)
	{
		for (auto It = Attributes.CreateIterator(); It; ++It)
		{
			if (It.Value().IsEmpty() && !(Existing && Existing->Contains(It.Key())))
			{
				It.RemoveCurrent();
			}
			else if (!EEOSLobbyNativePrivate::IsWritableKey(It.Key()))
			{
				return It.Key();
			}
		}
		return FString();
	};
	const FString BadLobbyKey = KeepNeeded(Needed.Attributes, &Known.Attributes);
	const FString BadMemberKey = KeepNeeded(Needed.MemberAttributes, Me ? &Me->Attributes : nullptr);
	if (!BadLobbyKey.IsEmpty() || !BadMemberKey.IsEmpty())
	{
		OnDone(MakeRequestOutcome(Operation, EEOSOperationCode::InvalidInput, FString::Printf(TEXT("Attribute name '%s' is reserved, or exceeds the SDK limit."),
			BadLobbyKey.IsEmpty() ? *BadMemberKey : *BadLobbyKey)));
		return;
	}
	if (Needed.IsEmpty())
	{
		OnDone(MakeRequestOutcome(Operation, EEOSOperationCode::Succeeded, TEXT("Nothing had to change.")));
		return;
	}

	const FTCHARToUTF8 LobbyId(*CurrentLobbyId);
	EOS_Lobby_UpdateLobbyModificationOptions ModificationOptions = {};
	ModificationOptions.ApiVersion = EOS_LOBBY_UPDATELOBBYMODIFICATION_API_LATEST;
	ModificationOptions.LocalUserId = EEOSLobbyNativePrivate::ToUser(LocalUser);
	ModificationOptions.LobbyId = LobbyId.Get();
	EOS_HLobbyModification Modification = nullptr;
	EOS_EResult Result = EOS_Lobby_UpdateLobbyModification(Lobby, &ModificationOptions, &Modification);
	ON_SCOPE_EXIT
	{
		if (Modification)
		{
			EOS_LobbyModification_Release(Modification);
		}
	};
	if (Result == EOS_EResult::EOS_Success && Modification)
	{
		Result = EEOSLobbyNativePrivate::WriteChanges(Modification, Needed);
	}
	if (Result != EOS_EResult::EOS_Success || !Modification)
	{
		const FString Reason = EEOSLobbyNativePrivate::ToText(Result);
		OnDone(MakeRequestOutcome(Operation, EEOSOperationCode::NativeStartRejected, FString::Printf(TEXT("EOS does not take the changes: %s."), *Reason), Reason));
		return;
	}

	EOS_Lobby_UpdateLobbyOptions Options = {};
	Options.ApiVersion = EOS_LOBBY_UPDATELOBBY_API_LATEST;
	Options.LobbyModificationHandle = Modification;
	EEOSLobbyNativePrivate::FRequest* Request = new EEOSLobbyNativePrivate::FRequest{ this, Platform,
		[Needed, Id = CurrentLobbyId, Generation = GetLobbyGeneration(), OnDone = MoveTemp(OnDone)](UEEOSLobbySubsystem& Self, EOS_EResult Answer)
		{
			if (Self.bShuttingDown)
			{
				return;
			}
			const bool bApplied = Answer == EOS_EResult::EOS_Success || Answer == EOS_EResult::EOS_NoChange;
			const FString AnswerText = EEOSLobbyNativePrivate::ToText(Answer);
			if (!Self.IsCurrentLobbyMembership(Id, Generation))
			{
				OnDone(Self.MakeRequestOutcome(Operation, EEOSOperationCode::Canceled, TEXT("The original lobby membership ended."), AnswerText));
				return;
			}
			if (bApplied)
			{
				Self.MirrorLobbyChanges(Needed);
			}
			UE_CLOG(!bApplied, LogExtendedEOS, Warning, TEXT("EEOSLobbySubsystem: EOS refused changes to the lobby: %s"), *AnswerText);
			OnDone(Self.MakeRequestOutcome(Operation, bApplied ? EEOSOperationCode::Succeeded : EEOSOperationCode::NativeFailure,
				bApplied ? FString(TEXT("Lobby update applied.")) : FString::Printf(TEXT("EOS refused the changes to the lobby: %s."), *AnswerText), AnswerText));
		} };
	EOS_Lobby_UpdateLobby(Lobby, &Options, Request, &EEOSLobbyNativePrivate::HandleRequestDone<EOS_Lobby_UpdateLobbyCallbackInfo>);
}

void UEEOSLobbySubsystem::MirrorLobbyChanges(const FEEOSLobbyChanges& Changes)
{
	// The online subsystem writes its whole copy with its next update, so an old value left there would come back.
	IOnlineSubsystem* OSS = GetExistingEOSOnlineSubsystem();
	const IOnlineSessionPtr Sessions = OSS ? OSS->GetSessionInterface() : IOnlineSessionPtr();
	FNamedOnlineSession* Native = Sessions.IsValid() ? Sessions->GetNamedSession(GetLobbySessionName()) : nullptr;
	if (!Native || !Native->SessionInfo.IsValid() || Native->GetSessionIdStr() != CurrentLobbyId)
	{
		return;
	}
	FOnlineSessionSettings& Settings = Native->SessionSettings;
	EEOSLobbyNativePrivate::MirrorAttributes(Changes.Attributes, Settings.Settings);
	if (Changes.MemberAttributes.Num() > 0)
	{
		const IOnlineIdentityPtr Identity = OSS->GetIdentityInterface();
		const FUniqueNetIdPtr Local = Identity.IsValid() ? Identity->GetUniquePlayerId(0) : FUniqueNetIdPtr();
		if (Local.IsValid() && Local->IsValid())
		{
			EEOSLobbyNativePrivate::MirrorAttributes(Changes.MemberAttributes, Settings.MemberSettings.FindOrAdd(Local.ToSharedRef()));
		}
	}
	if (Changes.Permission.IsSet())
	{
		Settings.bShouldAdvertise = Changes.Permission.GetValue() == EEOSLobbyPermission::Public;
		Settings.bAllowJoinViaPresence = Settings.bShouldAdvertise || Changes.Permission.GetValue() == EEOSLobbyPermission::Presence;
		ConfirmedVisibility.bKnown = true;
		ConfirmedVisibility.bShouldAdvertise = Settings.bShouldAdvertise;
		ConfirmedVisibility.LobbyId = CurrentLobbyId;
		ConfirmedVisibility.Generation = int64(LobbyGeneration);
	}
	if (Changes.Permission.IsSet() || Changes.MaxMembers.IsSet())
	{
		// As in StartLobbyUpdate: the slots are counted on the side the permission selects.
		const int32 MaxMembers = Changes.MaxMembers.Get(Settings.NumPublicConnections + Settings.NumPrivateConnections);
		Settings.NumPublicConnections = Settings.bShouldAdvertise ? MaxMembers : 0;
		Settings.NumPrivateConnections = Settings.bShouldAdvertise ? 0 : MaxMembers;
	}
	if (Changes.Attributes.Num() > 0)
	{
		const FOnlineSessionSettings Copy = Settings;
		RefreshCachedLobbyAttributes(Copy, /*bBroadcastChanges*/ true);
	}
}

void UEEOSLobbySubsystem::SendLobbyInvite(const FString& ProductUserId, FOnLobbyRequest OnDone)
{
	static const FName Operation(TEXT("SendLobbyInvite"));
	const TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform = GetOwningEOSPlatform();
	const EOS_HLobby Lobby = Platform.IsValid() ? EOS_Platform_GetLobbyInterface(*Platform) : nullptr;
	const FString LocalUser = GetLocalLobbyUserId();
	if (bShuttingDown || !Lobby || LocalUser.IsEmpty() || CurrentLobbyId.IsEmpty() || !IsInLobby())
	{
		OnDone(MakeRequestOutcome(Operation, EEOSOperationCode::InvalidTarget, TEXT("The user is in no lobby.")));
		return;
	}
	const EOS_ProductUserId Target = EEOSLobbyNativePrivate::ToUser(ProductUserId);
	if (ProductUserId.IsEmpty() || EOS_ProductUserId_IsValid(Target) != EOS_TRUE)
	{
		OnDone(MakeRequestOutcome(Operation, EEOSOperationCode::InvalidInput, FString::Printf(TEXT("'%s' is no Product User ID."), *FEEOSNativeOperationLease::SafeField(ProductUserId))));
		return;
	}

	const FTCHARToUTF8 LobbyId(*CurrentLobbyId);
	EOS_Lobby_SendInviteOptions Options = {};
	Options.ApiVersion = EOS_LOBBY_SENDINVITE_API_LATEST;
	Options.LobbyId = LobbyId.Get();
	Options.LocalUserId = EEOSLobbyNativePrivate::ToUser(LocalUser);
	Options.TargetUserId = Target;
	EEOSLobbyNativePrivate::FRequest* Request = new EEOSLobbyNativePrivate::FRequest{ this, Platform,
		[OnDone = MoveTemp(OnDone)](UEEOSLobbySubsystem& Self, EOS_EResult Answer)
		{
			if (Self.bShuttingDown)
			{
				return;
			}
			const bool bSent = Answer == EOS_EResult::EOS_Success;
			const FString AnswerText = EEOSLobbyNativePrivate::ToText(Answer);
			OnDone(Self.MakeRequestOutcome(Operation, bSent ? EEOSOperationCode::Succeeded : EEOSOperationCode::NativeFailure,
				bSent ? FString(TEXT("Invite sent.")) : FString::Printf(TEXT("EOS did not send the invite: %s."), *AnswerText), AnswerText));
		} };
	EOS_Lobby_SendInvite(Lobby, &Options, Request, &EEOSLobbyNativePrivate::HandleRequestDone<EOS_Lobby_SendInviteCallbackInfo>);
}

// ── Events ───────────────────────────────────────────────────────────────────

void UEEOSLobbySubsystem::SendLobbyEvent(const FEEOSLobbyEvent& Event) const
{
	if (!bShuttingDown)
	{
		OnLobbyEvent.Broadcast(Event);
	}
}

void UEEOSLobbySubsystem::EnsureLobbyEvents()
{
	const TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform = GetOwningEOSPlatform();
	if (EventPlatform.Pin() == Platform)
	{
		return;
	}
	RemoveLobbyEvents();
	const EOS_HLobby Lobby = Platform.IsValid() ? EOS_Platform_GetLobbyInterface(*Platform) : nullptr;
	if (!Lobby)
	{
		return;
	}
	EventPlatform = Platform;

	EOS_Lobby_AddNotifyLobbyUpdateReceivedOptions UpdatedOptions = {};
	UpdatedOptions.ApiVersion = EOS_LOBBY_ADDNOTIFYLOBBYUPDATERECEIVED_API_LATEST;
	UpdatedNotification = EOS_Lobby_AddNotifyLobbyUpdateReceived(Lobby, &UpdatedOptions, this, [](const EOS_Lobby_LobbyUpdateReceivedCallbackInfo* Data)
	{
		FEEOSLobbyEvent Event;
		Event.Type = EEOSLobbyEventType::Updated;
		Event.LobbyId = UTF8_TO_TCHAR(Data->LobbyId);
		EEOSLobbyNativePrivate::OnGameThread([Weak = TWeakObjectPtr<UEEOSLobbySubsystem>(static_cast<UEEOSLobbySubsystem*>(Data->ClientData)), Event]
		{
			if (const UEEOSLobbySubsystem* Self = Weak.Get())
			{
				Self->SendLobbyEvent(Event);
			}
		});
	});

	EOS_Lobby_AddNotifyLobbyMemberUpdateReceivedOptions MemberUpdatedOptions = {};
	MemberUpdatedOptions.ApiVersion = EOS_LOBBY_ADDNOTIFYLOBBYMEMBERUPDATERECEIVED_API_LATEST;
	MemberUpdatedNotification = EOS_Lobby_AddNotifyLobbyMemberUpdateReceived(Lobby, &MemberUpdatedOptions, this, [](const EOS_Lobby_LobbyMemberUpdateReceivedCallbackInfo* Data)
	{
		FEEOSLobbyEvent Event;
		Event.Type = EEOSLobbyEventType::MemberUpdated;
		Event.LobbyId = UTF8_TO_TCHAR(Data->LobbyId);
		Event.ProductUserId = EEOSLobbyNativePrivate::ToText(Data->TargetUserId);
		EEOSLobbyNativePrivate::OnGameThread([Weak = TWeakObjectPtr<UEEOSLobbySubsystem>(static_cast<UEEOSLobbySubsystem*>(Data->ClientData)), Event]
		{
			if (const UEEOSLobbySubsystem* Self = Weak.Get())
			{
				Self->SendLobbyEvent(Event);
			}
		});
	});

	EOS_Lobby_AddNotifyLobbyMemberStatusReceivedOptions StatusOptions = {};
	StatusOptions.ApiVersion = EOS_LOBBY_ADDNOTIFYLOBBYMEMBERSTATUSRECEIVED_API_LATEST;
	MemberStatusNotification = EOS_Lobby_AddNotifyLobbyMemberStatusReceived(Lobby, &StatusOptions, this, [](const EOS_Lobby_LobbyMemberStatusReceivedCallbackInfo* Data)
	{
		FEEOSLobbyEvent Event;
		switch (Data->CurrentStatus)
		{
		case EOS_ELobbyMemberStatus::EOS_LMS_JOINED:       Event.Type = EEOSLobbyEventType::MemberJoined; break;
		case EOS_ELobbyMemberStatus::EOS_LMS_LEFT:         Event.Type = EEOSLobbyEventType::MemberLeft; break;
		case EOS_ELobbyMemberStatus::EOS_LMS_DISCONNECTED: Event.Type = EEOSLobbyEventType::MemberDisconnected; break;
		case EOS_ELobbyMemberStatus::EOS_LMS_KICKED:       Event.Type = EEOSLobbyEventType::MemberKicked; break;
		case EOS_ELobbyMemberStatus::EOS_LMS_PROMOTED:     Event.Type = EEOSLobbyEventType::MemberPromoted; break;
		case EOS_ELobbyMemberStatus::EOS_LMS_CLOSED:       Event.Type = EEOSLobbyEventType::Closed; break;
		default:                                           Event.Type = EEOSLobbyEventType::Updated; break;
		}
		Event.LobbyId = UTF8_TO_TCHAR(Data->LobbyId);
		Event.ProductUserId = EEOSLobbyNativePrivate::ToText(Data->TargetUserId);
		EEOSLobbyNativePrivate::OnGameThread([Weak = TWeakObjectPtr<UEEOSLobbySubsystem>(static_cast<UEEOSLobbySubsystem*>(Data->ClientData)), Event]
		{
			if (const UEEOSLobbySubsystem* Self = Weak.Get())
			{
				Self->SendLobbyEvent(Event);
			}
		});
	});

	EOS_Lobby_AddNotifyLobbyInviteReceivedOptions InviteOptions = {};
	InviteOptions.ApiVersion = EOS_LOBBY_ADDNOTIFYLOBBYINVITERECEIVED_API_LATEST;
	InviteNotification = EOS_Lobby_AddNotifyLobbyInviteReceived(Lobby, &InviteOptions, this, [](const EOS_Lobby_LobbyInviteReceivedCallbackInfo* Data)
	{
		EEOSLobbyNativePrivate::OnGameThread([Weak = TWeakObjectPtr<UEEOSLobbySubsystem>(static_cast<UEEOSLobbySubsystem*>(Data->ClientData)),
			InviteId = FString(UTF8_TO_TCHAR(Data->InviteId)), To = EEOSLobbyNativePrivate::ToText(Data->LocalUserId), From = EEOSLobbyNativePrivate::ToText(Data->TargetUserId)]
		{
			const UEEOSLobbySubsystem* Self = Weak.Get();
			const EOS_HPlatform OwnPlatform = Self && !Self->bShuttingDown ? Self->GetPlatformHandle() : nullptr;
			if (!OwnPlatform || To != Self->GetLocalLobbyUserId())
			{
				return;
			}
			const FTCHARToUTF8 InviteIdText(*InviteId);
			EOS_Lobby_CopyLobbyDetailsHandleByInviteIdOptions Options = {};
			Options.ApiVersion = EOS_LOBBY_COPYLOBBYDETAILSHANDLEBYINVITEID_API_LATEST;
			Options.InviteId = InviteIdText.Get();
			EOS_HLobbyDetails Details = nullptr;
			if (EOS_Lobby_CopyLobbyDetailsHandleByInviteId(EOS_Platform_GetLobbyInterface(OwnPlatform), &Options, &Details) != EOS_EResult::EOS_Success || !Details)
			{
				UE_LOG(LogExtendedEOS, Warning, TEXT("EEOSLobbySubsystem: The lobby of an invite cannot be read"));
				return;
			}
			FEEOSLobbyEvent Event;
			Event.Type = EEOSLobbyEventType::InviteReceived;
			Event.InvitedTo = EEOSLobbyNativePrivate::ReadDetails(Details);
			EOS_LobbyDetails_Release(Details);
			Event.LobbyId = Event.InvitedTo.LobbyId;
			Event.ProductUserId = From;
			Self->SendLobbyEvent(Event);
		});
	});

	UE_CLOG(UpdatedNotification == EOS_INVALID_NOTIFICATIONID || MemberUpdatedNotification == EOS_INVALID_NOTIFICATIONID
		|| MemberStatusNotification == EOS_INVALID_NOTIFICATIONID || InviteNotification == EOS_INVALID_NOTIFICATIONID,
		LogExtendedEOS, Warning, TEXT("EEOSLobbySubsystem: EOS did not register every lobby notification; changes to lobbies show up later"));
}

void UEEOSLobbySubsystem::RemoveLobbyEvents()
{
	// A platform that is already released took its notifications with it.
	const TSharedPtr<IEOSPlatformHandle, ESPMode::ThreadSafe> Platform = EventPlatform.Pin();
	if (const EOS_HLobby Lobby = Platform.IsValid() ? EOS_Platform_GetLobbyInterface(*Platform) : nullptr)
	{
		if (UpdatedNotification != EOS_INVALID_NOTIFICATIONID)
		{
			EOS_Lobby_RemoveNotifyLobbyUpdateReceived(Lobby, UpdatedNotification);
		}
		if (MemberUpdatedNotification != EOS_INVALID_NOTIFICATIONID)
		{
			EOS_Lobby_RemoveNotifyLobbyMemberUpdateReceived(Lobby, MemberUpdatedNotification);
		}
		if (MemberStatusNotification != EOS_INVALID_NOTIFICATIONID)
		{
			EOS_Lobby_RemoveNotifyLobbyMemberStatusReceived(Lobby, MemberStatusNotification);
		}
		if (InviteNotification != EOS_INVALID_NOTIFICATIONID)
		{
			EOS_Lobby_RemoveNotifyLobbyInviteReceived(Lobby, InviteNotification);
		}
	}
	UpdatedNotification = MemberUpdatedNotification = MemberStatusNotification = InviteNotification = EOS_INVALID_NOTIFICATIONID;
	EventPlatform.Reset();
}
