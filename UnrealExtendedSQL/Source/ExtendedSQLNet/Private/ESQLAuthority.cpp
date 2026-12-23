// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAuthority.h"

#include "ESQLFormat.h"
#include "ESQLLedger.h"
#include "Containers/StringConv.h"
#include "HAL/PlatformTime.h"
#include "Hash/Blake3.h"

namespace ESQL::Admission
{
	static bool ValidSignature(const FESQLAuthority::FSignature& Signature)
	{
		return ESQL::Format::ValidName(Signature.Name) && Signature.Version > 0 && Signature.Types.Num() <= 32 &&
			!Signature.Types.ContainsByPredicate([](EESQLType Type){ return Type > EESQLType::Blob; });
	}

	static bool ValidText(const FString& Text, int32 Limit)
	{
		return Text.Len() <= Limit && Text.Len() == FCString::Strlen(*Text);
	}

	static bool ValidArguments(const TArray<EESQLType>& Types, const TArray<FESQLValue>& Args)
	{
		if (Types.Num() != Args.Num()) return false;
		int32 Budget = 4096;
		for (int32 I = 0; I < Args.Num(); ++I)
		{
			const FESQLValue& Arg = Args[I];
			if (Arg.Type != Types[I] || (Arg.Type != EESQLType::Text && !Arg.TextValue.IsEmpty()) ||
				(Arg.Type != EESQLType::Blob && !Arg.BlobValue.IsEmpty()) ||
				(Arg.Type != EESQLType::Integer && Arg.IntegerValue != 0) ||
				(Arg.Type != EESQLType::Real && Arg.RealValue != 0.0)) return false;
			switch (Arg.Type)
			{
			case EESQLType::Null: break;
			case EESQLType::Real:
				if (!FMath::IsFinite(Arg.RealValue)) return false;
				Budget -= 8;
				break;
			case EESQLType::Integer: Budget -= 8; break;
			case EESQLType::Text:
				if (!ValidText(Arg.TextValue, Budget)) return false;
				Budget -= FTCHARToUTF8(*Arg.TextValue).Length();
				break;
			case EESQLType::Blob: Budget -= Arg.BlobValue.Num(); break;
			default: return false;
			}
			if (Budget < 0) return false;
		}
		return true;
	}

	static int64 Reject(FESQLAuthority::FReply& Reply, EESQLStatus Status = EESQLStatus::Refused)
	{
		if (Reply) Reply(Status, {});
		return 0;
	}

	struct FContract
	{
		FESQLAuthority::FSignature Signature;
		FESQLAuthority::FBuild Build;
		int32 PerSecond;
		FString Refusal;
	};

	struct FStart
	{
		double Time;
		FString Name;
	};

	struct FPlayer
	{
		FString Player;
		uint64 Connection = 0;
		bool bSpectator = false;
		bool bSending = false;
		int32 Pending = 0;
		double DetachedAt = 0;
		TArray<FStart> Starts;
		TArray<double> Baselines;
		TArray<double> Violations;
		// The last number with a receipt, or before the first one the lowest number that came back unused.
		int64 Latest = 0, Gap = 0;
		void LeaveUnused(int64 Number) { if (!Gap || Number < Gap) Gap = Number; }
		/** The ledger runs numbers in order. It refuses this one only because an earlier one has not run yet. */
		bool IsAhead(int64 Number) const { return Latest ? Number > Latest + 1 : Gap && Number > Gap; }
	};
}

struct FESQLAuthority::FImpl
{
	using FPlayer = ESQL::Admission::FPlayer;
	TSharedRef<FESQLSession> Session;
	FESQLLedger Ledger;
	int64 Epoch;
	FVerify Verify;
	FClock Clock;
	bool bSealed = false;
	TMap<FString, ESQL::Admission::FContract> Contracts;
	TMap<FESQLKey, TSharedPtr<FPlayer>> Players;
	TMap<uint64, TSharedPtr<FPlayer>> Live;

	FImpl(TSharedRef<FESQLSession> InSession, int64 InEpoch, FVerify InVerify, FClock InClock)
		: Session(InSession), Ledger(InSession), Epoch(InEpoch), Verify(MoveTemp(InVerify)), Clock(MoveTemp(InClock)) {}

	double Now() const { return Clock ? Clock() : FPlatformTime::Seconds(); }

	void Detach(FPlayer& Guest, double Time)
	{
		Live.Remove(Guest.Connection);
		Guest.Connection = 0;
		Guest.bSending = false;
		Guest.DetachedAt = Time;
	}

	void Violation(FPlayer& Guest, double Time)
	{
		Guest.Violations.RemoveAll([Time](double Then){ return Time - Then >= 1; });
		if (Guest.Violations.Num() < 8) Guest.Violations.Add(Time);
		if (Guest.Violations.Num() >= 8) Detach(Guest, Time);
	}
};

