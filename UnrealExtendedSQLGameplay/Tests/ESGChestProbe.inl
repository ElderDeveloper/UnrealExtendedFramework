// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Isolated four-player game mode. The fixture owns the player/seat mapping,
// physical reach verdict and public copy. The real Items provider owns moves.
struct FESGChestRace
{
	TWeakPtr<FESQLSession> Session;
	TWeakObjectPtr<AESGProbeController> Players[5];
	int64 Grant[5] = {};
	FESGRequest Lost;
	int64 Revision = 0;
	int32 Turn = 0, Waiting = 0, Pending = 0, Accepted = 0, Stale = 0, Views = 0;
	double Started = 0;
	bool bStarted = false, bResume = false, bFinal = false, bStopped = false, bRevoked = false;

	static int32 Seconds()
	{
		int32 Value = 0;
		FParse::Value(FCommandLine::Get(), TEXT("ESGChestSeconds="), Value);
		return Value;
	}
	static bool Enabled() { return Seconds() > 0; }
	static FString PlayerID(int32 Seat) { return TEXT("guest_") + LexToString(Seat); }
	static FString BagID(int32 Seat) { return Seat ? TEXT("locker_") + LexToString(Seat) : TEXT("chest"); }
	static int32 Holder(int32 Round) { return Round % 2 ? 1 + (Round / 2) % 4 : 0; }

	void Abort(const FString& Why)
	{
		if (bStopped) return;
		bStopped = true;
		ESQLProbe::GameplayNet::Finish(TEXT("chest ") + LexToString(Turn) + TEXT(" ") + Why);
	}

	void Report(int32 Seat, int32 Round, int32 Copies, bool Closed)
	{
		using namespace ESQLProbe::GameplayNet;
		FJsonObject Data;
		Data.SetBoolField(TEXT("iris"), bIris);
		Data.SetStringField(TEXT("role"), Role);
		Data.SetBoolField(TEXT("passed"), true);
		Data.SetNumberField(TEXT("seat"), Seat);
		Data.SetNumberField(TEXT("moves"), Round);
		Data.SetNumberField(TEXT("copies"), Copies);
		Data.SetNumberField(TEXT("bags"), 1);
		Data.SetNumberField(TEXT("ore"), 7);
		Data.SetBoolField(TEXT("closed"), Closed);
		if (!Seat)
		{
			Data.SetNumberField(TEXT("stale"), Stale);
			Data.SetNumberField(TEXT("connections"), Connections);
			Data.SetNumberField(TEXT("elapsed"), FPlatformTime::Seconds() - Started);
			Data.SetBoolField(TEXT("replayed"), bResume);
		}
		Store(TEXT("Result.json"), ESG::Json(Data));
		bStopped = true;
	}

	FESGRequest Plan(int32 Seat, const FString& Key, const FString& Body) const
	{
		FESGRequest R;
		R.Scope = TEXT("market");
		R.Issuer = PlayerID(Seat);
		R.Request = Key;
		R.Input = Body;
		R.Now = Turn;
		return R;
	}

	void Submit(FESGRequest R, TFunction<void(FESGResult)> Reply)
	{
		auto Db = Session.Pin();
		if (!Db) return Abort(TEXT("closed world"));
		ESG::Submit(Db.ToSharedRef(), MoveTemp(R), MoveTemp(Reply));
	}

	// Clockwise priority at each take. Every contender submits against the
	// same scope and stack revisions. Only the winner can return the bag.
	FESGRequest Transfer(int32 Seat) const
	{
		const int32 Owner = Holder(Turn);
		auto R = Plan(Seat, TEXT("move_") + LexToString(Turn),
			FString::Printf(TEXT(R"({"do":"item_move","stack":"satchel","revision":%d,"from":"%s","to":"%s","verified":true,"access":{"chest":%lld}})"),
				Turn + 2, *BagID(Owner), *BagID(Owner ? 0 : Seat), Grant[Seat]));
		R.ExpectedRevision = Revision;
		return R;
	}

