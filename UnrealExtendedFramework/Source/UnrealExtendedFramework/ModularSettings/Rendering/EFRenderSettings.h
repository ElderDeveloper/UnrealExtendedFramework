// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ModularSettings/Settings/EFModularSettingsBase.h"
#include "EFRenderSettings.generated.h"

class UEFModularSettingsSubsystem;

/** Device preferences. DisplayResolution is optional and never inferred from a render size. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFRenderRequest
{
	GENERATED_BODY()

	/** Native, Custom, Supersampling, Upscaling or Dynamic. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") FString Mode = TEXT("Native");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") FString Upscaler = TEXT("None");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") FString Preset = TEXT("SS150");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") FString AntiAliasing = TEXT("Project");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") float CustomPercentage = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") float TSRPercentage = 200.f / 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") float TargetFrameRate = 60.f;
	/** Zero keeps the output unchanged. An explicit size must be offered by the active display. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rendering") FIntPoint DisplayResolution = FIntPoint::ZeroValue;
};

USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFRenderStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Rendering") bool bManaged = false;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FString RequestedMode;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FString EffectiveMode;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FString RequestedUpscaler;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FString EffectiveUpscaler;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FString AntiAliasing;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FIntPoint OutputSize = FIntPoint::ZeroValue;
	/** The actual output is a verified display mode. Independent of render scale and device rules. */
	UPROPERTY(BlueprintReadOnly, Category="Rendering") bool bNativeOutputSupported = false;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FIntPoint EstimatedRenderSize = FIntPoint::ZeroValue;
	/** Zero when a vendor or dynamic controller owns the percentage. */
	UPROPERTY(BlueprintReadOnly, Category="Rendering") float RequestedPercentage = 0.f;
	/** CVar readback. It is not a measurement of a rendered frame. */
	UPROPERTY(BlueprintReadOnly, Category="Rendering") float ScreenPercentage = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") float PixelRatio = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") bool bHasMeasurement = false;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FIntPoint MeasuredRenderSize = FIntPoint::ZeroValue;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FIntPoint MeasuredOutputSize = FIntPoint::ZeroValue;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") bool bDynamicResolution = false;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") float TargetFrameRate = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FString Recommendation;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") float RecommendedPercentage = 100.f;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FIntPoint RecommendedRenderSize = FIntPoint::ZeroValue;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") bool bPreviewActive = false;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") float PreviewSecondsRemaining = 0.f;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") int32 PreviewId = 0;
	UPROPERTY(BlueprintReadOnly, Category="Rendering") FText Notice;
};

UCLASS(Blueprintable, EditInlineNew, DisplayName="Extended Rendering Mode")
class UNREALEXTENDEDFRAMEWORK_API UEFRenderingModeSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()
public:
	UEFRenderingModeSetting();
	virtual void Apply_Implementation() override;
	virtual bool IsOptionSupported(const FString& OptionValue) const override;
};

UCLASS(Blueprintable, EditInlineNew, DisplayName="Extended Supersampling Quality")
class UNREALEXTENDEDFRAMEWORK_API UEFSupersamplingSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()
public:
	UEFSupersamplingSetting();
	virtual void Apply_Implementation() override;
};

UCLASS(Blueprintable, EditInlineNew, DisplayName="Extended TSR Input Scale")
class UNREALEXTENDEDFRAMEWORK_API UEFRenderTSRScaleSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	UEFRenderTSRScaleSetting();
	virtual void Apply_Implementation() override;
};

UCLASS(Blueprintable, EditInlineNew, DisplayName="Extended Dynamic Resolution Target FPS")
class UNREALEXTENDEDFRAMEWORK_API UEFRenderTargetFPSSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()
public:
	UEFRenderTargetFPSSetting();
	virtual void Apply_Implementation() override;
};

UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFRenderSettingsLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static FEFRenderStatus GetRenderStatus(const UObject* WorldContextObject);

	/** Get the last committed options, excluding pending widget edits. */
	UFUNCTION(BlueprintPure, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static FEFRenderRequest GetRenderRequest(const UObject* WorldContextObject);

	/** Preview for 5-60 real seconds. Returns false without saving if the request cannot be applied. */
	UFUNCTION(BlueprintCallable, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static bool PreviewRenderSettings(const UObject* WorldContextObject, const FEFRenderRequest& Request, float TimeoutSeconds = 15.f);

	/** Selectable physical sizes on the active display. Borderless mode can only use the current output. */
	UFUNCTION(BlueprintCallable, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static TArray<FIntPoint> GetNativeResolutions(const UObject* WorldContextObject);

	/** Preview a supported output at 100% render scale without changing the monitor or window mode. */
	UFUNCTION(BlueprintCallable, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static bool PreviewNativeResolution(const UObject* WorldContextObject, FIntPoint Output, float TimeoutSeconds = 15.f);

	/** Keep output unchanged. For example request 3840x2160 while playing at 1920x1080. */
	UFUNCTION(BlueprintCallable, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static bool PreviewRenderResolution(const UObject* WorldContextObject, FIntPoint TargetRenderSize, float TimeoutSeconds = 15.f);

	UFUNCTION(BlueprintCallable, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static bool ConfirmRenderPreview(const UObject* WorldContextObject);

	UFUNCTION(BlueprintCallable, Category="Modular Settings|Rendering", meta=(WorldContext="WorldContextObject"))
	static bool CancelRenderPreview(const UObject* WorldContextObject);

	UFUNCTION(BlueprintPure, Category="Modular Settings|Rendering")
	static FIntPoint EstimateRenderSize(FIntPoint Output, float Percentage);

	// Shared path for existing graphics rows and the project opt-in.
	static void Install(UEFModularSettingsSubsystem& Settings, bool bEnable);
	static void Shutdown(UEFModularSettingsSubsystem& Settings);
	static bool IsManaged(const UEFModularSettingsSubsystem* Settings);
	/** A menu can guard Apply without probing hardware or creating a render session. */
	static bool HasActivePreview(const UEFModularSettingsSubsystem* Settings);
	static bool QueueApply(const UEFModularSettingsBase* Setting);
	static FString ActiveUpscaler(const UEFModularSettingsSubsystem* Settings);
	static bool SupportsTSR();
	static void VendorReady(UEFModularSettingsSubsystem* Settings, const FString& Name, bool bSuccess);
	static bool SetVendorPercentage(UEFModularSettingsSubsystem* Settings, float Percentage);
};
