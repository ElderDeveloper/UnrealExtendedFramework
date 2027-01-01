// Copyright Moon Punch Games. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFLobbyTestListener.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Messages/EFMessageSubsystem.h"
#include "Platform/EFPlatformMessages.h"
#include "Platform/EFLobbyData.h"
#include "Platform/EFLobbySubsystem.h"
#include "Platform/EFLocalPlatformProvider.h"
#include "Platform/EFPlatformSettings.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Testing/EFTestHelpers.h"

/**
 * The lobby subsystem with several players in one process, on the Local provider. Each player is a
 * game instance of its own, as in a Play In Editor session.
 */
namespace EFLobbyTestPrivate
{
	/** The settings the lobby tests change, put back afterwards; storage goes to a throwaway folder. */
	struct FScopedLobbySettings
	{
		FScopedLobbySettings()
		{
			UEFPlatformSettings* Settings = GetMutableDefault<UEFPlatformSettings>();
			bEnableLocal = Settings->bEnableLocalProvider;
			bLocalLobbies = Settings->bLocalProviderLobbies;
			bJoinInvites = Settings->bJoinAcceptedInvites;
			Version = Settings->LobbyVersion;
			FeatureProviders = Settings->FeatureProviders;

			Settings->bEnableLocalProvider = true;
			Settings->bLocalProviderLobbies = true;
			Settings->bJoinAcceptedInvites = false;
			Settings->LobbyVersion = TEXT("test-1");
			Settings->FeatureProviders.Reset();
			UEFLocalPlatformProvider::SetBareLobbyStoreForTests(false);

			Root = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("EFLobbies"), FGuid::NewGuid().ToString());
			UEFLocalPlatformProvider::SetStorageRootForTests(Root);
		}

		~FScopedLobbySettings()
		{
			UEFPlatformSettings* Settings = GetMutableDefault<UEFPlatformSettings>();
			Settings->bEnableLocalProvider = bEnableLocal;
			Settings->bLocalProviderLobbies = bLocalLobbies;
			Settings->bJoinAcceptedInvites = bJoinInvites;
			Settings->LobbyVersion = Version;
			Settings->FeatureProviders = FeatureProviders;
			UEFLocalPlatformProvider::SetBareLobbyStoreForTests(false);
			UEFLocalPlatformProvider::SetStorageRootForTests(FString());
			IFileManager::Get().DeleteDirectory(*Root, /*RequireExists*/ false, /*Tree*/ true);
		}

		TGuardValue<bool> Broadcast{ GetMutableDefault<UEFPlatformSettings>()->bBroadcastMessages, true };
		FString Root;
		FString Version;
		bool bEnableLocal = true;
		bool bLocalLobbies = true;
		bool bJoinInvites = false;
		TMap<EEFPlatformFeature, FName> FeatureProviders;
	};

	/** What a call answered. */
	struct FAnswer
	{
		TOptional<FEFResult> Result;
		FEFLobbyInfo Lobby;
		TArray<FEFLobbyInfo> Lobbies;
		int32 Times = 0;

		bool Succeeded() const { return Times == 1 && Result.IsSet() && Result->IsSuccess(); }
		bool FailedWith(const TCHAR* Code) const { return Times == 1 && Result.IsSet() && !Result->IsSuccess() && Result->HasCode(Code); }
	};

	struct FPlayer
	{
		FPlayer()
		{
			Game = MakeShared<EFTest::FScopedGameInstance>();
			Lobbies = Game->GetSubsystem<UEFLobbySubsystem>();
			Local = Game->GetSubsystem<UEFLocalPlatformProvider>();
			// A store plugin enabled in the test project must not get the test's lobbies.
			if (UEFPlatformSubsystem* Platform = Game->GetSubsystem<UEFPlatformSubsystem>())
			{
				for (UEFPlatformProviderSubsystem* Provider : Platform->GetProviders())
				{
					if (Provider != Local)
					{
						Platform->UnregisterProvider(Provider);
					}
				}
			}
			Listener.Reset(NewObject<UEFLobbyTestListener>());
			if (Lobbies)
			{
				Listener->Listen(*Lobbies);
			}
		}

		FString UserId() const { return Local->GetLocalUser().UserId; }

		/** The events since the last call, joined. */
		FString Events() { return Listener->Take(); }

		TSharedPtr<EFTest::FScopedGameInstance> Game;
		UEFLobbySubsystem* Lobbies = nullptr;
		UEFLocalPlatformProvider* Local = nullptr;
		TStrongObjectPtr<UEFLobbyTestListener> Listener;
	};

	/** The players of one test and what their calls answered. Lives until the test's last latent command. */
	struct FSession
	{
		explicit FSession(FAutomationTestBase& InTest, int32 NumPlayers) : Test(InTest)
		{
			for (int32 Index = 0; Index < NumPlayers; ++Index)
			{
				Players.Add(MakeShared<FPlayer>());
			}
		}

		~FSession()
		{
			// The games before the settings they were made with.
			Players.Reset();
		}

		FPlayer& Ada() { return *Players[0]; }
		FPlayer& Ben() { return *Players[1]; }
		FPlayer& Cem() { return *Players[2]; }

		/** A callback that writes its answer down under Name. */
		UEFLobbySubsystem::FOnLobby OnLobby(const TCHAR* Name)
		{
			const TSharedRef<FAnswer> Answer = Expect(Name);
			return [Answer](const FEFResult& Result, const FEFLobbyInfo& Lobby)
			{
				Answer->Result = Result;
				Answer->Lobby = Lobby;
				++Answer->Times;
			};
		}

		UEFLobbySubsystem::FOnLobbies OnLobbies(const TCHAR* Name)
		{
			const TSharedRef<FAnswer> Answer = Expect(Name);
			return [Answer](const FEFResult& Result, const TArray<FEFLobbyInfo>& Lobbies)
			{
				Answer->Result = Result;
				Answer->Lobbies = Lobbies;
				++Answer->Times;
			};
		}

		UEFLobbySubsystem::FOnResult OnResult(const TCHAR* Name)
		{
			const TSharedRef<FAnswer> Answer = Expect(Name);
			return [Answer](const FEFResult& Result)
			{
				Answer->Result = Result;
				++Answer->Times;
			};
		}

		const FAnswer& operator[](const TCHAR* Name) const { return *Answers.FindChecked(FString(Name)); }

		bool AllAnswered() const
		{
			for (const TPair<FString, TSharedPtr<FAnswer>>& Pair : Answers)
			{
				if (Pair.Value->Times == 0)
				{
					return false;
				}
			}
			return true;
		}

		/** Runs Body, then waits until every call has answered and what the players see has settled. */
		static void Then(const TSharedRef<FSession>& Session, const TCHAR* What, TFunction<void(FSession& Session)> Body)
		{
			ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([Session, Body = MoveTemp(Body)]
			{
				Body(*Session);
				Session->SettledFrames = 0;
			}));
			ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(&Session->Test, What, [Session]
			{
				Session->SettledFrames = Session->AllAnswered() ? Session->SettledFrames + 1 : 0;
				return Session->SettledFrames > 8;
			}, 30.f));
		}

		FScopedLobbySettings Settings;
		FAutomationTestBase& Test;
		TArray<TSharedPtr<FPlayer>> Players;

	private:
		TSharedRef<FAnswer> Expect(const TCHAR* Name)
		{
			const TSharedRef<FAnswer> Answer = MakeShared<FAnswer>();
			Answers.Add(FString(Name), Answer);
			return Answer;
		}

		TMap<FString, TSharedPtr<FAnswer>> Answers;
		int32 SettledFrames = 0;
	};

	/** Starts a test's session, or reports why the test cannot run. */
	TSharedPtr<FSession> Begin(FAutomationTestBase& Test, int32 NumPlayers)
	{
		TSharedPtr<FSession> Session = MakeShared<FSession>(Test, NumPlayers);
		for (const TSharedPtr<FPlayer>& Player : Session->Players)
		{
			if (!Test.TestNotNull(TEXT("the lobby subsystem exists"), Player->Lobbies) || !Test.TestNotNull(TEXT("the Local provider exists"), Player->Local))
			{
				return nullptr;
			}
		}
		return Session;
	}

	FEFLobbySettings MakeSettings(EEFLobbyVisibility Visibility = EEFLobbyVisibility::Public, int32 MaxMembers = 4)
	{
		FEFLobbySettings Settings;
		Settings.Visibility = Visibility;
		Settings.MaxMembers = MaxMembers;
		return Settings;
	}

	TMap<FString, FString> One(const TCHAR* Key, const TCHAR* Value)
	{
		TMap<FString, FString> Attributes;
		Attributes.Add(Key, Value);
		return Attributes;
	}
}

