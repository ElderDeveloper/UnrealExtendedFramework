// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

namespace ESG::Tests::LootReplay
{
	using namespace ESG::World;

	static TSharedRef<FRow> Command(const FRow& Base,const FRow& Sample,const FString& ID)
	{
		auto A=Clone(Base);
		A->SetStringField(TEXT("roll"),ID);
		for (const auto* Field : {TEXT("seed"),TEXT("level"),TEXT("fortune"),TEXT("party")})
			A->SetNumberField(Field,Int(Sample,Field));
		A->SetNumberField(TEXT("amount_multiplier"),Num(Sample,TEXT("multiplier")));
		return A;
	}

	static bool Matches(const FRow& Sample,const FRow& Result,const TArray<FValue>& Events)
	{
		const auto& Trace=Arr(Sample,TEXT("trace"));
		const auto& Grants=Arr(Sample,TEXT("grants"));
		const auto& Options=Arr(Result,TEXT("options"));
		if (Str(Result,TEXT("status"))!=TEXT("paid") || Int(Result,TEXT("revision"))!=2 ||
			Int(Result,TEXT("stream"))!=Int(Sample,TEXT("stream")) ||
			Int(Result,TEXT("draws"))!=Trace.Num() || Options.Num()!=Grants.Num() || Events.Num()!=Options.Num()+1)
			return false;
		int32 Index=0;
		uint32 State=uint32(Int(Sample,TEXT("seed")));
		for (const auto& V : Arr(Result,TEXT("trace")))
		{
			const auto* Item=AsRow(V);
			if (!Item) return false;
			if (!Item->HasField(TEXT("ordinal"))) continue;
			State=196314165u*State+907633515u;
			if (!Trace.IsValidIndex(Index) || Trace[Index]->Type!=EJson::String ||
				Str(*Item,TEXT("kind"))!=Trace[Index]->AsString() || Int(*Item,TEXT("ordinal"))!=Index+1 ||
				FMath::Abs(Num(*Item,TEXT("draw"))-double(State>>9)/8388608.)>1.e-12) return false;
			++Index;
		}
		if (Index!=Trace.Num()) return false;
		for (int32 I=0; I<Options.Num(); ++I)
		{
			const auto* Want=AsRow(Grants[I]);
			const auto* Got=AsRow(Options[I]);
			const auto* Event=AsRow(Events[I]);
			if (!Got || !Want || !Event || Str(*Event,TEXT("event"))!=TEXT("awarded") ||
				Str(*Event,TEXT("item"))!=Str(*Want,TEXT("item")) || Int(*Event,TEXT("count"))!=Int(*Want,TEXT("count")) ||
				Str(*Want,TEXT("entry"))!=Str(*Got,TEXT("entry")) || Int(*Got,TEXT("quality"))!=Int(*Want,TEXT("quality")) ||
				Int(*Got,TEXT("count"))!=Int(*Want,TEXT("count")) || Int(*Got,TEXT("value"))!=Int(*Want,TEXT("value")) ||
				Str(*Got,TEXT("option"))!=TEXT("option_")+LexToString(I+1)) return false;
		}
		const auto* Paid=AsRow(Events.Last());
		return Paid && Paid->HasField(TEXT("outcomes")) && Result.HasField(TEXT("options")) &&
			Str(*Paid,TEXT("event"))==TEXT("loot_paid") &&
			Str(*Paid,TEXT("owner"))==TEXT("alice") && Str(*Paid,TEXT("roll"))==Str(Result,TEXT("roll")) &&
			FJsonValue::CompareEqual(*Paid->TryGetField(TEXT("outcomes")),*Result.TryGetField(TEXT("options")));
	}

