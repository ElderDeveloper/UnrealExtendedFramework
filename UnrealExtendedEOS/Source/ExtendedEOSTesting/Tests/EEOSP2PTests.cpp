// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "EEOSLobbyLifecycleTestObserver.h"
#include "Engine/Engine.h"
#include "Engine/PendingNetGame.h"
#include "Misc/ScopeExit.h"
#include "P2P/EEOSP2PSubsystem.h"
#include "Shared/EEOSSettings.h"

#if WITH_DEV_AUTOMATION_TESTS

struct FEEOSP2PTestAccess
{
	static void FindNetDrivers(UEEOSP2PSubsystem* P2P) { P2P->FindNetDrivers(); }
	static bool IsServiceChannel(const UEEOSP2PSubsystem* P2P, int32 Channel) { return P2P->IsServiceChannel(Channel); }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSP2PChannelsTest,
	"UnrealExtendedEOS.P2P.ChannelsOfTheMatchStayFree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEEOSP2PChannelsTest::RunTest(const FString&)
{
	using FAccess = FEEOSP2PTestAccess;
	UEEOSSettings* Settings = GetMutableDefault<UEEOSSettings>(); // In-memory only; never SaveConfig.
	const int32 PreviousChannels = Settings->P2PChannels;
	const TArray<FNetDriverDefinition> PreviousDrivers = GEngine->NetDriverDefinitions;
	UEEOSConnectingTestGameInstance* GI = NewObject<UEEOSConnectingTestGameInstance>();
	FWorldContext Context;
	GI->SetTestContext(&Context);
	ON_SCOPE_EXIT
	{
		GI->SetTestContext(nullptr);
		GEngine->NetDriverDefinitions = PreviousDrivers;
		Settings->P2PChannels = PreviousChannels;
	};

	UEEOSP2PSubsystem* P2P = NewObject<UEEOSP2PSubsystem>(GI);
	const uint8 DefaultPortChannel = static_cast<uint8>(FURL::UrlConfig.DefaultPort);
	const uint8 NameChannel = static_cast<uint8>(GetTypeHash(FString(TEXT("GameNetDriver"))));
	const int32 FreeChannel = NameChannel == 255 || DefaultPortChannel == 255 ? 254 : 255;

	FNetDriverDefinition Driver;
	Driver.DefName = TEXT("GameNetDriver");
	Driver.DriverClassName = TEXT("/Script/OnlineSubsystemUtils.IpNetDriver");
	GEngine->NetDriverDefinitions = { Driver };
	FAccess::FindNetDrivers(P2P);
	Settings->P2PChannels = 256;
	TestTrue(TEXT("without the EOS net driver every channel is the service's"),
		FAccess::IsServiceChannel(P2P, 0) && FAccess::IsServiceChannel(P2P, DefaultPortChannel) && FAccess::IsServiceChannel(P2P, NameChannel));

	GEngine->NetDriverDefinitions[0].DriverClassName = TEXT("/Script/SocketSubsystemEOS.NetDriverEOSBase");
	FAccess::FindNetDrivers(P2P);
	TestFalse(TEXT("older engines receive on the port of the match"), FAccess::IsServiceChannel(P2P, DefaultPortChannel));
	TestFalse(TEXT("newer engines receive on a channel that follows from the net driver's name"), FAccess::IsServiceChannel(P2P, NameChannel));
	TestTrue(TEXT("the others stay usable"), FAccess::IsServiceChannel(P2P, FreeChannel));

	Context.PendingNetGame = NewObject<UPendingNetGame>();
	Context.PendingNetGame->URL.Port = 30 * 256 + FreeChannel;
	TestFalse(TEXT("another port is another channel"), FAccess::IsServiceChannel(P2P, FreeChannel));

	Settings->P2PChannels = 4;
	TestFalse(TEXT("a channel past the setting is not read"), FAccess::IsServiceChannel(P2P, 4));
	TestFalse(TEXT("there are no negative channels"), FAccess::IsServiceChannel(P2P, -1));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