	void Join(AESGProbeController* Controller, int32 Seat)
	{
		if (Seat < 1 || Seat > 4 || Players[Seat].IsValid() || Controller->ChestSeat ||
			(bStarted && (Seat != 1 || Turn != 1 || bResume || Grant[1]))) return Abort(TEXT("unexpected login"));
		Controller->ChestSeat = Seat;
		Players[Seat] = Controller;
		for (int32 I = 1; I <= 4; ++I) if (!Players[I].IsValid()) return;
		if (bStarted) return Open(1);
		bStarted = true;
		Submit(Plan(0, TEXT("init"), TEXT(R"({"do":[
			{"do":"item_define","item":"bag","max_stack":1},
			{"do":"item_define","item":"ore","max_stack":10},
			{"do":"item_container_add","owner":"guest_0","container":"chest","slots":300,"shared":true},
			{"do":"item_container_add","owner":"guest_1","container":"locker_1","slots":60},
			{"do":"item_container_add","owner":"guest_2","container":"locker_2","slots":60},
			{"do":"item_container_add","owner":"guest_3","container":"locker_3","slots":60},
			{"do":"item_container_add","owner":"guest_4","container":"locker_4","slots":60},
			{"do":"item_open","container":"chest","verified":true,"ttl":1000000},
			{"do":"item_give","item":"bag","stack":"satchel","to":"chest","verified":true,"access":{"chest":1}},
			{"do":"item_container_add","container":"inside","parent":"satchel","slots":1,"verified":true,"access":{"chest":1}},
			{"do":"item_give","item":"ore","stack":"cargo","count":7,"to":"inside","verified":true,"access":{"chest":1}},
			{"do":"item_close","container":"chest","generation":1}
		]})")), [this](FESGResult R)
		{
			if (!R.bAccepted) return Abort(TEXT("setup ") + R.Reason);
			Open(1);
		});
	}

	void Left(AESGProbeController* Controller)
	{
		if (bStopped) return;
		if (!Controller || Controller->ChestSeat != 1 || Turn != 1 || bResume || !Grant[1]) return Abort(TEXT("unexpected logout"));
		Players[1].Reset();
		Close(1);
	}

	void Open(int32 Seat)
	{
		Submit(Plan(Seat, TEXT("open_") + LexToString(Turn),
			TEXT(R"({"do":"item_open","container":"chest","verified":true,"ttl":1000000})")), [this, Seat](FESGResult R)
		{
			if (!R.bAccepted || R.bReplay) return Abort(TEXT("open ") + R.Reason);
			Grant[Seat] = ESG::Int(*ESG::Parse(R.Output), TEXT("generation"));
			if (!Grant[Seat]) return Abort(TEXT("missing lease"));
			if (Turn == 0 && Seat < 4) return Open(Seat + 1);
			if (Turn == 1)
			{
				Submit(Lost, [this](FESGResult Old)
				{
					if (!Old.bAccepted || !Old.bReplay || !Old.bTerminal) return Abort(TEXT("lost transfer replay"));
					bResume = true;
					Started = FPlatformTime::Seconds();
					Publish();
				});
				return;
			}
			if (Turn == 4) Players[4]->ClientChestAccess(true);
			Publish();
		});
	}

	void Close(int32 Seat)
	{
		Submit(Plan(Seat, TEXT("close_") + LexToString(Turn),
			FString::Printf(TEXT(R"({"do":"item_close","container":"chest","generation":%lld})"), Grant[Seat])), [this, Seat](FESGResult R)
		{
			if (!R.bAccepted) return Abort(TEXT("close ") + R.Reason);
			if (Turn == 1)
			{
				Grant[1] = 0;
				ESQLProbe::GameplayNet::Store(TEXT("Logout.txt"), TEXT("lease closed"));
				return;
			}
			// Exercise a real move after closure with a current stack and
			// scope revision. Only the stale access generation should deny it.
			Players[4]->ClientChestAccess(false);
			auto StaleMove = Transfer(4);
			StaleMove.Request = TEXT("closed");
			StaleMove.ExpectedRevision = R.Revision;
			Grant[4] = 0;
			Submit(MoveTemp(StaleMove), [this](FESGResult Denied)
			{
				if (!Denied.bTerminal || Denied.bAccepted || Denied.Reason != TEXT("access_expired")) return Abort(TEXT("revoked holder ") + Denied.Reason);
				bRevoked = true;
				Publish();
			});
		});
	}

	// The only fields visible to the test party are the bag, its holder
	// and the contents. No authorization tokens or private definitions leave.
	static bool Conserved(const FJsonObject& Data, int32 Round)
	{
		using namespace ESG;
		return Int(Data, TEXT("stacks")) == 2 && Int(Data, TEXT("bags")) == 1 && Int(Data, TEXT("ore")) == 7 &&
			Str(Data, TEXT("outer")) == BagID(Holder(Round)) && Str(Data, TEXT("inner")) == TEXT("inside") &&
			Str(Data, TEXT("parent")) == TEXT("satchel") && Str(Data, TEXT("cargo")) == TEXT("inside") &&
			Int(Data, TEXT("revision")) == Round + 2 && Str(Data, TEXT("owner")) == PlayerID(Holder(Round));
	}

	void Publish()
	{
		auto Db = Session.Pin();
		if (!Db) return Abort(TEXT("missing session"));
		FESQLStatement Q;
		Q.Sql = TEXT("SELECT family,entity,body FROM rule_record WHERE scope='market' AND module='items' AND family IN ('stacks','containers') ")
			TEXT("UNION ALL SELECT 'meta','revision',CAST(revision AS TEXT) FROM rule_scope WHERE scope='market'");
		Db->Read(MoveTemp(Q), [this](FESQLResult Rows)
		{
			using namespace ESG;
			if (!Rows.IsSuccess() || Rows.Rows.Num() != 9) return Abort(TEXT("record count ") + Rows.Message);
			FJsonObject View;
			int32 Count = 0;
			int64 Next = 0;
			for (const auto& Row : Rows.Rows)
			{
				const FString& Key = Row[1].TextValue;
				if (Row[0].TextValue == TEXT("meta"))
				{
					Next = FCString::Atoi64(*Row[2].TextValue);
					continue;
				}
				auto Envelope = Parse(Row[2].TextValue);
				const auto* Record = Obj(*Envelope, TEXT("v"));
				if (!Record) return Abort(TEXT("record shape"));
				if (Row[0].TextValue == TEXT("stacks"))
				{
					++Count;
					if (Key == TEXT("satchel") && Str(*Record, TEXT("item")) == TEXT("bag"))
					{
						View.SetNumberField(TEXT("bags"), Int(*Record, TEXT("count")));
						View.SetStringField(TEXT("outer"), Str(*Record, TEXT("container")));
						View.SetStringField(TEXT("inner"), Str(*Record, TEXT("inner")));
						View.SetNumberField(TEXT("revision"), Int(*Record, TEXT("revision")));
					}
					else if (Key == TEXT("cargo") && Str(*Record, TEXT("item")) == TEXT("ore"))
					{
						View.SetNumberField(TEXT("ore"), Int(*Record, TEXT("count")));
						View.SetStringField(TEXT("cargo"), Str(*Record, TEXT("container")));
					}
				}
				else if (Key == TEXT("inside")) View.SetStringField(TEXT("parent"), Str(*Record, TEXT("parent")));
				else if (Key == BagID(Holder(Turn))) View.SetStringField(TEXT("owner"), Str(*Record, TEXT("owner")));
			}
			View.SetNumberField(TEXT("stacks"), Count);
			if (Next <= Revision || !Conserved(View, Turn)) return Abort(TEXT("bad projection ") + Json(View));
			Revision = Next;
			bFinal = Turn >= 8 && Turn % 2 == 0 && FPlatformTime::Seconds() - Started >= Seconds();
			const FString Body = Json(View);
			Waiting = 0;
			for (int32 I = 1; I <= 4; ++I)
			{
				if (!Grant[I]) continue;
				if (!Players[I].IsValid()) return Abort(TEXT("absent authorized guest"));
				Waiting |= 1 << I;
				Players[I]->ClientChestView(Turn, Revision, Body, bFinal);
			}
		});
	}

	void Choose(int32 Seat, int32 Round, int64 Offered)
	{
		if (Seat < 1 || Seat > 4 || !(Waiting & (1 << Seat)) || Offered != Revision || Round != Turn)
			return Abort(TEXT("unexpected intent"));
		++Views;
		Waiting &= ~(1 << Seat);
		if (Waiting) return;
		if (bFinal)
		{
			if (!bResume || !bRevoked || !Stale || !Grant[4]) return Abort(TEXT("missing coverage"));
			return Report(0, Turn, Views, bRevoked);
		}
		const int32 First = Holder(Turn) ? Holder(Turn) : Holder(Turn + 1);
		Pending = 0;
		Accepted = 0;
		for (int32 I = 1; I <= 4; ++I) if (Grant[I] && (!Holder(Turn) || I == First)) ++Pending;
		for (int32 Offset = 0; Offset < 4; ++Offset)
		{
			const int32 I = (First + Offset - 1) % 4 + 1;
			if (!Grant[I] || (Holder(Turn) && I != First)) continue;
			auto Request = Transfer(I);
			if (!Turn && I == 1) Lost = Request;
			Submit(MoveTemp(Request), [this, I, First](FESGResult R)
			{
				if (bStopped) return;
				if (!R.bTerminal || R.bReplay || R.bAccepted != (I == First) ||
					(!R.bAccepted && R.Reason != TEXT("stale_revision")))
					return Abort(TEXT("move ") + LexToString(I) + TEXT(" ") + R.Reason);
				if (R.bAccepted) ++Accepted;
				else ++Stale;
				if (--Pending) return;
				if (Accepted != 1) return Abort(TEXT("multiple winners"));
				++Turn;
				if (Turn == 1) return ESQLProbe::GameplayNet::Store(TEXT("Committed.txt"), TEXT("no reply sent"));
				if (Turn == 2) return Close(4);
				if (Turn == 4) return Open(4);
				Publish();
			});
		}
	}
};