using EFLobbyTestPrivate::FSession;

// Rules that need no lobby

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyRulesTest, "ExtendedFoundation.Platform.Lobbies.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyRulesTest::RunTest(const FString& Parameters)
{
	// Ids
	const FEFLobbyId Id(TEXT("Steam"), TEXT("109775240917826312"));
	TestEqual(TEXT("an id reads as provider and id"), Id.ToString(), TEXT("Steam:109775240917826312"));
	TestTrue(TEXT("and back"), FEFLobbyId::FromString(TEXT(" Steam:109775240917826312 ")) == Id);
	TestTrue(TEXT("an id may contain a colon"), FEFLobbyId::FromString(TEXT("EOS:a:b")).Id == TEXT("a:b"));
	TestFalse(TEXT("text without a provider is no id"), FEFLobbyId::FromString(TEXT("109775240917826312")).IsValid());
	TestFalse(TEXT("ids that differ in case are different lobbies"), FEFLobbyId(TEXT("EOS"), TEXT("abc")) == FEFLobbyId(TEXT("EOS"), TEXT("ABC")));

	// Attributes
	TestTrue(TEXT("a plain attribute is fine"), EFLobby::FindAttributeProblem(TEXT("map_2"), TEXT("Harbor")).IsEmpty());
	TestTrue(TEXT("an empty value is fine: it removes"), EFLobby::FindAttributeProblem(TEXT("map"), TEXT("")).IsEmpty());
	TestFalse(TEXT("an empty key is not"), EFLobby::FindAttributeProblem(TEXT(" "), TEXT("x")).IsEmpty());
	TestFalse(TEXT("a key with a space is not"), EFLobby::FindAttributeProblem(TEXT("my map"), TEXT("x")).IsEmpty());
	TestFalse(TEXT("the layer's own keys are not"), EFLobby::FindAttributeProblem(TEXT("ef_owner"), TEXT("x")).IsEmpty());
	TestFalse(TEXT("a key that is too long is not"), EFLobby::FindAttributeProblem(FString::ChrN(EFLobby::MaxAttributeKeyLength + 1, TEXT('K')), TEXT("x")).IsEmpty());
	TestTrue(TEXT("a value of the most bytes is fine"), EFLobby::FindAttributeProblem(TEXT("k"), FString::ChrN(EFLobby::MaxAttributeValueBytes, TEXT('v'))).IsEmpty());
	TestFalse(TEXT("one byte more is not"), EFLobby::FindAttributeProblem(TEXT("k"), FString::ChrN(EFLobby::MaxAttributeValueBytes + 1, TEXT('v'))).IsEmpty());
	TestFalse(TEXT("bytes count, not characters"), EFLobby::FindAttributeProblem(TEXT("k"), FString::ChrN(EFLobby::MaxAttributeValueBytes / 2 + 1, static_cast<TCHAR>(0x00FC))).IsEmpty());

	// Filters
	TMap<FString, FString> Attributes;
	Attributes.Add(TEXT("MAP"), TEXT("Harbor"));
	Attributes.Add(TEXT("LEVEL"), TEXT("12"));
	TestTrue(TEXT("equal"), EFLobby::Matches(FEFLobbyFilter(TEXT("map"), TEXT("Harbor")), Attributes));
	TestFalse(TEXT("equal minds the case"), EFLobby::Matches(FEFLobbyFilter(TEXT("map"), TEXT("harbor")), Attributes));
	TestTrue(TEXT("not equal"), EFLobby::Matches(FEFLobbyFilter(TEXT("map"), TEXT("Desert"), EEFLobbyFilterOp::NotEqual), Attributes));
	TestTrue(TEXT("a missing attribute is not equal"), EFLobby::Matches(FEFLobbyFilter(TEXT("mode"), TEXT("Duel"), EEFLobbyFilterOp::NotEqual), Attributes));
	TestFalse(TEXT("a missing attribute is not less"), EFLobby::Matches(FEFLobbyFilter(TEXT("mode"), TEXT("5"), EEFLobbyFilterOp::Less), Attributes));
	TestTrue(TEXT("numbers compare as numbers, not as text"), EFLobby::Matches(FEFLobbyFilter(TEXT("level"), TEXT("9"), EEFLobbyFilterOp::Greater), Attributes));
	TestTrue(TEXT("at least"), EFLobby::Matches(FEFLobbyFilter(TEXT("level"), TEXT("12"), EEFLobbyFilterOp::GreaterOrEqual), Attributes));
	TestTrue(TEXT("at most"), EFLobby::Matches(FEFLobbyFilter(TEXT("level"), TEXT("12"), EEFLobbyFilterOp::LessOrEqual), Attributes));
	TestFalse(TEXT("text is not comparable as a number"), EFLobby::Matches(FEFLobbyFilter(TEXT("map"), TEXT("5"), EEFLobbyFilterOp::Greater), Attributes));

	// Join codes
	const FString Code = EFLobby::MakeJoinCode(6);
	TestEqual(TEXT("a code has the length asked for"), Code.Len(), 6);
	TestEqual(TEXT("a code is written the way it is compared"), EFLobby::NormalizeJoinCode(Code), Code);
	TestEqual(TEXT("codes forgive spaces, dashes and small letters"), EFLobby::NormalizeJoinCode(TEXT(" kx7-m q2 ")), TEXT("KX7MQ2"));
	TSet<FString> Codes;
	for (int32 Index = 0; Index < 200; ++Index)
	{
		Codes.Add(EFLobby::MakeJoinCode(8));
	}
	TestEqual(TEXT("codes differ"), Codes.Num(), 200);

	// Kicked players
	FString Kicked;
	for (int32 Index = 0; Index < 40; ++Index)
	{
		Kicked = EFLobbyData::AddKicked(Kicked, FString::Printf(TEXT("user%d"), Index));
	}
	TestTrue(TEXT("the kicked list fits in an attribute"), Kicked.Len() <= EFLobby::MaxAttributeValueBytes);
	TestTrue(TEXT("the newest entries are kept"), EFLobbyData::IsKicked(Kicked, TEXT("user39")) && EFLobbyData::IsKicked(Kicked, TEXT("user15")));
	TestFalse(TEXT("the oldest made room"), EFLobbyData::IsKicked(Kicked, TEXT("user0")));
	TestFalse(TEXT("others are not on it"), EFLobbyData::IsKicked(Kicked, TEXT("somebody")));
	TestFalse(TEXT("an entry can be removed"), EFLobbyData::IsKicked(EFLobbyData::RemoveKicked(Kicked, TEXT("user39")), TEXT("user39")));
	TestTrue(TEXT("the last removal leaves an empty value"), EFLobbyData::RemoveKicked(EFLobbyData::AddKicked(FString(), TEXT("a")), TEXT("a")).IsEmpty());

	// The announced server
	const EFLobbyData::FServer Server = EFLobbyData::ParseServer(TEXT("3|203.0.113.5:7777"));
	TestTrue(TEXT("an address reads back"), Server.Number == 3 && Server.Address == TEXT("203.0.113.5:7777") && Server.HostId.IsEmpty());
	const EFLobbyData::FServer Hosted = EFLobbyData::ParseServer(TEXT("4|steam.7:7777|user7"));
	TestTrue(TEXT("a member's own game as the server reads back"), Hosted.Address == TEXT("steam.7:7777") && Hosted.HostId == TEXT("user7"));
	TestEqual(TEXT("and is written the same way"), Hosted.ToString(), TEXT("4|steam.7:7777|user7"));
	TestTrue(TEXT("a server that was taken back keeps its number"), EFLobbyData::ParseServer(TEXT("5|")).Number == 5 && EFLobbyData::ParseServer(TEXT("5|")).Address.IsEmpty());
	TestTrue(TEXT("a map of the player's own game is no server"), EFLobbyData::ParseServer(TEXT("4|/Game/Maps/Credits?listen")).Address.IsEmpty());
	return true;
}

