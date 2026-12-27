// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// The disposable packaged host opts into the same work as Frame300 and Population500.
#if ESG_PROBE_ATTRIBUTES && ESG_PROBE_EFFECTS
#include "Testing/ESGFrame300.h"
#include "Testing/ESGEffects500.h"

namespace ESQLProbe::Budget
{
struct FRunner
{
	FJsonObject& Report;
	FESQLProfile Profile;
	TSharedPtr<FESQLSession> Db;
	int32 Notifications=0;
	bool bCorrect=true;

	explicit FRunner(FJsonObject& Data) : Report(Data)
	{
		Profile.Id=TEXT("budget");
		Profile.Path=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() /
			(TEXT("ESGBudget-")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT(".db")));
		Profile.Storage=EESQLStorage::Durable;
		Profile.InitialSchema=ESG::Schema();
		Profile.Limits.MaxRows=8192;
		Profile.Limits.MaxReadSteps=600000;
		Profile.Tracked={TEXT("rule_scope")};
	}
	~FRunner()
	{
		if (Db) Db->Close();
		for (const auto* Suffix : {TEXT(""),TEXT("-wal"),TEXT("-shm")})
			IFileManager::Get().Delete(*(Profile.Path+Suffix));
	}
	bool TestTrue(const FString& Name,bool OK)
	{
		if (!OK && bCorrect) Report.SetStringField(TEXT("failure"),Name);
		bCorrect &= OK;
		return OK;
	}
	template<typename T> bool TestEqual(const FString& Name,const T& A,const T& B)
	{
		return TestTrue(Name,A==B);
	}
	void AddInfo(const FString& Text) { UE_LOG(LogTemp,Display,TEXT("%s"),*Text); }
	bool Open()
	{
		const auto Status=FESQLSession::Open(Profile,Db);
		if (!TestTrue(TEXT("open ")+Status.Message,Status.IsSuccess())) return false;
		Db->ConfigureCaches(128);
		Db->WatchTable(TEXT("rule_scope"),[this](int64,TConstArrayView<FESQLDelta>){ ++Notifications; });
		return true;
	}
	bool Reopen()
	{
		Db->Close();
		Db.Reset();
		Profile.InitialSchema.Reset();
		Profile.OpenMode=EESQLOpenMode::OpenExisting;
		return Open();
	}
	void Drain()
	{
		const double Until=FPlatformTime::Seconds()+8.;
		while (Db->NumPending() && FPlatformTime::Seconds()<Until)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		TestTrue(TEXT("SQL drain timeout"),Db->NumPending()==0);
	}
	FESGResult Run(const FESGRequest& Request)
	{
		auto Answer=MakeShared<FESGResult>();
		ESG::Submit(Db.ToSharedRef(),Request,[Answer](FESGResult R){ *Answer=MoveTemp(R); });
		Drain();
		return *Answer;
	}
	FESGResult Send(const TCHAR* Key,const TCHAR* Body,int64 Now=0)
	{
		FESGRequest R;
		R.Scope=TEXT("test_world");
		R.Issuer=TEXT("alice");
		R.Request=Key;
		R.Input=Body;
		R.Now=Now;
		auto Answer=Run(R);
		TestTrue(FString(Key)+TEXT(" ")+Answer.Reason,Answer.bAccepted && Answer.bTerminal);
		return Answer;
	}
};
}
#endif

