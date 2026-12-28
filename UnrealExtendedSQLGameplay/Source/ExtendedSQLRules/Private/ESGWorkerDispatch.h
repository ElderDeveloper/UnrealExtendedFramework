// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

namespace ESG
{
	enum class EArgument : uint8 { Id, Ids, Text, Int, Count, Number, Bool, Object, Array, Steps, Condition, Any, Choice };
	struct FArgument
	{
		FString Name;
		EArgument Kind = EArgument::Any;
		TArray<FString> Choices;
		bool bOptional = false;
	};
	struct FProvider
	{
		FString Owner;
		FESGContext::FHandler Handler;
		TArray<FArgument> Arguments, Outputs;
		/** False for a provider that declares nothing. Its calls are checked by the handler alone. */
		bool bDeclared = false, bOpen = false;
		/** A condition may ask it. A live answer can change with time or place alone, without a commit. */
		bool bQuestion = false, bLive = false;
		/** Made for the eyes of the player who asks. */
		bool bView = false;
		/** The plan of a guest is always refused, now and later. */
		bool bHost = false;
	};

	namespace Arguments
	{
		bool Parse(const FString& Text, FProvider& Out);
		/** Empty, or the reason for the first present value of a wrong type or missing required value. */
		FString Mismatch(const FProvider& Provider, const FJsonObject& Args);
		/** Empty, or the first declared output that a successful call left out or gave another type. For development. */
		FString BadOutput(const FProvider& Provider, const FJsonObject& Output);
		/** Check names of operations and arguments in every arm. Where receives the place of the first mistake. */
		FString Check(const FESGContext& C, const FJsonObject& Plan, FString& Where);
	}

	/** Per-request copy of a closed set of pure handlers. Never read the live
	 * provider registry or invoke host extensions from a worker. */
	struct FWorkerDispatch
	{
		TMap<FString,FProvider> Handlers;
		TMap<FString,FESGFollowUp> FollowUps;
		bool bUnsupported = false;
		bool Capture(const TCHAR* Action, const TCHAR* Owner);
	};
}