// The way of most games

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyFlowTest, "ExtendedFoundation.Platform.Lobbies.CreateFindJoin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyFlowTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 3);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	// A single membership delta reaches the exact tag, its parent and the observer in order.
	const auto Deliveries = MakeShared<FString>();
	auto* Bus = Session->Ada().Game->GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Ada's bus"), Bus)) return false;
	const auto Updates = MakeShared<int32>(0);
	const auto Members = MakeShared<int32>(0);
	const auto Owners = MakeShared<int32>(0);
	Bus->RegisterListener<FEFLobbyUpdatedMessage>(EFPlatformMessages::LobbyUpdated,
		[Updates](FGameplayTag, const FEFLobbyUpdatedMessage&) { ++*Updates; });
	Bus->RegisterListener<FEFLobbyMemberMessage>(EFPlatformMessages::LobbyMemberUpdated,
		[Members](FGameplayTag, const FEFLobbyMemberMessage&) { ++*Members; });
	Session->Ben().Game->GetSubsystem<UEFMessageSubsystem>()->RegisterListener<FEFLobbyMemberMessage>(
		EFPlatformMessages::LobbyOwnerChanged, [Owners](FGameplayTag, const FEFLobbyMemberMessage&) { ++*Owners; });
	const auto Joined = EFPlatformMessages::LobbyMemberJoined.GetTag();
	Bus->RegisterListener<FEFLobbyMemberMessage>(Joined,
		[Deliveries](FGameplayTag, const FEFLobbyMemberMessage&) { *Deliveries += TEXT("exact "); });
	Bus->RegisterListener<FEFLobbyMemberMessage>(FGameplayTag::RequestGameplayTag(TEXT("Extended.Platform.Lobby")),
		[Deliveries, Joined](FGameplayTag Channel, const FEFLobbyMemberMessage&)
		{
			if (Channel == Joined) *Deliveries += TEXT("parent ");
		}, EEFMessageMatch::PartialMatch);
	Bus->OnAnyMessage.AddLambda([Deliveries, Joined](FGameplayTag Channel, const FInstancedStruct& Payload)
	{
		if (Channel == Joined && Payload.GetPtr<FEFLobbyMemberMessage>()) *Deliveries += TEXT("any");
	});

	FSession::Then(Session, TEXT("creating"), [this](FSession& S)
	{
		TestNotEqual(TEXT("each player of the process is a different user"), S.Ada().UserId(), S.Ben().UserId());

		FEFLobbySettings Settings = EFLobbyTestPrivate::MakeSettings(EEFLobbyVisibility::Public, 3);
		Settings.Attributes.Add(TEXT("map"), TEXT("Harbor"));
		Settings.Attributes.Add(TEXT("level"), TEXT("12"));
		S.Ada().Lobbies->CreateLobby(Settings, S.OnLobby(TEXT("create")));
		TestTrue(TEXT("nothing answers before its call returned"), S[TEXT("create")].Times == 0 && S.Ada().Lobbies->IsEntering());
	});
	FSession::Then(Session, TEXT("searching"), [this](FSession& S)
	{
		const FEFLobbyInfo& Lobby = S[TEXT("create")].Lobby;
		TestTrue(TEXT("creating succeeds"), S[TEXT("create")].Succeeded());
		TestTrue(TEXT("Ada is in her lobby, as its owner"), S.Ada().Lobbies->IsInLobby() && S.Ada().Lobbies->IsLobbyOwner() && !S.Ada().Lobbies->IsEntering());
		TestTrue(TEXT("the lobby is as asked for"), Lobby.MaxMembers == 3 && Lobby.MemberCount == 1 && Lobby.GetOpenSlots() == 2 && Lobby.Visibility == EEFLobbyVisibility::Public && Lobby.bJoinable);
		TestEqual(TEXT("attributes are found in any case"), Lobby.GetAttribute(TEXT("Map")), TEXT("Harbor"));
		TestEqual(TEXT("the layer's own attributes are hidden"), Lobby.Attributes.Num(), 2);
		TestTrue(TEXT("the owner is the only member"), Lobby.Members.Num() == 1 && Lobby.Members[0].bIsOwner && Lobby.Members[0].bIsLocalUser && Lobby.OwnerId == S.Ada().UserId());
		TestEqual(TEXT("the event fired once"), S.Ada().Events(), TEXT("entered"));

		FEFLobbySearch Harbor;
		Harbor.Filters.Add(FEFLobbyFilter(TEXT("map"), TEXT("Harbor")));
		Harbor.Filters.Add(FEFLobbyFilter(TEXT("level"), TEXT("9"), EEFLobbyFilterOp::Greater));
		FEFLobbySearch Desert;
		Desert.Filters.Add(FEFLobbyFilter(TEXT("map"), TEXT("Desert")));
		FEFLobbySearch Roomy;
		Roomy.MinOpenSlots = 3;
		S.Ben().Lobbies->FindLobbies(Harbor, S.OnLobbies(TEXT("harbor")));
		S.Ben().Lobbies->FindLobbies(Desert, S.OnLobbies(TEXT("desert")));
		S.Ben().Lobbies->FindLobbies(Roomy, S.OnLobbies(TEXT("roomy")));
		S.Ada().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("own")));
	});
	FSession::Then(Session, TEXT("joining"), [this](FSession& S)
	{
		TestTrue(TEXT("the search finds the lobby"), S[TEXT("harbor")].Succeeded() && S[TEXT("harbor")].Lobbies.Num() == 1);
		TestTrue(TEXT("finding nothing is a success"), S[TEXT("desert")].Succeeded() && S[TEXT("desert")].Lobbies.Num() == 0);
		TestTrue(TEXT("a lobby without enough room is left out"), S[TEXT("roomy")].Succeeded() && S[TEXT("roomy")].Lobbies.Num() == 0);
		TestEqual(TEXT("the user's own lobby is not a result"), S[TEXT("own")].Lobbies.Num(), 0);
		if (S[TEXT("harbor")].Lobbies.Num() != 1)
		{
			return;
		}
		const FEFLobbyInfo& Found = S[TEXT("harbor")].Lobbies[0];
		TestTrue(TEXT("a result tells what a server browser shows"), Found.MemberCount == 1 && Found.MaxMembers == 3 && !Found.OwnerName.IsEmpty() && Found.GetAttribute(TEXT("MAP")) == TEXT("Harbor"));
		TestEqual(TEXT("but not who is in"), Found.Members.Num(), 0);
		S.Ben().Lobbies->JoinLobby(Found.Id, S.OnLobby(TEXT("join")));
		S.Cem().Lobbies->QueryLobby(Found.Id, S.OnLobby(TEXT("query")));
	});
	FSession::Then(Session, TEXT("changing attributes"), [this, Deliveries](FSession& S)
	{
		TestTrue(TEXT("joining succeeds"), S[TEXT("join")].Succeeded() && S[TEXT("join")].Lobby.Members.Num() == 2);
		TestTrue(TEXT("a lobby can be read without joining"), S[TEXT("query")].Succeeded() && S[TEXT("query")].Lobby.GetAttribute(TEXT("LEVEL")) == TEXT("12") && !S.Cem().Lobbies->IsInLobby());
		TestTrue(TEXT("Ben is a member, not the owner"), S.Ben().Lobbies->IsInLobby() && !S.Ben().Lobbies->IsLobbyOwner());
		TestEqual(TEXT("One membership event in dispatch order"), *Deliveries, TEXT("exact parent any"));
		S.Ada().Local->NotifyLobbyChanged(S.Ada().Lobbies->GetCurrentLobby().Id.Id);
		TestEqual(TEXT("Ada hears about Ben"), S.Ada().Events(), TEXT("+Ben"));
		TestEqual(TEXT("Ben hears only that he entered"), S.Ben().Events(), TEXT("entered"));

		S.Ben().Lobbies->SetMemberAttributes(EFLobbyTestPrivate::One(TEXT("ready"), TEXT("yes")), S.OnResult(TEXT("ready")));
		TMap<FString, FString> Changes = EFLobbyTestPrivate::One(TEXT("MAP"), TEXT("Desert"));
		Changes.Add(TEXT("level"), FString());
		S.Ada().Lobbies->SetLobbyAttributes(Changes, S.OnResult(TEXT("map")));
		S.Ben().Lobbies->SetLobbyAttributes(EFLobbyTestPrivate::One(TEXT("map"), TEXT("Mine")), S.OnResult(TEXT("not his")));
	});
	FSession::Then(Session, TEXT("leaving"), [this, Deliveries, Members, Updates](FSession& S)
	{
		TestEqual(TEXT("One member change on the bus"), *Members, 1);
		TestEqual(TEXT("One settings change on the bus"), *Updates, 1);
		TestEqual(TEXT("Refreshing the same membership cannot announce another join"), *Deliveries, TEXT("exact parent any"));
		TestTrue(TEXT("writes succeed"), S[TEXT("ready")].Succeeded() && S[TEXT("map")].Succeeded());
		TestTrue(TEXT("only the owner changes the lobby"), S[TEXT("not his")].FailedWith(EFPlatformResultCodes::NotLobbyOwner));
		const FEFLobbyInfo& AdaSees = S.Ada().Lobbies->GetCurrentLobby();
		const FEFLobbyInfo& BenSees = S.Ben().Lobbies->GetCurrentLobby();
		const FEFLobbyMember* Ben = AdaSees.FindMember(S.Ben().UserId());
		TestTrue(TEXT("Ada sees that Ben is ready"), Ben && Ben->GetAttribute(TEXT("Ready")) == TEXT("yes"));
		TestEqual(TEXT("Ben sees the new map"), BenSees.GetAttribute(TEXT("map")), TEXT("Desert"));
		TestEqual(TEXT("an empty value removed the level"), BenSees.GetAttribute(TEXT("level"), TEXT("gone")), TEXT("gone"));
		TestTrue(TEXT("both heard about both changes"), AdaSees.Attributes.Num() == 1);
		const FString AdaHeard = S.Ada().Events();
		const FString BenHeard = S.Ben().Events();
		TestTrue(TEXT("Ada heard: ") + AdaHeard, AdaHeard == TEXT("member Ben, updated") || AdaHeard == TEXT("updated, member Ben"));
		TestTrue(TEXT("Ben heard: ") + BenHeard, BenHeard == TEXT("member Ben, updated") || BenHeard == TEXT("updated, member Ben"));

		S.Cem().Lobbies->JoinLobby(BenSees.Id, S.OnLobby(TEXT("third")));
	});
	FSession::Then(Session, TEXT("the owner leaving"), [this](FSession& S)
	{
		TestTrue(TEXT("a third player fits"), S[TEXT("third")].Succeeded());
		S.Ada().Events();
		S.Ben().Events();
		S.Ada().Lobbies->LeaveLobby(S.OnResult(TEXT("leave")));
	});
	FSession::Then(Session, TEXT("the others leaving"), [this, Owners](FSession& S)
	{
		TestEqual(TEXT("One change of owner on the bus"), *Owners, 1);
		TestTrue(TEXT("leaving succeeds"), S[TEXT("leave")].Succeeded() && !S.Ada().Lobbies->IsInLobby());
		TestEqual(TEXT("Ada's own event"), S.Ada().Events(), TEXT("out Left"));
		TestEqual(TEXT("Ben hears that Ada left and that he is the owner now"), S.Ben().Events(), TEXT("-Ada Left, owner Ben"));
		TestTrue(TEXT("Ben owns the lobby"), S.Ben().Lobbies->IsLobbyOwner() && !S.Cem().Lobbies->IsLobbyOwner());

		// Strangers see the new owner's name, which only his own game could put there.
		S.Ada().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("taken over")));
		S.Cem().Lobbies->LeaveLobby();
		S.Ada().Lobbies->LeaveLobby(S.OnResult(TEXT("leave nothing")));
	});
	FSession::Then(Session, TEXT("the end"), [this](FSession& S)
	{
		const TArray<FEFLobbyInfo>& Found = S[TEXT("taken over")].Lobbies;
		TestTrue(TEXT("the lobby carries its new owner"), Found.Num() == 1 && Found[0].OwnerId == S.Ben().UserId() && Found[0].OwnerName == S.Ben().Local->GetLocalUser().DisplayName);
		TestTrue(TEXT("leaving nothing succeeds"), S[TEXT("leave nothing")].Succeeded());
		S.Ben().Lobbies->LeaveLobby();
	});
	FSession::Then(Session, TEXT("a last search"), [](FSession& S)
	{
		S.Ada().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("empty")));
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
	{
		TestEqual(TEXT("a lobby ends with its last member"), (*Session)[TEXT("empty")].Lobbies.Num(), 0);
	}));
	return true;
}