FESQLAuthority::FESQLAuthority(TSharedRef<FESQLSession> Session, int64 Epoch, FVerify Verify, FClock Clock)
	: Impl(MakeUnique<FImpl>(Session, Epoch, MoveTemp(Verify), MoveTemp(Clock))) {}

FESQLAuthority::~FESQLAuthority() = default;

bool FESQLAuthority::Register(FString Name, int32 Version, TArray<EESQLType> Types, FBuild Build,
	int32 PerSecond, FString Refusal)
{
	check(IsInGameThread());
	using namespace ESQL::Admission;
	FSignature Signature{Name, Version, MoveTemp(Types)};
	if (Impl->bSealed || !ValidSignature(Signature) || !Build || PerSecond < 1 || PerSecond > 20 ||
		!ValidText(Refusal, 128) || Impl->Contracts.Contains(Name)) return false;
	Impl->Contracts.Add(Name, FContract{MoveTemp(Signature), MoveTemp(Build), PerSecond, MoveTemp(Refusal)});
	return true;
}

FString FESQLAuthority::Fingerprint() const
{
	TArray<FSignature> Commands;
	for (const auto& Entry : Impl->Contracts) Commands.Add(Entry.Value.Signature);
	return Fingerprint(MoveTemp(Commands));
}

FString FESQLAuthority::Fingerprint(TArray<FSignature> Commands)
{
	Commands.Sort([](const FSignature& A, const FSignature& B)
	{
		return A.Name.Compare(B.Name, ESearchCase::CaseSensitive) < 0;
	});
	FString Canonical(TEXT("ESQL-commands-v1\n"));
	FString Previous;
	for (const FSignature& Signature : Commands)
	{
		if (!ESQL::Admission::ValidSignature(Signature) || Signature.Name.Equals(Previous)) return {};
		Previous = Signature.Name;
		Canonical += FString::Printf(TEXT("%s:%d:"), *Signature.Name, Signature.Version);
		for (EESQLType Type : Signature.Types) Canonical.AppendChar(TCHAR('0' + static_cast<uint8>(Type)));
		Canonical.AppendChar('\n');
	}
	const FTCHARToUTF8 Bytes(*Canonical);
	return LexToString(FBlake3::HashBuffer(Bytes.Get(), Bytes.Length()));
}

bool FESQLAuthority::Connect(uint64 Connection, FString& OutPlayer, uint64& Evicted)
{
	check(IsInGameThread());
	using namespace ESQL::Admission;
	OutPlayer.Reset();
	Evicted = 0;
	if (!Connection || Impl->Live.Contains(Connection) || !Impl->Session->IsDurableAuthority() ||
		Impl->Epoch < 1 || !Impl->Verify) return false;
	FString Player;
	bool bSpectator = false;
	if (!Impl->Verify(Connection, Player, bSpectator) || Player.IsEmpty() || !ValidText(Player, 256) ||
		Player.Contains(TEXT("."))) return false;

	// Reconnecting cannot reset a player's budgets or abandon its writer reservations.
	const double Time = Impl->Now();
	for (auto It = Impl->Players.CreateIterator(); It; ++It)
	{
		const FPlayer& Other = *It.Value();
		if (!Other.Connection && !Other.Pending && Time - Other.DetachedAt >= 60) It.RemoveCurrent();
	}
	const FESQLKey PlayerKey({FESQLValue::Text(Player)});
	if (Impl->Players.Num() >= 4096 && !Impl->Players.Contains(PlayerKey)) return false;
	TSharedPtr<FPlayer>& Guest = Impl->Players.FindOrAdd(PlayerKey);
	if (!Guest) Guest = MakeShared<FPlayer>();
	if (Guest->Connection)
	{
		Evicted = Guest->Connection;
		Impl->Detach(*Guest, Time);
	}
	Guest->Player = OutPlayer = Player;
	Guest->Connection = Connection;
	Guest->bSpectator = bSpectator;
	Impl->Live.Add(Connection, Guest);
	Impl->bSealed = true;
	return true;
}

void FESQLAuthority::Disconnect(uint64 Connection)
{
	check(IsInGameThread());
	if (auto Guest = Impl->Live.FindRef(Connection)) Impl->Detach(*Guest, Impl->Now());
}

bool FESQLAuthority::IsConnected(uint64 Connection) const
{
	check(IsInGameThread());
	return Impl->Live.Contains(Connection) && Impl->Session->IsDurableAuthority();
}

FString FESQLAuthority::ViewerId(uint64 Connection) const
{
	check(IsInGameThread());
	const auto Player = Impl->Live.FindRef(Connection);
	return Player && !Player->bSpectator && IsConnected(Connection) ? Player->Player : FString();
}

