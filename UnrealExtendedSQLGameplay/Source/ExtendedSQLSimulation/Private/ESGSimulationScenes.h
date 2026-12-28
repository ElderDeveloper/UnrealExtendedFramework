// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGSimulationState.h"

namespace ESG::Simulation
{
	/** Begin a scene. Roles holds the candidates of each role, Cast describes them. Everything else comes from the arguments. */
	bool StartScene(FContext& C, const FRow& A, FString& Refusal);
	/** End a scene once: free the people, run its steps and tell whoever started it. */
	bool ResolveScene(FContext& C, const FString& Scene, const TCHAR* State, const FString& Reason = {}, const TArray<FValue>* Actions = nullptr);
	/** Go on with the program of a scene as far as it gets at the current tick. */
	bool AdvanceScene(FContext& C, const FString& Scene);
	/** The same for a caller whose own work must not depend on it. A step that is refused stops only its scene. */
	void MoveOn(FContext& C, const FString& Scene);
	/** The next tick at which a scene has something to do, its deadline included. -1 when it is not open. */
	int64 SceneDue(const FRow& Scene, bool& bDeadline);
	/** A reservation of this scene is gone. */
	void LosePlace(FContext& C, const FString& Scene, const FString& Ticket, const TCHAR* State);
	/** Somebody has gone for good. The roles stay open for a replacement until the deadline. */
	void LeaveScenes(FContext& C, const FString& Member);
	bool RegisterScenes();

	/** The name of everything that happens in a scene by chance. */
	inline FString FateOfScene(const FString& Scene, const FRow& S) { return FString::Printf(TEXT("sim|scene|%s|%lld"), *Scene, Int(S, TEXT("started_at"))); }
	/** Every role that a program needs. */
	TSet<FString> RolesOf(const TArray<FValue>& Program);

	/** The steps of a scene, its own or those of its definition. */
	const TArray<FValue>& ProgramOf(const FRow& Root, const FRow& Scene);
	void BeginProgram(FContext& C, const FString& Scene);
	/** Hold or release every step that needs this role. */
	void PauseRole(FContext& C, const FString& Scene, const FString& Role, bool bPause);
	/** Count a signal for a wait of the program. Empty Wait stands for the only open one of this role. */
	bool SignalProgram(FContext& C, const FString& Scene, const FString& Wait, const FString& Role, const FString& Member);

	/** A scene of a happening has ended. */
	void HappeningEnded(FContext& C, const FString& Scene, const FRow& Record);
	int64 HappeningDue(const FRow& Happening);
	bool SettleHappening(FContext& C, const FString& Happening);
	bool StopHappening(FContext& C, const FString& Happening);
	/** Give a running happening the newest version of its definition. */
	bool AdoptHappening(FContext& C, const FString& Happening);
	/** Stop the trigger of a happening that waits for an event, and start it again under its present name. */
	bool StopTrigger(FContext& C, const FString& Happening);
	bool RestartTrigger(FContext& C, const FString& Happening);
	bool RegisterHappenings();
}