// Who may enter

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyAccessTest, "ExtendedFoundation.Platform.Lobbies.Access",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyAccessTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 3);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	FSession::Then(Session, TEXT("a private lobby with a code, and one of Cem's own"), [](FSession& S)
	{
		FEFLobbySettings Settings = EFLobbyTestPrivate::MakeSettings(EEFLobbyVisibility::Private, 2);
		Settings.bUseJoinCode = true;
		S.Ada().Lobbies->CreateLobby(Settings, S.OnLobby(TEXT("create")));
		S.Cem().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(EEFLobbyVisibility::Private), S.OnLobby(TEXT("cem")));
	});
	FSession::Then(Session, TEXT("the code"), [this](FSession& S)
	{
		const FEFLobbyInfo& Lobby = S[TEXT("create")].Lobby;
		TestTrue(TEXT("the lobby has a code and is still private"), Lobby.JoinCode.Len() == 6 && Lobby.Visibility == EEFLobbyVisibility::Private);
		S.Ben().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("search")));
		S.Ben().Lobbies->JoinLobby(S[TEXT("cem")].Lobby.Id, S.OnLobby(TEXT("uninvited")));
	});
	FSession::Then(Session, TEXT("a wrong code"), [this](FSession& S)
	{
		TestEqual(TEXT("searches do not list a private lobby, with a code or without"), S[TEXT("search")].Lobbies.Num(), 0);
		TestTrue(TEXT("without an invite nobody joins a private lobby"), S[TEXT("uninvited")].FailedWith(EFPlatformResultCodes::LobbyLocked));
		S.Ben().Lobbies->JoinLobbyByCode(TEXT("000000"), S.OnLobby(TEXT("wrong code")));
	});
	FSession::Then(Session, TEXT("the code of an older game"), [this](FSession& S)
	{
		TestTrue(TEXT("an unknown code is not found"), S[TEXT("wrong code")].FailedWith(EFPlatformResultCodes::NotFound));
		GetMutableDefault<UEFPlatformSettings>()->LobbyVersion = TEXT("test-2");
		S.Ben().Lobbies->JoinLobbyByCode(S[TEXT("create")].Lobby.JoinCode, S.OnLobby(TEXT("old version")));
	});
	FSession::Then(Session, TEXT("the right code"), [this](FSession& S)
	{
		TestTrue(TEXT("another version is named as the reason"), S[TEXT("old version")].FailedWith(EFPlatformResultCodes::VersionMismatch));
		GetMutableDefault<UEFPlatformSettings>()->LobbyVersion = TEXT("test-1");
		const FString Code = S[TEXT("create")].Lobby.JoinCode;
		S.Ben().Lobbies->JoinLobbyByCode(Code.Left(3).ToLower() + TEXT("-") + Code.Mid(3), S.OnLobby(TEXT("code")));
	});
	FSession::Then(Session, TEXT("a full lobby"), [this](FSession& S)
	{
		TestTrue(TEXT("the code opens the lobby"), S[TEXT("code")].Succeeded() && S.Ben().Lobbies->GetCurrentLobby().Id == S[TEXT("create")].Lobby.Id);
		S.Cem().Events();
		S.Cem().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("full")));
		S.Ada().Lobbies->SetMaxMembers(1, S.OnResult(TEXT("too small")));
	});
	FSession::Then(Session, TEXT("more room"), [this](FSession& S)
	{
		TestTrue(TEXT("a full lobby is named as the reason"), S[TEXT("full")].FailedWith(EFPlatformResultCodes::LobbyFull) && S[TEXT("full")].Result->bRetryable);
		TestTrue(TEXT("and Cem still has his own lobby"), S.Cem().Lobbies->GetCurrentLobby().Id == S[TEXT("cem")].Lobby.Id && S.Cem().Events().IsEmpty());
		TestTrue(TEXT("a lobby cannot be smaller than its members"), S[TEXT("too small")].FailedWith(EFResultCodes::InvalidArgument));
		S.Ada().Lobbies->SetMaxMembers(3, S.OnResult(TEXT("bigger")));
		// Both in one go: the second must not undo the first.
		S.Ada().Lobbies->SetVisibility(EEFLobbyVisibility::Public, S.OnResult(TEXT("public")));
		S.Ada().Lobbies->SetJoinable(false, S.OnResult(TEXT("lock")));
	});
	FSession::Then(Session, TEXT("a locked lobby"), [this](FSession& S)
	{
		TestTrue(TEXT("the changes succeed"), S[TEXT("bigger")].Succeeded() && S[TEXT("public")].Succeeded() && S[TEXT("lock")].Succeeded());
		const FEFLobbyInfo& Lobby = S.Ben().Lobbies->GetCurrentLobby();
		TestTrue(TEXT("members see all three"), Lobby.MaxMembers == 3 && Lobby.Visibility == EEFLobbyVisibility::Public && !Lobby.bJoinable);
		S.Cem().Lobbies->JoinLobby(Lobby.Id, S.OnLobby(TEXT("locked")));
		S.Cem().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("hidden")));
	});
	FSession::Then(Session, TEXT("unlocking"), [this](FSession& S)
	{
		TestTrue(TEXT("a locked lobby lets nobody in"), S[TEXT("locked")].FailedWith(EFPlatformResultCodes::LobbyLocked));
		TestEqual(TEXT("and is not listed"), S[TEXT("hidden")].Lobbies.Num(), 0);
		S.Ada().Lobbies->SetJoinable(true, S.OnResult(TEXT("unlock")));
	});
	FSession::Then(Session, TEXT("another version"), [this](FSession& S)
	{
		TestTrue(TEXT("unlocking keeps it public"), S.Ada().Lobbies->GetCurrentLobby().Visibility == EEFLobbyVisibility::Public && S.Ada().Lobbies->GetCurrentLobby().bJoinable);
		GetMutableDefault<UEFPlatformSettings>()->LobbyVersion = TEXT("test-2");
		S.Cem().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("version search")));
		S.Cem().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("version join")));
	});
	FSession::Then(Session, TEXT("moving over"), [this](FSession& S)
	{
		TestEqual(TEXT("lobbies of another version are not listed"), S[TEXT("version search")].Lobbies.Num(), 0);
		TestTrue(TEXT("and not joined"), S[TEXT("version join")].FailedWith(EFPlatformResultCodes::VersionMismatch));
		GetMutableDefault<UEFPlatformSettings>()->LobbyVersion = TEXT("test-1");
		S.Cem().Events();
		S.Cem().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("move")));
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
	{
		FSession& S = *Session;
		TestTrue(TEXT("joining another lobby succeeds"), S[TEXT("move")].Succeeded() && S[TEXT("move")].Lobby.Members.Num() == 3);
		TestEqual(TEXT("and leaves the first one"), S.Cem().Events(), TEXT("out Left, entered"));
	}));
	return true;
}

