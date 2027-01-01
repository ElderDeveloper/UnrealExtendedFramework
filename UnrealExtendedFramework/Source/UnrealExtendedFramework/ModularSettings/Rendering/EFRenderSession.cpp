// Copyright Moon Punch Games. All Rights Reserved.

#include "EFRenderSettings.h"
#include "ModularSettings/EFSettingCommits.h"
#include "EFDisplayPreview.h"
#include "EFRenderPolicy.h"
#include "EFRenderProbe.h"
#include "Engine/Engine.h"
#include "GameFramework/GameUserSettings.h"
#include "Libraries/Monitor/EFMonitorLibrary.h"
#include "ModularSettings/Settings/Examples/EFGraphicsSettings.h"
#include "Widgets/SWindow.h"
#include "Engine/GameInstance.h"
#include "ModularSettings/Settings/Examples/EFDisplaySettings.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "ModularSettings/EFModularSettingsSubsystem.h"
#include "ModularSettings/Settings/Examples/EFUpscalerSettings.h"
#include "RHI.h"
#include "UnrealClient.h"

#define LOCTEXT_NAMESPACE "EFRenderSession"

namespace EFRendering
{
	static constexpr const TCHAR* Screen = TEXT("r.ScreenPercentage");
	static constexpr const TCHAR* Secondary = TEXT("r.SecondaryScreenPercentage.GameViewport");
	static constexpr const TCHAR* Dynamic = TEXT("r.DynamicRes.OperationMode");
	static constexpr const TCHAR* Budget = TEXT("r.DynamicRes.FrameTimeBudget");
	static constexpr const TCHAR* AA = TEXT("r.AntiAliasingMethod");

	static UEFModularSettingsSubsystem* OwnerFor(const UObject* Context)
	{
		auto* World = Context && GEngine ? GEngine->GetWorldFromContextObject(Context, EGetWorldErrorMode::ReturnNull) : nullptr;
		auto* Game = World ? World->GetGameInstance() : nullptr;
		return Game ? Game->GetSubsystem<UEFModularSettingsSubsystem>() : nullptr;
	}

	static FIntPoint OutputSize(UEFModularSettingsSubsystem& Owner)
	{
		auto* Client = Owner.GetGameInstance()->GetGameViewportClient();
		return Client && Client->Viewport ? Client->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
	}

	static bool Ready()
	{
		const auto Phase = IPluginManager::Get().GetLastCompletedLoadingPhase();
		return GEngine && GEngine->IsInitialized() && Phase != ELoadingPhase::None && Phase >= ELoadingPhase::PostEngineInit;
	}

	static EDynamicResolutionStatus DynamicStatus()
	{
		if (!Ready() || GUsingNullRHI) return EDynamicResolutionStatus::Unsupported;
		FDynamicResolutionStateInfos Info;
		GEngine->GetDynamicResolutionCurrentStateInfos(Info);
		return Info.Status;
	}

	template<class T>
	static T* Get(const UEFModularSettingsSubsystem& Owner)
	{
		return Cast<T>(Owner.GetLocalSettingByTag(GetDefault<T>()->SettingTag));
	}

	// The engine's physical display APIs are process-wide. A PIE viewport or a viewport
	// belonging to another game instance must never resize that window.
	static bool CanResize(UEFModularSettingsSubsystem& Owner)
	{
#if PLATFORM_DESKTOP
		const auto* World = Owner.GetWorld();
		auto* Client = Owner.GetGameInstance()->GetGameViewportClient();
		const auto* User = GEngine ? GEngine->GetGameUserSettings() : nullptr;
		if (World && World->WorldType == EWorldType::Game && User && Client && Client == GEngine->GameViewport &&
			Client->Viewport && Client->GetWindow().IsValid())
		{
			const auto Mode = Client->GetWindow()->GetWindowMode();
			return (Mode == EWindowMode::Windowed || Mode == EWindowMode::Fullscreen) && User->GetFullscreenMode() == Mode;
		}
#endif
		return false;
	}

	static FString Committed(const UEFModularSettingsBase& Row)
	{
		return Row.IsDirty() ? Row.GetSavedValueAsString() : Row.GetValueAsString();
	}

	static FEFRenderRequest ReadRequest(const UEFModularSettingsSubsystem& Owner)
	{
		FEFRenderRequest R;
		if (const auto* Row = Get<UEFRenderingModeSetting>(Owner)) R.Mode = Committed(*Row);
		if (const auto* Row = Get<UEFUpscalerSelectSetting>(Owner)) R.Upscaler = Committed(*Row);
		if (const auto* Row = Get<UEFSupersamplingSetting>(Owner)) R.Preset = Committed(*Row);
		if (const auto* Row = Get<UEFAntiAliasingTypeSetting>(Owner)) R.AntiAliasing = Committed(*Row);
		if (const auto* Row = Get<UEFUpscalerResolutionScaleSetting>(Owner)) R.CustomPercentage = FCString::Atof(*Committed(*Row));
		if (const auto* Row = Get<UEFRenderTSRScaleSetting>(Owner)) R.TSRPercentage = FCString::Atof(*Committed(*Row));
		if (const auto* Row = Get<UEFRenderTargetFPSSetting>(Owner)) R.TargetFrameRate = FCString::Atof(*Committed(*Row));
		return R;
	}

