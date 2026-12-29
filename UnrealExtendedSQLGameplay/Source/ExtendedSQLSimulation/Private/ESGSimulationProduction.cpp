// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSimulationProduction.h"
#include "ESGSimulationDays.h"
#include "ESGSimulationDefinitions.h"

// A stream holds what a machine has made: a balance up to an applied sequence and the accepted changes
// after it. Answers of single operations are kept in pages of their own rows, so a machine that runs for
// years writes a small row for each part and never grows into the limit of one row.
namespace ESG::Simulation
{
static constexpr int32 PageSize = 32, KeepAnswers = 256, MaxJournal = 256, MaxHolds = 128, MaxProducers = 64;

static FString PageKey(const FString& Resource, int64 Generation, int64 Page) { return FString::Printf(TEXT("%s|%lld|%lld"), *Resource, Generation, Page); }

// The oldest first, and no more than a new stream would keep.
void SplitAnswers(FContext& C, const FString& Resource)
{
	const FRow* Before = Find(*C.Root, TEXT("production"), Resource);
	const FRow* Old = Before ? Obj(*Before, TEXT("receipts")) : nullptr;
	if (!Old) return;
	const auto Kept = Clone(*Old);
	TArray<TPair<int64,FString>> Order;
	for (const FString& Key : SortedKeys(*Kept)) if (const FRow* Answer = Obj(*Kept, Key)) Order.Emplace(Int(*Answer, TEXT("revision")), Key);
	Order.StableSort([](const auto& L, const auto& R) { return L.Key < R.Key; });
	FRow& Stream = Edit(C, TEXT("production"), Resource);
	Stream.RemoveField(TEXT("receipts"));
	const int64 Generation = Int(Stream, TEXT("generation"));
	const int32 First = FMath::Max(0, Order.Num() - KeepAnswers);
	if (First) Stream.SetNumberField(TEXT("forgotten"), Order[First - 1].Key);
	if (Order.IsEmpty()) return;
	Stream.SetNumberField(TEXT("first_page"), 0);
	Stream.SetNumberField(TEXT("last_page"), (Order.Num() - First - 1) / PageSize);
	for (int32 I = First; I < Order.Num(); ++I)
	{
		auto Answer = Clone(*Obj(*Kept, Order[I].Value));
		// The text of the request is only compared. A digest of it does the same in 32 letters.
		Answer->SetStringField(TEXT("intent"), Digest(Str(*Answer, TEXT("intent"))));
		Ensure(Table(C, TEXT("receipts")), PageKey(Resource, Generation, (I - First) / PageSize)).SetObjectField(Order[I].Value, Answer);
	}
}

static const FRow* AnswerTo(const FRow& Root, const FString& Resource, const FRow& Stream, const FString& Operation)
{
	const FRow* All = Rows(Root, TEXT("receipts"));
	for (int64 Page = Int(Stream, TEXT("last_page"), -1); All && Page >= FirstPage(Stream); --Page)
		if (const FRow* Answers = Obj(*All, PageKey(Resource, Int(Stream, TEXT("generation")), Page)))
			if (const FRow* Answer = Obj(*Answers, Operation)) return Answer;
	return nullptr;
}

static void KeepAnswer(FContext& C, const FString& Resource, const FString& Operation, const TSharedRef<FRow>& Answer)
{
	FRow& Stream = Edit(C, TEXT("production"), Resource);
	const int64 Generation = Int(Stream, TEXT("generation")), Most = FMath::Max<int64>(1, Int(Stream, TEXT("keep"), KeepAnswers) / PageSize);
	int64 First = FirstPage(Stream), Last = Int(Stream, TEXT("last_page"), -1);
	FRow& All = Table(C, TEXT("receipts"));
	const FRow* Open = Last >= 0 ? Obj(All, PageKey(Resource, Generation, Last)) : nullptr;
	if (!Open || Open->Values.Num() >= PageSize) ++Last;
	Ensure(All, PageKey(Resource, Generation, Last)).SetObjectField(Operation, Answer);
	while (Last - First >= Most + 1)
	{
		// Remember how far the forgotten answers went. A retry from that time is refused, not repeated.
		int64 Newest = Int(Stream, TEXT("forgotten"));
		Each(Obj(All, PageKey(Resource, Generation, First)), [&](const FString&, const FRow& Row) { Newest = FMath::Max(Newest, Int(Row, TEXT("revision"))); });
		Stream.SetNumberField(TEXT("forgotten"), Newest);
		All.RemoveField(PageKey(Resource, Generation, First++));
	}
	Stream.SetNumberField(TEXT("first_page"), First);
	Stream.SetNumberField(TEXT("last_page"), Last);
}

static int64 HeldAt(const FRow& Stream, int64 Now)
{
	int64 Held = 0;
	Each(Obj(Stream, TEXT("holds")), [&](const FString&, const FRow& Claim) { if (Now < Int(Claim, TEXT("until"))) Held += FMath::Max<int64>(0, Int(Claim, TEXT("amount"))); });
	return Held;
}

/** The described line of a machine that works, or null. */
static const FRow* LineOf(const FRow& Root, const FRow& Stream)
{
	int64 Version = Int(Stream, TEXT("use_version"));
	const FRow* Line = Bool(Stream, TEXT("closed")) ? nullptr : Defined(Root, TEXT("line"), Str(Stream, TEXT("use")), Version);
	return Line && Int(*Line, TEXT("every")) > 0 ? Line : nullptr;
}

/** A described machine makes its units by itself, by the time of the days. Whoever looks at the tray or takes from it
 * counts what has been made since the last time. A full tray stops the machine, and the next unit begins when there is
 * room again. */
static void CountMade(const FContext& C, FRow& Stream)
{
	const FRow* Line = LineOf(*C.Root, Stream);
	if (!Line) return;
	const int64 Every = Int(*Line, TEXT("every")), Now = DayTime(Day::Read(*C.Root), C.Now), Since = Int(Stream, TEXT("made_at"), Now), Balance = Int(Stream, TEXT("balance"));
	const int64 Space = FMath::Max<int64>(0, Int(Stream, TEXT("room"), MAX_int32) - Balance - Int(Stream, TEXT("pending")));
	const int64 Made = FMath::Max<int64>(0, Now - Since) / Every, Added = FMath::Min(Made, Space);
	Stream.SetNumberField(TEXT("made_at"), Added < Space ? Since + Made * Every : Now);
	if (Added) Stream.SetNumberField(TEXT("balance"), Balance + Added);
}

void ShowLine(const FRow& Root, const FRow& Stream, FRow& Out)
{
	const FRow* Line = LineOf(Root, Stream);
	if (!Line) return;
	const Day::FClock Clock = Day::Read(Root);
	const bool bFull = Int(Stream, TEXT("balance")) + Int(Stream, TEXT("pending")) >= Int(Stream, TEXT("room"), MAX_int32);
	const int64 Every = Int(*Line, TEXT("every")), Next = bFull ? LastTick : WorldTime(Clock, Int(Stream, TEXT("made_at")) + Every);
	Out.SetNumberField(TEXT("next"), Next < LastTick ? Next : -1);
	Out.SetNumberField(TEXT("every"), FMath::Max<int64>(1, int64(double(Every) / 86400000. * double(Clock.Length))));
}

bool AdoptLine(FContext& C, const FString& Resource)
{
	FRow& Stream = Edit(C, TEXT("production"), Resource);
	// What was made up to now counts by the old description.
	CountMade(C, Stream);
	int64 Newest = 0;
	const FRow* Line = Defined(*C.Root, TEXT("line"), Str(Stream, TEXT("use")), Newest);
	if (!Line) return false;
	if (Str(*Line, TEXT("unit")) != Str(Stream, TEXT("unit")) && Int(Stream, TEXT("balance")) + Int(Stream, TEXT("pending")) > 0) return false;
	Stream.SetNumberField(TEXT("use_version"), Newest);
	for (const TCHAR* Field : {TEXT("unit"), TEXT("room"), TEXT("post"), TEXT("keep"), TEXT("fold")})
		if (const FValue V = Line->TryGetField(Field)) Stream.SetField(Field, V);
		else Stream.RemoveField(Field);
	return true;
}

static TSharedRef<FRow> StreamView(const FContext& C, const FRow& Stream, int64 Delivered)
{
	const int64 Now = C.Now, Balance = Int(Stream, TEXT("balance")), Pending = Int(Stream, TEXT("pending")), Held = HeldAt(Stream, Now);
	auto Out = MakeShared<FRow>();
	Out->SetNumberField(TEXT("revision"), Int(Stream, TEXT("revision"), 1));
	Out->SetNumberField(TEXT("held"), Held);
	Out->SetNumberField(TEXT("available"), Balance - Held);
	Out->SetNumberField(TEXT("display"), Balance + Pending);
	Out->SetNumberField(TEXT("applied"), Int(Stream, TEXT("applied")));
	Out->SetNumberField(TEXT("admitted"), Int(Stream, TEXT("admitted")));
	Out->SetNumberField(TEXT("balance"), Balance);
	Out->SetNumberField(TEXT("pending"), Pending);
	Out->SetNumberField(TEXT("delivered"), Delivered);
	Out->SetBoolField(TEXT("closed"), Bool(Stream, TEXT("closed")));
	Out->SetBoolField(TEXT("retired"), Bool(Stream, TEXT("retired")));
	ShowLine(*C.Root, Stream, *Out);
	return Out;
}

static void AnnounceStream(FContext& C, const FString& Resource, const FRow& Stream, const FRow& View, const FString& Action, const FString& Operation, const FString& Recipient)
{
	auto Event = Clone(View);
	Event->SetStringField(TEXT("resource"), Resource);
	Event->SetNumberField(TEXT("generation"), Int(Stream, TEXT("generation")));
	Event->SetStringField(TEXT("unit"), Str(Stream, TEXT("unit")));
	Event->SetStringField(TEXT("action"), Action);
	if (!Operation.IsEmpty()) Event->SetStringField(TEXT("operation"), Operation);
	if (!Recipient.IsEmpty()) Event->SetStringField(TEXT("recipient"), Recipient);
	Report(C, TEXT("production_changed"), Event, FString::Printf(TEXT("%s|%s|%lld|%s|%s"), *Resource, *RunOf(Stream), Int(Stream, TEXT("revision"), 1), *Action, *Operation));
}

/** Take accepted changes into the balance, in their order and up to a sequence. */
static bool Fold(FContext& C, FRow& Stream, int64 Through)
{
	int64 Applied = Int(Stream, TEXT("applied")), Balance = Int(Stream, TEXT("balance")), Pending = Int(Stream, TEXT("pending"));
	FRow& Journal = Ensure(Stream, TEXT("journal"));
	while (Applied < Through)
	{
		const FString Sequence = LexToString(++Applied);
		const int64 Delta = Positive(Journal, Sequence);
		if (!Delta) return C.Fail(TEXT("missing_delta"));
		Balance += Delta;
		Pending -= Delta;
		Journal.RemoveField(Sequence);
	}
	Stream.SetNumberField(TEXT("applied"), Applied);
	Stream.SetNumberField(TEXT("balance"), Balance);
	Stream.SetNumberField(TEXT("pending"), Pending);
	return true;
}

static bool Open(FContext& C, const FRow& Given, const FString& Resource, int64 Generation)
{
	const auto Whole = Completed(C, TEXT("line"), Given);
	if (!Whole) return false;
	const FRow& A = *Whole;
	const FRow* Old = Known(*C.Root, TEXT("production"), Resource);
	// A machine that was cleared away leaves nothing to its owner. The next one of that name may belong to somebody else.
	const bool bInUse = Old && !Bool(*Old, TEXT("retired"));
	if (C.bResolvedIntent || (bInUse && Old->HasField(TEXT("owner")) && Str(*Old, TEXT("owner")) != C.Issuer)) return C.Fail(TEXT("wrong_owner"));
	if (bInUse || (Old && Generation <= Int(*Old, TEXT("generation")))) return C.Fail(TEXT("generation_busy"));
	if (!Id(Str(A, TEXT("unit"))) || !OptionalIds(A, {TEXT("owner")}) || !OptionalIntegers(A, {TEXT("balance")}, 0, MAX_int32) || !OptionalIntegers(A, {TEXT("room")}, 1, MAX_int32) ||
		!OptionalIntegers(A, {TEXT("keep")}, PageSize, 4096) || !OptionalFields(A, EJson::Boolean, {TEXT("fold")}) || Int(A, TEXT("balance")) > Int(A, TEXT("room"), MAX_int32)) return C.Fail(TEXT("invalid_resource"));
	if (Old && Find(*C.Root, TEXT("ended"), TEXT("production|") + Resource)) Forget(C, TEXT("production|") + Resource);
	if (Find(*C.Root, TEXT("production"), Resource)) DropRow(C, TEXT("production"), Resource);
	FRow& New = Edit(C, TEXT("production"), Resource);
	BeBorn(C, New);
	New.SetNumberField(TEXT("generation"), Generation);
	New.SetNumberField(TEXT("balance"), Int(A, TEXT("balance")));
	New.SetStringField(TEXT("unit"), Str(A, TEXT("unit")));
	New.SetNumberField(TEXT("revision"), 1);
	for (const TCHAR* Field : {TEXT("owner"), TEXT("room"), TEXT("keep"), TEXT("fold"), TEXT("use"), TEXT("use_version")}) if (const FValue V = A.TryGetField(Field)) New.SetField(Field, V);
	if (A.HasField(TEXT("use")))
	{
		if (!Str(A, TEXT("post")).IsEmpty()) New.SetStringField(TEXT("post"), Str(A, TEXT("post")));
		New.SetNumberField(TEXT("made_at"), DayTime(Day::Read(*C.Root), C.Now));
	}
	C.Output = StreamView(C, New, 0);
	return true;
}

static bool Inspect(FContext& C, const FString& Resource, const FRow& Kept)
{
	FRow Stream = Kept;
	CountMade(C, Stream);
	C.Output = StreamView(C, Stream, 0);
	const FRow* Credits = Find(*C.Root, TEXT("credits"), C.Issuer);
	C.Output->SetNumberField(TEXT("credited"), Credits ? Int(*Credits, Str(Stream, TEXT("unit"))) : 0);
	return true;
}

/** A producer that numbers its parts needs no answer to be kept. The last number is the whole evidence. */
static bool FromProducer(FContext& C, const FRow& A, const FString& Resource, bool& bRepeated)
{
	const FString Producer = Str(A, TEXT("producer"));
	const int64 Number = Positive(A, TEXT("number"), 0, LastTick);
	FRow& Producers = Ensure(Edit(C, TEXT("production"), Resource), TEXT("producers"));
	const int64 Last = Int(Producers, Producer);
	if (!Id(Producer) || !Number || (!Producers.HasField(Producer) && Producers.Values.Num() >= MaxProducers)) return C.Fail(TEXT("invalid_producer"));
	bRepeated = Number <= Last;
	if (Number > Last + 1) return C.Fail(TEXT("producer_gap"));
	if (!bRepeated) Producers.SetNumberField(Producer, Number);
	return true;
}

static bool Production(FContext& C, const FRow& A)
{
	const FString Resource = Str(A, TEXT("resource")), Op = Str(A, TEXT("action")), Key = Str(A, TEXT("operation")), Recipient = Str(A, TEXT("recipient"));
	const FRow* Known_ = Known(*C.Root, TEXT("production"), Resource);
	const int64 Generation = Positive(A, TEXT("generation"), Known_ && Op != TEXT("open") ? Int(*Known_, TEXT("generation")) : 1);
	if (!Id(Resource) || !Generation) return C.Fail(TEXT("invalid_resource"));
	if (Op == TEXT("open")) return Open(C, A, Resource, Generation);
	if (C.bResolvedIntent && (!Known_ || Str(*Known_, TEXT("owner")) != C.Issuer)) return C.Fail(TEXT("not_visible"));
	if (C.bResolvedIntent && Op == TEXT("append")) return C.Fail(TEXT("host_only"));
	if (!Known_ || Int(*Known_, TEXT("generation")) != Generation) return C.Fail(TEXT("stale_generation"));
	if (IsDamaged(TEXT("production"), Resource, *Known_)) return C.Fail(TEXT("damaged_row"));
	if (Op == TEXT("inspect")) return Inspect(C, Resource, *Known_);
	const bool bAppend = Op == TEXT("append"), bNumbered = bAppend && A.HasField(TEXT("producer"));
	if (!bAppend && Known_->HasField(TEXT("owner")) && Str(*Known_, TEXT("owner")) != C.Issuer) return C.Fail(TEXT("wrong_owner"));
	if (!bNumbered && !Id(Key)) return C.Fail(TEXT("missing_operation"));
	const bool bLive = Find(*C.Root, TEXT("production"), Resource) != nullptr;
	if (bLive) SplitAnswers(C, Resource);
	Known_ = Known(*C.Root, TEXT("production"), Resource);
	// The name of the machine is no part of what was asked, because it may have got another one meanwhile.
	auto Asked = MakeShared<FRow>(A);
	Asked->RemoveField(TEXT("resource"));
	const FString Intent = Digest(Json(*Asked));
	if (!bNumbered)
	{
		if (const FRow* Answer = AnswerTo(*C.Root, Resource, *Known_, Key))
		{
			// The same operation again, however often and under whatever request it comes. Nothing happens twice.
			// Answers of earlier releases count it in.
			const FString Kept = Str(*Answer, TEXT("intent"));
			if ((Kept != Intent && Kept != Digest(Json(A))) || Str(*Answer, TEXT("issuer"), C.Issuer) != C.Issuer) return C.Fail(TEXT("operation_conflict"));
			C.Output = Clone(*Answer);
			C.Output->RemoveField(TEXT("intent"));
			C.Output->RemoveField(TEXT("issuer"));
			return true;
		}
		if (A.HasField(TEXT("revision")) && Known_->HasField(TEXT("forgotten")) && Int(A, TEXT("revision"), -1) <= Int(*Known_, TEXT("forgotten"))) return C.Fail(TEXT("expired_operation"));
	}
	if (!bLive || Bool(*Known_, TEXT("retired"))) return C.Fail(TEXT("retired"));
	if (A.HasField(TEXT("revision")) && Int(A, TEXT("revision"), -1) != Int(*Known_, TEXT("revision"), 1)) return C.Fail(TEXT("stale_production"));
	bool bRepeated = false;
	if (bNumbered && !FromProducer(C, A, Resource, bRepeated)) return false;
	if (bRepeated)
	{
		C.Output = StreamView(C, *Find(*C.Root, TEXT("production"), Resource), 0);
		C.Output->SetBoolField(TEXT("repeated"), true);
		return true;
	}
	FRow& Stream = Edit(C, TEXT("production"), Resource);
	CountMade(C, Stream);
	FRow& Holds = Ensure(Stream, TEXT("holds"));
	for (const FString& Hold_ : SortedKeys(Holds)) if (const FRow* Claim = Obj(Holds, Hold_); !Claim || C.Now >= Int(*Claim, TEXT("until"))) Holds.RemoveField(Hold_);
	const int64 Applied = Int(Stream, TEXT("applied")), Admitted = Int(Stream, TEXT("admitted"));
	int64 Delivered = 0;
	if (bAppend)
	{
		const int64 Delta = Positive(A, TEXT("amount"));
		if (Delta && Bool(Stream, TEXT("fold")) && Admitted - Applied >= MaxJournal && !Fold(C, Stream, Admitted - MaxJournal / 2)) return false;
		if (!Delta || Bool(Stream, TEXT("closed")) || Int(Stream, TEXT("balance")) + Int(Stream, TEXT("pending")) + Delta > Int(Stream, TEXT("room"), MAX_int32) ||
			Admitted - Int(Stream, TEXT("applied")) >= MaxJournal) return C.Fail(TEXT("production_blocked"));
		Ensure(Stream, TEXT("journal")).SetNumberField(LexToString(Admitted + 1), Delta);
		Stream.SetNumberField(TEXT("admitted"), Admitted + 1);
		Stream.SetNumberField(TEXT("pending"), Int(Stream, TEXT("pending")) + Delta);
	}
	else if (Op == TEXT("hold"))
	{
		const int64 Amount = Positive(A, TEXT("amount")), Ttl = Positive(A, TEXT("ttl"), 0, LastTick - C.Now);
		if (!Amount || !Ttl || !Id(Recipient) || Amount > Int(Stream, TEXT("balance")) - HeldAt(Stream, C.Now) || Bool(Stream, TEXT("closed")) || Holds.Values.Num() >= MaxHolds) return C.Fail(TEXT("hold_unavailable"));
		FRow& Claim = Ensure(Holds, Key);
		Claim.SetNumberField(TEXT("until"), C.Now + Ttl);
		Claim.SetNumberField(TEXT("amount"), Amount);
		Claim.SetStringField(TEXT("recipient"), Recipient);
	}
	else if (Op == TEXT("release"))
	{
		if (!Obj(Holds, Str(A, TEXT("hold")))) return C.Fail(TEXT("stale_hold"));
		Holds.RemoveField(Str(A, TEXT("hold")));
	}
	else if (Op == TEXT("flush") || Op == TEXT("withdraw") || Op == TEXT("close") || Op == TEXT("pickup"))
	{
		const bool bPickup = Op == TEXT("pickup"), bClose = Op == TEXT("close");
		if (Bool(Stream, TEXT("closed")) != bPickup) return C.Fail(TEXT("wrong_custody"));
		const int64 Through = bClose || bPickup ? Admitted : Int(A, TEXT("through"), -1);
		if (Through < Applied || Through > Admitted || Int(A, TEXT("applied"), -1) != Applied) return C.Fail(TEXT("stale_prefix"));
		if (!Fold(C, Stream, Through)) return false;
		if (bClose && HeldAt(Stream, C.Now)) return C.Fail(TEXT("outstanding_hold"));
		if (bClose) Stream.SetBoolField(TEXT("closed"), true);
		if (Op == TEXT("withdraw") || bPickup)
		{
			const int64 Balance = Int(Stream, TEXT("balance"));
			Delivered = bPickup ? Balance : Positive(A, TEXT("amount"));
			if (A.HasField(TEXT("hold")))
			{
				const FRow* Claim = Obj(Holds, Str(A, TEXT("hold")));
				if (!Claim || Str(*Claim, TEXT("recipient")) != Recipient || Delivered != Int(*Claim, TEXT("amount"))) return C.Fail(TEXT("stale_hold"));
				Holds.RemoveField(Str(A, TEXT("hold")));
			}
			// Steps of its own say themselves whether there is room. Without them the caller has to know.
			const bool bSpace = Bool(A, TEXT("space"), !Arr(A, TEXT("actions")).IsEmpty());
			if (!Id(Recipient) || (!bPickup && !Delivered) || Delivered > Balance - HeldAt(Stream, C.Now) || !bSpace) return C.Fail(TEXT("transfer_blocked"));
			Stream.SetNumberField(TEXT("balance"), Balance - Delivered);
			Stream.SetNumberField(TEXT("taken"), Int(Stream, TEXT("taken")) + 1);
			if (bPickup) Stream.SetBoolField(TEXT("retired"), true);
		}
	}
	else return C.Fail(TEXT("unknown_operation"));
	Stream.SetNumberField(TEXT("revision"), Int(Stream, TEXT("revision"), 1) + 1);
	const FString Unit = Str(Stream, TEXT("unit"));
	const auto View = StreamView(C, Stream, Delivered);
	// Whoever takes something out names the operation. After a refusal another name must not bring other luck.
	const FString Fate = FString::Printf(TEXT("sim|tray|%s|%s|"), *Resource, *RunOf(Stream)) + (Delivered ? LexToString(Int(Stream, TEXT("taken"))) : Op + TEXT("|") + Key);
	AnnounceStream(C, Resource, Stream, *View, Op, Key, Recipient);
	if (!bNumbered)
	{
		auto Answer = Clone(*View);
		Answer->SetStringField(TEXT("intent"), Intent);
		Answer->SetStringField(TEXT("issuer"), C.Issuer);
		KeepAnswer(C, Resource, Key, Answer);
	}
	const auto& Actions = Arr(A, TEXT("actions"));
	if (Delivered && Actions.IsEmpty())
	{
		// Nobody has taken the units yet. They wait on the account of the recipient.
		FRow& Credits = Edit(C, TEXT("credits"), Recipient);
		const int64 Total = Int(Credits, Unit) + Delivered;
		if (Total > LastTick) return C.Fail(TEXT("overflow"));
		Credits.SetNumberField(Unit, Total);
	}
	if (Bool(Stream, TEXT("retired"))) Close(C, TEXT("production"), Resource, {TEXT("journal"), TEXT("holds"), TEXT("producers")});
	// These steps belong to the accepted operation. They run once with it, and a refusal takes back both.
	FRow Names;
	Names.SetStringField(TEXT("resource"), Resource);
	Names.SetStringField(TEXT("unit"), Unit);
	Names.SetNumberField(TEXT("amount"), Delivered ? Delivered : Int(A, TEXT("amount")));
	if (!Recipient.IsEmpty()) Names.SetStringField(TEXT("recipient"), Recipient);
	const FOccasion Own(C, Fate);
	// They are for whoever gets the units, also when the host sends the order.
	if (!Authored(C, Actions, Recipient, Names)) return false;
	C.Output = View;
	return C.Error.IsEmpty();
}

bool SettleHolds(FContext& C, const FString& Resource)
{
	FRow& Stream = Edit(C, TEXT("production"), Resource);
	FRow& Holds = Ensure(Stream, TEXT("holds"));
	for (const FString& Key : SortedKeys(Holds))
	{
		const FRow* Claim = Obj(Holds, Key);
		if (Claim && C.Now < Int(*Claim, TEXT("until"))) continue;
		const FString Recipient = Claim ? Str(*Claim, TEXT("recipient")) : FString();
		Holds.RemoveField(Key);
		AnnounceStream(C, Resource, Stream, *StreamView(C, Stream, 0), TEXT("hold_expired"), Key, Recipient);
	}
	return C.Error.IsEmpty();
}

/** Take credited units out again, for example when the bag has room. */
static bool Credit(FContext& C, const FRow& A)
{
	const FString Recipient = Str(A, TEXT("recipient"), C.Issuer), Unit = Str(A, TEXT("unit"));
	if (C.bResolvedIntent && Recipient != C.Issuer) return C.Fail(TEXT("wrong_holder"));
	const FRow* Credits = Find(*C.Root, TEXT("credits"), Recipient);
	const int64 Total = Credits ? Int(*Credits, Unit) : 0, Amount = Positive(A, TEXT("amount"), Total, LastTick);
	if (!Id(Recipient) || !Id(Unit) || !Amount) return C.Fail(TEXT("insufficient"));
	// The expected total makes a repeated request harmless: the first one has changed it.
	if (A.HasField(TEXT("expect")) && Int(A, TEXT("expect"), -1) != Total) return C.Fail(TEXT("credit_changed"));
	if (Amount > Total) return C.Fail(TEXT("insufficient"));
	FRow& Account = Edit(C, TEXT("credits"), Recipient);
	if (Amount == Total) Account.RemoveField(Unit);
	else Account.SetNumberField(Unit, Total - Amount);
	if (Account.Values.IsEmpty()) Table(C, TEXT("credits")).RemoveField(Recipient);
	FRow Names;
	Names.SetStringField(TEXT("recipient"), Recipient);
	Names.SetStringField(TEXT("unit"), Unit);
	Names.SetNumberField(TEXT("amount"), Amount);
	const int64 Taken = Int(Header(C), TEXT("credit_sequence")) + 1;
	Header(C).SetNumberField(TEXT("credit_sequence"), Taken);
	const FOccasion Fate(C, FString::Printf(TEXT("sim|credit|%s|%s|%lld"), *Recipient, *Unit, Taken));
	if (!Authored(C, Arr(A, TEXT("actions")), Recipient, Names)) return false;
	auto Event = MakeShared<FRow>();
	Event->SetStringField(TEXT("recipient"), Recipient);
	Event->SetStringField(TEXT("unit"), Unit);
	Event->SetNumberField(TEXT("amount"), Amount);
	Event->SetNumberField(TEXT("left"), Total - Amount);
	Report(C, TEXT("simulation_credit_taken"), Event, FString::Printf(TEXT("%s|%s|%lld"), *Recipient, *Unit, Taken));
	C.Output = MakeShared<FRow>();
	C.Output->SetNumberField(TEXT("amount"), Amount);
	C.Output->SetNumberField(TEXT("value"), Total - Amount);
	return true;
}

bool RegisterProduction()
{
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_production"), &ESG::Simulation::Production, TEXT("resource:id action:open|append|hold|release|flush|withdraw|close|pickup|inspect generation:count? operation:id? use:id? use_version:count? unit:id? balance:int? owner:id? room:count? keep:count? fold:bool? amount:count? recipient:id? ttl:count? hold:id? through:int? applied:int? space:bool? revision:int? producer:id? number:count? actions:steps? > revision:int held:int available:int display:int applied:int admitted:int balance:int pending:int delivered:int closed:bool retired:bool next:int? every:int? credited:int? repeated:bool?"));
	FESGContext::Register(TEXT("simulation"), TEXT("simulation_credit"), &ESG::Simulation::Credit, TEXT("unit:id recipient:id? amount:count? expect:int? actions:steps? > amount:int value:int"));
	return true;
}
}
