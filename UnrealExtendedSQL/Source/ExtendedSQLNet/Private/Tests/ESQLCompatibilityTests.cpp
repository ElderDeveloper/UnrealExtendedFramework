// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCompatibility.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESQLChannel.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "EFFoundationVersion.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 17)
#include "Engine/World.h"
#include "Messages/EFMessageSubsystem.h"
#include "Testing/EFTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCatalogMismatchMessageTest, "UnrealExtendedSQL.Network.CatalogMismatchMessage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLCatalogMismatchMessageTest::RunTest(const FString&)
{
	EFTest::FScopedGameInstance Game, Other;
	auto* Bus = Game.GetSubsystem<UEFMessageSubsystem>();
	auto* OtherBus = Other.GetSubsystem<UEFMessageSubsystem>();
	auto* World = Game.GetWorld();
	if (!Bus || !OtherBus || !World) return false;
	World->SetGameInstance(Game.Get());
	const auto Tag = FGameplayTag::RequestGameplayTag(TEXT("Extended.SQL.CatalogMismatch"));
	TArray<FESQLCatalogMismatchMessage> Seen;
	auto Listener = Bus->RegisterListener<FESQLCatalogMismatchMessage>(Tag,
		[&](FGameplayTag, const FESQLCatalogMismatchMessage& Message) { Seen.Add(Message); });
	auto OtherListener = OtherBus->RegisterListener<FESQLCatalogMismatchMessage>(Tag,
		[&](FGameplayTag, const FESQLCatalogMismatchMessage&) { AddError(TEXT("Other game received join state")); });
	ON_SCOPE_EXIT { Listener.Unregister(); OtherListener.Unregister(); };

	auto* Channel = World->SpawnActor<AESQLChannel>();
	auto* Replacement = World->SpawnActor<AESQLChannel>();
	if (!Channel || !Replacement) return false;
	Channel->Local = MakeShared<FESQLGuest>();
	Channel->ClientWelcome_Implementation(TEXT("projection"), {}, 0);
	TestTrue(TEXT("Other join errors stay local"), Seen.IsEmpty());
	FESQLCatalogManifest Host;
	Host.Tables.Add(TEXT("host_table"), FString::ChrN(64, TEXT('a')));
	Channel->Join.Diagnostics.Tables.Add(TEXT("guest_table"), FString::ChrN(64, TEXT('b')));
	Channel->ClientCatalogDetails_Implementation(Host.Encode());
	Channel->ClientWelcome_Implementation(TEXT("catalog"), {}, 0);
	TestTrue(TEXT("Local report retains the name, public message has only counts"),
		Channel->Local->CatalogReport.MissingOnGuest.Contains(TEXT("host_table")) &&
		Seen.Num() == 1 && Seen[0].bCompared && Seen[0].Missing == 1 && Seen[0].Extra == 1 && Seen[0].Changed == 0);
	Channel->ClientWelcome_Implementation(TEXT("catalog"), {}, 0);
	TestEqual(TEXT("No duplicate for a repeated welcome"), Seen.Num(), 1);
	Replacement->Local = Channel->Local;
	Replacement->GuestBinding = 1;
	Replacement->ClientWelcome_Implementation(TEXT("catalog"), {}, 0);
	TestEqual(TEXT("Stale guest binding is silent"), Seen.Num(), 1);
	Replacement->GuestBinding = Channel->GuestBinding;
	Replacement->Local->CatalogReport = {};
	Replacement->ClientWelcome_Implementation(TEXT("catalog"), {}, 0);
	TestTrue(TEXT("New channel without a manifest reports no comparison"),
		Seen.Num() == 2 && !Seen.Last().bCompared && !Seen.Last().Missing && !Seen.Last().Extra && !Seen.Last().Changed);
	return true;
}
#endif

