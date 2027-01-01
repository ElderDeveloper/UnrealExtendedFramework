// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSlot.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_LINUX_VFS

#include "ESQLLinuxFiles.h"
#include "ESQLSession.h"
#include "ESQLStorageInternal.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLLinuxSlotTest, "UnrealExtendedSQL.Persistence.LinuxSlots",
	EAutomationTestFlags::ServerContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLLinuxSlotTest::RunTest(const FString&)
{
	using namespace ESQL::LinuxFiles;
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() /
		TEXT("Automation") / (TEXT("esql-") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower()));
	const FESQLSlot Slot{Root / TEXT("Vault")};
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Root, false, true); };
	FESQLWorldPlan Plan;
	Plan.ProfileId = TEXT("vault");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE chest(id INTEGER PRIMARY KEY,gold INTEGER NOT NULL) STRICT;");
	Release.WorldSeed = TEXT("INSERT INTO chest VALUES(1,37) ON CONFLICT(id) DO NOTHING;");
	FESQLGeneration First, Second, Third, Found;
	if (!TestTrue(TEXT("Create standalone generation"), Slot.Prepare(Plan, First).IsSuccess() && First.Number == 1)) return false;
	TArray<FString> Folders;
	if (!TestTrue(TEXT("Linux slot names preserve case"),
		FESQLSlot{Root / TEXT("vault")}.Latest(Found).Status == EESQLStatus::NotFound &&
		ESQL::Slots::ListDirectories(Root, Folders).IsSuccess() && Folders.Num() == 2 &&
		!Folders[0].Equals(Folders[1], ESearchCase::CaseSensitive))) return false;

	FESQLProfile Profile;
	Profile.Id = Plan.ProfileId;
	Profile.SnapshotPath = First.Path;
	Profile.bManagedWorld = true;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open generation"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	{
		ON_SCOPE_EXIT { Session->Close(); };
		const auto Save = [&](TOptional<FESQLActorSnapshot> Actors)
		{
			auto Reply = MakeShared<FESQLResult>(FESQLResult::Error(EESQLStatus::Failed, TEXT("No reply.")));
			Session->SaveSlot(Slot, MoveTemp(Actors), [Reply](FESQLResult Result, FESQLGeneration)
			{
				*Reply = MoveTemp(Result);
			});
			const double End = FPlatformTime::Seconds() + 20;
			while (Session->NumPending() && FPlatformTime::Seconds() < End)
			{
				Session->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			return *Reply;
		};
		const FESQLActorSnapshot Pair{Session->GetWorldId(), Session->GetRevision(), {7, 0, 5}};
		if (!TestTrue(TEXT("Publish and reopen a pair"), Save(Pair).IsSuccess() && Slot.Latest(Second).IsSuccess() &&
			Second.Number == 2 && Second.Actors && Second.Actors->Bytes == Pair.Bytes)) return false;
		if (!TestTrue(TEXT("Do not silently drop actor data"), Save({}).Status == EESQLStatus::Refused)) return false;
		if (!TestTrue(TEXT("Publish another pair"), Save(Pair).IsSuccess() && Slot.Latest(Third).IsSuccess() &&
			Third.Number == 3)) return false;
	}
	struct stat Info;
	if (!TestTrue(TEXT("Prune the oldest verified generation"), Slot.Prune(2).IsSuccess() &&
		!Stat(TCHAR_TO_UTF8(*First.Path), Info) && errno == ENOENT && Stat(TCHAR_TO_UTF8(*Second.Path), Info))) return false;
	const FString Proof = FPaths::ChangeExtension(Third.Path, TEXT("proof"));
	for (const FString& Name : {Slot.Directory / TEXT("esql.lock"), Third.Path, Proof})
	{
		FDescriptor Busy(Open(TCHAR_TO_UTF8(*Name), EOpen::Write));
		if (!TestTrue(TEXT("Held files must not cause fallback"), Busy.Get() >= 0 &&
			Slot.Latest(Found).Status == EESQLStatus::InUse && Found.Path.IsEmpty())) return false;
	}

	const FString Sidecar = Third.Path + TEXT("-wal");
	const FString DifferentCase = FPaths::ChangeExtension(Third.Path, TEXT("DB"));
	const TArray<uint8> Bytes{1, 2, 3};
	if (!TestTrue(TEXT("An unexpected WAL is preserved and blocks fallback"),
		ESQL::Slots::Flush(Sidecar, &Bytes) && Slot.Latest(Found).Status == EESQLStatus::InUse &&
		Stat(TCHAR_TO_UTF8(*Sidecar), Info) && Info.st_size == Bytes.Num() && Remove(TCHAR_TO_UTF8(*Sidecar)))) return false;
	if (!TestTrue(TEXT("Uppercase extension is unrelated"), ESQL::Slots::Flush(DifferentCase, &Bytes) &&
		Slot.Latest(Found).IsSuccess() && Found.Number == 3)) return false;
	const FString Actor = FPaths::ChangeExtension(Third.Path, TEXT("actor"));
	if (!TestTrue(TEXT("A broken actor checksum falls back to the previous complete pair"),
		Remove(TCHAR_TO_UTF8(*Actor)) && ESQL::Slots::Flush(Actor, &Bytes) && Slot.Latest(Found).IsSuccess() &&
		Found.Number == 2 && Found.Actors && Found.Actors->Bytes == Second.Actors->Bytes)) return false;

	const FString Marker = Slot.Directory / TEXT("esql.delete");
	const FString Stale = TEXT("g0000000000000000004_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FTCHARToUTF8 Name(*Stale);
	TArray<uint8> Intent;
	Intent.Append(reinterpret_cast<const uint8*>(Name.Get()), Name.Length());
	if (!TestTrue(TEXT("Stale deletion intent never authorizes deleting another slot"),
		ESQL::Slots::Flush(Marker, &Intent) && !Slot.Latest(Found).IsSuccess() &&
		Stat(TCHAR_TO_UTF8(*Second.Path), Info) && Stat(TCHAR_TO_UTF8(*Third.Path), Info) &&
		Remove(TCHAR_TO_UTF8(*Marker)))) return false;
	{
		FDescriptor Held(Open(TCHAR_TO_UTF8(*Proof), EOpen::Read));
		if (!TestTrue(TEXT("Partly deleted slot stays hidden"), Held.Get() >= 0 && !Slot.Delete().IsSuccess() &&
			Stat(TCHAR_TO_UTF8(*Marker), Info) && !Slot.Latest(Found).IsSuccess() && Found.Path.IsEmpty())) return false;
	}
	if (!TestTrue(TEXT("Next access completes deletion without a wildcard sweep"),
		Slot.Latest(Found).Status == EESQLStatus::NotFound && !Stat(TCHAR_TO_UTF8(*Marker), Info) && errno == ENOENT &&
		Stat(TCHAR_TO_UTF8(*DifferentCase), Info))) return false;
	return TestTrue(TEXT("Reuse creates a fresh identity"), Slot.Prepare(Plan, Found).IsSuccess() &&
		Found.Number == 1 && Found.Meta.WorldId != First.Meta.WorldId);
}

#endif
