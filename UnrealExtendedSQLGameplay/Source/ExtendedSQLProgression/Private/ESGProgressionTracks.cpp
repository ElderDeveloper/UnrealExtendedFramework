// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionCore.h"
#include "ESGProgressionPolicies.h"

namespace ESG::Progression
{
	static const FString Module(TEXT("progression"));

	const FRow* Rows(const FESGContext& C, const TCHAR* Family)
	{
		const auto* State = Obj(*C.Root, Module);
		return State ? Obj(*State, Family) : nullptr;
	}
	const FRow* Find(const FESGContext& C, const TCHAR* Family, const FString& Key)
	{
		const auto* All = Rows(C, Family);
		return All ? Obj(*All, Key) : nullptr;
	}
	FRow& Edit(FESGContext& C, const TCHAR* Family, const FString& Key) { return Ensure(Ensure(C.State(Module), Family), Key); }
	void Drop(FESGContext& C, const TCHAR* Family, const FString& Key)
	{
		if (Find(C, Family, Key)) Ensure(C.State(Module), Family).RemoveField(Key);
	}
	void Put(FESGContext& C, const TCHAR* Family, const FString& Key, TSharedRef<FJsonObject> Row) { Ensure(C.State(Module), Family).SetObjectField(Key, Row); }
	TArray<FString> Keys(const FESGContext& C, const TCHAR* Family, const FString& Prefix)
	{
		TArray<FString> Found;
		if (const auto* All = Rows(C, Family))
			for (const auto& Pair : All->Values) if (FString(*Pair.Key).StartsWith(Prefix, ESearchCase::CaseSensitive)) Found.Add(FString(*Pair.Key));
		Found.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		return Found;
	}
	static const TCHAR* const Spread = TEXT("/");
	static constexpr int32 Few = 48;
	static bool IsSpread(const FESGContext& C, const TCHAR* Family, const FString& Base)
	{
		const auto* Row = Find(C, Family, Base);
		return Row && Row->HasField(Spread);
	}
	const FRow* Shelf(const FESGContext& C, const TCHAR* Family, const FString& Base, const FString& Name)
	{
		return Find(C, Family, IsSpread(C, Family, Base) ? Base + Spread + Bucket(Name) : Base);
	}
	void EachShelf(const FESGContext& C, const TCHAR* Family, const FString& Base, TFunctionRef<void(const FRow&)> Visit)
	{
		if (!IsSpread(C, Family, Base)) { if (const auto* Row = Find(C, Family, Base)) Visit(*Row); return; }
		for (int32 I = 0; I < Buckets; ++I) if (const auto* Row = Find(C, Family, Base + Spread + LexToString(I))) Visit(*Row);
	}
	void PutShelf(FESGContext& C, const TCHAR* Family, const FString& Base, TSharedRef<FJsonObject> All)
	{
		if (IsSpread(C, Family, Base)) for (int32 I = 0; I < Buckets; ++I) Drop(C, Family, Base + Spread + LexToString(I));
		Drop(C, Family, Base);
		if (All->Values.IsEmpty()) return;
		if (All->Values.Num() <= Few) { Put(C, Family, Base, All); return; }
		Edit(C, Family, Base).SetNumberField(Spread, Buckets);
		for (const FString& Name : SortedKeys(*All)) Edit(C, Family, Base + Spread + Bucket(Name)).SetField(Name, All->TryGetField(Name));
	}
	FRow& EditShelf(FESGContext& C, const TCHAR* Family, const FString& Base, const FString& Name)
	{
		if (const auto* Row = Find(C, Family, Base); Row && !Row->HasField(Spread) && Row->Values.Num() >= Few && !Row->HasField(Name))
		{
			auto All = Clone(*Row);
			All->SetField(Name, MakeShared<FJsonValueNull>());
			PutShelf(C, Family, Base, All);
			auto& Fresh = Edit(C, Family, Base + Spread + Bucket(Name));
			Fresh.RemoveField(Name);
			return Fresh;
		}
		return Edit(C, Family, IsSpread(C, Family, Base) ? Base + Spread + Bucket(Name) : Base);
	}
	void Unshelve(FESGContext& C, const TCHAR* Family, const FString& Base, const FString& Name)
	{
		const auto* Row = Shelf(C, Family, Base, Name);
		if (!Row || !Row->HasField(Name)) return;
		const FString Key = IsSpread(C, Family, Base) ? Base + Spread + Bucket(Name) : Base;
		if (Row->Values.Num() == 1) Drop(C, Family, Key);
		else Edit(C, Family, Key).RemoveField(Name);
	}
	bool HostOnly(FESGContext& C) { return !Restricted(C) || C.Fail(TEXT("host_only")); }
	bool Known(const FRow& Row, std::initializer_list<const TCHAR*> Names)
	{
		for (const auto& Pair : Row.Values)
		{
			bool bKnown = FString(*Pair.Key).StartsWith(TEXT("_"));
			for (const TCHAR* Name : Names) bKnown = bKnown || FString(*Pair.Key).Equals(Name, ESearchCase::CaseSensitive);
			if (!bKnown) return false;
		}
		return true;
	}
	FList NameList(const TArray<FString>& List)
	{
		FList Values;
		for (const FString& Name : List) Values.Add(MakeShared<FJsonValueString>(Name));
		return Values;
	}

	static TMap<FString,FPricePolicy>& PricePolicies()
	{
		static TMap<FString,FPricePolicy> All;
		return All;
	}
	bool RegisterPricePolicy(const FString& Name, int32 Version, FPricePolicy Policy)
	{
		check(IsInGameThread());
		const FString Key = Name + TEXT("/") + LexToString(Version);
		if (!Id(Name) || Version < 1 || !Policy || PricePolicies().Contains(Key)) return false;
		PricePolicies().Add(Key, Policy);
		return true;
	}
	void UnregisterPricePolicy(const FString& Name, int32 Version) { PricePolicies().Remove(Name + TEXT("/") + LexToString(Version)); }
	FPricePolicy FindPricePolicy(const FString& Name, int32 Version) { return PricePolicies().FindRef(Name + TEXT("/") + LexToString(Version)); }

	// ---- Tracks and their tree