	static bool Compare(const FRow& Plan,const FRow& Sample,FString& Detail)
	{
		FESGContext C;
		C.Scope=TEXT("test_world");
		C.Issuer=TEXT("alice");
		C.Request=TEXT("observe");
		const auto* Final=Obj(Sample,TEXT("pity"));
		if (!Final || !Sample.HasTypedField<EJson::Array>(TEXT("trace")) ||
			!Sample.HasTypedField<EJson::Array>(TEXT("grants"))) return false;
		auto& Counters=Ensure(C.State(TEXT("loot")),TEXT("counters"));
		for (const auto& Pair : Final->Values)
			Ensure(Counters,TEXT("party/")+Pair.Key).SetNumberField(TEXT("misses"),Int(Sample,TEXT("prior")));
		if (!C.Run(TEXT("loot_roll"),*Command(Plan,Sample,TEXT("probe")))) { Detail=C.Error; return false; }
		if (!Matches(Sample,*C.Output,C.Events))
		{
			Detail=FString::Printf(TEXT("stream %lld/%lld, draws %lld/%d, options %d/%d"),
				Int(*C.Output,TEXT("stream")),Int(Sample,TEXT("stream")),Int(*C.Output,TEXT("draws")),
				Arr(Sample,TEXT("trace")).Num(),Arr(*C.Output,TEXT("options")).Num(),Arr(Sample,TEXT("grants")).Num());
			return false;
		}
		for (const auto& Pair : Final->Values)
			if (Int(Ensure(Counters,TEXT("party/")+Pair.Key),TEXT("misses"))!=Int(*Final,Pair.Key)) return false;
		TMap<FString,int32> Issued;
		for (const auto& V : Arr(Sample,TEXT("grants"))) ++Issued.FindOrAdd(Str(*AsRow(V),TEXT("item")));
		for (const auto& Pair : Counters.Values)
		{
			if (!Pair.Key.StartsWith(TEXT("recipient/"))) continue;
			const auto& Entry=*AsRow(Pair.Value);
			if (Int(Entry,TEXT("reserved")) || Int(Entry,TEXT("issued"))!=Issued.FindRef(Pair.Key.Mid(10))) return false;
		}
		const auto Result=C.Output;
		if (!C.Run(TEXT("loot_receipt"),*Parse(TEXT(R"({"roll":"probe"})"))) || !Bool(*C.Output,TEXT("value")) ||
			!C.Output->HasField(TEXT("outcomes"))) return false;
		return FJsonValue::CompareEqual(*C.Output->TryGetField(TEXT("outcomes")),*Result->TryGetField(TEXT("options")));
	}

	// Use independent real SQL worlds for the exact tier and no-tier pair.
	static bool Durable(FSQLFixture& DB,const FRow& Group,int32 Position,const FString& Scope)
	{
		const auto& Samples=Arr(Group,TEXT("cases"));
		if (!Samples.IsValidIndex(Position) || !AsRow(Samples[Position]) || !Obj(Group,TEXT("plan"))) return false;
		const auto& Sample=*AsRow(Samples[Position]);
		FESGRequest R;
		R.Scope=Scope;
		R.Request=TEXT("pay");
		R.Issuer=TEXT("alice");
		R.Input=Json(*Command(*Obj(Group,TEXT("plan")),Sample,TEXT("probe")));
		auto First=DB.Run(R);
		if (!First.bAccepted || !Matches(Sample,*Parse(First.Output),First.Events) || !DB.Reopen()) return false;
		auto Again=DB.Run(R);
		if (!Again.bReplay || !Again.bAccepted || First.Output!=Again.Output || !Again.Events.IsEmpty()) return false;
		R.Request=TEXT("read");
		R.Input=TEXT(R"({"do":"loot_receipt","roll":"probe"})");
		auto Receipt=Parse(DB.Run(R).Output);
		return Bool(*Receipt,TEXT("value")) && Receipt->HasField(TEXT("outcomes")) &&
			FJsonValue::CompareEqual(*Receipt->TryGetField(TEXT("outcomes")),*Parse(First.Output)->TryGetField(TEXT("options")));
	}