	static EFRenderPolicy::FPlan Resolve(const FEFRenderRequest& Request)
	{
		const bool bAvailable = Request.Mode == TEXT("Upscaling") && UEFUpscalerSelectSetting::IsUpscalerAvailable(Request.Upscaler);
		const bool bDynamic = Request.Mode == TEXT("Dynamic") && DynamicStatus() != EDynamicResolutionStatus::Unsupported;
		return EFRenderPolicy::Resolve(Request, bAvailable, bDynamic, UEFRenderSettingsLibrary::SupportsTSR());
	}

	struct FChange
	{
		UEFModularSettingsBase* Row;
		FString Value;
	};

	// Validate the whole transaction before moving any row. A different panel's draft is never committed.
	static bool Changes(UEFModularSettingsSubsystem& Owner, const FEFRenderRequest& R, TArray<FChange>& Out)
	{
		if (Resolve(R).Reason != EFRenderPolicy::EReason::None) return false;
		auto Add = [&](UEFModularSettingsBase* Row, const FString& Value)
		{
			if (!Row || Row->HasUnappliedChange()) return false;
			if (Row->AreValuesEqual(Row->GetValueAsString(), Value)) return Row->Validate(Value);
			if (!Row->CanChangeTo(Value) || Row->HasUnappliedChange()) return false;
			Out.Add(FChange{Row, Value});
			return true;
		};
		if (!Add(Get<UEFRenderingModeSetting>(Owner), R.Mode)) return false;
		if (R.Mode == TEXT("Upscaling"))
		{
			if (!Add(Get<UEFUpscalerSelectSetting>(Owner), R.Upscaler)) return false;
			return R.Upscaler != TEXT("TSR") || Add(Get<UEFRenderTSRScaleSetting>(Owner), FString::SanitizeFloat(R.TSRPercentage));
		}
		if (!Add(Get<UEFAntiAliasingTypeSetting>(Owner), R.AntiAliasing)) return false;
		if (R.Mode == TEXT("Custom")) return Add(Get<UEFUpscalerResolutionScaleSetting>(Owner), FString::SanitizeFloat(R.CustomPercentage));
		if (R.Mode == TEXT("Supersampling")) return Add(Get<UEFSupersamplingSetting>(Owner), R.Preset);
		if (R.Mode == TEXT("Dynamic")) return Add(Get<UEFRenderTargetFPSSetting>(Owner), FString::SanitizeFloat(R.TargetFrameRate));
		return true;
	}

	static FText Reason(EFRenderPolicy::EReason Code)
	{
		switch (Code)
		{
		case EFRenderPolicy::EReason::UnsupportedUpscaler:
			return LOCTEXT("NoUpscaler", "No supported upscaler selected. Using the saved custom scale.");
		case EFRenderPolicy::EReason::UnsupportedDynamic:
			return LOCTEXT("NoDynamic", "Dynamic resolution is unavailable. Using native resolution.");
		case EFRenderPolicy::EReason::UnsupportedAA:
			return LOCTEXT("NoAA", "TSR is unavailable. Using the project anti-aliasing method.");
		case EFRenderPolicy::EReason::InvalidOptions:
			return LOCTEXT("Invalid", "Invalid render options. Using native resolution.");
		default: return FText::GetEmpty();
		}
	}
}

/** One session per game instance. The core ticker runs while paused and stops outside previews. */
struct FEFRenderSession
{
	explicit FEFRenderSession(UEFModularSettingsSubsystem& Owner)
		: Tag(*FString::Printf(TEXT("EFRender_%u"), Owner.GetUniqueID())) {}

	static FEFRenderSession& For(UEFModularSettingsSubsystem& Owner)
	{
		if (!Owner.RenderSession)
		{
			Owner.RenderSession = MakeShared<FEFRenderSession>(Owner);
			Owner.RenderSession->ResizeHandle = FViewport::ViewportResizedEvent.AddWeakLambda(&Owner,
				[WeakOwner = TWeakObjectPtr<UEFModularSettingsSubsystem>(&Owner)](FViewport* Viewport, uint32)
				{
					auto* Settings = WeakOwner.Get();
					if (!Settings || !Settings->RenderSession) return;
					const auto* Client = Settings->GetGameInstance()->GetGameViewportClient();
					if (!Client || Client->Viewport != Viewport) return;
					const auto& Session = Settings->RenderSession;
					Session->Probe.Reset();
					// A cancelled window change may finish resizing after its preview ticker stopped.
					if (Session->Plan.Mode == TEXT("Upscaling") && Session->Plan.Upscaler != TEXT("TSR"))
						Session->Schedule(*Settings);
				});
		}
		return *Owner.RenderSession;
	}

	FName Tag;
	struct FOverride
	{
		float Expected = 0.f;
		FString Before;
		EConsoleVariableFlags Priority = ECVF_SetByConstructor;
	};
	TMap<FString, FOverride> Overrides;
	EFRenderPolicy::FPlan Plan;
	FEFRenderRequest Current;
	FEFDisplayPreview Display;
	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle ResizeHandle;
	TWeakObjectPtr<UWorld> PreviewWorld;
	TWeakObjectPtr<UWorld> ProbeWorld;
	TSharedPtr<EFRenderProbe::FHandle, ESPMode::ThreadSafe> Probe;
	double Deadline = 0.0;
	int32 PreviewId = 0;
	bool bQueued = false;
	bool bApplied = false;
	bool bChanging = false;
	bool bOverrideBlocked = false;
	bool bVendorPending = false;
	bool bVendorRejected = false;
	FIntPoint VendorOutput = FIntPoint::ZeroValue;

