// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGTransfer.h"
#include "ESGValidation.h"
#include "ESGWorld.h"
#include "Serialization/JsonReader.h"

namespace ESG::Travel
{
using namespace ESG::World;
using EStage = EESGTransferStage;

struct FAdmission
{
	FESGTransfer Ticket;
	FESGTransferPolicy Policy;
	FString Scope;
};

// Only the host adapter can mint an in-process capability to invoke this handler.
// It never enters the request fingerprint, saved rows, events or response.
static TMap<FString, TWeakPtr<FAdmission>>& Pending()
{
	static TMap<FString, TWeakPtr<FAdmission>> Calls;
	return Calls;
}

// A map parser could otherwise silently replace a duplicate item or claim.
static bool DecodeProjection(const FString& Payload, TSharedPtr<FRow>& Records)
{
	if (!SafeDepth(Payload)) return false;
	auto Reader = TJsonReaderFactory<>::Create(Payload);
	struct FLevel { bool bObject = false; TSet<FString> Keys; };
	TArray<FLevel> Stack;
	EJsonNotation Token;
	while (Reader->ReadNext(Token))
	{
		if (Token == EJsonNotation::ObjectEnd || Token == EJsonNotation::ArrayEnd)
		{
			if (Stack.IsEmpty()) return false;
			Stack.Pop(EAllowShrinking::No);
			continue;
		}
		if (!Stack.IsEmpty() && Stack.Last().bObject)
		{
			const FString& Key = Reader->GetIdentifier();
			if (Key.IsEmpty() || Key.Len() != FCString::Strlen(*Key) || Stack.Last().Keys.Contains(Key)) return false;
			Stack.Last().Keys.Add(Key);
		}
		if (Token == EJsonNotation::ObjectStart || Token == EJsonNotation::ArrayStart)
			Stack.AddDefaulted_GetRef().bObject = Token == EJsonNotation::ObjectStart;
	}
	return Stack.IsEmpty() && Reader->GetErrorMessage().IsEmpty() && Decode(Payload, Records);
}

static bool Validate(const FRow& Records, const FString& Character, const FRow& Owners)
{
	if (Records.Values.Num() > 256 || Json(Records).Len() > 32768) return false;
	TSet<FString> Claims;
	for (const auto& Pair : Records.Values)
	{
		const FRow* Record = AsRow(Pair.Value);
		if (!Id(Pair.Key) || !Record || !Str(*Record, TEXT("owner")).Equals(Character) || !Id(Str(*Record, TEXT("kind")))
			|| !Positive(*Record, TEXT("version")) || !Obj(*Record, TEXT("data"))
			|| (Owners.HasField(Pair.Key) && Str(Owners, Pair.Key) != Character)) return false;
		if (Str(*Record, TEXT("kind")) == TEXT("claim"))
		{
			const FString Claim = Str(*Record, TEXT("claim"));
			if (!Id(Str(*Record, TEXT("payment"))) || !Id(Claim) || Claims.Contains(Claim)) return false;
			Claims.Add(Claim);
		}
		if (Str(*Record, TEXT("kind")) == TEXT("attachment") && !Positive(*Record, TEXT("revision"))) return false;
		if (!IdList(*Record, TEXT("refs"))) return false;
		for (const auto& Ref : Arr(*Record, TEXT("refs")))
			if (!Records.HasField(Ref->AsString())) return false;
	}
	return true;
}

static bool Compatible(const FRow& Records, const FESGTransferPolicy& Policy, bool bBeforeMigration)
{
	if (Policy.Versions.IsEmpty()) return true;
	for (const auto& Pair : Records.Values)
	{
		const FRow& Record = *AsRow(Pair.Value);
		const int32 Supported = Policy.Versions.FindRef(Str(Record, TEXT("kind")));
		const int64 Version = Int(Record, TEXT("version"));
		if (Version > Supported || (!bBeforeMigration && Version != Supported)) return false;
	}
	return true;
}

static bool SourceMatches(const FESGTransfer& T, const FESGResult& Source, int64& Fence)
{
	TSharedPtr<FRow> Data;
	if (!Source.bAccepted || !Source.bTerminal || Source.Revision <= 0 || !Source.Reason.IsEmpty() ||
		!Decode(Source.Output, Data)) return false;
	Fence = Int(*Data, TEXT("writer"));
	const bool Arriving = T.Stage == EStage::Admit;
	return Fence > 0 && Str(*Data, TEXT("status")).Equals(Arriving ? TEXT("departed") : TEXT("fenced")) &&
		Str(*Data, TEXT("player")).Equals(T.Player) && Str(*Data, TEXT("character")).Equals(T.Character) &&
		Str(*Data, TEXT("transfer")).Equals(T.TransferId) && Str(*Data, TEXT("origin")).Equals(T.Origin) &&
		Str(*Data, TEXT("destination")).Equals(T.Destination) && Str(*Data, TEXT("catalog")).Equals(T.Catalog) &&
		Str(*Data, TEXT("payload")).Equals(T.Payload) && Int(*Data, TEXT("profile_revision")) == T.ProfileRevision &&
		Int(*Data, TEXT("checkpoint")) == T.Checkpoint && Int(*Data, TEXT("sequence")) == T.Sequence &&
		(Arriving || Int(*Data, TEXT("source_writer")) == T.Writer);
}

static bool SettleClaims(FContext& C, const FAdmission& Work, const FRow& Records)
{
	FRow& Paid = Ensure(C.State(TEXT("rules")), TEXT("transfer_claims"));
	for (const FString& Id : SortedKeys(Records))
	{
		const FRow& Record = *Obj(Records, Id);
		if (Str(Record, TEXT("kind")) != TEXT("claim")) continue;
		const FString Key = Work.Ticket.Character + TEXT("/") + Str(Record, TEXT("claim"));
		if (const FRow* Settled = Obj(Paid, Key))
		{
			if (!Json(*Settled).Equals(Json(Record))) return C.Fail(TEXT("claim_conflict"));
			continue;
		}
		FRow Plan;
		if (!Work.Policy.SettleClaim(Work.Ticket, Record, Plan) || Plan.Values.IsEmpty()) return C.Fail(TEXT("claim_blocked"));
		if (!C.Run(TEXT("rule_plan"), Plan)) return false;
		Paid.SetObjectField(Key, Clone(Record));
	}
	return true;
}

static TArray<FString> ClaimKeys(const FRow& Records)
{
	TArray<FString> Keys;
	for (const auto& Pair : Records.Values)
	{
		const auto& Record = *AsRow(Pair.Value);
		if (Str(Record, TEXT("kind")) == TEXT("claim"))
			Keys.Add(Str(Record, TEXT("payment")) + TEXT("/") + Str(Record, TEXT("claim")));
	}
	Keys.Sort();
	return Keys;
}

static bool Execute(FContext& C, const FRow& A)
{
	const auto Work = Pending().FindRef(Str(A, TEXT("capability"))).Pin();
	if (!Work) return C.Fail(TEXT("host_only"));
	const FESGTransfer& T = Work->Ticket;
	if (C.Request != T.Request || C.Scope != Work->Scope || C.Issuer != T.Player || !Work->Policy.Trust(T)) return C.Fail(TEXT("transfer_denied"));
	FRow& Rules = C.State(TEXT("rules"));
	FRow& Visits = Ensure(Rules, TEXT("transfers"));
	FRow& Index = Ensure(Rules, TEXT("transfer_ids"));
	FRow& Owners = Ensure(Rules, TEXT("portable_owners"));
	const FRow* Previous = Obj(Visits, T.Character);
	if (Previous && Str(*Previous, TEXT("player")) != T.Player) return C.Fail(TEXT("ownership_conflict"));
	const FString Status = Previous ? Str(*Previous, TEXT("status")) : FString();
	const bool Start = T.Stage == EStage::Depart || T.Stage == EStage::Admit;
	const bool Export = T.Stage == EStage::Depart || T.Stage == EStage::Export;
	const bool Install = T.Stage == EStage::Admit || T.Stage == EStage::Return;
	const int64 Writer = Previous ? Int(*Previous, TEXT("writer")) : 0;
	const int64 Checkpoint = Previous ? Int(*Previous, TEXT("checkpoint")) : 0;
	const int64 Sequence = Previous ? Int(*Previous, TEXT("sequence")) : 0;
	if (Start)
	{
		if (Index.HasField(T.TransferId) || T.Sequence || T.Writer || Status == TEXT("active") || Status == TEXT("departed"))
			return C.Fail(TEXT("ownership_conflict"));
		if (T.Checkpoint <= Checkpoint) return C.Fail(TEXT("stale_checkpoint"));
		for (const auto& Pair : Visits.Values)
		{
			const FRow& Other = *AsRow(Pair.Value);
			if (Str(Other, TEXT("player")) == T.Player && (Str(Other, TEXT("status")) == TEXT("active") || Str(Other, TEXT("status")) == TEXT("departed")))
				return C.Fail(TEXT("duplicate_login"));
		}
	}
	else
	{
		if (!Previous || Str(*Previous, TEXT("transfer")) != T.TransferId || Str(*Previous, TEXT("origin")) != T.Origin ||
			Str(*Previous, TEXT("destination")) != T.Destination || !Str(*Previous, TEXT("catalog")).Equals(T.Catalog)) return C.Fail(TEXT("unknown_transfer"));
		if (T.Stage == EStage::Inspect)
		{
			C.Output = Clone(*Previous);
			C.Output->RemoveField(TEXT("records"));
			return true;
		}
		if (T.Writer != Writer || Status != (T.Stage == EStage::Return ? TEXT("departed") : TEXT("active"))) return C.Fail(TEXT("stale_writer"));
		if (T.Stage == EStage::Visit)
		{
			if (T.Sequence != Sequence + 1 || T.Checkpoint != Checkpoint) return C.Fail(TEXT("stale_sequence"));
		}
		else if (T.Checkpoint <= Checkpoint || (T.Stage == EStage::Export && T.Sequence != Sequence))
			return C.Fail(TEXT("stale_checkpoint"));
	}
	if (Previous && T.ProfileRevision < Int(*Previous, TEXT("profile_revision"))) return C.Fail(TEXT("stale_profile"));
	if (Writer >= 9007199254740991LL && T.Stage != EStage::Visit) return C.Fail(TEXT("writer_exhausted"));
	FESGResult Source;
	int64 SourceFence = 0;
	auto Records = MakeShared<FRow>();
	if (Install)
	{
		TSharedPtr<FRow> Decoded;
		if (!DecodeProjection(T.Payload, Decoded) || !Validate(*Decoded, T.Character, Owners)) return C.Fail(TEXT("invalid_projection"));
		if (!Compatible(*Decoded, Work->Policy, true)) return C.Fail(TEXT("incompatible_projection"));
		if (Work->Policy.CommittedSource && (!Work->Policy.CommittedSource(T, Source) || !SourceMatches(T, Source, SourceFence)))
			return C.Fail(TEXT("unconfirmed_source"));
		Records = Decoded.ToSharedRef();
	}
	else if (Previous && Obj(*Previous, TEXT("records"))) Records = Clone(*Obj(*Previous, TEXT("records")));
	const bool Settle = T.Stage == EStage::Return && Work->Policy.SettleClaim;
	const auto IncomingClaims = Settle ? ClaimKeys(*Records) : TArray<FString>();
	const auto Snapshot = Clone(*C.Root);
	FRow Plan;
	if (!Work->Policy.Prepare(T, *Snapshot, *Records, Plan) || !Validate(*Records, T.Character, Owners))
		return C.Fail(TEXT("invalid_projection"));
	if (!Compatible(*Records, Work->Policy, false)) return C.Fail(TEXT("incompatible_projection"));
	if (Settle && IncomingClaims != ClaimKeys(*Records)) return C.Fail(TEXT("claim_conflict"));
	if (!Plan.Values.IsEmpty() && !C.Run(TEXT("rule_plan"), Plan)) return false;
	if (Settle && !SettleClaims(C, *Work, *Records)) return false;

	FRow& Visit = Ensure(Visits, T.Character);
	if (Start)
	{
		Index.SetStringField(T.TransferId, T.Character);
		Visit.RemoveField(TEXT("source_writer"));
		Visit.RemoveField(TEXT("source_revision"));
	}
	if (SourceFence > 0)
	{
		Visit.SetNumberField(TEXT("source_writer"), SourceFence);
		Visit.SetNumberField(TEXT("source_revision"), Source.Revision);
	}
	Visit.SetStringField(TEXT("transfer"), T.TransferId);
	Visit.SetStringField(TEXT("origin"), T.Origin);
	Visit.SetStringField(TEXT("destination"), T.Destination);
	Visit.SetStringField(TEXT("player"), T.Player);
	Visit.SetStringField(TEXT("character"), T.Character);
	Visit.SetStringField(TEXT("catalog"), T.Catalog);
	Visit.SetStringField(TEXT("status"), T.Stage == EStage::Depart ? TEXT("departed") : T.Stage == EStage::Export ? TEXT("fenced") :
		T.Stage == EStage::Return ? TEXT("home") : TEXT("active"));
	Visit.SetNumberField(TEXT("writer"), Writer + int64(T.Stage != EStage::Visit));
	Visit.SetNumberField(TEXT("checkpoint"), T.Checkpoint);
	Visit.SetNumberField(TEXT("sequence"), T.Sequence);
	Visit.SetNumberField(TEXT("profile_revision"), T.ProfileRevision);
	if (const FRow* Old = Obj(Visit, TEXT("records")))
		for (const auto& Pair : Old->Values)
			if (Str(Owners, Pair.Key) == T.Character) Owners.RemoveField(Pair.Key);
	for (const auto& Pair : Records->Values) Owners.SetStringField(Pair.Key, T.Character);
	Visit.SetObjectField(TEXT("records"), Records);
	C.Output = Clone(Visit);
	C.Output->RemoveField(TEXT("records"));
	C.Emit(TEXT("transfer_changed"), *C.Output);
	if (Export) C.Output->SetStringField(TEXT("payload"), Json(*Records));
	return true;
}
}

