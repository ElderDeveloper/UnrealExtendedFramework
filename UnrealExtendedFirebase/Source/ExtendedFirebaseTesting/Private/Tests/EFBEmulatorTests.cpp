// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#include "Async/EFAsyncActionBase.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "Core/EFBAdminClient.h"
#include "EFBAppSubsystem.h"
#include "EFBAuthSubsystem.h"
#include "EFBDatabaseSubsystem.h"
#include "EFBEmulator.h"
#include "EFBFirestoreSubsystem.h"
#include "EFBFunctionsSubsystem.h"
#include "EFBJwtDecode.h"
#include "EFBPlatformProvider.h"
#include "EFBSettings.h"
#include "EFBStorageSubsystem.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformProcess.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "Misc/CommandLine.h"
#include "Misc/Guid.h"
#include "Platform/EFPlatformSettings.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Testing/EFTestHelpers.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

#ifndef WITH_EXTENDEDFIREBASE_SDK
#define WITH_EXTENDEDFIREBASE_SDK 0
#endif

namespace EFBEmulatorTestPrivate
{
	static bool IsEmulatorSuiteRequested()
	{
		return FParse::Param(FCommandLine::Get(), TEXT("FirebaseRunEmulatorTests"));
	}

	/** Pumps Unreal's game-thread task graph, HTTP manager, and core ticker until Predicate returns true or TimeoutSeconds elapses. */
	static bool WaitForCondition(TFunctionRef<bool()> Predicate, double TimeoutSeconds = 15.0)
	{
		const double Start = FPlatformTime::Seconds();
		while (!Predicate())
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FHttpModule::Get().GetHttpManager().Tick(0.02f);
			FTSTicker::GetCoreTicker().Tick(0.02f);
			if (FPlatformTime::Seconds() - Start >= TimeoutSeconds)
			{
				return false;
			}
			FPlatformProcess::Sleep(0.01f);
		}
		return true;
	}

	static FEFBAppOptions MakeEmulatorAppOptions()
	{
		FEFBAppOptions Opts;
		Opts.ProjectId = TEXT("demo-efb-tests");
		Opts.AppId = TEXT("1:123456789:web:demoefbtests01");
		Opts.ApiKey = TEXT("AIzaSyDemoEmulatorKeyOnly");
		Opts.DatabaseUrl = TEXT("http://127.0.0.1:9000/?ns=demo-efb-tests-default-rtdb");
		Opts.StorageBucket = TEXT("demo-efb-tests.appspot.com");
		Opts.MessagingSenderId = TEXT("123456789");
		Opts.ProjectNumber = TEXT("123456789");
		return Opts;
	}

	static FEFBEmulatorConfig MakeEmulatorConfig()
	{
		FEFBEmulatorConfig Cfg;
		Cfg.bEnabled = true;
		Cfg.Host = TEXT("127.0.0.1");
		Cfg.AuthPort = 9099;
		Cfg.FirestorePort = 8080;
		Cfg.DatabasePort = 9000;
		Cfg.StoragePort = 9199;
		Cfg.FunctionsPort = 5001;
		return Cfg;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBEmulatorRestSuiteTest,
	"UnrealExtendedFirebase.Emulator.RestFullRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBEmulatorRestSuiteTest::RunTest(const FString&)
{
	if (!EFBEmulatorTestPrivate::IsEmulatorSuiteRequested())
	{
		AddInfo(TEXT("Skipped UnrealExtendedFirebase.Emulator.RestFullRoundTrip (pass -FirebaseRunEmulatorTests with local emulators running)."));
		return true;
	}

	const bool bOrigPersist = UEFBSettings::Get()->bPersistRestSession;
	const bool bOrigEnablePlat = UEFBSettings::Get()->bEnablePlatformProvider;
	const bool bOrigCloud = UEFBSettings::Get()->bEnableCloudStorageFeature;
	const bool bOrigStats = UEFBSettings::Get()->bEnableStatsFeature;
	const bool bOrigBoards = UEFBSettings::Get()->bEnableLeaderboardsFeature;
	const bool bOrigAch = UEFBSettings::Get()->bEnableAchievementsFeature;
	const bool bOrigPres = UEFBSettings::Get()->bEnablePresenceFeature;
	const EEFBLeaderboardWritePath OrigBoardPath = UEFBSettings::Get()->LeaderboardWritePath;
	const bool bOrigLocalFallback = UEFPlatformSettings::Get()->bLocalFallbackInEditor;

	if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
	{
		S->bPersistRestSession = false;
		S->bEnablePlatformProvider = true;
		S->bEnableCloudStorageFeature = true;
		S->bEnableStatsFeature = true;
		S->bEnableLeaderboardsFeature = true;
		S->bEnableAchievementsFeature = true;
		S->bEnablePresenceFeature = true;
		S->LeaderboardWritePath = EEFBLeaderboardWritePath::Direct;
	}
	GetMutableDefault<UEFPlatformSettings>()->bLocalFallbackInEditor = false;

	// Save's Blueprint actions need a world for activation and cancellation.
	auto TestGame = MakeUnique<EFTest::FScopedGameInstance>();
	UGameInstance* GI = TestGame->Get();

	const FEFBAppOptions Opts = EFBEmulatorTestPrivate::MakeEmulatorAppOptions();
	const FEFBEmulatorConfig EmuCfg = EFBEmulatorTestPrivate::MakeEmulatorConfig();

	UEFBAppSubsystem* App = GI->GetSubsystem<UEFBAppSubsystem>();
	App->ConfigureForTesting(Opts, nullptr, EEFBActiveBackend::Rest, EmuCfg);

	UEFBAuthSubsystem* Auth = GI->GetSubsystem<UEFBAuthSubsystem>();
	UEFBFirestoreSubsystem* Firestore = GI->GetSubsystem<UEFBFirestoreSubsystem>();
	UEFBDatabaseSubsystem* Database = GI->GetSubsystem<UEFBDatabaseSubsystem>();
	UEFBStorageSubsystem* Storage = GI->GetSubsystem<UEFBStorageSubsystem>();
	UEFPlatformSubsystem* Platform = GI->GetSubsystem<UEFPlatformSubsystem>();

	// 1. Auth: Anonymous sign-in against Auth emulator (9099) + Admin verification of unsigned emulator token (§16.2)
	bool bSignedIn = false;
	FEFBError SignInErr;
	FEFBUser SignedUser;
	Auth->SignInAnonymously([&](const FEFBError& Err, const FEFBUser& User) { SignInErr = Err; SignedUser = User; bSignedIn = true; });
	TestTrue(TEXT("Emulator Auth SignInAnonymously completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSignedIn; }));
	TestTrue(TEXT("Emulator Auth SignInAnonymously succeeded"), SignInErr.IsOk() && !SignedUser.Uid.IsEmpty());

	bool bGotToken = false;
	FString ClientIdToken;
	Auth->GetIdToken(false, [&](const FEFBError& Err, const FString& Tok) { if (Err.IsOk()) ClientIdToken = Tok; bGotToken = true; });
	TestTrue(TEXT("Emulator Auth GetIdToken completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bGotToken; }));
	TestFalse(TEXT("Emulator ID token non-empty"), ClientIdToken.IsEmpty());

	// Admin client in emulator mode verifies unsigned emulator token & reads Firestore
	FEFBAdminClientConfig AdminCfg;
	AdminCfg.ProjectId = Opts.ProjectId;
	AdminCfg.DatabaseUrl = Opts.DatabaseUrl;
	AdminCfg.StorageBucket = Opts.StorageBucket;
	AdminCfg.EmulatorConfig = EmuCfg;
	AdminCfg.Credential.ResolvedSource = EEFBAdminCredentialSource::Emulator;
	AdminCfg.Credential.bEmulator = true;
	AdminCfg.Credential.ProjectId = Opts.ProjectId;
	TSharedRef<FEFBAdminClient> AdminClient = FEFBAdminClient::Create(AdminCfg);

	bool bVerified = false;
	FEFBError VerifyErr;
	FEFBVerifiedIdToken VerifiedTok;
	AdminClient->Auth().VerifyIdToken(ClientIdToken, false, [&](const FEFBError& Err, const FEFBVerifiedIdToken& Tok)
	{
		VerifyErr = Err;
		VerifiedTok = Tok;
		bVerified = true;
	});
	TestTrue(TEXT("Admin VerifyIdToken completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bVerified; }));
	if (!VerifyErr.IsOk())
	{
		FEFBDecodedJwt DebugDecoded;
		const bool bDecOk = EFBJwtDecode::DecodeUnverified(ClientIdToken, DebugDecoded);
		AddError(FString::Printf(TEXT("Admin VerifyIdToken failed: %s (decoded=%d alg=%s iss=%s sub=%s iat=%lld exp=%lld now=%lld)"),
			*VerifyErr.ToString(), bDecOk ? 1 : 0, *DebugDecoded.Algorithm, *DebugDecoded.Issuer, *DebugDecoded.Subject,
			DebugDecoded.IssuedAt, DebugDecoded.ExpiresAt, FDateTime::UtcNow().ToUnixTimestamp()));
	}
	TestTrue(TEXT("Admin verified unsigned emulator ID token"), VerifyErr.IsOk() && VerifiedTok.Uid == SignedUser.Uid);

	// 1b. Admin CreateCustomToken -> Client SignInWithCustomToken -> Admin VerifyIdToken round-trip (§16.2)
	{
		bool bMintedCustom = false;
		FString CustomTok;
		FEFBError MintErr;
		const FString CustomUid = TEXT("emu-custom-") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8);
		AdminClient->Auth().CreateCustomToken(CustomUid, TEXT("{\"role\":\"emu_tester\"}"), [&](const FEFBError& Err, const FString& Tok)
		{
			MintErr = Err;
			CustomTok = Tok;
			bMintedCustom = true;
		});
		TestTrue(TEXT("Admin CreateCustomToken completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bMintedCustom; }));
		TestTrue(TEXT("Admin CreateCustomToken succeeded"), MintErr.IsOk() && !CustomTok.IsEmpty());

		bool bCustomSignedIn = false;
		FEFBError CustomSignInErr;
		FEFBUser CustomUser;
		Auth->SignInWithCustomToken(CustomTok, [&](const FEFBError& Err, const FEFBUser& U)
		{
			CustomSignInErr = Err;
			CustomUser = U;
			bCustomSignedIn = true;
		});
		TestTrue(TEXT("Client SignInWithCustomToken completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bCustomSignedIn; }));
		TestTrue(TEXT("Client SignInWithCustomToken succeeded"), CustomSignInErr.IsOk() && CustomUser.Uid == CustomUid);

		bool bGotCustomIdTok = false;
		FString CustomIdTok;
		Auth->GetIdToken(false, [&](const FEFBError& Err, const FString& T) { if (Err.IsOk()) CustomIdTok = T; bGotCustomIdTok = true; });
		TestTrue(TEXT("Custom user GetIdToken completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bGotCustomIdTok; }));

		bool bCustomVerified = false;
		FEFBVerifiedIdToken CustomVerifiedTok;
		AdminClient->Auth().VerifyIdToken(CustomIdTok, false, [&](const FEFBError& Err, const FEFBVerifiedIdToken& V)
		{
			if (Err.IsOk()) CustomVerifiedTok = V;
			bCustomVerified = true;
		});
		TestTrue(TEXT("Admin VerifyIdToken on custom user completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bCustomVerified; }));
		TestEqual(TEXT("Admin VerifyIdToken matched custom UID"), CustomVerifiedTok.Uid, CustomUid);

		// Keep SignedUser updated to the currently authenticated custom user for subsequent rules-enforced tests
		SignedUser = CustomUser;
	}

	// 2. Firestore: Allowed owner write -> Admin read back -> Denied write returns PermissionDenied (§14, §16.2)
	const FString PlayerPath = TEXT("players/") + SignedUser.Uid;
	bool bSetDocDone = false;
	FEFBError SetDocErr;
	TMap<FString, FEFBValue> PlayerFields;
	PlayerFields.Add(TEXT("hero"), FEFBValue::MakeString(TEXT("EmulatorKnight")));
	PlayerFields.Add(TEXT("score"), FEFBValue::MakeInt64(100));
	Firestore->SetDocument(PlayerPath, PlayerFields, [&](const FEFBError& Err) { SetDocErr = Err; bSetDocDone = true; });
	TestTrue(TEXT("Firestore SetDocument completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSetDocDone; }));
	TestTrue(TEXT("Firestore SetDocument allowed by rules"), SetDocErr.IsOk());

	bool bAdminReadDone = false;
	FEFBDocument AdminDoc;
	AdminClient->Firestore().GetDocument(PlayerPath, [&](const FEFBError& Err, const FEFBDocument& Doc)
	{
		if (Err.IsOk()) AdminDoc = Doc;
		bAdminReadDone = true;
	});
	TestTrue(TEXT("Admin Firestore GetDocument completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bAdminReadDone; }));
	TestEqual(TEXT("Admin read client-written Firestore field"), AdminDoc.GetField(TEXT("hero")).AsString(), TEXT("EmulatorKnight"));

	// Denied write against shipped firestore.rules -> PermissionDenied!
	bool bDeniedDone = false;
	FEFBError DeniedErr;
	Firestore->SetDocument(TEXT("secrets/not_allowed"), {{ TEXT("x"), FEFBValue::MakeInt64(1) }}, [&](const FEFBError& Err)
	{
		DeniedErr = Err;
		bDeniedDone = true;
	});
	TestTrue(TEXT("Denied Firestore write completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bDeniedDone; }));
	TestTrue(TEXT("Denied Firestore write returned PermissionDenied"), DeniedErr.HasCode(EFBResultCodes::PermissionDenied));

	// Firestore Transaction under REST
	bool bTxDone = false;
	FEFBError TxErr;
	Firestore->RunTransaction({ PlayerPath },
		[PlayerPath](const TMap<FString, FEFBDocument>& Reads, FEFBWriteBatch& OutWrites) -> FEFBError
		{
			const int64 Cur = Reads.Contains(PlayerPath) ? Reads[PlayerPath].GetField(TEXT("score")).AsInt64(0) : 0;
			FEFBWriteOptions WOpts;
			WOpts.bMerge = true;
			OutWrites.Set(PlayerPath, {{ TEXT("score"), FEFBValue::MakeInt64(Cur + 25) }}, WOpts);
			return FEFBError::Ok(EEFBService::Firestore);
		},
		[&](const FEFBError& Err) { TxErr = Err; bTxDone = true; });
	TestTrue(TEXT("Firestore REST RunTransaction completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bTxDone; }));
	TestTrue(TEXT("Firestore REST RunTransaction succeeded"), TxErr.IsOk());

	// 2b. Firestore concurrent contention RunTransaction (2 simultaneous Admin transactions on same doc -> ABORTED retry preserves both increments)
	{
		bool bTxA = false, bTxB = false;
		FEFBError ErrA, ErrB;
		AdminClient->Firestore().RunTransaction({ PlayerPath },
			[PlayerPath](const TArray<FEFBDocument>& Reads, FEFBWriteBatch& OutWrites, FEFBError&) -> bool
			{
				const int64 Cur = Reads.Num() > 0 ? Reads[0].GetField(TEXT("score")).AsInt64(0) : 0;
				FEFBWriteOptions WOpts; WOpts.bMerge = true;
				OutWrites.Set(PlayerPath, {{ TEXT("score"), FEFBValue::MakeInt64(Cur + 10) }}, WOpts);
				return true;
			},
			[&](const FEFBError& E) { ErrA = E; bTxA = true; });
		AdminClient->Firestore().RunTransaction({ PlayerPath },
			[PlayerPath](const TArray<FEFBDocument>& Reads, FEFBWriteBatch& OutWrites, FEFBError&) -> bool
			{
				const int64 Cur = Reads.Num() > 0 ? Reads[0].GetField(TEXT("score")).AsInt64(0) : 0;
				FEFBWriteOptions WOpts; WOpts.bMerge = true;
				OutWrites.Set(PlayerPath, {{ TEXT("score"), FEFBValue::MakeInt64(Cur + 20) }}, WOpts);
				return true;
			},
			[&](const FEFBError& E) { ErrB = E; bTxB = true; });
		TestTrue(TEXT("Concurrent Admin transactions completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bTxA && bTxB; }, 20.0));
		if (!ErrA.IsOk() || !ErrB.IsOk())
		{
			AddError(FString::Printf(TEXT("Concurrent Admin tx errors: ErrA=[%s] ErrB=[%s]"), *ErrA.ToString(), *ErrB.ToString()));
		}
		TestTrue(TEXT("Concurrent Admin transactions both succeeded"), ErrA.IsOk() && ErrB.IsOk());

		bool bVerifyScoreDone = false;
		int64 FinalScore = 0;
		AdminClient->Firestore().GetDocument(PlayerPath, [&](const FEFBError& E, const FEFBDocument& D)
		{
			if (E.IsOk()) FinalScore = D.GetField(TEXT("score")).AsInt64(0);
			bVerifyScoreDone = true;
		});
		TestTrue(TEXT("Final contended score read completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bVerifyScoreDone; }));
		TestEqual(TEXT("Contended transactions preserved both increments (125 + 10 + 20 = 155)"), FinalScore, 155LL);
	}

	// 3. Realtime Database: Write, Read, ETag CAS Transaction & SSE Listener (§16.2)
	const FString DbPath = TEXT("userData/") + SignedUser.Uid + TEXT("/counter");
	bool bDbSetDone = false;
	FEFBError DbSetErr;
	Database->SetValue(DbPath, FEFBValue::MakeInt64(10), [&](const FEFBError& Err) { DbSetErr = Err; bDbSetDone = true; });
	TestTrue(TEXT("RTDB SetValue completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bDbSetDone; }));
	if (!DbSetErr.IsOk())
	{
		AddError(FString::Printf(TEXT("RTDB SetValue failed: %s"), *DbSetErr.ToString()));
	}
	TestTrue(TEXT("RTDB SetValue succeeded"), DbSetErr.IsOk());

	// Verify RTDB SSE streaming listener receives initial value + live update
	bool bSseReceivedInitial = false;
	bool bSseReceivedUpdated = false;
	FEFBListenerHandle SseHandle = Database->ListenToPath(GI, DbPath, [&](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap)
	{
		if (Err.IsOk())
		{
			if (Snap.Value.AsInt64(-1) == 10) bSseReceivedInitial = true;
			if (Snap.Value.AsInt64(-1) == 15) bSseReceivedUpdated = true;
		}
	});
	TestTrue(TEXT("RTDB SSE listener received initial value (10)"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSseReceivedInitial; }, 10.0));

	bool bDbTxDone = false;
	FEFBError DbTxErr;
	FEFBDatabaseSnapshot DbTxSnap;
	Database->RunTransaction(DbPath, [](const FEFBValue& Current, FEFBValue& OutNext)
	{
		OutNext = FEFBValue::MakeInt64(Current.AsInt64(0) + 5);
		return true;
	}, [&](const FEFBError& Err, const FEFBDatabaseSnapshot& Snap) { DbTxErr = Err; DbTxSnap = Snap; bDbTxDone = true; });
	TestTrue(TEXT("RTDB ETag Transaction completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bDbTxDone; }));
	TestTrue(TEXT("RTDB ETag Transaction succeeded (10 + 5 = 15)"), DbTxErr.IsOk() && DbTxSnap.Value.AsInt64(0) == 15);
	TestTrue(TEXT("RTDB SSE listener received live transaction update (15)"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSseReceivedUpdated; }, 10.0));
	SseHandle.Remove();

	// 4. Platform Provider end-to-end against real emulators & shipped rules (Stats, Achievements, Leaderboards, CloudStorage, Presence)
	TestEqual(TEXT("Platform routes Stats to Firebase"), Platform->GetProviderName(EEFPlatformFeature::Stats), FName(TEXT("Firebase")));

	bool bStatSetDone = false;
	FEFResult StatSetRes;
	Platform->UpdateStat(TEXT("wins"), 7, EEFStatUpdateMode::Set, [&](const FEFResult& R) { StatSetRes = R; bStatSetDone = true; });
	TestTrue(TEXT("Platform UpdateStat completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bStatSetDone; }));
	TestTrue(TEXT("Platform UpdateStat succeeded"), StatSetRes.IsSuccess());

	bool bStatQueryDone = false;
	TArray<FEFStatValue> QueriedStats;
	Platform->QueryStats({ TEXT("wins") }, [&](const FEFResult& R, const TArray<FEFStatValue>& S) { if (R.IsSuccess()) QueriedStats = S; bStatQueryDone = true; });
	TestTrue(TEXT("Platform QueryStats completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bStatQueryDone; }));
	TestTrue(TEXT("Platform QueryStats returned wins == 7"), QueriedStats.Num() == 1 && QueriedStats[0].Value == 7);

	// CloudStorage round-trip via UEFPlatformSubsystem (same path UnrealExtendedSave uses!)
	const TArray<uint8> SavePayload = { 0x45, 0x46, 0x42, 0x53, 0x41, 0x56 };
	bool bCloudWriteDone = false;
	FEFResult CloudWriteRes;
	Platform->WriteCloudFile(TEXT("emu_slot.sav"), SavePayload, [&](const FEFResult& R) { CloudWriteRes = R; bCloudWriteDone = true; });
	TestTrue(TEXT("Platform WriteCloudFile completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bCloudWriteDone; }));
	TestTrue(TEXT("Platform WriteCloudFile succeeded"), CloudWriteRes.IsSuccess());

	bool bCloudReadDone = false;
	TArray<uint8> CloudReadBytes;
	Platform->ReadCloudFile(TEXT("emu_slot.sav"), [&](const FEFResult& R, const TArray<uint8>& Bytes) { if (R.IsSuccess()) CloudReadBytes = Bytes; bCloudReadDone = true; });
	TestTrue(TEXT("Platform ReadCloudFile completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bCloudReadDone; }));
	TestEqual(TEXT("Platform ReadCloudFile bytes match"), CloudReadBytes, SavePayload);

	// 4b. Storage resumable upload (> 256 KiB = 300 KiB), download, GetMetadata, UpdateMetadata, List, Delete (§16.2)
	{
		const FString LargePath = FString::Printf(TEXT("cloudFiles/%s/large_resumable.bin"), *SignedUser.Uid);
		TArray<uint8> LargePayload;
		LargePayload.SetNumUninitialized(300 * 1024);
		for (int32 i = 0; i < LargePayload.Num(); ++i)
		{
			LargePayload[i] = static_cast<uint8>((i * 31 + 7) & 0xFF);
		}

		bool bLargeUpDone = false;
		FEFBError LargeUpErr;
		FEFBStorageMetadata LargeUpMeta;
		FEFBTransferOptions UpOpts;
		UpOpts.ContentType = TEXT("application/octet-stream");
		Storage->PutBytes(LargePath, LargePayload, [&](const FEFBError& E, const FEFBStorageMetadata& M)
		{
			LargeUpErr = E;
			LargeUpMeta = M;
			bLargeUpDone = true;
		}, UpOpts);
		TestTrue(TEXT("Storage 300 KiB resumable upload completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bLargeUpDone; }, 20.0));
		TestTrue(TEXT("Storage 300 KiB resumable upload succeeded"), LargeUpErr.IsOk() && LargeUpMeta.SizeBytes == LargePayload.Num());

		bool bLargeDownDone = false;
		TArray<uint8> DownloadedLarge;
		Storage->GetBytes(LargePath, [&](const FEFBError& E, const TArray<uint8>& B)
		{
			if (E.IsOk()) DownloadedLarge = B;
			bLargeDownDone = true;
		});
		TestTrue(TEXT("Storage 300 KiB download completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bLargeDownDone; }, 20.0));
		TestEqual(TEXT("Storage 300 KiB download matches uploaded bytes"), DownloadedLarge, LargePayload);

		bool bUpdMetaDone = false;
		FEFBStorageMetadata UpdatedMeta;
		FEFBStorageMetadata PatchMeta;
		PatchMeta.ContentType = TEXT("application/octet-stream");
		PatchMeta.CustomMetadata.Add(TEXT("tier"), TEXT("gold"));
		Storage->UpdateMetadata(LargePath, PatchMeta, [&](const FEFBError& E, const FEFBStorageMetadata& M)
		{
			if (E.IsOk()) UpdatedMeta = M;
			bUpdMetaDone = true;
		});
		TestTrue(TEXT("Storage UpdateMetadata completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bUpdMetaDone; }));
		TestEqual(TEXT("Storage custom metadata updated"), UpdatedMeta.CustomMetadata.FindRef(TEXT("tier")), TEXT("gold"));

		bool bListDone = false;
		FEFBStorageListResult ListRes;
		Storage->List(FString::Printf(TEXT("cloudFiles/%s/"), *SignedUser.Uid), 100, FString(), [&](const FEFBError& E, const FEFBStorageListResult& R)
		{
			if (E.IsOk()) ListRes = R;
			bListDone = true;
		});
		TestTrue(TEXT("Storage List completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bListDone; }));
		const bool bFoundLarge = ListRes.Items.ContainsByPredicate([&](const FEFBStorageItem& It) { return It.FullPath == LargePath; });
		TestTrue(TEXT("Storage List returned large_resumable.bin"), bFoundLarge);

		bool bDelLargeDone = false;
		FEFBError DelLargeErr;
		Storage->DeleteObject(LargePath, [&](const FEFBError& E) { DelLargeErr = E; bDelLargeDone = true; });
		TestTrue(TEXT("Storage DeleteObject completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bDelLargeDone; }));
		TestTrue(TEXT("Storage DeleteObject succeeded"), DelLargeErr.IsOk());
	}

	// 4c. Real UnrealExtendedSave (UESaveSubsystem) cloud sync round-trip when plugin is loaded (§16.2, Phase 6 exit)
	bool bRanSaveChecks = false;
	if (UClass* SaveSubClass = FindObject<UClass>(nullptr, TEXT("/Script/ExtendedSave.ESaveSubsystem")))
	{
		UClass* SaveSettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/ExtendedSave.ESaveSettings"));
		UClass* SaveActionClass = FindObject<UClass>(nullptr, TEXT("/Script/ExtendedSave.ESaveAsyncSaveSlot"));
		UClass* SyncActionClass = FindObject<UClass>(nullptr, TEXT("/Script/ExtendedSave.ESaveAsyncSyncFromCloud"));
		UClass* LoadActionClass = FindObject<UClass>(nullptr, TEXT("/Script/ExtendedSave.ESaveAsyncLoadSlot"));
		UGameInstanceSubsystem* SaveSub = GI->GetSubsystemBase(SaveSubClass);
		if (SaveSub && SaveSettingsClass && SaveActionClass && SyncActionClass && LoadActionClass)
		{
			bRanSaveChecks = true;
			AddInfo(TEXT("Running UnrealExtendedSave upload, cloud sync and load checks."));
			auto InvokeUFunction = [](UObject* Target, UFunction* Fn, TFunctionRef<void(uint8*)> FillParams, TFunctionRef<void(const uint8*)> ReadParams)
			{
				if (!Target || !Fn) return;
				TArray<uint8> Buf;
				Buf.SetNumZeroed(Fn->ParmsSize);
				for (TFieldIterator<FProperty> It(Fn); It; ++It)
				{
					It->InitializeValue_InContainer(Buf.GetData());
				}
				FillParams(Buf.GetData());
				Target->ProcessEvent(Fn, Buf.GetData());
				ReadParams(Buf.GetData());
				for (TFieldIterator<FProperty> It(Fn); It; ++It)
				{
					It->DestroyValue_InContainer(Buf.GetData());
				}
			};
			auto SetObjProp = [](UFunction* Fn, uint8* Buf, const TCHAR* Name, UObject* Val)
			{
				if (FObjectPropertyBase* P = FindFProperty<FObjectPropertyBase>(Fn, Name)) P->SetObjectPropertyValue_InContainer(Buf, Val);
			};
			auto SetStrProp = [](UFunction* Fn, uint8* Buf, const TCHAR* Name, const FString& Val)
			{
				if (FStrProperty* P = FindFProperty<FStrProperty>(Fn, Name)) P->SetPropertyValue_InContainer(Buf, Val);
			};
			auto SetFloatProp = [](UFunction* Fn, uint8* Buf, const TCHAR* Name, float Val)
			{
				if (FFloatProperty* P = FindFProperty<FFloatProperty>(Fn, Name)) P->SetPropertyValue_InContainer(Buf, Val);
			};
			auto ActivateReturnedAction = [](UFunction* Fn, const uint8* Buf)
			{
				if (FObjectPropertyBase* Ret = CastField<FObjectPropertyBase>(Fn->GetReturnProperty()))
				{
					if (UEFAsyncActionBase* Action = Cast<UEFAsyncActionBase>(Ret->GetObjectPropertyValue_InContainer(Buf)))
					{
						Action->Activate();
					}
				}
			};

			UObject* SaveSettingsCdo = SaveSettingsClass->GetDefaultObject();
			FBoolProperty* UploadProp = FindFProperty<FBoolProperty>(SaveSettingsClass, TEXT("bUploadToCloud"));
			const bool bOrigUpload = UploadProp ? UploadProp->GetPropertyValue_InContainer(SaveSettingsCdo) : false;
			if (UploadProp) UploadProp->SetPropertyValue_InContainer(SaveSettingsCdo, true);

			const FString SlotName = TEXT("EfbEmu") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(16);
			// Read the loaded metadata rather than the slot list, which already
			// contains the downloaded entry before LoadGameFromSlot runs.
			auto HasMarker = [SaveSubClass, SaveSub, SlotName]()
			{
				const auto* Active = FindFProperty<FObjectPropertyBase>(SaveSubClass, TEXT("ActiveData"));
				UObject* Data = Active ? Active->GetObjectPropertyValue_InContainer(SaveSub) : nullptr;
				const auto* Info = Data ? FindFProperty<FStructProperty>(Data->GetClass(), TEXT("Info")) : nullptr;
				const auto* Extra = Info ? FindFProperty<FMapProperty>(Info->Struct, TEXT("Extra")) : nullptr;
				if (!Extra || !CastField<FStrProperty>(Extra->KeyProp) || !CastField<FStrProperty>(Extra->ValueProp)) return false;
				const auto* Values = Extra->ContainerPtrToValuePtr<TMap<FString, FString>>(Info->ContainerPtrToValuePtr<void>(Data));
				return Values->FindRef(TEXT("HeroKey")) == SlotName;
			};
			if (UFunction* SetValFn = SaveSubClass->FindFunctionByName(TEXT("SetSlotExtra")))
			{
				InvokeUFunction(SaveSub, SetValFn,
					[&](uint8* Buf) { SetStrProp(SetValFn, Buf, TEXT("Key"), TEXT("HeroKey")); SetStrProp(SetValFn, Buf, TEXT("Value"), SlotName); },
					[](const uint8*) {});
			}
			TestTrue(TEXT("SetSlotExtra stored the test marker"), HasMarker());
			if (UFunction* SaveFn = SaveActionClass->FindFunctionByName(TEXT("SaveGameToSlot")))
			{
				InvokeUFunction(SaveActionClass->GetDefaultObject(), SaveFn,
					[&](uint8* Buf) { SetObjProp(SaveFn, Buf, TEXT("WorldContextObject"), GI); SetStrProp(SaveFn, Buf, TEXT("SlotName"), SlotName); SetStrProp(SaveFn, Buf, TEXT("DisplayName"), TEXT("Emu Save")); SetFloatProp(SaveFn, Buf, TEXT("TimeoutSeconds"), 15.f); },
					[&](const uint8* Buf) { ActivateReturnedAction(SaveFn, Buf); });
			}

			TestTrue(TEXT("UnrealExtendedSave uploaded slot to Firebase Storage emulator"),
				EFBEmulatorTestPrivate::WaitForCondition([&]()
				{
					// A slow list callback can outlive this polling interval.
					const auto Listed = MakeShared<TOptional<bool>>();
					Platform->ListCloudFiles([Listed, SlotName](const FEFResult& R, const TArray<FEFCloudFileInfo>& Files)
					{
						*Listed = R.IsSuccess() && Files.ContainsByPredicate([&](const FEFCloudFileInfo& F) { return F.Name.Contains(SlotName); });
					});
					return EFBEmulatorTestPrivate::WaitForCondition([&]() { return Listed->IsSet(); }, 3.0)
						&& Listed->GetValue();
				}, 15.0));

			if (UFunction* DelFn = SaveSubClass->FindFunctionByName(TEXT("DeleteSlot")))
			{
				InvokeUFunction(SaveSub, DelFn, [&](uint8* Buf) { SetStrProp(DelFn, Buf, TEXT("SlotName"), SlotName); }, [](const uint8*) {});
			}
			if (UFunction* NewGameFn = SaveSubClass->FindFunctionByName(TEXT("StartNewGame")))
			{
				SaveSub->ProcessEvent(NewGameFn, nullptr);
			}
			TestFalse(TEXT("New game discarded the marker"), HasMarker());
			UFunction* ExistsFn = SaveSubClass->FindFunctionByName(TEXT("DoesSlotExist"));
			auto SlotExists = [&]()
			{
				bool bExists = false;
				InvokeUFunction(SaveSub, ExistsFn,
					[&](uint8* Buf) { SetStrProp(ExistsFn, Buf, TEXT("SlotName"), SlotName); },
					[&](const uint8* Buf) { if (FBoolProperty* Ret = CastField<FBoolProperty>(ExistsFn->GetReturnProperty())) bExists = Ret->GetPropertyValue_InContainer(Buf); });
				return bExists;
			};
			TestFalse(TEXT("Local slot removed before cloud sync"), SlotExists());
			if (UFunction* SyncFn = SyncActionClass->FindFunctionByName(TEXT("SyncSlotFromCloud")))
			{
				InvokeUFunction(SyncActionClass->GetDefaultObject(), SyncFn,
					[&](uint8* Buf) { SetObjProp(SyncFn, Buf, TEXT("WorldContextObject"), GI); SetStrProp(SyncFn, Buf, TEXT("SlotName"), SlotName); SetFloatProp(SyncFn, Buf, TEXT("TimeoutSeconds"), 15.f); },
					[&](const uint8* Buf) { ActivateReturnedAction(SyncFn, Buf); });
			}

			TestTrue(TEXT("UnrealExtendedSave SyncSlotFromCloud restored local slot from Firebase"),
				EFBEmulatorTestPrivate::WaitForCondition(SlotExists));
			TestFalse(TEXT("Downloading the slot alone does not activate it"), HasMarker());

			if (UFunction* LoadFn = LoadActionClass->FindFunctionByName(TEXT("LoadGameFromSlot")))
			{
				InvokeUFunction(LoadActionClass->GetDefaultObject(), LoadFn,
					[&](uint8* Buf) { SetObjProp(LoadFn, Buf, TEXT("WorldContextObject"), GI); SetStrProp(LoadFn, Buf, TEXT("SlotName"), SlotName); SetFloatProp(LoadFn, Buf, TEXT("TimeoutSeconds"), 15.f); },
					[&](const uint8* Buf) { ActivateReturnedAction(LoadFn, Buf); });
			}

			TestTrue(TEXT("UnrealExtendedSave loaded synced value from Firebase"),
				EFBEmulatorTestPrivate::WaitForCondition(HasMarker));

			if (UFunction* DelFn = SaveSubClass->FindFunctionByName(TEXT("DeleteSlot")))
			{
				InvokeUFunction(SaveSub, DelFn, [&](uint8* Buf) { SetStrProp(DelFn, Buf, TEXT("SlotName"), SlotName); }, [](const uint8*) {});
			}
			if (UploadProp) UploadProp->SetPropertyValue_InContainer(SaveSettingsCdo, bOrigUpload);
		}
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("FirebaseRequireSaveTests")))
	{
		TestTrue(TEXT("UnrealExtendedSave must be enabled with its cloud sync actions"), bRanSaveChecks);
	}

	// 4d. Switching off one Firebase feature routes that feature cleanly to Local while others remain Firebase (Phase 6 exit)
	GetMutableDefault<UEFBSettings>()->bEnableStatsFeature = false;
	TestEqual(TEXT("Disabled Stats routes to Local provider"), Platform->GetProviderName(EEFPlatformFeature::Stats), FName(TEXT("Local")));
	TestEqual(TEXT("Enabled CloudStorage still routes to Firebase"), Platform->GetProviderName(EEFPlatformFeature::CloudStorage), FName(TEXT("Firebase")));
	GetMutableDefault<UEFBSettings>()->bEnableStatsFeature = true;

	// Direct Leaderboard submit + Top query against shipped firestore.rules
	bool bLbSubmitDone = false;
	FEFResult LbSubmitRes;
	Platform->SubmitScore(TEXT("high_scores"), 4200, [&](const FEFResult& R) { LbSubmitRes = R; bLbSubmitDone = true; });
	TestTrue(TEXT("Platform SubmitScore completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bLbSubmitDone; }));
	TestTrue(TEXT("Platform SubmitScore allowed by rules"), LbSubmitRes.IsSuccess());

	bool bLbQueryDone = false;
	TArray<FEFLeaderboardEntry> TopEntries;
	Platform->QueryLeaderboard(TEXT("high_scores"), EEFLeaderboardRange::Top, 5, [&](const FEFResult& R, const TArray<FEFLeaderboardEntry>& Entries)
	{
		if (R.IsSuccess()) TopEntries = Entries;
		bLbQueryDone = true;
	});
	TestTrue(TEXT("Platform QueryLeaderboard Top completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bLbQueryDone; }));
	TestTrue(TEXT("Platform QueryLeaderboard returned submitted score"), TopEntries.Num() >= 1 && TopEntries[0].Score == 4200);

	// Presence against RTDB emulator + shipped database.rules.json
	bool bPresDone = false;
	FEFResult PresRes;
	Platform->SetPresence(TEXT("EmulatorOnline"), {{ TEXT("mode"), TEXT("test") }}, [&](const FEFResult& R) { PresRes = R; bPresDone = true; });
	TestTrue(TEXT("Platform SetPresence completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bPresDone; }));
	TestTrue(TEXT("Platform SetPresence allowed by database.rules.json"), PresRes.IsSuccess());

	// Clean up
	AdminClient->Shutdown();
	TestGame.Reset();

	if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
	{
		S->bPersistRestSession = bOrigPersist;
		S->bEnablePlatformProvider = bOrigEnablePlat;
		S->bEnableCloudStorageFeature = bOrigCloud;
		S->bEnableStatsFeature = bOrigStats;
		S->bEnableLeaderboardsFeature = bOrigBoards;
		S->bEnableAchievementsFeature = bOrigAch;
		S->bEnablePresenceFeature = bOrigPres;
		S->LeaderboardWritePath = OrigBoardPath;
	}
	GetMutableDefault<UEFPlatformSettings>()->bLocalFallbackInEditor = bOrigLocalFallback;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBEmulatorNativeSuiteTest,
	"UnrealExtendedFirebase.Emulator.NativeSdkRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBEmulatorNativeSuiteTest::RunTest(const FString&)
{
	if (!EFBEmulatorTestPrivate::IsEmulatorSuiteRequested())
	{
		AddInfo(TEXT("Skipped UnrealExtendedFirebase.Emulator.NativeSdkRoundTrip (pass -FirebaseRunEmulatorTests)."));
		return true;
	}

#if !WITH_EXTENDEDFIREBASE_SDK
	AddInfo(TEXT("Skipped Native emulator round trip because WITH_EXTENDEDFIREBASE_SDK=0."));
	return true;
#else
	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->AddToRoot();
	GI->Init();

	const FEFBAppOptions Opts = EFBEmulatorTestPrivate::MakeEmulatorAppOptions();
	const FEFBEmulatorConfig EmuCfg = EFBEmulatorTestPrivate::MakeEmulatorConfig();

	UEFBAppSubsystem* App = GI->GetSubsystem<UEFBAppSubsystem>();
	App->ConfigureForTesting(Opts, nullptr, EEFBActiveBackend::Native, EmuCfg);
	TestEqual(TEXT("Active backend is Native"), App->GetActiveBackend(), EEFBActiveBackend::Native);

	UEFBAuthSubsystem* Auth = GI->GetSubsystem<UEFBAuthSubsystem>();
	UEFBFirestoreSubsystem* Firestore = GI->GetSubsystem<UEFBFirestoreSubsystem>();
	UEFBDatabaseSubsystem* Database = GI->GetSubsystem<UEFBDatabaseSubsystem>();
	UEFBStorageSubsystem* Storage = GI->GetSubsystem<UEFBStorageSubsystem>();

	// 1. Clear any cached desktop Native Auth session from prior runs, then sign in anonymously against Auth emulator
	Auth->SignOut();
	EFBEmulatorTestPrivate::WaitForCondition([&]() { return !Auth->IsSignedIn(); }, 2.0);
	bool bSignedIn = false;
	FEFBError SignInErr;
	FEFBUser NativeUser;
	Auth->SignInAnonymously([&](const FEFBError& Err, const FEFBUser& User) { SignInErr = Err; NativeUser = User; bSignedIn = true; });
	TestTrue(TEXT("Native Auth SignInAnonymously completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSignedIn; }));
	TestTrue(TEXT("Native Auth SignInAnonymously succeeded"), SignInErr.IsOk() && !NativeUser.Uid.IsEmpty());
	if (!SignInErr.IsOk() || NativeUser.Uid.IsEmpty())
	{
		GI->Shutdown();
		GI->RemoveFromRoot();
		return false;
	}
	// Ensure fresh emulator ID token is fetched so downstream Firestore/Storage/RTDB streams carry valid auth
	bool bGotNativeTok = false;
	FEFBError NativeTokErr;
	FString NativeTok;
	Auth->GetIdToken(true, [&](const FEFBError& Err, const FString& Tok) { NativeTokErr = Err; NativeTok = Tok; bGotNativeTok = true; });
	TestTrue(TEXT("Native Auth GetIdToken(true) completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bGotNativeTok; }, 5.0));
	AddInfo(FString::Printf(TEXT("Native Auth state after GetIdToken: Uid=%s IsSignedIn=%d TokErr=%s TokLen=%d"),
		*NativeUser.Uid, Auth->IsSignedIn() ? 1 : 0, *NativeTokErr.ToString(), NativeTok.Len()));
	TestTrue(TEXT("Native Auth GetIdToken(true) succeeded"), NativeTokErr.IsOk() && !NativeTok.IsEmpty());
	TestTrue(TEXT("Native Auth remains signed in"), Auth->IsSignedIn());

	// 2. Native Firestore write + real-time listener + denied write PermissionDenied!
	const FString PlayerPath = TEXT("players/") + NativeUser.Uid;
	bool bListenerGotDoc = false;
	FString ObservedName;
	FEFBListenerHandle Handle = Firestore->ListenToDocument(GI, PlayerPath, [&](const FEFBError& Err, const FEFBSnapshot& Snap)
	{
		if (Err.IsOk() && Snap.Documents.Num() > 0 && Snap.Documents[0].bExists)
		{
			ObservedName = Snap.Documents[0].GetField(TEXT("name")).AsString();
			if (ObservedName == TEXT("NativeHero"))
			{
				bListenerGotDoc = true;
			}
		}
	});

	bool bSetDone = false;
	FEFBError SetErr;
	Firestore->SetDocument(PlayerPath, {{ TEXT("name"), FEFBValue::MakeString(TEXT("NativeHero")) }}, [&](const FEFBError& Err) { SetErr = Err; bSetDone = true; });
	TestTrue(TEXT("Native Firestore SetDocument completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSetDone; }));
	TestTrue(TEXT("Native Firestore SetDocument succeeded"), SetErr.IsOk());
	TestTrue(TEXT("Native Firestore listener observed live write"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bListenerGotDoc; }));
	Handle.Remove();

	bool bDeniedDone = false;
	FEFBError DeniedErr;
	Firestore->SetDocument(TEXT("secrets/native_denied"), {{ TEXT("k"), FEFBValue::MakeInt64(1) }}, [&](const FEFBError& Err) { DeniedErr = Err; bDeniedDone = true; });
	TestTrue(TEXT("Native denied write completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bDeniedDone; }));
	TestTrue(TEXT("Native denied write mapped to PermissionDenied (matching REST)"), DeniedErr.HasCode(EFBResultCodes::PermissionDenied));

	// 3. Native Storage round-trip against Storage emulator (9199)
	if (Storage)
	{
		const FString NativeObjPath = FString::Printf(TEXT("cloudFiles/%s/native_emu.bin"), *NativeUser.Uid);
		const TArray<uint8> NativeBytes = { 0x4E, 0x41, 0x54, 0x49, 0x56, 0x45 };
		bool bNativePutDone = false;
		FEFBError NativePutErr;
		FEFBTransferOptions NativeUpOpts;
		NativeUpOpts.ContentType = TEXT("application/octet-stream");
		Storage->PutBytes(NativeObjPath, NativeBytes, [&](const FEFBError& E, const FEFBStorageMetadata&) { NativePutErr = E; bNativePutDone = true; }, NativeUpOpts);
		TestTrue(TEXT("Native Storage PutBytes completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bNativePutDone; }, 15.0));
		if (!NativePutErr.IsOk())
		{
			AddError(FString::Printf(TEXT("Native Storage PutBytes failed: %s"), *NativePutErr.ToString()));
		}
		TestTrue(TEXT("Native Storage PutBytes succeeded"), NativePutErr.IsOk());

		if (NativePutErr.IsOk())
		{
			bool bNativeGetDone = false;
			FEFBError NativeGetErr;
			TArray<uint8> NativeReadBytes;
			FEFBTransferOptions NativeDownOpts;
			NativeDownOpts.MaxDownloadBytes = 1024;
			Storage->GetBytes(NativeObjPath, [&](const FEFBError& E, const TArray<uint8>& B) { NativeGetErr = E; if (E.IsOk()) NativeReadBytes = B; bNativeGetDone = true; }, NativeDownOpts);
			TestTrue(TEXT("Native Storage GetBytes completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bNativeGetDone; }, 15.0));
			if (!NativeGetErr.IsOk())
			{
				AddError(FString::Printf(TEXT("Native Storage GetBytes failed: %s"), *NativeGetErr.ToString()));
			}
			TestEqual(TEXT("Native Storage GetBytes matches PutBytes"), NativeReadBytes, NativeBytes);
		}
	}

	// 4. RTDB round-trip under Native App + RTDB emulator (falls back cleanly to REST backend for HTTP emulator URLs, §8.4)
	if (Database)
	{
		const FString NativeDbPath = TEXT("userData/") + NativeUser.Uid + TEXT("/native_score");
		bool bNativeDbSetDone = false;
		FEFBError NativeDbSetErr;
		Database->SetValue(NativeDbPath, FEFBValue::MakeInt64(777), [&](const FEFBError& E) { NativeDbSetErr = E; bNativeDbSetDone = true; });
		TestTrue(TEXT("Native RTDB SetValue completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bNativeDbSetDone; }, 15.0));
		if (NativeDbSetErr.IsOk())
		{
			bool bNativeDbGetDone = false;
			int64 ReadScore = 0;
			Database->GetValue(NativeDbPath, [&](const FEFBError& E, const FEFBDatabaseSnapshot& S) { if (E.IsOk()) ReadScore = S.Value.AsInt64(0); bNativeDbGetDone = true; });
			TestTrue(TEXT("Native RTDB GetValue completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bNativeDbGetDone; }, 15.0));
			TestEqual(TEXT("Native RTDB GetValue returned 777"), ReadScore, 777LL);
		}
		else
		{
			AddInfo(FString::Printf(TEXT("Native RTDB emulator note (§8.4/§16.2): %s"), *NativeDbSetErr.ToString()));
		}
	}

	Auth->SignOut();
	GI->Shutdown();
	GI->RemoveFromRoot();
	return true;
#endif
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FEFBEmulatorFunctionsSuiteTest,
	"UnrealExtendedFirebase.Emulator.FunctionsCallable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEFBEmulatorFunctionsSuiteTest::RunTest(const FString&)
{
	if (!EFBEmulatorTestPrivate::IsEmulatorSuiteRequested()
		|| !FParse::Param(FCommandLine::Get(), TEXT("FirebaseRunFunctionsEmulatorTests")))
	{
		AddInfo(TEXT("Skipped UnrealExtendedFirebase.Emulator.FunctionsCallable (pass -FirebaseRunEmulatorTests -FirebaseRunFunctionsEmulatorTests with Functions emulator running)."));
		return true;
	}

	const bool bOrigPersist = UEFBSettings::Get()->bPersistRestSession;
	const bool bOrigEnablePlat = UEFBSettings::Get()->bEnablePlatformProvider;
	const bool bOrigBoards = UEFBSettings::Get()->bEnableLeaderboardsFeature;
	const EEFBLeaderboardWritePath OrigBoardPath = UEFBSettings::Get()->LeaderboardWritePath;
	const bool bOrigLocalFallback = UEFPlatformSettings::Get()->bLocalFallbackInEditor;

	if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
	{
		S->bPersistRestSession = false;
		S->bEnablePlatformProvider = true;
		S->bEnableLeaderboardsFeature = true;
		S->LeaderboardWritePath = EEFBLeaderboardWritePath::Callable;
	}
	GetMutableDefault<UEFPlatformSettings>()->bLocalFallbackInEditor = false;

	UGameInstance* GI = NewObject<UGameInstance>(GetTransientPackage());
	GI->AddToRoot();
	GI->Init();

	const FEFBAppOptions Opts = EFBEmulatorTestPrivate::MakeEmulatorAppOptions();
	const FEFBEmulatorConfig EmuCfg = EFBEmulatorTestPrivate::MakeEmulatorConfig();

	UEFBAppSubsystem* App = GI->GetSubsystem<UEFBAppSubsystem>();
	App->ConfigureForTesting(Opts, nullptr, EEFBActiveBackend::Rest, EmuCfg);

	UEFBAuthSubsystem* Auth = GI->GetSubsystem<UEFBAuthSubsystem>();
	UEFBFunctionsSubsystem* Functions = GI->GetSubsystem<UEFBFunctionsSubsystem>();
	UEFPlatformSubsystem* Platform = GI->GetSubsystem<UEFPlatformSubsystem>();

	bool bSignedIn = false;
	FEFBError SignInErr;
	FEFBUser SignedUser;
	Auth->SignInAnonymously([&](const FEFBError& Err, const FEFBUser& User) { SignInErr = Err; SignedUser = User; bSignedIn = true; });
	TestTrue(TEXT("Functions test Auth SignInAnonymously completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSignedIn; }));
	TestTrue(TEXT("Functions test Auth SignInAnonymously succeeded"), SignInErr.IsOk() && !SignedUser.Uid.IsEmpty());

	// 1. echoCallable success round trip
	bool bEchoDone = false;
	FEFBError EchoErr;
	FEFBValue EchoData;
	FEFBValue EchoPayload = FEFBValue::MakeMap({{ TEXT("message"), FEFBValue::MakeString(TEXT("hello-emu")) }});
	Functions->CallFunction(TEXT("echoCallable"), EchoPayload, FEFBCallOptions(), [&](const FEFBError& Err, const FEFBCallResult& Res)
	{
		EchoErr = Err;
		EchoData = Res.Data;
		bEchoDone = true;
	});
	TestTrue(TEXT("echoCallable completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bEchoDone; }, 20.0));
	if (!EchoErr.IsOk())
	{
		AddError(FString::Printf(TEXT("echoCallable failed: %s"), *EchoErr.ToString()));
	}
	TestTrue(TEXT("echoCallable succeeded"), EchoErr.IsOk());
	FEFBValue EchoMsgVal, EchoUidVal;
	TestTrue(TEXT("echoCallable returned message"), EchoData.TryGetField(TEXT("echo"), EchoMsgVal) && EchoMsgVal.AsString() == TEXT("hello-emu"));
	TestTrue(TEXT("echoCallable received Auth UID"), EchoData.TryGetField(TEXT("uid"), EchoUidVal) && EchoUidVal.AsString() == SignedUser.Uid);

	// 2. echoCallable invalid-argument error mapping
	bool bFailDone = false;
	FEFBError FailErr;
	Functions->CallFunction(TEXT("echoCallable"), FEFBValue::MakeMap({{ TEXT("fail"), FEFBValue::MakeBool(true) }}), FEFBCallOptions(),
		[&](const FEFBError& Err, const FEFBCallResult&) { FailErr = Err; bFailDone = true; });
	TestTrue(TEXT("echoCallable fail completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bFailDone; }, 15.0));
	TestTrue(TEXT("echoCallable error mapped to InvalidArgument"), FailErr.HasCode(EFBResultCodes::InvalidArgument));

	// 3. Platform Callable leaderboard write path -> submitLeaderboardScore -> Firestore read-back!
	bool bSubmitDone = false;
	FEFResult SubmitRes;
	Platform->SubmitScore(TEXT("ranked"), 9001, [&](const FEFResult& R) { SubmitRes = R; bSubmitDone = true; });
	TestTrue(TEXT("Callable SubmitScore completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bSubmitDone; }, 20.0));
	if (!SubmitRes.IsSuccess())
	{
		AddError(FString::Printf(TEXT("Callable SubmitScore failed: %s - %s"), *SubmitRes.Code, *SubmitRes.Message));
	}
	TestTrue(TEXT("Callable SubmitScore succeeded"), SubmitRes.IsSuccess());

	bool bQueryDone = false;
	TArray<FEFLeaderboardEntry> Entries;
	Platform->QueryLeaderboard(TEXT("ranked"), EEFLeaderboardRange::Top, 5, [&](const FEFResult& R, const TArray<FEFLeaderboardEntry>& E)
	{
		if (R.IsSuccess()) Entries = E;
		bQueryDone = true;
	});
	TestTrue(TEXT("Callable QueryLeaderboard completed"), EFBEmulatorTestPrivate::WaitForCondition([&]() { return bQueryDone; }, 15.0));
	TestTrue(TEXT("Callable QueryLeaderboard returned 9001"), Entries.Num() >= 1 && Entries[0].Score == 9001);

	GI->Shutdown();
	GI->RemoveFromRoot();

	if (UEFBSettings* S = GetMutableDefault<UEFBSettings>())
	{
		S->bPersistRestSession = bOrigPersist;
		S->bEnablePlatformProvider = bOrigEnablePlat;
		S->bEnableLeaderboardsFeature = bOrigBoards;
		S->LeaderboardWritePath = OrigBoardPath;
	}
	GetMutableDefault<UEFPlatformSettings>()->bLocalFallbackInEditor = bOrigLocalFallback;
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