// Kicking and promoting, on a store that removes members itself (EOS) and on one that does not (Steam)

namespace EFLobbyTestPrivate
{
	void AddKickTest(FAutomationTestBase& Test, const TSharedRef<FSession>& Session, bool bBareStore)
	{
		FSession::Then(Session, TEXT("three players"), [bBareStore](FSession& S)
		{
			UEFLocalPlatformProvider::SetBareLobbyStoreForTests(bBareStore);
			S.Ada().Lobbies->CreateLobby(MakeSettings(), S.OnLobby(TEXT("create")));
		});
		FSession::Then(Session, TEXT("joining"), [](FSession& S)
		{
			S.Ben().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("ben")));
			S.Cem().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("cem")));
		});
		FSession::Then(Session, TEXT("kicking both"), [&Test](FSession& S)
		{
			Test.TestEqual(TEXT("three are in"), S.Ada().Lobbies->GetCurrentLobby().Members.Num(), 3);
			const FString Joined = S.Ada().Events();
			Test.TestTrue(TEXT("Ada heard of both, by name: ") + Joined, Joined.Contains(TEXT("+Ben")) && Joined.Contains(TEXT("+Cem")) && !Joined.Contains(TEXT("without a name")));
			for (const TSharedPtr<FPlayer>& Player : S.Players)
			{
				for (const FEFLobbyMember& Member : Player->Lobbies->GetCurrentLobby().Members)
				{
					Test.TestFalse(TEXT("everybody sees every name"), Member.DisplayName.IsEmpty());
				}
			}
			S.Ben().Events();
			S.Cem().Events();
			S.Ben().Lobbies->KickMember(S.Cem().UserId(), S.OnResult(TEXT("not the owner")));
			S.Ada().Lobbies->KickMember(S.Ada().UserId(), S.OnResult(TEXT("herself")));
			S.Ada().Lobbies->KickMember(TEXT("nobody"), S.OnResult(TEXT("nobody")));
			// At once: the second kick must keep the first one on the list.
			S.Ada().Lobbies->KickMember(S.Ben().UserId(), S.OnResult(TEXT("kick ben")));
			S.Ada().Lobbies->KickMember(S.Cem().UserId(), S.OnResult(TEXT("kick cem")));
		});
		FSession::Then(Session, TEXT("coming back"), [&Test](FSession& S)
		{
			Test.TestTrue(TEXT("only the owner kicks"), S[TEXT("not the owner")].FailedWith(EFPlatformResultCodes::NotLobbyOwner));
			Test.TestTrue(TEXT("and not herself"), S[TEXT("herself")].FailedWith(EFResultCodes::InvalidArgument));
			Test.TestTrue(TEXT("nor somebody who is not there"), S[TEXT("nobody")].FailedWith(EFPlatformResultCodes::NotFound));
			Test.TestTrue(TEXT("a kick answers when the member is gone"), S[TEXT("kick ben")].Succeeded() && S[TEXT("kick cem")].Succeeded() && S.Ada().Lobbies->GetCurrentLobby().Members.Num() == 1);
			Test.TestEqual(TEXT("Ben knows why he is out"), S.Ben().Events().Right(10), TEXT("out Kicked"));
			Test.TestTrue(TEXT("Cem as well"), !S.Cem().Lobbies->IsInLobby() && S.Cem().Events().EndsWith(TEXT("out Kicked")));
			const FString AdaHeard = S.Ada().Events();
			Test.TestTrue(TEXT("Ada heard: ") + AdaHeard, AdaHeard.Contains(TEXT("-Ben Kicked")) && AdaHeard.Contains(TEXT("-Cem Kicked")));

			S.Ben().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("search")));
			S.Ben().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("back")));
		});
		FSession::Then(Session, TEXT("a second chance"), [&Test](FSession& S)
		{
			Test.TestEqual(TEXT("the lobby is hidden from a kicked player"), S[TEXT("search")].Lobbies.Num(), 0);
			Test.TestTrue(TEXT("and closed to him"), S[TEXT("back")].FailedWith(EFPlatformResultCodes::LobbyKicked));
			S.Ada().Lobbies->InviteUser(S.Ben().UserId(), S.OnResult(TEXT("invite")));
		});
		FSession::Then(Session, TEXT("coming back with an invite"), [&Test](FSession& S)
		{
			Test.TestTrue(TEXT("the owner can invite him again"), S[TEXT("invite")].Succeeded());
			Test.TestEqual(TEXT("he hears of it"), S.Ben().Events(), TEXT("invite from Ada"));
			S.Ben().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("invited")));
			S.Cem().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("not invited")));
		});
		FSession::Then(Session, TEXT("promoting"), [&Test](FSession& S)
		{
			Test.TestTrue(TEXT("the invite lets Ben in"), S[TEXT("invited")].Succeeded());
			Test.TestTrue(TEXT("but not Cem"), S[TEXT("not invited")].FailedWith(EFPlatformResultCodes::LobbyKicked));
			S.Ada().Events();
			S.Ben().Events();
			S.Ada().Lobbies->PromoteMember(S.Ben().UserId(), S.OnResult(TEXT("promote")));
		});
		ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([&Test, Session]
		{
			FSession& S = *Session;
			Test.TestTrue(TEXT("promoting answers when it is done"), S[TEXT("promote")].Succeeded());
			Test.TestTrue(TEXT("Ben is the owner now"), S.Ben().Lobbies->IsLobbyOwner() && !S.Ada().Lobbies->IsLobbyOwner());
			Test.TestTrue(TEXT("both heard"), S.Ada().Events().Contains(TEXT("owner Ben")) && S.Ben().Events().Contains(TEXT("owner Ben")));
		}));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyKickTest, "ExtendedFoundation.Platform.Lobbies.KickAndPromote",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyKickTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Session = EFLobbyTestPrivate::Begin(*this, 3);
	if (Session.IsValid())
	{
		EFLobbyTestPrivate::AddKickTest(*this, Session.ToSharedRef(), /*bBareStore*/ false);
	}
	return Session.IsValid();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyKickByListTest, "ExtendedFoundation.Platform.Lobbies.KickAndPromoteWithoutStoreHelp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyKickByListTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Session = EFLobbyTestPrivate::Begin(*this, 3);
	if (Session.IsValid())
	{
		EFLobbyTestPrivate::AddKickTest(*this, Session.ToSharedRef(), /*bBareStore*/ true);
	}
	return Session.IsValid();
}