static bool RunBudgetProbe(FJsonObject& Report)
{
	Report.SetBoolField(TEXT("correct"),false);
	Report.SetBoolField(TEXT("met_budget"),false);
#if ESG_PROBE_ATTRIBUTES && ESG_PROBE_EFFECTS
	using namespace ESQLProbe::Budget;
	using FList=TArray<TSharedPtr<FJsonValue>>;
	FList Frames,Waves;
	int32 WorkerOver=0, FrameOver=0, WaveOver=0;
	Report.SetNumberField(TEXT("attribute_worker_limit_us_exclusive"),5000);
	Report.SetNumberField(TEXT("game_thread_limit_us"),300);
	auto Row=[](FList& List,int64 Callbacks,double Worker,double Caller,double Publish,const FESGCost& Cost)
	{
		auto Item=MakeShared<FJsonObject>();
		Item->SetNumberField(TEXT("worker_us"),Worker);
		Item->SetNumberField(TEXT("callbacks_and_submit_us"),Caller);
		Item->SetNumberField(TEXT("publish_us"),Publish);
		Item->SetNumberField(TEXT("latency_ms"),Cost.ElapsedMs);
		Item->SetNumberField(TEXT("projection_us"),Cost.ProjectionUs);
		Item->SetNumberField(TEXT("read_steps"),Cost.ReadSteps);
		Item->SetNumberField(TEXT("write_steps"),Cost.WriteSteps);
		Item->SetNumberField(TEXT("bound_bytes"),Cost.BoundBytes);
		Item->SetNumberField(TEXT("sql_callbacks"),Callbacks);
		Item->SetBoolField(TEXT("projected"),Cost.bProjected);
		Item->SetBoolField(TEXT("game_thread_over"),Caller>300.);
		List.Add(MakeShared<FJsonValueObject>(Item));
		return Item;
	};
	bool OK=false;
	{
		FRunner Attributes(Report);
		OK=ESG::Tests::RunFrame300(Attributes,Attributes,[&](int32 Frame,int64 Calls,double Worker,double Caller,
			double Publish,double Read,const FESGCost& Cost)
		{
			auto Item=Row(Frames,Calls,Worker,Caller,Publish,Cost);
			Item->SetNumberField(TEXT("frame"),Frame);
			Item->SetNumberField(TEXT("read_us"),Read-Cost.ProjectionUs);
			Item->SetNumberField(TEXT("write_us"),Worker-Read);
			Item->SetBoolField(TEXT("worker_over"),Worker>=5000.);
			WorkerOver+=int32(Worker>=5000.);
			FrameOver+=int32(Caller>300.);
			Attributes.TestTrue(TEXT("attribute trace unavailable"),Calls==2 && Worker>0 && Caller>0 && Cost.ReadSteps>0 && Cost.WriteSteps>0);
		}) && Attributes.bCorrect && Frames.Num()==9;
	}
	Report.SetArrayField(TEXT("attribute_batches"),Frames);
	Report.SetNumberField(TEXT("attribute_worker_over"),WorkerOver);
	Report.SetNumberField(TEXT("attribute_game_thread_over"),FrameOver);
	if (!OK) return false;
	{
		FRunner Effects(Report);
		OK=ESG::Tests::RunEffects500(Effects,Effects,[&](int32 Extra,int32 Expired,int64 Age,int64 Rows,int64 Before,
			int64 After,int64 Calls,double Worker,double Caller,double Publish,const FESGCost& Cost)
		{
			auto Item=Row(Waves,Calls,Worker,Caller,Publish,Cost);
			Item->SetNumberField(TEXT("idle_owners"),Extra);
			Item->SetNumberField(TEXT("expired"),Expired);
			Item->SetNumberField(TEXT("age_ms"),Age);
			Item->SetNumberField(TEXT("snapshot_rows"),Rows);
			Item->SetNumberField(TEXT("payload_before"),Before);
			Item->SetNumberField(TEXT("payload_after"),After);
			WaveOver+=int32(Caller>300.);
			Effects.TestTrue(TEXT("effect trace unavailable"),Calls==2 && Worker>0 && Caller>0 && Cost.ReadSteps>0 && Cost.WriteSteps>0);
		}) && Effects.bCorrect && Waves.Num()==2;
	}
	Report.SetArrayField(TEXT("effect_waves"),Waves);
	Report.SetNumberField(TEXT("effect_game_thread_over"),WaveOver);
	Report.SetBoolField(TEXT("correct"),OK);
	Report.SetBoolField(TEXT("met_budget"),OK && !WorkerOver && !FrameOver && !WaveOver);
	return OK;
#else
	Report.SetStringField(TEXT("failure"),TEXT("Enable Attributes and Effects for -ESGBudget"));
	return false;
#endif
}
