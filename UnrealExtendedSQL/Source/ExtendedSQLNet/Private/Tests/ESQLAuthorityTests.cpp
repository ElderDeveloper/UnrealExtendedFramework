// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAuthority.h"

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "ESQLWorld.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLAuthorityTest, "UnrealExtendedSQL.Network.Authority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FESQLAuthorityTest::RunTest(const FString&)
{
	const FString Root = FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Authority-") + FGuid::NewGuid().ToString());
	if (IFileManager::Get().DirectoryExists(*Root) || !IFileManager::Get().MakeDirectory(*Root)) return false;
	TSharedPtr<FESQLSession> Session;
	ON_SCOPE_EXIT
	{
		if (Session) Session->Close();
		IFileManager::Get().DeleteDirectory(*Root, false, true);
	};
	FESQLWorldPlan Plan;
	FESQLProfile Profile;
	Plan.ProfileId = Profile.Id = TEXT("market");
	Profile.Storage = EESQLStorage::Durable;
	Profile.OpenMode = EESQLOpenMode::OpenExisting;
	Profile.bManagedWorld = true;
	Profile.Path = Root / TEXT("authority.db");
	auto& Release = Plan.Releases.AddDefaulted_GetRef();
	Release.Version = 1;
	Release.Schema = TEXT("CREATE TABLE wallet(id TEXT PRIMARY KEY, credits INTEGER NOT NULL CHECK(credits>=0)) STRICT;");
	Release.WorldSeed = TEXT("INSERT INTO wallet VALUES('ada',100),('bo',100) ON CONFLICT(id) DO NOTHING;");
	FESQLUpgradeReport Meta;
	if (!TestTrue(TEXT("Open durable test world"), FESQLWorld::Prepare(Plan, {}, Profile.Path, Meta).IsSuccess() &&
		FESQLSession::Open(Profile, Session).IsSuccess())) return false;

	double Time = 10;
	const auto Verify = [](uint64 Connection, FString& Id, bool& bSpectator)
	{
		if (Connection == 9 || Connection > 10) return false;
		bSpectator = Connection == 5;
		if (Connection != 6)
			Id = bSpectator ? TEXT("observer") : Connection == 2 ? TEXT("bo") : Connection == 7 ? TEXT("bad.id") : TEXT("ada");
		return true;
	};
	const auto Purchase = [](const FString& Player, const TArray<FESQLValue>& Args, FESQLCommand& Command)
	{
		if (Args.Num() != 1 || Args[0].IntegerValue < 1 || Args[0].IntegerValue > 2) return false;
		auto& Step = Command.Statements.AddDefaulted_GetRef();
		Step.Sql = TEXT("UPDATE wallet SET credits=credits-:price WHERE id=:id AND credits>=:price");
		Step.ExpectedChanges = 1;
		Step.RefusalReason = TEXT("private_wallet_detail");
		Step.Parameters.Add(TEXT("id"), FESQLValue::Text(Player));
		Step.Parameters.Add(TEXT("price"), FESQLValue::Integer(35 * Args[0].IntegerValue));
		return true;
	};
	const auto MakeAuthority = [&]()
	{
		auto Owner = MakeUnique<FESQLAuthority>(Session.ToSharedRef(), Meta.Epoch, Verify, [&Time](){ return Time; });
		TestTrue(TEXT("Register checked command"), Owner->Register(TEXT("buy"), 1, {EESQLType::Integer},
			Purchase, 20, TEXT("insufficient_credits")));
		TestFalse(TEXT("No duplicate registration"), Owner->Register(TEXT("buy"), 2, {}, Purchase));
		TestTrue(TEXT("Register contract limit"), Owner->Register(TEXT("rare"), 1, {EESQLType::Integer}, Purchase, 1));
		return Owner;
	};
	auto Auth = MakeAuthority();
	const FString Digest = FESQLAuthority::Fingerprint({{TEXT("rare"), 1, {EESQLType::Integer}}, {TEXT("buy"), 1, {EESQLType::Integer}}});
	TestTrue(TEXT("Versions and input shapes enter the handshake, registration order does not"),
		!Digest.IsEmpty() && Digest == Auth->Fingerprint() &&
		Digest != FESQLAuthority::Fingerprint({{TEXT("buy"), 2, {EESQLType::Integer}}, {TEXT("rare"), 1, {EESQLType::Integer}}}) &&
		Digest != FESQLAuthority::Fingerprint({{TEXT("buy"), 1, {EESQLType::Text}}, {TEXT("rare"), 1, {EESQLType::Integer}}}));
	FString Id;
	uint64 Evicted = 0;
	{
		FESQLAuthority NoProof(Session.ToSharedRef(), Meta.Epoch, {});
		TestFalse(TEXT("No trusted proof callback"), NoProof.Connect(1, Id, Evicted));
	}
	{
		FESQLAuthority CaseSensitive(Session.ToSharedRef(), Meta.Epoch,
			[](uint64 Handle, FString& Player, bool& Spectator)
			{
				Player = Handle == 1 ? TEXT("ada") : Handle == 2 ? TEXT("Ada") : TEXT("spectator");
				Spectator = Handle == 3;
				return true;
			});
		TestTrue(TEXT("Distinct SQL identities and no owner grants for a verified spectator"),
			CaseSensitive.Connect(1, Id, Evicted) && CaseSensitive.Connect(2, Id, Evicted) && !Evicted &&
			CaseSensitive.Connect(3, Id, Evicted) && CaseSensitive.ViewerId(1).Equals(TEXT("ada")) &&
			CaseSensitive.ViewerId(2).Equals(TEXT("Ada")) && CaseSensitive.ViewerId(3).IsEmpty());
	}
	{
		FESQLAuthority Bounds(Session.ToSharedRef(), Meta.Epoch, Verify);
		int32 Built = 0;
		const auto Probe = [&Built](const FString&, const TArray<FESQLValue>&, FESQLCommand&){ ++Built; return false; };
		if (!Bounds.Register(TEXT("probe"), 1, {EESQLType::Real, EESQLType::Text}, Probe) ||
			!Bounds.Connect(10, Id, Evicted)) return false;
		const auto CheckPair = [&](double RealValue, FString Text)
		{
			Bounds.Submit(10, Meta.WorldId, Meta.Epoch, 1, TEXT("probe"), 1,
				{FESQLValue::Real(RealValue), FESQLValue::Text(MoveTemp(Text))}, {});
		};
		CheckPair(std::numeric_limits<double>::quiet_NaN(), TEXT("a"));
		CheckPair(std::numeric_limits<double>::infinity(), TEXT("a"));
		CheckPair(1, FString::ChrN(4090, TEXT('a')));
		TestEqual(TEXT("Nonfinite and oversized input never reach the factory"), Built, 0);
		CheckPair(1, TEXT("ok"));
		TestEqual(TEXT("Finite bounded input reaches the same factory"), Built, 1);
	}
	TestTrue(TEXT("Reject unverified, empty and malformed IDs"), !Auth->Connect(0, Id, Evicted) &&
		!Auth->Connect(9, Id, Evicted) && !Auth->Connect(6, Id, Evicted) && !Auth->Connect(7, Id, Evicted));
	if (!TestTrue(TEXT("Bind the server identities"), Auth->Connect(1, Id, Evicted) && Id.Equals(TEXT("ada")) &&
		!Evicted && !Auth->Connect(1, Id, Evicted) && Auth->Connect(2, Id, Evicted) && Id.Equals(TEXT("bo")) &&
		Auth->Connect(5, Id, Evicted))) return false;
	TestFalse(TEXT("Freeze contracts during play"), Auth->Register(TEXT("change"), 1, {}, Purchase));

	struct FAnswer
	{
		int32 Calls = 0;
		EESQLStatus Status = EESQLStatus::Failed;
		FString Reason;
	};
	using FAnswerRef = TSharedRef<FAnswer>;
	const auto Capture = [](FAnswerRef Answer)
	{
		return [Answer](EESQLStatus Status, FString Reason)
		{
			++Answer->Calls;
			Answer->Status = Status;
			Answer->Reason = MoveTemp(Reason);
		};
	};
	const auto Buy = [&](uint64 Connection, int64 Number, int64 Product = 1, const TCHAR* Name = TEXT("buy"))
	{
		auto Answer = MakeShared<FAnswer>();
		Auth->Submit(Connection, Meta.WorldId, Meta.Epoch, Number, Name, 1, {FESQLValue::Integer(Product)}, Capture(Answer));
		return Answer;
	};
	const auto Drain = [&]()
	{
		const double End = FPlatformTime::Seconds() + 15;
		while (Session->NumPending() && FPlatformTime::Seconds() < End)
		{
			Session->Update();
			FPlatformProcess::SleepNoStats(0.001f);
		}
		return TestEqual(TEXT("Drained all requests"), Session->NumPending(), 0);
	};
	const auto Balances = [&](int64 Ada, int64 Bo)
	{
		FESQLStatement Query;
		Query.Sql = TEXT("SELECT credits FROM wallet ORDER BY id");
		auto Result = MakeShared<FESQLResult>();
		Session->Read(Query, [Result](FESQLResult R){ *Result = MoveTemp(R); });
		return Drain() && Result->IsSuccess() && Result->Rows.Num() == 2 &&
			Result->Rows[0][0].IntegerValue == Ada && Result->Rows[1][0].IntegerValue == Bo;
	};
	auto Invalid = MakeShared<FAnswer>();
	Auth->Submit(1, TEXT("elsewhere"), Meta.Epoch, 1, TEXT("buy"), 1, {FESQLValue::Integer(1)}, Capture(Invalid));
	Auth->Submit(1, Meta.WorldId, Meta.Epoch, 1, TEXT("buy"), 2, {FESQLValue::Integer(1)}, Capture(Invalid));
	Auth->Submit(1, Meta.WorldId, Meta.Epoch, 1, TEXT("buy"), 1,
		{FESQLValue::Integer(1), FESQLValue::Text(TEXT("bo"))}, Capture(Invalid));
	TestTrue(TEXT("World, version, caller-supplied identity, request number, unregistered commands and spectator are rejected"),
		Invalid->Calls == 3 && Invalid->Status == EESQLStatus::Refused && Invalid->Reason.IsEmpty() &&
		Buy(1, 0)->Status == EESQLStatus::Refused && Buy(1, 1, 1, TEXT("sql"))->Status == EESQLStatus::Refused &&
		Buy(5, 1)->Status == EESQLStatus::Refused && Buy(1, 1, -1)->Status == EESQLStatus::Refused && !Session->NumPending());
	Auth->Submit(1, Meta.WorldId, Meta.Epoch + 1, 1, TEXT("buy"), 1, {FESQLValue::Integer(1)}, Capture(Invalid));
	TestTrue(TEXT("Restore epoch mismatch cannot spend"), Invalid->Status == EESQLStatus::OutcomeUnknown && Balances(100, 100));

	Time += 2;
	auto Lost = Buy(1, 1);
	if (!TestTrue(TEXT("A second login retires the previous connection"), Auth->Connect(3, Id, Evicted) && Evicted == 1 &&
		!Auth->IsConnected(1) && Buy(1, 2)->Status == EESQLStatus::Refused)) return false;
	auto InFlight = Buy(3, 1);
	auto Conflict = Buy(3, 1, 2);
	TestTrue(TEXT("Only the original pending purchase runs"), Conflict->Status == EESQLStatus::Refused &&
		Conflict->Reason.IsEmpty() && Drain() && Lost->Calls == 1 && InFlight->Calls == 1 &&
		InFlight->Status == EESQLStatus::Completed && Balances(65, 100));
	const int64 Revision = Session->GetRevision();
	Auth.Reset();
	if (!TestTrue(TEXT("Close and reopen after losing the reply"), Session->Close().IsSuccess())) return false;
	Session.Reset();
	if (!TestTrue(TEXT("Resume the same managed world"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	Auth = MakeAuthority();
	if (!Auth->Connect(4, Id, Evicted) || !Auth->Connect(2, Id, Evicted)) return false;
	auto Retry = Buy(4, 1);
	TestTrue(TEXT("A lost reply replays without another debit or revision"), Drain() && Retry->Calls == 1 &&
		Retry->Status == EESQLStatus::Completed && Session->GetRevision() == Revision && Balances(65, 100));
	auto Changed = Buy(4, 1, 2);
	auto Refused = Buy(4, 2, 2);
	TestTrue(TEXT("Only a public contract refusal leaves the server"), Drain() && Changed->Status == EESQLStatus::Refused &&
		Changed->Reason.IsEmpty() && Refused->Status == EESQLStatus::Refused &&
		Refused->Reason.Equals(TEXT("insufficient_credits")) && Balances(65, 100));

	Time += 2;
	TArray<FAnswerRef> Waiting;
	for (int32 I = 0; I < 16; ++I) Waiting.Add(Buy(4, 1));
	auto Overflow = Buy(4, 1);
	auto Other = Buy(2, 1);
	TestTrue(TEXT("Sixteen pending per player and an independent wallet for the other guest"),
		Overflow->Status == EESQLStatus::Busy && Drain() && Other->Status == EESQLStatus::Completed && Balances(65, 65));
	for (const auto& Answer : Waiting)
		TestTrue(TEXT("Exactly one reply per admitted retry"), Answer->Calls == 1 && Answer->Status == EESQLStatus::Completed);
	for (int32 I = 0; I < 4; ++I) Buy(4, 1);
	if (!TestTrue(TEXT("Reconnect retains the one second window"), Drain() && Auth->Connect(8, Id, Evicted) &&
		Evicted == 4 && Buy(8, 1)->Status == EESQLStatus::Busy)) return false;
	Time += 1;
	auto Rare = Buy(8, 3, 1, TEXT("rare"));
	auto Limited = Buy(8, 4, 1, TEXT("rare"));
	TestTrue(TEXT("Contract cap can be stricter than the player budget"), Limited->Status == EESQLStatus::Busy &&
		Drain() && Rare->Status == EESQLStatus::Completed && Balances(30, 65));

	TestTrue(TEXT("One baseline at a time"), Auth->BeginBaseline(8) && !Auth->BeginBaseline(8));
	Auth->EndBaseline(8);
	TestTrue(TEXT("Second baseline allowed"), Auth->BeginBaseline(8));
	Auth->Disconnect(8);
	TestTrue(TEXT("Baseline count survives reconnect"), Auth->Connect(10, Id, Evicted) && !Auth->BeginBaseline(10));
	Time += 60;
	TestTrue(TEXT("A minute later baseline admission recovers"), Auth->BeginBaseline(10));
	Auth->EndBaseline(10);
	for (int32 I = 0; I < 8; ++I) Buy(10, 0);
	TestTrue(TEXT("Repeated malformed requests evict only their sender"), !Auth->IsConnected(10) && Auth->IsConnected(2));
	return true;
}

#endif