	// Only the read-only status path caches enumeration. Never authorize a change from this cache.
	FIntPoint CheckedSize = FIntPoint::ZeroValue;
	double CheckAgain = 0.0;
	bool bSupported = false;
	FIntPoint NativeTarget = FIntPoint::ZeroValue;
	FString NativeOutput;
	double NextOutputCheck = 0.0;

	bool OutputStillCurrent(UEFModularSettingsSubsystem& Owner) const
	{
		if (Display.IsActive()) return Display.IsOutputCurrent();
		return NativeTarget == FIntPoint::ZeroValue ||
			(NativeTarget == EFRendering::OutputSize(Owner) && NativeOutput == UEFMonitorLibrary::GetCurrentOutputId());
	}

	bool Previewing() const { return Deadline > 0.0; }

	// PluginHighPriority supports tagged history. Releasing a tag uncovers the underlying project
	// value and preserves commands or other plugins which were applied in the meantime.
	void Release(const TCHAR* Name)
	{
		FOverride Saved;
		if (!Overrides.RemoveAndCopyValue(Name, Saved)) return;
		if (auto* Var = IConsoleManager::Get().FindConsoleVariable(Name))
		{
#if defined(UE_ALLOW_CVAR_HISTORY) && UE_ALLOW_CVAR_HISTORY
			Var->Unset(ECVF_SetByPluginHighPriority, Tag);
#else
			// Do not discard a newer console command when a build has no tagged history.
			if ((Var->GetFlags() & ECVF_SetByMask) == ECVF_SetByPluginHighPriority &&
				FMath::IsNearlyEqual(Var->GetFloat(), Saved.Expected, .001f))
			{
				Var->ClearFlags(ECVF_SetByMask);
				Var->Set(*Saved.Before, Saved.Priority);
			}
#endif
		}
	}

	bool MatchesOverrides() const
	{
		for (const auto& Entry : Overrides)
		{
			const auto* Var = IConsoleManager::Get().FindConsoleVariable(*Entry.Key);
			if (!Var || !FMath::IsNearlyEqual(Var->GetFloat(), Entry.Value.Expected, .001f)) return false;
		}
		return !bOverrideBlocked;
	}

	template<class T>
	bool Set(const TCHAR* Name, T Value)
	{
		auto* Var = IConsoleManager::Get().FindConsoleVariable(Name);
		if (!Var) return false;
		Release(Name);
		auto& Saved = Overrides.Add(Name);
		Saved.Expected = static_cast<float>(Value);
#if !defined(UE_ALLOW_CVAR_HISTORY) || !UE_ALLOW_CVAR_HISTORY
		Saved.Before = Var->GetString();
		Saved.Priority = static_cast<EConsoleVariableFlags>(Var->GetFlags() & ECVF_SetByMask);
#endif
		Var->Set(Value, ECVF_SetByPluginHighPriority, Tag);
		return FMath::IsNearlyEqual(Var->GetFloat(), static_cast<float>(Value), .001f);
	}

	void Apply(UEFModularSettingsSubsystem& Owner, const FEFRenderRequest& Request)
	{
		using namespace EFRendering;
		Current = Request;
		const auto PreviousUpscaler = Plan.Upscaler;
		Plan = Resolve(Current);
		const bool bVendor = Plan.Mode == TEXT("Upscaling") && Plan.Upscaler != TEXT("TSR");
		const bool bSwitch = !bApplied || PreviousUpscaler != Plan.Upscaler ||
			(bVendor && (bVendorRejected || VendorOutput != OutputSize(Owner)));
		bApplied = true;
		bOverrideBlocked = false;
		Probe.Reset();
		if (bSwitch)
		{
			Release(Screen);
			bVendorPending = bVendor;
			bVendorRejected = false;
			VendorOutput = OutputSize(Owner);
			if (auto* Selector = Get<UEFUpscalerSelectSetting>(Owner))
				Selector->ApplyEffectiveUpscaler(Plan.Upscaler);
		}

		// Keep a fixed percentage relative to the output pixels, independent of desktop DPI.
		if (Plan.Percentage > 0.f && IConsoleManager::Get().FindConsoleVariable(Secondary))
			bOverrideBlocked |= !Set(Secondary, 100.f);
		else Release(Secondary);
		if (Plan.BudgetMs > 0.f)
		{
			Release(Screen);
			bOverrideBlocked |= !Set(Budget, Plan.BudgetMs);
			bOverrideBlocked |= !Set(Dynamic, 2);
		}
		else
		{
			Release(Budget);
			if (IConsoleManager::Get().FindConsoleVariable(Dynamic))
				bOverrideBlocked |= !Set(Dynamic, 0);
			if (Plan.Percentage > 0.f) bOverrideBlocked |= !Set(Screen, Plan.Percentage);
		}
		if (Plan.AAMethod == INDEX_NONE) Release(AA);
		else bOverrideBlocked |= !Set(AA, Plan.AAMethod);
	}

	void EndPreview()
	{
		Deadline = 0.0;
		NativeTarget = FIntPoint::ZeroValue;
		NativeOutput = FString();
		PreviewWorld.Reset();
		Display.Cancel();
	}

	void Revert(UEFModularSettingsSubsystem& Owner)
	{
		EndPreview();
		bQueued = false;
		Apply(Owner, EFRendering::ReadRequest(Owner));
	}

