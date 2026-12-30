// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPageDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Host/ESGPageSqlite.h"
#include "../Host/ESGProfileDocument.h"
#include "../Page/ESGPage.gen.h"
#include "../Script/ESGPageScript.h"
#include "../Script/ESGScript.h"
#include "ESQLWorkbench.h"
#include "ESQLWorkbenchTab.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"
#include "Widgets/Docking/SDockTab.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGWorkbenchProjectTest, "UnrealExtendedSQLGameplay.Editor.WorkbenchProject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESGWorkbenchProjectTest::RunTest(const FString&)
{
	using namespace ESG::Page;
	TestTrue(TEXT("Gameplay has its own tab spawner"), FGlobalTabmanager::Get()->HasTabSpawner(TEXT("ExtendedSQLGameplay")));
	FString Id, Prefix, Source;
	GConfig->GetString(TEXT("ExtendedSQLGameplay"), TEXT("WorkbenchProfile"), Id, GGameIni);
	Id.TrimStartAndEndInline();
	if (Id.IsEmpty()) return true;
	if (!GConfig->GetString(TEXT("ExtendedSQLGameplay"), TEXT("WorkbenchPrefix"), Prefix, GGameIni))
		Prefix = TEXT("gameplay_");
	Prefix.TrimStartAndEndInline();
	if (FPage::Get()) { AddError(TEXT("Close the Gameplay editor before running this test.")); return false; }
	FText Error;
	if (!ESQL::ResolveWorkbenchProfile(Id, Source, Error)) { AddError(Error.ToString()); return false; }

	// Exercise a real publish on a private source tree. The second editor has neither
	// the previous page's local drafts nor the first Workbench's working files.
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/ExtendedSQLGameplay") / FGuid::NewGuid().ToString());
	const FString Copy = Root / TEXT("Source");
	IFileManager& Files = IFileManager::Get();
	ON_SCOPE_EXIT { Files.DeleteDirectory(*Root, false, true); };
	if (!TestTrue(TEXT("Copy the configured project"), Files.MakeDirectory(*Copy, true)
		&& FPlatformFileManager::Get().GetPlatformFile().CopyDirectoryTree(*Copy, *Source, true))) return false;
	auto Outside = [&](const FString& Folder)
	{
		FOutside Result = FDriver::Quiet(Folder / TEXT("Page"));
		Result.Profile = WorkbenchDocument(Id, Prefix, FESQLWorkbench(Copy, Folder / TEXT("Workbench")), false);
		return Result;
	};
	const FString Key = FString(TEXT("probe")) + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	const FString FirstItem = Key + TEXT("_one"), SecondItem = Key + TEXT("_two");
	const FString LocalTitle = TEXT("Unsaved Gameplay title");
	auto ContainsItem = [](FPage& Page, const FString& ItemId, const FString& Title = FString())
	{
		bool bFound = false;
		Page.Guard([&]
		{
			const FVal Row = Do(F_rec, {Text(TEXT("item")), Text(ItemId)});
			bFound = Truthy(Row) && (Title.IsEmpty() || ToFString(Get(Row, FStr::Intern(TEXT("title")))) == Title);
		});
		return bFound;
	};
	{
		FDriver Driver(Outside(Root / TEXT("First")), FIntPoint(1600, 960));
		Driver.Settle(300);
		auto Words = [&](const TCHAR* Selector)
		{
			const FElement* E = Driver.Find(Selector);
			return E ? FDriver::Words(*E) : FString();
		};
		if (!Words(TEXT("#database")).Contains(Id))
		{
			AddError(TEXT("Cannot load the configured project. ") + Words(TEXT("#app")).Left(350) + TEXT(" ") + Driver.Message());
			return false;
		}
		if (!Driver.Click(TEXT("#open-items"))) { AddError(Driver.Problem); return false; }
		Driver.Settle(300);
		if (!Driver.Click(Driver.Find(TEXT("#newRow")) ? TEXT("#newRow") : TEXT("#firstItem"))) { AddError(Driver.Problem); return false; }
		Driver.Settle(300);
		Driver.Key(TEXT("ArrowDown"));
		Driver.Key(TEXT("Enter"));
		Driver.Settle(100);
		if (!Driver.Type(TEXT("#newName"), Key) || !Driver.Key(TEXT("Enter"))) { AddError(Driver.Problem); return false; }
		Driver.Settle(300);
		if (!TestTrue(TEXT("Created an item in Gameplay"), ContainsItem(Driver.Page(), Key))) return false;
		if (!TestTrue(TEXT("Submitting the name closes the new item popover"), Driver.All(TEXT(".pop")).IsEmpty())) return false;
		auto Save = [&]
		{
			if (!Driver.Key(TEXT("Ctrl+S"))) { AddError(Driver.Problem); return false; }
			if (!TestFalse(TEXT("A Gameplay save does not queue its own refresh"), Driver.Page().Outside.Profile->NeedsRefresh())) return false;
			Driver.Settle(500);
			const FString State = Words(TEXT("#draftState"));
			return TestTrue(TEXT("Saved the item. ") + State + TEXT(" ") + Driver.Message(), State.Contains(TEXT("Saved to")));
		};
		if (!Save()) return false;

		// Ask a separate Workbench for its own copy. Only borrow the page's blank
		// schema so neither publish sees the page's live database or local edits.
		const FESQLWorkbench Bench(Copy, Root / TEXT("First/Workbench"));
		FString Blank;
		Driver.Page().Guard([&]
		{
			const FVal Bytes = Get(GlobalOf(TEXT("D")), FStr::Intern(TEXT("blank")));
			if (Bytes.Is(EKind::Bytes)) Blank = FBase64::Encode(Bytes.As<FBytes>()->Data);
		});
		if (!TestFalse(TEXT("Gameplay supplies the projection schema"), Blank.IsEmpty())) return false;
		auto Publish = [&](const FString& ItemId)
		{
			auto Args = MakeShared<FJsonObject>();
			Args->SetStringField(TEXT("prefix"), Prefix);
			Args->SetStringField(TEXT("template"), Blank);
			TSharedPtr<FJsonObject> Opened, Draft, Published;
			FString Issue;
			if (!Bench.Run(TEXT("projection_open"), Args, Opened, Issue)) { AddError(Issue); return false; }
			TArray<uint8> Image;
			if (!TestTrue(TEXT("Read the independent projection"), FBase64::Decode(Opened->GetStringField(TEXT("image")), Image))) return false;
			FString Edited;
			Driver.Page().Guard([&]
			{
				const FVal Db = Call(Get(MakeSqlite(), FStr::Intern(TEXT("Database"))), {FVal(new FBytes(MoveTemp(Image)))});
				Send(Db, FStr::Intern(TEXT("run")), {Text(TEXT("INSERT INTO item_def(item_id,title) VALUES(?,?)")), ArrOf({Text(ItemId), Text(ItemId)})});
				const FVal Bytes = Send(Db, FStr::Intern(TEXT("export")), {});
				Edited = FBase64::Encode(Bytes.As<FBytes>()->Data);
				Send(Db, FStr::Intern(TEXT("close")), {});
			});
			if (!TestFalse(TEXT("Created the independent item"), Edited.IsEmpty())) return false;
			Args->SetStringField(TEXT("expected_revision"), Opened->GetStringField(TEXT("revision")));
			Args->SetStringField(TEXT("image"), Edited);
			if (!Bench.Run(TEXT("projection_apply"), Args, Draft, Issue)) { AddError(Issue); return false; }
			auto Sync = MakeShared<FJsonObject>();
			Sync->SetStringField(TEXT("expected_revision"), Draft->GetStringField(TEXT("revision")));
			if (!Bench.Run(TEXT("sync"), Sync, Published, Issue)) { AddError(Issue); return false; }

			const auto& Profile = Driver.Outside.Profile;
			if (!TestTrue(TEXT("The existing page queued a Workbench refresh"), Profile->NeedsRefresh())) return false;
			const double Deadline = FPlatformTime::Seconds() + 35.0;
			int32 Frames = 0;
			while (Profile->NeedsRefresh() && FPlatformTime::Seconds() < Deadline)
			{
				Driver.Frame();
				++Frames;
				FPlatformProcess::Sleep(.005f);
			}
			if (Profile->NeedsRefresh())
			{
				Driver.Page().Guard([&]
				{
					const FVal State = GlobalOf(TEXT("S"));
					AddError(FString::Printf(TEXT("Refresh timed out after %d frames. Ready=%d saved=%s popups=%d dialog=%d palette=%d"),
						Frames, Truthy(Do(F_profileReady, {})), *ToFString(Get(State, FStr::Intern(TEXT("saved")))),
						(int32)LenN(Get(State, FStr::Intern(TEXT("pops")))), Truthy(Get(State, FStr::Intern(TEXT("sheet")))),
						Truthy(Get(State, FStr::Intern(TEXT("palette"))))));
				});
				return false;
			}
			Driver.Settle(500);
			return TestTrue(TEXT("The open Gameplay page received ") + ItemId + TEXT(" ") + Driver.Message(),
				ContainsItem(Driver.Page(), ItemId, ItemId));
		};
		if (!Publish(FirstItem)) return false;
		auto HasDraft = [&]
		{
			bool bChanged = false;
			Driver.Page().Guard([&] { bChanged = Truthy(Do(F_isChanged, {Text(TEXT("item")), Text(Key)})); });
			return bChanged && ContainsItem(Driver.Page(), Key, LocalTitle);
		};
		Driver.Page().Guard([&] { Do(F_setField, {Text(TEXT("item")), Text(Key), Text(TEXT("title")), Text(LocalTitle)}); });
		Driver.Settle(500);
		if (!TestTrue(TEXT("Gameplay has an unsaved item edit"), HasDraft())) return false;
		if (!Publish(SecondItem)) return false;
		if (!TestTrue(TEXT("Another publish preserved the local draft"), HasDraft())) return false;
		if (!Save()) return false;
		TestFalse(TEXT("The merged item is no longer a draft"), HasDraft());
		TestEqual(TEXT("No page errors on save"), PageErrors().Num(), 0);
	}
	// Invoke the very same tab ID as the Framework menu and check its native page.
	TFunction<FOutside()> Previous = MoveTemp(FOutside::Source());
	ON_SCOPE_EXIT { FOutside::Source() = MoveTemp(Previous); };
	FOutside::Source() = [&] { return Outside(Root / TEXT("Second")); };
	const auto Tab = FGlobalTabmanager::Get()->TryInvokeTab(FTabId(TEXT("ExtendedSQLGameplay")));
	if (!TestTrue(TEXT("Can open the Gameplay editor tab"), Tab.IsValid())) return false;
	ON_SCOPE_EXIT { Tab->RequestCloseTab(); };
	if (!TestNotNull(TEXT("Tab hosts the Gameplay page"), FPage::Get())) return false;
	TestTrue(TEXT("Item and merged title were published to Workbench source"), ContainsItem(*FPage::Get(), Key, LocalTitle));
	TestTrue(TEXT("First Workbench item survived the Gameplay save"), ContainsItem(*FPage::Get(), FirstItem, FirstItem));
	TestTrue(TEXT("Second Workbench item survived the Gameplay save"), ContainsItem(*FPage::Get(), SecondItem, SecondItem));
	TestEqual(TEXT("No page errors after reopening"), PageErrors().Num(), 0);
	return true;
}

#endif
