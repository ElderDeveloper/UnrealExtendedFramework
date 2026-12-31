// Copyright Moon Punch Games. All Rights Reserved.
#include "EMetaSubsystem.h"
#include "EFFoundationVersion.h"

#if WITH_DEV_AUTOMATION_TESTS && EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Analytics/EFAnalyticsSettings.h"
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Platform/EFPlatformCatalog.h"
#include "Platform/EFPlatformSettings.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace EMetaTest
{
    class FCatalogBridge final : public IEMetaBridge
    {
    public:
        FEMetaNotify Notify;
        int32 Dispatches = 0;
        FGuid LastRequest;
        FName LastOperation;
        FEMetaArgs LastArgs;

        virtual void Start(UGameInstance*, FEMetaNotify InNotify) override { Notify = MoveTemp(InNotify); }
        virtual bool IsReady() const override { return true; }
        virtual bool Supports(FName Op) const override
        {
            return Op == TEXT("Quest.Unlock") || Op == TEXT("Quest.SubmitScore");
        }
        virtual void Execute(FGuid Request, FName Op, const FEMetaArgs& Args, FEMetaDone Done) override
        {
            ++Dispatches;
            LastRequest = Request;
            LastOperation = Op;
            LastArgs = Args;
            FEMetaReply Reply;
            Reply.Result = FEFResult::Success(TEXT("MetaQuest"));
            Done(MoveTemp(Reply));
        }
        virtual void Cancel(FGuid) override {}
        virtual void Stop() override { Notify = nullptr; }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMetaCatalogTest, "UnrealExtendedMeta.Runtime.Catalog",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEMetaCatalogTest::RunTest(const FString&)
{
    // A resident object still exercises deferred delivery and a real Foundation lease.
    TStrongObjectPtr<UEFPlatformCatalog> Catalog(NewObject<UEFPlatformCatalog>(GetTransientPackage(), NAME_None, RF_Transient));
    auto& Win = Catalog->Achievements.AddDefaulted_GetRef();
    Win.Id = TEXT("FirstWin");
    Win.ProviderIds.Add(TEXT("MetaQuest"), TEXT("WIN_First"));
    Win.ProviderIds.Add(TEXT("OtherStore"), TEXT("WrongStore"));
    auto& Board = Catalog->Leaderboards.AddDefaulted_GetRef();
    Board.Id = TEXT("FirstWin"); // Identical game id, different catalog kind.
    Board.ProviderIds.Add(TEXT("MetaQuest"), TEXT("Wins_AllTime"));
    Catalog->Leaderboards.AddDefaulted_GetRef().Id = TEXT("WeeklyWins");

    auto* Settings = GetMutableDefault<UEFPlatformSettings>();
    TGuardValue<TSoftObjectPtr<UEFPlatformCatalog>> UseCatalog(Settings->Catalog, TSoftObjectPtr<UEFPlatformCatalog>(Catalog.Get()));
    TGuardValue<bool> NoLocal(Settings->bEnableLocalProvider, false);
    TGuardValue<bool> NoAnalytics(GetMutableDefault<UEFAnalyticsSettings>()->bEnabled, false);
    TArray<FEFResult> Replies;
    auto Collect = [&Replies](FEMetaReply Reply) { Replies.Add(MoveTemp(Reply.Result)); };
    EFTest::FScopedGameInstance Game;
    if (!TestNotNull(TEXT("Test world"), Game.GetWorld())) return false;
    Game.GetWorld()->SetGameInstance(Game.Get());
    auto* Loader = Game.GetSubsystem<UEFAssetLoadSubsystem>();
    auto* Meta = Game.GetSubsystem<UEMetaSubsystem>();
    auto Fake = MakeShared<EMetaTest::FCatalogBridge>();
    if (!TestNotNull(TEXT("Asset service"), Loader) || !TestNotNull(TEXT("Meta service"), Meta) ||
        !TestTrue(TEXT("Off profile accepts the test bridge"), Meta->AttachTestBridge(Fake))) return false;

    auto CheckReleased = [&]()
    {
        const FEFAssetSnapshot Snapshot = Loader->GetAssetSnapshot();
        TestTrue(TEXT("No outstanding catalog work, leases or held paths"),
            Snapshot.PendingRequests == 0 && Snapshot.ActiveLeases == 0 && Snapshot.HeldPaths == 0);
    };
    auto CheckWrite = [&](FName Operation, const FEMetaArgs& Args, const TCHAR* ExpectedId)
    {
        const int32 Sent = Fake->Dispatches;
        const int32 Before = Replies.Num();
        const FGuid Request = Meta->Execute(Operation, Args, Collect);
        TestTrue(TEXT("Resident catalog waits for the asset pump"), Request.IsValid() && Replies.Num() == Before &&
            Fake->Dispatches == Sent && Loader->GetAssetSnapshot().PendingRequests == 1);
        Loader->PumpForTests();
        TestTrue(TEXT("Same request delivered once"), Fake->Dispatches == Sent + 1 && Fake->LastRequest == Request &&
            Fake->LastOperation == Operation && Replies.Num() == Before + 1 && Replies.Last().IsSuccess());
        TestTrue(TEXT("Only the catalog key is replaced with a case-sensitive store id"),
            !Fake->LastArgs.Contains(TEXT("CatalogId")) && Fake->LastArgs.Num() == Args.Num() &&
            Fake->LastArgs.FindRef(TEXT("Id")).Equals(ExpectedId, ESearchCase::CaseSensitive));
        for (const TCHAR* Field : {TEXT("Score"), TEXT("ExpectedUser")})
            if (const FString* Expected = Args.Find(Field))
                TestTrue(TEXT("Other inputs preserved exactly"),
                    Fake->LastArgs.FindRef(Field).Equals(*Expected, ESearchCase::CaseSensitive));
        CheckReleased();
    };
    const FEMetaArgs Unlock = {{TEXT("CatalogId"), TEXT("FirstWin")}};
    CheckWrite(TEXT("Quest.Unlock"), Unlock, TEXT("WIN_First"));
    CheckWrite(TEXT("Quest.SubmitScore"), {{TEXT("CatalogId"), TEXT("FirstWin")},
        {TEXT("Score"), TEXT("9223372036854775806")}, {TEXT("ExpectedUser"), TEXT("12345")}}, TEXT("Wins_AllTime"));
    CheckWrite(TEXT("Quest.SubmitScore"), {{TEXT("CatalogId"), TEXT("WeeklyWins")}, {TEXT("Score"), TEXT("4")}},
        TEXT("WeeklyWins"));

    // One caller cancelling a shared catalog path must not retire the other caller's lease.
    const int32 ConcurrentStart = Fake->Dispatches;
    const int32 RepliesStart = Replies.Num();
    const FGuid Cancelled = Meta->Execute(TEXT("Quest.Unlock"), Unlock, Collect);
    const FGuid Kept = Meta->Execute(TEXT("Quest.SubmitScore"),
        {{TEXT("CatalogId"), TEXT("WeeklyWins")}, {TEXT("Score"), TEXT("8")}}, Collect);
    TestTrue(TEXT("Two independent pending catalog reads"), Cancelled.IsValid() && Kept.IsValid() &&
        Loader->GetAssetSnapshot().PendingRequests == 2 && Meta->CancelRequest(Cancelled));
    Loader->PumpForTests();
    TestTrue(TEXT("Only the remaining caller dispatches"), Replies.Num() == RepliesStart + 2 &&
        Replies[RepliesStart].IsCancelled() && Replies.Last().IsSuccess() &&
        Fake->Dispatches == ConcurrentStart + 1 && Fake->LastRequest == Kept &&
        Fake->LastArgs.FindRef(TEXT("Id")) == TEXT("WeeklyWins"));
    CheckReleased();

    const int32 SuccessfulWrites = Fake->Dispatches;
    for (const bool bSwitchAccount : {false, true})
    {
        const int32 Before = Replies.Num();
        const FGuid Request = Meta->Execute(TEXT("Quest.Unlock"), Unlock, Collect);
        TestTrue(TEXT("Catalog read pending at interruption"), Request.IsValid() && Loader->GetAssetSnapshot().PendingRequests == 1);
        if (bSwitchAccount) Fake->Notify(TEXT("AccountChanged"), {});
        else TestTrue(TEXT("Cancel during catalog lookup"), Meta->CancelRequest(Request));
        Loader->PumpForTests();
        TestTrue(TEXT("Interruption cancels exactly once without dispatch"), Replies.Num() == Before + 1 &&
            Replies.Last().IsCancelled() && Fake->Dispatches == SuccessfulWrites && !Meta->CancelRequest(Request));
        CheckReleased();
    }

    auto Reject = [&](const TCHAR* Description, const FEMetaArgs& Args, const TCHAR* Code = EFResultCodes::InvalidArgument)
    {
        const int32 Before = Replies.Num();
        Meta->Execute(TEXT("Quest.Unlock"), Args, Collect);
        Loader->PumpForTests();
        TestTrue(Description, Replies.Num() == Before + 1 && Replies.Last().HasCode(Code) && Fake->Dispatches == SuccessfulWrites);
        CheckReleased();
    };
    Reject(TEXT("Unknown game id cannot fall back to raw id"), {{TEXT("CatalogId"), TEXT("Missing")}});
    Reject(TEXT("Mixed id forms rejected"), {{TEXT("CatalogId"), TEXT("FirstWin")}, {TEXT("Id"), TEXT("WIN_First")}});
    auto& Duplicate = Catalog->Achievements.AddDefaulted_GetRef();
    Duplicate.Id = TEXT("AnotherWin");
    Duplicate.ProviderIds.Add(TEXT("MetaQuest"), TEXT("win_first"));
    Reject(TEXT("Two achievements sharing one store id are ambiguous"), Unlock);
    Duplicate.ProviderIds.Reset();
    Duplicate.Id = TEXT("WIN_First");
    Reject(TEXT("Implicit store id also collides with an explicit override"), Unlock);
    Catalog->Achievements.RemoveAt(1);

    const int32 BeforeChange = Replies.Num();
    Meta->Execute(TEXT("Quest.Unlock"), Unlock, Collect);
    Settings->Catalog.Reset();
    Loader->PumpForTests();
    TestTrue(TEXT("Discard a resolved catalog if the configured path changed"), Replies.Num() == BeforeChange + 1 &&
        Replies.Last().HasCode(EFResultCodes::NotAvailable) && Fake->Dispatches == SuccessfulWrites);
    CheckReleased();
    Reject(TEXT("Unset catalog cannot dispatch"), Unlock, EFResultCodes::NotAvailable);
    return true;
}
#endif
