// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"
#include "ESGItemChestView.h"

#if WITH_DEV_AUTOMATION_TESTS


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsLatePageSQL, TEXT("UnrealExtendedSQLGameplay.Items.LatePageSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsLatePageSQL::RunTest(const FString& Parameters)
{
	using namespace ESG;
	Tests::FSQLFixture T(*this);
	if (!T.Open()) return false;
	FESGRequest R;
	R.Scope = TEXT("test_world");
	auto Out = MakeShared<FJsonObject>();
	FESGResult Result;
	auto Step = [&](const TCHAR* Key, const TCHAR* Input, int64 Now = 0, const TCHAR* Failure = TEXT(""), const TCHAR* Issuer = TEXT("alice"))
	{
		R.Issuer = Issuer;
		R.Request = Key;
		R.Input = Input;
		R.Now = Now;
		Result = T.Run(R);
		Out = Parse(Result.Output);
		TestTrue(R.Request + TEXT(" ") + Result.Reason, Result.bAccepted == !*Failure && Result.Reason == Failure);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"gem\"},{\"do\":\"item_container_add\",\"container\":\"chest\",\"owner\":\"party\",\"shared\":true,\"slots\":4},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":4},{\"do\":\"item_open\",\"container\":\"chest\",\"verified\":true,\"ttl\":100},{\"do\":\"item_give\",\"item\":\"gem\",\"stack\":\"one\",\"to\":\"chest\",\"access\":{\"chest\":1},\"verified\":true},{\"do\":\"item_give\",\"item\":\"gem\",\"stack\":\"two\",\"to\":\"chest\",\"access\":{\"chest\":1},\"verified\":true}]}"));
	bool Reach=true;
	Items::FChestView Chest;
	auto Bind=[&](int64 Generation)
	{
		return Chest.Bind(TEXT("test_world"),TEXT("alice"),TEXT("chest"),TEXT("chest"),Generation,100,[&](){return Reach;});
	};
	FESGRequest Page;
	if (!Bind(1)) return false;
	const auto First=Chest.Next(1,1,Page);
	if (!TestTrue(TEXT("Verified first page"),First.IsValid() && Chest.Receive(First,1,T.Run(Page)) && Chest.Find(1,TEXT("one")) && !Chest.IsComplete())) return false;
	const auto Second=Chest.Next(1,1,Page);
	const auto Delayed=T.Run(Page);
	if (!TestTrue(TEXT("Second page waiting on delivery"),Second.IsValid() && Delayed.bAccepted && !Delayed.Output.IsEmpty())) return false;
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_plan_move\",\"gesture\":\"quick\",\"from\":\"chest\",\"stack\":\"one\",\"revision\":1,\"to\":\"bag\",\"verified\":true,\"access\":{\"chest\":1}}"), 1);
	if (!Obj(*Out,TEXT("plan"))) return false;
	auto Move=Clone(*Obj(*Out,TEXT("plan")));
	Step(TEXT("too_far"),*Json(*Move),2,TEXT("access_expired"));
	Move->SetBoolField(TEXT("verified"),true);
	Step(TEXT("transfer"),*Json(*Move),3);
	const auto Committed=R;
	const auto Latest=Int(*Out,TEXT("view_revision"));
	if (!TestTrue(TEXT("Move published a later revision"),Latest>Chest.GetRevision())) return false;
	Chest.Invalidate(Latest);
	TestTrue(TEXT("Late page cannot recreate removed rows"),!Chest.Receive(Second,3,Delayed) && Chest.Num()==0 && !Page.Disclose());
	const auto Renewal=Chest.Next(3,1,Page);
	if (!TestTrue(TEXT("Refreshed current contents"),Renewal.IsValid() && Chest.Receive(Renewal,3,T.Run(Page)) && Chest.IsComplete() && Chest.Find(3,TEXT("two")) && !Chest.Find(3,TEXT("one")))) return false;
	// Somebody else moves something elsewhere. The chest stays at its own revision, and its view must still load.
	T.Send(TEXT("others"),TEXT(R"({"do":[{"do":"item_container_add","container":"left","owner":"bob"},{"do":"item_container_add","container":"right","owner":"bob"},{"do":"item_give","item":"gem","to":"left","stack":"mine"}]})"),3,TEXT(""),TEXT("bob"));
	Step(TEXT("elsewhere"),TEXT("{\"do\":\"item_move\",\"stack\":\"mine\",\"from\":\"left\",\"to\":\"right\"}"),3,TEXT(""),TEXT("bob"));
	Chest.Invalidate(Int(*Out,TEXT("view_revision")));
	const auto Again=Chest.Next(3,1,Page);
	if (!TestTrue(TEXT("A change elsewhere never starves the view"),Again.IsValid() && Chest.Receive(Again,3,T.Run(Page)) && Chest.IsComplete() && Chest.Find(3,TEXT("two")))) return false;
	if (!T.Reopen()) return false;
	const auto Lost=T.Run(Committed);
	TestTrue(TEXT("Original transfer recovered"),Lost.bAccepted && Lost.bReplay && Lost.Events.IsEmpty());
	if (!Bind(1)) return false;
	const auto BeforeRevoke=Chest.Next(4,1,Page);
	const auto Late=T.Run(Page);
	if (!TestTrue(TEXT("Another copy is in flight"),BeforeRevoke.IsValid() && Late.bAccepted)) return false;
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_revoke\",\"container\":\"chest\",\"viewer\":\"alice\",\"generation\":1}"), 5);
	Chest.Close();
	TestTrue(TEXT("Revocation fences both replies and pending disclosure"),!Page.Disclose() && !Chest.Receive(BeforeRevoke,5,Late) && Chest.Num()==0);
	auto Redacted=Committed;
	Redacted.Disclose=[](){return false;};
	const auto AfterRevoke=T.Run(Redacted);
	TestTrue(TEXT("Receipt stays private"),AfterRevoke.bReplay && AfterRevoke.Reason==TEXT("private") && AfterRevoke.Output.IsEmpty());
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_open\",\"container\":\"chest\",\"verified\":true,\"ttl\":94}"), 6);
	if (!Bind(2)) return false;
	const auto Different=Chest.Next(6,1,Page);
	if (!TestTrue(TEXT("Old ticket rejected"),!Chest.Receive(BeforeRevoke,6,Late))) return false;
	Reach=false;
	const auto Blocked=T.Run(Page);
	TestTrue(TEXT("Host reach denied at resolution and delivery"),Blocked.Reason==TEXT("private") && Blocked.Output.IsEmpty() && !Chest.Receive(Different,6,Blocked));
	Reach=true;
	if (!Bind(2)) return false;
	const auto Rejoin=Chest.Next(7,1,Page);
	TestTrue(TEXT("Rejoin"),Rejoin.IsValid() && Chest.Receive(Rejoin,7,T.Run(Page)) && Chest.Find(7,TEXT("two")));
	TestTrue(TEXT("Exclusive lease end"),!Chest.Find(100,TEXT("two")) && Chest.Num()==0);
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_count\",\"from\":\"bag\",\"item\":\"gem\"}"), 100);
	TestEqual(TEXT("One durable delivery"),Int(*Out,TEXT("count")),int64(1));
	return true;
}
#endif
