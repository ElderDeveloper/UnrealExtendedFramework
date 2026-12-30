// Copyright Moon Punch Games. All Rights Reserved.
static void TestCatalog()
{
    UEMetaSubsystem Meta;
    auto Bridge = std::make_shared<Fake>();
    Meta.Bridge = Bridge;
    auto& Loader = Meta.Game.Service;
    auto& Path = UEFPlatformSettings::Get()->Catalog;
    UEFPlatformCatalog Catalog;
    Catalog.Achievements.Add({"Win", {}, {{"MetaQuest", "FIRST_win"}}});
    Catalog.Leaderboards.Add({"Win", {}, {{"Steam", "ignored"}}});
    const FEMetaArgs Args = {{"CatalogId","win"}};
    const FEMetaArgs Score = {{"CatalogId","Win"},{"ExpectedUser","8"},{"Score","-9223372036854775808"},{"Other","ignored"}};
    std::vector<FString> Results;
    auto Save = [&](FEMetaReply R) { Results.push_back(R.Result.Code); };
    auto Unlock = [&]() { return Meta.Execute("Quest.Unlock", Args, Save); };

    Unlock();
    assert(Results.back() == "NotAvailable");
    Path.value = 7;
    Loader.Accept = false;
    Unlock();
    assert(Results.back() == "NotAvailable");
    Loader.Accept = true;
    Bridge->Ready = false;
    Unlock();
    assert(Results.back() == "NotAvailable");
    Bridge->Ready = true;
    for (const char* Invalid : {"", " Win", "Win "})
        Meta.Execute("Quest.Unlock", {{"CatalogId",Invalid}}, Save);
    Meta.Execute("Quest.Unlock", {{"CatalogId","Win"},{"Id","FIRST_win"}}, Save);
    Meta.Execute("Mobile.Login", Args, Save);
    assert(Results.size() == 8 && Meta.Generation == 0 && Loader.LastId == 0);
    for (size_t Index = 3; Index < Results.size(); ++Index) assert(Results[Index] == "InvalidArgument");

    Meta.Execute("Quest.Unlock", {{"CatalogId",FString("Win\0x", 5)}}, Save);
    assert(Results.size() == 9 && Results.back() == "InvalidArgument" && Loader.LastId == 0);
    Results.clear();
    const auto A = Unlock();
    const auto B = Meta.Execute("Quest.SubmitScore", Score, Save);
    assert(Bridge->Sent.empty());
    Loader.Deliver(2, &Catalog);
    Loader.Deliver(1, &Catalog);
    const auto& Sent = Bridge->Sent.at(B);
    assert(Sent.size() == 3 && Sent.at("Id") == "Win" && Sent.at("ExpectedUser") == "8");
    assert(Sent.at("Score") == Score.at("Score") && Bridge->Sent.at(A).size() == 1);
    assert(Bridge->Sent.at(A).at("Id") == "FIRST_win" && Loader.Released == 2);
    Bridge->Replies.at(A)({});
    assert(Meta.CancelRequest(B) && !Loader.Cancelled && Results.back() == "Cancelled");
    assert(Results.size() == 2);

    const auto C = Unlock();
    assert(Meta.CancelRequest(C));
    Loader.Deliver(3, &Catalog);
    Unlock();
    Meta.InvalidateAccount();
    Loader.Deliver(4, &Catalog);
    assert(Loader.Cancelled == 2 && Results.size() == 4 && Results.back() == "Cancelled");
    Unlock();
    Path.value++;
    Loader.Deliver(5, &Catalog);
    assert(Results.back() == "NotAvailable");
    Unlock();
    Bridge->Ready = false;
    Loader.Deliver(6, &Catalog);
    assert(Results.back() == "NotAvailable");
    Bridge->Ready = true;
    Unlock();
    FPlatformTime::clock += 10;
    Loader.Deliver(7, &Catalog);
    assert(Results.back() == "TimedOut");
    Unlock();
    FPlatformTime::clock += 11;
    Meta.Tick(0);
    Loader.Deliver(8, &Catalog);
    assert(Results.back() == "TimedOut" && Loader.Cancelled == 3);
    Unlock();
    Loader.Deliver(9, nullptr);
    assert(Results.back() == "NotAvailable");
    Unlock();
    Loader.Deliver(10, &Meta.Game);
    assert(Results.back() == "NotAvailable");
    for (const char* Conflict : {"first_WIN", "WIN"})
    {
        Catalog.Achievements.Add({Conflict, {}, {}});
        Unlock();
        Loader.Deliver(Loader.LastId, &Catalog);
        assert(Results.back() == "InvalidArgument");
        Catalog.Achievements.pop_back();
    }
    Catalog.Achievements.clear();
    Unlock();
    Loader.Deliver(13, &Catalog);
    assert(Results.back() == "InvalidArgument" && Results.size() == 13);
    assert(Meta.Requests.empty() && !Meta.Pending.Num() && Loader.Pending.empty() && Loader.Released == 12);
    assert(Bridge->Sent.size() == 2);

    // Direct native ids remain synchronous submissions with no catalog dependency.
    Path.value = 0;
    const auto Direct = Meta.Execute("Quest.Unlock", {{"Id","StoreId"}}, Save);
    assert(Bridge->Sent.at(Direct).at("Id") == "StoreId" && Loader.LastId == 13);
    Bridge->Replies.at(Direct)({});
}

#if !UE_BUILD_SHIPPING
static void TestTraces()
{
    using namespace EFGameplayTrace;
    assert(Rows.empty());
    Enabled = true;
    UEMetaSubsystem Meta;
    auto Bridge = std::make_shared<Fake>();
    Meta.Bridge = Bridge;
    uint64 DuringReply = 0;
    const auto A = Meta.Execute("private-operation", {{"Token","private-arg"}}, [&](FEMetaReply)
    {
        DuringReply = Active.Id;
        Meta.Execute("inline", {}, {});
    });
    const auto B = Meta.Execute("Quest.State", {}, {});
    assert(Meta.CancelRequest(B));
    FEMetaReply R;
    R.Result.bSuccess = true;
    R.Result.Message = "private-diagnostic";
    R.Data.Add("Token", "private-response");
    Bridge->Replies.at(A)(R);
    Bridge->Replies.at(A)(R);
    assert(Rows.size() == 6 && !Active.Id && DuringReply && DuringReply == Rows[0].Id);
    assert(Rows[0].Operation == Rows[3].Operation && Rows[3].Outcome == EEFTraceOutcome::Accepted);
    assert(Rows[1].Operation == Rows[2].Operation && Rows[2].Outcome == EEFTraceOutcome::Skipped);
    assert(Rows[4].Id == DuringReply && Rows[4].Operation != Rows[0].Operation && Rows[5].Id == DuringReply);
    Meta.Execute("quest", {}, {});
    FPlatformTime::clock += 10;
    Meta.Tick(0);
    assert(Rows.size() == 8 && Rows.back().Outcome == EEFTraceOutcome::Rejected && Rows.back().Detail == "Timed out");
    for (const auto& Row : Rows)
        assert((Row.Stage == "Meta.Request" || Row.Stage == "Meta.Result") && Row.Detail.find("private") == FString::npos);
    Enabled = false;
}
#endif
