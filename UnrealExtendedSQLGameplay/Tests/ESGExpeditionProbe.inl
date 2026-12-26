// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGExpeditionSurvey.h"

static bool ExpeditionEnabled()
{
	return FParse::Param(FCommandLine::Get(),TEXT("ESGExpedition"));
}

// This is a single-guest, loopback acceptance host. Only the peer's readiness crosses
// the wire. Prices, rewards, both identities and the plan stay on the authority.
void AESGProbeController::ServerExpeditionReady_Implementation()
{
	using namespace ESQLProbe::GameplayNet;
	if (!ExpeditionEnabled() || bExpeditionReady || Connections!=1) return;
	bExpeditionReady=true;
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,[this]()
	{
		auto* SQL=GetGameInstance()->GetSubsystem<UESQLSubsystem>();
		auto Db=SQL->FindSession(TEXT("intent"));
		if (!Db || Db->NumPending()) return Finish(TEXT("no idle expedition session"));
		int32 Opens=0, Crew=0, Samples=0;
		bool bDiscovery=false;
		FString Failure;
		// Pump only this disposable test profile, outside the network callback.
		auto Submit=[&](FESGRequest Request)
		{
			auto Reply=MakeShared<FESGResult>();
			ESG::Submit(Db.ToSharedRef(),MoveTemp(Request),[Reply](FESGResult A){*Reply=MoveTemp(A);});
			const double Deadline=FPlatformTime::Seconds()+8;
			while (Db->NumPending() && FPlatformTime::Seconds()<Deadline)
			{
				Db->Update();
				FPlatformProcess::SleepNoStats(.001f);
			}
			for (const auto& Event : Reply->Events)
			{
				const auto& Row=*Event->AsObject();
				const auto Kind=ESG::Str(Row,TEXT("event"));
				if (Kind==TEXT("participant_resolved")) ++Crew;
				if (Kind==TEXT("production_changed")) Samples=int32(ESG::Int(Row,TEXT("delivered")));
				if (Kind==TEXT("discovery_added") && ESG::Str(Row,TEXT("subject"))==TEXT("vein")) bDiscovery=true;
			}
			return *Reply;
		};
		auto Reopen=[&]()
		{
			if (Db->NumPending() || !SQL->CloseSession(TEXT("intent")).IsSuccess()) return false;
			Db.Reset();
			FESQLProfile Profile;
			Profile.Id=TEXT("intent");
			Profile.Path=Directory()/TEXT("host.db");
			Profile.Storage=EESQLStorage::Durable;
			Profile.OpenMode=EESQLOpenMode::OpenExisting;
			Profile.bManagedWorld=true;
			++Opens;
			return SQL->OpenSession(Profile,Db).IsSuccess();
		};
		const bool Passed=ESG::Tests::RunSurvey(Submit,Reopen,[&](const FString& Label,bool Valid)
		{
			if (!Valid && Failure.IsEmpty()) Failure=Label;
		},true);
		if (!Passed || Opens!=2) return Finish(TEXT("expedition ")+Failure);
		bExpeditionSettled=true;
		ClientExpeditionSettled(Crew,Samples,bDiscovery);
	}));
}

void AESGProbeController::ClientExpeditionSettled_Implementation(int32 Crew,int32 Samples,bool Discovered)
{
	if (!ExpeditionEnabled() || bExpeditionSettled || Crew!=2 || Samples!=3 || !Discovered)
		return ESQLProbe::GameplayNet::Finish(TEXT("invalid expedition result"));
	bExpeditionSettled=true;
	ServerExpeditionAck();
	ESQLProbe::GameplayNet::Finish({},Crew,Samples,TEXT("vein"));
}

void AESGProbeController::ServerExpeditionAck_Implementation()
{
	if (ExpeditionEnabled() && bExpeditionSettled)
		ESQLProbe::GameplayNet::Finish({},2,3,TEXT("vein"));
}