	void Schedule(UEFModularSettingsSubsystem& Owner)
	{
		if (TickHandle.IsValid()) return;
		TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(&Owner,
			[WeakOwner = TWeakObjectPtr<UEFModularSettingsSubsystem>(&Owner)](float)
			{
				auto* Settings = WeakOwner.Get();
				if (!Settings || !Settings->RenderSession) return false;
				const auto Session = Settings->RenderSession;
				if (!EFRendering::Ready()) return true;
				const double Now = FPlatformTime::Seconds();
				bool bOutputChanged = false;
				if (Session->Previewing() && Now >= Session->NextOutputCheck)
				{
					Session->NextOutputCheck = Now + 0.25;
					bOutputChanged = !Session->OutputStillCurrent(*Settings);
				}
				if (Session->bQueued || (Session->Previewing() &&
					(Now >= Session->Deadline || bOutputChanged || !Session->PreviewWorld.IsValid() ||
					Settings->GetWorld() != Session->PreviewWorld.Get())))
					Session->Revert(*Settings);
				// DLSS Auto selects its input size for the actual output, after the asynchronous resize.
				if (Session->VendorOutput != EFRendering::OutputSize(*Settings) &&
					Session->Plan.Mode == TEXT("Upscaling") && Session->Plan.Upscaler != TEXT("TSR"))
					Session->Apply(*Settings, Session->Current);
				if (Session->Previewing() || Session->bQueued) return true;
				Session->TickHandle.Reset();
				return false;
			}));
	}
};

bool UEFRenderSettingsLibrary::QueueApply(const UEFModularSettingsBase* Setting)
{
	auto* Owner = Setting ? Setting->ModularSettingsSubsystem.Get() : nullptr;
	if (!IsManaged(Owner)) return false;
	if (IsRunningCommandlet() || IsRunningDedicatedServer() || GUsingNullRHI || !FApp::CanEverRender()) return true;
	auto& Session = FEFRenderSession::For(*Owner);
	Session.bQueued = true;
	Session.Schedule(*Owner);
	return true;
}

FString UEFRenderSettingsLibrary::ActiveUpscaler(const UEFModularSettingsSubsystem* Settings)
{
	return Settings && Settings->RenderSession ? Settings->RenderSession->Plan.Upscaler : TEXT("None");
}

void UEFRenderSettingsLibrary::VendorReady(UEFModularSettingsSubsystem* Settings, const FString& Name, bool bSuccess)
{
	if (!Settings || !Settings->RenderSession || Settings->RenderSession->Plan.Upscaler != Name) return;
	Settings->RenderSession->bVendorPending = false;
	Settings->RenderSession->bVendorRejected = !bSuccess;
}

bool UEFRenderSettingsLibrary::SetVendorPercentage(UEFModularSettingsSubsystem* Settings, float Percentage)
{
	if (!IsManaged(Settings)) return false;
	if (ActiveUpscaler(Settings) == TEXT("DLSS") && EFRenderPolicy::InRange(Percentage, 1.f, 100.f))
	{
		auto& Session = *Settings->RenderSession;
		Session.bOverrideBlocked |= !Session.Set(EFRendering::Screen, Percentage);
		VendorReady(Settings, TEXT("DLSS"), !Session.bOverrideBlocked);
	}
	else VendorReady(Settings, TEXT("DLSS"), false);
	return true;
}

void UEFRenderSettingsLibrary::Shutdown(UEFModularSettingsSubsystem& Settings)
{
	if (!Settings.RenderSession) return;
	auto Session = MoveTemp(Settings.RenderSession);
	FViewport::ViewportResizedEvent.Remove(Session->ResizeHandle);
	if (Session->TickHandle.IsValid()) FTSTicker::GetCoreTicker().RemoveTicker(Session->TickHandle);
	Session->EndPreview();
	TArray<FString> Keys;
	Session->Overrides.GetKeys(Keys);
	for (const auto& Key : Keys) Session->Release(*Key);
}

FEFRenderRequest UEFRenderSettingsLibrary::GetRenderRequest(const UObject* WorldContextObject)
{
	const auto* Owner = EFRendering::OwnerFor(WorldContextObject);
	return Owner ? EFRendering::ReadRequest(*Owner) : FEFRenderRequest();
}