void RegisterESGTransfer()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_transfer"), &ESG::Travel::Execute);
}

void ESG::SubmitTransfer(TSharedRef<FESQLSession> Session, FESGTransfer Transfer, FESGTransferPolicy Policy,
	TFunction<void(FESGResult)> Reply)
{
	check(IsInGameThread());
	using namespace Travel;
	if (!Policy.Trust || !Policy.Prepare || !Policy.Disclose || !Id(Transfer.Player) || !Id(Transfer.Character) ||
		!Id(Transfer.Origin) || !Id(Transfer.Destination) || Transfer.Origin == Transfer.Destination || !Id(Transfer.TransferId)
		|| Transfer.Catalog.IsEmpty() || Transfer.Catalog.Len() > 128 || Transfer.Catalog.Len() != FCString::Strlen(*Transfer.Catalog)
		|| Transfer.Payload.Len() > 32768 || Transfer.Payload.Len() != FCString::Strlen(*Transfer.Payload) || Transfer.Stage > EStage::Inspect
		|| Transfer.Checkpoint < 1 || Transfer.Checkpoint > 9007199254740991LL || Transfer.ProfileRevision < 1 ||
		Transfer.ProfileRevision > 9007199254740991LL || Transfer.Writer < 0 || Transfer.Writer > 9007199254740991LL ||
		Transfer.Sequence < 0 || Transfer.Sequence > 9007199254740991LL)
	{
		FESGResult Denied;
		Denied.Reason = TEXT("invalid_transfer");
		Reply(MoveTemp(Denied));
		return;
	}
	auto Work = MakeShared<FAdmission>();
	Work->Ticket = MoveTemp(Transfer);
	Work->Policy = MoveTemp(Policy);
	const FESGTransfer& T = Work->Ticket;
	Work->Scope = T.Stage == EStage::Depart || T.Stage == EStage::Return ? T.Origin : T.Destination;
	FJsonObject Input;
	Input.SetNumberField(TEXT("stage"), static_cast<uint8>(T.Stage));
	Input.SetStringField(TEXT("character"), T.Character);
	Input.SetStringField(TEXT("transfer"), T.TransferId);
	Input.SetStringField(TEXT("origin"), T.Origin);
	Input.SetStringField(TEXT("destination"), T.Destination);
	Input.SetStringField(TEXT("catalog"), T.Catalog);
	Input.SetStringField(TEXT("payload"), T.Payload);
	Input.SetNumberField(TEXT("checkpoint"), T.Checkpoint);
	Input.SetNumberField(TEXT("profile_revision"), T.ProfileRevision);
	Input.SetNumberField(TEXT("writer"), T.Writer);
	Input.SetNumberField(TEXT("sequence"), T.Sequence);
	FESGRequest Request;
	Request.Scope = Work->Scope;
	Request.Issuer = T.Player;
	Request.Request = T.Request;
	Request.Now = T.Now;
	Request.Input = Json(Input);
	Request.ExpectedRevision = T.ExpectedRevision;
	Request.bPreview = T.bPreview || T.Stage == EStage::Inspect;
	const FString Token = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Pending().Add(Token, Work);
	Request.Resolve = [Token](const FJsonObject&, const FJsonObject&)
	{
		auto Plan = MakeShared<FJsonObject>();
		Plan->SetStringField(TEXT("do"), TEXT("rule_transfer"));
		Plan->SetStringField(TEXT("capability"), Token);
		return Plan;
	};
	Request.Disclose = [Work](){ return Work->Policy.Disclose(Work->Ticket); };
	Submit(Session, MoveTemp(Request), [Token, Reply = MoveTemp(Reply)](FESGResult Result) mutable
	{
		Pending().Remove(Token);
		Reply(MoveTemp(Result));
	});
}
