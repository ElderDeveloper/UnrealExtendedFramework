// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAssets.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

// Overlapping asset requests with cancels, releases, evictions, pins, garbage collection and a shutdown in between.
// Pass -ESQLSeed= and -ESQLScale= for other or longer histories.
namespace ESQL::StressAssets
{
	static int32 Argument(const TCHAR* Name, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Name, Default);
		return Default;
	}

	struct FHistory : TSharedFromThis<FHistory>
	{
		struct FCall
		{
			int64 Ticket = 0;
			FName Scope;
			TArray<FESQLValue> Values;
			int32 Replies = 0;
			bool bCancelled = false;
		};

		FAutomationTestBase& Test;
		TUniquePtr<EFTest::FScopedGameInstance> Game = MakeUnique<EFTest::FScopedGameInstance>();
		UESQLAssetSubsystem* Resolver = Game->GetSubsystem<UESQLAssetSubsystem>();
		int32 Seed = Argument(TEXT("ESQLSeed="), 20261223), Frames = 150 * Argument(TEXT("ESQLScale="), 1), Frame = 0;
		FRandomStream Random{Seed};
		TArray<TSharedPtr<FCall>> Calls;
		TArray<FSoftObjectPath> Own;
		TArray<FESQLValue> Values;
		const TArray<FName> Scopes = {NAME_None, TEXT("hud"), TEXT("shop"), TEXT("map")};
		TMap<FName, int32> Capacity;
		int32 Depth = 0;
		bool bFailed = false;

		explicit FHistory(FAutomationTestBase& InTest) : Test(InTest)
		{
			// Small content that nothing else in this process needs, so only the resolver can keep it.
			for (const TCHAR* Package : {TEXT("/Engine/ArtTools/RenderToTexture/Materials/MPC_R2T"), TEXT("/Engine/ArtTools/RenderToTexture/MaterialFunctions/OrthoFOV"),
				TEXT("/Engine/ArtTools/RenderToTexture/MaterialFunctions/FoliageZRotation"), TEXT("/Engine/ArtTools/RenderToTexture/MaterialFunctions/FlipbookWind"),
				TEXT("/Engine/EngineSounds/WhiteNoise")})
			{
				const FSoftObjectPath Path(FString(Package) + TEXT(".") + FPackageName::GetShortName(Package));
				if (Path.ResolveObject() || !FPackageName::DoesPackageExist(Package)) continue;
				Own.Add(Path);
				Values.Add(FESQLValue::Text(Path.ToString()));
			}
			Values.Append({FESQLValue::Text(TEXT("/Script/Engine.Actor")), FESQLValue::Text(TEXT("/Engine/ArtTools/Missing.Missing")), FESQLValue::Text(TEXT("nonsense")),
				FESQLValue::Integer(4), FESQLValue::Null()});
		}

		void Check(const TCHAR* What, bool bOk)
		{
			if (bOk || bFailed) return;
			bFailed = true;
			Test.AddError(FString::Printf(TEXT("Seed %d, frame %d: %s"), Seed, Frame, What));
		}

		FName Scope() { return Scopes[Random.RandRange(0, Scopes.Num() - 1)]; }

		void Request()
		{
			auto Call = MakeShared<FCall>();
			Call->Scope = Scope();
			for (int32 I = Random.RandRange(0, 12); I > 0; --I) Call->Values.Add(Values[Random.RandRange(0, Values.Num() - 1)]);
			FESQLAssetOptions Options;
			Options.Scope = Call->Scope;
			Options.bPin = !Random.RandRange(0, 7);
			Options.Priority = Random.RandRange(0, 100);
			Calls.Add(Call);
			const int64 Ticket = Resolver->Preload(Call->Values, Options, [this, Call](const TArray<FESQLLoadedAsset>& Fields, const FEFResult& Result)
			{
				++Call->Replies;
				Check(TEXT("one reply per request"), Call->Replies == 1);
				Check(TEXT("one field per value"), Fields.Num() == Call->Values.Num());
				Check(TEXT("a cancelled request reports it"), Result.IsCancelled() == Call->bCancelled);
				bool bAll = true;
				for (int32 I = 0; I < Fields.Num() && !Call->bCancelled; ++I)
				{
					const auto& Value = Call->Values[I];
					const bool bPath = Value.Type == EESQLType::Text && Value.TextValue.StartsWith(TEXT("/")) && !Value.TextValue.Contains(TEXT("Missing"));
					bAll &= Fields[I].Result.IsSuccess();
					Check(TEXT("a valid path loads and nothing else does"), bPath == (Fields[I].Object != nullptr));
					Check(TEXT("only NULL and loaded assets succeed"), Fields[I].Result.IsSuccess() == (bPath || Value.Type == EESQLType::Null));
					Check(TEXT("the object belongs to its path"), !bPath || Fields[I].Object->GetPathName() == Value.TextValue);
				}
				Check(TEXT("the batch succeeds with all its fields"), Call->bCancelled || Result.IsSuccess() == bAll);
				// Panels often react by loading, closing or cancelling something else.
				if (Depth < 3)
				{
					TGuardValue<int32> Nested(Depth, Depth + 1);
					if (!Random.RandRange(0, 5)) Act();
				}
			});
			Call->Ticket = Ticket;
			Check(TEXT("zero means already answered"), Ticket != 0 || Call->Replies == 1);
		}

		void Release(FName Name)
		{
			for (const auto& Call : Calls)
				if (!Name.IsNone() && Call->Scope == Name && !Call->Replies) Call->bCancelled = true;
			Capacity.Remove(Name);
			Resolver->ReleaseScope(Name);
			for (const auto& Path : Own) Check(TEXT("a released scope is empty"), !Resolver->FindCached(Name, Path));
		}

		void Act()
		{
			const int32 Kind = Random.RandRange(0, 99);
			if (Kind < 60) Request();
			else if (Kind < 72)
			{
				const auto Open = Calls.FilterByPredicate([](const auto& Call){ return !Call->Replies && Call->Ticket; });
				if (Open.IsEmpty()) return;
				const auto Call = Open[Random.RandRange(0, Open.Num() - 1)];
				Call->bCancelled = true;
				Check(TEXT("an open request can be cancelled once"), Resolver->Cancel(Call->Ticket) && !Resolver->Cancel(Call->Ticket));
			}
			else if (Kind < 80) Release(Scope());
			else if (Kind < 86)
			{
				const FName Name = Scope();
				const int32 Limit = Random.RandRange(0, 3);
				if (Resolver->ConfigureScope(Name, Limit, 0)) Capacity.Add(Name, Limit);
			}
			else if (Kind < 92 && Own.Num()) Resolver->SetPinned(Scope(), Own[Random.RandRange(0, Own.Num() - 1)], Random.RandRange(0, 1) != 0);
			else if (Kind < 96 && Own.Num())
			{
				const FName Name = Scope();
				const auto& Path = Own[Random.RandRange(0, Own.Num() - 1)];
				Resolver->Evict(Name, Path);
				Check(TEXT("an evicted asset is gone from its scope"), !Resolver->FindCached(Name, Path));
			}
		}

		bool Tick()
		{
			if (bFailed) return true;
			if (Frame++ < Frames)
			{
				for (int32 I = Random.RandRange(0, 5); I > 0; --I) Act();
				if (!Random.RandRange(0, 24)) CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				for (const auto& Pair : Capacity)
				{
					const auto Stats = Resolver->GetCacheStats(Pair.Key);
					Check(TEXT("a scope respects its capacity"), !Pair.Value || Stats.Entries <= FMath::Max(Pair.Value, Stats.Pinned));
				}
				return false;
			}
			if (Calls.ContainsByPredicate([](const auto& Call){ return !Call->Replies; }) && Frame < Frames + 600) return false;
			for (const auto& Call : Calls) Check(TEXT("every request was answered"), Call->Replies == 1);

			// The player leaves while requests are open. They answer once and nothing stays loaded.
			for (int32 I = 0; I < 20; ++I) Request();
			for (const auto& Call : Calls) if (!Call->Replies) Call->bCancelled = true;
			Depth = 100;
			Game.Reset();
			for (const auto& Call : Calls) Check(TEXT("shutdown answers what is open"), Call->Replies == 1);
			FlushAsyncLoading();
			// The editor keeps every loaded asset through this flag. A game does not.
			for (const auto& Path : Own)
				if (auto* Asset = Path.ResolveObject()) Asset->ClearFlags(RF_Standalone);
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			for (const auto& Path : Own) Check(TEXT("nothing keeps a released asset loaded"), !Path.ResolveObject());
			Test.AddInfo(FString::Printf(TEXT("%d requests over %d assets in %d frames."), Calls.Num(), Own.Num(), Frame));
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressAssetsTest, "UnrealExtendedSQL.Stress.Assets.RandomRequests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressAssetsTest::RunTest(const FString&)
{
	const auto History = MakeShared<ESQL::StressAssets::FHistory>(*this);
	if (!TestNotNull(TEXT("Resolver"), History->Resolver)) return false;
	AddExpectedMessage(TEXT("SkipPackage: /Engine/ArtTools/Missing"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1, false);
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("random asset history"), [History]{ return History->Tick(); }, 60.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressAssetsOrderTest, "UnrealExtendedSQL.Stress.Assets.EvictionOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressAssetsOrderTest::RunTest(const FString&)
{
	const auto Game = MakeShared<EFTest::FScopedGameInstance>();
	auto* Resolver = Game->GetSubsystem<UESQLAssetSubsystem>();
	if (!TestNotNull(TEXT("Resolver"), Resolver)) return false;
	TArray<FESQLValue> Values;
	TArray<FSoftObjectPath> Paths;
	for (TObjectIterator<UClass> It; It && Paths.Num() < 400; ++It)
		if (It->HasAnyClassFlags(CLASS_Native) && !It->HasAnyClassFlags(CLASS_Deprecated | CLASS_NewerVersionExists))
			Values.Add(FESQLValue::Text(Paths.Add_GetRef(FSoftObjectPath(*It)).ToString()));
	FESQLAssetOptions Options;
	Options.Scope = TEXT("icons");
	Options.bClassReference = true;
	const auto Loaded = MakeShared<bool>(false);
	Resolver->Preload(Values, Options, [Loaded](const TArray<FESQLLoadedAsset>&, const FEFResult& Result){ *Loaded = Result.IsSuccess(); });
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("native classes"), [Loaded]{ return *Loaded; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Game, Resolver, Paths]
	{
		const int32 Seed = ESQL::StressAssets::Argument(TEXT("ESQLSeed="), 20261223);
		const FName Scope = TEXT("icons");
		FRandomStream Random(Seed);
		// Oldest first. The preload used them in the order of its values.
		TArray<FSoftObjectPath> Order = Paths;
		TSet<FSoftObjectPath> Pinned;
		const auto Touch = [&](const FSoftObjectPath& Path)
		{
			const bool bKept = Resolver->FindCached(Scope, Path) != nullptr;
			if (bKept && Order.Remove(Path)) Order.Add(Path);
			return bKept;
		};
		for (int32 Step = 0; Step < 120; ++Step)
		{
			for (int32 I = Random.RandRange(0, 20); I > 0; --I) Touch(Paths[Random.RandRange(0, Paths.Num() - 1)]);
			const FSoftObjectPath Path = Paths[Random.RandRange(0, Paths.Num() - 1)];
			if (Order.Contains(Path))
			{
				const bool bPin = Pinned.Num() < 20 && Random.RandRange(0, 1) != 0;
				Touch(Path);
				Resolver->SetPinned(Scope, Path, bPin);
				if (bPin) Pinned.Add(Path);
				else Pinned.Remove(Path);
			}
			const int32 Capacity = FMath::Max(1, Order.Num() - Random.RandRange(0, 5));
			Resolver->ConfigureScope(Scope, Capacity, 0);
			for (int32 I = 0; Order.Num() > Capacity && I < Order.Num();)
				if (Pinned.Contains(Order[I])) ++I;
				else Order.RemoveAt(I);
			const TSet<FSoftObjectPath> Want(Order);
			int32 Wrong = Resolver->GetCacheStats(Scope).Entries != Want.Num();
			// Looking an entry up is a use, so this also puts the survivors in the order of Paths.
			for (const auto& Each : Paths) Wrong += Touch(Each) != Want.Contains(Each);
			if (!TestEqual(FString::Printf(TEXT("Seed %d, step %d: the least recently used entries leave first"), Seed, Step), Wrong, 0)) return;
		}
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressAssetsMovedTest, "UnrealExtendedSQL.Stress.Assets.MovedAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressAssetsMovedTest::RunTest(const FString&)
{
	// A renamed asset leaves a redirector behind, and rows keep the old path until somebody repairs them.
	const TStrongObjectPtr<UPackage> Package(CreatePackage(TEXT("/Temp/ESQLStressMoved")));
	const TStrongObjectPtr<UObjectRedirector> Old(NewObject<UObjectRedirector>(Package.Get(), TEXT("Item"), RF_Public));
	Old->DestinationObject = UESQLAssetSubsystem::StaticClass();
	const FSoftObjectPath Path(Old.Get());
	const auto Game = MakeShared<EFTest::FScopedGameInstance>();
	auto* Resolver = Game->GetSubsystem<UESQLAssetSubsystem>();
	if (!TestNotNull(TEXT("Resolver"), Resolver)) return false;
	FESQLAssetOptions Options;
	Options.Scope = TEXT("moved");
	Options.bClassReference = true;
	Options.ExpectedClass = UGameInstanceSubsystem::StaticClass();
	const auto Replies = MakeShared<int32>(0);
	Resolver->Request(FESQLValue::Text(Path.ToString()), Options, [this, Replies](const TArray<FESQLLoadedAsset>& Fields, const FEFResult& Result)
	{
		++*Replies;
		TestTrue(TEXT("The old path finds the asset at its new place"), Result.IsSuccess() && Fields.Num() == 1 &&
			Fields[0].Object == UESQLAssetSubsystem::StaticClass() && Fields[0].AssetClass.Get() == UESQLAssetSubsystem::StaticClass());
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("moved asset"), [Replies]{ return *Replies > 0; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Game, Resolver, Path, Package, Old]
	{
		TestTrue(TEXT("And its scope keeps it under the path that the row holds"), Resolver->FindCached(TEXT("moved"), Path) == UESQLAssetSubsystem::StaticClass());
	}));
	return true;
}

#endif