	static bool Destinations(FSQLFixture& DB,const FRow& Chest,const FRow& Marker,const FRow& Helper)
	{
		const auto* Base=Obj(Chest,TEXT("plan"));
		if (!Base || !Obj(Helper,TEXT("plan")) || Arr(Helper,TEXT("cases")).IsEmpty()) return false;
		auto Neutral=Command(*Base,Marker,TEXT("classic"));
		FESGRequest Preview;
		Preview.Scope=TEXT("test_world");
		Preview.Issuer=TEXT("alice");
		Preview.Request=TEXT("preview");
		Preview.Input=Json(*Neutral);
		Preview.bPreview=true;
		const auto Draw=Parse(DB.Run(Preview).Output);
		const auto& Prizes=Arr(*Draw,TEXT("options"));
		if (Prizes.Num()!=1 || Int(*AsRow(Prizes[0]),TEXT("quality"))!=5) return false;
		const int64 Quantity=Int(*AsRow(Prizes[0]),TEXT("quality"));
		const auto First=Parse(TEXT(R"({"do":[{},{"do":"rule_change","key":"copies","max":5}]})"));
		Arr(*First,TEXT("do"))[0]->AsObject()->Values=Neutral->Values;
		Arr(*First,TEXT("do"))[1]->AsObject()->SetNumberField(TEXT("amount"),Quantity);
		DB.Send(TEXT("occupied"),TEXT(R"({"do":"rule_fact","key":"copies","value":1})"));
		if (!DB.Send(TEXT("full"),*Json(*First),0,TEXT("limit")).Events.IsEmpty() || !DB.Reopen()) return false;
		DB.Send(TEXT("no_marker"),TEXT(R"({"do":"loot_view","roll":"classic"})"),0,TEXT("denied"));
		if (Int(*Parse(DB.Send(TEXT("retained"),TEXT(R"({"do":"rule_read","key":"copies"})")).Output),TEXT("value"))!=1) return false;
		DB.Send(TEXT("room"),TEXT(R"({"do":"rule_fact","key":"copies","value":0})"));
		DB.Send(TEXT("classic"),*Json(*First));
		if (Int(*Parse(DB.Send(TEXT("credited"),TEXT(R"({"do":"rule_read","key":"copies"})")).Output),TEXT("value"))!=Quantity) return false;

		const auto Distinct=Parse(TEXT(R"({"do":[{},{"do":"loot_roll","roll":"distinct","seed":987}]})"));
		Arr(*Distinct,TEXT("do"))[0]->AsObject()->Values=Command(*Base,Marker,TEXT("different"))->Values;
		auto& Follow=*Arr(*Distinct,TEXT("do"))[1]->AsObject();
		Follow.SetNumberField(TEXT("picks"),Quantity);
		TArray<FValue> Entries;
		for (int32 I=0;I<6;++I)
		{
			auto Entry=Parse(TEXT(R"({"weight":1,"actions":[{"do":"rule_emit","event":"granted"}]})"));
			Entry->SetStringField(TEXT("id"),TEXT("eligible_")+LexToString(I));
			Entries.Add(MakeShared<FJsonValueObject>(Entry));
		}
		Follow.SetArrayField(TEXT("entries"),Entries);
		auto Result=DB.Send(TEXT("distinct"),*Json(*Distinct));
		if (!Result.bAccepted) return false;
		auto Delivered=Parse(DB.Send(TEXT("confirmed"),TEXT(R"({"do":"loot_receipt","roll":"distinct"})")).Output);
		TSet<FString> Keys;
		for (const auto& V : Arr(*Delivered,TEXT("outcomes"))) Keys.Add(Str(*AsRow(V),TEXT("entry")));
		if (Keys.Num()!=Quantity || !DB.Reopen() || !DB.Send(TEXT("distinct"),*Json(*Distinct)).bReplay) return false;

		const auto& Sample=*AsRow(Arr(Helper,TEXT("cases"))[0]);
		auto Ordinary=Command(*Obj(Helper,TEXT("plan")),Sample,TEXT("ordinary"));
		auto Death=Parse(TEXT(R"({"do":[{},{"do":"rule_change","key":"token","amount":1,"max":0}]})"));
		Arr(*Death,TEXT("do"))[0]->AsObject()->Values=Ordinary->Values;
		if (!DB.Send(TEXT("blocked"),*Json(*Death),0,TEXT("limit")).Events.IsEmpty() || !DB.Reopen()) return false;
		DB.Send(TEXT("no_death"),TEXT(R"({"do":"loot_view","roll":"ordinary"})"),0,TEXT("denied"));
		Arr(*Death,TEXT("do"))[1]->AsObject()->SetNumberField(TEXT("max"),1);
		DB.Send(TEXT("death"),*Json(*Death));
		const auto Settled=Parse(DB.Send(TEXT("stream"),TEXT(R"({"do":"loot_roll","roll":"ordinary"})")).Output);
		if (Int(*Settled,TEXT("stream"))!=Int(Sample,TEXT("stream")) || Int(*Settled,TEXT("draws"))!=2 ||
			Int(*Parse(DB.Send(TEXT("token"),TEXT(R"({"do":"rule_read","key":"token"})")).Output),TEXT("value"))!=1) return false;
		return true;
	}