	static FString EditionOf(const FString& Tree, int64 Version) { return Tree + TEXT("/") + LexToString(Version); }
	bool FTrack::Load(const FString& InKey)
	{
		const auto* Found = Find(C, TEXT("tracks"), InKey);
		if (!Found) return false;
		Key = InKey;
		Tree = Str(*Found, TEXT("tree"));
		Version = Int(*Found, TEXT("version"), 1);
		return true;
	}
	const FRow& FTrack::Terms() const
	{
		static const FRow None;
		const auto* Found = Find(C, TEXT("versions"), EditionOf(Tree, Version));
		return Found ? *Found : None;
	}
	TArray<const FRow*, TInlineAllocator<16>> FTrack::NodeRows() const
	{
		const FString Edition = EditionOf(Tree, Version);
		const int32 Count = int32(Int(Terms(), TEXT("parts")));
		if (PartsOf != Edition || Parts.Num() != Count)
		{
			PartsOf = Edition;
			Parts.Reset();
			for (int32 I = 0; I < Count; ++I) Parts.Add(Edition + TEXT("/") + LexToString(I));
		}
		TArray<const FRow*, TInlineAllocator<16>> Found;
		if (const auto* All = Rows(C, TEXT("nodes")))
			for (const FString& Part : Parts) if (const auto* Row = Obj(*All, Part)) Found.Add(Row);
		return Found;
	}
	static const FRow* InRows(TConstArrayView<const FRow*> Parts, const FString& Name, uint32 Hash)
	{
		for (const FRow* Part : Parts)
			if (const auto* Def = Part->Values.FindByHash(Hash, FStringView(Name))) return (*Def)->AsObject().Get();
		return nullptr;
	}
	static const FRow* InRows(TConstArrayView<const FRow*> Parts, const FString& Name) { return InRows(Parts, Name, GetTypeHash(Name)); }
	const FRow* FTrack::Node(const FString& Name) const { return Id(Name) ? InRows(NodeRows(), Name) : nullptr; }
	void FTrack::EachNode(TFunctionRef<void(const FString&, const FRow&)> Visit) const
	{
		for (const FRow* Part : NodeRows()) for (const auto& Pair : Part->Values) Visit(FString(*Pair.Key), *Pair.Value->AsObject());
	}
	/** Each edition remembers what it and all before it did to names: past {"3":{renames,removed,entries}}. */
	static const FRow* StepOf(const FRow& Terms, int64 Version, const TCHAR* Family)
	{
		const auto* Past = Obj(Terms, TEXT("past"));
		const auto* Step = Past ? Obj(*Past, LexToString(Version)) : nullptr;
		return Step ? Obj(*Step, Family) : nullptr;
	}
	FString FTrack::NowCalled(const FString& Name, int64 Since, FString* Left, int64 Until) const
	{
		FString Now = Name;
		const auto& Terms_ = Terms();
		const int64 Last = Until ? FMath::Min(Until, Version) : Version;
		for (int64 V = Terms_.HasField(TEXT("past")) ? Since + 1 : Last + 1; V <= Last; ++V)
		{
			if (const auto* Removed = StepOf(Terms_, V, TEXT("removed")); Removed && Removed->HasField(Now)) { if (Left) *Left = Str(*Removed, Now); return Now; }
			if (const auto* Names = StepOf(Terms_, V, TEXT("renames"))) Now = Str(*Names, Now, Now);
		}
		return Now;
	}
	/** The pages of a guide that have other names now, as one step from that edition to this one. */
	TSharedRef<FJsonObject> PagesSince(const FTrack& T, const FString& Book, int64 Since)
	{
		auto All = MakeShared<FRow>();
		for (int64 V = Since + 1; V <= T.Version; ++V)
		{
			const auto* Books = StepOf(T.Terms(), V, TEXT("entries"));
			const auto* Names = Books ? Obj(*Books, Book) : nullptr;
			if (!Names) continue;
			for (const FString& First : SortedKeys(*All)) All->SetStringField(First, Str(*Names, Str(*All, First), Str(*All, First)));
			for (const auto& Pair : Names->Values) if (!All->HasField(Pair.Key)) All->SetField(Pair.Key, Pair.Value);
		}
		return All;
	}
	TSharedRef<FJsonObject> LevelsSince(const FTrack& T, const FString& Metric, int64 Since)
	{
		auto All = MakeShared<FRow>();
		for (int64 V = Since + 1; V <= T.Version; ++V)
		{
			const auto* Metrics = StepOf(T.Terms(), V, TEXT("levels"));
			const auto* Moves = Metrics ? Obj(*Metrics, Metric) : nullptr;
			if (!Moves) continue;
			for (const FString& First : SortedKeys(*All)) if (const int64 At = Int(*All, First)) All->SetNumberField(First, Int(*Moves, LexToString(At), At));
			for (const auto& Pair : Moves->Values) if (!All->HasField(Pair.Key)) All->SetField(Pair.Key, Pair.Value);
		}
		return All;
	}
	void FollowLevels(const FTrack& T, FRow& Meter, const FRow& Moves)
	{
		if (Moves.Values.IsEmpty()) return;
		if (const auto* Settled = Obj(Meter, TEXT("settled")))
		{
			auto Marks = MakeShared<FRow>();
			for (const auto& Pair : Settled->Values)
				if (const FString To = Moves.HasField(FString(*Pair.Key)) ? LexToString(Int(Moves, FString(*Pair.Key))) : FString(*Pair.Key); To != TEXT("0")) Marks->SetField(To, Pair.Value);
			Meter.SetObjectField(TEXT("settled"), Marks);
		}
		if (const auto* Pending = Obj(Meter, TEXT("pending")))
		{
			auto Claims = MakeShared<FRow>();
			for (const auto& Pair : Pending->Values)
			{
				auto Claim = Clone(*Pair.Value->AsObject());
				const int64 To = Int(Moves, FString(*Pair.Key));
				if (To) Claim->SetNumberField(TEXT("at"), To);
				// What was reached is owed, also after the milestone has left. It stands with the claims of earlier lives then, so
				// that another one can take its threshold.
				Claims->SetObjectField(To ? LexToString(To) : Moves.HasField(FString(*Pair.Key)) ? FString::Printf(TEXT("%sg%lld"), *Pair.Key, Int(T.Row(), TEXT("generation"))) : FString(*Pair.Key), Claim);
			}
			Meter.SetObjectField(TEXT("pending"), Claims);
		}
	}
	const FRow& WithNewNames(const FTrack& T, const FRow& A, FRow& Room)
	{
		if (!T.Terms().HasField(TEXT("past"))) return A;
		bool bAny = false;
		auto Now = [&](const FString& Name)
		{
			// A name that means something today keeps this meaning.
			const FString To = !Id(Name) || T.Node(Name) ? Name : T.NowCalled(Name, 0);
			bAny |= To != Name;
			return To;
		};
		Room = A;
		if (A.HasTypedField<EJson::String>(TEXT("node"))) Room.SetStringField(TEXT("node"), Now(Str(A, TEXT("node"))));
		for (const TCHAR* Field : {TEXT("path"),TEXT("remove"),TEXT("carry"),TEXT("nodes")})
		{
			if (!A.HasTypedField<EJson::Array>(Field)) continue;
			auto List = Arr(A, Field);
			for (auto& V : List)
			{
				if (V && V->Type == EJson::String) V = MakeShared<FJsonValueString>(Now(V->AsString()));
				else if (const auto* Part = AsRow(V); Part && Part->HasTypedField<EJson::String>(TEXT("node")))
				{
					auto Row = MakeShared<FRow>(*Part);
					Row->SetStringField(TEXT("node"), Now(Str(*Part, TEXT("node"))));
					V = MakeShared<FJsonValueObject>(Row);
				}
			}
			Room.SetArrayField(Field, List);
		}
		const FString Book = Str(A, TEXT("collection")), Entry = Str(A, TEXT("entry"));
		if (Id(Book) && Id(Entry))
		{
			const auto* Def = T.Part(TEXT("collections"), Book);
			const auto& Pages = Def ? Arr(*Def, TEXT("entries")) : FList();
			const FString To = Str(*PagesSince(T, Book, 0), Entry, Entry);
			const auto* Page = Shelf(T.C, TEXT("knowledge"), T.Under(Book), Entry);
			if (To != Entry && !(Page && Page->HasField(Entry)) && !Pages.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Entry; })) { Room.SetStringField(TEXT("entry"), To); bAny = true; }
		}
		return bAny ? Room : A;
	}
	FValue FTrack::Term(const TCHAR* Field) const
	{
		if (auto Own = Row().TryGetField(Field)) return Own;
		return Terms().TryGetField(Field);
	}
	int64 FTrack::Number(const TCHAR* Field, int64 Default) const
	{
		return Row().HasField(Field) ? Int(Row(), Field, Default) : Int(Terms(), Field, Default);
	}
	/** The group whose members act for a track: the one that it names, or that its tree names. The party of a tree is the group with
	 * this name. */
	static FString GroupOf(const FESGContext& C, const FRow& Track)
	{
		const FString Own = Str(Track, TEXT("group"));
		const auto* Terms = Own.IsEmpty() ? Find(C, TEXT("versions"), EditionOf(Str(Track, TEXT("tree")), Int(Track, TEXT("version"), 1))) : nullptr;
		return Terms ? Str(*Terms, TEXT("group"), Str(*Terms, TEXT("holder")) == TEXT("party") ? TEXT("party") : TEXT("")) : Own;
	}
	FString FTrack::Group() const { return GroupOf(C, Row()); }
	TArray<FString> FTrack::Members() const
	{
		const FString Name = Group();
		const auto* Rules = Name.IsEmpty() ? nullptr : Obj(*C.Root, TEXT("rules"));
		const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
		const auto* Found = Groups ? Obj(*Groups, Name) : nullptr;
		return Found ? SortedKeys(*Found) : TArray<FString>();
	}
	bool FTrack::ForEach() const { return Str(Terms(), TEXT("to")) == TEXT("each"); }
	FString FTrack::Actor() const { return ForEach() || Members().Contains(By) ? By : Owner(); }
	FString FTrack::Payer() const { return !Row().HasField(TEXT("payer")) && Str(Terms(), TEXT("paid_by")) == TEXT("buyer") ? Actor() : Usual(); }
	FString FTrack::Currency() const { return Str(Row(), TEXT("currency"), Str(Terms(), TEXT("currency"), TEXT("gold"))); }
	const FRow* FTrack::Part(const TCHAR* Family, const FString& Name) const
	{
		const auto* All = Id(Name) ? Obj(Terms(), Family) : nullptr;
		return All ? Obj(*All, Name) : nullptr;
	}

	// ---- Worlds of earlier releases kept a whole track with all its history in one family of that name

	static bool Legacy(const FRow& State, const FString& Name)
	{
		const auto* Old = Obj(State, Name);
		return Old && Str(*Old, TEXT("track")).Equals(Name, ESearchCase::CaseSensitive);
	}
	static void KeepRecent(FESGContext& C, const FString& Place, const FRow& Seen, FRow& Meter)
	{
		TMap<FString,TArray<FString>> Lists;
		for (const FString& Occurrence : SortedKeys(Seen))
		{
			auto& List = Lists.FindOrAdd(Bucket(Occurrence));
			List.Add(Occurrence);
			if (List.Num() > Remembered) List.RemoveAt(0);
		}
		auto All = MakeShared<FRow>();
		for (const auto& Pair : Lists) for (const FString& Occurrence : Pair.Value) All->SetNumberField(Occurrence, 0);
		// Nobody knows their order any more, so the names decide.
		int64 Number = 0;
		for (const FString& Occurrence : SortedKeys(*All)) All->SetNumberField(Occurrence, ++Number);
		Meter.SetNumberField(TEXT("credited"), Number);
		PutShelf(C, TEXT("seen"), Place, All);
	}
	static void Copy(const FRow& From, FRow& To, std::initializer_list<const TCHAR*> Fields)
	{
		for (const TCHAR* Field : Fields) if (auto V = From.TryGetField(Field)) To.SetField(Field, V);
	}
	static void ConvertMeters(FESGContext& C, const FString& Place, const FRow* Meters, const FRow* Metrics, bool bOver = false)
	{
		if (!Meters) return;
		for (const FString& Name : SortedKeys(*Meters))
		{
			const auto& Old = *Obj(*Meters, Name);
			auto& Row = Edit(C, TEXT("meters"), Place + TEXT("/") + Name);
			Copy(Old, Row, {TEXT("current"),TEXT("peak"),TEXT("pending")});
			// A threshold below the peak that does not wait any more was paid.
			const auto* Pending = Obj(Old, TEXT("pending"));
			if (Metrics)
				for (const auto& V : Arr(*Metrics, Name))
				{
					const FString At = LexToString(Int(*V->AsObject(), TEXT("at")));
					if (Int(*V->AsObject(), TEXT("at")) <= Int(Old, TEXT("peak")) && !(Pending && Pending->HasField(At))) Ensure(Row, TEXT("settled")).SetStringField(At, TEXT("earlier"));
				}
			// Nothing counts any more in a window that is over, so nobody has to know what did.
			if (const auto* Seen = bOver ? nullptr : Obj(Old, TEXT("seen"))) KeepRecent(C, Place + TEXT("/") + Name, *Seen, Row);
		}
	}
	static void Convert(FESGContext& C, const FString& Key, const FRow& Old)
	{
		const FString Tree = TEXT("own/") + Key;
		const int64 Version = Int(Old, TEXT("catalog_version"), 1);
		const FString Edition = EditionOf(Tree, Version);
		{
			auto& Row = Edit(C, TEXT("tracks"), Key);
			Copy(Old, Row, {TEXT("track"),TEXT("owner"),TEXT("currency"),TEXT("wallet_cap"),TEXT("reset_fee"),TEXT("revision"),TEXT("generation"),TEXT("season"),TEXT("paid_before")});
			Row.SetStringField(TEXT("tree"), Tree);
			Row.SetNumberField(TEXT("version"), Version);
			// The usual money by its name, so that it is found when it gets another one.
			if (!Row.HasField(TEXT("currency"))) Row.SetStringField(TEXT("currency"), TEXT("gold"));
			const auto* Bought = Obj(Old, TEXT("purchases"));
			Row.SetNumberField(TEXT("next"), (Bought ? Bought->Values.Num() : 0) + 1);
		}
		int32 Part = 0;
		if (const auto* Nodes = Obj(Old, TEXT("nodes")))
			for (const FString& Name : SortedKeys(*Nodes))
			{
				if (const auto* Now = Find(C, TEXT("nodes"), Edition + TEXT("/") + LexToString(Part)); Now && Now->Values.Num() >= 64) ++Part;
				Edit(C, TEXT("nodes"), Edition + TEXT("/") + LexToString(Part)).SetObjectField(Name, Clone(*Obj(*Nodes, Name)));
			}
		{
			auto& Terms = Edit(C, TEXT("versions"), Edition);
			Terms.SetNumberField(TEXT("parts"), Part + 1);
			Terms.SetStringField(TEXT("status"), TEXT("published"));
			if (const auto* Metrics = Obj(Old, TEXT("metrics")))
				for (const auto& Pair : Metrics->Values) Ensure(Ensure(Terms, TEXT("metrics")), FString(*Pair.Key)).SetField(TEXT("levels"), Pair.Value);
			if (const auto* Collections = Obj(Old, TEXT("collections")))
				for (const auto& Pair : Collections->Values)
					if (const auto& Progress = *Pair.Value->AsObject(); Progress.HasField(TEXT("unit"))) // Otherwise never declared, only used.
						Copy(Progress, Ensure(Ensure(Terms, TEXT("collections")), FString(*Pair.Key)), {TEXT("unit"),TEXT("thresholds")});
			// In that release a track could fill any other guide beside the declared ones.
			Terms.SetBoolField(TEXT("other_collections"), true);
		}
		Edit(C, TEXT("trees"), Tree).SetNumberField(TEXT("version"), Version);

		FTrack T(C);
		T.Load(Key);
		if (const auto* Bought = Obj(Old, TEXT("purchases")))
			for (int64 I = 1; I <= Bought->Values.Num(); ++I)
			{
				const auto* Paid = Obj(*Bought, LexToString(I));
				if (!Paid || Paid->HasField(TEXT("retired")) || !Id(Str(*Paid, TEXT("node")))) continue; // Settled long ago.
				auto Record = MakeShared<FRow>();
				Record->SetNumberField(TEXT("id"), I);
				Record->SetNumberField(TEXT("paid"), Int(*Paid, TEXT("paid")));
				Record->SetStringField(TEXT("receipt"), Str(*Paid, TEXT("receipt")));
				auto& Row = Hold(T, Str(*Paid, TEXT("node")));
				auto List = Arr(Row, TEXT("bought"));
				List.Add(MakeShared<FJsonValueObject>(Record));
				Row.SetArrayField(TEXT("bought"), List);
			}
		if (const auto* Grants = Obj(Old, TEXT("grants")))
			for (const FString& Source : SortedKeys(*Grants))
			{
				const auto& G = *Obj(*Grants, Source);
				const int64 Until = Int(G, TEXT("until"));
				const bool bPending = Bool(G, TEXT("pending")), bRevoked = Bool(G, TEXT("revoked"));
				if (bRevoked || (!bPending && !Int(G, TEXT("count")))) End(T, Source, bRevoked ? TEXT("revoked") : *Str(G, TEXT("outcome"), TEXT("zero")));
				else if (!Until || C.Now < Until)
				{
					auto Row = MakeShared<FRow>();
					Copy(G, *Row, {TEXT("count"),TEXT("outcome"),TEXT("refund")});
					if (Until) { Row->SetNumberField(TEXT("until"), Until); WakeBy(T, Until); }
					if (bPending) { Copy(G, *Row, {TEXT("pending"),TEXT("proposed"),TEXT("purchases")}); Row->SetStringField(TEXT("waits"), TEXT("refund")); }
					Ensure(Hold(T, Str(G, TEXT("node"))), TEXT("granted")).SetObjectField(Source, Row);
					Index(T, Source, MakeShared<FJsonValueString>(Str(G, TEXT("node"))));
				}
			}
		if (const auto* Refunds = Obj(Old, TEXT("refunds")))
			for (const FString& Source : SortedKeys(*Refunds)) Owe(T, Source, {T.Currency(), T.Payer(), Int(*Refunds, Source)});
		if (const auto* Jobs = Obj(Old, TEXT("jobs")))
			for (const auto& Pair : Jobs->Values)
				if (const auto& Job = *Pair.Value->AsObject(); !Bool(Job, TEXT("closed")))
				{
					auto& Row = Edit(C, TEXT("jobs"), T.Under(FString(*Pair.Key)));
					Copy(Job, Row, {TEXT("node"),TEXT("due"),TEXT("cost")});
					Row.SetStringField(TEXT("currency"), T.Currency());
					Row.SetStringField(TEXT("payer"), T.Payer());
					Row.SetStringField(TEXT("sponsor"), T.Owner());
				}
		ConvertMeters(C, Key, Obj(Old, TEXT("meters")), Obj(Old, TEXT("metrics")));
		if (const auto* Seasons = Obj(Old, TEXT("seasons")))
			for (const FString& Season : SortedKeys(*Seasons))
			{
				const auto& W = *Obj(*Seasons, Season);
				auto& Row = Edit(C, TEXT("seasons"), T.Under(Season));
				Copy(W, Row, {TEXT("starts_at"),TEXT("ends_at"),TEXT("late"),TEXT("through"),TEXT("closed")});
				if (Bool(W, TEXT("closed"))) Row.SetNumberField(TEXT("closed_at"), C.Now);
				ConvertMeters(C, T.Under(Season), Obj(W, TEXT("meters")), Obj(Old, TEXT("metrics")), Bool(W, TEXT("closed")));
			}
		if (const auto* Collections = Obj(Old, TEXT("collections")))
			for (const FString& Name : SortedKeys(*Collections))
			{
				const auto& Progress = *Obj(*Collections, Name);
				auto& Row = Edit(C, TEXT("collections"), T.Under(Name));
				Copy(Progress, Row, {TEXT("entries"),TEXT("sightings"),TEXT("variants"),TEXT("pending"),TEXT("settled")});
				if (const auto* Seen = Obj(Progress, TEXT("seen"))) KeepRecent(C, T.Under(Name) + Finds, *Seen, Row);
			}
		if (const auto* Knowledge = Obj(Old, TEXT("knowledge")))
			for (const auto& Pair : Knowledge->Values) PutShelf(C, TEXT("knowledge"), T.Under(FString(*Pair.Key)), Clone(*Pair.Value->AsObject()));
	}

	/** Bring a track of an earlier release, and any that is named like one of today's families, into today's rows. */
	bool Modernize(FESGContext& C, const FString& Name)
	{
		const auto* State = Obj(*C.Root, Module);
		if (!State) return false;
		static const TCHAR* const Families[] = {TEXT("tracks"),TEXT("trees"),TEXT("versions"),TEXT("nodes"),TEXT("owned"),TEXT("sources"),TEXT("refunds"),TEXT("jobs"),
			TEXT("meters"),TEXT("seen"),TEXT("seasons"),TEXT("collections"),TEXT("knowledge"),TEXT("quotes"),TEXT("history"),TEXT("orders")};
		TArray<FString> Found;
		for (const TCHAR* Family : Families) if (Legacy(*State, Family)) Found.Add(Family);
		if (!Name.IsEmpty() && Legacy(*State, Name)) Found.AddUnique(Name);
		if (Found.IsEmpty()) return false;
		TArray<TSharedPtr<FJsonObject>> Old;
		for (const FString& Key : Found) Old.Add(State->Values.FindChecked(*Key)->AsObject());
		for (const FString& Key : Found) C.State(Module).RemoveField(Key);
		for (int32 I = 0; I < Found.Num(); ++I) Convert(C, Found[I], *Old[I]);
		return true;
	}
	TArray<FString> LegacyTracks(const FESGContext& C)
	{
		TArray<FString> Found;
		if (const auto* State = Obj(*C.Root, Module))
			for (const FString& Name : SortedKeys(*State)) if (Legacy(*State, Name)) Found.Add(Name);
		return Found;
	}

	// ---- Who may use a track

	bool Allowed(const FESGContext& C, const FRow& Track, ERight Right)
	{
		const FString Owner = Str(Track, TEXT("owner"));
		if (C.Issuer.IsEmpty()) return false;
		if (C.Issuer == Owner || C.Issuer == Str(Track, TEXT("player"))) return true;
		// The holder may be a party, a guild or a crew. Then its members act for it. The track says which group that is,
		// because players can give a group the name of somebody else.
		const FString Group = GroupOf(C, Track);
		const auto* Rules = Obj(*C.Root, TEXT("rules"));
		const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
		const auto* Members = Groups && !Group.IsEmpty() ? Obj(*Groups, Group) : nullptr;
		if (Members && Members->HasField(C.Issuer))
		{
			const auto& Spenders = Arr(Track, TEXT("spenders"));
			if (Right != ERight::Spend || Spenders.IsEmpty()) return true;
			const auto* Rosters = Obj(*Rules, TEXT("rosters"));
			const auto* Roster = Rosters ? Obj(*Rosters, Group) : nullptr;
			const auto* Roles = Roster ? Obj(*Roster, TEXT("roles")) : nullptr;
			const FString Role = Roles ? Str(*Roles, C.Issuer) : FString();
			return !Role.IsEmpty() && Spenders.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Role; });
		}
		return Right == ERight::See && Str(Track, TEXT("visible")) == TEXT("all");
	}
	/** Who holds the track of a tree: the one who is named, or the world, the party or the group of that player when the
	 * tree says so. Of several groups the first one by name counts. */
	static FString HolderOf(const FESGContext& C, const FString& Tree, const FString& Who)
	{
		const auto* Head = Find(C, TEXT("trees"), Tree);
		const auto* Terms = Head ? Find(C, TEXT("versions"), EditionOf(Tree, Int(*Head, TEXT("version")))) : nullptr;
		const FString Holder = Terms ? Str(*Terms, TEXT("holder")) : FString();
		if (Holder == TEXT("world") || Holder == TEXT("party")) return Holder;
		const auto* Rules = Holder == TEXT("group") ? Obj(*C.Root, TEXT("rules")) : nullptr;
		const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
		if (!Groups || Groups->HasField(Who)) return Who;
		for (const FString& Group : SortedKeys(*Groups)) if (Obj(*Groups, Group)->HasField(Who)) return Group;
		return Who;
	}
	/** An empty track with the name of the tree. */
	static bool OpenByName(FESGContext& C, const FString& Name, const FString& Holder, FTrack& T)
	{
		const auto* Head = Find(C, TEXT("trees"), Name);
		if (!Head || !Id(Holder)) return false;
		const int64 Version = Int(*Head, TEXT("version"));
		const FString Key = KeyOf(Name, Holder);
		auto& Row = Edit(C, TEXT("tracks"), Key);
		Row.SetStringField(TEXT("track"), Name);
		Row.SetStringField(TEXT("owner"), Holder);
		Row.SetStringField(TEXT("tree"), Name);
		Row.SetNumberField(TEXT("version"), Version);
		const auto* Rules = Obj(*C.Root, TEXT("rules"));
		const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
		if (Groups && Obj(*Groups, Holder)) Row.SetStringField(TEXT("group"), Holder);
		return T.Load(Key) && SeedCollections(T);
	}

	/** The track that is there. Without one, Open is the holder for whom it can be opened. */
	static bool Held(FESGContext& C, const FRow& A, FTrack& T, ERight Right, FString& Open)
	{
		const FString Name = Str(A, TEXT("track")), Named = Str(A, TEXT("of"));
		if (!Id(Name) || !OptionalIds(A, {TEXT("of")})) return C.Fail(TEXT("track_unavailable"));
		Modernize(C, Name);
		const FString Holder = HolderOf(C, Name, Named.IsEmpty() ? C.Issuer : Named);
		const FString Of = !Named.IsEmpty() || Holder != C.Issuer ? Holder : FString();
		for (const FString& Key : {KeyOf(Name, Of.IsEmpty() ? C.Issuer : Of), Name})
		{
			if (!T.Load(Key) || (!Of.IsEmpty() && T.Owner() != Of)) continue;
			// Work that the host does for a named holder needs no member of it, and neither does a question for its own rules.
			// What a tree gives to all of them belongs to everybody who asks.
			if (Allowed(C, T.Row(), Right) || (Holder != C.Issuer && Named.IsEmpty() && (Right == ERight::See || !Restricted(C))) ||
				((Right == ERight::Produce || Bool(A, TEXT("host"))) && !Of.IsEmpty() && !Restricted(C))) return true;
			return C.Fail(TEXT("track_unavailable"));
		}
		if ((!Restricted(C) || Named.IsEmpty() || Named == C.Issuer) && Id(Holder) && Find(C, TEXT("trees"), Name)) Open = Holder;
		return C.Fail(TEXT("track_unavailable"));
	}
	bool Locate(FESGContext& C, const FRow& A, FTrack& T, ERight Right)
	{
		FString Open;
		return Held(C, A, T, Right, Open);
	}
	bool LocateOrOpen(FESGContext& C, const FRow& A, FTrack& T, ERight Right)
	{
		FString Open;
		if (Held(C, A, T, Right, Open)) return true;
		if (Open.IsEmpty()) return false;
		C.Error.Reset();
		return OpenByName(C, Str(A, TEXT("track")), Open, T) || C.Fail(TEXT("track_unavailable"));
	}
	bool Ask(FESGContext& C, const FRow& A, ERight Right, TFunctionRef<bool(FTrack& T)> Answer)
	{
		FTrack T(C);
		FString Open, Reason, Where, Undone;
		if (Held(C, A, T, Right, Open)) return Answer(T);
		if (Open.IsEmpty()) return false;
		C.Error.Reset();
		auto Output = C.Output;
		C.Attempt([&]
		{
			if (OpenByName(C, Str(A, TEXT("track")), Open, T)) Answer(T);
			Reason = C.Error;
			Where = C.Where;
			Output = C.Output;
			return C.Fail(TEXT("only_asked"));
		}, Undone);
		C.Output = Output;
		C.Where = Where;
		return Reason.IsEmpty() || C.Fail(Reason);
	}

	// ---- Ranks

	const FRow* Held(const FTrack& T, const FString& Node)
	{
		const auto* Row = Shelf(T.C, TEXT("owned"), T.Key, Node);
		return Row ? Obj(*Row, Node) : nullptr;
	}
	FRow& Hold(const FTrack& T, const FString& Node) { return Ensure(EditShelf(T.C, TEXT("owned"), T.Key, Node), Node); }
	void Trim(const FTrack& T, const FString& Node)
	{
		const auto* Row = Held(T, Node);
		const auto* Grants = Row ? Obj(*Row, TEXT("granted")) : nullptr;
		if (Row && Arr(*Row, TEXT("bought")).IsEmpty() && !(Grants && Grants->Values.Num())) Unshelve(T.C, TEXT("owned"), T.Key, Node);
	}
	void EachHeld(const FTrack& T, TFunctionRef<void(const FString&, const FRow&)> Visit)
	{
		EachShelf(T.C, TEXT("owned"), FString(*T.Key), [&](const FRow& Row) { for (const auto& Pair : Row.Values) Visit(FString(*Pair.Key), *Pair.Value->AsObject()); });
	}
	FValue SourceOf(const FTrack& T, const FString& Source)
	{
		const auto* Row = Shelf(T.C, TEXT("sources"), T.Key, Source);
		return Row ? Row->TryGetField(Source) : nullptr;
	}
	void Index(const FTrack& T, const FString& Source, const FValue& Value)
	{
		if (Value) EditShelf(T.C, TEXT("sources"), T.Key, Source).SetField(Source, Value);
		else Unshelve(T.C, TEXT("sources"), T.Key, Source);
	}
	void End(const FTrack& T, const FString& Source, const FString& Outcome)
	{
		auto Row = MakeShared<FRow>();
		Row->SetStringField(TEXT("o"), Outcome);
		Row->SetNumberField(TEXT("at"), T.C.Now);
		Index(T, Source, MakeShared<FJsonValueObject>(Row));
	}
	const FRow* GrantOf(const FTrack& T, const FString& Source, FString* Node)
	{
		const auto Place = SourceOf(T, Source);
		if (!Place || Place->Type != EJson::String) return nullptr;
		if (Node) *Node = Place->AsString();
		const auto* Row = Held(T, Place->AsString());
		const auto* Grants = Row ? Obj(*Row, TEXT("granted")) : nullptr;
		return Grants ? Obj(*Grants, Source) : nullptr;
	}

	static bool PaidFor(const FRow& Record)
	{
		if (Int(Record, TEXT("paid")) > 0) return true;
		if (const auto* Also = Obj(Record, TEXT("also")))
			for (const auto& Pair : Also->Values) if (Int(*Also, FString(*Pair.Key)) > 0) return true;
		return false;
	}
	static void CountPaid(const FTrack& T, FRanks& Paid)
	{
		const auto Parts = T.NodeRows();
		EachHeld(T, [&](const FString& Name, const FRow& Row)
		{
			const auto* Def = InRows(Parts, Name);
			for (const auto& V : Arr(Row, TEXT("bought")))
				if (const auto& Record = *V->AsObject(); PaidFor(Record)) Paid.FindOrAdd(Def ? Str(*Def, TEXT("category")) : FString()) += int32(Int(Record, TEXT("n"), 1));
		});
	}
	FBuild Read(const FTrack& T)
	{
		FBuild Build;
		if (const auto* Prior = Obj(T.Row(), TEXT("paid_before")))
			for (const auto& Pair : Prior->Values) Build.Paid.Add(FString(*Pair.Key), int32(Int(*Prior, FString(*Pair.Key))));
		CountPaid(T, Build.Paid);
		if (const auto Scope = T.Term(TEXT("prices")); Scope && Scope->AsString() == TEXT("holder"))
			for (const FString& Key : SortedKeys(*Rows(T.C, TEXT("tracks"))))
			{
				// One price curve over all trees of a holder.
				FTrack Other(T.C);
				if (Key != T.Key && Other.Load(Key) && Other.Owner() == T.Owner()) CountPaid(Other, Build.Paid);
			}
		const auto Parts = T.NodeRows();
		EachHeld(T, [&](const FString& Name, const FRow& Row)
		{
			for (const auto& V : Arr(Row, TEXT("bought")))
			{
				const int32 Ranks = int32(Int(*V->AsObject(), TEXT("n"), 1));
				Build.Purchased.FindOrAdd(Name) += Ranks;
				Build.Owned.FindOrAdd(Name) += Ranks;
			}
			if (const auto* Grants = Obj(Row, TEXT("granted")))
				for (const auto& Pair : Grants->Values)
				{
					const auto& Grant = *Pair.Value->AsObject();
					const int64 Until = Int(Grant, TEXT("until"));
					if (Bool(Grant, TEXT("pending")) || (Until && T.C.Now >= Until)) continue;
					if (Until) Build.Expiry = FMath::Min(Build.Expiry, Until);
					int32& Count = (Until ? Build.Temporary : Build.Owned).FindOrAdd(Name);
					Count = FMath::Min(256, Count + int32(Int(Grant, TEXT("count"))));
					const auto* Def = Until ? nullptr : InRows(Parts, Name);
					if (Def && Bool(*Def, TEXT("anchor"), true)) Build.Anchored.Add(Name);
				}
		});
		return Build;
	}
	bool Suspends(const FTrack& T)
	{
		const auto Rule = T.Term(TEXT("when_stranded"));
		return Rule && Rule->AsString() == TEXT("suspend");
	}
	int32 Effective(const FTrack& T, const FBuild& Build, const TSet<FString>& Stranded, const FString& Node)
	{
		const auto* Def = T.Node(Node);
		const int32 Owned = Stranded.Contains(Node) ? 0 : Build.Owned.FindRef(Node);
		return Def ? int32(FMath::Min<int64>(Int(*Def, TEXT("cap"), 1), Owned + Build.Temporary.FindRef(Node))) : 0;
	}
	TSet<FString> Strandings(const FTrack& T, const FBuild& Build)
	{
		TArray<FString> Owned;
		for (const auto& Pair : Build.Owned) if (Pair.Value > 0) Owned.Add(Pair.Key);
		FPlan Plan;
		TSet<FString> Lost;
		if (Owned.IsEmpty() || !Compile(T, Build, Owned, Plan)) return Lost;
		// Support grows from the entries and anchors. A loop that lost its last bridge cannot hold itself.
		TArray<bool> Stands, Free;
		Stands.SetNumZeroed(Plan.Names.Num());
		Free.SetNumZeroed(Plan.Names.Num());
		const auto Parts = T.NodeRows();
		for (const FString& Name : Owned) Free[Plan.Index[Name]] = Build.Anchored.Contains(Name) || !Bool(*InRows(Parts, Name), TEXT("sustain"), true);
		for (bool bMore = true; bMore;)
		{
			bMore = false;
			for (const FString& Name : Owned)
			{
				const int32 I = Plan.Index[Name];
				if (Stands[I]) continue;
				const auto& N = Plan.Puzzle.Nodes[I];
				bool bStands = Free[I];
				if (!bStands)
				{
					bool bGates = true;
					for (const auto& Gate : N.Gates)
					{
						if (!Gate.bKeep) continue;
						int32 Met = 0;
						for (const auto& Need : Gate.Needs)
						{
							const auto& Other = Plan.Puzzle.Nodes[Need.Node];
							Met += (Stands[Need.Node] ? Gate.bPurchased ? Other.Purchased : Other.Owned : 0) + (Gate.bEffective ? Other.Temporary : 0) >= Need.Rank;
						}
						bGates &= Met >= Gate.Count;
					}
					int32 Links = 0;
					for (int32 From : N.From) Links += Stands[From];
					bStands = bGates && (N.bEntry || Links >= N.Neighbors);
				}
				if (bStands) { Stands[I] = true; bMore = true; }
			}
		}
		for (const FString& Name : Owned) if (!Stands[Plan.Index[Name]]) Lost.Add(Name);
		return Lost;
	}

	// ---- Definitions

	static bool PriceList(const FValue& V)
	{
		if (V->Type != EJson::Array || V->AsArray().IsEmpty() || V->AsArray().Num() > 256) return false;
		for (const auto& Item : V->AsArray())
			if (!Item || Item->Type != EJson::Number || Item->AsNumber() < 0 || Item->AsNumber() > 1000000 || Item->AsNumber() != FMath::FloorToDouble(Item->AsNumber())) return false;
		return true;
	}
	static bool ValidPrice(const FRow& D)
	{
		for (const TCHAR* Field : {TEXT("price"),TEXT("increase"),TEXT("rank_step")})
			if (D.HasField(Field) && (Int(D, Field, -1) < 0 || Int(D, Field) > 1000000)) return false;
		if (const auto V = D.TryGetField(TEXT("prices")); V && !PriceList(V)) return false;
		const auto* Also = Obj(D, TEXT("also"));
		if (Also)
			for (const auto& Pair : Also->Values)
				if (!Id(FString(*Pair.Key)) || (Pair.Value->Type == EJson::Number ? Int(*Also, FString(*Pair.Key), -1) < 0 || Int(*Also, FString(*Pair.Key)) > 1000000 : !PriceList(Pair.Value))) return false;
		return Also || !D.HasField(TEXT("also"));
	}
	/** The words of attribute_modify, with amounts that it takes up to the last rank. Otherwise the tree would open and this
	 * rank could never be bought. */
	static bool ValidGives(const FRow& D)
	{
		if (Arr(D, TEXT("gives")).Num() > 16) return false;
		const double Ranks = double(Int(D, TEXT("cap"), 1));
		for (const auto& V : Arr(D, TEXT("gives")))
		{
			const auto* Part = AsRow(V);
			if (!Part || !Id(Str(*Part, TEXT("attribute"))) || !OptionalIds(*Part, {TEXT("op")}) || !Part->HasTypedField<EJson::Number>(TEXT("amount")) ||
				!OptionalIntegers(*Part, {TEXT("layer")}) || !Known(*Part, {TEXT("attribute"),TEXT("op"),TEXT("amount"),TEXT("layer")})) return false;
			const FString Op = Str(*Part, TEXT("op"), TEXT("add"));
			const double Amount = Num(*Part, TEXT("amount"));
			const bool bFactor = Op == TEXT("multiply") || Op == TEXT("divide");
			const double Most = FMath::Abs(bFactor ? FMath::Pow(Amount, Ranks) : Op == TEXT("set") ? Amount : Amount * Ranks);
			if ((!bFactor && Op != TEXT("add") && Op != TEXT("percent") && Op != TEXT("percent_less") && Op != TEXT("add_last") && Op != TEXT("set")) ||
				!FMath::IsFinite(Most) || Most > 1.e100 || (Op == TEXT("divide") && Most <= 1.e-9)) return false;
		}
		return true;
	}
	/** Authored steps that a definition keeps for later are checked now, by name and by argument, as the first rank runs them. */
	static bool ValidSteps(FESGContext& C, const FRow& Def, const TCHAR* Field, const FString& Path)
	{
		if (Arr(Def, Field).IsEmpty()) return true;
		const FValue Filled = CountRanks(Def.TryGetField(Field), 1);
		const FString Problem = CheckSteps(C, Filled->AsArray(), C.Where, Path + TEXT(".") + Field, true);
		return Problem.IsEmpty() || C.Fail(Problem);
	}

	/** Chance has no place in the condition of a node. A quote and the purchase after it would hear different answers. */
	static bool Asks(const FValue& V, bool bRoot = true)
	{
		if (!V) return false;
		if (V->Type == EJson::Array) return (!bRoot || V->AsArray().Num()) && !V->AsArray().ContainsByPredicate([&](const FValue& Part) { return !Asks(Part, bRoot); });
		if (V->Type != EJson::Object) return !bRoot;
		bool bQuestion = !bRoot;
		for (const auto& Pair : V->AsObject()->Values)
		{
			if (Pair.Key == TEXT("chance") || !Asks(Pair.Value, false)) return false;
			bQuestion |= Pair.Key == TEXT("ask") || Pair.Key == TEXT("all") || Pair.Key == TEXT("any") || Pair.Key == TEXT("not") || Pair.Key == TEXT("each");
		}
		return bQuestion;
	}
	/** Two requirements that exclude each other can never hold together. Nobody can buy such a node, but it can be given. */
	static bool Contradicts(const TMap<FString,const FRow*>& Nodes, const FString& Name, const FRow& D)
	{
		const auto* Needs = Obj(D, TEXT("requires"));
		if (Needs)
			for (const auto& Need : Needs->Values)
				for (const auto& V : Arr(*Nodes[FString(*Need.Key)], TEXT("excludes"))) if (Needs->HasField(V->AsString()) || V->AsString() == Name) return true;
		return false;
	}
	/** Check the nodes of one tree together. Problem receives the node that is wrong. The own tree of a track may hold nodes
	 * that nobody can buy, as it always could. They are named in the answer. */
	static bool CheckNodes(FESGContext& C, const TMap<FString,const FRow*>& Nodes, FString* Problem, bool bShared)
	{
		FString At;
		auto Refuse = [&](const TCHAR* Reason)
		{
			if (Problem) *Problem = At;
			C.Where = TEXT("nodes.") + At;
			return C.Fail(Reason);
		};
		for (const auto& Pair : Nodes)
		{
			At = Pair.Key;
			const auto* D = Pair.Value;
			if (!D || !Id(Pair.Key) || !Positive(*D, TEXT("cap"), 1, 256) || !Positive(*D, TEXT("neighbors"), 1, 1024) ||
				!Known(*D, {TEXT("title"),TEXT("text"),TEXT("cap"),TEXT("neighbors"),TEXT("entry"),TEXT("protected"),TEXT("sustain"),TEXT("anchor"),TEXT("secret"),TEXT("category"),
					TEXT("price"),TEXT("increase"),TEXT("rank_step"),TEXT("prices"),TEXT("also"),TEXT("from"),TEXT("excludes"),TEXT("requires"),TEXT("effective_requires"),TEXT("gates"),
					TEXT("on_buy"),TEXT("on_gain"),TEXT("on_lose"),TEXT("gives"),TEXT("granted"),TEXT("was"),TEXT("when")}) || !IdList(*D, TEXT("was")) ||
				!OptionalFields(*D, EJson::Boolean, {TEXT("entry"),TEXT("protected"),TEXT("sustain"),TEXT("anchor"),TEXT("secret"),TEXT("granted")}) ||
				!OptionalFields(*D, EJson::Array, {TEXT("on_buy"),TEXT("on_gain"),TEXT("on_lose"),TEXT("gives"),TEXT("excludes"),TEXT("from"),TEXT("gates"),TEXT("prices")}) ||
				!OptionalFields(*D, EJson::Object, {TEXT("requires"),TEXT("effective_requires")}) || !OptionalIds(*D, {TEXT("category")}) || !ValidGives(*D))
				return Refuse(TEXT("invalid_rank"));
			if (!ValidPrice(*D)) return Refuse(TEXT("invalid_price"));
			for (const TCHAR* Field : {TEXT("on_buy"),TEXT("on_gain"),TEXT("on_lose")})
				if (!ValidSteps(C, *D, Field, TEXT("nodes.") + At)) { if (Problem) *Problem = At; return false; }
			if (const FValue When = D->TryGetField(TEXT("when")))
			{
				const FString Place = TEXT("nodes.") + At + TEXT(".when");
				if (!Asks(When)) { Refuse(TEXT("invalid_condition")); C.Where = Place; return false; }
				if (const FString Wrong = CheckCondition(C, CountRanks(When, 1), C.Where, Place, true); !Wrong.IsEmpty()) { if (Problem) *Problem = At; return C.Fail(Wrong); }
			}
			for (const TCHAR* Field : {TEXT("from"),TEXT("excludes")})
			{
				TSet<FString> Seen;
				for (const auto& V : Arr(*D, Field))
				{
					if (!V || V->Type != EJson::String || !Id(V->AsString()) || !Nodes.Contains(V->AsString()) || Seen.Contains(V->AsString()) ||
						V->AsString() == Pair.Key) return Refuse(TEXT("invalid_link"));
					Seen.Add(V->AsString());
				}
			}
			if (!Bool(*D, TEXT("entry")) && Arr(*D, TEXT("from")).Num() && Int(*D, TEXT("neighbors"), 1) > Arr(*D, TEXT("from")).Num()) return Refuse(TEXT("invalid_link"));
			auto Gate = [&](const FRow& Needs)
			{
				for (const auto& Need : Needs.Values)
				{
					const auto* Required = Nodes.FindRef(FString(*Need.Key));
					if (!Id(FString(*Need.Key)) || !Required || FString(*Need.Key) == FString(*Pair.Key) || !Positive(Needs, FString(*Need.Key), 0, Int(*Required, TEXT("cap"), 1))) return false;
				}
				return true;
			};
			for (const TCHAR* Field : {TEXT("requires"),TEXT("effective_requires")})
				if (const auto* Gates = Obj(*D, Field); Gates && !Gate(*Gates)) return Refuse(TEXT("invalid_gate"));
			for (const auto& V : Arr(*D, TEXT("gates")))
			{
				const auto* G = AsRow(V);
				const auto* Any = G ? Obj(*G, TEXT("any")) : nullptr;
				const FString Basis = G ? Str(*G, TEXT("basis"), TEXT("owned")) : FString();
				if (!Any || Any->Values.IsEmpty() || !Gate(*Any) || !Known(*G, {TEXT("any"),TEXT("count"),TEXT("basis"),TEXT("keep")}) || !Positive(*G, TEXT("count"), 1, Any->Values.Num()) ||
					(Basis != TEXT("owned") && Basis != TEXT("effective") && Basis != TEXT("purchased")) || !OptionalFields(*G, EJson::Boolean, {TEXT("keep")})) return Refuse(TEXT("invalid_gate"));
			}
		}
		if (bShared)
			for (const auto& Pair : Nodes)
			{
				At = Pair.Key;
				if (Contradicts(Nodes, At, *Pair.Value)) return Refuse(TEXT("invalid_gate"));
			}
		return true;
	}

	/** One reward for the holder, or one for each member. */
	static bool ValidShare(const FRow& Level)
	{
		const FString To = Str(Level, TEXT("to"));
		return !Level.HasField(TEXT("to")) || To == TEXT("holder") || To == TEXT("each");
	}
	static bool ValidLevels(FESGContext& C, const FValue& V, bool bActions, const FString& Path)
	{
		if (!V || V->Type != EJson::Array) return false;
		int64 Previous = 0;
		for (int32 I = 0; I < V->AsArray().Num(); ++I)
		{
			const auto* Level = AsRow(V->AsArray()[I]);
			if (!Level || Positive(*Level, TEXT("at"), 0, LastExact) <= Previous || !OptionalFields(*Level, EJson::Array, {TEXT("actions")}) ||
				(bActions && Arr(*Level, TEXT("actions")).IsEmpty()) || !ValidShare(*Level) || !OptionalIds(*Level, {TEXT("id")})) return false;
			for (int32 K = 0; K < I; ++K) if (Level->HasField(TEXT("id")) && Str(*AsRow(V->AsArray()[K]), TEXT("id")) == Str(*Level, TEXT("id"))) return false;
			if (!ValidSteps(C, *Level, TEXT("actions"), Path + FString::Printf(TEXT("[%d]"), I))) return false;
			Previous = Int(*Level, TEXT("at"));
		}
		return true;
	}
	/** Milestones, collections and prices of a tree. Terms receives only what was checked. A further part of a tree adds its
	 * metrics and collections to those of the parts before. */
	bool DefineTerms(FESGContext& C, const FRow& A, FRow& Terms, bool bMore)
	{
		auto Free = [&](const TCHAR* Family, const FString& Name)
		{
			if (!bMore || !Obj(Terms, Family) || !Obj(Terms, Family)->HasField(Name)) return true;
			C.Where = FString(Family) + TEXT(".") + Name;
			return C.Fail(TEXT("definition_conflict"));
		};
		if (!OptionalIntegers(A, {TEXT("reset_fee")}, 0, 1000000) || !OptionalIntegers(A, {TEXT("wallet_cap")}, 0)) return C.Fail(TEXT("invalid_fee"));
		if (!OptionalIds(A, {TEXT("currency"),TEXT("when_stranded"),TEXT("prices"),TEXT("price_policy"),TEXT("group")}) || !OptionalFields(A, EJson::Boolean, {TEXT("travels")})) return C.Fail(TEXT("invalid_track"));
		const FString By = Str(A, TEXT("paid_by"), TEXT("holder")), Over = Str(A, TEXT("over_cap"), TEXT("refuse")), Loose = Str(A, TEXT("stranded"), TEXT("refuse"));
		if (!ValidShare(A) || (By != TEXT("holder") && By != TEXT("buyer")) || (Over != TEXT("refuse") && Over != TEXT("refund")) ||
			(Loose != TEXT("refuse") && Loose != TEXT("refund") && Loose != TEXT("keep"))) return C.Fail(TEXT("invalid_track"));
		const FString Stranded = Str(A, TEXT("when_stranded"), TEXT("refuse")), Prices = Str(A, TEXT("prices"), TEXT("track"));
		const FString Paid = Str(A, TEXT("paid_with"), TEXT("fact")), Holder = Str(A, TEXT("holder"), TEXT("character"));
		if ((Paid != TEXT("fact") && Paid != TEXT("item")) || (Holder != TEXT("character") && Holder != TEXT("group") && Holder != TEXT("party") && Holder != TEXT("world"))) return C.Fail(TEXT("invalid_track"));
		if ((Stranded != TEXT("refuse") && Stranded != TEXT("suspend")) || (Prices != TEXT("track") && Prices != TEXT("holder")) ||
			(A.HasField(TEXT("price_policy")) && !FindPricePolicy(Str(A, TEXT("price_policy")), int32(Int(A, TEXT("price_policy_version"), 1))))) return C.Fail(TEXT("invalid_track"));
		if (const auto* Weights = Obj(A, TEXT("weights")))
		{
			for (const auto& Pair : Weights->Values) if (!Id(FString(*Pair.Key)) || !Positive(*Weights, FString(*Pair.Key), 0, 1000000)) return C.Fail(TEXT("invalid_price"));
		}
		else if (A.HasField(TEXT("weights"))) return C.Fail(TEXT("invalid_price"));
		Copy(A, Terms, {TEXT("paid_with"),TEXT("holder"),TEXT("currency"),TEXT("when_stranded"),TEXT("prices"),TEXT("price_policy"),TEXT("price_policy_version"),TEXT("weights"),TEXT("wallet_cap"),TEXT("reset_fee"),TEXT("travels"),
			TEXT("group"),TEXT("to"),TEXT("paid_by"),TEXT("over_cap"),TEXT("stranded")});
		if (!Terms.HasField(TEXT("currency"))) Terms.SetStringField(TEXT("currency"), TEXT("gold"));
		const auto* Metrics = Obj(A, TEXT("metrics"));
		if (!Metrics && A.HasField(TEXT("metrics"))) return C.Fail(TEXT("invalid_metric"));
		if (Metrics)
		{
			if (!bMore) Terms.RemoveField(TEXT("metrics"));
			for (const auto& Pair : Metrics->Values)
			{
				const FString Path = TEXT("metrics.") + FString(*Pair.Key);
				if (!Id(FString(*Pair.Key)) || (Pair.Value->Type != EJson::Array && Pair.Value->Type != EJson::Object)) return C.Fail(TEXT("invalid_metric"));
				auto Def = Pair.Value->Type == EJson::Object ? Clone(*Pair.Value->AsObject()) : MakeShared<FRow>();
				if (Pair.Value->Type == EJson::Array) Def->SetField(TEXT("levels"), Pair.Value);
				const FString Basis = Str(*Def, TEXT("basis"), TEXT("peak")), Overflow = Str(*Def, TEXT("overflow"), TEXT("refuse"));
				if (!Known(*Def, {TEXT("levels"),TEXT("basis"),TEXT("start"),TEXT("cap"),TEXT("overflow"),TEXT("repeat"),TEXT("spendable"),TEXT("auto")}) || !OptionalIntegers(*Def, {TEXT("start"),TEXT("cap")}, 0) ||
					(Basis != TEXT("peak") && Basis != TEXT("current") && Basis != TEXT("total")) || (Overflow != TEXT("refuse") && Overflow != TEXT("clamp")) ||
					!OptionalFields(*Def, EJson::Boolean, {TEXT("spendable"),TEXT("auto")}) || !OptionalFields(*Def, EJson::Object, {TEXT("repeat")})) return C.Fail(TEXT("invalid_metric"));
				if (Def->HasField(TEXT("levels")) && !ValidLevels(C, Def->TryGetField(TEXT("levels")), false, Path)) return C.Fail(TEXT("invalid_curve"));
				if (const auto* Repeat = Obj(*Def, TEXT("repeat")))
					if (!Known(*Repeat, {TEXT("every"),TEXT("times"),TEXT("actions"),TEXT("to")}) || !Positive(*Repeat, TEXT("every"), 0, LastExact) || (Repeat->HasField(TEXT("times")) && !Positive(*Repeat, TEXT("times"))) ||
						!OptionalFields(*Repeat, EJson::Array, {TEXT("actions")}) || !ValidShare(*Repeat) || !ValidSteps(C, *Repeat, TEXT("actions"), Path + TEXT(".repeat"))) return C.Fail(TEXT("invalid_curve"));
				if (!Free(TEXT("metrics"), FString(*Pair.Key))) return false;
				Ensure(Terms, TEXT("metrics")).SetObjectField(Pair.Key, Def);
			}
		}
		const auto* Collections = Obj(A, TEXT("collections"));
		if (!Collections && A.HasField(TEXT("collections"))) return C.Fail(TEXT("invalid_collection"));
		if (Collections)
		{
			if (!bMore) Terms.RemoveField(TEXT("collections"));
			for (const auto& Pair : Collections->Values)
			{
				const FString Path = TEXT("collections.") + FString(*Pair.Key);
				const auto* Def = AsRow(Pair.Value);
				const FString Unit = Def ? Str(*Def, TEXT("unit"), TEXT("entries")) : FString();
				if (!Def || !Id(FString(*Pair.Key)) || !Known(*Def, {TEXT("unit"),TEXT("seed"),TEXT("entries"),TEXT("thresholds"),TEXT("sets"),TEXT("auto"),TEXT("when")}) || !IdList(*Def, TEXT("seed")) || !IdList(*Def, TEXT("entries")) ||
					!OptionalIds(*Def, {TEXT("unit")}) || (Unit != TEXT("entries") && Unit != TEXT("sightings") && Unit != TEXT("variants")) || !OptionalFields(*Def, EJson::Object, {TEXT("sets"),TEXT("when")}) || !OptionalFields(*Def, EJson::Boolean, {TEXT("auto")})) return C.Fail(TEXT("invalid_collection"));
				if (Def->HasField(TEXT("thresholds")) && !ValidLevels(C, Def->TryGetField(TEXT("thresholds")), true, Path)) return C.Fail(TEXT("invalid_collection_award"));
				const auto& Members = Arr(*Def, TEXT("entries"));
				auto Listed = [&](const FValue& V) { return Members.IsEmpty() || Members.ContainsByPredicate([&](const FValue& M) { return M->AsString() == V->AsString(); }); };
				for (const auto& V : Arr(*Def, TEXT("seed"))) if (!Listed(V)) return C.Fail(TEXT("invalid_collection"));
				if (const auto* Conditions = Obj(*Def, TEXT("when")))
					for (const auto& When : Conditions->Values)
					{
						const FString Part = Path + TEXT(".when.") + When.Key;
						if (!Id(FString(*When.Key)) || !Listed(MakeShared<FJsonValueString>(FString(*When.Key))) || !Asks(When.Value)) { C.Where = Part; return C.Fail(TEXT("invalid_condition")); }
						if (const FString Wrong = CheckCondition(C, When.Value, C.Where, Part, true); !Wrong.IsEmpty()) return C.Fail(Wrong);
					}
				if (const auto* Sets = Obj(*Def, TEXT("sets")))
					for (const auto& Set : Sets->Values)
					{
						const auto* Row = AsRow(Set.Value);
						if (!Row || !Id(FString(*Set.Key)) || !Known(*Row, {TEXT("entries"),TEXT("actions"),TEXT("to")}) || !IdList(*Row, TEXT("entries")) || Arr(*Row, TEXT("entries")).IsEmpty() || Arr(*Row, TEXT("actions")).IsEmpty() ||
							!ValidShare(*Row) || !ValidSteps(C, *Row, TEXT("actions"), Path + TEXT(".sets.") + Set.Key)) return C.Fail(TEXT("invalid_collection_award"));
						for (const auto& V : Arr(*Row, TEXT("entries"))) if (!Listed(V)) return C.Fail(TEXT("invalid_collection_award"));
					}
				if (!Free(TEXT("collections"), FString(*Pair.Key))) return false;
				Ensure(Terms, TEXT("collections")).SetObjectField(Pair.Key, Clone(*Def));
			}
		}
		return true;
	}

	static TMap<FString,const FRow*> AllNodes(const FESGContext& C, const FString& Edition)
	{
		TMap<FString,const FRow*> Nodes;
		for (const FString& Key : Keys(C, TEXT("nodes"), Edition + TEXT("/")))
			for (const auto& Pair : Find(C, TEXT("nodes"), Key)->Values) Nodes.Add(FString(*Pair.Key), Pair.Value->AsObject().Get());
		return Nodes;
	}
	void DropVersion(FESGContext& C, const FString& Tree, int64 Version)
	{
		const FString Edition = EditionOf(Tree, Version);
		for (const FString& Key : Keys(C, TEXT("nodes"), Edition + TEXT("/"))) Drop(C, TEXT("nodes"), Key);
		Drop(C, TEXT("versions"), Edition);
	}
	/** Add the nodes of one request to an edition. The rows stay as small as a request. */
	static bool AddPart(FESGContext& C, const FString& Edition, const FRow& Nodes)
	{
		const auto Before = AllNodes(C, Edition);
		for (const auto& Pair : Nodes.Values)
			if (Before.Contains(FString(*Pair.Key)) || Pair.Value->Type != EJson::Object) { C.Where = TEXT("nodes.") + FString(*Pair.Key); return C.Fail(TEXT("invalid_rank")); }
		auto& Terms = Edit(C, TEXT("versions"), Edition);
		const int64 Part = Int(Terms, TEXT("parts"));
		if (Before.Num() + Nodes.Values.Num() > 4096 || Part >= 256) return C.Fail(TEXT("invalid_track"));
		Terms.SetNumberField(TEXT("parts"), Part + 1);
		Put(C, TEXT("nodes"), Edition + TEXT("/") + LexToString(Part), Clone(Nodes));
		return true;
	}
	/** Check a whole edition and make its exclusions two-sided. */
	static bool Publish(FESGContext& C, const FString& Edition, bool bShared, FString* Problem = nullptr)
	{
		if (!CheckNodes(C, AllNodes(C, Edition), Problem, bShared)) return false;
		TMap<FString,TArray<FString>> Opposite;
		TMap<FString,FString> Place;
		for (const FString& Key : Keys(C, TEXT("nodes"), Edition + TEXT("/")))
			for (const auto& Pair : Find(C, TEXT("nodes"), Key)->Values)
			{
				Place.Add(FString(*Pair.Key), Key);
				for (const auto& V : Arr(*Pair.Value->AsObject(), TEXT("excludes"))) Opposite.FindOrAdd(V->AsString()).Add(FString(*Pair.Key));
			}
		for (auto& Pair : Opposite)
		{
			auto List = Arr(*Obj(*Find(C, TEXT("nodes"), Place[Pair.Key]), Pair.Key), TEXT("excludes"));
			const int32 Before = List.Num();
			Pair.Value.Sort();
			for (const FString& Other : Pair.Value)
				if (!List.ContainsByPredicate([&](const FValue& V) { return V->AsString() == Other; })) List.Add(MakeShared<FJsonValueString>(Other));
			if (List.Num() != Before) Ensure(Edit(C, TEXT("nodes"), Place[Pair.Key]), Pair.Key).SetArrayField(TEXT("excludes"), List);
		}
		Edit(C, TEXT("versions"), Edition).SetStringField(TEXT("status"), TEXT("published"));
		return true;
	}

	/** Nodes that no purchase can reach from the entries. A designer may mean to grant them and says so with granted. */
	static TArray<FString> Unreachable(FESGContext& C, const FString& Edition)
	{
		const auto Nodes = AllNodes(C, Edition);
		TSet<FString> Open;
		for (bool bMore = true; bMore;)
		{
			bMore = false;
			for (const auto& Pair : Nodes)
			{
				const auto& D = *Pair.Value;
				if (Open.Contains(Pair.Key)) continue;
				bool bGates = !Contradicts(Nodes, Pair.Key, D);
				for (const TCHAR* Field : {TEXT("requires"),TEXT("effective_requires")})
					if (const auto* Needs = Obj(D, Field)) for (const auto& Need : Needs->Values) bGates &= Open.Contains(FString(*Need.Key));
				for (const auto& V : Arr(D, TEXT("gates")))
				{
					int32 Met = 0;
					for (const auto& Need : Obj(*V->AsObject(), TEXT("any"))->Values) Met += Open.Contains(FString(*Need.Key));
					bGates &= Met >= Int(*V->AsObject(), TEXT("count"), 1);
				}
				int32 Links = 0;
				for (const auto& V : Arr(D, TEXT("from"))) Links += Open.Contains(V->AsString());
				if (Bool(D, TEXT("granted")) || (bGates && (Bool(D, TEXT("entry")) || Links >= Int(D, TEXT("neighbors"), 1)))) { Open.Add(Pair.Key); bMore = true; }
			}
		}
		TArray<FString> Lost;
		for (const auto& Pair : Nodes) if (!Open.Contains(Pair.Key)) Lost.Add(Pair.Key);
		Lost.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		return Lost;
	}

	/** Is this request what the published edition already holds? Publication may have added the other side of an exclusion. */
	static bool Installed(FESGContext& C, const FRow& A, const FTrack& Held_)
	{
		FRow Checked;
		if (!DefineTerms(C, A, Checked)) return false;
		for (const auto& Pair : Checked.Values)
		{
			const auto Old = Held_.Terms().TryGetField(Pair.Key);
			// One part of several knows only its own metrics and collections.
			const auto* Mine = AsRow(Pair.Value);
			bool bSame = Old && Same(*Old, *Pair.Value);
			if (!bSame && Mine && AsRow(Old) && (Pair.Key == TEXT("metrics") || Pair.Key == TEXT("collections")) && Int(A, TEXT("parts"), 1) > 1)
			{
				bSame = true;
				for (const auto& Part : Mine->Values) { const auto Known_ = AsRow(Old)->TryGetField(Part.Key); bSame &= Known_ && Same(*Known_, *Part.Value); }
			}
			// The usual money needs no word, and a part that names none has none to compare.
			if (Pair.Key == TEXT("currency"))
				bSame = Str(Checked, TEXT("currency")) == Str(Held_.Terms(), TEXT("currency"), TEXT("gold")) || (!A.HasField(TEXT("currency")) && Int(A, TEXT("parts"), 1) > 1);
			if (!bSame) { C.Where = Pair.Key; return C.Fail(TEXT("definition_conflict")); }
		}
		// What a whole tree does not say any more has changed as well.
		if (Int(A, TEXT("parts"), 1) == 1)
		{
			for (const auto& Pair : Held_.Terms().Values)
				if (!Checked.HasField(Pair.Key) && Pair.Key != TEXT("parts") && Pair.Key != TEXT("status") && Pair.Key != TEXT("past") && Pair.Key != TEXT("other_collections")) { C.Where = Pair.Key; return C.Fail(TEXT("definition_conflict")); }
			FString Gone;
			Held_.EachNode([&](const FString& Name, const FRow&) { if (!Obj(A, TEXT("nodes"))->HasField(Name)) Gone = Name; });
			if (!Gone.IsEmpty()) { C.Where = TEXT("nodes.") + Gone; return C.Fail(TEXT("definition_conflict")); }
		}
		for (const auto& Pair : Obj(A, TEXT("nodes"))->Values)
		{
			const auto* Old = Held_.Node(FString(*Pair.Key));
			const auto* New = AsRow(Pair.Value);
			C.Where = TEXT("nodes.") + FString(*Pair.Key);
			if (!Old || !New) return C.Fail(TEXT("definition_conflict"));
			auto Left = Clone(*Old), Right = Clone(*New);
			Left->RemoveField(TEXT("excludes"));
			Right->RemoveField(TEXT("excludes"));
			// A price that a host has changed meanwhile is no other definition.
			if (const auto* Authored = Obj(*Left, TEXT("authored")))
			{
				const auto Prices = Clone(*Authored);
				Left->RemoveField(TEXT("authored"));
				for (const auto& Price : Prices->Values)
					if (Int(*Prices, FString(*Price.Key)) < 0) Left->RemoveField(FString(*Price.Key));
					else Left->SetField(Price.Key, Price.Value);
			}
			bool bSame = Json(*Left).Equals(Json(*Right), ESearchCase::CaseSensitive);
			for (const auto& V : Arr(*New, TEXT("excludes"))) bSame &= Arr(*Old, TEXT("excludes")).ContainsByPredicate([&](const FValue& O) { return O->AsString() == V->AsString(); });
			if (!bSame) return C.Fail(TEXT("definition_conflict"));
		}
		C.Where.Reset();
		return true;
	}

	/** What this edition does to names, after everything that the ones before it did. */
	static void AddPast(FESGContext& C, const FString& Edition, const FRow* Before, int64 Version, TSharedRef<FJsonObject> Step)
	{
		const auto* Old = Before ? Obj(*Before, TEXT("past")) : nullptr;
		auto Past = Old ? Clone(*Old) : MakeShared<FRow>();
		if (Step->Values.Num()) Past->SetObjectField(LexToString(Version), Step);
		if (Past->Values.Num()) Edit(C, TEXT("versions"), Edition).SetObjectField(TEXT("past"), Past);
	}
	/** What an edition does to names: renames that lead to a node of it, "was" of its nodes included, and nodes that have
	 * left. A list may name what older editions did as well, so a game sends one list whatever a world has seen. */
	static TSharedPtr<FJsonObject> NameStep(FESGContext& C, const TMap<FString,const FRow*>& Old, const TMap<FString,const FRow*>& New, const FRow& Given, bool bWhole)
	{
		auto Step = MakeShared<FRow>();
		auto Refuse = [&](const FString& Node, const TCHAR* Reason) -> TSharedPtr<FJsonObject> { C.Where = TEXT("nodes.") + Node; C.Fail(Reason); return nullptr; };
		auto Names = Obj(Given, TEXT("renames")) ? Clone(*Obj(Given, TEXT("renames"))) : MakeShared<FRow>();
		auto Leaves = Obj(Given, TEXT("removed")) ? Clone(*Obj(Given, TEXT("removed"))).ToSharedPtr() : nullptr;
		// One word for every node that is not there any more.
		if (const FString Rest = Leaves ? Str(*Leaves, TEXT("*")) : FString(); !Rest.IsEmpty())
		{
			Leaves->RemoveField(TEXT("*"));
			TSet<FString> Former;
			for (const auto& Pair : New) for (const auto& V : Arr(*Pair.Value, TEXT("was"))) Former.Add(V->AsString());
			for (const auto& Pair : Old) if (!New.Contains(Pair.Key) && !Names->HasField(Pair.Key) && !Former.Contains(Pair.Key) && !Leaves->HasField(Pair.Key)) Leaves->SetStringField(Pair.Key, Rest);
		}
		const FRow* Removed = Leaves.Get();
		for (const auto& Pair : New)
			for (const auto& V : Arr(*Pair.Value, TEXT("was"))) if (!Names->HasField(V->AsString())) Names->SetStringField(V->AsString(), Pair.Key);
		for (const FString& Name : SortedKeys(*Names))
		{
			FString To = Str(*Names, Name);
			for (int32 Hop = 0; Hop < 16 && !New.Contains(To) && Names->HasField(To); ++Hop) To = Str(*Names, To);
			if (!Id(Name) || To == Name) return Refuse(Name, TEXT("invalid_rename"));
			if (New.Contains(To)) Ensure(*Step, TEXT("renames")).SetStringField(Name, To);
			else if (Removed && Removed->HasField(To)) Ensure(*Step, TEXT("removed")).SetStringField(Name, Str(*Removed, To));
			else return Refuse(Name, TEXT("invalid_rename"));
		}
		if (Removed)
			for (const FString& Name : SortedKeys(*Removed))
			{
				const FString What = Str(*Removed, Name);
				if (!Id(Name) || (What != TEXT("refund") && What != TEXT("forfeit"))) return Refuse(Name, TEXT("invalid_rename"));
				if (!New.Contains(Name)) Ensure(*Step, TEXT("removed")).SetStringField(Name, What);
			}
		Copy(Given, *Step, {TEXT("entries")});
		// Every node of the edition before this one goes to one place of its own.
		const auto* Leads = Obj(*Step, TEXT("renames"));
		const auto* Gone = Obj(*Step, TEXT("removed"));
		TSet<FString> Taken;
		for (const auto& Pair : Old)
		{
			if (Gone && Gone->HasField(Pair.Key)) continue;
			const FString To = Leads ? Str(*Leads, Pair.Key, Pair.Key) : Pair.Key;
			if (!New.Contains(To)) { if (bWhole) return Refuse(Pair.Key, TEXT("removed_node")); continue; }
			if (Taken.Contains(To)) return Refuse(Pair.Key, TEXT("rename_collision"));
			Taken.Add(To);
		}
		return Step;
	}

	/** Where the milestones of an edition have gone. One is the same as before when it has the same id. */
	static void MoveLevels(const FRow& Before, const FRow& After, FRow& Step)
	{
		const auto* Old = Obj(Before, TEXT("metrics"));
		const auto* New = Obj(After, TEXT("metrics"));
		if (!Old || !New) return;
		for (const auto& Pair : Old->Values)
		{
			const auto* Def = Obj(*New, FString(*Pair.Key));
			if (!Def) continue;
			for (const auto& V : Arr(*Pair.Value->AsObject(), TEXT("levels")))
			{
				const auto& Level = *V->AsObject();
				if (!Level.HasField(TEXT("id"))) continue;
				const auto* Now = Arr(*Def, TEXT("levels")).FindByPredicate([&](const FValue& N) { return Str(*N->AsObject(), TEXT("id")) == Str(Level, TEXT("id")); });
				const int64 From = Int(Level, TEXT("at")), To = Now ? Int(*(*Now)->AsObject(), TEXT("at")) : 0;
				if (From != To) Ensure(Ensure(Step, TEXT("levels")), FString(*Pair.Key)).SetNumberField(LexToString(From), To);
			}
		}
	}

	static bool Follow(FESGContext& C, const TCHAR* Kind, const FString& From, const FString& To)
	{
		FRow Rename;
		Rename.SetStringField(TEXT("kind"), Kind);
		Rename.SetStringField(TEXT("from"), From);
		Rename.SetStringField(TEXT("to"), To);
		return C.Run(TEXT("rule_rename"), Rename);
	}
	/** Every word that stands in a value, names of fields included. */
	static void Mentioned(const FValue& V, TSet<FString>& Words)
	{
		if (!V) return;
		if (V->Type == EJson::String) Words.Add(V->AsString());
		else if (V->Type == EJson::Array) for (const auto& Item : V->AsArray()) Mentioned(Item, Words);
		else if (V->Type == EJson::Object) for (const auto& Pair : V->AsObject()->Values) { Words.Add(FString(*Pair.Key)); Mentioned(Pair.Value, Words); }
	}
	/** Triggers and counts that wait for an event about a talent or a page follow its new name. Calls need no help, they
	 * always name the track, and an old name still leads to the talent there. A name that another tree or guide uses as
	 * well stays, because a filter does not say which of them it means. */
	static bool FollowNames(FESGContext& C, const FString& Tree, const TMap<FString,const FRow*>& Old, const TMap<FString,const FRow*>& New, const FRow& Step)
	{
		if (!Step.HasField(TEXT("renames")) && !Step.HasField(TEXT("entries"))) return true;
		// An edition may give hundreds of new names. One look through the scope tells which of them anybody uses.
		TSet<FString> Words;
		for (const auto& Feature : C.Root->Values) if (FString(*Feature.Key) != Module) Mentioned(Feature.Value, Words);
		TArray<TPair<FString,FString>> Talents, Pages;
		if (const auto* Names = Obj(Step, TEXT("renames")))
			for (const FString& Name : SortedKeys(*Names))
			{
				bool bElsewhere = !Words.Contains(Name) || New.Contains(Name) || !Old.Contains(Name);
				for (const auto& Row : Rows(C, TEXT("nodes"))->Values) bElsewhere |= !FString(*Row.Key).StartsWith(Tree + TEXT("/"), ESearchCase::CaseSensitive) && Row.Value->AsObject()->HasField(Name);
				if (!bElsewhere) Talents.Emplace(Name, Str(*Names, Name));
			}
		if (const auto* Books = Obj(Step, TEXT("entries")))
			for (const FString& Book : SortedKeys(*Books))
				for (const FString& Name : SortedKeys(*Obj(*Books, Book)))
				{
					bool bElsewhere = !Words.Contains(Name);
					for (const auto& Pair : Books->Values) bElsewhere |= FString(*Pair.Key) != Book && Pair.Value->AsObject()->HasField(Name);
					if (const auto* Known_ = Rows(C, TEXT("knowledge")))
						for (const auto& Row : Known_->Values) bElsewhere |= Row.Value->AsObject()->HasField(Name) && !FString(*Row.Key).Contains(TEXT("/") + Book, ESearchCase::CaseSensitive);
					if (!bElsewhere) Pages.Emplace(Name, Str(*Obj(*Books, Book), Name));
				}
		for (const auto& Pair : Talents) if (!Follow(C, TEXT("talent"), Pair.Key, Pair.Value)) return false;
		for (const auto& Pair : Pages) if (Id(Pair.Value) && Pair.Key != Pair.Value && !Follow(C, TEXT("discovery"), Pair.Key, Pair.Value)) return false;
		return true;
	}

	/** Install a tree that many holders share, in one or several requests. */
	static bool InstallTree(FESGContext& C, const FRow& A)
	{
		if (!HostOnly(C)) return false;
		Modernize(C, {});
		const FString Name = Str(A, TEXT("tree"));
		if (Bool(A, TEXT("remove")))
		{
			const auto* Known_ = Find(C, TEXT("trees"), Name);
			if (!Known_) return C.Fail(TEXT("unknown_tree"));
			const int64 Last = Int(*Known_, TEXT("version"));
			if (const auto* Tracks = Rows(C, TEXT("tracks")))
				for (const FString& Key : SortedKeys(*Tracks))
					if (Str(*Find(C, TEXT("tracks"), Key), TEXT("tree")) == Name) { C.Where = TEXT("progression/tracks/") + Key; return C.Fail(TEXT("tree_in_use")); }
			for (int64 I = 1; I <= Last; ++I) if (Find(C, TEXT("versions"), EditionOf(Name, I))) DropVersion(C, Name, I);
			Drop(C, TEXT("trees"), Name);
			C.Output->SetStringField(TEXT("tree"), Name);
			C.Output->SetNumberField(TEXT("version"), Last);
			C.Output->SetBoolField(TEXT("published"), false);
			C.Output->SetBoolField(TEXT("changed"), true);
			return true;
		}
		const auto* Nodes = Obj(A, TEXT("nodes"));
		const int64 Version = Int(A, TEXT("version"));
		const int64 Part = Positive(A, TEXT("part"), 1, 256), Count = Positive(A, TEXT("parts"), Part ? Part : 1, 256);
		if (!Id(Name) || Version < 1 || !Nodes || !Part || Count < Part || !OptionalFields(A, EJson::Object, {TEXT("renames"),TEXT("removed"),TEXT("entries")})) return C.Fail(TEXT("invalid_track"));
		const auto* Head = Find(C, TEXT("trees"), Name);
		const int64 Current = Head ? Int(*Head, TEXT("version")) : 0;
		const FString Edition = EditionOf(Name, Version);
		auto Answer = [&](bool bPublished, bool bChanged)
		{
			C.Output = MakeShared<FRow>();
			C.Output->SetStringField(TEXT("tree"), Name);
			C.Output->SetNumberField(TEXT("version"), Version);
			C.Output->SetBoolField(TEXT("published"), bPublished);
			C.Output->SetBoolField(TEXT("changed"), bChanged);
			return true;
		};
		if (Version < Current) return C.Fail(TEXT("stale_definition"));
		if (Version == Current)
		{
			// A game installs its trees on every start.
			FTrack Now(C);
			Now.Tree = Name;
			Now.Version = Version;
			return Installed(C, A, Now) && Answer(true, false);
		}
		{
			// The first part begins anew, whatever an interrupted start has left. The others follow in order.
			if (Part == 1) DropVersion(C, Name, Version);
			const auto* Draft = Find(C, TEXT("versions"), Edition);
			if (Part != (Draft ? Int(*Draft, TEXT("parts")) : 0) + 1) return C.Fail(TEXT("missing_part"));
			auto& Terms = Edit(C, TEXT("versions"), Edition);
			Terms.SetStringField(TEXT("status"), TEXT("draft"));
			if (!DefineTerms(C, A, Terms, Part > 1)) return false;
			for (const TCHAR* Field : {TEXT("renames"),TEXT("removed"),TEXT("entries")})
				if (const auto* Map = Obj(A, Field)) for (const auto& Pair : Map->Values) Ensure(Terms, Field).SetField(Pair.Key, Pair.Value);
		}
		if (!AddPart(C, Edition, *Nodes)) return false;
		if (Part < Count) return Answer(false, true);
		if (!Publish(C, Edition, true)) return false;
		if (const auto Lost = Unreachable(C, Edition); Lost.Num()) { C.Where = TEXT("nodes.") + Lost[0]; return C.Fail(TEXT("unreachable_node")); }
		{
			auto& Terms = Edit(C, TEXT("versions"), Edition);
			auto Given = MakeShared<FRow>();
			for (const TCHAR* Field : {TEXT("renames"),TEXT("removed"),TEXT("entries")}) { Copy(Terms, *Given, {Field}); Terms.RemoveField(Field); }
			const auto Before = AllNodes(C, EditionOf(Name, Current)), After = AllNodes(C, Edition);
			const auto Step = NameStep(C, Before, After, *Given, true);
			if (!Step) return false;
			const auto* Former = Find(C, TEXT("versions"), EditionOf(Name, Current));
			if (Former) MoveLevels(*Former, *Find(C, TEXT("versions"), Edition), *Step);
			AddPast(C, Edition, Former, Version, Step.ToSharedRef());
			if (Current && !FollowNames(C, Name, Before, After, *Step)) return false;
		}
		Edit(C, TEXT("trees"), Name).SetNumberField(TEXT("version"), Version);
		DropUnused(C);
		return Answer(true, true);
	}

	/** Would these nodes work? Names what is wrong, what no purchase reaches, and the way to one node. */
	static bool CheckTree(FESGContext& C, const FRow& A)
	{
		if (!HostOnly(C)) return false;
		const auto* Nodes = Obj(A, TEXT("nodes"));
		if (!Nodes || !OptionalIds(A, {TEXT("node")})) return C.Fail(TEXT("invalid_track"));
		FESGContext Trial;
		Trial.Issuer = TEXT("check");
		Trial.Now = C.Now;
		const FString Edition(TEXT("own/check/1"));
		FString Problem;
		auto Terms = MakeShared<FRow>();
		bool bValid = DefineTerms(Trial, A, *Terms);
		if (bValid) { Put(Trial, TEXT("versions"), Edition, Terms); bValid = AddPart(Trial, Edition, *Nodes) && Publish(Trial, Edition, true, &Problem); }
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("value"), bValid);
		if (!bValid)
		{
			C.Output->SetStringField(TEXT("reason"), Trial.Error);
			if (!Problem.IsEmpty()) C.Output->SetStringField(TEXT("node"), Problem);
			if (!Trial.Where.IsEmpty()) C.Output->SetStringField(TEXT("where"), Trial.Where);
			return true;
		}
		if (const auto Lost = Unreachable(Trial, Edition); Lost.Num())
		{
			C.Output->SetBoolField(TEXT("value"), false);
			C.Output->SetStringField(TEXT("reason"), TEXT("unreachable_node"));
			C.Output->SetArrayField(TEXT("unreachable"), NameList(Lost));
		}
		if (!A.HasField(TEXT("node"))) return true;
		auto& Row = Edit(Trial, TEXT("tracks"), TEXT("check"));
		Row.SetStringField(TEXT("track"), TEXT("check"));
		Row.SetStringField(TEXT("owner"), TEXT("check"));
		Row.SetStringField(TEXT("tree"), TEXT("own/check"));
		Row.SetNumberField(TEXT("version"), 1);
		FRow Quote;
		Quote.SetStringField(TEXT("track"), TEXT("check"));
		Quote.SetStringField(TEXT("node"), Str(A, TEXT("node")));
		Quote.SetNumberField(TEXT("budget"), 16384);
		if (Trial.Run(TEXT("progression_quote"), Quote)) Copy(*Trial.Output, *C.Output, {TEXT("path"),TEXT("total")});
		else C.Output->SetStringField(TEXT("blocked"), Trial.Error);
		return true;
	}

	// ---- Opening, changing and closing a track

	bool ValidPrior(const FRow* Paid)
	{
		if (Paid)
			for (const auto& Pair : Paid->Values) if ((!FString(*Pair.Key).IsEmpty() && !Id(FString(*Pair.Key))) || !OptionalIntegers(*Paid, {*Pair.Key}, 0, 1000000)) return false;
		return Paid != nullptr;
	}
	static bool OpenTrack(FESGContext& C, const FRow& A)
	{
		if (!HostOnly(C)) return false;
		const FString Name = Str(A, TEXT("track")), Of = Str(A, TEXT("of")), Shared = Str(A, TEXT("tree"));
		const auto* Nodes = Obj(A, TEXT("nodes"));
		if (!Id(Name) || !OptionalIds(A, {TEXT("of"),TEXT("tree"),TEXT("player"),TEXT("payer"),TEXT("group"),TEXT("visible"),TEXT("currency"),TEXT("payment")}) || !IdList(A, TEXT("spenders")) ||
			(Nodes != nullptr) == A.HasField(TEXT("tree"))) return C.Fail(TEXT("invalid_track"));
		Modernize(C, Name);
		const FString Key = Of.IsEmpty() ? Name : KeyOf(Name, Of);
		// One holder has one track of this name, whoever opened it and whichever way it is addressed.
		const auto* Own = Find(C, TEXT("tracks"), Name);
		if (Find(C, TEXT("tracks"), Key) || (!Of.IsEmpty() && Own && Str(*Own, TEXT("owner")) == Of) || (Of.IsEmpty() && Find(C, TEXT("tracks"), KeyOf(Name, C.Issuer))))
		{
			C.Where = TEXT("tracks.") + Name;
			return C.Fail(TEXT("invalid_track"));
		}
		FString Tree = Shared;
		int64 Version = 1;
		if (Nodes)
		{
			Tree = TEXT("own/") + Key;
			const FString Edition = EditionOf(Tree, 1);
			auto Terms = MakeShared<FRow>();
			if (!DefineTerms(C, A, *Terms)) return false;
			Put(C, TEXT("versions"), Edition, Terms);
			if (!AddPart(C, Edition, *Nodes) || !Publish(C, Edition, false)) return false;
			Edit(C, TEXT("trees"), Tree).SetNumberField(TEXT("version"), 1);
		}
		else
		{
			const auto* Head = Find(C, TEXT("trees"), Shared);
			if (!Head) return C.Fail(TEXT("unknown_tree"));
			Version = Int(*Head, TEXT("version"));
			for (const TCHAR* Field : {TEXT("metrics"),TEXT("collections"),TEXT("prices"),TEXT("weights"),TEXT("price_policy"),TEXT("when_stranded"),TEXT("travels"),TEXT("to"),TEXT("paid_by")}) if (A.HasField(Field)) return C.Fail(TEXT("invalid_track"));
		}
		if (!OptionalIntegers(A, {TEXT("reset_fee")}, 0, 1000000) || !OptionalIntegers(A, {TEXT("wallet_cap")}, 0)) return C.Fail(TEXT("invalid_fee"));
		auto& Row = Edit(C, TEXT("tracks"), Key);
		Row.SetStringField(TEXT("track"), Name);
		Row.SetStringField(TEXT("owner"), Of.IsEmpty() ? C.Issuer : Of);
		Row.SetStringField(TEXT("tree"), Tree);
		Row.SetNumberField(TEXT("version"), Version);
		Copy(A, Row, {TEXT("player"),TEXT("payer"),TEXT("group"),TEXT("spenders"),TEXT("visible"),TEXT("currency"),TEXT("wallet_cap"),TEXT("reset_fee"),TEXT("payment")});
		// A guild that exists already acts through its members. A group that somebody founds later under this name does not.
		const auto* Rules = Obj(*C.Root, TEXT("rules"));
		const auto* Groups = Rules ? Obj(*Rules, TEXT("groups")) : nullptr;
		if (!Of.IsEmpty() && !A.HasField(TEXT("group")) && Groups && Obj(*Groups, Of)) Row.SetStringField(TEXT("group"), Of);
		if (A.HasField(TEXT("paid_before")))
		{
			const auto* Paid = Obj(A, TEXT("paid_before"));
			if (!ValidPrior(Paid)) return C.Fail(TEXT("invalid_price"));
			Row.SetObjectField(TEXT("paid_before"), Clone(*Paid));
		}
		FTrack T(C);
		T.Load(Key);
		if (!SeedCollections(T) || (A.HasField(TEXT("season")) && !StartSeason(T, Obj(A, TEXT("season")), C.Now))) return false;
		C.Output = MakeShared<FRow>();
		C.Output->SetStringField(TEXT("track"), Name);
		C.Output->SetNumberField(TEXT("revision"), 0);
		C.Output->SetNumberField(TEXT("catalog_version"), Version);
		// The host may mean to grant them. progression_tree refuses them, unless they say so themselves.
		if (Nodes) if (const auto Lost = Unreachable(C, EditionOf(Tree, 1)); Lost.Num()) C.Output->SetArrayField(TEXT("unreachable"), NameList(Lost));
		return true;
	}

	/** Who plays, pays and may see. What the holder has earned stays. */
	static bool AssignTrack(FESGContext& C, const FRow& A)
	{
		FTrack T(C);
		if (!HostOnly(C) || !Locate(C, A, T, ERight::Produce)) return false;
		static const std::initializer_list<const TCHAR*> Fields = {TEXT("player"),TEXT("payer"),TEXT("group"),TEXT("spenders"),TEXT("visible"),TEXT("wallet_cap"),TEXT("reset_fee")};
		if (!OptionalIds(A, {TEXT("player"),TEXT("payer"),TEXT("group"),TEXT("visible")}) || !IdList(A, TEXT("spenders")) || !IdList(A, TEXT("clear")) ||
			!OptionalIntegers(A, {TEXT("reset_fee")}, 0, 1000000) || !OptionalIntegers(A, {TEXT("wallet_cap")}, 0)) return C.Fail(TEXT("invalid_track"));
		if (Bool(T.Row(), TEXT("writing"))) return C.Fail(TEXT("track_busy"));
		const bool bClears = Arr(A, TEXT("clear")).ContainsByPredicate([](const FValue& V) { return V->AsString() == TEXT("payer"); });
		// Who has paid until now gets it back.
		if (bClears ? T.Usual() != T.Owner() : Str(A, TEXT("payer"), T.Usual()) != T.Usual()) StampPayments(T, false, true);
		auto& Row = T.Change();
		for (const auto& V : Arr(A, TEXT("clear")))
		{
			bool bField = false;
			for (const TCHAR* Field : Fields) bField |= V->AsString() == Field;
			if (!bField || A.HasField(V->AsString())) return C.Fail(TEXT("invalid_track"));
			Row.RemoveField(V->AsString());
		}
		Copy(A, Row, Fields);
		Row.SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")) + 1);
		C.Output = MakeShared<FRow>();
		C.Output->SetNumberField(TEXT("revision"), Int(Row, TEXT("revision")));
		return true;
	}

	/** End a track with everything in it. Open claims, refunds and research must be settled first or given up in so many words. */
	static bool CloseTrack(FESGContext& C, const FRow& A)
	{
		FTrack T(C);
		if (!HostOnly(C) || !Locate(C, A, T, ERight::Produce)) return false;
		const FString Prefix = T.Under({});
		bool bOwed = Keys(C, TEXT("jobs"), Prefix).Num() || Keys(C, TEXT("refunds"), Prefix).Num() || OpenOrders(T);
		for (const TCHAR* Family : {TEXT("meters"),TEXT("collections")})
			for (const FString& Key : Keys(C, Family, Prefix))
				if (const auto* Pending = Obj(*Find(C, Family, Key), TEXT("pending"))) bOwed |= Pending->Values.Num() > 0;
		if (bOwed && !Bool(A, TEXT("forfeit"))) return C.Fail(TEXT("pending_claims"));
		if (!OptionalFields(A, EJson::Boolean, {TEXT("forfeit"),TEXT("quiet")})) return C.Fail(TEXT("invalid_track"));
		if (!Begin(T, A, false)) return false;
		T.bQuiet = Bool(A, TEXT("quiet"));
		const auto Before = Read(T);
		PutShelf(C, TEXT("owned"), T.Key, MakeShared<FRow>());
		if (!Settle(T, Before, TEXT("closed"))) return false;
		Notify(T, TEXT("track_closed"), T.Name(), Int(T.Row(), TEXT("revision")));
		PutShelf(C, TEXT("sources"), T.Key, MakeShared<FRow>());
		for (const TCHAR* Family : {TEXT("refunds"),TEXT("jobs"),TEXT("meters"),TEXT("seen"),TEXT("seasons"),TEXT("collections"),TEXT("knowledge"),TEXT("history")})
			for (const FString& Key : Keys(C, Family, Prefix)) Drop(C, Family, Key);
		// The payment service may still take the money of an order. Then it has to hear that nobody can have the ranks.
		for (const FString& Key : Keys(C, TEXT("orders"), Prefix))
			if (auto& Order = Edit(C, TEXT("orders"), Key); Str(Order, TEXT("state")) != TEXT("closed"))
			{
				Order.SetStringField(TEXT("state"), TEXT("closed"));
				Order.SetNumberField(TEXT("closed_at"), C.Now);
			}
		for (const FString& Key : Keys(C, TEXT("quotes"), TEXT("q"))) if (Str(*Find(C, TEXT("quotes"), Key), TEXT("track")) == T.Key) Drop(C, TEXT("quotes"), Key);
		Drop(C, TEXT("tracks"), T.Key);
		if (T.Tree.StartsWith(TEXT("own/"))) { DropVersion(C, T.Tree, T.Version); Drop(C, TEXT("trees"), T.Tree); }
		C.Output = MakeShared<FRow>();
		C.Output->SetBoolField(TEXT("closed"), true);
		return C.Error.IsEmpty();
	}

	// ---- Another edition of the tree

	/** Owned choices that exclude each other, as "one/other". */
	static TArray<FString> Conflicts(const FTrack& T, const FBuild& Build, const TMap<FString,FString>* Rename = nullptr)
	{
		TArray<FString> Found;
		for (const auto& Pair : Build.Owned)
			if (const auto* Def = Pair.Value > 0 ? T.Node(Pair.Key) : nullptr)
				for (const auto& V : Arr(*Def, TEXT("excludes")))
					if (Build.Owned.FindRef(V->AsString()) > 0)
						Found.Add(Rename ? Rename->FindRef(Pair.Key) + TEXT("/") + Rename->FindRef(V->AsString()) : Pair.Key + TEXT("/") + V->AsString());
		Found.Sort();
		return Found;
	}
	/** Move a track to another edition. Policy: renames, removed {node: refund|forfeit}, over_cap refund, stranded refund|keep. */
	bool Adopt(FTrack& T, int64 Version, const FRow& Policy, const FString& Tree)
	{
		auto& C = T.C;
		const FString Into = Tree.IsEmpty() ? T.Tree : Tree;
		const auto* Renames = Obj(Policy, TEXT("renames"));
		const auto* Removed = Obj(Policy, TEXT("removed"));
		const FString OverCap = Str(Policy, TEXT("over_cap"), TEXT("refuse")), Stranded = Str(Policy, TEXT("stranded"), TEXT("refuse"));
		const auto Before = Read(T);
		const auto Lost = Strandings(T, Before);
		TSet<FString> Giving = GivingPlaces(T, Before);
		FTrack Next(C);
		Next.Key = T.Key;
		Next.Tree = Into;
		Next.Version = Version;
		if (!Find(C, TEXT("versions"), EditionOf(Into, Version))) return C.Fail(TEXT("invalid_catalog_version"));
		auto Refuse = [&](const FString& Node, const TCHAR* Reason) { C.Where = TEXT("nodes.") + Node; return C.Fail(Reason); };

		// Every rank, source and running research finds its new node, or the policy says what becomes of it.
		TMap<FString,FString> Mapped;
		TSet<FString> Taken;
		FString Twice;
		T.EachNode([&](const FString& Name, const FRow&)
		{
			const FString To = Renames ? Str(*Renames, Name, Name) : Name;
			if (!Next.Node(To)) return;
			if (Taken.Contains(To)) Twice = Name;
			Taken.Add(To);
			Mapped.Add(Name, To);
		});
		if (!Twice.IsEmpty()) return Refuse(Twice, TEXT("rename_collision"));
		const auto Clashes = Conflicts(T, Before, &Mapped);
		FPurse Repaid, Abroad;
		FList Records;
		TArray<FGone> Gone;
		auto Remove = [&](const FString& Name, int32 Ranks, bool bRefund)
		{
			FPurse Paid, Foreign;
			if (!Retire(T, Name, Ranks, Paid, Records, &Foreign)) return false;
			if (bRefund)
			{
				for (const auto& Sum : Paid.Sums) Repaid.Add(Sum.Currency, Sum.Payer, Sum.Amount);
				for (const auto& Sum : Foreign.Sums) Abroad.Add(Sum.Currency, Sum.Payer, Sum.Amount);
			}
			return true;
		};
		TArray<FString> Used;
		EachHeld(T, [&](const FString& Name, const FRow&) { Used.AddUnique(Name); });
		const TArray<FString> Jobs = Keys(C, TEXT("jobs"), T.Under({}));
		for (const FString& Key : Jobs) Used.AddUnique(Str(*Find(C, TEXT("jobs"), Key), TEXT("node")));
		Used.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		for (const FString& Name : Used)
		{
			if (Mapped.Contains(Name)) continue;
			const FString What = Removed ? Str(*Removed, Name) : FString();
			if (What != TEXT("refund") && What != TEXT("forfeit")) return Refuse(Name, TEXT("removed_node"));
			if (const int32 Owned = Before.Owned.FindRef(Name), Play = Effective(T, Before, Suspends(T) ? Lost : TSet<FString>(), Name); Owned || Play)
				Gone.Add({Name, Owned, Play, T.Node(Name) ? Clone(*T.Node(Name)).ToSharedPtr() : nullptr});
			if (!Remove(Name, MAX_int32, What == TEXT("refund"))) return false;
			if (const auto* Row = Held(T, Name))
				if (const auto* Grants = Obj(*Row, TEXT("granted")))
					for (const FString& Source : SortedKeys(*Grants))
					{
						Ensure(Hold(T, Name), TEXT("granted")).RemoveField(Source);
						Index(T, Source, nullptr);
					}
			Trim(T, Name);
			for (const FString& Key : Jobs)
				if (const auto* Job = Find(C, TEXT("jobs"), Key); Job && Str(*Job, TEXT("node")) == Name)
				{
					// The research cannot end any more, so its price goes back.
					(Bool(*Job, TEXT("foreign")) ? Abroad : Repaid).Add(Str(*Job, TEXT("currency"), T.Currency()), Str(*Job, TEXT("payer"), T.Usual()), Int(*Job, TEXT("cost")));
					Drop(C, TEXT("jobs"), Key);
				}
		}
		// Rows of renamed nodes move to the place of the new name.
		TArray<TPair<FString,TSharedPtr<FJsonObject>>> Moving;
		EachHeld(T, [&](const FString& Name, const FRow& Row) { if (Mapped[Name] != Name) Moving.Emplace(Name, Clone(Row)); });
		for (const auto& Pair : Moving) Unshelve(C, TEXT("owned"), T.Key, Pair.Key);
		for (const auto& Pair : Moving)
		{
			const FString To = Mapped[Pair.Key];
			EditShelf(C, TEXT("owned"), T.Key, To).SetObjectField(To, Pair.Value);
			if (const auto* Grants = Obj(*Pair.Value, TEXT("granted")))
				for (const auto& Grant : Grants->Values) Index(T, FString(*Grant.Key), MakeShared<FJsonValueString>(To));
		}
		for (const FString& Key : Jobs)
			if (const auto* Job = Find(C, TEXT("jobs"), Key))
				if (const FString To = Mapped[Str(*Job, TEXT("node"))]; To != Str(*Job, TEXT("node"))) Edit(C, TEXT("jobs"), Key).SetStringField(TEXT("node"), To);
		// Entries of a field guide can get new names too.
		if (const auto* Entries = Obj(Policy, TEXT("entries")))
			for (const auto& Collection : Entries->Values)
				if (const auto* Map = AsRow(Collection.Value)) RenameEntries(T, FString(*Collection.Key), *Map);
		if (Into == T.Tree)
			for (const FString& Place : Keys(C, TEXT("meters"), T.Under({})))
			{
				int32 Slash = INDEX_NONE;
				Place.FindLastChar(TEXT('/'), Slash);
				if (const auto Moves = LevelsSince(Next, Place.Mid(Slash + 1), T.Version); Moves->Values.Num()) FollowLevels(T, Edit(C, TEXT("meters"), Place), *Moves);
			}
		T.Change().SetNumberField(TEXT("version"), Version);
		T.Change().SetStringField(TEXT("tree"), Into);
		T.Version = Version;
		T.Tree = Into;

		auto Now = Read(T);
		for (const FString& Name : Used)
		{
			const FString* To = Mapped.Find(Name);
			const int64 Have = To ? Now.Owned.FindRef(*To) : 0, Cap = To ? Int(*T.Node(*To), TEXT("cap"), 1) : 0;
			if (Have <= Cap) continue;
			if (OverCap != TEXT("refund") || Now.Purchased.FindRef(*To) < Have - Cap) return Refuse(*To, TEXT("rank_over_cap"));
			if (!Remove(*To, int32(Have - Cap), true)) return false;
		}
		// Only what this change breaks can speak against it.
		TSet<FString> Old;
		for (const FString& Name : Lost) if (const auto* To = Mapped.Find(Name)) Old.Add(*To);
		Now = Read(T);
		for (int32 Round = 0; Stranded != TEXT("keep") && !Suspends(T); ++Round)
		{
			TArray<FString> Fresh;
			for (const FString& Name : Strandings(T, Now)) if (!Old.Contains(Name) && Now.Purchased.FindRef(Name)) Fresh.Add(Name);
			if (Fresh.IsEmpty()) break;
			Fresh.Sort();
			if (Stranded != TEXT("refund") || Round > 64) return Refuse(Fresh[0], TEXT("stranded_rank"));
			for (const FString& Name : Fresh) if (!Remove(Name, MAX_int32, true)) return false;
			Now = Read(T);
		}
		for (const FString& Pair : Conflicts(T, Now)) if (!Clashes.Contains(Pair)) return Refuse(Pair, TEXT("rank_conflict"));
		if (!PayBack(T, Repaid, TEXT("edition_") + LexToString(Version))) return false;
		for (const auto& Sum : Abroad.Sums) Owe(T, TEXT("edition_") + LexToString(Version), Sum, true);
		Remember(T, TEXT("migrated"), Records);
		// The old ranks under their new names are what the change is measured against.
		FBuild Renamed;
		for (const auto& Pair : Mapped)
		{
			if (const int32 Ranks = Before.Owned.FindRef(Pair.Key)) Renamed.Owned.Add(Pair.Value, Ranks);
			if (const int32 Ranks = Before.Purchased.FindRef(Pair.Key)) Renamed.Purchased.Add(Pair.Value, Ranks);
			if (const int32 Ranks = Before.Temporary.FindRef(Pair.Key)) Renamed.Temporary.Add(Pair.Value, Ranks);
			if (Before.Anchored.Contains(Pair.Key)) Renamed.Anchored.Add(Pair.Value);
		}
		// The new edition may give something else for the same ranks.
		Giving.Append(GivingPlaces(T, Read(T)));
		return Farewell(T, Gone) && CatchUp(T) && SeedCollections(T) && Settle(T, Renamed, TEXT("migrated"), {}, {}, Giving);
	}

	/** progression_migrate: a new edition for one track, or the newest edition of its shared tree. */
	bool Migrate(FTrack& T, const FRow& A)
	{
		auto& C = T.C;
		if (Restricted(C)) return C.Fail(TEXT("permission_denied"));
		const int64 Version = Int(A, TEXT("catalog_version"));
		const auto* Renames = Obj(A, TEXT("renames"));
		const auto* Nodes = Obj(A, TEXT("nodes"));
		if (!OptionalFields(A, EJson::Object, {TEXT("removed"),TEXT("entries")}) || !OptionalIds(A, {TEXT("over_cap"),TEXT("stranded")})) return C.Fail(TEXT("invalid_catalog_version"));
		if (A.HasField(TEXT("tree")))
		{
			// A track that began with nodes of its own joins a tree that many holders share.
			const FString Shared = Str(A, TEXT("tree")), Own = T.Tree;
			const auto* Head = Id(Shared) ? Find(C, TEXT("trees"), Shared) : nullptr;
			if (!Head) return C.Fail(TEXT("unknown_tree"));
			if (!Own.StartsWith(TEXT("own/")) || Nodes || A.HasField(TEXT("catalog_version"))) return C.Fail(TEXT("invalid_catalog_version"));
			const int64 Old = T.Version;
			FTrack Next(C);
			Next.Tree = Shared;
			Next.Version = Int(*Head, TEXT("version"));
			// The track takes the money of the tree from now on.
			if (Str(A, TEXT("currency"), Str(Next.Terms(), TEXT("currency"), TEXT("gold"))) != T.Currency()) StampPayments(T, true, false);
			auto Policy = Clone(A);
			T.EachNode([&](const FString& Node, const FRow&)
			{
				// The tree knows former names of its nodes. What the request says comes first.
				FString Left;
				if (Next.Node(Node) || (Renames && Renames->HasField(Node))) return;
				const FString Now = Next.NowCalled(Node, 0, &Left);
				if (Now != Node) Ensure(*Policy, TEXT("renames")).SetStringField(Node, Now);
				if (!Left.IsEmpty() && !Ensure(*Policy, TEXT("removed")).HasField(Node)) Ensure(*Policy, TEXT("removed")).SetStringField(Node, Left);
			});
			if (!Adopt(T, Next.Version, *Policy, Shared)) return false;
			T.Change().RemoveField(TEXT("currency"));
			Copy(A, T.Change(), {TEXT("currency"),TEXT("wallet_cap"),TEXT("reset_fee")});
			DropVersion(C, Own, Old);
			Drop(C, TEXT("trees"), Own);
			return true;
		}
		if (!T.Tree.StartsWith(TEXT("own/")))
		{
			// The editions of a shared tree carry their own renames.
			const int64 Newest = Int(*Find(C, TEXT("trees"), T.Tree), TEXT("version"));
			if (Nodes || Renames || (A.HasField(TEXT("catalog_version")) && Version != Newest) || Newest == T.Version) return C.Fail(TEXT("invalid_catalog_version"));
			auto Policy = Clone(A);
			FTrack Next(C);
			Next.Tree = T.Tree;
			Next.Version = Newest;
			if (!T.Row().HasField(TEXT("currency")) && Str(Next.Terms(), TEXT("currency"), TEXT("gold")) != T.Currency()) StampPayments(T, true, false);
			// The edition says what becomes of ranks that it has no room for, and a request can say otherwise.
			for (const TCHAR* Field : {TEXT("over_cap"),TEXT("stranded")}) if (!A.HasField(Field)) Copy(Next.Terms(), *Policy, {Field});
			T.EachNode([&](const FString& Node, const FRow&)
			{
				FString Left;
				const FString Now = Next.NowCalled(Node, T.Version, &Left);
				if (Now != Node) Ensure(*Policy, TEXT("renames")).SetStringField(Node, Now);
				if (!Left.IsEmpty() && !Ensure(*Policy, TEXT("removed")).HasField(Node)) Ensure(*Policy, TEXT("removed")).SetStringField(Node, Left);
			});
			if (!A.HasField(TEXT("entries")))
				for (const FString& Key : Keys(C, TEXT("collections"), T.Under({})))
				{
					const FString Book = Key.Mid(T.Key.Len() + 1);
					if (const auto Pages = PagesSince(Next, Book, T.Version); Pages->Values.Num()) Ensure(*Policy, TEXT("entries")).SetObjectField(Book, Pages);
				}
			return Adopt(T, Newest, *Policy);
		}
		if (!Nodes || !OptionalFields(A, EJson::Object, {TEXT("renames")}) || T.Version >= MAX_int32 || Version != T.Version + 1) return C.Fail(TEXT("invalid_catalog_version"));
		const int64 Old = T.Version;
		const FString Edition = EditionOf(T.Tree, Version);
		// What the request does not name stays as it was.
		auto Terms = Clone(T.Terms());
		Terms->RemoveField(TEXT("parts"));
		if (Str(A, TEXT("currency"), T.Currency()) != T.Currency()) StampPayments(T, true, false);
		if (!DefineTerms(C, A, *Terms)) return false;
		Put(C, TEXT("versions"), Edition, Terms);
		Copy(A, T.Change(), {TEXT("currency"),TEXT("wallet_cap"),TEXT("reset_fee")});
		if (!AddPart(C, Edition, *Nodes) || !Publish(C, Edition, false)) return false;
		if (Renames)
			for (const auto& Pair : Renames->Values)
				if (!T.Node(FString(*Pair.Key)) || !Id(Str(*Renames, FString(*Pair.Key)))) return C.Fail(TEXT("invalid_rename"));
		auto Given = MakeShared<FRow>();
		Copy(A, *Given, {TEXT("renames"),TEXT("removed"),TEXT("entries")});
		const auto Step = NameStep(C, AllNodes(C, EditionOf(T.Tree, Old)), AllNodes(C, Edition), *Given, false);
		if (!Step) return false;
		MoveLevels(T.Terms(), *Find(C, TEXT("versions"), Edition), *Step);
		AddPast(C, Edition, &T.Terms(), Version, Step.ToSharedRef());
		auto Policy = Clone(A);
		for (const auto& Pair : Step->Values) Policy->SetField(Pair.Key, Pair.Value);
		if (!Adopt(T, Version, *Policy) || !FollowNames(C, T.Tree, AllNodes(C, EditionOf(T.Tree, Old)), AllNodes(C, Edition), *Step)) return false;
		Edit(C, TEXT("trees"), T.Tree).SetNumberField(TEXT("version"), Version);
		DropVersion(C, T.Tree, Old);
		return true;
	}
	/** Editions of shared trees that no track uses any more. */
	void DropUnused(FESGContext& C)
	{
		TSet<FString> Used;
		if (const auto* Tracks = Rows(C, TEXT("tracks")))
			for (const auto& Pair : Tracks->Values) Used.Add(EditionOf(Str(*Pair.Value->AsObject(), TEXT("tree")), Int(*Pair.Value->AsObject(), TEXT("version"), 1)));
		if (const auto* Editions = Rows(C, TEXT("versions")))
			for (const FString& Edition : SortedKeys(*Editions))
			{
				FString Tree, Number;
				if (!Edition.Split(TEXT("/"), &Tree, &Number, ESearchCase::CaseSensitive, ESearchDir::FromEnd)) continue;
				const auto* Head = Find(C, TEXT("trees"), Tree);
				const int64 Version = FCString::Atoi64(*Number);
				if (Head && Version < Int(*Head, TEXT("version")) && !Used.Contains(Edition)) DropVersion(C, Tree, Version);
			}
	}

	// ---- Numbers for the route search

	bool Compile(const FTrack& T, const FBuild& Build, const TArray<FString>& Wanted, FPlan& Out)
	{
		auto& C = T.C;
		// First the closure of names, then the numbers. An excluded node only matters while it is owned.
		TMap<FString,const FRow*> Defs;
		TArray<const FRow*> Work;
		const auto Parts = T.NodeRows();
		auto Include = [&](const FString& Name)
		{
			const uint32 Hash = GetTypeHash(Name);
			if (Defs.ContainsByHash(Hash, Name)) return true;
			const auto* Def = InRows(Parts, Name, Hash);
			if (!Def) return false;
			Defs.AddByHash(Hash, Name, Def);
			Work.Add(Def);
			return true;
		};
		for (const FString& Name : Wanted) if (!Include(Name)) return C.Fail(TEXT("unknown_rank"));
		TSet<FString> Inert;
		for (int32 I = 0; I < Work.Num(); ++I)
		{
			const auto& D = *Work[I];
			for (const auto& V : Arr(D, TEXT("from"))) Include(V->AsString());
			for (const TCHAR* Field : {TEXT("requires"),TEXT("effective_requires")})
				if (const auto* Needs = Obj(D, Field)) for (const auto& Need : Needs->Values) Include(FString(*Need.Key));
			for (const auto& V : Arr(D, TEXT("gates"))) for (const auto& Need : Obj(*V->AsObject(), TEXT("any"))->Values) Include(FString(*Need.Key));
			for (const auto& V : Arr(D, TEXT("excludes"))) Inert.Add(V->AsString());
		}
		TSet<const FRow*> Asleep;
		for (const FString& Name : Inert) if (!Defs.Contains(Name)) if (const auto* Def = InRows(Parts, Name)) { Defs.Add(Name, Def); Asleep.Add(Def); }
		Defs.GenerateKeyArray(Out.Names);
		Out.Names.Sort([](const FString& L, const FString& R) { return L.Compare(R, ESearchCase::CaseSensitive) < 0; });
		Out.Index.Reserve(Out.Names.Num());
		for (int32 I = 0; I < Out.Names.Num(); ++I) { Out.Index.Add(Out.Names[I], I); Out.Defs.Add(Defs[Out.Names[I]]); }

		auto& P = Out.Puzzle;
		P.Nodes.SetNum(Out.Names.Num());
		TSet<FString> Extra;
		Out.Currencies = {T.Currency()};
		for (const auto& Pair : Defs) if (const auto* Also = Obj(*Pair.Value, TEXT("also"))) for (const auto& Price : Also->Values) if (FString(*Price.Key) != Out.Currencies[0]) Extra.Add(FString(*Price.Key));
		TArray<FString> Others = Extra.Array();
		Others.Sort();
		Out.Currencies.Append(Others);
		if (Out.Currencies.Num() > MaxCurrencies) return C.Fail(TEXT("currency_limit"));
		P.Currencies = Out.Currencies.Num();
		const auto Weights = T.Term(TEXT("weights"));
		for (int32 I = 0; I < P.Currencies; ++I)
		{
			P.Weight[I] = Weights ? Int(*Weights->AsObject(), Out.Currencies[I], I ? 0 : 1) : I ? 0 : 1;
			P.bComparable &= P.Weight[I] > 0;
		}
		const auto PolicyName = T.Term(TEXT("price_policy"));
		const auto Policy = PolicyName ? FindPricePolicy(PolicyName->AsString(), int32(T.Number(TEXT("price_policy_version"), 1))) : nullptr;
		if (PolicyName && !Policy) return C.Fail(TEXT("missing_policy"));
		TMap<FString,int32> Categories;
		for (int32 I = 0; I < Out.Names.Num(); ++I)
		{
			const FString& Name = Out.Names[I];
			const auto& D = *Out.Defs[I];
			auto& N = P.Nodes[I];
			N.Cap = int32(Int(D, TEXT("cap"), 1));
			N.Owned = Build.Owned.FindRef(Name);
			N.Temporary = Build.Temporary.FindRef(Name);
			N.Purchased = Build.Purchased.FindRef(Name);
			N.Neighbors = int32(Int(D, TEXT("neighbors"), 1));
			N.bEntry = Bool(D, TEXT("entry"));
			const FString Category = Str(D, TEXT("category"));
			if (const int32* Same_ = Categories.Find(Category)) N.Category = *Same_;
			else { N.Category = Categories.Num(); Categories.Add(Category, N.Category); P.Paid.Add(Build.Paid.FindRef(Category)); }
			for (const auto& V : Arr(D, TEXT("excludes"))) if (const int32* Other = Out.Index.Find(V->AsString())) N.Excludes.Add(*Other);
			auto& Main = N.Price[0];
			Main.Base = Int(D, TEXT("price"));
			Main.Increase = Int(D, TEXT("increase"));
			Main.Step = Int(D, TEXT("rank_step"));
			Main.Policy = Policy;
			for (const auto& V : Arr(D, TEXT("prices"))) Main.ByRank.Add(int64(V->AsNumber()));
			if (const auto* Also = Obj(D, TEXT("also")))
				for (const auto& Pair : Also->Values)
				{
					auto& Price = N.Price[Out.Currencies.IndexOfByKey(*Pair.Key)];
					if (Pair.Value->Type == EJson::Array) for (const auto& V : Pair.Value->AsArray()) Price.ByRank.Add(int64(V->AsNumber()));
					else Price.Base += Int(*Also, FString(*Pair.Key));
				}
			if (Asleep.Contains(&D)) continue;
			for (const auto& V : Arr(D, TEXT("from"))) N.From.Add(Out.Index[V->AsString()]);
			auto Gate = [&](const FRow& Needs, int32 Count, const FString& Basis, bool bKeep)
			{
				auto& G = N.Gates.AddDefaulted_GetRef();
				for (const FString& Key : SortedKeys(Needs)) G.Needs.Add({Out.Index[Key], int32(Int(Needs, Key))});
				G.Count = Count ? Count : G.Needs.Num();
				G.bEffective = Basis == TEXT("effective");
				G.bPurchased = Basis == TEXT("purchased");
				G.bKeep = bKeep;
			};
			if (const auto* Needs = Obj(D, TEXT("requires"))) Gate(*Needs, 0, TEXT("owned"), true);
			if (const auto* Needs = Obj(D, TEXT("effective_requires"))) Gate(*Needs, 0, TEXT("effective"), false);
			for (const auto& V : Arr(D, TEXT("gates")))
			{
				const auto& G = *V->AsObject();
				const FString Basis = Str(G, TEXT("basis"), TEXT("owned"));
				Gate(*Obj(G, TEXT("any")), int32(Int(G, TEXT("count"), 1)), Basis, Bool(G, TEXT("keep"), Basis != TEXT("effective")));
			}
		}
		return true;
	}
}