TArray<FIntPoint> UEFRenderSettingsLibrary::GetNativeResolutions(const UObject* WorldContextObject)
{
	using namespace EFRendering;
	TArray<FIntPoint> Result;
	if (!IsInGameThread() || !Ready() || IsRunningCommandlet() || IsRunningDedicatedServer() ||
		GUsingNullRHI || !FApp::CanEverRender()) return Result;
	auto* Owner = OwnerFor(WorldContextObject);
	if (!IsManaged(Owner) || !EFRenderMath::IsValidSize(OutputSize(*Owner)) ||
		Owner->GetGameInstance()->GetGameViewportClient() != GEngine->GameViewport) return Result;
	const auto* Mode = Get<UEFRenderingModeSetting>(*Owner);
	const auto* Row = Get<UEFResolutionSetting>(*Owner);
	const auto* Method = Get<UEFAntiAliasingTypeSetting>(*Owner);
	if (!Mode || !Mode->IsVisibleOnThisDevice() || Mode->HasUnappliedChange() || !Mode->Validate(TEXT("Native")) ||
		(!Mode->IsEditableOnThisDevice() && Mode->GetValueAsString() != TEXT("Native")) ||
		!Row || !Row->IsVisibleOnThisDevice() || Row->HasUnappliedChange() ||
		!Method || Method->HasUnappliedChange() || !Method->Validate(Method->GetValueAsString())) return Result;

	const auto* Display = Owner->GetLocalSettingByTag(FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMode"), false));
	const auto* Monitor = Owner->GetLocalSettingByTag(FGameplayTag::RequestGameplayTag(TEXT("Settings.Display.DisplayMonitor"), false));
	const auto* Move = Cast<UEFDisplayMonitorSetting>(Monitor);
	if ((Display && Display->HasUnappliedChange()) || (Monitor && Monitor->HasUnappliedChange()) ||
		(Move && Move->IsMovingWindow()) || UEFMonitorLibrary::GetCurrentOutputId().IsEmpty()) return Result;

	const FIntPoint Current = OutputSize(*Owner);
	const bool bResize = CanResize(*Owner) && Row->IsEditableOnThisDevice();
	const auto Supported = UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions();
	if (bResize && GEngine->GetGameUserSettings()->GetFullscreenMode() == EWindowMode::Fullscreen &&
		!Supported.Contains(Current)) return Result; // Exclusive previews need a valid rollback mode too.
	for (const FIntPoint& Size : Supported)
	{
		if (!bResize && Size != Current) continue;
		const FString Value = FString::Printf(TEXT("%dx%d"), Size.X, Size.Y);
		// Read device masks without calling RefreshNow here. A query must not commit a held save.
		if (!Row->IsOptionOffered(Value) || Row->IsOptionLocked(Value)) continue;
		if (!Row->IsEditableOnThisDevice() && Row->GetValueAsString() != Value) continue;
		Result.Add(Size);
	}
	return Result;
}

bool UEFRenderSettingsLibrary::PreviewNativeResolution(const UObject* WorldContextObject, FIntPoint Output, float TimeoutSeconds)
{
	auto* Owner = EFRendering::OwnerFor(WorldContextObject);
	if (!IsManaged(Owner) || !EFRenderMath::IsValidSize(Output)) return false;
	auto Request = EFRendering::ReadRequest(*Owner);
	Request.Mode = TEXT("Native");
	const auto* Row = EFRendering::Get<UEFResolutionSetting>(*Owner);
	// A fixed-size surface can still return to 1:1 rendering at its verified current size.
	if (Output != EFRendering::OutputSize(*Owner) ||
		(Row && Row->IsEditableOnThisDevice() && EFRendering::CanResize(*Owner)))
		Request.DisplayResolution = Output;
	return PreviewRenderSettings(WorldContextObject, Request, TimeoutSeconds);
}

bool UEFRenderSettingsLibrary::PreviewRenderSettings(const UObject* WorldContextObject, const FEFRenderRequest& Request, float TimeoutSeconds)
{
	using namespace EFRendering;
	auto* Owner = OwnerFor(WorldContextObject);
	if (!IsManaged(Owner) || !Ready() || IsRunningDedicatedServer() || GUsingNullRHI || IsRunningCommandlet() ||
		!FApp::CanEverRender() || !FMath::IsFinite(TimeoutSeconds) || !EFRenderMath::IsValidSize(OutputSize(*Owner))) return false;

	auto& Session = FEFRenderSession::For(*Owner);
	if (Session.bChanging || Session.Previewing()) return false;
	TGuardValue<bool> Guard(Session.bChanging, true);
	TArray<EFRendering::FChange> ChangesToApply;
	if (!Changes(*Owner, Request, ChangesToApply)) return false;
	const bool bNative = Request.Mode == TEXT("Native");
	const FIntPoint Target = Request.DisplayResolution == FIntPoint::ZeroValue ? OutputSize(*Owner) : Request.DisplayResolution;
	if (bNative && !GetNativeResolutions(WorldContextObject).Contains(Target)) return false;
	if (Request.DisplayResolution != FIntPoint::ZeroValue && !Session.Display.Begin(*Owner, Request.DisplayResolution))
		return false;

	Session.NativeTarget = bNative ? Target : FIntPoint::ZeroValue;
	Session.NativeOutput = bNative ? UEFMonitorLibrary::GetCurrentOutputId() : FString();
	Session.NextOutputCheck = 0.0;
	Session.CheckAgain = 0.0;
	Session.bQueued = false;
	Session.PreviewWorld = Owner->GetWorld();
	Session.PreviewId = Session.PreviewId == MAX_int32 ? 1 : Session.PreviewId + 1;
	Session.Deadline = FPlatformTime::Seconds() + FMath::Clamp(TimeoutSeconds, 5.f, 60.f);
	Session.Apply(*Owner, Request);
	if (Session.bOverrideBlocked)
	{
		Session.Revert(*Owner);
		return false;
	}
	Session.Schedule(*Owner);
	return true;
}

bool UEFRenderSettingsLibrary::PreviewRenderResolution(const UObject* WorldContextObject, FIntPoint TargetRenderSize, float TimeoutSeconds)
{
	auto* Owner = EFRendering::OwnerFor(WorldContextObject);
	if (!IsManaged(Owner)) return false;
	const FIntPoint Output = EFRendering::OutputSize(*Owner);
	const float Percentage = EFRenderMath::PercentageForTarget(Output, TargetRenderSize);
	if (Percentage <= 0.f) return false;

	auto Request = EFRendering::ReadRequest(*Owner);
	Request.Mode = Output == TargetRenderSize && GetNativeResolutions(WorldContextObject).Contains(Output)
		? TEXT("Native") : TEXT("Custom");
	Request.CustomPercentage = Percentage;
	for (const auto& Preset : EFRenderMath::Presets)
	{
		if (EFRenderMath::ScaledSize(Output, Preset.Percentage) != TargetRenderSize) continue;
		Request.Mode = TEXT("Supersampling");
		Request.Preset = Preset.Name;
		break;
	}
	return PreviewRenderSettings(WorldContextObject, Request, TimeoutSeconds);
}

bool UEFRenderSettingsLibrary::HasActivePreview(const UEFModularSettingsSubsystem* Settings)
{
	return Settings && Settings->RenderSession && Settings->RenderSession->Previewing();
}

bool UEFRenderSettingsLibrary::CancelRenderPreview(const UObject* WorldContextObject)
{
	auto* Owner = EFRendering::OwnerFor(WorldContextObject);
	if (!Owner || !Owner->RenderSession || !Owner->RenderSession->Previewing() || Owner->RenderSession->bChanging) return false;
	Owner->RenderSession->Revert(*Owner);
	return true;
}

bool UEFRenderSettingsLibrary::ConfirmRenderPreview(const UObject* WorldContextObject)
{
	using namespace EFRendering;
	auto* Owner = OwnerFor(WorldContextObject);
	if (!Owner || !Owner->RenderSession) return false;
	const auto Session = Owner->RenderSession;
	if (!Session->Previewing() || Session->bChanging) return false;
	TGuardValue<bool> Guard(Session->bChanging, true);
	TArray<EFRendering::FChange> ChangesToApply;
	if (Session->bQueued || !Session->MatchesOverrides() || FPlatformTime::Seconds() >= Session->Deadline ||
		!Session->PreviewWorld.IsValid() || Session->PreviewWorld.Get() != Owner->GetWorld() ||
		!Session->OutputStillCurrent(*Owner) ||
		(Session->NativeTarget != FIntPoint::ZeroValue && !GetNativeResolutions(WorldContextObject).Contains(Session->NativeTarget)) ||
		!Changes(*Owner, Session->Current, ChangesToApply))
	{
		Session->Revert(*Owner);
		return false;
	}
	// A window resize may still be in flight. Leave the timeout armed and allow a retry.
	if (Session->bVendorPending || Session->bVendorRejected || !Session->Display.CanConfirm(*Owner)) return false;
	if (Session->Plan.Mode == TEXT("Upscaling") && Session->Plan.Upscaler != TEXT("TSR") &&
		Session->VendorOutput != OutputSize(*Owner))
	{
		Session->Apply(*Owner, Session->Current);
		return false;
	}

	FEFSettingCommits Commits;
	if (Session->Display.IsActive()) Commits.Track(Get<UEFResolutionSetting>(*Owner));
	for (const auto& Change : ChangesToApply) Commits.Track(Change.Row);
	int32 Attempted = 0;
	for (const auto& Change : ChangesToApply)
	{
		++Attempted;
		if (!Change.Row->RequestChange(Change.Value) ||
			!Change.Row->AreValuesEqual(Change.Row->GetValueAsString(), Change.Value))
		{
			for (int32 I = Attempted - 1; I >= 0; --I) ChangesToApply[I].Row->RevertToSavedValue();
			Session->Revert(*Owner);
			return false;
		}
	}
	auto* ChangedResolution = Session->Display.Confirm(*Owner);
	if (Session->Display.IsActive())
	{
		for (const auto& Change : ChangesToApply) Change.Row->RevertToSavedValue();
		Session->Revert(*Owner);
		return false;
	}
	for (const auto& Change : ChangesToApply) Change.Row->SaveCurrentValue();
	Session->EndPreview();
	Session->Current = ReadRequest(*Owner);
	Owner->SaveConfirmedToDiskAsync();
	// Listeners may inspect or revert pending settings. Publish only once every row is committed.
	if (ChangedResolution) Owner->OnSettingsChanged.Broadcast(ChangedResolution);
	for (const auto& Change : ChangesToApply) Owner->OnSettingsChanged.Broadcast(Change.Row);
	Commits.Publish(Owner);
	return true;
}

FEFRenderStatus UEFRenderSettingsLibrary::GetRenderStatus(const UObject* WorldContextObject)
{
	using namespace EFRendering;
	FEFRenderStatus Status;
	auto* Owner = OwnerFor(WorldContextObject);
	if (!Owner) return Status;
	auto& Session = FEFRenderSession::For(*Owner);
	Status.bManaged = IsManaged(Owner);
	Status.OutputSize = OutputSize(*Owner);
	const double Now = FPlatformTime::Seconds();
	if (Now >= Session.CheckAgain || Session.CheckedSize != Status.OutputSize)
	{
		Session.CheckedSize = Status.OutputSize;
		Session.CheckAgain = Now + 1.0;
		Session.bSupported = GEngine && Owner->GetGameInstance()->GetGameViewportClient() == GEngine->GameViewport &&
			EFRenderMath::IsValidSize(Status.OutputSize) &&
			!UEFMonitorLibrary::GetCurrentOutputId().IsEmpty() &&
			UEFMonitorLibrary::GetCurrentMonitorSupportedResolutions().Contains(Status.OutputSize);
	}
	Status.bNativeOutputSupported = Session.bSupported;
	const FEFRenderRequest Request = Session.bApplied ? Session.Current : ReadRequest(*Owner);
	Status.RequestedMode = Status.bManaged ? Request.Mode : TEXT("Legacy");
	Status.RequestedUpscaler = Request.Upscaler;
	Status.EffectiveMode = Session.bApplied ? Session.Plan.Mode : Status.bManaged ? TEXT("Pending") : TEXT("Legacy");
	// A manually resized window can be drawn at 100% without being a display mode.
	if (Status.EffectiveMode == TEXT("Native") && !Status.bNativeOutputSupported) Status.EffectiveMode = TEXT("Custom");
	Status.EffectiveUpscaler = Session.bApplied ? Session.Plan.Upscaler : TEXT("None");
	Status.TargetFrameRate = Request.TargetFrameRate;
	Status.bPreviewActive = Session.Previewing();
	Status.PreviewId = Status.bPreviewActive ? Session.PreviewId : 0;
	if (Status.bPreviewActive)
		Status.PreviewSecondsRemaining = static_cast<float>(FMath::Max(0.0, Session.Deadline - FPlatformTime::Seconds()));

	if (!Status.bManaged && Ready() && UEFUpscalerSelectSetting::IsUpscalerAvailable(Request.Upscaler))
	{
		Status.EffectiveUpscaler = Request.Upscaler;
	}
	const auto State = DynamicStatus();
	Status.bDynamicResolution = State == EDynamicResolutionStatus::Enabled || State == EDynamicResolutionStatus::DebugForceEnabled;
	if (const auto* CVar = IConsoleManager::Get().FindConsoleVariable(Screen))
		Status.ScreenPercentage = CVar->GetFloat();
	if (const auto* CVar = IConsoleManager::Get().FindConsoleVariable(AA))
	{
		static const TCHAR* Methods[] = {TEXT("None"), TEXT("FXAA"), TEXT("TAA"), TEXT("MSAA"), TEXT("TSR"), TEXT("SMAA")};
		const int32 Index = CVar->GetInt();
		Status.AntiAliasing = Index >= 0 && Index < static_cast<int32>(UE_ARRAY_COUNT(Methods)) ? Methods[Index] : TEXT("Unknown");
	}

	Status.RequestedPercentage = Session.bApplied ? Session.Plan.Percentage : 0.f;
	const float Estimate = Status.bDynamicResolution || Session.Plan.BudgetMs > 0.f ? 0.f :
		(Status.RequestedPercentage > 0.f ? Status.RequestedPercentage : Status.ScreenPercentage);
	Status.EstimatedRenderSize = EFRenderMath::ScaledSize(Status.OutputSize, Estimate);
	Status.PixelRatio = EFRenderMath::PixelRatio(Status.EstimatedRenderSize, Status.OutputSize);
	const int32 VideoMB = static_cast<int32>(FMath::Clamp<int64>(Owner->GetDeviceHardware().VideoMemoryMB, 0, MAX_int32));
	Status.RecommendedPercentage = EFRenderMath::RecommendPercentage(Status.OutputSize, VideoMB);
	Status.RecommendedRenderSize = EFRenderMath::ScaledSize(Status.OutputSize, Status.RecommendedPercentage);
	Status.Recommendation = VideoMB > 0 ? FString::Printf(TEXT("%d MiB VRAM"), VideoMB) : TEXT("VRAM unknown");

	if (auto* World = Owner->GetWorld())
	{
		if (!Session.Probe || Session.ProbeWorld.Get() != World)
		{
			Session.ProbeWorld = World;
			Session.Probe = EFRenderProbe::Start(World);
		}
		Status.bHasMeasurement = EFRenderProbe::Read(Session.Probe, Status.MeasuredRenderSize, Status.MeasuredOutputSize);
	}
	Status.Notice = Reason(Session.Plan.Reason);
	if (!Status.bManaged)
		Status.Notice = LOCTEXT("Legacy", "Render management is off. Enable it under Extended Settings to use render modes.");
	else if (Session.bVendorRejected)
		Status.Notice = LOCTEXT("Rejected", "The upscaler rejected this quality mode. Select another mode.");
	else if (Session.bVendorPending)
		Status.Notice = LOCTEXT("PendingVendor", "Waiting for upscaler quality settings.");
	else if (!Session.MatchesOverrides() || (Status.RequestedPercentage > 0.f &&
		!FMath::IsNearlyEqual(Status.RequestedPercentage, Status.ScreenPercentage, .01f)))
		Status.Notice = LOCTEXT("Override", "A renderer setting is missing or overridden. Check console and platform overrides.");
	else if (Session.Plan.BudgetMs > 0.f && !Status.bDynamicResolution)
		Status.Notice = LOCTEXT("DynamicInactive", "Dynamic resolution is requested but currently paused or inactive.");
	return Status;
}

#undef LOCTEXT_NAMESPACE

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFRenderRowsTest, "UnrealExtendedFramework.Rendering.ModularRows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FEFRenderRowsTest::RunTest(const FString&)
{
	using namespace EFRendering;
	auto* Owner = NewObject<UEFModularSettingsSubsystem>(NewObject<UGameInstance>());
	auto* Scale = NewObject<UEFUpscalerResolutionScaleSetting>(Owner);
	Scale->Value = Scale->DefaultValue = 83.f;
	Owner->RegisterSetting(Scale);
	auto* Method = NewObject<UEFAntiAliasingTypeSetting>(Owner);
	Method->SetValueFromString(TEXT("TAA"));
	Method->SaveCurrentValue();
	Owner->RegisterSetting(Method);
	UEFRenderSettingsLibrary::Install(*Owner, false);
	TestFalse(TEXT("Legacy containers do not opt in automatically"), UEFRenderSettingsLibrary::IsManaged(Owner));
	UEFRenderSettingsLibrary::Install(*Owner, true);
	auto* Preset = Get<UEFSupersamplingSetting>(*Owner);
	auto* Mode = Get<UEFRenderingModeSetting>(*Owner);
	auto* Selector = Get<UEFUpscalerSelectSetting>(*Owner);
	if (!TestTrue(TEXT("Modes, presets and upscaler registered together"), Preset && Mode && Selector)) return false;
	auto* Output = Get<UEFResolutionSetting>(*Owner);
	if (!TestTrue(TEXT("Render controls mirror the existing output if no project row was authored"), Output && !Output->IsPersisted())) return false;
	Output->ReplaceOutputModes({FIntPoint(1280, 720), FIntPoint(1920, 1080)}, TEXT("3840x2160"));
	TestTrue(TEXT("A 4K config cannot introduce 4K on a 1080p output"), Output->Values.Num() == 2 &&
		!Output->Values.Contains(TEXT("3840x2160")) && !Output->CanApplyLoadedValue(TEXT("3840x2160")));
	Output->ReplaceOutputModes({FIntPoint(3840, 2160)}, TEXT("3840x2160"));
	TestTrue(TEXT("A verified 4K output can be selected"), Output->GetValueAsString() == TEXT("3840x2160"));
	Output->ReplaceOutputModes({FIntPoint(1280, 720), FIntPoint(1920, 1080)}, TEXT("1920x1080"));
	TestTrue(TEXT("Moving to a 1080p screen drops the stale 4K choice"), !Output->Values.Contains(TEXT("3840x2160")) &&
		Output->GetValueAsString() == TEXT("1920x1080") && Output->DisplayNames.Num() == 2);
	const TArray<FIntPoint> Modes{FIntPoint(1280, 720), FIntPoint(1920, 1080)};
	Output->SaveCurrentValue();
	Output->ReplaceOutputModes(Modes, TEXT("1280x720"));
	TestTrue(TEXT("The automatic row follows an external GameUserSettings change even when the old mode is still offered"),
		Output->GetValueAsString() == TEXT("1280x720") && Output->GetSavedValueAsString() == TEXT("1280x720") && !Output->IsDirty());
	Output->SetValueFromString(TEXT("1920x1080"));
	Output->ReplaceOutputModes(Modes, TEXT("1280x720"));
	TestTrue(TEXT("Refreshing output modes preserves an explicit draft"),
		Output->GetValueAsString() == TEXT("1920x1080") && Output->HasUnappliedChange());
	Output->SaveCurrentValue();
	Output->ReplaceOutputModes(Modes, TEXT("1234x789"));
	TestTrue(TEXT("A custom window size cannot silently reselect the previous output"),
		Output->SelectedIndex == INDEX_NONE && Output->GetSavedValueAsString().IsEmpty());
	Output->ReplaceOutputModes({}, TEXT("1920x1080"));
	TestTrue(TEXT("Missing hardware never creates an assumed mode"), Output->Values.Num() == 0 &&
		Output->SelectedIndex == INDEX_NONE && Output->DisplayNames.Num() == 0);
	const int32 Count = Selector->Values.Num();
	UEFRenderSettingsLibrary::Install(*Owner, true);
	TestTrue(TEXT("TSR added only once"), Selector->Values.Num() == Count && Selector->Values.Contains(TEXT("TSR")));
	TestTrue(TEXT("Reuse authored display and manual rows"), Method == Get<UEFAntiAliasingTypeSetting>(*Owner) &&
		Scale == Get<UEFUpscalerResolutionScaleSetting>(*Owner) && Scale->Value == 83.f);
	TestTrue(TEXT("Manual percentage displayed as a percentage"), Scale->DisplayMin == 25.f && Scale->DisplayMax == 200.f);
	TestTrue(TEXT("Modes follow the device"), Mode->Scope == EEFSettingScope::Device && Preset->Scope == EEFSettingScope::Device);

	auto Request = ReadRequest(*Owner);
	TestTrue(TEXT("No change to the display on a render-only request"), Request.DisplayResolution == FIntPoint::ZeroValue);
	Request.Mode = TEXT("Supersampling");
	Request.Preset = TEXT("SS200");
	TArray<EFRendering::FChange> Edits;
	TestTrue(TEXT("4K preset only needs mode and preset"), Changes(*Owner, Request, Edits) && Edits.Num() == 2);
	TestTrue(TEXT("Validation is non-mutating"), Mode->GetValueAsString() == TEXT("Native") && !Preset->IsDirty());
	Edits.Reset();
	Preset->SetLockedOptions({TEXT("SS200")});
	TestFalse(TEXT("A locked preset cannot be previewed"), Changes(*Owner, Request, Edits));
	Preset->SetLockedOptions({});
	Preset->SaveCurrentValue();
	Preset->SetValueFromString(TEXT("SS125"));
	Edits.Reset();
	TestFalse(TEXT("Preview cannot overwrite a pending edit"), Changes(*Owner, Request, Edits));
	TestEqual(TEXT("Read committed preset during a draft"), ReadRequest(*Owner).Preset, FString(TEXT("SS150")));
	Preset->SetValueFromString(TEXT("SS150"));
	Edits.Reset();
	TestTrue(TEXT("Returning to the saved preset clears the pending change"), Changes(*Owner, Request, Edits) && Edits.Num() == 2);
	Request.Preset = TEXT("SS150");
	Preset->SetLockedOptions({TEXT("SS150")});
	Edits.Reset();
	TestFalse(TEXT("Switching modes cannot activate a locked preset already stored in the row"), Changes(*Owner, Request, Edits));
	return true;
}
#endif
