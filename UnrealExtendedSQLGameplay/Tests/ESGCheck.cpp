// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
// Copied into the isolated ESQLProbe game module by PrepareHost.ps1.
#include "ESGPlan.h"
#include "ESGExpeditionSurvey.h"
#include "ESGAlarm.h"
#include "ESGBlueprint.h"
#include "ESQLSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/CommandLine.h"
#include "ESGBudgetProbe.inl"

namespace ESQLProbe
{
/** A world on a file of the Gameplay editor, as a game ships it. PrepareHost.ps1 has put the example Saltmere into the catalog
 * of this bundle. The first opening installs it, and the second one finds everything in place. */
static bool ContentCheck(UWorld* World, UESQLSubsystem& SQL, FJsonObject& Report)
{
	const FString Profile = TEXT("harbour"), Slot = TEXT("check_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	const FString Path = SQL.GetDurableProfilePath(Profile, Slot);
	if (Path.IsEmpty() || FPaths::FileExists(Path) || SQL.FindSession(Profile)) return false;
	FString Error;
	ON_SCOPE_EXIT
	{
		if (SQL.FindSession(Profile)) SQL.CloseProfile(Profile, Error);
		for (const TCHAR* End : {TEXT(""), TEXT("-wal"), TEXT("-shm")}) IFileManager::Get().Delete(*(Path + End));
	};
	for (const bool bFirst : {true, false})
	{
		if (!UESGBlueprint::OpenGameplayWorld(World, Profile, Slot, Error, bFirst))
		{
			Report.SetStringField(TEXT("reason"), Error);
			return false;
		}
		auto Db = UESQLSubsystem::FindOpenSession(World, Profile);
		const auto Alarm = Db ? FESGAlarm::Start(Db.ToSharedRef(), Profile) : nullptr;
		if (!Alarm) return false;
		FESGResult Opened, Reply;
		bool bOpened = false, bReplied = false;
		auto Wait = [&Db](const bool& bDone)
		{
			for (const double End = FPlatformTime::Seconds() + 30; !bDone && FPlatformTime::Seconds() < End; FPlatformProcess::SleepNoStats(.001f)) Db->Update();
			return bDone;
		};
		Alarm->OnOpened.AddLambda([&](const FESGResult& Result) { Opened = Result; bOpened = true; });
		const bool bWatched = Wait(bOpened);
		Alarm->Stop();
		const auto Answer = ESG::Parse(Opened.Output);
		const auto* Content = ESG::Obj(*Answer, TEXT("content"));
		const int64 Installed = Content ? ESG::Int(*Content, TEXT("installed")) : -1;
		Report.SetNumberField(bFirst ? TEXT("content_installed") : TEXT("content_installed_again"), Installed);
		if (!bWatched || ESG::Int(*Answer, TEXT("problem_count")) || (bFirst ? Installed < 100 : Installed != 0)) return false;
		FESGRequest Request;
		Request.Scope = Profile;
		Request.Issuer = TEXT("ada");
		Request.Request = bFirst ? TEXT("begin") : TEXT("look");
		Request.Input = bFirst ? TEXT(R"({"do":[{"do":"attribute_add","owner":"ada","player":"ada","set":"scout"},
			{"do":"item_container_add","container":"bag","owner":"ada","kind":"shoulder_bag"},{"do":"item_give","to":"bag","item":"field_tonic","count":2}]})") :
			TEXT(R"({"do":"item_count","from":"bag","item":"field_tonic"})");
		ESG::Submit(Db.ToSharedRef(), MoveTemp(Request), [&](FESGResult Result) { Reply = MoveTemp(Result); bReplied = true; });
		if (!Wait(bReplied) || !Reply.bAccepted || (!bFirst && ESG::Int(*ESG::Parse(Reply.Output), TEXT("count")) != 2))
		{
			Report.SetStringField(TEXT("reason"), Reply.Reason);
			return false;
		}
		Db.Reset();
		if (!SQL.CloseProfile(Profile, Error)) return false;
	}
	return true;
}

