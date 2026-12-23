// Copyright Moon Punch Games. All Rights Reserved.

#include "TrialViewsTrace.h"

#include "EAnimSubsystem.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"

// Fixed, comma-free fixture IDs. Each command is followed by one row per joint of its live CPU pose.
bool RunTrialTrace(const FString& Folder,UWorld* World)
{
	auto* Host = World ? World->GetSubsystem<UEAnimSubsystem>() : nullptr;
	TStrongObjectPtr<UEAnimMotionProgram> Program(LoadObject<UEAnimMotionProgram>(nullptr,TEXT("/Game/Trial/Player.Player")));
	if (!Host || !Program || !Program->Bank || !Program->Bank->Rig || !Program->Validate().bSuccess) return false;
	FEFResult Result;
	const auto Handle = Host->Acquire(Program.Get(),EEAnimDriver::Program,Result);
	if (!Handle.IsSet()) return false;
	ON_SCOPE_EXIT { Host->Release(Handle); };
	FString Events;
	const auto Listen = Host->OnEvent.AddLambda([&](FEAnimToken Sender,const FEAnimEvent& E)
	{
		if (Sender.Handle == Handle)
			Events += FString::Printf(TEXT("%s/%s/%d/%lld/%.9f|"),*E.State.ToString(),*E.Id.ToString(),int32(E.Kind),E.Cycle,E.Seconds);
	});
	ON_SCOPE_EXIT { Host->OnEvent.Remove(Listen); };
	const auto& Rig = *Program->Bank->Rig;
	const FString Source = Program->GetPathName();
	const uint32 Signature = Rig.Signature();
	FString Rows = TEXT("cooked,asset,version,rig,takeKey,frame,command,delta,state,source,events,claims,joint,x,y,z,qx,qy,qz,qw,sx,sy,sz\n");
	FEAnimToken Token;
	int32 Emissions = 0;
	for (int32 Frame=0; Frame<240; ++Frame)
	{
		Events.Reset();
		const TCHAR* Command = TEXT("step");
		double Seconds = 1./60.;
		if (Frame == 0 || Frame == 96 || Frame == 148)
		{
			Command = TEXT("play");
			Seconds = 0;
			Token = Host->Play(Handle, Frame == 96 ? FName("reach") : FName("move"));
			if (!Token.Serial) return false;
		}
		else if (Frame == 158)
		{
			Command = TEXT("seek");
			Seconds = 25./60.;
			if (!Host->Seek(Token,Seconds)) return false;
		}
		else
		{
			if (Frame == 120)
			{
				Command = TEXT("hold");
				if (!Host->Pause(Token,true)) return false;
			}
			if (!Host->Advance(Handle,Seconds)) return false;
			if (Frame == 120 && !Host->Pause(Token,false)) return false;
		}
		const auto* Player = Host->Inspect(Handle);
		const auto* State = Player ? Player->State(Player->CurrentState()) : nullptr;
		const auto* Take = State ? Program->Bank->FindTake(State->Clip) : nullptr;
		TArray<FTransform> Pose;
		if (!Take || !Player->Evaluate(Pose) || Pose.Num() != Rig.Joints.Num()) return false;
		if (!Events.IsEmpty()) ++Emissions;
		auto Claims = Player->Claims.Array();
		Claims.Sort(FNameLexicalLess());
		FString Occupied;
		for (const auto& Claim : Claims) Occupied += Claim.ToString() + TEXT("|");
		const FString Prefix = FString::Printf(TEXT("%d,%s,%d,%u,%s,%d,%s,%.17g,%s,%.12f,%s,%s,"),
			int32(FPlatformProperties::RequiresCookedData()),*Source,Program->Version,Signature,*Take->DerivedKey,Frame,
			Command,Seconds,*State->Id.ToString(),Player->Time(),*Events,*Occupied);
		for (int32 i=0; i<Pose.Num(); ++i)
		{
			const auto P = Pose[i].GetLocation();
			const auto Q = Pose[i].GetRotation();
			const auto S = Pose[i].GetScale3D();
			Rows += Prefix + FString::Printf(TEXT("%s,%.10f,%.10f,%.10f,%.10f,%.10f,%.10f,%.10f,%.10f,%.10f,%.10f\n"),
				*Rig.Joints[i].Id.ToString(),P.X,P.Y,P.Z,Q.X,Q.Y,Q.Z,Q.W,S.X,S.Y,S.Z);
		}
	}
	if (!Emissions || !IFileManager::Get().MakeDirectory(*Folder,true)) return false;
	return FFileHelper::SaveStringToFile(Rows,*(Folder / TEXT("StandaloneTrace.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
