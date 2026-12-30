// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"
#include "ESGItemAttachments.h"
#include "ESQLAttachmentComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsAttachmentTransferSQL, TEXT("UnrealExtendedSQLGameplay.Items.AttachmentTransferSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsAttachmentTransferSQL::RunTest(const FString& Parameters)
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
	const TArray<uint8> Image{2,4,6,0,9};
	auto Link = [&](const TCHAR* Stack,const TCHAR* Operation)
	{
		auto A = MakeShared<FJsonObject>();
		A->SetStringField(TEXT("do"),Operation);
		A->SetStringField(TEXT("stack"),Stack);
		A->SetStringField(TEXT("slot"),TEXT("painting"));
		return A;
	};
	auto Put = [&](const TCHAR* Key, const TCHAR* Stack, int64 Birth, int64 Custody, int64 Revision, int64 Base, const TCHAR* Split,
		const TCHAR* Reason = TEXT(""), bool Fork = false, const TCHAR* Owner = TEXT("alice"))
	{
		FESGRequest Write;
		Write.Scope = R.Scope;
		Write.Request = Key;
		Write.Issuer = Owner;
		auto A = Link(Stack,TEXT("item_attachment_put"));
		A->SetStringField(TEXT("kind"),TEXT("canvas"));
		A->SetNumberField(TEXT("birth"),Birth);
		A->SetNumberField(TEXT("custody"),Custody);
		A->SetNumberField(TEXT("revision"),Revision);
		A->SetNumberField(TEXT("base"),Base);
		A->SetNumberField(TEXT("retention"),50);
		A->SetBoolField(TEXT("portable"),true);
		A->SetBoolField(TEXT("fork"),Fork);
		A->SetStringField(TEXT("split"),Split);
		Write.Input = Json(*A);
		auto Answer = MakeShared<FESGResult>();
		Items::SubmitAttachment(T.Db.ToSharedRef(),Write,Image,[Answer](FESGResult Response){ *Answer=MoveTemp(Response); });
		T.Drain();
		TestTrue(Write.Request + TEXT(" ") + Answer->Reason, Answer->bTerminal && Answer->bAccepted==!*Reason && Answer->Reason==Reason);
		return Parse(Answer->Output);
	};
	auto StartRead = [&](const TCHAR* Stack, const TCHAR* Owner)
	{
		FESGRequest Download;
		Download.Scope = R.Scope;
		Download.Issuer = Owner;
		Download.Input = Json(*Link(Stack,TEXT("item_attachment_info")));
		auto Answer = MakeShared<Items::FAttachmentResult>();
		Items::ReadAttachment(T.Db.ToSharedRef(),Download,[Answer](Items::FAttachmentResult Response){ *Answer = MoveTemp(Response); });
		return Answer;
	};
	auto CompleteRead = [&](const TCHAR* Stack, const TCHAR* Owner)
	{
		auto Download = StartRead(Stack,Owner);
		T.Drain();
		TestTrue(FString(TEXT("Authorized payload ")) + Download->Reason, Download->Reason.IsEmpty() && Download->Bytes==Image);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"canvas\",\"max_stack\":8},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":5},{\"do\":\"item_container_add\",\"container\":\"other\",\"owner\":\"bob\",\"slots\":4},{\"do\":\"item_give\",\"stack\":\"portrait\",\"item\":\"canvas\",\"to\":\"bag\",\"count\":3}]}"));
	const auto Added = Put(TEXT("put"),TEXT("portrait"),1,1,1,0,TEXT("share"));
	const auto PayloadKey = Str(*Added,TEXT("key"));
	if (!TestTrue(TEXT("New key"),!PayloadKey.IsEmpty() && Int(*Added,TEXT("base"))==1 && Int(*Added,TEXT("revision"))==2)) return false;
	Put(TEXT("stale"),TEXT("portrait"),1,1,1,0,TEXT("share"),TEXT("stale_attachment"));
	CompleteRead(TEXT("portrait"),TEXT("alice"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_attachment_info\",\"stack\":\"portrait\",\"slot\":\"painting\"}"), 0, TEXT("access_denied"), TEXT("bob"));
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_move\",\"stack\":\"portrait\",\"from\":\"bag\",\"to\":\"other\",\"count\":1}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_attachment_info\",\"stack\":\"stack_1\",\"slot\":\"painting\"}"), 0, TEXT(""), TEXT("bob"));
	TestEqual(TEXT("Shared split refers to original"),Str(*Out,TEXT("key")),PayloadKey);
	Put(TEXT("shared_write"),TEXT("portrait"),1,1,3,1,TEXT("share"),TEXT("shared_attachment"));
	CompleteRead(TEXT("stack_1"),TEXT("bob"));
	auto Connected = MakeShared<bool>(true);
	auto Permitted = MakeShared<Items::FAttachmentResult>();
	FESGRequest View;
	View.Scope = R.Scope;
	View.Issuer = TEXT("alice");
	View.Input = Json(*Link(TEXT("portrait"),TEXT("item_attachment_info")));
	View.Disclose = [Connected](){ return *Connected; };
	Items::ReadAttachment(T.Db.ToSharedRef(),View,[Permitted](Items::FAttachmentResult Response){ *Permitted=MoveTemp(Response); });
	T.Drain();
	if (!TestTrue(TEXT("Host can issue download-only permit"),bool(Permitted->AllowPart))) return false;
	const auto Permit = [&](const FString& Key,bool Upload,int64 Base,int32 Size)
	{
		return Permitted->AllowPart(*T.Db,Key,Upload,Base,Size);
	};
	TestTrue(TEXT("Key, bytes and revision must match"),Permit(PayloadKey,false,1,0) && Permit(PayloadKey,false,1,Image.Num())
		&& !Permit(PayloadKey,true,1,Image.Num()) && !Permit(PayloadKey,false,2,Image.Num())
		&& !Permit(PayloadKey,false,1,Image.Num()+1) && !Permit(PayloadKey+TEXT("x"),false,1,0));
	*Connected = false;
	TestFalse(TEXT("A revoked connection cannot pull another part"),Permit(PayloadKey,false,1,Image.Num()));
	*Connected = true;
	{
		// Keep the original authority alive. A second world can have a valid
		// payload with the exact same key, revision and size and different bytes.
		Tests::FSQLFixture Other(*this);
		if (!Other.Open()) return false;
		FESQLCommand Insert;
		if (!FESQLAttachmentStore::AppendPut(Insert,PayloadKey,0,TArray<uint8>{9,8,7,6,5})) return false;
		auto Saved=MakeShared<bool>(false);
		Other.Db->Write(MoveTemp(Insert),[Saved](FESQLResult Status){ *Saved=Status.IsSuccess(); });
		Other.Drain();
		if (!TestTrue(TEXT("Different bytes saved with matching public metadata"),*Saved)) return false;
		TestFalse(TEXT("Other session rejected at admission"),Permitted->AllowPart(*Other.Db,PayloadKey,false,1,0));
		TestFalse(TEXT("Other session rejected at delivery"),Permitted->AllowPart(*Other.Db,PayloadKey,false,1,Image.Num()));
		const auto Options=UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
			.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
		auto* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Options);
		if (!TestNotNull(TEXT("Attachment test world"),World)) return false;
		ON_SCOPE_EXIT { World->DestroyWorld(false); };
		auto* Controller=World->SpawnActor<APlayerController>();
		if (!TestNotNull(TEXT("Authenticated owner"),Controller)) return false;
		Controller->SetAsLocalPlayerController();
		auto* Component=NewObject<UESQLAttachmentComponent>(Controller);
		Controller->AddInstanceComponent(Component);
		Component->RegisterComponent();
		Component->SetAttachmentSession(T.Db.ToSharedRef());
		if (!TestTrue(TEXT("Bind exact source and controller"),Permitted->BindDownload(*Component,*Controller))) return false;
		TArray<FESQLAttachmentResult> Results;
		Component->OnAttachmentFinishedNative.AddLambda([&](const FESQLAttachmentResult& Received){ Results.Add(Received); });
		ON_SCOPE_EXIT { Component->OnAttachmentFinishedNative.Clear(); Component->NativeSessionPolicy={}; Component->NativePolicy={}; };
		auto Request=[&](Tests::FSQLFixture& Source,int64 Revision,EESQLAttachmentStatus Expected)
		{
			Results.Reset();
			const int64 Ticket=Component->DownloadAttachment(PayloadKey,Revision);
			Source.Drain();
			return TestTrue(TEXT("One component response"),Ticket>0 && Results.Num()==1 && Results[0].Request==Ticket &&
				Results[0].Status==Expected && (Expected==EESQLAttachmentStatus::Completed ? Results[0].Bytes==Image : Results[0].Bytes.IsEmpty()));
		};
		if (!Request(T,0,EESQLAttachmentStatus::Denied) || !Request(T,1,EESQLAttachmentStatus::Completed) ||
			!Request(T,1,EESQLAttachmentStatus::Completed)) return false;
		TestTrue(TEXT("Authorized cached copy"),Results[0].bFromCache);
		Component->NativePolicy=[](APlayerController*,const FString&,bool,int64,int32){ return false; };
		if (!Request(T,1,EESQLAttachmentStatus::Denied)) return false;
		Component->NativePolicy=[](APlayerController*,const FString&,bool,int64,int32){ return true; };
		Component->SetAttachmentSession(Other.Db.ToSharedRef());
		if (!Request(Other,1,EESQLAttachmentStatus::Denied)) return false;
		TestTrue(TEXT("Serving a different session does not close the original"),T.Db->IsOpen() && Permit(PayloadKey,false,1,Image.Num()));
		Component->SetAttachmentSession(T.Db.ToSharedRef());
		TestFalse(TEXT("A missing grant replaces the earlier binding"),Items::FAttachmentResult{}.BindDownload(*Component,*Controller));
		if (!Request(T,1,EESQLAttachmentStatus::Denied)) return false;
	}
	auto StartExport = [&](const TCHAR* Root,const TCHAR* Owner,int32 Limit)
	{
		FESGRequest Export;
		Export.Scope = R.Scope;
		Export.Issuer = Owner;
		Export.Input = FString::Printf(TEXT(R"({"do":"item_export_check","from":"%s"})"),Root);
		auto Answer = MakeShared<Items::FAttachmentExport>();
		Items::ExportAttachments(T.Db.ToSharedRef(),Export,Limit,[Answer](Items::FAttachmentExport Response){ *Answer=MoveTemp(Response); });
		return Answer;
	};
	const auto Moving = StartExport(TEXT("bag"),TEXT("alice"),Image.Num());
	const auto Pending = StartRead(TEXT("portrait"),TEXT("alice"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_move\",\"stack\":\"portrait\",\"from\":\"bag\",\"to\":\"other\"}"));
	T.Drain();
	TestFalse(TEXT("Custody change invalidates the next download part"),Permit(PayloadKey,false,1,Image.Num()));
	TestTrue(TEXT("Export cannot straddle a change of custody"),!Moving->Reason.IsEmpty() && Moving->Manifest.IsEmpty() && Moving->Payloads.IsEmpty());
	TestTrue(TEXT("Transfer fences outstanding download"),!Pending->Reason.IsEmpty() && Pending->Bytes.IsEmpty());
	CompleteRead(TEXT("portrait"),TEXT("bob"));
	Step(TEXT("step_6"), TEXT("{\"do\":\"item_attachment_info\",\"stack\":\"portrait\",\"slot\":\"painting\"}"), 0, TEXT("access_denied"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_7"), TEXT("{\"do\":\"item_export_check\",\"from\":\"other\"}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Both copies, one export key"),Arr(*Out,TEXT("stacks")).Num()==2 && Arr(*Out,TEXT("attachments")).Num()==1);
	const auto Wrong = StartExport(TEXT("other"),TEXT("alice"),Image.Num());
	const auto Small = StartExport(TEXT("other"),TEXT("bob"),Image.Num()-1);
	const auto Copy = StartExport(TEXT("other"),TEXT("bob"),Image.Num());
	T.Drain();
	TestTrue(TEXT("No leaked export"),!Wrong->Reason.IsEmpty() && Wrong->Manifest.IsEmpty() && Wrong->Payloads.IsEmpty());
	TestTrue(TEXT("Size is bounded before transfer"),Small->Reason==TEXT("export_too_large") && Small->Payloads.IsEmpty());
	TestTrue(TEXT("One exact payload for two stacks at the committed source revision"),Copy->Reason.IsEmpty() &&
		Copy->ScopeRevision==Result.Revision && Copy->Manifest==Result.Output && Copy->Payloads.Num()==1 &&
		Copy->Payloads.Contains(PayloadKey) && Copy->Payloads.FindChecked(PayloadKey).Bytes==Image &&
		Copy->Payloads.FindChecked(PayloadKey).Revision==1);

	Step(TEXT("step_8"), TEXT("{\"do\":\"item_take\",\"from\":\"other\",\"stack\":\"stack_1\"}"), 0, TEXT(""), TEXT("bob"));
	auto Sweep = MakeShared<FJsonObject>();
	Sweep->SetStringField(TEXT("do"),TEXT("item_attachment_collect"));
	Sweep->SetStringField(TEXT("key"),PayloadKey);
	Sweep->SetNumberField(TEXT("base"),1);
	Step(TEXT("shared"),*Json(*Sweep),0,TEXT("attachment_retained"));
	Step(TEXT("step_9"), TEXT("{\"do\":\"item_take\",\"from\":\"other\",\"stack\":\"portrait\",\"count\":2}"), 11, TEXT(""), TEXT("bob"));
	if (!T.Reopen()) return false;
	Step(TEXT("early"),*Json(*Sweep),60,TEXT("attachment_retained"));
	Step(TEXT("sweep"),*Json(*Sweep),61);
	Step(TEXT("again"),*Json(*Sweep),62,TEXT("stale_attachment"));
	auto Raw = MakeShared<FESQLResult>();
	T.Db->Read(FESQLAttachmentStore::Fetch(PayloadKey,0,128),[Raw](FESQLResult Response){ *Raw=MoveTemp(Response); });
	T.Drain();
	TestTrue(TEXT("No indexed data after final reference and retention"),Raw->IsSuccess() && Raw->Rows.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGItemsAttachmentSplitSQL, TEXT("UnrealExtendedSQLGameplay.Items.AttachmentSplitSQL"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FESGItemsAttachmentSplitSQL::RunTest(const FString& Parameters)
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
	const TArray<uint8> Image{2,4,6,0,9};
	auto Link = [&](const TCHAR* Stack,const TCHAR* Operation)
	{
		auto A = MakeShared<FJsonObject>();
		A->SetStringField(TEXT("do"),Operation);
		A->SetStringField(TEXT("stack"),Stack);
		A->SetStringField(TEXT("slot"),TEXT("painting"));
		return A;
	};
	auto Put = [&](const TCHAR* Key, const TCHAR* Stack, int64 Birth, int64 Custody, int64 Revision, int64 Base, const TCHAR* Split,
		const TCHAR* Reason = TEXT(""), bool Fork = false, const TCHAR* Owner = TEXT("alice"))
	{
		FESGRequest Write;
		Write.Scope = R.Scope;
		Write.Request = Key;
		Write.Issuer = Owner;
		auto A = Link(Stack,TEXT("item_attachment_put"));
		A->SetStringField(TEXT("kind"),TEXT("canvas"));
		A->SetNumberField(TEXT("birth"),Birth);
		A->SetNumberField(TEXT("custody"),Custody);
		A->SetNumberField(TEXT("revision"),Revision);
		A->SetNumberField(TEXT("base"),Base);
		A->SetNumberField(TEXT("retention"),50);
		A->SetBoolField(TEXT("portable"),true);
		A->SetBoolField(TEXT("fork"),Fork);
		A->SetStringField(TEXT("split"),Split);
		Write.Input = Json(*A);
		auto Answer = MakeShared<FESGResult>();
		Items::SubmitAttachment(T.Db.ToSharedRef(),Write,Image,[Answer](FESGResult Response){ *Answer=MoveTemp(Response); });
		T.Drain();
		TestTrue(Write.Request + TEXT(" ") + Answer->Reason, Answer->bTerminal && Answer->bAccepted==!*Reason && Answer->Reason==Reason);
		return Parse(Answer->Output);
	};
	auto StartRead = [&](const TCHAR* Stack, const TCHAR* Owner)
	{
		FESGRequest Download;
		Download.Scope = R.Scope;
		Download.Issuer = Owner;
		Download.Input = Json(*Link(Stack,TEXT("item_attachment_info")));
		auto Answer = MakeShared<Items::FAttachmentResult>();
		Items::ReadAttachment(T.Db.ToSharedRef(),Download,[Answer](Items::FAttachmentResult Response){ *Answer = MoveTemp(Response); });
		return Answer;
	};
	auto CompleteRead = [&](const TCHAR* Stack, const TCHAR* Owner)
	{
		auto Download = StartRead(Stack,Owner);
		T.Drain();
		TestTrue(FString(TEXT("Authorized payload ")) + Download->Reason, Download->Reason.IsEmpty() && Download->Bytes==Image);
	};
	Step(TEXT("step_1"), TEXT("{\"do\":[{\"do\":\"item_define\",\"item\":\"canvas\",\"max_stack\":8},{\"do\":\"item_container_add\",\"container\":\"bag\",\"owner\":\"alice\",\"slots\":5},{\"do\":\"item_container_add\",\"container\":\"other\",\"owner\":\"bob\",\"slots\":4},{\"do\":\"item_give\",\"stack\":\"portrait\",\"item\":\"canvas\",\"to\":\"bag\",\"count\":2}]}"));
	const auto First = Put(TEXT("original"),TEXT("portrait"),1,1,1,0,TEXT("refuse"));
	Step(TEXT("step_2"), TEXT("{\"do\":\"item_move\",\"stack\":\"portrait\",\"from\":\"bag\",\"to\":\"other\",\"count\":1}"), 0, TEXT("linked_item"));
	const auto Update = Put(TEXT("allow_copy"),TEXT("portrait"),1,1,2,1,TEXT("copy"));
	TestTrue(TEXT("Original updated in place"),Str(*First,TEXT("key"))==Str(*Update,TEXT("key")) && Int(*Update,TEXT("base"))==2);
	Step(TEXT("step_3"), TEXT("{\"do\":\"item_move\",\"stack\":\"portrait\",\"from\":\"bag\",\"to\":\"other\",\"count\":1}"));
	if (!T.Reopen()) return false;
	Step(TEXT("step_4"), TEXT("{\"do\":\"item_attachment_info\",\"stack\":\"stack_1\",\"slot\":\"painting\"}"), 0, TEXT(""), TEXT("bob"));
	TestTrue(TEXT("Independent key and base"),Str(*Out,TEXT("key"))!=Str(*First,TEXT("key")) && Int(*Out,TEXT("base"))==1);
	CompleteRead(TEXT("portrait"),TEXT("alice"));
	CompleteRead(TEXT("stack_1"),TEXT("bob"));
	Put(TEXT("wrong_owner"),TEXT("stack_1"),1,2,4,1,TEXT("copy"),TEXT("access_denied"));
	Put(TEXT("bob_edit"),TEXT("stack_1"),1,2,4,1,TEXT("copy"),TEXT(""),false,TEXT("bob"));
	Step(TEXT("step_5"), TEXT("{\"do\":\"item_attachment_info\",\"stack\":\"portrait\",\"slot\":\"painting\"}"));
	TestEqual(TEXT("Second owner did not touch the original"),Int(*Out,TEXT("base")),int64(2));
	return true;
}
#endif
