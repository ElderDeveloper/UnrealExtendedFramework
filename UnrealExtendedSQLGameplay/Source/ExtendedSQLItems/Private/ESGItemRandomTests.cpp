// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ESG::Tests
{
	/** Random players with bags in bags, a grid, worn equipment, a shared limit, the ground, reservations, jobs and
	 * attempts. After every step the rows are checked with rules of their own, without any code of the module. */
	struct FItemHistory
	{
		using FOwned = TMap<FString,int64>;
		FAutomationTestBase& Test;
		FRandomStream Random;
		TSharedRef<FJsonObject> State = MakeShared<FJsonObject>();
		int64 Now = 0;
		int32 Step = 0, Accepted = 0;
		FString Last;
		TMap<FString,int32> Done;

		FItemHistory(FAutomationTestBase& InTest, int32 Seed) : Test(InTest), Random(Seed) {}

		const FJsonObject& Rows(const TCHAR* Family) const
		{
			static const FJsonObject None;
			const auto* Items = Obj(*State,TEXT("items"));
			const auto* Found = Items ? Obj(*Items,Family) : nullptr;
			return Found ? *Found : None;
		}
		const FJsonObject* Stack(const FString& Key) const { return Obj(Rows(TEXT("stacks")),Key); }
		FString Root(FString Bag, int32& Depth) const
		{
			for (Depth=0; Depth<=9; ++Depth)
			{
				const auto* B = Obj(Rows(TEXT("containers")),Bag);
				if (!B || !B->HasField(TEXT("parent"))) return B ? Bag : FString();
				const auto* Parent = Stack(Str(*B,TEXT("parent")));
				if (!Parent) return FString();
				Bag = Str(*Parent,TEXT("container"));
			}
			return FString();
		}
		FString Broken(const FString& What) const { return FString::Printf(TEXT("step %d: %s after %s"),Step,*What,*Last); }

		/** What each owner has of each item. The ground belongs to nobody. */
		FOwned Owned() const
		{
			FOwned Sum;
			for (const auto& Pair : Rows(TEXT("stacks")).Values)
			{
				int32 Depth = 0;
				const auto& S = *Pair.Value->AsObject();
				const auto* Top = Obj(Rows(TEXT("containers")),Root(Str(S,TEXT("container")),Depth));
				if (Top && !Bool(*Top,TEXT("world"))) Sum.FindOrAdd(Str(*Top,TEXT("owner")) + TEXT("/") + Str(S,TEXT("item"))) += Int(S,TEXT("count"));
			}
			return Sum;
		}

		/** An empty text, or the rule that does not hold. */
		FString Check() const
		{
			TMap<FString,double> Weights;
			TMap<FString,TSet<int32>> Cells;
			TSet<FString> Units;
			TMap<FString,int64> Limited;
			for (const auto& Pair : Rows(TEXT("stacks")).Values)
			{
				const auto& S = *Pair.Value->AsObject();
				const auto* D = Obj(Rows(TEXT("catalog")),Str(S,TEXT("item")));
				const FString Bag = Str(S,TEXT("container"));
				const auto* B = Obj(Rows(TEXT("containers")),Bag);
				int32 Depth = 0;
				const FString Top = Root(Bag,Depth);
				if (!D || !B || Top.IsEmpty()) return Broken(FString(*Pair.Key) + TEXT(" lies nowhere"));
				const auto& T = *Obj(Rows(TEXT("containers")),Top);
				const int64 Count = Int(S,TEXT("count"));
				int64 Sum = 0, Cost = 0, Before = 0;
				bool bKnown = true;
				for (const auto& V : Arr(S,TEXT("lots")))
				{
					const auto& L = *V->AsObject();
					const int64 From = Int(L,TEXT("start")), Until = Int(L,TEXT("end")), Of = Int(L,TEXT("units")), Price = Int(L,TEXT("cost"),-1), Due = Int(L,TEXT("expires"),Int(S,TEXT("expires"),MAX_int64));
					if (From < 0 || From >= Until || Until > Of || Due < Before) return Broken(FString(*Pair.Key) + TEXT(" has a wrong lot"));
					Before = Due;
					Sum += Until - From;
					bKnown &= Price >= 0;
					Cost += Price * Until / Of - Price * From / Of;
					for (int64 I=From; I<Until; ++I)
					{
						bool bTwice = false;
						Units.Add(LexToString(Int(L,TEXT("birth"))) + TEXT("/") + LexToString(I),&bTwice);
						if (bTwice) return Broken(FString(*Pair.Key) + TEXT(" holds a unit that exists twice"));
					}
				}
				if (Sum != Count || Count < 1) return Broken(FString(*Pair.Key) + TEXT(" counts wrong"));
				if (bKnown != S.HasField(TEXT("cost")) || (bKnown && Cost != Int(S,TEXT("cost")))) return Broken(FString(*Pair.Key) + TEXT(" costs something else"));
				if (Count > FMath::Min(Int(*D,TEXT("max_stack"),1),Int(*B,TEXT("stack_limit"),1000000))) return Broken(FString(*Pair.Key) + TEXT(" is too large"));
				if (S.HasField(TEXT("order"))) return Broken(FString(*Pair.Key) + TEXT(" kept its order"));
				if (S.HasField(TEXT("bound")) && Str(S,TEXT("bound")) != Str(T,TEXT("owner"))) return Broken(FString(*Pair.Key) + TEXT(" is bound to somebody else"));
				if (S.HasField(TEXT("spawn")) != Bool(*B,TEXT("world"))) return Broken(FString(*Pair.Key) + TEXT(" has a wrong spawn"));
				if (S.HasField(TEXT("inner")))
				{
					const auto* Inner = Obj(Rows(TEXT("containers")),Str(S,TEXT("inner")));
					if (!Inner || Str(*Inner,TEXT("parent")) != FString(*Pair.Key) || Count != 1) return Broken(FString(*Pair.Key) + TEXT(" lost its interior"));
				}
				if (S.HasField(TEXT("hold")))
				{
					const auto* Hold = Obj(Rows(TEXT("holds")),Str(S,TEXT("hold")));
					if (!Hold || !Arr(*Hold,TEXT("stacks")).ContainsByPredicate([&](const auto& V) { return V->AsString() == FString(*Pair.Key); })) return Broken(FString(*Pair.Key) + TEXT(" is held by nobody"));
				}
				if (D->HasField(TEXT("most_owned")) && !Bool(T,TEXT("world"))) Limited.FindOrAdd(Str(T,TEXT("owner")) + TEXT("/") + Str(S,TEXT("item"))) += Count;
				// Its weight counts in every bag around it.
				for (FString Around = Bag;;)
				{
					Weights.FindOrAdd(Around) += Num(*D,TEXT("weight")) * Count;
					const auto& A = *Obj(Rows(TEXT("containers")),Around);
					if (!A.HasField(TEXT("parent"))) break;
					Around = Str(*Stack(Str(A,TEXT("parent"))),TEXT("container"));
				}
				const int32 Slot = int32(Int(S,TEXT("slot"),-1)), Cols = int32(Int(*B,TEXT("columns"))), Names = Arr(*B,TEXT("slot_names")).Num();
				const bool bTurn = Bool(S,TEXT("turn"));
				const int32 W = Cols ? int32(Int(*D,bTurn ? TEXT("height") : TEXT("width"),1)) : 1, H = Cols ? int32(Int(*D,bTurn ? TEXT("width") : TEXT("height"),1)) : 1;
				const int32 Places = Names ? Names : int32(Int(*B,TEXT("slots"),65536));
				if (Slot < 0 || (Cols && Slot % Cols + W > Cols)) return Broken(FString(*Pair.Key) + TEXT(" lies over the edge"));
				for (int32 Y=0; Y<H; ++Y)
					for (int32 X=0; X<W; ++X)
					{
						bool bTaken = false;
						const int32 Cell = Slot + Y * Cols + X;
						Cells.FindOrAdd(Bag).Add(Cell,&bTaken);
						if (bTaken || Cell >= Places) return Broken(FString::Printf(TEXT("%s has no place at %d of %s"),*Pair.Key,Cell,*Bag));
					}
			}
			for (const auto& Pair : Limited) if (Pair.Value > 2) return Broken(Pair.Key + TEXT(" is more than allowed"));
			for (const auto& Pair : Rows(TEXT("containers")).Values)
			{
				const auto& B = *Pair.Value->AsObject();
				const auto* Parent = B.HasField(TEXT("parent")) ? Stack(Str(B,TEXT("parent"))) : nullptr;
				if (B.HasField(TEXT("parent")) && (!Parent || Str(*Parent,TEXT("inner")) != FString(*Pair.Key))) return Broken(FString(*Pair.Key) + TEXT(" lost its bag"));
				if (FMath::Abs(Num(B,TEXT("weight")) - Weights.FindRef(FString(*Pair.Key))) > 1.e-6 || Weights.FindRef(FString(*Pair.Key)) > Num(B,TEXT("max_weight"),1.e30) + 1.e-6) return Broken(FString(*Pair.Key) + TEXT(" weighs something else"));
			}
			for (const auto& Pair : Rows(TEXT("holds")).Values)
				for (const auto& V : Arr(*Pair.Value->AsObject(),TEXT("stacks")))
					if (const auto* S = Stack(V->AsString()); !S || Str(*S,TEXT("hold")) != FString(*Pair.Key)) return Broken(FString(*Pair.Key) + TEXT(" holds nothing"));
			for (const auto& Pair : Rows(TEXT("pins")).Values)
			{
				int32 Depth = 0;
				const auto& Pin = *Pair.Value->AsObject();
				const auto* S = Stack(Str(Pin,TEXT("stack")));
				const auto* Top = S ? Obj(Rows(TEXT("containers")),Root(Str(*S,TEXT("container")),Depth)) : nullptr;
				if (!Top || Str(*Top,TEXT("owner")) != Str(Pin,TEXT("owner"))) return Broken(FString(*Pair.Key) + TEXT(" points to nothing"));
			}
			return FString();
		}

		/** Play one plan. A refusal changes nothing, and the events tell exactly who gained and lost what. */
		FString Play(const FString& Plan)
		{
			++Step;
			Last = Plan.Left(260);
			FESGRequest R;
			R.Scope = TEXT("test_world");
			R.Issuer = TEXT("alice");
			R.Request = LexToString(Step);
			R.Now = Now;
			const FString Before = Json(*State);
			const FOwned Had = Owned();
			const auto Parsed = Parse(Plan);
			const auto Reply = Evaluate(R,*Parsed,State);
			if (!Reply.bAccepted) return Before.Equals(Json(*State),ESearchCase::CaseSensitive) ? FString() : Broken(TEXT("a refusal changed something"));
			++Accepted;
			++Done.FindOrAdd(Str(*Parsed,TEXT("do")));
			FOwned Said = Had;
			for (const auto& V : Reply.Events)
			{
				const auto& E = *V->AsObject();
				const FString Event = Str(E,TEXT("event"));
				if (Event == TEXT("item_gained") || Event == TEXT("item_lost"))
					Said.FindOrAdd(Str(E,TEXT("owner")) + TEXT("/") + Str(E,TEXT("item"))) += Event == TEXT("item_gained") ? Int(E,TEXT("count")) : -Int(E,TEXT("count"));
			}
			const FOwned Have = Owned();
			for (const auto& Pair : Said) if (Have.FindRef(Pair.Key) != Pair.Value) return Broken(FString::Printf(TEXT("the events say %lld of %s instead of %lld"),Pair.Value,*Pair.Key,Have.FindRef(Pair.Key)));
			for (const auto& Pair : Have) if (!Said.Contains(Pair.Key)) return Broken(Pair.Key + TEXT(" came without an event"));
			return Check();
		}

		FString Pick(const FJsonObject& From)
		{
			TArray<FString> Keys;
			ESG::JsonKeys(From.Values, Keys);
			Keys.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
			return Keys.Num() ? Keys[Random.RandHelper(Keys.Num())] : FString();
		}
		FString Any(std::initializer_list<const TCHAR*> Words) { return Words.begin()[Random.RandHelper(int32(Words.size()))]; }
		FString Line(const FString& Key)
		{
			const auto& S = *Stack(Key);
			FString Out = FString::Printf(TEXT(R"("stack":"%s","from":"%s","to":"%s")"),*Key,*Str(S,TEXT("container")),*Pick(Rows(TEXT("containers"))));
			if (S.HasField(TEXT("spawn"))) Out += FString::Printf(TEXT(R"(,"spawn":%lld)"),Int(S,TEXT("spawn")));
			if (Int(S,TEXT("count")) > 1 && Random.RandHelper(2)) Out += FString::Printf(TEXT(R"(,"count":%d)"),Random.RandRange(1,int32(Int(S,TEXT("count")))));
			if (!Random.RandHelper(4)) Out += FString::Printf(TEXT(R"(,"slot":%d)"),Random.RandHelper(9));
			else if (!Random.RandHelper(6)) Out += TEXT(R"(,"separate":true)");
			return Out;
		}

		FString Next()
		{
			const FString Key = Pick(Rows(TEXT("stacks"))), Bag = Pick(Rows(TEXT("containers")));
			const auto* S = Stack(Key);
			const FString Give = FString::Printf(TEXT(R"({"do":"item_give","item":"%s","to":"%s","or_to":["bag","%s"],"count":%d,"cost":%d,"quality":%d,"verified":true})"),
				*Any({TEXT("ore"),TEXT("ore"),TEXT("gem"),TEXT("pole"),TEXT("fruit"),TEXT("bread"),TEXT("milk"),TEXT("relic"),TEXT("heir"),TEXT("sack")}),*Bag,*Pick(Rows(TEXT("containers"))),Random.RandRange(1,6),Random.RandHelper(40),Random.RandHelper(2));
			if (!S) return Give;
			const int64 Count = Int(*S,TEXT("count"));
			const FString From = Str(*S,TEXT("container"));
			const int32 Choice = Random.RandHelper(100);
			if (Choice < 2)
			{
				// Another day in the town, or two.
				const auto& Town = *Obj(*Obj(*Obj(*State,TEXT("rules")),TEXT("calendars")),TEXT("town"));
				return FString::Printf(TEXT(R"({"do":"rule_calendar","clock":"town","revision":%lld,"to":%lld})"),Int(Town,TEXT("revision")),Int(Town,TEXT("cursor")) + Random.RandRange(1,2));
			}
			if (Choice < 18) return Give;
			if (Choice < 40) return TEXT(R"({"do":"item_move","verified":true,)") + Line(Key) + TEXT("}");
			if (Choice < 50)
			{
				const FString Other = Random.RandHelper(3) ? Pick(Rows(TEXT("stacks"))) : Key;
				return TEXT(R"({"do":"item_move","verified":true,"moves":[{)") + Line(Key) + TEXT("},{") + Line(Other) + TEXT(R"(}],"ordered":)") + (Random.RandHelper(2) ? TEXT("true}") : TEXT("false}"));
			}
			if (Choice < 54) return FString::Printf(TEXT(R"({"do":"item_tidy","container":"%s","sort":"%s","verified":true})"),*Bag,*Any({TEXT("stack"),TEXT("title"),TEXT("quality"),TEXT("value")}));
			if (Choice < 60) return FString::Printf(TEXT(R"({"do":"item_take","from":"%s","price":[{"any":["ore","fruit"],"count":%d},{"any":["ore","gem"]}],"verified":true})"),*Bag,Random.RandRange(1,4));
			if (Choice < 66) return FString::Printf(TEXT(R"({"do":"item_hold","hold":"h%d","stacks":[{"stack":"%s","count":%d%s}],"until":%lld,"verified":true})"),Random.RandHelper(5),*Key,Random.RandRange(1,int32(Count)),
				S->HasField(TEXT("spawn")) ? *FString::Printf(TEXT(R"(,"spawn":%lld)"),Int(*S,TEXT("spawn"))) : TEXT(""),Now + Random.RandRange(1,40));
			if (Choice < 72)
			{
				const FString Hold = Pick(Rows(TEXT("holds")));
				const int64 Number = Hold.IsEmpty() ? 1 : Int(*Obj(Rows(TEXT("holds")),Hold),TEXT("generation"));
				if (Random.RandHelper(3) == 0) return FString::Printf(TEXT(R"({"do":"item_release","hold":"%s","generation":%lld})"),*Hold,Number);
				return FString::Printf(TEXT(R"({"do":"item_hold_settle","hold":"%s","generation":%lld,"verified":true,%s})"),*Hold,Number,Random.RandHelper(2) ? TEXT("\"consume\":true") : *FString::Printf(TEXT("\"to\":\"%s\""),*Bag));
			}
			if (Choice < 78) return FString::Printf(TEXT(R"({"do":"item_job_start","job":"j%d","duration":%d,"from":"%s","price":[{"item":"ore","count":%d}],"units":%d,"output":{"item":"gem","count":%d,"to":"%s","cost":3},"auto":%s,"verified":true})"),
				Step,Random.RandHelper(9),*Bag,Random.RandRange(1,3),Random.RandRange(1,3),Random.RandRange(1,5),*Pick(Rows(TEXT("containers"))),Random.RandHelper(2) ? TEXT("true") : TEXT("false"));
			if (Choice < 83)
			{
				const FString Op = Any({TEXT("item_job_complete"),TEXT("item_job_collect"),TEXT("item_job_collect"),TEXT("item_job_cancel")});
				return FString::Printf(TEXT(R"({"do":"%s","job":"%s"%s})"),*Op,*Pick(Rows(TEXT("jobs"))),Op == TEXT("item_job_collect") ? *Any({TEXT(""),TEXT(R"(,"verified":true)"),TEXT(R"(,"verified":true,"partial":true)")}) : TEXT(""));
			}
			if (Choice < 87) return FString::Printf(TEXT(R"({"do":"item_attempt_start","attempt":"a%d","stack":"%s","deadline":%lld,"chance":0.5,"failure":"%s","fee":{"from":"bag","any":["ore","gem"]},"returns":{"failed":["fee"],"damaged":["fee"]}})"),
				Step,*Key,Now + 30,*Any({TEXT("none"),TEXT("damage"),TEXT("destroy")}));
			if (Choice < 90)
			{
				const FString Attempt = Pick(Rows(TEXT("attempts")));
				return FString::Printf(TEXT(R"({"do":"item_attempt_end","attempt":"%s",%s})"),*Attempt,*Any({TEXT("\"draw\":0.2"),TEXT("\"draw\":0.8"),TEXT("\"disconnect\":true"),TEXT("\"refund\":true")}));
			}
			if (Choice < 93) return FString::Printf(TEXT(R"({"do":"item_pin","owner":"%s","pin":"p%d","stack":"%s","verified":true})"),*Any({TEXT("alice"),TEXT("bob")}),Random.RandHelper(3),*Key);
			if (Choice < 95) return FString::Printf(TEXT(R"({"do":"item_change","stack":"%s","revision":%lld,"locked":%s,"verified":true})"),*Key,Int(*S,TEXT("revision")),Random.RandHelper(2) ? TEXT("true") : TEXT("false"));
			if (Choice < 97) return FString::Printf(TEXT(R"({"do":"item_container_remove","container":"%s","contents":"%s","to":"bag","verified":true})"),*Any({TEXT("in_a"),TEXT("in_b"),TEXT("in_c")}),*Any({TEXT("move"),TEXT("destroy")}));
			if (Choice < 98) return FString::Printf(TEXT(R"({"do":"item_container_add","container":"%s","parent":"%s","slots":4,"verified":true})"),*Any({TEXT("in_a"),TEXT("in_b"),TEXT("in_c")}),*Key);
			return FString::Printf(TEXT(R"({"do":"item_take","from":"%s","stack":"%s","verified":true})"),*From,*Key);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemRandomHistories, "UnrealExtendedSQLGameplay.Items.RandomHistories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemRandomHistories::RunTest(const FString&)
{
	using namespace ESG;
	// A run that compares all rows after every step is many times slower. After a change of the rules of this module
	// play more, for example -ESGHistories=100.
	int32 Histories = FParse::Param(FCommandLine::Get(),TEXT("ESGVerifyImages")) ? 4 : 12;
	FParse::Value(FCommandLine::Get(),TEXT("ESGHistories="),Histories);
	int32 Steps = 0, Accepted = 0;
	TMap<FString,int32> Done;
	for (int32 Seed=1; Seed<=Histories; ++Seed)
	{
		Tests::FItemHistory H(*this,Seed);
		FString Problem = H.Play(TEXT(R"({"do":[{"do":"rule_calendar","clock":"town","to":0},
			{"do":"item_define","item":"ore","max_stack":10,"weight":1.1},{"do":"item_define","item":"gem","max_stack":3,"weight":0.5},{"do":"item_define","item":"pole","width":3,"rotate":true,"weight":2},
			{"do":"item_define","item":"mush","max_stack":4,"weight":1},{"do":"item_define","item":"fruit","max_stack":5,"weight":1,"lasts":25,"turns_into":"mush"},{"do":"item_define","item":"bread","max_stack":6,"weight":1,"lasts":3,"clock":"town","turns_into":"mush"},{"do":"item_define","item":"milk","max_stack":6,"lasts":30,"freshness":"earliest"},
			{"do":"item_define","item":"relic","most_owned":2},{"do":"item_define","item":"heir","stays":"owner"},{"do":"item_define","item":"sack","weight":1},
			{"do":"item_container_add","container":"bag","owner":"alice","slots":16,"columns":4,"max_weight":70},{"do":"item_container_add","container":"list","owner":"alice","slots":6},
			{"do":"item_container_add","container":"shelf","owner":"alice","slots":5,"joins":false},{"do":"item_container_add","container":"small","owner":"alice","slots":4,"stack_limit":4},
			{"do":"item_container_add","container":"bobs","owner":"bob","slots":12,"columns":4},{"do":"item_container_add","container":"field","owner":"world","world":true,"slots":20},
			{"do":"item_give","item":"sack","to":"bag","stack":"sa"},{"do":"item_container_add","container":"in_a","parent":"sa","slots":6},{"do":"item_give","item":"sack","to":"in_a","stack":"sb"},{"do":"item_container_add","container":"in_b","parent":"sb","slots":4},
			{"do":"item_give","item":"ore","to":"bag","count":9,"cost":31},{"do":"item_give","item":"ore","to":"in_b","count":6,"cost":10}
		]})"));
		for (int32 I=0; I<300 && Problem.IsEmpty(); ++I)
		{
			H.Now += H.Random.RandHelper(3);
			// Now and then the host settles what is due.
			Problem = H.Play(I % 12 == 11 ? FString(TEXT(R"({"do":"item_wake","limit":16})")) : H.Next());
		}
		Steps += H.Step;
		Accepted += H.Accepted;
		for (const auto& Pair : H.Done) Done.FindOrAdd(Pair.Key) += Pair.Value;
		if (!Problem.IsEmpty())
		{
			AddError(FString::Printf(TEXT("History %d, %s"),Seed,*Problem));
			return false;
		}
	}
	FString Kinds;
	Done.KeySort([](const FString& L, const FString& R) { return L < R; });
	for (const auto& Pair : Done) Kinds += FString::Printf(TEXT("%s %d, "),*Pair.Key,Pair.Value);
	AddInfo(FString::Printf(TEXT("%d histories, %d steps, %d accepted: %s"),Histories,Steps,Accepted,*Kinds));
	return TestTrue(TEXT("Many steps were accepted"),Accepted * 3 > Steps);
}
#endif