// Lobbies that end with their owner

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyCloseTest, "ExtendedFoundation.Platform.Lobbies.ClosesWithOwner",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyCloseTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 3);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	for (const bool bBareStore : { false, true })
	{
		FSession::Then(Session, TEXT("creating"), [bBareStore](FSession& S)
		{
			UEFLocalPlatformProvider::SetBareLobbyStoreForTests(bBareStore);
			FEFLobbySettings Settings = EFLobbyTestPrivate::MakeSettings();
			Settings.bCloseWhenOwnerLeaves = true;
			S.Ada().Lobbies->CreateLobby(Settings, S.OnLobby(TEXT("create")));
		});
		FSession::Then(Session, TEXT("joining"), [this](FSession& S)
		{
			TestTrue(TEXT("the lobby says that it ends with its owner"), S[TEXT("create")].Lobby.bClosesWithOwner);
			S.Ben().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("ben")));
			S.Cem().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("cem")));
		});
		FSession::Then(Session, TEXT("the owner leaving"), [this](FSession& S)
		{
			TestTrue(TEXT("both joined"), S[TEXT("ben")].Succeeded() && S[TEXT("cem")].Succeeded());
			S.Ben().Events();
			S.Cem().Events();
			S.Ada().Lobbies->PromoteMember(S.Ben().UserId(), S.OnResult(TEXT("promote")));
			S.Ada().Lobbies->LeaveLobby(S.OnResult(TEXT("leave")));
		});
		FSession::Then(Session, TEXT("nothing left"), [this](FSession& S)
		{
			TestTrue(TEXT("it cannot get another owner"), S[TEXT("promote")].FailedWith(EFResultCodes::InvalidArgument));
			TestEqual(TEXT("the lobby closes for Ben"), S.Ben().Events(), TEXT("out Closed"));
			TestEqual(TEXT("and for Cem"), S.Cem().Events(), TEXT("out Closed"));
			TestFalse(TEXT("nobody is in a lobby"), S.Ada().Lobbies->IsInLobby() || S.Ben().Lobbies->IsInLobby() || S.Cem().Lobbies->IsInLobby());
			S.Ada().Lobbies->QueryLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("gone")));
		});
		ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
		{
			TestTrue(TEXT("the store has no such lobby any more"), (*Session)[TEXT("gone")].FailedWith(EFPlatformResultCodes::NotFound));
		}));
	}
	return true;
}

// From the lobby to the server

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyServerTest, "ExtendedFoundation.Platform.Lobbies.AnnounceServer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyServerTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 3);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	FSession::Then(Session, TEXT("creating"), [this](FSession& S)
	{
		TestTrue(TEXT("without a lobby there is nowhere to go"), S.Ada().Lobbies->TravelToServer().HasCode(EFPlatformResultCodes::NotInLobby));
		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(), S.OnLobby(TEXT("create")));
	});
	FSession::Then(Session, TEXT("joining"), [](FSession& S)
	{
		S.Ben().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("ben")));
	});
	FSession::Then(Session, TEXT("announcing"), [this](FSession& S)
	{
		TestTrue(TEXT("without a server neither"), S.Ben().Lobbies->TravelToServer().HasCode(EFPlatformResultCodes::NotFound));
		S.Ada().Events();
		S.Ben().Events();
		S.Ada().Lobbies->AnnounceServer(FString(), S.OnResult(TEXT("not listening")));
		S.Ada().Lobbies->AnnounceServer(TEXT("/Game/Maps/Harbor"), S.OnResult(TEXT("a map")));
		S.Ada().Lobbies->AnnounceServer(TEXT("203.0.113.5:7777"), S.OnResult(TEXT("announce")));
	});
	FSession::Then(Session, TEXT("announcing the same server again"), [this](FSession& S)
	{
		TestTrue(TEXT("a game that is no server cannot be announced"), S[TEXT("not listening")].FailedWith(EFResultCodes::NotAvailable));
		TestTrue(TEXT("nor can a map"), S[TEXT("a map")].FailedWith(EFResultCodes::InvalidArgument));
		TestTrue(TEXT("a server's address can"), S[TEXT("announce")].Succeeded());
		TestEqual(TEXT("Ben hears where to go"), S.Ben().Events(), TEXT("updated, server 203.0.113.5:7777"));
		TestEqual(TEXT("and so does Ada, who plays there too"), S.Ada().Events(), TEXT("updated, server 203.0.113.5:7777"));
		TestTrue(TEXT("the lobby says it has a server"), S.Ben().Lobbies->GetCurrentLobby().bHasServer && S.Ben().Lobbies->GetServerAddress() == TEXT("203.0.113.5:7777"));
		S.Ada().Lobbies->ClearServer();
		S.Ada().Lobbies->AnnounceServer(TEXT("203.0.113.5:7777"), S.OnResult(TEXT("rematch")));
		S.Cem().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("late")));
	});
	FSession::Then(Session, TEXT("taking it back"), [this](FSession& S)
	{
		TestTrue(TEXT("the same server announced again is news"), S.Ben().Events().Contains(TEXT("server 203.0.113.5:7777")));
		TestTrue(TEXT("a player who comes late hears of the running match"), S.Cem().Lobbies->GetCurrentLobby().bHasServer && S.Cem().Events().EndsWith(TEXT("server 203.0.113.5:7777")));
		S.Ada().Lobbies->ClearServer(S.OnResult(TEXT("clear")));
	});
	FSession::Then(Session, TEXT("a new owner"), [this](FSession& S)
	{
		TestTrue(TEXT("the server can be taken back"), S[TEXT("clear")].Succeeded() && !S.Ben().Lobbies->GetCurrentLobby().bHasServer && S.Ben().Lobbies->GetServerAddress().IsEmpty());
		TestFalse(TEXT("which is no reason to travel"), S.Ben().Events().Contains(TEXT("server")));
		S.Ada().Lobbies->ClearServer(S.OnResult(TEXT("clear again")));
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
	{
		TestTrue(TEXT("taking nothing back succeeds"), (*Session)[TEXT("clear again")].Succeeded());
	}));
	return true;
}

// Invites

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyInviteTest, "ExtendedFoundation.Platform.Lobbies.Invites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyInviteTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 3);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	const auto Events = MakeShared<FString>();
	auto* Bus = Session->Ben().Game->GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Ben's bus"), Bus)) return false;
	const auto Receipts = MakeShared<int32>(0);
	Bus->RegisterListener<FEFLobbyInviteMessage>(EFPlatformMessages::LobbyInviteReceived,
		[Receipts](FGameplayTag, const FEFLobbyInviteMessage&) { ++*Receipts; });
	Bus->RegisterListener<FEFLobbyInviteMessage>(EFPlatformMessages::LobbyInviteAccepted,
		[Events](FGameplayTag, const FEFLobbyInviteMessage&) { *Events += TEXT("accepted "); });
	Bus->RegisterListener<FEFLobbyEnteredMessage>(EFPlatformMessages::LobbyEntered,
		[Events](FGameplayTag, const FEFLobbyEnteredMessage&) { *Events += TEXT("entered"); });

	FSession::Then(Session, TEXT("accepting an expired invitation"), [](FSession& S)
	{
		S.Ben().Local->NotifyLobbyInviteAccepted(TEXT("gone"), S.Ada().UserId(), TEXT("Ada"));
		S.Ben().Lobbies->JoinAcceptedInvite(S.OnLobby(TEXT("expired")));
	});
	FSession::Then(Session, TEXT("failed entry"), [this, Events](FSession& S)
	{
		TestFalse(TEXT("Expired lobby cannot be joined"), S[TEXT("expired")].Succeeded());
		TestEqual(TEXT("Accepted, with no entry"), *Events, TEXT("accepted "));
		Events->Reset();
		S.Ben().Events();
	});

	FSession::Then(Session, TEXT("creating"), [](FSession& S)
	{
		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(EEFLobbyVisibility::Private), S.OnLobby(TEXT("create")));
	});
	FSession::Then(Session, TEXT("inviting"), [](FSession& S)
	{
		S.Ada().Lobbies->InviteUser(S.Ben().UserId(), S.OnResult(TEXT("invite")));
		S.Ada().Lobbies->InviteUser(TEXT("nobody"), S.OnResult(TEXT("invite nobody")));
		S.Ada().Lobbies->InviteUser(S.Ada().UserId(), S.OnResult(TEXT("invite herself")));
		S.Ben().Lobbies->InviteUser(S.Cem().UserId(), S.OnResult(TEXT("invite without a lobby")));
		S.Ben().Lobbies->JoinAcceptedInvite(S.OnLobby(TEXT("no invite")));
	});
	FSession::Then(Session, TEXT("accepting in the store"), [this, Events, Receipts](FSession& S)
	{
		TestEqual(TEXT("One receipt before acceptance"), *Receipts, 1);
		TestTrue(TEXT("inviting succeeds"), S[TEXT("invite")].Succeeded());
		TestTrue(TEXT("a player who is not there cannot be invited"), S[TEXT("invite nobody")].FailedWith(EFPlatformResultCodes::NotFound));
		TestTrue(TEXT("nor one who is in"), S[TEXT("invite herself")].FailedWith(EFResultCodes::InvalidArgument));
		TestTrue(TEXT("inviting needs a lobby"), S[TEXT("invite without a lobby")].FailedWith(EFPlatformResultCodes::NotInLobby));
		TestTrue(TEXT("nothing was accepted yet"), S[TEXT("no invite")].FailedWith(EFPlatformResultCodes::NotFound));
		TestEqual(TEXT("Ben hears of the invite"), S.Ben().Events(), TEXT("invite from Ada"));

		TestTrue(TEXT("Receipt alone does not signal acceptance"), Events->IsEmpty());
		S.Ben().Local->NotifyLobbyInviteAccepted(S[TEXT("create")].Lobby.Id.Id, S.Ada().UserId(), TEXT("Ada"));
		TestEqual(TEXT("One acceptance before joining"), *Events, TEXT("accepted "));
		TestEqual(TEXT("and that he accepted it"), S.Ben().Events(), TEXT("accepted"));
		TestTrue(TEXT("the invite waits for the game"), S.Ben().Lobbies->GetAcceptedInvite().LobbyId == S[TEXT("create")].Lobby.Id && !S.Ben().Lobbies->IsEntering());
		S.Ben().Lobbies->JoinAcceptedInvite(S.OnLobby(TEXT("join")));
	});
	FSession::Then(Session, TEXT("a game that joins by itself"), [this, Events](FSession& S)
	{
		S.Ben().Local->NotifyLobbyInviteAccepted(S[TEXT("create")].Lobby.Id.Id, S.Ada().UserId(), TEXT("Ada"));
		TestEqual(TEXT("Entry and an ignored invite to the current lobby"), *Events, TEXT("accepted entered"));
		TestTrue(TEXT("the invite opens the private lobby"), S[TEXT("join")].Succeeded());
		TestFalse(TEXT("and is used up"), S.Ben().Lobbies->GetAcceptedInvite().IsValid());

		GetMutableDefault<UEFPlatformSettings>()->bJoinAcceptedInvites = true;
		S.Ada().Lobbies->ShowInviteUI(S.OnResult(TEXT("invite all")));
	});
	FSession::Then(Session, TEXT("Cem accepting while he creates a lobby of his own"), [this](FSession& S)
	{
		TestEqual(TEXT("the Local provider's window invites the others"), S.Cem().Events(), TEXT("invite from Ada"));
		S.Cem().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(), S.OnLobby(TEXT("cem")));
		S.Cem().Local->NotifyLobbyInviteAccepted(S[TEXT("create")].Lobby.Id.Id, S.Ada().UserId(), TEXT("Ada"));
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
	{
		FSession& S = *Session;
		TestTrue(TEXT("his own lobby came first"), S[TEXT("cem")].Succeeded());
		TestEqual(TEXT("then the invite"), S.Cem().Events(), TEXT("accepted, entered, out Left, entered"));
		TestTrue(TEXT("he is with the others"), S.Cem().Lobbies->GetCurrentLobby().Id == S[TEXT("create")].Lobby.Id && S.Ada().Lobbies->GetCurrentLobby().Members.Num() == 3);
	}));
	return true;
}

