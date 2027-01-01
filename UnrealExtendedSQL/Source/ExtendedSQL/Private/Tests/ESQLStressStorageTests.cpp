// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLStressDisk.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "ESQLFileLayer.h"
#include "IncludeSQLite.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressFileLayerTest, "UnrealExtendedSQL.Stress.Storage.FileLayer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressFileLayerTest::RunTest(const FString&)
{
	using namespace ESQL::StressDisk;
	// Call the file layer as SQLite does, with random sizes at offsets below and above 2 and 4 GB. Compare every read,
	// including reads past the end, with a model of the file.
	FTestFolder Folder(TEXT("Layer"));
	const FString Path = Folder.Root / TEXT("large.db");
	{
		// A sparse file keeps the test from writing gigabytes.
		HANDLE File = ::CreateFileW(*Path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		DWORD Returned = 0;
		constexpr DWORD SetSparse = 0x000900c4;
		const bool bSparse = File != INVALID_HANDLE_VALUE && ::DeviceIoControl(File, SetSparse, nullptr, 0, nullptr, 0, &Returned, nullptr);
		if (File != INVALID_HANDLE_VALUE) ::CloseHandle(File);
		if (!TestTrue(TEXT("Sparse file"), bSparse)) return false;
	}
	sqlite3_vfs* Layer = sqlite3_vfs_find(ESQL::FileLayer::Name());
	if (!TestNotNull(TEXT("File layer"), Layer)) return false;
	TArray<uint8> Memory;
	Memory.SetNumZeroed(Layer->szOsFile);
	auto* File = reinterpret_cast<sqlite3_file*>(Memory.GetData());
	int Flags = 0;
	if (!TestEqual(TEXT("Open"), Layer->xOpen(Layer, TCHAR_TO_UTF8(*Path), File, SQLITE_OPEN_READWRITE | SQLITE_OPEN_WAL, &Flags), SQLITE_OK))
		return false;
	ON_SCOPE_EXIT { File->pMethods->xClose(File); };

	constexpr int32 Page = 1024;
	const int64 Bases[] = {0, (1LL << 31) - 8 * Page, (1LL << 32) - 8 * Page, (3LL << 32) + 5};
	TMap<int64, TArray<uint8>> Pages;
	int64 Size = 0;
	const auto Byte = [&](int64 At) -> uint8
	{
		const auto* Found = Pages.Find(At / Page);
		return Found ? (*Found)[int32(At % Page)] : 0;
	};
	FRandomStream Random(Seed());
	TArray<uint8> Buffer;
	for (int32 Step = 0; Step < 4000 * Scale() && !HasAnyErrors(); ++Step)
	{
		const int64 At = Bases[Random.RandRange(0, 3)] + Random.RandRange(0, 16 * Page);
		const int32 Count = Random.RandRange(1, 3 * Page);
		const FString Where = FString::Printf(TEXT("Seed %d step %d, %d bytes at %lld of %lld."), Seed(), Step, Count, At, Size);
		const int32 Kind = Random.RandRange(0, 9);
		if (Kind < 4)
		{
			Buffer.SetNumUninitialized(Count);
			for (uint8& Value : Buffer) Value = uint8(Random.RandRange(1, 255));
			TestEqual(Where + TEXT(" Write"), File->pMethods->xWrite(File, Buffer.GetData(), Count, At), SQLITE_OK);
			for (int32 I = 0; I < Count; ++I)
			{
				auto& Target = Pages.FindOrAdd((At + I) / Page);
				if (Target.IsEmpty()) Target.SetNumZeroed(Page);
				Target[int32((At + I) % Page)] = Buffer[I];
			}
			Size = FMath::Max(Size, At + Count);
		}
		else if (Kind == 4)
		{
			TestEqual(Where + TEXT(" Truncate"), File->pMethods->xTruncate(File, At), SQLITE_OK);
			for (auto It = Pages.CreateIterator(); It; ++It)
			{
				if (It.Key() * Page >= At) It.RemoveCurrent();
				else if ((It.Key() + 1) * Page > At)
					for (int32 I = int32(At - It.Key() * Page); I < Page; ++I) It.Value()[I] = 0;
			}
			Size = At;
		}
		else
		{
			Buffer.Init(0xcd, Count);
			const int Expected = At + Count <= Size ? SQLITE_OK : SQLITE_IOERR_SHORT_READ;
			TestEqual(Where + TEXT(" Read"), File->pMethods->xRead(File, Buffer.GetData(), Count, At), Expected);
			bool bSame = true;
			for (int32 I = 0; I < Count; ++I) bSame &= Buffer[I] == Byte(At + I);
			TestTrue(Where + TEXT(" Bytes, and zeros behind the end"), bSame);
		}
		sqlite3_int64 Now = -1;
		TestTrue(Where + TEXT(" Size"), File->pMethods->xFileSize(File, &Now) == SQLITE_OK && Now == Size);
	}
	return true;
}

#endif
