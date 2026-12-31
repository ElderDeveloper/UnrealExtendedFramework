// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAssets.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EFFoundationVersion.h"
#include "Engine/Texture2D.h"
#include "GameFramework/Actor.h"
#include "Testing/EFTestHelpers.h"

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/World.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLAssetsTest, "UnrealExtendedSQL.Assets.Resolve",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLAssetsTest::RunTest(const FString&)
{
	const auto Game = MakeShared<EFTest::FScopedGameInstance>();
	auto* Resolver = Game->GetSubsystem<UESQLAssetSubsystem>();
	if (!TestNotNull(TEXT("SQL asset resolver"), Resolver)) return false;
	struct FState
	{
		int32 Batches = 0;
		int32 Classes = 0;
		int32 Cancellations = 0;
	};
	const auto State = MakeShared<FState>();
	const FESQLValue Icon = FESQLValue::Text(TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	const FSoftObjectPath Path(Icon.TextValue);
	FESQLAssetOptions Options;
	Options.Scope = TEXT("panel");
	Options.Priority = 50;
	Options.bPin = true;
	Options.ExpectedClass = UTexture2D::StaticClass();
	FESQLResult Query;
	Query.Columns = {TEXT("icon")};
	Query.PinIds = {TEXT("field_icon")};
	Query.Rows = {{Icon}, {FESQLValue::Null()}, {Icon}, {FESQLValue::Integer(1)}, {FESQLValue::Text(TEXT("invalid"))}};
	Resolver->PreloadColumn(Query, TEXT("field_icon"), Options,
		[this, State](const TArray<FESQLLoadedAsset>& Fields, const FEFResult& Result)
	{
		++State->Batches;
		TestTrue(TEXT("Partial failure"), Result.HasCode(EFResultCodes::InvalidArgument));
		if (!TestEqual(TEXT("One result per row"), Fields.Num(), 5)) return;
		TestTrue(TEXT("Texture loaded"), Fields[0].Result.IsSuccess() && Cast<UTexture2D>(Fields[0].Object.Get()));
		TestTrue(TEXT("SQL NULL stays empty"), Fields[1].Result.IsSuccess() && !Fields[1].Object);
		TestTrue(TEXT("Duplicates preserved"), Fields[0].Object == Fields[2].Object);
		TestTrue(TEXT("Rejected integer and malformed path"), !Fields[3].Result.IsSuccess() && !Fields[4].Result.IsSuccess());
	});

	Options.Scope = TEXT("discard");
	Options.bPin = false;
	const int64 Ticket = Resolver->Request(Icon, Options, [this, State](const auto& Fields, const FEFResult& Result)
	{
		++State->Cancellations;
		TestTrue(TEXT("Cancelled the single field"), Result.IsCancelled() && Fields.Num() == 1 && Fields[0].Result.IsCancelled());
	});
	Resolver->ReleaseScope(Options.Scope);
	TestFalse(TEXT("Cancellation is final"), Resolver->Cancel(Ticket));

	FESQLRecord Row;
	Row.PinIds = {TEXT("icon")};
	Row.Values = {Icon};
	Options.Scope = TEXT("second");
	auto* Column = UESQLLoadAssets::LoadColumn(Game->Get(), {Row}, TEXT("icon"), Options);
	Column->Activate();
	auto* Single = UESQLLoadAssets::LoadAsset(Game->Get(), Icon, Options);
	Single->Activate();
	Single->Cancel();
	TestTrue(TEXT("Blueprint cancel finished"), Single->IsFinished());

	Options.bClassReference = true;
	Options.ExpectedClass = AActor::StaticClass();
	Resolver->Request(FESQLValue::Text(AActor::StaticClass()->GetPathName()), Options,
		[this, State](const auto& Fields, const FEFResult& Result)
	{
		++State->Classes;
		TestTrue(TEXT("Class loaded"), Result.IsSuccess() && Fields.Num() == 1 &&
			Fields[0].AssetClass.Get() == AActor::StaticClass());
	});

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("SQL asset loads"), [State, Resolver, Path]
	{
		return State->Batches && State->Classes && Resolver->FindCached(TEXT("second"), Path);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Game, State, Resolver, Path, Icon]
	{
		TestEqual(TEXT("One batch reply"), State->Batches, 1);
		TestEqual(TEXT("One class reply"), State->Classes, 1);
		TestEqual(TEXT("One cancellation reply"), State->Cancellations, 1);
		TestNull(TEXT("No late release resurrection"), Resolver->FindCached(TEXT("discard"), Path));
		TestNotNull(TEXT("Successful rows retained on a partial failure"), Resolver->FindCached(TEXT("panel"), Path));
		TestEqual(TEXT("Load pins only one distinct successful path"), Resolver->GetCacheStats(TEXT("panel")).Pinned, 1);
		TestTrue(TEXT("Explicit eviction overrides pin"), Resolver->Evict(TEXT("panel"), Path));
		TestFalse(TEXT("Evict once"), Resolver->Evict(TEXT("panel"), Path));
		Resolver->ReleaseScope(TEXT("panel"));
		TestNull(TEXT("Released first scope"), Resolver->FindCached(TEXT("panel"), Path));
		TestNotNull(TEXT("Blueprint column retained the same texture"), Resolver->FindCached(TEXT("second"), Path));
		const FSoftObjectPath ClassPath(AActor::StaticClass());
		TestTrue(TEXT("Protect texture"), Resolver->SetPinned(TEXT("second"), Path, true));
		TestTrue(TEXT("Protect class"), Resolver->SetPinned(TEXT("second"), ClassPath, true));
		TestTrue(TEXT("Set capacity"), Resolver->ConfigureScope(TEXT("second"), 1, 0));
		TestEqual(TEXT("Pins take precedence"), Resolver->GetCacheStats(TEXT("second")).Entries, 2);
		TestTrue(TEXT("Unpin class"), Resolver->SetPinned(TEXT("second"), ClassPath, false));
		TestNull(TEXT("Unpinned entry evicted"), Resolver->FindCached(TEXT("second"), ClassPath));
		TestTrue(TEXT("Statistics include retention and misses"), Resolver->GetCacheStats(TEXT("second")).Evictions == 1 &&
			Resolver->GetCacheStats(TEXT("second")).Misses > 0);
		FESQLAssetOptions Wrong;
		Wrong.Scope = TEXT("second");
		Wrong.ExpectedClass = AActor::StaticClass();
		const int64 Cached = Resolver->Request(Icon, Wrong, [this, Resolver](const auto& Fields, const FEFResult& Result)
		{
			TestTrue(TEXT("Cached asset still type checked"), Result.HasCode(TEXT("TypeMismatch")) &&
				Fields.Num() == 1 && !Fields[0].Object);
			Resolver->ReleaseScope(TEXT("second"));
		});
		TestEqual(TEXT("Cache hit answered immediately"), Cached, int64(0));
		TestNull(TEXT("Release inside callback"), Resolver->FindCached(TEXT("second"), Path));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLAssetPolicyTest, "UnrealExtendedSQL.Assets.Retention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLAssetPolicyTest::RunTest(const FString&)
{
	const auto Game = MakeShared<EFTest::FScopedGameInstance>();
	auto* Resolver = Game->GetSubsystem<UESQLAssetSubsystem>();
	if (!TestNotNull(TEXT("SQL asset cache"), Resolver)) return false;
	FESQLAssetOptions Options;
	Options.Scope = TEXT("temporary");
	Options.bClassReference = true;
	const FSoftObjectPath A(AActor::StaticClass()), B(UTexture2D::StaticClass());
	TArray<FESQLValue> Paths{FESQLValue::Text(A.ToString()), FESQLValue::Text(B.ToString())};
	Resolver->Preload(Paths, Options, [this, Resolver, A, B](const auto&, const FEFResult& Result)
	{
		TestTrue(TEXT("Classes loaded"), Result.IsSuccess());
		TestNotNull(TEXT("Refresh A"), Resolver->FindCached(TEXT("temporary"), A));
		TestTrue(TEXT("Capacity one"), Resolver->ConfigureScope(TEXT("temporary"), 1, 0));
		TestNull(TEXT("B was least recently used"), Resolver->FindCached(TEXT("temporary"), B));
		TestNotNull(TEXT("A retained"), Resolver->FindCached(TEXT("temporary"), A));
		TestTrue(TEXT("Set idle timeout"), Resolver->ConfigureScope(TEXT("temporary"), 1, 0.05));
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Ticker releases idle entries without another lookup"), [Game, Resolver]
	{
		const auto Stats = Resolver->GetCacheStats(TEXT("temporary"));
		return Stats.Entries == 0 && Stats.Evictions == 2;
	}));
	return true;
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLTrackedFieldsTest, "UnrealExtendedSQL.Assets.TrackedFields",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLTrackedFieldsTest::RunTest(const FString&)
{
	int32 Replies = 0;
	EFTest::FScopedGameInstance Game;
	auto* Resolver = Game.GetSubsystem<UESQLAssetSubsystem>();
	auto* Loader = Game.GetSubsystem<UEFAssetLoadSubsystem>();
	if (!TestTrue(TEXT("Asset services ready"), Resolver && Loader)) return false;

	const FSoftObjectPath Good(AActor::StaticClass()), Wrong(UTexture2D::StaticClass());
	const FESQLValue Actor = FESQLValue::Text(Good.ToString());
	const TArray<FESQLValue> Fields{Actor, FESQLValue::Text(Wrong.ToString()), FESQLValue::Null(), Actor};
	FESQLAssetOptions Options;
	Options.Scope = TEXT("tracked");
	Options.bClassReference = true;
	Options.ExpectedClass = AActor::StaticClass();
	Options.bPin = true;
	const auto Initial = Loader->GetAssetSnapshot();
	const int64 Ticket = Resolver->Preload(Fields, Options, [&](const auto& Rows, const FEFResult& Result)
	{
		++Replies;
		TestTrue(TEXT("SQL first failure and row order survive an optional type error"),
			Result.HasCode(TEXT("TypeMismatch")) && Result.Source == TEXT("ExtendedSQL") && Rows.Num() == 4 &&
			Rows[0].AssetClass.Get() == AActor::StaticClass() && Rows[1].Result.HasCode(TEXT("TypeMismatch")) &&
			Rows[2].Result.IsSuccess() && !Rows[2].Object && Rows[3].Object == Rows[0].Object);
		TestEqual(TEXT("Lease active until SQL takes ownership"), Loader->GetAssetSnapshot().ActiveLeases, Initial.ActiveLeases + 1);
	});
	TestTrue(TEXT("One tracked request for SQL misses"), Ticket && !Replies &&
		Loader->GetAssetSnapshot().PendingRequests == Initial.PendingRequests + 1);
	Loader->PumpForTests();
	const auto Stats = Resolver->GetCacheStats(Options.Scope);
	TestTrue(TEXT("One pin, no group retention"), Replies == 1 && Stats.Pinned == 1 && Stats.Entries == 1 &&
		Stats.Misses == 2 && Loader->GetAssetSnapshot().ActiveLeases == Initial.ActiveLeases);
	const int64 Hit = Resolver->Request(Actor, Options, [&](const auto&, const FEFResult& Result)
	{
		++Replies;
		TestTrue(TEXT("SQL hit"), Result.IsSuccess());
	});
	TestTrue(TEXT("Inline hit bypassed Foundation"), Hit == 0 && Replies == 2 &&
		Loader->GetAssetSnapshot().PendingRequests == Initial.PendingRequests);
	Resolver->Preload(Fields, Options, [&](const auto& Rows, const FEFResult& Result)
	{
		++Replies;
		TestTrue(TEXT("Mixed hit and miss cancel together"), Result.IsCancelled() && Rows.Num() == 4 &&
			Rows[0].Result.IsCancelled() && !Rows[0].Object && Rows[1].Result.IsCancelled());
	});
	Resolver->ReleaseScope(Options.Scope);
	Loader->PumpForTests();
	const auto Final = Loader->GetAssetSnapshot();
	TestTrue(TEXT("No late repopulation or double delivery"), Replies == 3 && !Resolver->FindCached(Options.Scope, Good) &&
		Final.ActiveLeases == Initial.ActiveLeases && Final.PendingRequests == Initial.PendingRequests);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLAssetLeaseTest, "UnrealExtendedSQL.Assets.FoundationLease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLAssetLeaseTest::RunTest(const FString&)
{
	const auto Game = MakeShared<EFTest::FScopedGameInstance>();
	if (!TestNotNull(TEXT("Test world"), Game->GetWorld())) return false;
	Game->GetWorld()->SetGameInstance(Game->Get());
	auto* Resolver = Game->GetSubsystem<UESQLAssetSubsystem>();
	auto* Loader = Game->GetSubsystem<UEFAssetLoadSubsystem>();
	if (!TestTrue(TEXT("Both asset services initialized"), Resolver && Loader)) return false;

	const FName Scope(TEXT("shared"));
	const FSoftObjectPath A(AActor::StaticClass()), B(UTexture2D::StaticClass()), C(UObject::StaticClass());
	const TArray<FESQLValue> Paths{FESQLValue::Text(A.ToString()), FESQLValue::Text(B.ToString()), FESQLValue::Text(C.ToString())};
	FESQLAssetOptions Options;
	Options.Scope = Scope;
	Options.bClassReference = true;
	const auto Ready = MakeShared<bool>(false);
	Resolver->Preload(Paths, Options, [this, Ready](const auto&, const FEFResult& Result)
	{
		TestTrue(TEXT("SQL preload succeeded"), Result.IsSuccess());
		*Ready = true;
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("SQL class preload"), [Ready] { return *Ready; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Game, Resolver, Loader, Scope, A, B, C]
	{
		TestTrue(TEXT("Pin C in SQL"), Resolver->SetPinned(Scope, C, true));
		TestNotNull(TEXT("Refresh A so B is oldest"), Resolver->FindCached(Scope, A));
		const auto Before = Resolver->GetCacheStats(Scope);

		FEFAssetItem Oldest, Pinned;
		Oldest.Path = B;
		Pinned.Path = C;
		Oldest.bClassReference = Pinned.bClassReference = true;
		FEFAssetRequestOptions Request;
		Request.Group = Scope;
		const auto Leases = MakeShared<TArray<FEFAssetLease>>();
		auto Save = [Leases](const FEFAssetBatchResult& Batch) { Leases->Add(Batch.Lease); };
		Loader->RequestAssets(Game->Get(), { Oldest, Pinned }, Request, Save);
		Loader->RequestAssets(Game->Get(), { Oldest, Pinned }, Request, Save);
		Loader->PumpForTests();
		if (!TestTrue(TEXT("Two independent leases"), Leases->Num() == 2 &&
			(*Leases)[0].IsValid() && (*Leases)[1].IsValid())) return;
		TestTrue(TEXT("Release one lease"), Loader->ReleaseLease((*Leases)[0]));
		const auto After = Resolver->GetCacheStats(Scope);
		TestTrue(TEXT("Foundation leaves SQL pins and lookups untouched"), After.Pinned == 1 && After.Entries == 3 &&
			After.Hits == Before.Hits && After.Misses == Before.Misses);
		TestTrue(TEXT("Limit SQL to two entries"), Resolver->ConfigureScope(Scope, 2, 0));
		TestNull(TEXT("Foundation did not refresh B in SQL"), Resolver->FindCached(Scope, B));
		TestNotNull(TEXT("A remains cached"), Resolver->FindCached(Scope, A));
		TestNotNull(TEXT("C remains pinned"), Resolver->FindCached(Scope, C));
		Resolver->ReleaseScope(Scope);
		TestEqual(TEXT("SQL release leaves both Foundation paths held"), Loader->GetAssetSnapshot().HeldPaths, 2);
		TestTrue(TEXT("Last lease still releasable"), Loader->ReleaseLease((*Leases)[1]));
		TestEqual(TEXT("No Foundation paths remain"), Loader->GetAssetSnapshot().HeldPaths, 0);
	}));
	return true;
}

#endif // EF_FOUNDATION_VERSION_AT_LEAST(1, 9)

#endif // WITH_DEV_AUTOMATION_TESTS
