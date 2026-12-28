// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Math/RandomStream.h"

// An independent single-cell inventory model. The two stacks have one known
// per-unit cost, so expected value never depends on the allocator's lot code.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemModelHistories,"UnrealExtendedSQLGameplay.Items.ModelHistories",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FESGItemModelHistories::RunTest(const FString&)
{
	using namespace ESG;
	struct FCell
	{
		FString ID;
		int32 Units=0, Revision=0;
		bool Held=false, Locked=false;
	};
	const FString Bags[]={TEXT("left"),TEXT("right")};
	const auto SeedPlan=Parse(TEXT(R"({"do":[
		{"do":"item_define","item":"ore","max_stack":10,"weight":2},
		{"do":"item_container_add","container":"left","owner":"alice","slots":1},
		{"do":"item_container_add","container":"right","owner":"alice","slots":1}
	]})"));
	int32 Accepted=0, Denied=0, Reloads=0, Catalogs=0;
	for (int32 Seed=0; Seed<160; ++Seed)
	{
		FRandomStream Random(Seed);
		FESGRequest R;
		R.Scope=TEXT("test_world");
		R.Issuer=TEXT("alice");
		R.Request=TEXT("seed");
		auto State=MakeShared<FJsonObject>();
		if (!Evaluate(R,*SeedPlan,State).bAccepted) return false;
		FCell Cells[2];
		int32 Generation[]={0,0};
		int32 Cap=10, Catalog=0;
		for (int32 Turn=0; Turn<200; ++Turn)
		{
			R.Now=Turn;
			R.Request=TEXT("op_")+LexToString(Turn);
			const int32 I=Random.RandRange(0,1), J=1-I;
			auto& A=Cells[I];
			auto& B=Cells[J];
			const int32 Qty=Random.RandRange(1,5);
			const int32 Choice=Random.RandRange(0,15);
			FJsonObject Command;
			FString Expected, Event;
			auto Action=[&](const TCHAR* Op,const TCHAR* Name)
			{
				Command.SetStringField(TEXT("do"),Op);
				Event=Name;
			};
			if (Choice==0)
			{
				Action(TEXT("item_migrate"),TEXT("item_migrated"));
				Command.SetNumberField(TEXT("revision"),Catalog++);
				Cap=Random.RandRange(3,12);
				auto Patch=MakeShared<FJsonObject>();
				Patch->SetStringField(TEXT("item"),TEXT("ore"));
				Patch->SetNumberField(TEXT("max_stack"),Cap);
				Command.SetArrayField(TEXT("updates"),TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueObject>(Patch)});
				for (auto& Cell : Cells) if (Cell.Units) ++Cell.Revision;
				++Catalogs;
			}
			else if (!A.Units || Choice<=3)
			{
				Action(TEXT("item_give"),TEXT("item_given"));
				Command.SetStringField(TEXT("to"),Bags[I]);
				Command.SetStringField(TEXT("item"),TEXT("ore"));
				Command.SetNumberField(TEXT("count"),Qty);
				Command.SetNumberField(TEXT("cost"),Qty*3);
				Command.SetNumberField(TEXT("slot"),0);
				if (A.Held || A.Locked || A.Units+Qty>Cap) Expected=TEXT("no_room");
				else
				{
					if (!A.Units)
					{
						A.ID=TEXT("lot_")+LexToString(Turn);
						Command.SetStringField(TEXT("stack"),A.ID);
					}
					A.Units+=Qty;
					++A.Revision;
				}
			}
			else if (Choice<=6)
			{
				Action(TEXT("item_take"),TEXT("item_taken"));
				Command.SetStringField(TEXT("from"),Bags[I]);
				Command.SetStringField(TEXT("stack"),A.ID);
				Command.SetNumberField(TEXT("count"),Qty);
				// A lock is a preference. Without another copy the locked one pays.
				if (Qty>A.Units || A.Held) Expected=TEXT("missing");
				else if (Qty==A.Units) A=FCell{};
				else { A.Units-=Qty; ++A.Revision; }
			}
			else if (Choice<=9)
			{
				Action(TEXT("item_move"),TEXT("item_moved"));
				Command.SetStringField(TEXT("from"),Bags[I]);
				Command.SetStringField(TEXT("to"),Bags[J]);
				Command.SetStringField(TEXT("stack"),A.ID);
				Command.SetNumberField(TEXT("slot"),0);
				Command.SetNumberField(TEXT("revision"),Choice==9 ? A.Revision-1 : A.Revision);
				if (Choice==9) Expected=TEXT("moved_on");
				else if (A.Held) Expected=TEXT("not_free");
				else if (B.Units && (B.Units+A.Units>Cap || A.Locked || B.Held || B.Locked)) Expected=TEXT("no_room");
				else
				{
					if (!B.Units) B=A;
					else B.Units+=A.Units;
					++B.Revision;
					A=FCell{};
				}
			}
			else if (Choice<=12)
			{
				Action(TEXT("item_change"),TEXT("item_changed"));
				Command.SetStringField(TEXT("stack"),A.ID);
				Command.SetBoolField(TEXT("locked"),!A.Locked);
				Command.SetNumberField(TEXT("revision"),A.Revision);
				if (A.Held) Expected=TEXT("changed_already");
				else { A.Locked=!A.Locked; ++A.Revision; }
			}
			else
			{
				Command.SetStringField(TEXT("hold"),Bags[I]);
				if (A.Held)
				{
					Action(TEXT("item_release"),TEXT("item_released"));
					Command.SetNumberField(TEXT("generation"),Generation[I]);
					A.Held=false;
					++A.Revision;
				}
				else
				{
					Action(TEXT("item_hold"),TEXT("item_reserved"));
					Command.SetArrayField(TEXT("stacks"),TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueString>(A.ID)});
					A.Held=true;
					++A.Revision;
					++Generation[I];
				}
			}
			const auto Reply=Evaluate(R,Command,State);
			bool Valid=Reply.bAccepted==Expected.IsEmpty() && Reply.Reason==Expected;
			if (Expected.IsEmpty())
			{
				// The operation comes first. Only a real gain or loss of the owner follows.
				const bool bOwned=Event==TEXT("item_given") || Event==TEXT("item_taken");
				Valid=Valid && Reply.Events.Num()==1+int32(bOwned) && Str(*Reply.Events[0]->AsObject(),TEXT("event"))==Event;
				if (Valid && bOwned) Valid=Str(*Reply.Events[1]->AsObject(),TEXT("event"))==(Event==TEXT("item_given") ? TEXT("item_gained") : TEXT("item_lost")) &&
					Int(*Reply.Events[1]->AsObject(),TEXT("count"))==Qty && Str(*Reply.Events[1]->AsObject(),TEXT("owner"))==TEXT("alice");
				++Accepted;
			}
			else { Valid=Valid && Reply.Events.IsEmpty(); ++Denied; }
			// Isolate model cost from event retention. SQL tests exercise the ledger.
			State->RemoveField(TEXT("rules"));
			if (Turn%25==24) { State=Parse(Json(*State)); ++Reloads; }
			const auto* Items=Obj(*State,TEXT("items"));
			const auto* Stacks=Items ? Obj(*Items,TEXT("stacks")) : nullptr;
			const auto* Roots=Items ? Obj(*Items,TEXT("containers")) : nullptr;
			// A family without rows does not exist.
			Valid=Valid && Roots && (Stacks ? Stacks->Values.Num() : 0)==int32(Cells[0].Units>0)+int32(Cells[1].Units>0);
			for (int32 Side=0; Valid && Side<2; ++Side)
			{
				const auto& Cell=Cells[Side];
				const auto* Root=Obj(*Roots,Bags[Side]);
				Valid=Root && Num(*Root,TEXT("weight"))==Cell.Units*2;
				if (!Cell.Units) continue;
				const auto* Lot=Obj(*Stacks,Cell.ID);
				Valid=Valid && Lot && Str(*Lot,TEXT("container"))==Bags[Side] && Int(*Lot,TEXT("count"))==Cell.Units &&
					Int(*Lot,TEXT("revision"))==Cell.Revision && Int(*Lot,TEXT("cost"))==Cell.Units*3 &&
					Int(*Lot,TEXT("slot"),-1)==0 && Bool(*Lot,TEXT("locked"))==Cell.Locked && Lot->HasField(TEXT("hold"))==Cell.Held;
			}
			if (!Valid)
			{
				AddError(FString::Printf(TEXT("History %d step %d. %s expected %s received %s. State %s"),
					Seed,Turn,*Json(Command),*Expected,*Reply.Reason,*Json(*State)));
				return false;
			}
		}
	}
	AddInfo(FString::Printf(TEXT("160 native item histories, %d accepted, %d refused, %d catalog revisions, %d JSON reloads"),
		Accepted,Denied,Catalogs,Reloads));
	return Accepted>0 && Denied>0 && Reloads==1280 && Accepted+Denied==32000;
}
#endif