bool FESQLAuthority::BeginBaseline(uint64 Connection)
{
	check(IsInGameThread());
	auto Guest = Impl->Live.FindRef(Connection);
	if (!Guest || !Impl->Session->IsDurableAuthority()) return false;
	const double Time = Impl->Now();
	Guest->Baselines.RemoveAll([Time](double Then){ return Time - Then >= 60; });
	if (Guest->bSending || Guest->Baselines.Num() >= 2)
	{
		Impl->Violation(*Guest, Time);
		return false;
	}
	Guest->Baselines.Add(Time);
	Guest->bSending = true;
	return true;
}

void FESQLAuthority::EndBaseline(uint64 Connection)
{
	check(IsInGameThread());
	if (auto Guest = Impl->Live.FindRef(Connection)) Guest->bSending = false;
}

int64 FESQLAuthority::Submit(uint64 Connection, const FString& World, int64 Epoch, int64 Number,
	const FString& Name, int32 Version, const TArray<FESQLValue>& Args, FReply Reply)
{
	check(IsInGameThread());
	using namespace ESQL::Admission;
	auto Guest = Impl->Live.FindRef(Connection);
	if (!Guest || !Impl->Session->IsDurableAuthority()) return Reject(Reply);
	const double Time = Impl->Now();
	Guest->Starts.RemoveAll([Time](const FStart& Start){ return Time - Start.Time >= 1; });
	const FContract* Contract = ESQL::Format::ValidName(Name) ? Impl->Contracts.Find(Name) : nullptr;
	if (Guest->bSpectator || !ValidText(World, 256) || !World.Equals(Impl->Session->GetWorldId()) ||
		Number <= 0 || Number == MAX_int64 || !Contract || Version != Contract->Signature.Version ||
		!ValidArguments(Contract->Signature.Types, Args))
	{
		Impl->Violation(*Guest, Time);
		return Reject(Reply);
	}
	if (Epoch != Impl->Epoch)
	{
		Impl->Violation(*Guest, Time);
		return Reject(Reply, EESQLStatus::OutcomeUnknown);
	}
	int32 Started = 0;
	for (const FStart& Start : Guest->Starts) if (Start.Name.Equals(Name)) ++Started;
	if (Guest->Pending >= 16 || Guest->Starts.Num() >= 20 || Started >= Contract->PerSecond)
	{
		Impl->Violation(*Guest, Time);
		Guest->LeaveUnused(Number);
		return Reject(Reply, EESQLStatus::Busy);
	}
	// Each guest keeps to its share, but many together could still fill the writer's queue. A quarter stays free
	// for the host's own work.
	const int32 Depth = Impl->Session->MaxPending();
	if (Impl->Session->NumPending() >= Depth - Depth / 4)
	{
		Guest->LeaveUnused(Number);
		return Reject(Reply, EESQLStatus::Busy);
	}

	Guest->Starts.Add(FStart{Time, Name});
	FESQLCommand Body;
	if (!Contract->Build(Guest->Player, Args, Body) || Body.Ledger ||
		!Body.Statements.ContainsByPredicate([](const FESQLStatement& Step){ return Step.ExpectedChanges >= 0; }))
	{
		Guest->LeaveUnused(Number);
		return Reject(Reply);
	}
	Body.bFullSync = true;
	++Guest->Pending;
	const FESQLRequestId Id{Impl->Session->GetWorldId(), Impl->Epoch, Guest->Player, Number};
	return Impl->Ledger.Submit(Id, Name, Version, MoveTemp(Body),
		[Guest, Number, Reason = Contract->Refusal, Reply = MoveTemp(Reply)](FESQLResult Result)
		{
			--Guest->Pending;
			const bool bReceipt = Result.bReceiptStored || Result.bReceiptReplay;
			if (bReceipt) Guest->Latest = FMath::Max(Guest->Latest, Number);
			else if (Result.Status != EESQLStatus::Refused) Guest->LeaveUnused(Number);
			// Nobody judged this request, so a refusal would be untrue. It can run after the missing one.
			else if (Guest->IsAhead(Number)) Result.Status = EESQLStatus::Busy;
			if (!Reply) return;
			switch (Result.Status)
			{
			case EESQLStatus::Completed:
			case EESQLStatus::Busy:
			case EESQLStatus::OutcomeUnknown:
				Reply(Result.Status, {});
				break;
			// The registered text also tells the guest that the number is used up.
			case EESQLStatus::Refused:
			case EESQLStatus::Constraint:
				Reply(EESQLStatus::Refused, bReceipt ? Reason : FString());
				break;
			default:
				Reply(EESQLStatus::Failed, {});
			}
		});
}
