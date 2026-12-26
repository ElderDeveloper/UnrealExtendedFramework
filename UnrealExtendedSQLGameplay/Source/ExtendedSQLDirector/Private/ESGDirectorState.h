// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGWorld.h"
#include "ESGValidation.h"

namespace ESG::Director
{
	using namespace ESG::World;
	FRow& Table(FContext& C,const FString& Name);
	bool Current(FContext& C,const FRow& S,const FRow& A);
	bool RecordTrigger(FContext& C,const FRow& A,bool Internal);
	bool ReserveOne(FContext& C,const FRow& A,const FString& Group);
	bool Candidate(FContext& C,const FRow& A,const FString& Entry,FRow& Answer);
	bool Expire(FContext& C,const FRow& A);
	bool Shut(FContext& C,FRow& S,const FString& Owner,bool ExpireLive);
	bool InitializeTiming(FContext& C,FRow& S,const FRow& A);
	bool Recover(FContext& C,FRow& S,const FRow& A);
	bool Audit(FContext& C);
	bool ReconcileState(FContext& C,FRow& S,const FString& Owner);
	bool View(FContext& C,const FRow& A);
	bool Compose(FContext& C,const FRow& A,const FRow& S,const FRow& Bucket,int64 Used,bool Commit);
	int64 Pressure(const FRow& S,int64 Now);
	void RegisterDirectorState();
	void RegisterDirectorGroup();

	inline bool OpenAt(const FRow& S,int64 Tick)
	{
		return Str(S,TEXT("state"))==TEXT("open") && Tick<Int(S,TEXT("stop_at"),MAX_int64);
	}
}