#if PLATFORM_WINDOWS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLCompatibilityTest, "UnrealExtendedSQL.Network.CatalogDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLCompatibilityTest::RunTest(const FString&)
{
	FESQLTableImage Image;
	Image.Table = TEXT("rules");
	Image.Columns = {TEXT("id"), TEXT("value")};
	Image.Keys = {TEXT("id")};
	Image.Rows = {{FESQLValue::Integer(2), FESQLValue::Null()}, {FESQLValue::Integer(1), FESQLValue::Text(TEXT("1"))}};
	FString Error;
	FESQLCatalogManifest Host, Guest;
	const auto Build = [&](FESQLCatalogManifest& Out)
	{
		return UESQLCompatibility::FingerprintImages(MakeArrayView(&Image, 1), Out, Error);
	};
	if (!TestTrue(TEXT("Build host"), Build(Host))) return false;
	Image.Rows.Swap(0, 1);
	TestTrue(TEXT("Independent of iteration order"), Build(Guest) && Guest.Encode() == Host.Encode());
	Image.Rows[0][1] = FESQLValue::Integer(1);
	TestTrue(TEXT("Storage type matters"), Build(Guest) && Guest.Encode() != Host.Encode());
	const FString Digest = Host.Tables.FindChecked(TEXT("rules"));
	Host.Tables.Add(TEXT("new_table"), Digest);
	Guest.Tables.Add(TEXT("old_table"), Digest);
	FESQLCatalogManifest Received;
	TestTrue(TEXT("Bounded manifest round trip"), FESQLCatalogManifest::Decode(Host.Encode(), Received));
	const auto Report = UESQLCompatibility::CompareSQLTables(Received, Guest);
	TestTrue(TEXT("Actionable comparison"), Report.bCompared && Report.Changed.Contains(TEXT("rules")) &&
		Report.ExtraOnGuest.Contains(TEXT("old_table")) && Report.MissingOnGuest.Contains(TEXT("new_table")));
	FESQLJoin A{TEXT("a"), TEXT("b"), TEXT("c"), TEXT("d")};
	FESQLJoin B = A;
	B.Diagnostics = Guest;
	TestTrue(TEXT("Manifest is diagnostic only"), A.LobbyTag() == B.LobbyTag() && A.Mismatch(B).IsEmpty());
	B.Catalog = TEXT("other");
	TestEqual(TEXT("Join still refuses catalog mismatch"), A.Mismatch(B), FString(TEXT("catalog")));
	TestFalse(TEXT("Reject duplicate names"), FESQLCatalogManifest::Decode(Host.Encode() + TEXT("rules=") + Digest + TEXT("|"), Received));
	TestFalse(TEXT("Reject malformed digest"), FESQLCatalogManifest::Decode(TEXT("1|rules=xyz|"), Received));
	for (int32 I = 0; I < 65; ++I) Host.Tables.Add(FString::Printf(TEXT("table_%d"), I), Digest);
	TestTrue(TEXT("Never truncate or send oversized manifests"), Host.Encode().IsEmpty());

	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Schema-") + FGuid::NewGuid().ToString());
	if (!IFileManager::Get().MakeDirectory(*Root, true)) return false;
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	const auto Catalog = [&](const FString& Schema, FESQLCatalogManifest& Out)
	{
		FESQLProfile Profile;
		Profile.Id = TEXT("definitions");
		Profile.InitialSchema = Schema;
		const FString Path = Root / (FGuid::NewGuid().ToString() + TEXT(".db"));
		TSharedPtr<FESQLSession> Session;
		const auto Opened = FESQLSession::Open(Profile, Session);
		if (!Opened.IsSuccess()) { AddError(Opened.Message); return false; }
		bool bCopied = false;
		Session->CopyTo(Path, [&](FESQLResult Value){ bCopied = Value.IsSuccess(); });
		Session->Close();
		if (!bCopied || !UESQLCompatibility::FingerprintSQLCatalog(Path, {TEXT("rules")}, Out, Error))
		{
			AddError(TEXT("Catalog fixture failed. ") + Error);
			return false;
		}
		return true;
	};
	const FString Base = TEXT("CREATE TABLE rules(id INTEGER PRIMARY KEY,value TEXT NOT NULL) STRICT;");
	const FString Data = TEXT("INSERT INTO rules VALUES(1,'one');");
	if (!Catalog(Base + Data, Host) || !Catalog(Base + Data +
		TEXT("CREATE INDEX by_name ON rules(value);CREATE TRIGGER check_value AFTER UPDATE ON rules BEGIN SELECT 1; END;"), Guest)) return false;
	TestTrue(TEXT("Extended manifest round trip"), FESQLCatalogManifest::Decode(Guest.Encode(), Received));
	auto Changes = UESQLCompatibility::CompareSQLTables(Host, Received);
	TestTrue(TEXT("Equal rows with different index and trigger"), Changes.bComparedSchema && Changes.Changed.Num() == 1 &&
		Changes.ChangedDefinitions.IsEmpty() && Changes.ChangedRows.IsEmpty() &&
		Changes.ChangedIndexes.Contains(TEXT("rules")) && Changes.ChangedTriggers.Contains(TEXT("rules")));
	if (!Catalog(Base.Replace(TEXT("NOT NULL"), TEXT("DEFAULT 'new'")) + Data, Guest)) return false;
	Changes = UESQLCompatibility::CompareSQLTables(Host, Guest);
	TestTrue(TEXT("Definition only"), Changes.ChangedDefinitions.Num() == 1 && Changes.ChangedRows.IsEmpty());
	if (!Catalog(Base + TEXT("INSERT INTO rules VALUES(1,'two');"), Guest)) return false;
	Changes = UESQLCompatibility::CompareSQLTables(Host, Guest);
	TestTrue(TEXT("Rows only"), Changes.ChangedRows.Num() == 1 && Changes.ChangedDefinitions.IsEmpty() &&
		Changes.ChangedIndexes.IsEmpty() && Changes.ChangedTriggers.IsEmpty());
	Host.Parts.Reset();
	Changes = UESQLCompatibility::CompareSQLTables(Host, Guest);
	TestTrue(TEXT("Legacy comparison uses layout and rows"), !Changes.bComparedSchema && Changes.Changed.Num() == 1);
	return true;
}
#endif

#endif