void RegisterESGProgressionTracks()
{
	using namespace ESG::Progression;
	FESGContext::Register(TEXT("progression"), TEXT("progression_tree"), &InstallTree, TEXT("host tree:id version:count? nodes:object? remove:bool? part:count? parts:count? holder:character|group|party|world? group:id? to:holder|each? paid_by:holder|buyer? over_cap:refuse|refund? stranded:refuse|refund|keep? paid_with:fact|item? currency:id? wallet_cap:int? reset_fee:int? metrics:object? collections:object? prices:track|holder? weights:object? price_policy:id? price_policy_version:count? when_stranded:refuse|suspend? travels:bool? renames:object? removed:object? entries:object? > tree:id version:int published:bool changed:bool"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_check"), &CheckTree, TEXT("host ask nodes:object node:id? holder:character|group|party|world? group:id? to:holder|each? paid_by:holder|buyer? paid_with:fact|item? currency:id? wallet_cap:int? reset_fee:int? metrics:object? collections:object? prices:track|holder? weights:object? price_policy:id? price_policy_version:count? when_stranded:refuse|suspend? > value:bool reason:text? node:text? where:text? unreachable:array? path:array? total:int? blocked:text?"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_open"), &OpenTrack, TEXT("host track:id nodes:object? tree:id? of:id? player:id? payer:id? group:id? to:holder|each? paid_by:holder|buyer? spenders:ids? visible:holder|all? payment:wallet|external? currency:id? wallet_cap:int? reset_fee:int? paid_before:object? season:object? metrics:object? collections:object? prices:track|holder? weights:object? price_policy:id? price_policy_version:count? when_stranded:refuse|suspend? > track:id revision:int catalog_version:int unreachable:array?"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_assign"), &AssignTrack, TEXT("host track:id of:id? player:id? payer:id? group:id? spenders:ids? visible:holder|all? wallet_cap:int? reset_fee:int? clear:ids? > revision:int"));
	FESGContext::Register(TEXT("progression"), TEXT("progression_close"), &CloseTrack, TEXT("host track:id of:id? forfeit:bool? quiet:bool? > closed:bool"));
}
