// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

class FJsonObject;

/** Pure native code for effect programs. Register it in StartupModule, before a world opens, and remove it in
 * ShutdownModule. Equal inputs must always give equal results, also in a later release with the same version.
 * Never touch the engine, a clock or a random number. A worker may be the caller. */
namespace ESG::Effects
{
	/** Fill Out with exactly the declared outputs. False means that the result is unknown. */
	using FFunction = bool (*)(const FJsonObject& With, const FJsonObject& Settings, FJsonObject& Out);

	/** An amount or a condition uses it with {"call":"strike","version":1,"with":{...},"settings":{...},"out":"damage"}.
	 * Outputs are names with their type: "damage:number award:whole". */
	EXTENDEDSQLEFFECTS_API bool RegisterFunction(const FString& Name, int32 Version, FFunction Function, const TCHAR* Outputs);
	EXTENDEDSQLEFFECTS_API void UnregisterFunction(const FString& Name, int32 Version, FFunction Function);

	/** A part of an effect with a memory of its own, for example a combo counter. A definition lists it under
	 * components. Amounts and conditions read its numbers with {"component":"combo","out":"hits"}. */
	struct FComponent
	{
		int32 Version = 1;
		/** False refuses the settings of a definition. */
		bool (*Check)(const FJsonObject& Settings) = nullptr;
		/** Called at every moment of the effect, before its reactions are chosen. Occasion holds moment, level, copies,
		 * stacks and ordinal, for a blow also hit, for a tick also changes. Change nothing but State. */
		void (*Step)(const FJsonObject& Settings, const FJsonObject& Occasion, FJsonObject& State) = nullptr;
		/** Bring a state of an earlier version up to date. False leaves it at rest, its numbers are unknown until then. */
		bool (*Migrate)(int32 From, FJsonObject& State) = nullptr;
	};
	EXTENDEDSQLEFFECTS_API bool RegisterComponent(const FString& Name, const FComponent& Component);
	EXTENDEDSQLEFFECTS_API void UnregisterComponent(const FString& Name);
}