static FESGChestRace ChestRace;

void AESGProbeController::ServerChestJoin_Implementation(int32 Seat)
{
	if (ChestRace.Enabled()) ChestRace.Join(this, Seat);
}

void AESGProbeController::ClientChestAccess_Implementation(bool Open)
{
	if (!ChestRace.Enabled() || ChestSeat != 4 || bChestClosed != Open || LastChestRound != 1)
		return ChestRace.Abort(TEXT("unexpected access change"));
	bChestClosed = !Open;
	bSawChestClose |= bChestClosed;
}

void AESGProbeController::ClientChestView_Implementation(int32 Round, int64 Revision, const FString& Snapshot, bool Final)
{
	if (ChestRace.bStopped) return;
	const bool bReturning = FParse::Param(FCommandLine::Get(), TEXT("ESGReturn"));
	const int32 Expected = LastChestRound < 0 ? int32(bReturning) : LastChestRound + (ChestSeat == 4 && LastChestRound == 1 ? 3 : 1);
	if (bChestClosed || Round != Expected || Revision <= LastChestRevision ||
		!FESGChestRace::Conserved(*ESG::Parse(Snapshot), Round)) return ChestRace.Abort(TEXT("closed or inconsistent guest copy"));
	LastChestRound = Round;
	LastChestRevision = Revision;
	++Replies;
	ServerChestChoice(Round, Revision);
	if (Final) ChestRace.Report(ChestSeat, Round, Replies, bSawChestClose && Replies == Round - 1);
}

void AESGProbeController::ServerChestChoice_Implementation(int32 Round, int64 Revision)
{
	if (ChestRace.Enabled()) ChestRace.Choose(ChestSeat, Round, Revision);
}