// Calls that get in each other's way

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyCallsTest, "ExtendedFoundation.Platform.Lobbies.OverlappingCalls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyCallsTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 2);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	FSession::Then(Session, TEXT("two at once"), [this](FSession& S)
	{
		S.Ada().Lobbies->SetLobbyAttributes(EFLobbyTestPrivate::One(TEXT("map"), TEXT("Harbor")), S.OnResult(TEXT("no lobby")));
		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(EEFLobbyVisibility::Public, 0), S.OnLobby(TEXT("no room")));
		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(EEFLobbyVisibility::Public, 100000), S.OnLobby(TEXT("too much room")));
		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(), S.OnLobby(TEXT("second")));
		S.Ada().Lobbies->JoinLobby(FEFLobbyId(), S.OnLobby(TEXT("no id")));
		S.Ada().Lobbies->QueryLobby(FEFLobbyId(TEXT("Elsewhere"), TEXT("1")), S.OnLobby(TEXT("no such store")));
		FEFLobbySearch Words;
		Words.Filters.Add(FEFLobbyFilter(TEXT("level"), TEXT("high"), EEFLobbyFilterOp::Greater));
		S.Ada().Lobbies->FindLobbies(Words, S.OnLobbies(TEXT("words")));
		TestTrue(TEXT("even a refusal waits until the call returned"), S[TEXT("no lobby")].Times == 0 && S[TEXT("no room")].Times == 0 && S[TEXT("no id")].Times == 0);
	});
	FSession::Then(Session, TEXT("leaving while creating"), [this](FSession& S)
	{
		TestTrue(TEXT("changing nothing fails"), S[TEXT("no lobby")].FailedWith(EFPlatformResultCodes::NotInLobby));
		TestTrue(TEXT("a lobby for nobody is refused"), S[TEXT("no room")].FailedWith(EFResultCodes::InvalidArgument));
		TestTrue(TEXT("and one larger than the store's"), S[TEXT("too much room")].FailedWith(EFResultCodes::InvalidArgument));
		TestTrue(TEXT("one create at a time"), S[TEXT("second")].FailedWith(EFPlatformResultCodes::Busy) && S[TEXT("second")].Result->bRetryable);
		TestTrue(TEXT("an empty id is refused"), S[TEXT("no id")].FailedWith(EFResultCodes::InvalidArgument));
		TestTrue(TEXT("a store the game does not have is not available"), S[TEXT("no such store")].FailedWith(EFResultCodes::NotAvailable));
		TestTrue(TEXT("words do not compare as numbers"), S[TEXT("words")].FailedWith(EFResultCodes::InvalidArgument));

		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(), S.OnLobby(TEXT("cancelled")));
		S.Ada().Lobbies->LeaveLobby(S.OnResult(TEXT("leave")));
		// Nothing is live any more, so this one may start right away.
		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(), S.OnLobby(TEXT("again")));
	});
	FSession::Then(Session, TEXT("the second lobby"), [this](FSession& S)
	{
		TestTrue(TEXT("leaving cancels the create"), S[TEXT("cancelled")].FailedWith(EFResultCodes::Cancelled) && S[TEXT("leave")].Succeeded());
		TestTrue(TEXT("the next one runs"), S[TEXT("again")].Succeeded() && S.Ada().Lobbies->IsInLobby());
		TestEqual(TEXT("only the second lobby was ever entered"), S.Ada().Events(), TEXT("entered"));
	});

	// Model a store with one named session. After preflight the store leaves the original lobby,
	// then the target disappears. Bypass only preflight so the real callbacks and refreshes run.
	FSession::Then(Session, TEXT("joining before switching"), [](FSession& S)
	{
		S.Ben().Lobbies->JoinLobby(S.Ada().Lobbies->GetCurrentLobby().Id, S.OnLobby(TEXT("before switch")));
	});
	const auto LoseTarget = [](FSession& S, const TCHAR* Name)
	{
		UEFLobbySubsystem* Lobbies = S.Ben().Lobbies;
		UEFLocalPlatformProvider* Local = S.Ben().Local;
		const int64 EntryId = Lobbies->BeginEntry(S.OnLobby(Name));
		Lobbies->EnqueueStep([Lobbies, Local, EntryId]
		{
			Local->LeaveLobby(Lobbies->GetCurrentLobby().Id.Id, [](const FEFResult&) {});
			Lobbies->RunNativeJoin(EntryId, Local, TEXT("vanished-target"));
		});
	};
	FSession::Then(Session, TEXT("the last slot disappeared"), [this, LoseTarget](FSession& S)
	{
		TestTrue(TEXT("the first membership is active"), S[TEXT("before switch")].Succeeded());
		S.Ben().Events();
		LoseTarget(S, TEXT("switch"));
	});
	FSession::Then(Session, TEXT("the previous lobby is still open"), [this](FSession& S)
	{
		TestTrue(TEXT("the target error survives recovery"), S[TEXT("switch")].FailedWith(EFPlatformResultCodes::NotFound)
			&& !S[TEXT("switch")].Lobby.IsValid());
		TestTrue(TEXT("the game and the store agree on the restored membership"),
			S.Ben().Lobbies->GetCurrentLobby().Id == S.Ada().Lobbies->GetCurrentLobby().Id
			&& S.Ada().Lobbies->GetCurrentLobby().Members.Num() == 2);
		TestEqual(TEXT("the UI sees the loss and the return"), S.Ben().Events(), TEXT("out Left, entered"));
		S.Ben().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(), S.OnLobby(TEXT("alone")));
	});
	FSession::Then(Session, TEXT("the last member leaves"), [this, LoseTarget](FSession& S)
	{
		TestTrue(TEXT("the player owns an otherwise empty lobby"), S[TEXT("alone")].Succeeded());
		LoseTarget(S, TEXT("both gone"));
	});
	FSession::Then(Session, TEXT("a return cannot recursively switch again"), [this](FSession& S)
	{
		TestTrue(TEXT("a failed return answers the original request once and releases the step"),
			S[TEXT("both gone")].FailedWith(EFPlatformResultCodes::NotFound)
			&& S[TEXT("both gone")].Result->Message.Contains(TEXT("Could not return"))
			&& !S.Ben().Lobbies->IsInLobby() && !S.Ben().Lobbies->IsEntering());
	});

	// A join takes a few frames: it looks at the lobby, then joins. Cancel it after each of them.
	for (int32 Frames = 0; Frames < 7; ++Frames)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([Session]
		{
			Session->Ben().Events();
			Session->Ben().Lobbies->JoinLobby(Session->Ada().Lobbies->GetCurrentLobby().Id, Session->OnLobby(TEXT("join")));
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("some frames"), [Frames, Passed = 0]() mutable { return Passed++ >= Frames; }));
		FSession::Then(Session, TEXT("the cancelled join"), [](FSession& S)
		{
			S.Ben().Lobbies->CancelPendingEntry();
		});
		FSession::Then(Session, TEXT("leaving again"), [this, Frames](FSession& S)
		{
			const bool bJoined = S[TEXT("join")].Succeeded();
			const FString When = FString::Printf(TEXT(" (cancelled after %d frames)"), Frames);
			TestTrue(TEXT("a join either succeeds or was cancelled") + When, bJoined || S[TEXT("join")].FailedWith(EFResultCodes::Cancelled));
			TestTrue(TEXT("the user is in the lobby only when it succeeded") + When, S.Ben().Lobbies->IsInLobby() == bJoined);
			TestEqual(TEXT("the store agrees") + When, S.Ada().Lobbies->GetCurrentLobby().Members.Num(), bJoined ? 2 : 1);
			TestEqual(TEXT("so do the events") + When, S.Ben().Events(), bJoined ? TEXT("entered") : TEXT(""));
			TestTrue(TEXT("a join cancelled at once does not happen") + When, Frames > 0 || !bJoined);
			TestTrue(TEXT("a join left alone does") + When, Frames < 6 || bJoined);
			S.Ben().Lobbies->LeaveLobby(S.OnResult(TEXT("leave")));
		});
	}
	FSession::Then(Session, TEXT("leaving from inside an event"), [](FSession& S)
	{
		S.Ben().Events();
		UEFLobbySubsystem* Lobbies = S.Ben().Lobbies;
		S.Ben().Listener->OnLine = [Lobbies](const FString& Line)
		{
			if (Line == TEXT("entered"))
			{
				Lobbies->LeaveLobby();
			}
		};
		S.Ben().Lobbies->JoinLobby(S.Ada().Lobbies->GetCurrentLobby().Id, S.OnLobby(TEXT("brief")));
	});
	FSession::Then(Session, TEXT("a game that ends in the middle"), [this](FSession& S)
	{
		TestTrue(TEXT("the join succeeded"), S[TEXT("brief")].Succeeded() && S[TEXT("brief")].Lobby.IsValid());
		TestEqual(TEXT("and the listener's leave came right after"), S.Ben().Events(), TEXT("entered, out Left"));
		S.Ben().Listener->OnLine = nullptr;

		S.Ada().Events();
		S.Ben().Lobbies->JoinLobby(S.Ada().Lobbies->GetCurrentLobby().Id, S.OnLobby(TEXT("never")));
		S.Ben().Lobbies->FindLobbies(FEFLobbySearch(), S.OnLobbies(TEXT("never found")));
		S.Ben().Lobbies->LeaveLobby(S.OnResult(TEXT("never left")));
		S.Ben().Game.Reset();
		TestTrue(TEXT("a game that ends answers its calls first"), S[TEXT("never found")].FailedWith(EFResultCodes::Cancelled) && S[TEXT("never left")].FailedWith(EFResultCodes::Cancelled));
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
	{
		FSession& S = *Session;
		TestTrue(TEXT("every call answered once"), S[TEXT("never")].FailedWith(EFResultCodes::Cancelled));
		TestEqual(TEXT("Ben never reached the lobby"), S.Ada().Events(), TEXT(""));
	}));
	return true;
}

