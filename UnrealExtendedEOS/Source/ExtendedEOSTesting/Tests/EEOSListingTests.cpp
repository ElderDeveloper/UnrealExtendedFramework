// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"
#include "EEOSListingTestObserver.h"
#include "Engine/GameInstance.h"
#include "Social/EEOSFriendsSubsystem.h"
#include "Storage/EEOSPlayerStorageSubsystem.h"
#include "Storage/EEOSTitleStorageSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

// An empty list must not stand for "could not ask": cloud saves and friend lists act on the difference.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEEOSFailedListingsTest,
	"UnrealExtendedEOS.Storage.FailedListingsSaySo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FEEOSFailedListingsTest::RunTest(const FString&)
{
	UGameInstance* Game = NewObject<UGameInstance>();
	UEEOSPlayerStorageSubsystem* Files = NewObject<UEEOSPlayerStorageSubsystem>(Game);
	UEEOSTitleStorageSubsystem* Title = NewObject<UEEOSTitleStorageSubsystem>(Game);
	UEEOSFriendsSubsystem* Friends = NewObject<UEEOSFriendsSubsystem>(Game);
	if (Files->IsEOSAvailable())
	{
		AddInfo(TEXT("EOS runs in this session; the test needs it absent and is skipped."));
		return true;
	}

	UEEOSListingTestObserver* Observer = NewObject<UEEOSListingTestObserver>();
	Files->OnPlayerFilesListed.AddDynamic(Observer, &UEEOSListingTestObserver::Listed);
	Title->OnTitleFilesListed.AddDynamic(Observer, &UEEOSListingTestObserver::Listed);
	Friends->OnFriendsListRead.AddDynamic(Observer, &UEEOSListingTestObserver::FriendsRead);

	TestFalse(TEXT("the player's files cannot be listed without EOS"), Files->QueryPlayerFiles());
	TestEqual(TEXT("that is a failure, not an empty cloud"), Observer->Failures, 1);
	TestFalse(TEXT("nor the title files"), Title->QueryTitleFiles());
	TestEqual(TEXT("that is a failure as well"), Observer->Failures, 2);
	TestFalse(TEXT("nor the friends"), Friends->ReadFriendsList());
	TestEqual(TEXT("not knowing the friends is not having none"), Observer->Failures, 3);
	TestEqual(TEXT("nothing is reported as listed"), Observer->Successes, 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
