// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPageDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "../Host/ESGProfileDocument.h"
#include "../Page/ESGPage.gen.h"
#include "../Script/ESGPageScript.h"
#include "../Script/ESGScript.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGPublicationTest, "UnrealExtendedSQLGameplay.Editor.Publication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESGPublicationTest::RunTest(const FString&)
{
	using namespace ESG::Page;
	if (FPage::Get()) { AddError(TEXT("Close the Gameplay editor before running this test.")); return false; }
	struct FProject final : IProfileDocument
	{
		TArray<uint8> Image;
		int32 Writes = 0;
		bool bPending = false, bAccepted = false, bUnavailable = false;
		virtual FString Name() const override { return TEXT("publication"); }
		virtual bool Load(const TArray<uint8>& Blank, TArray<uint8>& Data, FString& Error) override
		{
			if (bUnavailable) { Error = TEXT("Publication pending"); return false; }
			Data = Image.IsEmpty() ? Blank : Image;
			return true;
		}
		virtual bool Save(const TArray<uint8>& Data, FString& Error) override
		{
			++Writes;
			Image = Data;
			return true;
		}
		virtual bool NeedsRefresh() const override { return bPending; }
		virtual bool PollRefresh(TArray<uint8>& Data, FString& Error) override
		{
			bPending = false;
			Data = Image;
			return true;
		}
		virtual void FinishRefresh(bool bApplied) override { bAccepted = bApplied; }
	};
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/ExtendedSQLGameplay") / FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Folder, false, true); };
	const auto Project = MakeShared<FProject>();
	auto Open = [&](const FString& Side)
	{
		FOutside Outside = FDriver::Quiet(Folder / Side);
		Outside.Profile = Project;
		return Outside;
	};
	auto Add = [](FDriver& UI, const TCHAR* Key, const TCHAR* Title)
	{
		UI.Page().Guard([&]
		{
			Do(F_createRecord, {Text(TEXT("item")), Text(Key), Obj({{FStr::Intern(TEXT("title")), Text(Title)}})});
		});
		UI.Settle(500);
	};
	auto TitleOf = [](FDriver& UI, const TCHAR* Key)
	{
		FString Title;
		UI.Page().Guard([&]
		{
			const FVal Item = Do(F_rec, {Text(TEXT("item")), Text(Key)});
			if (Truthy(Item)) Title = ToFString(Get(Item, FStr::Intern(TEXT("title"))));
		});
		return Title;
	};
	// Two new records with the same ID are a conflict even though there was no prior row.
	{
		FDriver Remote(Open(TEXT("Remote")), FIntPoint(1600, 960));
		Add(Remote, TEXT("shared"), TEXT("Remote"));
		Add(Remote, TEXT("incoming"), TEXT("Incoming"));
		Remote.Key(TEXT("Ctrl+S"));
		Remote.Settle(250);
		if (!TestEqual(TEXT("Saved the incoming image"), Project->Writes, 1)) return false;
	}
	TArray<uint8> Incoming = MoveTemp(Project->Image);
	FDriver Local(Open(TEXT("Local")), FIntPoint(1600, 960));
	Add(Local, TEXT("shared"), TEXT("Local"));
	Add(Local, TEXT("draft"), TEXT("Draft"));
	Project->Image = MoveTemp(Incoming);
	Project->bPending = true;
	Local.Settle(500);
	if (!TestTrue(TEXT("Received the publication"), Project->bAccepted)) return false;
	auto MustChoose = [&]
	{
		const FElement* Button = Local.Find(TEXT("#mergeAll"));
		return Button && Button->bDisabled;
	};
	if (!TestTrue(TEXT("Neither side wins by default"), MustChoose())) return false;
	Local.Key(TEXT("Escape"));
	Local.Settle(250);
	Local.Key(TEXT("Ctrl+S"));
	Local.Settle(250);
	TestTrue(TEXT("Saving asks again"), MustChoose());
	TestEqual(TEXT("Dismissal did not authorize a write"), Project->Writes, 1);
	Local.Reopen();
	Local.Settle(250);
	TestEqual(TEXT("Unresolved draft survived reopening"), TitleOf(Local, TEXT("shared")), FString(TEXT("Local")));
	if (!TestTrue(TEXT("Still requires a choice after reopening"), MustChoose())) return false;
	for (FElement* Button : Local.All(TEXT(".tbl .seg button")))
	{
		if (FDriver::Words(*Button) != TEXT("Mine")) continue;
		Local.Page().Click(*Button);
		break;
	}
	Local.Settle(200);
	if (!Local.Click(TEXT("#mergeAll"))) { AddError(Local.Problem); return false; }
	Local.Settle(500);
	TestEqual(TEXT("Applying choices did not publish"), Project->Writes, 1);
	TestEqual(TEXT("Kept the selected version"), TitleOf(Local, TEXT("shared")), FString(TEXT("Local")));
	TestEqual(TEXT("Kept an unrelated edit"), TitleOf(Local, TEXT("draft")), FString(TEXT("Draft")));
	TestEqual(TEXT("Included the other publication"), TitleOf(Local, TEXT("incoming")), FString(TEXT("Incoming")));
	Local.Key(TEXT("Ctrl+Z"));
	Local.Settle(500);
	TestEqual(TEXT("Undo returns to the latest published version"), TitleOf(Local, TEXT("shared")), FString(TEXT("Remote")));
	TestEqual(TEXT("Undo cannot revert an incoming addition"), TitleOf(Local, TEXT("incoming")), FString(TEXT("Incoming")));
	TestTrue(TEXT("Undo dropped the local addition"), TitleOf(Local, TEXT("draft")).IsEmpty());
	TestEqual(TEXT("No script errors during conflict resolution"), PageErrors().Num(), 0);

	Project->bUnavailable = true;
	Local.Reopen();
	Project->bUnavailable = false;
	Project->bPending = true;
	Local.Settle(500);
	TestEqual(TEXT("A publication recovers a blocked initial load"), TitleOf(Local, TEXT("incoming")), FString(TEXT("Incoming")));
	TestEqual(TEXT("No script errors after recovery"), PageErrors().Num(), 0);
	return true;
}

#endif