	static bool Party(FSQLFixture& DB,const FRow& Helper,const FRow& Chest,const FRow& Marker)
	{
		const auto* Pity=Obj(Marker,TEXT("pity"));
		if (!Pity || Pity->Values.Num()!=1 || !Obj(Helper,TEXT("plan")) || !Obj(Chest,TEXT("plan"))) return false;
		const auto Key=SortedKeys(*Pity)[0];
		const auto& Cases=Arr(Helper,TEXT("cases"));
		if (!Cases.IsValidIndex(4) || !AsRow(Cases[4])) return false;
		const auto& Miss=*AsRow(Cases[4]);
		auto Counter=[&](const TCHAR* Request)
		{
			const FString Body=FString::Printf(TEXT(R"({"do":"loot_times","scope":"party","group":"%s"})"),*Key);
			return Parse(DB.Send(Request,*Body).Output);
		};
		const auto First=DB.Send(TEXT("miss"),*Json(*Command(*Obj(Helper,TEXT("plan")),Miss,TEXT("start"))));
		if (!Matches(Miss,*Parse(First.Output),First.Events) || Int(*Counter(TEXT("before")),TEXT("misses"))!=1) return false;
		auto Other=Command(*Obj(Helper,TEXT("plan")),Miss,TEXT("other"));
		for (const auto& V : Arr(*Other,TEXT("entries"))) V->AsObject()->SetStringField(TEXT("pity_scope"),TEXT("town"));
		DB.Send(TEXT("outside"),*Json(*Other));
		if (Int(*Counter(TEXT("protected")),TEXT("misses"))!=1) return false;
		const auto Award=DB.Send(TEXT("friend"),*Json(*Command(*Obj(Chest,TEXT("plan")),Marker,TEXT("friend"))),0,TEXT(""),TEXT("bob"));
		const auto Output=Parse(Award.Output);
		const auto& Options=Arr(*Output,TEXT("options"));
		if (Options.Num()!=1 || Int(*AsRow(Options[0]),TEXT("quality"))!=5 ||
			Int(*Output,TEXT("stream"))!=Int(Marker,TEXT("stream")) || Int(*Counter(TEXT("clear")),TEXT("misses"))) return false;
		DB.Send(TEXT("next"),*Json(*Command(*Obj(Helper,TEXT("plan")),Miss,TEXT("next"))));
		const auto Before=Counter(TEXT("prior"));
		if (Int(*Before,TEXT("misses"))!=1 || !DB.Reopen()) return false;
		// The project adapter explicitly resets transient policy on restore.
		auto Reset=MakeShared<FJsonObject>();
		for (const auto* Field : {TEXT("generation"),TEXT("revision")}) Reset->SetNumberField(Field,Int(*Before,Field));
		Reset->SetStringField(TEXT("do"),TEXT("loot_reset"));
		Reset->SetStringField(TEXT("group"),Key);
		Reset->SetStringField(TEXT("scope"),TEXT("party"));
		DB.Send(TEXT("restore"),*Json(*Reset));
		const auto After=Counter(TEXT("new"));
		return !Int(*After,TEXT("misses")) && Int(*After,TEXT("generation"))==Int(*Before,TEXT("generation"))+1;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGLootPrivateReplayTest,"UnrealExtendedSQLGameplay.Loot.PrivateReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGLootPrivateReplayTest::RunTest(const FString&)
{
	using namespace ESG;
	using namespace ESG::Tests::LootReplay;
	FString Path,Body;
	if (!FParse::Value(FCommandLine::Get(),TEXT("ESGLootFixture="),Path))
	{
		AddInfo(TEXT("Skipped private loot replay. Supply -ESGLootFixture=<file>."));
		return true;
	}
	TSharedPtr<FJsonObject> Fixture;
	if (!TestTrue(TEXT("Private loot replay"),FFileHelper::LoadFileToString(Body,*Path) && Decode(Body,Fixture) &&
		Int(*Fixture,TEXT("version"))==1 && Obj(*Fixture,TEXT("old")) && Obj(*Fixture,TEXT("special")) &&
		Obj(*Fixture,TEXT("counts")))) return false;
	const auto& Historical=*Obj(*Fixture,TEXT("old"));
	for (auto Key : {TEXT("empty_counts"),TEXT("fractional_luck"),TEXT("uncapped_overflow"),TEXT("nested_overspend"),
			TEXT("stale_note"),TEXT("expired_payment"),TEXT("key_reused")})
		if (!TestTrue(Key,Bool(Historical,Key))) return false;
	TestEqual(TEXT("Historical gate and chance draws"),Int(Historical,TEXT("fixed_gate_calls")),int64(2));
	const auto& Groups=Arr(*Fixture,TEXT("tests"));
	const auto& Counts=*Obj(*Fixture,TEXT("counts"));
	const int32 N=int32(Int(Counts,TEXT("tables")));
	if (!TestTrue(TEXT("Full and filtered snapshots"),N>0 && N<=4096 && Groups.Num()==N*2)) return false;
	int32 Total=0,Entries[2]={0,0};
	for (int32 I=0; I<Groups.Num(); ++I)
	{
		const auto* G=World::AsRow(Groups[I]);
		if (!G || !Obj(*G,TEXT("plan")) || Bool(*G,TEXT("demo"))!=(I>=N) || Int(*G,TEXT("table"))!=I%N) return false;
		const auto& Plan=*Obj(*G,TEXT("plan"));
		for (const auto& E : Arr(Plan,TEXT("entries")))
			if (World::AsRow(E) && Str(*World::AsRow(E),TEXT("id"))!=TEXT("filtered")) ++Entries[I>=N ? 1 : 0];
		const auto& Cases=Arr(*G,TEXT("cases"));
		if (!TestEqual(TEXT("All five tiers and ten inputs"),Cases.Num(),50)) return false;
		for (int32 J=0; J<Cases.Num(); ++J)
		{
			const auto* Sample=World::AsRow(Cases[J]);
			FString Detail;
			if (!Sample || Int(*Sample,TEXT("level"))!=J/10 || !Compare(Plan,*Sample,Detail))
			{
				AddError(FString::Printf(TEXT("Private loot mismatch at table %d case %d. %s"),I,J,*Detail));
				return false;
			}
			++Total;
		}
	}
	TestEqual(TEXT("All entries"),int64(Entries[0]),Int(Counts,TEXT("entries")));
	TestEqual(TEXT("Demo entries"),int64(Entries[1]),Int(Counts,TEXT("demo_entries")));
	TestEqual(TEXT("All rolls"),int64(Total),Int(Counts,TEXT("trials")));
	const auto& Special=*Obj(*Fixture,TEXT("special"));
	const int32 Helper=int32(Int(Special,TEXT("helper"),-1)),Chest=int32(Int(Special,TEXT("chest"),-1)),Forge=int32(Int(Special,TEXT("forge"),-1));
	if (!Groups.IsValidIndex(Helper) || !Groups.IsValidIndex(Chest) || !Groups.IsValidIndex(Forge) || !Obj(Special,TEXT("marker"))) return false;
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	TestTrue(TEXT("Tier three SQL receipt"),Durable(DB,*World::AsRow(Groups[Forge]),33,TEXT("override_tier")));
	TestTrue(TEXT("Tier four SQL receipt"),Durable(DB,*World::AsRow(Groups[Forge]),43,TEXT("base_tier")));
	TestTrue(TEXT("Party clear, isolation and explicit run reset"),Party(DB,*World::AsRow(Groups[Helper]),
		*World::AsRow(Groups[Chest]),*Obj(Special,TEXT("marker"))));
	Tests::FSQLFixture Awards(*this);
	if (!Awards.Open()) return false;
	TestTrue(TEXT("Marker capacity, five distinct results, and a separate death token"),
		Destinations(Awards,*World::AsRow(Groups[Chest]),*Obj(Special,TEXT("marker")),*World::AsRow(Groups[Helper])));
	AddInfo(FString::Printf(TEXT("Private loot %s. %d tables, %d full and %d demo entries, %d independent replay cases. Eight archived contrasts."),
		*Str(*Fixture,TEXT("digest")),N,Entries[0],Entries[1],Total));
	return true;
}
#endif
