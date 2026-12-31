// Copyright Moon Punch Games. All Rights Reserved.

#include "Motion/EAnimPages.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
#include "Assets/EFAssetLoadSubsystem.h"
#include "Engine/World.h"
#include "Testing/EFTestHelpers.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEAnimPageTests, "UnrealExtendedAnimation.Motion.PageLifetimes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::EngineFilter)

bool FEAnimPageTests::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UEAnimRigBinding> Rig(NewObject<UEAnimRigBinding>());
	TStrongObjectPtr<UEAnimMotionBank> Bank(NewObject<UEAnimMotionBank>());
	TStrongObjectPtr<UEAnimPageSet> Set(NewObject<UEAnimPageSet>());
	TArray<TStrongObjectPtr<UEAnimMotionPage>> Assets;
	auto Factory = [&Assets](FName, int32)
	{
		Assets.Emplace(NewObject<UEAnimMotionPage>());
		return Assets.Last().Get();
	};
	FString Error;
	if (!FEAnimMotion::MakeFixture(*Rig, *Bank, true, Error) || !Set->Build(Bank.Get(), Factory, Error))
	{
		AddError(Error);
		return false;
	}
	const TArray<FEAnimPageRead> Split = {{TEXT("move"), 15.5 / 60}};
	TestTrue(TEXT("Page manifest validates"), Set->Validate(Error));
	const TArray<FEAnimPageRead> Blend = {{TEXT("move"), 15.5 / 60}, {TEXT("reach"), 0.1}};
	const int64 PerPage = 4LL * Set->Tables.FindChecked(TEXT("move")).Pages[0].Bytes;
	auto Pool = MakeShared<FEAnimPagePool>(Set.Get(), 1, 2 * PerPage);
	TestTrue(TEXT("Reject entire blend if it cannot fit"), Pool->Reserve(Blend, Error) == 0 && Pool->BytesInUse() == 0);
	uint64 Lease = Pool->Reserve(Split, Error);
	if (!TestTrue(TEXT("Both pages stage on a cache hit"), Lease && Pool->Count(EEAnimPageState::Loaded) == 2)) return false;
	TArray<FEAnimPageRead> Repeated;
	Repeated.Init(Split[0], 1000);
	const uint64 Second = Pool->Reserve(Repeated, Error);
	TestTrue(TEXT("Shared readers count the same payload once"), Second && Pool->BytesInUse() == 2 * PerPage);
	TArray<FEAnimPageUpload> Uploads;
	TArray<uint64> Mapped;
	Pool->CollectUploads(Uploads);
	if (!TestEqual(TEXT("One upload per page"), Uploads.Num(), 2)) return false;
	TestTrue(TEXT("No read until both complete"), Pool->FinishUpload(Uploads[1].Ticket, true) && !Pool->Resolve(Lease, Mapped));
	TestTrue(TEXT("Publish both"), Pool->FinishUpload(Uploads[0].Ticket, true) && Pool->Resolve(Lease, Mapped) &&
		Pool->ResolveKey(Lease, TEXT("move"), 1) != 0);
	TestTrue(TEXT("All clocks in the second lease resolve to two pages"),
		Pool->Resolve(Second, Mapped) && Mapped.Num() == 2 && Mapped[0] != Mapped[1]);
	Pool->Release(Lease);
	Pool->Release(Lease);
	TestTrue(TEXT("Other reader still valid"), Pool->Resolve(Second, Mapped));
	Pool->Release(Second);
	TestTrue(TEXT("Released all readers"), !Pool->Resolve(Second, Mapped) && !Pool->BytesInUse());

	Lease = Pool->Reserve(Split, Error);
	Pool->CollectUploads(Uploads);
	if (!TestEqual(TEXT("Restaged"), Uploads.Num(), 2)) return false;
	Pool->Release(Lease);
	TestTrue(TEXT("Cancellation leaves both destinations reserved"), Pool->Count(EEAnimPageState::Retiring) == 2 &&
		Pool->Reserve(Split, Error) == 0);
	for (const auto& Upload : Uploads) TestFalse(TEXT("Late cancelled upload discarded"), Pool->FinishUpload(Upload.Ticket, true));
	TestTrue(TEXT("Completion frees unreferenced slots"), Pool->BytesInUse() == 0);

	Lease = Pool->Reserve(Split, Error);
	Pool->CollectUploads(Uploads);
	Bank->Takes[0].DerivedKey += TEXT("_repack");
	TestFalse(TEXT("Repack invalidates the visual page set"), Set->Validate(Error));
	for (const auto& Upload : Uploads) TestFalse(TEXT("Old bank revision cannot publish"), Pool->FinishUpload(Upload.Ticket, true));
	TestFalse(TEXT("No stale selection"), Pool->Resolve(Lease, Mapped));
	Pool->Release(Lease);
	TestTrue(TEXT("Stale manifest refuses request"), Pool->Reserve(Split, Error) == 0);
	Bank->Takes[0].DerivedKey = Set->Tables.FindChecked(TEXT("move")).DerivedKey;

	Lease = Pool->Reserve(Split, Error);
	Pool->CollectUploads(Uploads);
	Pool->Invalidate();
	for (const auto& Upload : Uploads) TestFalse(TEXT("World teardown invalidates completions"), Pool->FinishUpload(Upload.Ticket, true));
	Pool->Release(Lease);
	TestTrue(TEXT("Retired world cannot issue reads"), !Pool->BytesInUse() && !Pool->Reserve(Split, Error));

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 9)
	// An invalid subobject allows a deterministic cold request without touching the filesystem.
	{
		EFTest::FScopedGameInstance Game;
		auto* Loader = Game.GetSubsystem<UEFAssetLoadSubsystem>();
		auto* World = Game.GetWorld();
		if (!TestTrue(TEXT("Page loading world and service"), World && Loader)) return false;
		World->SetGameInstance(Game.Get());
		const auto Initial = Loader->GetAssetSnapshot();
		auto Stream = MakeShared<FEAnimPagePool>(Set.Get(), 3, 2 * PerPage, World);
		auto& Ref = Set->Tables.FindChecked(TEXT("move")).Pages[0];
		const auto Original = Ref.Asset;
		const TArray<FEAnimPageRead> First{{TEXT("move"), 0.0}};
		const TSoftObjectPtr<UEAnimMotionPage> Missing(FSoftObjectPath(TEXT("/Engine/Transient.Page:Absent")));
		Ref.Asset = Missing;
		const uint64 Old = Stream->Reserve(First, Error);
		TestTrue(TEXT("A cold page uses Foundation"), Old && Stream->Count(EEAnimPageState::Requested) == 1 &&
			Loader->GetAssetSnapshot().PendingRequests == Initial.PendingRequests + 1);
		Ref.Asset = Original;
		const uint64 Fresh = Stream->Reserve(First, Error);
		Loader->PumpForTests();
		Stream->CollectUploads(Uploads);
		if (!TestTrue(TEXT("Refresh retains only the new revision for upload"), Fresh && Uploads.Num() == 1 &&
			Stream->Count(EEAnimPageState::Failed) == 1 && Stream->FinishUpload(Uploads[0].Ticket, true))) return false;
		TestTrue(TEXT("Only refreshed keys are published"), !Stream->Resolve(Old, Mapped) && Stream->Resolve(Fresh, Mapped));
		Stream->Release(Old);
		Stream->Release(Fresh);

		Ref.Asset = Missing;
		const uint64 Last = Stream->Reserve(First, Error);
		Stream->Invalidate();
		Stream->Release(Last);
		Ref.Asset = Original;
		Loader->PumpForTests();
		const auto Final = Loader->GetAssetSnapshot();
		TestTrue(TEXT("Retiring a world cancels outstanding page reads"), Last && !Stream->BytesInUse() &&
			Initial.PendingRequests == Final.PendingRequests && Initial.ActiveLeases == Final.ActiveLeases);
	}
#endif
	auto OtherWorld = MakeShared<FEAnimPagePool>(Set.Get(), 2, 2 * PerPage);
	Assets[0]->Pixels.Texels[0].A = FFloat16(0.f);
	TestFalse(TEXT("Corrupt client payload rejected"), Assets[0]->Validate(Error));
	Lease = OtherWorld->Reserve(Split, Error);
	TestTrue(TEXT("Corrupt page not published"), Lease && OtherWorld->Count(EEAnimPageState::Failed) == 1 && !OtherWorld->Resolve(Lease, Mapped));
	OtherWorld->Release(Lease);
	return true;
}

#endif
