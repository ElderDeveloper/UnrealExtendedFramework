// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionCore.h"
#include "ESGTransfer.h"
#include "Hash/CityHash.h"

namespace ESG::Progression
{
	using EStage = EESGTransferStage;

	// ---- What a holder owns, without a world around it

	/** Deadlines become time that is left, because another world has another clock. Which events have been credited stays
	 * with the world that they happened in. */
	static TSharedRef<FJsonObject> Luggage(const FTrack& T)
	{
		auto& C = T.C;
		auto Data = MakeShared<FRow>();
		Data->SetNumberField(TEXT("edition"), T.Version);
		Data->SetNumberField(TEXT("generation"), Int(T.Row(), TEXT("generation")));
		Data->SetNumberField(TEXT("next"), Int(T.Row(), TEXT("next"), 1));
		// Payments that name no currency were made in this one. Money of somebody else says whose it is.
		Data->SetStringField(TEXT("currency"), T.Currency());
		const FString Payer = T.Usual() == T.Owner() ? FString() : T.Usual();
		if (auto Prior = T.Row().TryGetField(TEXT("paid_before"))) Data->SetField(TEXT("paid_before"), Prior);
		EachHeld(T, [&](const FString& Node, const FRow& Row)
		{
			auto Rank = MakeShared<FRow>();
			FList Records;
			for (const auto& V : Arr(Row, TEXT("bought")))
			{
				auto Record = Clone(*V->AsObject());
				for (const TCHAR* Field : {TEXT("receipt"),TEXT("foreign")}) Record->RemoveField(Field);
				if (!Payer.IsEmpty() && !Record->HasField(TEXT("payer"))) Record->SetStringField(TEXT("payer"), Payer);
				if (Str(*Record, TEXT("payer")) == T.Owner()) Record->RemoveField(TEXT("payer"));
				Records.Add(MakeShared<FJsonValueObject>(Record));
			}
			if (Records.Num()) Rank->SetArrayField(TEXT("bought"), Records);
			if (const auto* Grants = Obj(Row, TEXT("granted")))
				for (const auto& Pair : Grants->Values)
				{
					auto Gift = Clone(*Pair.Value->AsObject());
					const int64 Until = Int(*Gift, TEXT("until"));
					if (Until && Until <= C.Now) continue;
					Gift->RemoveField(TEXT("until"));
					if (Until) Gift->SetNumberField(TEXT("left"), Until - C.Now);
					Ensure(*Rank, TEXT("granted")).SetObjectField(Pair.Key, Gift);
				}
			if (Rank->Values.Num()) Ensure(*Data, TEXT("ranks")).SetObjectField(Node, Rank);
		});
		EachShelf(C, TEXT("sources"), T.Key, [&](const FRow& Row)
		{
			for (const auto& Pair : Row.Values) if (Pair.Value->Type == EJson::Object) Ensure(*Data, TEXT("ended")).SetStringField(Pair.Key, Str(*Pair.Value->AsObject(), TEXT("o")));
		});
		const int32 Start = T.Under({}).Len();
		for (const FString& Key : Keys(C, TEXT("refunds"), T.Under({}))) Ensure(*Data, TEXT("refunds")).SetObjectField(Key.Mid(Start), Clone(*Find(C, TEXT("refunds"), Key)));
		for (const FString& Key : Keys(C, TEXT("jobs"), T.Under({})))
		{
			auto Job = Clone(*Find(C, TEXT("jobs"), Key));
			if (Job->HasField(TEXT("due"))) Job->SetNumberField(TEXT("left"), FMath::Max<int64>(0, Int(*Job, TEXT("due")) - C.Now));
			else Job->SetBoolField(TEXT("paused"), true);
			for (const TCHAR* Field : {TEXT("due"),TEXT("ready"),TEXT("foreign")}) Job->RemoveField(Field);
			if (Str(*Job, TEXT("payer")) == T.Owner()) Job->RemoveField(TEXT("payer"));
			Ensure(*Data, TEXT("research")).SetObjectField(Key.Mid(Start), Job);
		}
		// Experience of a season counts for the window in which the character left, wherever it is earned.
		const FString Season = Str(T.Row(), TEXT("season")), Label = Season.IsEmpty() ? Str(T.Row(), TEXT("came_season")) : Season;
		if (!Label.IsEmpty()) Data->SetStringField(TEXT("season"), Label);
		if (const auto* Defs = Obj(T.Terms(), TEXT("metrics")))
			for (const auto& Pair : Defs->Values)
				if (const auto* Meter = Find(C, TEXT("meters"), Season.IsEmpty() ? T.Under(FString(*Pair.Key)) : T.Under(Season) + TEXT("/") + FString(*Pair.Key)))
				{
					auto Row = Clone(*Meter);
					for (const TCHAR* Field : {TEXT("cursors"),TEXT("turns"),TEXT("credited")}) Row->RemoveField(Field);
					if (const auto* Pending = Obj(*Meter, TEXT("pending"))) Row->SetObjectField(TEXT("pending"), OpenClaims(*Pending));
					Ensure(*Data, TEXT("meters")).SetObjectField(Pair.Key, Row);
				}
		for (const FString& Key : Keys(C, TEXT("collections"), T.Under({})))
		{
			auto& Book = Ensure(Ensure(*Data, TEXT("knowledge")), Key.Mid(Start));
			EachShelf(C, TEXT("knowledge"), Key, [&](const FRow& Part) { for (const auto& Entry : Part.Values) Ensure(Book, TEXT("entries")).SetField(Entry.Key, Entry.Value); });
			const auto& Stats = *Find(C, TEXT("collections"), Key);
			if (const auto* Pending = Obj(Stats, TEXT("pending"))) Book.SetObjectField(TEXT("pending"), OpenClaims(*Pending));
			if (auto Settled = Stats.TryGetField(TEXT("settled"))) Book.SetField(TEXT("settled"), Settled);
		}
		return Data;
	}
	static bool Export(FESGContext& C, const FRow& A)
	{
		FTrack T(C);
		if (!HostOnly(C) || !Locate(C, A, T, ERight::Produce)) return false;
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("track"), T.Name());
		C.Output->SetStringField(TEXT("tree"), T.Tree);
		C.Output->SetNumberField(TEXT("catalog_version"), T.Version);
		C.Output->SetNumberField(TEXT("generation"), Int(T.Row(), TEXT("generation")));
		C.Output->SetNumberField(TEXT("revision"), Int(T.Row(), TEXT("revision")));
		C.Output->SetObjectField(TEXT("data"), Luggage(T));
		return true;
	}

	/** One import while it works. Names may come from an earlier edition, and what that edition still had goes its way. */
	struct FArrival
	{
		FTrack& T;
		int64 Edition;
		/** Take care of what does not fit any more instead of refusing it. */
		bool bRefund;
		FString Transfer;
		/** Where the experience belongs: in front of the metric stands the window of a season, if there is one. */
		FString Window;
		FPurse Repaid;
		/** What this tree is paid with, and what payments of this holder here were ever made with. The same for payers. */
		TSet<FString> Money, Payers;
		/** The usual currency where it comes from. */
		FString Usual;
		TArray<FGone> Gone;

		/** Money that means something here. Nobody can bring a refund of something else, such as a right that is a number
		 * here. A payment of another kind stays with its rank and is settled at home. */
		bool Trades(const FString& Currency, const FString& Payer) const { return Id(Currency) && Money.Contains(Currency) && (Payer.IsEmpty() || Payers.Contains(Payer)); }
		/** Currency and payer of one payment, as they have to stand in this world. */
		void Stamp(const FRow& From, FRow& To, bool bAlways) const
		{
			// A traveller names everybody who has paid for it except itself. A bare sum of an old save was paid as usual here.
			const FString Currency = Str(From, TEXT("currency"), Usual.IsEmpty() ? T.Currency() : Usual), Payer = Str(From, TEXT("payer"), Edition ? T.Owner() : T.Usual());
			if (bAlways || Currency != T.Currency()) To.SetStringField(TEXT("currency"), Currency);
			if (bAlways || Payer != T.Usual()) To.SetStringField(TEXT("payer"), Payer);
			if (!Trades(Currency, Payer)) To.SetBoolField(TEXT("foreign"), true);
		}

		bool Refuse(const FString& Place, const TCHAR* Reason) const { T.C.Where = TEXT("data.") + Place; return T.C.Fail(Reason); }
		/** Today's name of a node. Null with an empty reason when it left the tree for good. */
		const FRow* NodeNow(FString& Name, FString& Left) const
		{
			if (Edition || !T.Node(Name)) Name = T.NowCalled(Name, Edition, &Left);
			return Left.IsEmpty() ? T.Node(Name) : nullptr;
		}
		/** Pay a record back. What this world cannot pay waits for the way home. */
		void Repay(const FRow& Record)
		{
			if (!Bool(Record, TEXT("foreign"))) { Repaid.AddPayment(T, Record); return; }
			FPurse Purse;
			Purse.AddPayment(T, Record);
			for (const auto& Sum : Purse.Sums) Owe(T, Transfer, Sum, true);
		}
		/** Amounts in the currencies of this tree. */
		TSharedRef<FJsonObject> Sums(const FRow& Amounts) const
		{
			auto Known_ = MakeShared<FRow>();
			for (const auto& Pair : Amounts.Values)
				if (const int64 Amount = Int(Amounts, FString(*Pair.Key)); Amount > 0 && Id(FString(*Pair.Key)) && Money.Contains(FString(*Pair.Key))) Known_->SetNumberField(FString(*Pair.Key), Amount);
			return Known_;
		}
		bool Rank(const FString& Called, const FRow& Row)
		{
			auto& C = T.C;
			const FString Place = TEXT("ranks.") + Called;
			FString Node = Called, Left;
			const auto* Def = NodeNow(Node, Left);
			if (!Def && Left.IsEmpty()) return Refuse(Place, TEXT("unknown_rank"));
			if (Def && Held(T, Node)) return Refuse(Place, TEXT("rename_collision"));
			int64 Total = 0, Lost = 0;
			FList Records;
			for (const auto& V : Arr(Row, TEXT("bought")))
			{
				const auto* Old = AsRow(V);
				const int64 Group = Old ? Positive(*Old, TEXT("n"), 1, 256) : 0;
				if (!Group || !OptionalIntegers(*Old, {TEXT("paid")}, 0) || !OptionalIntegers(*Old, {TEXT("id")}, 0, MAX_int32) || !OptionalFields(*Old, EJson::Object, {TEXT("also")})) return Refuse(Place, TEXT("invalid_import"));
				const auto* Also = Obj(*Old, TEXT("also"));
				const auto Extra = Also ? Sums(*Also) : MakeShared<FRow>();
				if (!Edition && Also && Extra->Values.Num() != Also->Values.Num()) return Refuse(Place, TEXT("unknown_currency"));
				auto& Head = T.Change();
				const int64 Next = Int(Head, TEXT("next"), 1), Number = Int(*Old, TEXT("id")) ? Int(*Old, TEXT("id")) : Next;
				Head.SetNumberField(TEXT("next"), FMath::Max(Next, Number + 1));
				auto Record = MakeShared<FRow>();
				Record->SetNumberField(TEXT("id"), Number);
				Record->SetNumberField(TEXT("paid"), Int(*Old, TEXT("paid")));
				Stamp(*Old, *Record, false);
				if (Also && Extra->Values.Num() != Also->Values.Num())
				{
					Record->SetObjectField(TEXT("also"), Clone(*Also));
					Record->SetBoolField(TEXT("foreign"), true);
				}
				else if (Extra->Values.Num()) Record->SetObjectField(TEXT("also"), Extra);
				if (!Edition && Bool(*Record, TEXT("foreign"))) return Refuse(Place, TEXT("unknown_currency"));
				if (!Def)
				{
					Lost += Group;
					if (Left == TEXT("refund")) Repay(*Record);
					continue;
				}
				if (Group > 1) Record->SetNumberField(TEXT("n"), Group);
				Record->SetStringField(TEXT("receipt"), Str(*Old, TEXT("receipt"), Transfer));
				Records.Add(MakeShared<FJsonValueObject>(Record));
				Total += Group;
			}
			if (const auto* Grants = Def ? Obj(Row, TEXT("granted")) : nullptr)
				for (const FString& Source : SortedKeys(*Grants))
				{
					const auto* Old = Obj(*Grants, Source);
					const bool bPending = Old && Bool(*Old, TEXT("pending"));
					const int64 Count = bPending ? 0 : Old ? Positive(*Old, TEXT("count"), 1, 256) : Positive(*Grants, Source, 0, 256), Rest = Old ? Int(*Old, TEXT("left")) : 0;
					if (!Id(Source) || (!Count && !bPending) || SourceOf(T, Source)) return Refuse(Place, TEXT("invalid_import"));
					auto G = MakeShared<FRow>();
					G->SetNumberField(TEXT("count"), Count);
					G->SetStringField(TEXT("outcome"), Old ? Str(*Old, TEXT("outcome"), TEXT("granted")) : FString(TEXT("granted")));
					if (Old) for (const TCHAR* Field : {TEXT("refund"),TEXT("pending"),TEXT("proposed"),TEXT("waits"),TEXT("purchases")}) if (auto V = Old->TryGetField(Field)) G->SetField(Field, V);
					if (Rest > 0) { G->SetNumberField(TEXT("until"), C.Now + Rest); WakeBy(T, C.Now + Rest); }
					else Total += Count;
					Ensure(Hold(T, Node), TEXT("granted")).SetObjectField(Source, G);
					Index(T, Source, MakeShared<FJsonValueString>(Node));
				}
			if (!Def)
			{
				// The edition of this world has given the node up while the character was away. Its ranks are lost here.
				if (const auto* Grants = Obj(Row, TEXT("granted")))
					for (const auto& Pair : Grants->Values) if (const auto* Old = AsRow(Pair.Value); !Old || (!Bool(*Old, TEXT("pending")) && !Old->HasField(TEXT("left")))) Lost += Old ? Int(*Old, TEXT("count"), 1) : Int(*Grants, FString(*Pair.Key), 1);
				if (Lost) Gone.Add({Called, int32(FMath::Min<int64>(Lost, 256)), int32(FMath::Min<int64>(Lost, 256)), nullptr});
				return true;
			}
			const int64 Cap = Int(*Def, TEXT("cap"), 1);
			if (Total > Cap && !bRefund) return Refuse(Place, TEXT("rank_over_cap"));
			while (Total > Cap && Records.Num())
			{
				const auto& Last = *Records.Last()->AsObject();
				Total -= Int(Last, TEXT("n"), 1);
				Repay(Last);
				Records.Pop();
			}
			if (Records.Num()) Hold(T, Node).SetArrayField(TEXT("bought"), Records);
			return true;
		}
		bool Research(const FString& Source, const FRow& Old)
		{
			auto& C = T.C;
			FString Node = Str(Old, TEXT("node")), Left;
			const auto* Def = NodeNow(Node, Left);
			if (!Id(Source) || SourceOf(T, Source) || Find(C, TEXT("jobs"), T.Under(Source)) || !OptionalIntegers(Old, {TEXT("cost"),TEXT("left")}, 0)) return Refuse(TEXT("research.") + Source, TEXT("invalid_import"));
			if (!Def && Left.IsEmpty()) return Refuse(TEXT("research.") + Source, TEXT("unknown_rank"));
			auto Job = MakeShared<FRow>();
			Job->SetStringField(TEXT("node"), Node);
			Job->SetNumberField(TEXT("cost"), Int(Old, TEXT("cost")));
			Stamp(Old, *Job, true);
			if (!Edition && Bool(*Job, TEXT("foreign"))) return Refuse(TEXT("research.") + Source, TEXT("unknown_currency"));
			// The research cannot end any more, so its price goes back.
			if (!Def)
			{
				const FPurse::FSum Price{Str(*Job, TEXT("currency")), Str(*Job, TEXT("payer")), Int(Old, TEXT("cost"))};
				if (Bool(*Job, TEXT("foreign"))) Owe(T, Transfer, Price, true);
				else Repaid.Add(Price.Currency, Price.Payer, Price.Amount);
				return true;
			}
			Job->SetStringField(TEXT("sponsor"), Id(Str(Old, TEXT("sponsor"))) ? Str(Old, TEXT("sponsor")) : T.Owner());
			if (Str(Old, TEXT("cancel")) == TEXT("forfeit")) Job->SetStringField(TEXT("cancel"), TEXT("forfeit"));
			if (Bool(Old, TEXT("auto"))) Job->SetBoolField(TEXT("auto"), true);
			if (Bool(Old, TEXT("paused"))) Job->SetNumberField(TEXT("left"), Int(Old, TEXT("left")));
			else
			{
				Job->SetNumberField(TEXT("due"), C.Now + Int(Old, TEXT("left")));
				WakeBy(T, C.Now + Int(Old, TEXT("left")));
			}
			Put(C, TEXT("jobs"), T.Under(Source), Job);
			return true;
		}
		bool Meter(const FString& Metric, const FRow& Old, bool bReplace)
		{
			auto& C = T.C;
			const auto* Def = T.Part(TEXT("metrics"), Metric);
			if (!Def && Edition) return true; // The tree has given this metric up.
			if (!Def || !OptionalIntegers(Old, {TEXT("current"),TEXT("peak"),TEXT("total"),TEXT("spent"),TEXT("laps")}, 0)) return Refuse(TEXT("meters.") + Metric, TEXT("unknown_metric"));
			auto& Row = Edit(C, TEXT("meters"), Window + Metric);
			for (const TCHAR* Field : {TEXT("current"),TEXT("peak"),TEXT("total"),TEXT("spent"),TEXT("laps")})
			{
				if (bReplace) Row.RemoveField(Field);
				// Progress that somebody made in two places counts once. The better record stays.
				if (Old.HasField(Field)) Row.SetNumberField(Field, FMath::Max(Int(Row, Field), Int(Old, Field)));
			}
			if (!Row.HasField(TEXT("current")) && (Row.HasField(TEXT("peak")) || Row.HasField(TEXT("total")))) Row.SetNumberField(TEXT("current"), 0);
			if (Row.HasField(TEXT("current")) && !Row.HasField(TEXT("peak"))) Row.SetNumberField(TEXT("peak"), Int(Row, TEXT("current")));
			const auto* Open = Obj(Row, TEXT("pending"));
			const TSharedPtr<FJsonObject> Had = Open ? Clone(*Open).ToSharedPtr() : nullptr;
			if (bReplace) for (const TCHAR* Field : {TEXT("pending"),TEXT("settled")}) Row.RemoveField(Field);
			// Marks of an older edition stand at the thresholds of that time.
			const auto Told = Clone(Old);
			if (Edition) FollowLevels(T, *Told, *LevelsSince(T, Metric, Edition));
			UniteClaims(T, Row, *Told, Def, Had.Get());
			if (!Edition && Obj(Row, TEXT("pending")) && CountClaims(&Row) < Obj(Row, TEXT("pending"))->Values.Num()) return Refuse(TEXT("meters.") + Metric, TEXT("no_claim"));
			// Without a word about them, thresholds below the record count as paid. Nobody replays a chain of rewards.
			// Between editions there is a word, and a threshold that is new here has been earned.
			FString Season;
			if (Window != T.Under({})) Season = Window.Mid(T.Under({}).Len()).LeftChop(1);
			return Cross(T, Metric, *Def, Window + Metric, Season, !Edition);
		}
	};

	static FBuild InNames(const FTrack& T, const FBuild& Build, int64 Since)
	{
		FBuild Now;
		auto Move = [&](const FRanks& From, FRanks& To) { for (const auto& Pair : From) To.FindOrAdd(T.NowCalled(Pair.Key, Since)) += Pair.Value; };
		Move(Build.Owned, Now.Owned);
		Move(Build.Purchased, Now.Purchased);
		Move(Build.Temporary, Now.Temporary);
		for (const FString& Name : Build.Anchored) Now.Anchored.Add(T.NowCalled(Name, Since));
		return Now;
	}

	/** Install what a holder earned elsewhere, or in a save that never knew single payments. No reward runs again. */
	static bool Import(FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		const auto* Data = Obj(A, TEXT("data"));
		const FString Transfer = Str(A, TEXT("transfer")), OverCap = Str(A, TEXT("over_cap"), TEXT("refuse"));
		const bool bReplace = Bool(A, TEXT("replace"));
		if (Restricted(C)) return C.Fail(TEXT("host_only"));
		if (!Data || !Id(Transfer) || !OptionalFields(A, EJson::Boolean, {TEXT("replace"),TEXT("quiet")}) || (OverCap != TEXT("refuse") && OverCap != TEXT("refund")) ||
			!Known(*Data, {TEXT("edition"),TEXT("generation"),TEXT("next"),TEXT("paid_before"),TEXT("ranks"),TEXT("ended"),TEXT("refunds"),TEXT("research"),TEXT("meters"),TEXT("knowledge"),TEXT("currency"),TEXT("season")}) || !OptionalIds(*Data, {TEXT("currency"),TEXT("season")}) ||
			!OptionalIntegers(*Data, {TEXT("edition"),TEXT("generation"),TEXT("next")}, 0, MAX_int32) || (Data->HasField(TEXT("paid_before")) && !ValidPrior(Obj(*Data, TEXT("paid_before")))) ||
			!OptionalFields(*Data, EJson::Object, {TEXT("paid_before"),TEXT("ranks"),TEXT("ended"),TEXT("refunds"),TEXT("research"),TEXT("meters"),TEXT("knowledge")})) return C.Fail(TEXT("invalid_import"));
		for (const TCHAR* Family : {TEXT("ranks"),TEXT("refunds"),TEXT("research"),TEXT("meters"),TEXT("knowledge")})
			if (const auto* Rows_ = Obj(*Data, Family))
				for (const auto& Pair : Rows_->Values) if (Pair.Value->Type != EJson::Object) { C.Where = FString(TEXT("data.")) + Family + TEXT(".") + Pair.Key; return C.Fail(TEXT("invalid_import")); }
		auto Done = Arr(T.Row(), TEXT("transfers"));
		if (Done.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Transfer; })) { C.Output = MakeShared<FRow>(); C.Output->SetBoolField(TEXT("changed"), false); return true; }
		Done.Add(MakeShared<FJsonValueString>(Transfer));
		if (Done.Num() > 32) Done.RemoveAt(0);
		T.Change().SetArrayField(TEXT("transfers"), Done);
		auto Before = Read(T);
		const auto Leaving = Before;
		auto Giving = GivingPlaces(T, Before);
		TMap<FString,TSharedPtr<FJsonObject>> Claims;
		// What the holder has ever paid with here, and who has paid. Both are known, whatever the tree says now.
		TSet<FString> Money{T.Currency()}, Payers{T.Owner(), T.Usual()};
		EachHeld(T, [&](const FString&, const FRow& Row)
		{
			for (const auto& V : Arr(Row, TEXT("bought"))) { Money.Add(Str(*V->AsObject(), TEXT("currency"), T.Currency())); Payers.Add(Str(*V->AsObject(), TEXT("payer"), T.Usual())); }
		});
		for (const FString& Key : Keys(C, TEXT("jobs"), T.Under({}))) { Money.Add(Str(*Find(C, TEXT("jobs"), Key), TEXT("currency"), T.Currency())); Payers.Add(Str(*Find(C, TEXT("jobs"), Key), TEXT("payer"), T.Usual())); }
		for (const FString& Key : Keys(C, TEXT("refunds"), T.Under({}))) for (const auto& Sum : OwedTo(*Find(C, TEXT("refunds"), Key)).Sums) { Money.Add(Sum.Currency); Payers.Add(Sum.Payer); }
		FTrack Former(C);
		Former.Key = T.Key;
		Former.Tree = T.Tree;
		Former.Version = T.Version;
		if (bReplace)
		{
			// The returning copy takes the place of this one. Two copies of the same purchases would be paid back twice.
			const auto* Head = Find(C, TEXT("trees"), T.Tree);
			const int64 Old = T.Version;
			if (Head && Int(*Head, TEXT("version")) > Old)
			{
				T.Version = Int(*Head, TEXT("version"));
				T.Change().SetNumberField(TEXT("version"), T.Version);
				Before = InNames(T, Before, Old);
			}
			for (const TCHAR* Family : {TEXT("owned"),TEXT("sources")}) PutShelf(C, Family, T.Key, MakeShared<FRow>());
			for (const TCHAR* Family : {TEXT("refunds"),TEXT("jobs"),TEXT("knowledge")}) for (const FString& Key : Keys(C, Family, T.Under({}))) Drop(C, Family, Key);
			for (const FString& Key : Keys(C, TEXT("collections"), T.Under({})))
			{
				if (const auto* Open = Obj(*Find(C, TEXT("collections"), Key), TEXT("pending"))) Claims.Add(Key.Mid(T.Under({}).Len()), Clone(*Open));
				for (const TCHAR* Field : {TEXT("entries"),TEXT("sightings"),TEXT("variants"),TEXT("pending"),TEXT("settled")}) Edit(C, TEXT("collections"), Key).RemoveField(Field);
			}
		}
		else if (Before.Owned.Num() && Data->HasField(TEXT("ranks"))) return C.Fail(TEXT("import_conflict"));
		{
			auto& Row = T.Change();
			if (Data->HasField(TEXT("generation"))) Row.SetNumberField(TEXT("generation"), FMath::Max(bReplace ? 0 : Int(Row, TEXT("generation")), Int(*Data, TEXT("generation"))));
			if (auto Prior = Data->TryGetField(TEXT("paid_before"))) Row.SetField(TEXT("paid_before"), Prior);
			Row.SetNumberField(TEXT("next"), FMath::Max(Int(Row, TEXT("next"), 1), Int(*Data, TEXT("next"), 1)));
		}
		// The own window of a season goes on here. Somebody who comes from one keeps its name for the way home.
		const FString Season = Str(T.Row(), TEXT("season")), Came = Str(*Data, TEXT("season"));
		const FString Into = Season.IsEmpty() ? FString() : Came.IsEmpty() || !Find(C, TEXT("seasons"), T.Under(Came)) ? Season : Came;
		if (Season.IsEmpty() && !Came.IsEmpty()) T.Change().SetStringField(TEXT("came_season"), Came);
		FArrival In{T, Int(*Data, TEXT("edition")), OverCap == TEXT("refund"), Transfer, Into.IsEmpty() ? T.Under({}) : T.Under(Into) + TEXT("/")};
		if (In.Edition > T.Version) return C.Fail(TEXT("newer_edition"));
		In.Usual = Str(*Data, TEXT("currency"));
		In.Money = MoveTemp(Money);
		In.Payers = MoveTemp(Payers);
		In.Money.Add(T.Currency());
		T.EachNode([&](const FString&, const FRow& Def) { if (const auto* Also = Obj(Def, TEXT("also"))) for (const auto& Pair : Also->Values) In.Money.Add(FString(*Pair.Key)); });
		if (const auto* Ranks = Obj(*Data, TEXT("ranks"))) for (const FString& Node : SortedKeys(*Ranks)) if (!In.Rank(Node, *Obj(*Ranks, Node))) return false;
		if (const auto* Work = Obj(*Data, TEXT("research"))) for (const FString& Source : SortedKeys(*Work)) if (!In.Research(Source, *Obj(*Work, Source))) return false;
		if (const auto* Ended = Obj(*Data, TEXT("ended"))) for (const FString& Source : SortedKeys(*Ended)) if (Id(Source) && !SourceOf(T, Source)) End(T, Source, Str(*Ended, Source));
		if (const auto* Refunds = Obj(*Data, TEXT("refunds")))
			for (const FString& Source : SortedKeys(*Refunds))
			{
				// {"owed":[{"currency","payer","amount"}]}, or simply {"gold":5}.
				const auto& Told = *Obj(*Refunds, Source);
				FList Owed;
				auto Take = [&](const FRow& Debt, int64 Amount)
				{
					if (Amount <= 0) return;
					auto Row = MakeShared<FRow>();
					In.Stamp(Debt, *Row, true);
					Row->SetNumberField(TEXT("amount"), Amount);
					Owed.Add(MakeShared<FJsonValueObject>(Row));
				};
				if (Told.HasTypedField<EJson::Array>(TEXT("owed"))) { for (const auto& V : Arr(Told, TEXT("owed"))) if (const auto* Debt = AsRow(V)) Take(*Debt, Int(*Debt, TEXT("amount"))); }
				else for (const FString& Currency : SortedKeys(Told)) { FRow Debt; Debt.SetStringField(TEXT("currency"), Currency); Take(Debt, Int(Told, Currency)); }
				if (!In.Edition && Owed.ContainsByPredicate([](const FValue& V) { return Bool(*V->AsObject(), TEXT("foreign")); })) return In.Refuse(TEXT("refunds.") + Source, TEXT("unknown_currency"));
				if (Id(Source) && Owed.Num() && !Find(C, TEXT("refunds"), T.Under(Source))) Edit(C, TEXT("refunds"), T.Under(Source)).SetArrayField(TEXT("owed"), Owed);
			}
		const auto Now = Read(T);
		// Another edition may give something else for the same ranks.
		Giving.Append(GivingPlaces(T, Now));
		if (!In.bRefund)
			for (const auto& Pair : Now.Owned)
				for (const auto& V : Arr(*T.Node(Pair.Key), TEXT("excludes"))) if (Now.Owned.FindRef(V->AsString())) return In.Refuse(TEXT("ranks.") + Pair.Key, TEXT("rank_conflict"));
		if (bReplace)
			if (const auto* Defs = Obj(T.Terms(), TEXT("metrics")))
				for (const auto& Pair : Defs->Values)
					if (const auto* Meters = Obj(*Data, TEXT("meters")); Find(C, TEXT("meters"), In.Window + FString(*Pair.Key)) && !(Meters && Meters->HasField(FString(*Pair.Key))) && !In.Meter(FString(*Pair.Key), FRow(), true)) return false;
		if (const auto* Meters = Obj(*Data, TEXT("meters"))) for (const FString& Metric : SortedKeys(*Meters)) if (!In.Meter(Metric, *Obj(*Meters, Metric), bReplace)) return false;
		if (const auto* Books = Obj(*Data, TEXT("knowledge")))
			for (const FString& Book : SortedKeys(*Books))
			{
				if (In.Edition && Obj(T.Terms(), TEXT("collections")) && !T.Part(TEXT("collections"), Book)) continue; // Given up by the tree.
				const auto Names = In.Edition ? PagesSince(T, Book, In.Edition) : MakeShared<FRow>();
				const auto* Open = Claims.Find(Book);
				if (!MergeKnowledge(T, Book, *Obj(*Books, Book), *Names, Open ? Open->Get() : nullptr, !In.Edition)) return false;
			}
		if (!PayBack(T, In.Repaid, Transfer)) return false;
		// These ranks were lost to an edition and not to a decision on the journey, so what they undo is undone here. The
		// visited world may have had that edition first. Then the luggage does not hold them any more.
		TSet<FString> Told;
		for (const auto& One : In.Gone) Told.Add(T.NowCalled(One.Node, In.Edition));
		if (bReplace && In.Edition > Former.Version)
			for (const auto& Pair : Leaving.Owned)
				if (FString Left; T.NowCalled(Pair.Key, Former.Version, &Left, In.Edition), !Left.IsEmpty())
				{
					In.Gone.Add({Pair.Key, Pair.Value, Pair.Value, nullptr});
					Told.Add(T.NowCalled(Pair.Key, Former.Version));
				}
		for (auto& One : In.Gone) if (const auto* Def = Former.Node(One.Node)) One.Def = Clone(*Def);
		if (!Farewell(T, In.Gone)) return false;
		for (const FString& Name : Told) for (FRanks* Ranks : {&Before.Owned, &Before.Purchased, &Before.Temporary}) Ranks->Remove(Name);
		T.bQuiet = Bool(A, TEXT("quiet"));
		if (!Settle(T, Before, TEXT("imported"), {}, {}, Giving)) return false;
		Notify(T, TEXT("track_imported"), T.Name(), Int(T.Row(), TEXT("generation")));
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("changed"), true);
		return C.Error.IsEmpty();
	}
	static bool RunImport(FESGContext& C, const FRow& A)
	{
		FTrack T(C);
		return Locate(C, A, T, ERight::Produce) && Begin(T, A) && Import(T, A) && C.Error.IsEmpty() && Finish(T);
	}

	/** Time that did not pass for a holder. */
	static void Delay(const FTrack& T, int64 Time)
	{
		if (!Time) return;
		TArray<TPair<FString,FString>> Lent;
		EachHeld(T, [&](const FString& Node, const FRow& Row)
		{
			if (const auto* Grants = Obj(Row, TEXT("granted"))) for (const auto& Pair : Grants->Values) if (Int(*Pair.Value->AsObject(), TEXT("until"))) Lent.Emplace(Node, Pair.Key);
		});
		for (const auto& Pair : Lent)
		{
			auto& Grant = Ensure(Ensure(Hold(T, Pair.Key), TEXT("granted")), Pair.Value);
			Grant.SetNumberField(TEXT("until"), FMath::Min(LastExact, Int(Grant, TEXT("until")) + Time));
		}
		for (const FString& Key : Keys(T.C, TEXT("jobs"), T.Under({})))
			if (Find(T.C, TEXT("jobs"), Key)->HasField(TEXT("due")))
			{
				auto& Job = Edit(T.C, TEXT("jobs"), Key);
				Job.SetNumberField(TEXT("due"), FMath::Min(LastExact, Int(Job, TEXT("due")) + Time));
			}
	}
	/** The holder is in another world. Until it is back nothing here may change, not even by time. */
	static bool SetAway(FESGContext& C, const FRow& A)
	{
		FTrack T(C);
		if (!HostOnly(C) || !Locate(C, A, T, ERight::Produce)) return false;
		if (!A.HasTypedField<EJson::Boolean>(TEXT("away"))) return C.Fail(TEXT("invalid_track"));
		if (Bool(T.Row(), TEXT("writing"))) return C.Fail(TEXT("track_busy"));
		const bool bAway = Bool(A, TEXT("away")), bWas = Bool(T.Row(), TEXT("away"));
		int32 Settled = 0;
		if (bAway && !bWas)
		{
			// Whatever is over by now is over at home, too. From here on time stands still.
			T.Change().SetBoolField(TEXT("writing"), true);
			if (!SettleEnds(T, Settled)) return false;
			T.Change().RemoveField(TEXT("writing"));
			T.Change().SetBoolField(TEXT("away"), true);
			T.Change().SetNumberField(TEXT("left_at"), C.Now);
			T.Change().RemoveField(TEXT("wake"));
		}
		if (!bAway && bWas)
		{
			Delay(T, FMath::Max<int64>(0, C.Now - Int(T.Row(), TEXT("left_at"), C.Now)));
			for (const TCHAR* Field : {TEXT("away"),TEXT("left_at"),TEXT("wake")}) T.Change().RemoveField(Field);
			if (const int64 Due = NextOf(T); Due >= 0) WakeBy(T, Due);
			Rouse(T);
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("away"), bAway);
		return true;
	}

	// ---- Another name for a track

	/** Authored steps and filters that name the track. True if V holds one, then it is a copy with the new name. */
	static bool FollowTrack(FValue& V, const FString& From, const FString& To)
	{
		if (!V) return false;
		bool bFound = false;
		if (V->Type == EJson::Array)
		{
			auto Items = V->AsArray();
			for (auto& Item : Items) bFound |= FollowTrack(Item, From, To);
			if (bFound) V = MakeShared<FJsonValueArray>(MoveTemp(Items));
		}
		else if (V->Type == EJson::Object)
		{
			auto Row = MakeShared<FRow>(*V->AsObject());
			if (Str(*Row, TEXT("track")) == From) { Row->SetStringField(TEXT("track"), To); bFound = true; }
			for (auto& Pair : Row->Values) bFound |= FollowTrack(Pair.Value, From, To);
			if (bFound) V = MakeShared<FJsonValueObject>(Row);
		}
		return bFound;
	}
	/** Every holder's track of this name gets another one. Ranks, prices and claims stay as they are, and the plans of all
	 * features follow. */
	static bool RenameTracks(FESGContext& C, const FRow& A)
	{
		const FString From = Str(A, TEXT("track")), To = Str(A, TEXT("to"));
		if (!HostOnly(C)) return false;
		if (!Id(From) || !Id(To) || From == To) return C.Fail(TEXT("invalid_rename"));
		Modernize(C, From);
		if (Bool(A, TEXT("tree")))
		{
			// The tree itself has another name, with all its editions. Whatever track grows on it goes on.
			if (!Find(C, TEXT("trees"), From)) return C.Fail(TEXT("unknown_tree"));
			if (Find(C, TEXT("trees"), To)) { C.Where = TEXT("trees.") + To; return C.Fail(TEXT("name_taken")); }
			for (const TCHAR* Family : {TEXT("trees"),TEXT("versions"),TEXT("nodes")})
				if (const auto* All = Rows(C, Family))
					for (const FString& Key : SortedKeys(*All))
						if (Key == From || Key.StartsWith(From + TEXT("/"), ESearchCase::CaseSensitive))
						{
							const auto Row = Clone(*Find(C, Family, Key));
							Drop(C, Family, Key);
							Put(C, Family, To + Key.Mid(From.Len()), Row);
						}
			for (const FString& Key : SortedKeys(Rows(C, TEXT("tracks")) ? *Rows(C, TEXT("tracks")) : FRow()))
				if (Str(*Find(C, TEXT("tracks"), Key), TEXT("tree")) == From) Edit(C, TEXT("tracks"), Key).SetStringField(TEXT("tree"), To);
		}
		TMap<FString,FString> Moves;
		if (const auto* Tracks = Rows(C, TEXT("tracks")))
			for (const auto& Pair : Tracks->Values)
				if (const auto& Row = *Pair.Value->AsObject(); Str(Row, TEXT("track")) == From)
				{
					const FString Next = To + FString(*Pair.Key).Mid(From.Len());
					if (Bool(Row, TEXT("writing"))) return C.Fail(TEXT("track_busy"));
					if (Tracks->HasField(Next)) { C.Where = TEXT("tracks.") + Next; return C.Fail(TEXT("name_taken")); }
					Moves.Add(FString(*Pair.Key), Next);
				}
		static const TCHAR* const Own = TEXT("own/");
		for (const TCHAR* Family : {TEXT("tracks"),TEXT("owned"),TEXT("sources"),TEXT("refunds"),TEXT("jobs"),TEXT("meters"),TEXT("seen"),TEXT("seasons"),TEXT("collections"),TEXT("knowledge"),TEXT("history"),
			TEXT("orders"),TEXT("trees"),TEXT("versions"),TEXT("nodes")})
		{
			const auto* All = Rows(C, Family);
			if (!All) continue;
			const bool bTree = FCString::Strcmp(Family, TEXT("trees")) == 0 || FCString::Strcmp(Family, TEXT("versions")) == 0 || FCString::Strcmp(Family, TEXT("nodes")) == 0;
			for (const FString& Key : SortedKeys(*All))
			{
				// Every key begins with the track, or with the private tree of one.
				if (bTree && !Key.StartsWith(Own)) continue;
				const FString Body = bTree ? Key.Mid(4) : Key;
				int32 End_ = INDEX_NONE;
				Body.FindChar(TEXT('/'), End_);
				const FString* Next = Moves.Find(End_ == INDEX_NONE ? Body : Body.Left(End_));
				if (!Next) continue;
				auto Row = Clone(*Find(C, Family, Key));
				if (FCString::Strcmp(Family, TEXT("tracks")) == 0)
				{
					Row->SetStringField(TEXT("track"), To);
					if (Str(*Row, TEXT("tree")) == Own + Key) Row->SetStringField(TEXT("tree"), Own + *Next);
				}
				Drop(C, Family, Key);
				Put(C, Family, (bTree ? FString(Own) : FString()) + *Next + (End_ == INDEX_NONE ? FString() : Body.Mid(End_)), Row);
			}
		}
		for (const FString& Key : Keys(C, TEXT("quotes"), TEXT("q")))
			if (const FString* Next = Moves.Find(Str(*Find(C, TEXT("quotes"), Key), TEXT("track")))) Edit(C, TEXT("quotes"), Key).SetStringField(TEXT("track"), *Next);
		// Rewards and steps of trees may name the track too. These rows are ours, so nobody else looks through them.
		for (const TCHAR* Family : {TEXT("nodes"),TEXT("versions"),TEXT("meters"),TEXT("collections")})
			if (const auto* All = Rows(C, Family))
				for (const FString& Key : SortedKeys(*All))
					for (const FString& Part : SortedKeys(*Find(C, Family, Key)))
					{
						// The list of old names in an edition says nothing about tracks.
						FValue Value = Part == TEXT("past") ? nullptr : Find(C, Family, Key)->TryGetField(Part);
						if (Value && Value->Type != EJson::String && FollowTrack(Value, From, To)) Edit(C, Family, Key).SetField(Part, ESG::Clone(Value));
					}
		int64 Followed = 0;
		TArray<const TCHAR*> Kinds = {TEXT("track")};
		if (Bool(A, TEXT("tree"))) Kinds.Add(TEXT("tree"));
		for (const TCHAR* Kind : Kinds)
		{
			FRow Rename;
			Rename.SetStringField(TEXT("kind"), Kind);
			Rename.SetStringField(TEXT("from"), From);
			Rename.SetStringField(TEXT("to"), To);
			if (!C.Run(TEXT("rule_rename"), Rename)) return false;
			Followed += Int(*C.Output, TEXT("count"));
		}
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("count"), Moves.Num());
		C.Output->SetNumberField(TEXT("followed"), Followed);
		return C.Error.IsEmpty();
	}

	// ---- A character that visits another world takes the tracks of trees along that say "travels"

	static FString Hashed(const TCHAR* Prefix, const FString& Text) { return FString::Printf(TEXT("%s_%016llx"), Prefix, CityHash64(reinterpret_cast<const char*>(*Text), Text.Len() * sizeof(TCHAR))); }
	static FString RecordOf(const FString& Holder, const FString& Track) { return Hashed(TEXT("track"), Holder + TEXT("/") + Track); }
	/** A private view of a scope. Nothing that happens here reaches it. */
	struct FLook
	{
		FESGContext C;
		FLook(const FESGTransfer& Transfer, const FString& Holder, const FRow& State)
		{
			C.Root = Share(State);
			C.Issuer = Holder;
			C.Now = Transfer.Now;
			C.Module = TEXT("progression");
		}
		TArray<FString> Travelling(const FString& Holder)
		{
			TArray<FString> Found;
			if (const auto* Tracks = Rows(C, TEXT("tracks")))
				for (const FString& Key : SortedKeys(*Tracks))
				{
					FTrack T(C);
					// Money of its own kind, or with a service of this world, means nothing in another one.
					if (T.Load(Key) && T.Owner() == Holder && Bool(T.Terms(), TEXT("travels")) && !PaidOutside(T) && T.Currency() == Str(T.Terms(), TEXT("currency"), TEXT("gold"))) Found.Add(Key);
				}
			return Found;
		}
	};
	/** What a visited world lent for a while stays there. What came along with time left goes on. */
	static void LeaveLoans(FRow& Bag, const FRow* Brought)
	{
		TSet<FString> Own;
		auto EachLoan = [](const FRow& From, TFunctionRef<void(const FString&, const FString&)> Visit)
		{
			if (const auto* Ranks = Obj(From, TEXT("ranks")))
				for (const auto& Rank : Ranks->Values)
					if (const auto* Grants = Obj(*Rank.Value->AsObject(), TEXT("granted")))
						for (const auto& Pair : Grants->Values) if (Pair.Value->AsObject()->HasField(TEXT("left"))) Visit(FString(*Rank.Key), FString(*Pair.Key));
		};
		if (Brought) EachLoan(*Brought, [&](const FString&, const FString& Source) { Own.Add(Source); });
		TArray<TPair<FString,FString>> Lent;
		EachLoan(Bag, [&](const FString& Node, const FString& Source) { if (!Own.Contains(Source)) Lent.Emplace(Node, Source); });
		for (const auto& Pair : Lent) Ensure(Ensure(Ensure(Bag, TEXT("ranks")), Pair.Key), TEXT("granted")).RemoveField(Pair.Value);
	}
	static bool Pack(const FESGTransfer& Transfer, const FString& Holder, const FRow& State, FRow& Records, FString& Problem)
	{
		FLook Look(Transfer, Holder, State);
		for (const FString& Key : Look.Travelling(Holder))
		{
			FTrack T(Look.C);
			T.Load(Key);
			// Money that a service of the visited world holds must be settled there.
			if (Transfer.Stage == EStage::Export && OpenOrders(T)) { Problem = TEXT("pending_order"); return false; }
			auto Data = MakeShared<FRow>();
			Data->SetStringField(TEXT("track"), T.Name());
			Data->SetStringField(TEXT("tree"), T.Tree);
			if (auto Visible = T.Row().TryGetField(TEXT("visible"))) Data->SetField(TEXT("visible"), Visible);
			const FString Key_ = RecordOf(Holder, T.Name());
			auto Bag = Luggage(T);
			if (Transfer.Stage == EStage::Export)
			{
				const auto* Old = Obj(Records, Key_);
				const auto* Brought = Old ? Obj(*Old, TEXT("data")) : nullptr;
				LeaveLoans(*Bag, Brought ? Obj(*Brought, TEXT("data")) : nullptr);
			}
			Data->SetObjectField(TEXT("data"), Bag);
			auto Record = MakeShared<FRow>();
			Record->SetStringField(TEXT("owner"), Transfer.Character);
			Record->SetStringField(TEXT("kind"), TEXT("track"));
			Record->SetNumberField(TEXT("version"), 1);
			Record->SetObjectField(TEXT("data"), Data);
			// What the visited world did not know stays in the luggage as it came.
			Records.SetObjectField(Key_, Record);
		}
		return true;
	}
	static TSharedRef<FJsonObject> StepFor(const TCHAR* Do, const FString& Track, const FString& Holder)
	{
		auto Row = MakeShared<FRow>();
		Row->SetStringField(TEXT("do"), Do);
		Row->SetStringField(TEXT("track"), Track);
		Row->SetStringField(TEXT("of"), Holder);
		return Row;
	}
	static bool Install(const FESGTransfer& Transfer, const FString& Holder, const FRow& State, const FRow& Records, FList& Steps_, FString& Problem)
	{
		FLook Look(Transfer, Holder, State);
		auto Add = [&](TSharedRef<FJsonObject> Row) { Steps_.Add(MakeShared<FJsonValueObject>(Row)); };
		if (Transfer.Stage == EStage::Export)
		{
			// The visitor is gone, and a copy could be used by somebody or get into the way of the next visit.
			for (const FString& Key : Look.Travelling(Holder))
			{
				FTrack T(Look.C);
				T.Load(Key);
				auto Close = StepFor(TEXT("progression_close"), T.Name(), Holder);
				Close->SetBoolField(TEXT("forfeit"), true);
				Close->SetBoolField(TEXT("quiet"), true);
				Add(Close);
			}
			return true;
		}
		for (const FString& Id_ : SortedKeys(Records))
		{
			const auto* Record = Obj(Records, Id_);
			const auto* Data = Record && Str(*Record, TEXT("kind")) == TEXT("track") ? Obj(*Record, TEXT("data")) : nullptr;
			if (!Data) continue;
			const FString Name = Str(*Data, TEXT("track")), Tree = Str(*Data, TEXT("tree"));
			FTrack T(Look.C);
			const bool bHere = T.Load(KeyOf(Name, Holder)) || (T.Load(Name) && T.Owner() == Holder);
			if (Transfer.Stage == EStage::Depart || Transfer.Stage == EStage::Cancel)
			{
				if (!bHere) continue;
				auto Move = StepFor(TEXT("progression_travel"), Name, Holder);
				Move->SetBoolField(TEXT("away"), Transfer.Stage == EStage::Depart);
				Add(Move);
				continue;
			}
			const auto* Bag = Obj(*Data, TEXT("data"));
			const auto* Head = Find(Look.C, TEXT("trees"), Tree);
			if (!Id(Name) || !Id(Tree) || !Bag || !Head || Int(*Head, TEXT("version")) < Int(*Bag, TEXT("edition")))
			{
				// Another world may lack this tree, or have an older one. At home it must not get lost.
				if (Transfer.Stage != EStage::Return) continue;
				Problem = Head ? TEXT("newer_edition") : TEXT("unknown_tree");
				return false;
			}
			// What belongs to a place here is not for visitors, whatever it is where they come from.
			const auto* Terms = Find(Look.C, TEXT("versions"), Tree + TEXT("/") + LexToString(Int(*Head, TEXT("version"))));
			if (Transfer.Stage != EStage::Return && !(Terms && Bool(*Terms, TEXT("travels")))) continue;
			if (bHere && Bool(T.Row(), TEXT("away")))
			{
				auto Back = StepFor(TEXT("progression_travel"), Name, Holder);
				Back->SetBoolField(TEXT("away"), false);
				Add(Back);
			}
			if (!bHere)
			{
				auto Open = StepFor(TEXT("progression_open"), Name, Holder);
				Open->SetStringField(TEXT("tree"), Tree);
				if (Id(Transfer.Player) && Transfer.Player != Holder) Open->SetStringField(TEXT("player"), Transfer.Player);
				if (Str(*Data, TEXT("visible")) == TEXT("all")) Open->SetStringField(TEXT("visible"), TEXT("all"));
				Add(Open);
			}
			// What on_gain did for the ranks travels by itself, or belongs to the world where it happened.
			auto In = StepFor(TEXT("progression_import"), Name, Holder);
			In->SetNumberField(TEXT("revision"), bHere ? Int(T.Row(), TEXT("revision")) : 0);
			In->SetStringField(TEXT("transfer"), Hashed(TEXT("trip"), Transfer.TransferId + LexToString(int32(Transfer.Stage))));
			In->SetObjectField(TEXT("data"), Clone(*Bag));
			In->SetBoolField(TEXT("replace"), true);
			In->SetBoolField(TEXT("quiet"), true);
			In->SetStringField(TEXT("over_cap"), TEXT("refund"));
			Add(In);
		}
		return true;
	}
}

void RegisterESGProgressionTravel()
{
	using namespace ESG::Progression;
	FESGContext::Register(TEXT("progression"), TEXT("progression_export"), &Export, TEXT("host ask track:id of:id? > track:id tree:text catalog_version:int generation:int revision:int data:object"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_import"), &RunImport, TEXT("track:id of:id? revision:int? data:object transfer:id replace:bool? quiet:bool? over_cap:refuse|refund? tree:text? catalog_version:int? generation:int? > changed:bool revision:int catalog_version:int generation:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_travel"), &SetAway, TEXT("host track:id of:id? away:bool > away:bool"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_rename"), &RenameTracks, TEXT("host track:id to:id tree:bool? > count:int followed:int"));
	FESGPortable Tracks;
	Tracks.Kinds.Add(TEXT("track"), 1);
	Tracks.Pack = &Pack;
	Tracks.Install = &Install;
	ESG::RegisterPortable(TEXT("progression"), Tracks);
}
