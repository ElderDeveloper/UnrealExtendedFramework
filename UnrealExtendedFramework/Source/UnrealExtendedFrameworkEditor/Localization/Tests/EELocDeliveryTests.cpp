// Copyright Moon Punch Games. All Rights Reserved.
#include "Misc/AutomationTest.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Pipeline/EELocExchange.h"
#include "Localization/Pipeline/EELocOperations.h"
#include "Localization/Providers/EELocDraftPolicy.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocDeliveryTest, "ExtendedFramework.Localization.Pipeline.VerifiedDelivery",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocDeliveryTest::RunTest(const FString& Parameters)
{
	using namespace EELocPipeline;
	auto& Manager = IFileManager::Get();
	const FString Root = FPaths::ProjectSavedDir() / TEXT("Automation/Localization") / FGuid::NewGuid().ToString();
	const TArray<FString> Cultures{TEXT("tr"), TEXT("de")};
	for (const auto& Culture : Cultures)
		if (!Manager.MakeDirectory(*(Root / Culture), true))
			return false;
	ON_SCOPE_EXIT
	{
		Manager.DeleteDirectory(*Root, false, true);
	};

	const FString Turkish = TEXT("msgid \"\"\nmsgstr \"\"\n\"Language: tr\\n\"\n\nmsgid \"Continue\"\nmsgstr \"Devam\"\n");
	const FString German = TEXT("msgid \"\"\nmsgstr \"\"\n\"Language: de\\n\"\n\nmsgid \"Continue\"\nmsgstr \"Weiter\"\n");
	bool bHeader = false;
	TestTrue(TEXT("Expected header"), CheckPOLanguage(Turkish, TEXT("tr"), bHeader) && bHeader);
	TestFalse(TEXT("Wrong language"), CheckPOLanguage(German, TEXT("tr"), bHeader));
	TestTrue(TEXT("Missing header visible for review"), CheckPOLanguage(TEXT("msgid \"A\"\nmsgstr \"B\""), TEXT("de"), bHeader) && !bHeader);
	TestTrue(TEXT("Normalize culture tags"),
	         CheckPOLanguage(Turkish.Replace(TEXT("tr\\n"), TEXT("tr_TR\\n")), TEXT("tr-TR"), bHeader) && bHeader);

	TArray<FString> Outputs;
	FString Error;
	auto Verify = [&]()
	{
		return VerifyDelivery(TEXT("Game"), Root, Cultures, false, Outputs, Error);
	};
	if (!FFileHelper::SaveStringToFile(Turkish, *(Root / TEXT("tr/Game.po"))))
		return false;
	TestFalse(TEXT("Incomplete export fails"), Verify());
	TestTrue(TEXT("No partial outputs published"), Outputs.IsEmpty());
	if (!FFileHelper::SaveStringToFile(Turkish, *(Root / TEXT("de/Game.po"))))
		return false;
	TestFalse(TEXT("A mislabeled delivery fails"), Verify());
	if (!FFileHelper::SaveStringToFile(German, *(Root / TEXT("de/Game.po"))))
		return false;
	TestTrue(TEXT("Every culture verified"), Verify());
	const FString GermanPath = Root / TEXT("de/Game.po");
	if (!FFileHelper::SaveStringToFile(German.Left(German.Find(TEXT("msgid \"Continue"))), *GermanPath)) return false;
	TestFalse(TEXT("A nonempty header without entries is not a delivery"), Verify());
	if (!FFileHelper::SaveStringToFile(TEXT("msgid \"\"\n\"line one\\n\"\n\"line two\"\nmsgstr \"\"\n"), *GermanPath)) return false;
	TestTrue(TEXT("Multiline source without a header"), Verify());
	TestEqual(TEXT("Two artifacts"), Outputs.Num(), 2);
	TestFalse(TEXT("PO cannot stand in for preview resources"), VerifyDelivery(TEXT("Game"), Root, Cultures, true, Outputs, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocOperationScopeTest, "ExtendedFramework.Localization.Pipeline.TargetExclusion",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocOperationScopeTest::RunTest(const FString& Parameters)
{
	using namespace EELocPipeline;
	const FString Target = FGuid::NewGuid().ToString();
	{
		FOperationScope First(Target), Nested(Target), Independent(Target + TEXT("-other"));
		TestTrue(TEXT("First writer accepted"), bool(First));
		TestFalse(TEXT("Reentrant writer rejected"), bool(Nested));
		TestTrue(TEXT("Unrelated targets independent"), bool(Independent));
	}
	FOperationScope Retry(Target);
	TestTrue(TEXT("Released on scope exit"), bool(Retry));
	return true;
}

namespace EELocDeliveryTests
{
/** Deliberately misbehaved provider that may still deliver after cancellation. */
class FDelayed final : public IEELocTranslationProvider
{
public:
	FCompletion Deliver;
	bool bCancelRequested = false;
	virtual FName GetProviderName() const override { return TEXT("DelayedTest"); }
	virtual bool IsAvailable(FString& OutReason) const override { return true; }
	virtual bool Translate(const TArray<FEELocTranslationRequest>&, TMap<FString, FString>&, FString&) override { return false; }
	virtual TFunction<void()> BeginTranslate(const TArray<FEELocTranslationRequest>&, FCompletion Complete) override
	{
		Deliver = MoveTemp(Complete);
		return [this]()
		{
			bCancelRequested = true;
		};
	}
};
} // namespace EELocDeliveryTests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocLateProviderTest, "ExtendedFramework.Localization.Providers.L07CancellationAndEdit",
                                 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocLateProviderTest::RunTest(const FString& Parameters)
{
	FEELocEntry Entry;
	Entry.Namespace = TEXT("PrivateNamespace");
	Entry.Key = TEXT("InternalKey");
	Entry.SourceLocation = TEXT("/Private/Unreleased.asset");
	Entry.SourceText = TEXT("Collect {Count}");
	const auto Request = EELocDraftPolicy::Build(Entry, TEXT("en"), TEXT("tr"));
	const auto Outgoing = EELocDraftPolicy::Describe(Request);
	TestTrue(TEXT("Temporary request identity"), Request.Namespace == TEXT("Draft") && Request.Key != Entry.Key);
	TestFalse(TEXT("No automatic project paths or keys"),
	          Outgoing.Contains(Entry.SourceLocation) || Outgoing.Contains(Entry.Namespace) || Outgoing.Contains(Entry.Key));
	TestTrue(TEXT("Protected token visible to user"), Outgoing.Contains(TEXT("{Count}")));
	for (int32 Scenario = 0; Scenario < 4; ++Scenario)
	{
		EELocDeliveryTests::FDelayed Provider;
		FEELocDraftTicket Ticket;
		Ticket.Culture = TEXT("tr");
		FString Culture = Ticket.Culture;
		uint64 Revision = Ticket.Revision;
		const int32 Batch = Ticket.Begin();
		int32 Accepted = 0;
		auto Cancel = Provider.BeginTranslate({Request},
		                                      [&](bool bOK, TMap<FString, FString>)
		                                      {
			                                      if (bOK && Ticket.Consume(Batch) && Ticket.Current(Revision, Culture))
				                                      ++Accepted;
		                                      });
		if (Scenario == 1)
		{
			Ticket.Cancel();
			Cancel();
			TestTrue(TEXT("Provider receives cancellation"), Provider.bCancelRequested);
		}
		else if (Scenario == 2)
			++Revision;
		else if (Scenario == 3)
			Culture = TEXT("de");
		Provider.Deliver(true, {});
		Provider.Deliver(true, {});
		TestEqual(TEXT("Only the first current response survives"), Accepted, Scenario == 0 ? 1 : 0);
	}
	return true;
}
#endif