static bool GameplayCheck(FJsonObject& Report)
{
	const TMap<FString, FString> Providers = {
		{TEXT("rules"), TEXT("rule_plan")}, {TEXT("items"), TEXT("item_give")},
		{TEXT("attributes"), TEXT("attribute_add")}, {TEXT("effects"), TEXT("effect_apply")},
		{TEXT("dialogue"), TEXT("dialogue_start")}, {TEXT("quests"), TEXT("quest_start")},
		{TEXT("loot"), TEXT("loot_roll")}, {TEXT("progression"), TEXT("progression_open")},
		{TEXT("dynamic_actions"), TEXT("dynamic_start")}, {TEXT("director"), TEXT("director_start")},
		{TEXT("interactions"), TEXT("interaction_register")}, {TEXT("scenarios"), TEXT("scenario_create")},
		{TEXT("simulation"), TEXT("simulation_register")}
	};
	TSet<FString> Expected = {
		TEXT("rules"),
#include "ESGExpected.inl"
	};
	auto Loaded = MakeShared<FJsonObject>();
	Report.SetObjectField(TEXT("features"), Loaded);
	Report.SetStringField(TEXT("stage"), TEXT("registration"));
	for (const auto& Pair : Providers)
		Loaded->SetBoolField(Pair.Key, ESG::OwnerOf(Pair.Value) == Pair.Key);
	if (Expected.Contains(TEXT("effects"))) Expected.Add(TEXT("attributes"));
	for (const auto& Pair : Providers)
		if (ESG::Bool(*Loaded, Pair.Key) != Expected.Contains(Pair.Key) ||
			UESGBlueprint::IsGameplayFeatureLoaded(Pair.Key) != Expected.Contains(Pair.Key)) return false;
	for (const auto& Key : Expected)
		if (!Providers.Contains(Key)) return false;

	const bool Items = Expected.Contains(TEXT("items"));
	Report.SetStringField(TEXT("stage"), TEXT("world"));
	if (!GEngine) return false;
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* Candidate = Context.World();
		if (Context.WorldType != EWorldType::Game || !Candidate || !Candidate->GetGameInstance() ||
			Candidate->GetNetMode() == NM_Client) continue;
		World = Candidate;
		break;
	}
	if (!World) return false;
	auto* SQL = World->GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	if (!SQL) return false;
	const FString Profile = TEXT("survey");
	const FString Slot = TEXT("check_") + FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	const FString Path = SQL->GetDurableProfilePath(Profile, Slot);
	if (Path.IsEmpty() || IFileManager::Get().FileExists(*Path) || SQL->FindSession(Profile)) return false;
	Report.SetStringField(TEXT("profile"), Profile);
	TSharedPtr<FESQLSession> Db;
	auto Close = [&]()
	{
		FString Error;
		Db.Reset();
		if (SQL->CloseProfile(Profile, Error)) return true;
		Report.SetStringField(TEXT("reason"), Error);
		return false;
	};
	ON_SCOPE_EXIT
	{
		if (SQL->FindSession(Profile)) Close();
		if (!SQL->FindSession(Profile))
			for (auto End : {TEXT(""), TEXT("-wal"), TEXT("-shm")}) IFileManager::Get().Delete(*(Path + End));
	};
	auto Open = [&](bool bCreate)
	{
		FString Error;
		if (!UESGBlueprint::OpenGameplayWorld(World, Profile, Slot, Error, bCreate))
		{
			Report.SetStringField(TEXT("reason"), Error);
			return false;
		}
		Db = UESQLSubsystem::FindOpenSession(World, Profile);
		return Db && Db->IsManagedAuthority();
	};
	auto Execute = [&](FESGRequest Request)
	{
		auto Reply = MakeShared<FESGResult>();
		ESG::Submit(Db.ToSharedRef(), MoveTemp(Request), [Reply](FESGResult Result){ *Reply = MoveTemp(Result); });
		const double Deadline = FPlatformTime::Seconds() + 10;
		while (Db->NumPending() && FPlatformTime::Seconds() < Deadline)
		{
			Db->Update();
			FPlatformProcess::SleepNoStats(.001f);
		}
		Report.SetStringField(TEXT("reason"), Reply->Reason);
		Report.SetNumberField(TEXT("revision"), Reply->Revision);
		return *Reply;
	};
	auto Submit = [&](const TCHAR* Key, const TCHAR* Input, int64 Now)
	{
		FESGRequest Request;
		Request.Scope = TEXT("survey");
		Request.Issuer = TEXT("scout");
		Request.Request = Key;
		Request.Input = Input;
		Request.Now = Now;
		return Execute(MoveTemp(Request));
	};
	Report.SetStringField(TEXT("stage"), TEXT("open"));
	if (!Open(true)) return false;

	Report.SetStringField(TEXT("stage"), TEXT("seed"));
	const TCHAR* Seed = Items ? TEXT(R"({"do":[
		{"do":"rule_fact","key":"gold","value":5},
		{"do":"item_define","item":"compass","max_stack":1},
		{"do":"item_container_add","owner":"scout","container":"pack","slots":1}
	]})") : TEXT(R"({"do":"rule_fact","key":"gold","value":5})");
	if (!Submit(TEXT("seed"), Seed, 1).bAccepted) return false;

	Report.SetStringField(TEXT("stage"), TEXT("rollback"));
	const auto Refusal = Submit(TEXT("short"), TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":-4},{"do":"rule_change","key":"gold","amount":-2}
	]})"), 2);
	if (Refusal.bAccepted || !Refusal.bTerminal || Refusal.Step != 2 || !Refusal.Events.IsEmpty()) return false;

	Report.SetStringField(TEXT("stage"), TEXT("purchase"));
	const TCHAR* Purchase = Items ? TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":-5},
		{"do":"item_give","item":"compass","to":"pack","count":1,"stack":"north"}
	]})") : TEXT(R"({"do":[
		{"do":"rule_change","key":"gold","amount":-5},{"do":"rule_change","key":"compass","amount":1}
	]})");
	const auto Bought = Submit(TEXT("buy"), Purchase, 3);
	if (!Bought.bAccepted || !Bought.bTerminal || Bought.Events.IsEmpty()) return false;
	Report.SetStringField(TEXT("stage"), TEXT("reopen"));
	if (!Close() || !Open(false)) return false;
	Report.SetStringField(TEXT("stage"), TEXT("replay"));
	const auto Replay = Submit(TEXT("buy"), Purchase, 4);
	if (!Replay.bReplay || !Replay.bAccepted || !Replay.Events.IsEmpty() || Replay.Revision != Bought.Revision ||
		!Replay.Output.Equals(Bought.Output, ESearchCase::CaseSensitive)) return false;
	Report.SetBoolField(TEXT("replayed"), true);
	Report.SetStringField(TEXT("stage"), TEXT("balance"));
	const auto Wallet = Submit(TEXT("wallet"), TEXT(R"({"do":"rule_read","key":"gold"})"), 5);
	const int64 Gold = ESG::Int(*ESG::Parse(Wallet.Output), TEXT("value"), -1);
	Report.SetNumberField(TEXT("gold"), Gold);
	if (!Wallet.bAccepted || Gold != 0) return false;
	const auto Cargo = Submit(TEXT("cargo"), Items ? TEXT(R"({"do":"item_count","from":"pack","item":"compass"})")
		: TEXT(R"({"do":"rule_read","key":"compass"})"), 6);
	const int64 Count = ESG::Int(*ESG::Parse(Cargo.Output), Items ? TEXT("count") : TEXT("value"), -1);
	Report.SetNumberField(TEXT("compasses"), Count);
	if (!Cargo.bAccepted || Count != 1) return false;
	if (Expected.Num() == Providers.Num())
	{
		Report.SetStringField(TEXT("stage"), TEXT("expedition"));
		int32 Reopens = 0;
		const bool bSurvey = ESG::Tests::RunSurvey(Execute,
			[&]()
			{
				if (!Close() || !Open(false)) return false;
				++Reopens;
				return true;
			},
			[&](const FString& Label, bool Passed)
			{
				if (!Passed && !Report.HasField(TEXT("failed_check"))) Report.SetStringField(TEXT("failed_check"), Label);
			});
		Report.SetNumberField(TEXT("expedition_reopens"), Reopens);
		Report.SetBoolField(TEXT("expedition"), bSurvey);
		if (!bSurvey || Reopens != 2) return false;
	}
	if (!Close()) return false;
	if (Expected.Num() == Providers.Num())
	{
		Report.SetStringField(TEXT("stage"), TEXT("content"));
		if (!ContentCheck(World, *SQL, Report)) return false;
	}
	// Exercise the shipped Blueprint upgrader against the same staged release used for play.
	Report.SetStringField(TEXT("stage"), TEXT("upgrade"));
	const FString Before=TEXT("before_")+FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	const FString After=TEXT("after_")+FGuid::NewGuid().ToString(EGuidFormats::Digits).ToLower();
	const auto OldPath=SQL->GetDurableProfilePath(Profile,Before);
	const auto NewPath=SQL->GetDurableProfilePath(Profile,After);
	if (OldPath.IsEmpty() || NewPath.IsEmpty() || FPaths::FileExists(OldPath) || FPaths::FileExists(NewPath)) return false;
	ON_SCOPE_EXIT
	{
		if (SQL->FindSession(Profile)) Close();
		if (!SQL->FindSession(Profile))
			for (const auto& Candidate : {OldPath,NewPath})
				for (auto Suffix : {TEXT(""),TEXT("-wal"),TEXT("-shm")})
					IFileManager::Get().Delete(*(Candidate+Suffix));
	};
	FESQLWorldPlan First;
	First.ProfileId=Profile;
	First.Releases.Add(ESG::Releases()[0]);
	FESQLUpgradeReport Details;
	const auto Created=FESQLWorld::Prepare(First,{},OldPath,Details);
	if (!Created.IsSuccess())
	{
		Report.SetStringField(TEXT("reason"),Created.Message);
		return false;
	}
	FString Why;
	if (UESGBlueprint::OpenGameplayWorld(World,Profile,Before,Why,false) || SQL->FindSession(Profile)) return false;
	Report.SetBoolField(TEXT("older_refused"),true);
	if (!UESGBlueprint::UpgradeGameplayWorld(World,Profile,Before,After,Why) ||
		!FPaths::FileExists(OldPath) || !UESGBlueprint::OpenGameplayWorld(World,Profile,After,Why,false))
	{
		Report.SetStringField(TEXT("reason"),Why);
		return false;
	}
	Db=UESQLSubsystem::FindOpenSession(World,Profile);
	if (!Db || !Db->IsManagedAuthority()) return false;
	const auto Probe=Submit(TEXT("after_upgrade"),TEXT(R"({"do":"rule_change","key":"gold","amount":1})"),1);
	if (!Probe.bAccepted || Probe.Revision!=1) return false;
	Report.SetStringField(TEXT("stage"), TEXT("attribute_contracts"));
	for (const TCHAR* Name : {TEXT("attribute_owner_read"), TEXT("attribute_value_read"), TEXT("attribute_source_read")})
	{
		FESQLContractInfo Contract;
		if (!Db->DescribeContract(Name, Contract) || Contract.bWrite || Contract.Version != 1 ||
			!Contract.Columns.Contains(TEXT("body")) || !Contract.Parameters.Contains(TEXT("scope")) ||
			!Contract.Parameters.Contains(TEXT("owner"))) return false;
	}
	if (Expected.Contains(TEXT("attributes")))
	{
		const auto SeedRows = Submit(TEXT("typed_rows"), TEXT(R"({"do":[
			{"do":"attribute_add","owner":"scout","attributes":{"power":{"amount":3},"hp":{"kind":"pool","whole":true,"maximum":8,"amount":4}}},
			{"do":"attribute_modify","owner":"scout","source":"ring","parts":[{"key":"gem","op":"add","attribute":"power","amount":2}]}
		]})"), 2);
		if (!SeedRows.bAccepted || !Close() || !UESGBlueprint::OpenGameplayWorld(World,Profile,After,Why,false)) return false;
		Db=UESQLSubsystem::FindOpenSession(World,Profile);
		if (!Db || !Db->IsManagedAuthority()) return false;
		auto Lookup = [&](const TCHAR* Name, const TCHAR* Field = nullptr)
		{
			TMap<FString,FESQLValue> Keys;
			Keys.Add(TEXT("scope"),FESQLValue::Text(TEXT("survey")));
			Keys.Add(TEXT("owner"),FESQLValue::Text(TEXT("scout")));
			if (Field) Keys.Add(TEXT("field"),FESQLValue::Text(Field));
			if (FString(Name)==TEXT("attribute_source_read"))
			{
				Keys.Add(TEXT("provider"),FESQLValue::Text(TEXT("rules")));
				Keys.Add(TEXT("source"),FESQLValue::Text(TEXT("ring")));
			}
			auto Answer = MakeShared<FESQLResult>();
			Db->ReadNamed(Name, MoveTemp(Keys), [Answer](FESQLResult Result){ *Answer = MoveTemp(Result); });
			const double End = FPlatformTime::Seconds()+10;
			while (Db->NumPending() && FPlatformTime::Seconds()<End)
			{
				Db->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			if (!Answer->IsSuccess() || Answer->Rows.Num()!=1) return TArray<FESQLValue>();
			return MoveTemp(Answer->Rows[0]);
		};
		const auto Owner = Lookup(TEXT("attribute_owner_read"));
		const auto Source = Lookup(TEXT("attribute_source_read"));
		const auto HP = Lookup(TEXT("attribute_value_read"), TEXT("hp"));
		const auto Power = Lookup(TEXT("attribute_value_read"), TEXT("power"));
		if (Owner.Num()!=3 || Owner[0].IntegerValue!=1 || Source.Num()!=2 || Source[0].IntegerValue!=1 ||
			HP.Num()!=6 || HP[3].IntegerValue!=4 || HP[4].RealValue!=0.5 ||
			Power.Num()!=6 || Power[1].RealValue!=5 || Power[3].Type!=EESQLType::Null || Power[4].Type!=EESQLType::Null) return false;
		Report.SetBoolField(TEXT("attribute_rows_reopened"),true);
	}
	if (!Close()) return false;
	if (FParse::Param(FCommandLine::Get(),TEXT("ESGBudget")))
	{
		Report.SetStringField(TEXT("stage"),TEXT("budget"));
		auto Budget=MakeShared<FJsonObject>();
		Report.SetObjectField(TEXT("budget"),Budget);
		if (!RunBudgetProbe(*Budget)) return false;
	}
	Report.SetNumberField(TEXT("world_release"),ESG::Releases().Last().Version);
	Report.SetNumberField(TEXT("revision"),Cargo.Revision);
	Report.SetBoolField(TEXT("upgraded"),true);
	for (const auto& Pair : Providers)
		if (UESGBlueprint::IsGameplayFeatureLoaded(Pair.Key) != Expected.Contains(Pair.Key)) return false;
	Report.SetBoolField(TEXT("module_selection_verified"),true);
	Report.SetStringField(TEXT("stage"), TEXT("complete"));
	return true;
}

void RunGameplayCheck()
{
	FJsonObject Report;
	Report.SetStringField(TEXT("engine"), FEngineVersion::Current().ToString());
	Report.SetBoolField(TEXT("shipping"), UE_BUILD_SHIPPING != 0);
	const FString Directory = FPaths::ProjectSavedDir();
	IFileManager::Get().MakeDirectory(*Directory, true);
	const bool Passed = GameplayCheck(Report);
	Report.SetBoolField(TEXT("passed"), Passed);
	const bool Written = FFileHelper::SaveStringToFile(ESG::Json(Report), *(Directory / TEXT("ESGCheck.json")),
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FPlatformMisc::RequestExitWithStatus(true, Passed && Written ? 0 : 1, TEXT("ESGCheck"));
}
}
