// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "EFRenderMath.h"
#include "EFRenderSettings.h"

namespace EFRenderPolicy
{
	enum class EReason : uint8 { None, UnsupportedUpscaler, UnsupportedDynamic, InvalidOptions, UnsupportedAA };

	struct FPlan
	{
		FString Mode = TEXT("Native");
		FString Upscaler = TEXT("None");
		float Percentage = 100.f;
		float BudgetMs = 0.f;
		int32 AAMethod = INDEX_NONE;
		EReason Reason = EReason::None;
	};

	inline bool InRange(float Value, float Min, float Max)
	{
		return FMath::IsFinite(Value) && Value >= Min && Value <= Max;
	}

	inline FPlan Resolve(const FEFRenderRequest& Request, bool bUpscalerAvailable, bool bDynamicSupported, bool bTSRSupported)
	{
		FPlan Plan;
		Plan.Mode = Request.Mode;
		if (Request.Mode == TEXT("Custom"))
		{
			Plan.Percentage = Request.CustomPercentage;
		}
		else if (Request.Mode == TEXT("Supersampling"))
		{
			Plan.Percentage = EFRenderMath::SupersamplingPercentage(FName(*Request.Preset));
			if (Plan.Percentage <= 100.f) Plan.Reason = EReason::InvalidOptions;
		}
		else if (Request.Mode == TEXT("Upscaling"))
		{
			if (!bUpscalerAvailable || Request.Upscaler == TEXT("None") ||
				(Request.Upscaler == TEXT("TSR") && !bTSRSupported))
			{
				Plan.Mode = TEXT("Custom");
				Plan.Percentage = Request.CustomPercentage;
				Plan.Reason = EReason::UnsupportedUpscaler;
			}
			else if (Request.Upscaler == TEXT("TSR") && InRange(Request.TSRPercentage, 25.f, 100.f))
			{
				Plan.Upscaler = Request.Upscaler;
				Plan.AAMethod = 4;
				Plan.Percentage = Request.TSRPercentage;
				return Plan;
			}
			else if (Request.Upscaler == TEXT("DLSS") || Request.Upscaler == TEXT("FSR") || Request.Upscaler == TEXT("XeSS"))
			{
				Plan.Upscaler = Request.Upscaler;
				Plan.Percentage = 0.f; // The vendor quality setting owns it.
				return Plan;
			}
			else Plan.Reason = EReason::InvalidOptions;
		}
		else if (Request.Mode == TEXT("Dynamic"))
		{
			if (!bDynamicSupported)
			{
				Plan.Mode = TEXT("Native");
				Plan.Reason = EReason::UnsupportedDynamic;
			}
			else if (InRange(Request.TargetFrameRate, 30.f, 240.f))
			{
				Plan.Percentage = 0.f;
				Plan.BudgetMs = 1000.f / Request.TargetFrameRate;
			}
			else Plan.Reason = EReason::InvalidOptions;
		}
		else if (Request.Mode != TEXT("Native")) Plan.Reason = EReason::InvalidOptions;

		if (Request.AntiAliasing == TEXT("None")) Plan.AAMethod = 0;
		else if (Request.AntiAliasing == TEXT("FXAA")) Plan.AAMethod = 1;
		else if (Request.AntiAliasing == TEXT("TAA")) Plan.AAMethod = 2;
		else if (Request.AntiAliasing == TEXT("MSAA")) Plan.AAMethod = 3;
		else if (Request.AntiAliasing == TEXT("SMAA")) Plan.AAMethod = 5;
		else if (Request.AntiAliasing == TEXT("TSR"))
		{
			if (bTSRSupported) Plan.AAMethod = 4;
			else if (Plan.Reason == EReason::None) Plan.Reason = EReason::UnsupportedAA;
		}
		else if (Request.AntiAliasing != TEXT("Project")) Plan.Reason = EReason::InvalidOptions;

		if (Plan.Reason == EReason::InvalidOptions || (!Plan.BudgetMs && !InRange(Plan.Percentage, 25.f, 200.f)))
		{
			Plan = FPlan();
			Plan.Reason = EReason::InvalidOptions;
		}
		return Plan;
	}
}