// A game that goes away without leaving

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyShutdownTest, "ExtendedFoundation.Platform.Lobbies.GameEndsInLobby",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyShutdownTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 2);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	FSession::Then(Session, TEXT("creating"), [](FSession& S)
	{
		S.Ada().Lobbies->CreateLobby(EFLobbyTestPrivate::MakeSettings(), S.OnLobby(TEXT("create")));
	});
	FSession::Then(Session, TEXT("joining"), [](FSession& S)
	{
		S.Ben().Lobbies->JoinLobby(S[TEXT("create")].Lobby.Id, S.OnLobby(TEXT("join")));
	});
	FSession::Then(Session, TEXT("Ada's game ending"), [this](FSession& S)
	{
		TestTrue(TEXT("Ben is in"), S[TEXT("join")].Succeeded());
		S.Ben().Events();
		S.Ada().Game.Reset();
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
	{
		FSession& S = *Session;
		TestEqual(TEXT("a game that ends leaves its lobby"), S.Ben().Events(), TEXT("-Ada Left, owner Ben"));
		TestTrue(TEXT("Ben goes on alone"), S.Ben().Lobbies->IsLobbyOwner() && S.Ben().Lobbies->GetCurrentLobby().Members.Num() == 1);
	}));

	// A game that ends after each frame of a join.
	for (int32 Frames = 0; Frames < 6; ++Frames)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([Session]
		{
			Session->Players.Add(MakeShared<EFLobbyTestPrivate::FPlayer>());
			Session->Players.Last()->Lobbies->JoinLobby(Session->Ben().Lobbies->GetCurrentLobby().Id, Session->OnLobby(TEXT("short visit")));
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("some frames"), [Frames, Passed = 0]() mutable { return Passed++ >= Frames; }));
		FSession::Then(Session, TEXT("the visitor's game ending"), [](FSession& S)
		{
			S.Players.Pop();
		});
		ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session, Frames]
		{
			const FString When = FString::Printf(TEXT(" (after %d frames)"), Frames);
			TestEqual(TEXT("the call answered once") + When, (*Session)[TEXT("short visit")].Times, 1);
			TestEqual(TEXT("nobody is left behind") + When, Session->Ben().Lobbies->GetCurrentLobby().Members.Num(), 1);
		}));
	}
	return true;
}

// Blueprint nodes

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFLobbyNodesTest, "ExtendedFoundation.Platform.Lobbies.Nodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFLobbyNodesTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<FSession> Started = EFLobbyTestPrivate::Begin(*this, 1);
	if (!Started.IsValid())
	{
		return false;
	}
	const TSharedRef<FSession> Session = Started.ToSharedRef();

	const auto Start = [](FSession& S, UEFAsyncLobby* Node)
	{
		Node->OnSuccess.AddDynamic(S.Ada().Listener.Get(), &UEFLobbyTestListener::HandleNodeLobby);
		Node->OnFailure.AddDynamic(S.Ada().Listener.Get(), &UEFLobbyTestListener::HandleNodeFailure);
		Node->Activate();
	};
	FSession::Then(Session, TEXT("the create node"), [Start](FSession& S)
	{
		Start(S, UEFAsyncLobby::CreateLobby(S.Ada().Game->Get(), EFLobbyTestPrivate::MakeSettings()));
	});
	FSession::Then(Session, TEXT("a cancelled node"), [this, Start](FSession& S)
	{
		TestEqual(TEXT("the create node ends after the event"), S.Ada().Events(), TEXT("entered, node success"));
		UEFAsyncLobby* Node = UEFAsyncLobby::CreateLobby(S.Ada().Game->Get(), EFLobbyTestPrivate::MakeSettings());
		Start(S, Node);
		TestTrue(TEXT("the node waits"), Node->IsActive() && S.Ada().Lobbies->IsEntering());
		Node->Cancel();
		TestFalse(TEXT("cancelling it stops the create"), S.Ada().Lobbies->IsEntering());
	});
	FSession::Then(Session, TEXT("the leave node"), [this](FSession& S)
	{
		TestEqual(TEXT("a cancelled node fails with Cancelled, and nothing else happens"), S.Ada().Events(), TEXT("node Cancelled"));
		TestTrue(TEXT("Ada kept her lobby"), S.Ada().Lobbies->IsInLobby());
		UEFAsyncLobbyWrite* Node = UEFAsyncLobbyWrite::LeaveLobby(S.Ada().Game->Get());
		Node->OnFailure.AddDynamic(S.Ada().Listener.Get(), &UEFLobbyTestListener::HandleNodeFailure);
		Node->Activate();
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Session]
	{
		TestEqual(TEXT("the leave node leaves"), Session->Ada().Events(), TEXT("out Left"));
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
