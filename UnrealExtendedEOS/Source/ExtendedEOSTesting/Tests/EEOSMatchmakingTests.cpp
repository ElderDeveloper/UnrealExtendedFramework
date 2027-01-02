// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "Matchmaking/EEOSMatchChoice.h"
#include "OnlineSubsystemTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
class FEEOSTestMatchInfo final : public FOnlineSessionInfo
{
public:
	explicit FEEOSTestMatchInfo(const FString& Id) : SessionId(FUniqueNetIdString::Create(Id, FName(TEXT("EOS")))) {}
	virtual const uint8* GetBytes() const override { return SessionId->GetBytes(); }
	virtual int32 GetSize() const override { return SessionId->GetSize(); }
	virtual bool IsValid() const override { return SessionId->IsValid(); }
	virtual FString ToString() const override { return SessionId->ToString(); }
	virtual FString ToDebugString() const override { return SessionId->ToDebugString(); }
	virtual const FUniqueNetId& GetSessionId() const override { return *SessionId; }
private:
	FUniqueNetIdStringRef SessionId;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSMatchChoiceTest,
	"UnrealExtendedEOS.Matchmaking.OffersAMatchWithRoom",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEEOSMatchChoiceTest::RunTest(const FString&)
{
	// What the engine makes of an EOS session: its public places arrive in the private fields.
	const auto Match = [](const TCHAR* Id, int32 Places, int32 Free)
	{
		FOnlineSessionSearchResult Result;
		Result.Session.OwningUserId = FUniqueNetIdString::Create(TEXT("host"), FName(TEXT("EOS")));
		Result.Session.SessionInfo = MakeShared<FEEOSTestMatchInfo>(Id);
		Result.Session.SessionSettings.NumPrivateConnections = Places;
		Result.Session.NumOpenPrivateConnections = Free;
		return Result;
	};
	const EEOSSessionBackend Sessions = EEOSSessionBackend::Session;
	const TSet<FString> None;

	TArray<FOnlineSessionSearchResult> Results = { Match(TEXT("full"), 4, 0), Match(TEXT("open"), 8, 5), Match(TEXT("almost"), 4, 1), Match(TEXT("alike"), 4, 1) };
	TestEqual(TEXT("the one that lacks the fewest players, the earlier of two alike"), EEOSMatchChoice::Pick(Results, Sessions, None), 2);
	TestEqual(TEXT("not one the player turned down"), EEOSMatchChoice::Pick(Results, Sessions, { TEXT("almost") }), 3);
	TestEqual(TEXT("then the one with more room"), EEOSMatchChoice::Pick(Results, Sessions, { TEXT("almost"), TEXT("alike") }), 1);
	TestEqual(TEXT("never a full one"), EEOSMatchChoice::Pick(Results, Sessions, { TEXT("almost"), TEXT("alike"), TEXT("open") }), int32(INDEX_NONE));

	// More free places than places: nobody knows how full it is.
	Results = { Match(TEXT("unknown"), 4, 9), Match(TEXT("full"), 4, 0) };
	TestEqual(TEXT("an unknown one is better than none"), EEOSMatchChoice::Pick(Results, Sessions, None), 0);
	Results.Add(Match(TEXT("known"), 4, 3));
	TestEqual(TEXT("but a known one goes first"), EEOSMatchChoice::Pick(Results, Sessions, None), 2);
	Results = { FOnlineSessionSearchResult() };
	TestEqual(TEXT("a result without a session cannot be joined"), EEOSMatchChoice::Pick(Results, Sessions, None), int32(INDEX_NONE));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
