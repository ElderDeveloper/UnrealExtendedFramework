// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"

// How much fits into one plan, and the work of a command that goes on in the next ones.
namespace ESGEffects
{
// A plan holds 256 events, 256 calls and, under the shipped limits, 30000 steps of the database. A page of the clock leaves
// some of them for what other features add. Due work that a command settles first leaves room for the command.
static constexpr int32 PlanEvents = 232, ClockEvents = 176, AdmissionEvents = 96;
static constexpr int32 PlanSteps = 25000, ClockSteps = 26000, AdmissionSteps = 12000, MostSteps = 28000;
static constexpr int32 PlanCalls = 200, ClockCalls = 160;
// What one row costs there, about. An old event leaves for each new one.
static constexpr int32 EventSteps = 52, RecordSteps = 47, DropSteps = 34, PersonSteps = 66, ValueSteps = 108, SourceSteps = 34;

/** Sum over the rows that differ between two versions of a table. A plan puts another object in the place of a row that it
 * changes, so nearly all of them are compared at once. */
static int32 WeighRows(const FJsonObject* Old, const FJsonObject* New, TFunctionRef<int32(const FJsonObject*,const FJsonObject*)> Row)
{
	if (Old == New) return 0;
	auto AsRow = [](const TSharedPtr<FJsonValue>& V) { return V && V->Type == EJson::Object ? V->AsObject().Get() : nullptr; };
	int32 Sum = 0;
	if (New)
		for (const auto& Pair : New->Values)
		{
			const auto* Slot = Old ? Old->Values.Find(Pair.Key) : nullptr;
			if (Slot && (*Slot == Pair.Value || Same(**Slot,*Pair.Value))) continue;
			Sum += Row(Slot ? AsRow(*Slot) : nullptr,AsRow(Pair.Value));
		}
	if (Old)
		for (const auto& Pair : Old->Values)
			if (!New || !New->Values.Contains(Pair.Key)) Sum += Row(AsRow(Pair.Value),nullptr);
	return Sum;
}

/** What the rows cost that this plan has changed so far, here and on the owners of attributes. */
int32 FEffects::Weight() const
{
	int32 Steps = C.Events.Num() * EventSteps;
	if (!C.Found) return Steps;
	const auto* Old = Obj(*C.Found,TEXT("effects"));
	const auto& New = Rows();
	TSet<FString> Names;
	for (const auto* Module : {Old,&New})
		if (Module) for (const auto& Pair : Module->Values) if (Pair.Value->Type == EJson::Object) Names.Add(FString(*Pair.Key));
	for (const FString& Name : Names)
		Steps += WeighRows(Old ? Obj(*Old,Name) : nullptr,Obj(New,Name),[](const FJsonObject*, const FJsonObject* Now) { return Now ? RecordSteps : DropSteps; });
	auto People = [](const FJsonObject& Root) { const auto* Module = Obj(Root,TEXT("attributes")); return Module ? Obj(*Module,TEXT("owners")) : nullptr; };
	return Steps + WeighRows(People(*C.Found),People(*C.Root),[](const FJsonObject* A, const FJsonObject* B)
	{
		auto Part = [&](const TCHAR* Name, int32 Each)
		{
			return WeighRows(A ? Obj(*A,Name) : nullptr,B ? Obj(*B,Name) : nullptr,[Each](const FJsonObject*, const FJsonObject*) { return Each; });
		};
		return PersonSteps + Part(TEXT("attributes"),ValueSteps) + Part(TEXT("sources"),SourceSteps);
	});
}

/** The same, about. The rows are only compared when this could reach the limit. */
int32 FEffects::Cost(int32 Limit)
{
	const int32 Guess = Spent.Steps + (Edits - Spent.Edits) * RecordSteps + (Calls - Spent.Calls) * (PersonSteps + SourceSteps + 2*ValueSteps) + (C.Events.Num() - Spent.Events) * EventSteps;
	if (Guess < Limit) return Guess;
	Spent = FSpent{Weight(),Edits,Calls,C.Events.Num()};
	return Spent.Steps;
}

FSize FEffects::PageSize() const
{
	if (!bClock) return FSize{PlanEvents,PlanSteps};
	if (bAdmitting) return FSize{AdmissionEvents,AdmissionSteps};
	return FSize{ClockEvents * PageShare / 32,ClockSteps * PageShare / 32};
}
FSize FEffects::Room()
{
	const FSize Page = PageSize();
	if (Calls >= (bClock ? ClockCalls : PlanCalls)) return FSize();
	return FSize{Page.Events - C.Events.Num(),Page.Steps - Cost(Page.Steps)};
}
bool FEffects::IsFull()
{
	const FSize Left = Room();
	return Left.Events <= 0 || Left.Steps <= 0;
}
bool FEffects::IsOver() { return Cost(MostSteps) > MostSteps; }
bool FEffects::Yields() { return (bProgress || !bFresh) && IsFull(); }

FSize FEffects::CostOf(int32 Events, int32 Records, int32 Drops, int32 People, int32 Values, int32 Sources)
{
	return FSize{Events,Events * EventSteps + Records * RecordSteps + Drops * DropSteps + People * PersonSteps + Values * ValueSteps + Sources * SourceSteps};
}

bool FEffects::Piece(bool bCareful, bool& bStop, TFunctionRef<bool()> Body, TFunctionRef<void(const FString&)> Refused)
{
	++Pieces;
	if (!bCareful) return Body() && C.Error.IsEmpty();
	auto Work = [&] { return Edits + Calls + C.Events.Num(); };
	const int32 Before = Work();
	FString Refusal;
	if (Try([&] { return Body() && (!IsOver() || C.Fail(TEXT("plan_too_large"))); },Refusal)) { bProgress |= Work() != Before; return true; }
	if (IsCapacity(Refusal))
	{
		// The page is full. Only on a page of its own does that mean that the piece can never fit.
		if (bProgress || !bFresh) { bStop = true; return false; }
		Refusal = TEXT("too_large");
	}
	Refused(Refusal);
	bProgress = true;
	return C.Error.IsEmpty();
}

bool FEffects::HasRows(const TCHAR* Name) const
{
	const auto* Rows_ = Family(Name);
	return Rows_ && !Rows_->Values.IsEmpty();
}

bool FEffects::IsOwn(const TCHAR* Name) const
{
	const auto* Module = C.Found ? Obj(*C.Found,TEXT("effects")) : nullptr;
	const auto* Before = Module ? Obj(*Module,Name) : nullptr;
	return C.Found && (!Before || Before->Values.IsEmpty());
}

/** The reason under which a chosen member is held or let go, or nothing if it has that state already. */
static FString ReasonFor(const FJsonObject& Chore, const FJsonObject& M)
{
	const auto* Freezes = Obj(M,TEXT("freezes"));
	const auto* Silences = Obj(M,TEXT("silences"));
	auto Held = [&](const FString& Reason) { return !Reason.IsEmpty() && ((Freezes && Freezes->HasField(Reason)) || (Silences && Silences->HasField(Reason))); };
	const FString Reason = Str(Chore,TEXT("reason")), Other = Str(Chore,TEXT("or_reason"));
	if (Str(Chore,TEXT("do")) == TEXT("stop")) return Held(Reason) ? FString() : Reason;
	return Held(Other) ? Other : Held(Reason) ? Reason : FString();
}

// Each member on its own, as of the moment of the command. One that cannot end now is over all the same and gives its
// value back as soon as Attributes takes it.
bool FEffects::Carry(FJsonObject& Chore)
{
	const FString What = Str(Chore,TEXT("do")), Owner = Str(Chore,TEXT("owner")), Why = Str(Chore,TEXT("why"));
	const bool bStops = What == TEXT("stop"), bHolds = bStops || What == TEXT("keep"), bRetires = What == TEXT("retire");
	const EEnd How = bRetires ? EEnd::Retired : What == TEXT("move") ? EEnd::Moved : EEnd::Removed;
	const TGuardValue<int64> Moment(C.Now,Int(Chore,TEXT("at"),C.Now));
	// Its events still name whoever gave the command.
	const TGuardValue<FString> Actor(C.Issuer,Str(Chore,TEXT("issuer"),C.Issuer));
	const TGuardValue<FString> Leaving(Retiring,bRetires ? Owner : Retiring);
	const TGuardValue<bool> Isolated(bIsolate,true);
	const FList Handles = Arr(Chore,TEXT("handles"));
	TArray<FString> Groups;
	for (const auto& V : Arr(Chore,TEXT("groups"))) if (V->Type == EJson::String) Groups.AddUnique(V->AsString());
	int64 Count = Int(Chore,TEXT("count"));
	int32 Next = 0;
	bool bStop = false;
	for (; Next < Handles.Num(); ++Next)
	{
		const FString Handle = Handles[Next]->Type == EJson::String ? Handles[Next]->AsString() : FString();
		const auto M = Hold(Handle);
		const FString Reason = M && bHolds ? ReasonFor(Chore,*M) : FString();
		if (!M || (bHolds && Reason.IsEmpty())) continue;
		if (Yields()) { bStop = true; break; }
		bool bDone = true;
		// The members of a stack decide together, once all of them are done.
		const bool bShared = Find(TEXT("groups"),Str(*M,TEXT("group"))) != nullptr;
		Piece(true,bStop,[&]
		{
			if (!bHolds) return End(Handle,C.Now,How,Why);
			// Whoever waits for readable attributes notices every change of them.
			const bool bShelves = Reason == TEXT("@set");
			if (bShelves) Watch(Handle,false);
			const bool bOk = Pause(Handle,Reason,bStops,Bool(Chore,TEXT("ticks_only")),Str(Chore,TEXT("resume"),TEXT("keep")),false);
			if (bShelves) Watch(Handle,true);
			return bOk && (bShared || Sync(Str(*M,TEXT("group"))));
		},[&](const FString& Refusal)
		{
			bDone = false;
			if (!bHolds) Stick(Handle,Refusal,How,Why);
			else if (const auto* Rest = Member(Handle)) Event(TEXT("effect_unstable"),*Rest,C.Now,Refusal);
		});
		if (!C.Error.IsEmpty()) return false;
		if (bStop) break;
		Count += bDone;
		if (bHolds && bShared) Groups.AddUnique(Str(*M,TEXT("group")));
	}
	TArray<FString> Open;
	for (const FString& Group : Groups)
	{
		if (InGroup(Group).IsEmpty()) continue;
		bool bFull = false;
		if (C.Events.Num() >= PlanEvents) bFull = true;
		else Piece(true,bFull,[&] { return Sync(Group); },[&](const FString& Refusal) { if (const auto Rest = InGroup(Group); !Rest.IsEmpty()) Event(TEXT("effect_unstable"),*Member(Rest[0]),C.Now,Refusal); });
		if (!C.Error.IsEmpty()) return false;
		if (bFull) Open.Add(Group);
	}
	Chore.SetNumberField(TEXT("count"),Count);
	auto List = [](const TArray<FString>& Names) { FList Values; for (const FString& Name : Names) Values.Add(MakeShared<FJsonValueString>(Name)); return Values; };
	if (bStop || !Open.IsEmpty())
	{
		FList Rest;
		for (; Next < Handles.Num(); ++Next) Rest.Add(Handles[Next]);
		Chore.SetArrayField(TEXT("handles"),Rest);
		Chore.SetArrayField(TEXT("groups"),List(Open));
		return true;
	}
	for (const TCHAR* Field : {TEXT("handles"),TEXT("groups")}) Chore.RemoveField(Field);
	if (What == TEXT("death") && Count)
	{
		auto Notice = MakeShared<FJsonObject>();
		for (const TCHAR* Field : {TEXT("owner"),TEXT("generation"),TEXT("count"),TEXT("kept")}) if (Chore.HasField(Field)) Notice->SetField(Field,Chore.TryGetField(Field));
		C.EmitOwned(TEXT("effects_ended_on_death"),Notice);
	}
	return !bRetires || Leave(Owner,Int(Chore,TEXT("generation")));
}

/** The last step of a retirement: whatever is still written down about this life of the owner, and its attributes. */
bool FEffects::Leave(const FString& Owner, int64 Generation)
{
	for (const TCHAR* Name : {TEXT("cooldowns"),TEXT("away"),TEXT("labels"),TEXT("sessions"),TEXT("arrivals")}) Erase(Name,Owner);
	Dirty.Add(Owner);
	if (!Target(Owner) || GenerationOf(Owner) != Generation) return true;
	FJsonObject A;
	A.SetStringField(TEXT("owner"),Owner);
	A.SetNumberField(TEXT("generation"),Generation);
	if (!bClock) return C.Run(TEXT("attribute_remove"),A);
	// The command was told that this would work. If something has changed meanwhile, the host still has the owner.
	FString Refusal;
	if (!Try([&] { return C.Run(TEXT("attribute_remove"),A); },Refusal))
	{
		if (IsCapacity(Refusal)) return C.Fail(Refusal);
		UE_LOG(LogExtendedSQLGameplay,Warning,TEXT("%s has no effects any more, but its attributes stay: %s"),*Owner,*Refusal);
	}
	return true;
}

bool FEffects::Do(const FRow& Chore)
{
	Chore->SetNumberField(TEXT("at"),C.Now);
	Chore->SetStringField(TEXT("issuer"),C.Issuer);
	if (!Carry(*Chore)) return false;
	if (!Chore->HasField(TEXT("handles"))) return true;
	const int64 Order = Following(TEXT("control_sequence"));
	Head().SetNumberField(TEXT("control_sequence"),Order);
	Chore->SetNumberField(TEXT("order"),Order);
	Table(TEXT("chores")).SetObjectField(LexToString(Order),Clone(*Chore));
	bQueueMoved = true;
	return true;
}

FRow FEffects::Chore(const TCHAR* What, const FString& Owner, const TArray<FString>& Handles) const
{
	auto Row = MakeShared<FJsonObject>();
	Row->SetStringField(TEXT("do"),What);
	Row->SetStringField(TEXT("owner"),Owner);
	Row->SetNumberField(TEXT("generation"),GenerationOf(Owner));
	FList Values;
	for (const FString& Handle : Handles) Values.Add(MakeShared<FJsonValueString>(Handle));
	Row->SetArrayField(TEXT("handles"),MoveTemp(Values));
	return Row;
}

bool FEffects::Resume(bool bAlone)
{
	bFresh |= bAlone;
	if (const auto* Rows_ = Family(TEXT("chores")); Rows_ && !(bAdmitting && IsOwn(TEXT("chores"))))
	{
		TArray<TPair<int64,FString>> Order;
		for (const auto& Pair : Rows_->Values) Order.Emplace(Pair.Value->Type == EJson::Object ? Int(*Pair.Value->AsObject(),TEXT("order")) : 0,Pair.Key);
		Order.Sort([](const auto& L, const auto& R) { return L.Key == R.Key ? L.Value < R.Value : L.Key < R.Key; });
		for (const auto& Entry : Order)
		{
			const auto* Row = Find(TEXT("chores"),Entry.Value);
			auto Rest = Row ? Clone(*Row) : MakeShared<FJsonObject>();
			if (Row && !Carry(*Rest)) return false;
			bQueueMoved = true;
			if (Rest->HasField(TEXT("handles")))
			{
				Table(TEXT("chores")).SetObjectField(Entry.Value,Rest);
				bMore = true;
				return true;
			}
			Erase(TEXT("chores"),Entry.Value);
		}
	}
	// Conditions that a full page still owes keep their own moment. A change that came from outside is noticed
	// no later than the first work that follows it.
	int64 Moment = FMath::Min(C.Now,FMath::Max<int64>(0,Int(Rows(),TEXT("wake_at"),0)));
	if (Int(Rows(),TEXT("wake_at"),0) < 0) Moment = C.Now;
	if (const auto* Owed = Family(TEXT("dirty")))
		for (const auto& Pair : Owed->Values) if (Pair.Value->Type == EJson::Number) Moment = FMath::Min(Moment,int64(Pair.Value->AsNumber()));
	const TGuardValue<int64> Logical(C.Now,Moment);
	if (!Reconcile()) return false;
	if (Family(TEXT("dirty")) && !(bAdmitting && IsOwn(TEXT("dirty")))) bMore = true;
	return true;
}
}
