// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "EFInputPreferencesSubsystem.generated.h"

class UCurveFloat;
class UEFModularSettingsBase;

UENUM(BlueprintType)
enum class EEFInputResponseCurve : uint8 { Linear, Exponential, Custom };

/** Identity transforms until a row or a per-player override is applied. */
USTRUCT(BlueprintType)
struct UNREALEXTENDEDFRAMEWORK_API FEFInputPreferences
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float MouseSensitivity = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float MouseSensitivityX = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float MouseSensitivityY = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float MouseWheelSensitivity = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float ControllerSensitivity = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float ControllerDeadzone = 0.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float ControllerVibrationStrength = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float ControllerSensitivityX = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float ControllerSensitivityY = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float ControllerOuterDeadzone = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") float ControllerExponent = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bReverseMouseY = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bMouseSmoothing = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bMouseAcceleration = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bControllerVibration = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bInvertControllerX = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bInvertControllerY = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bRadialDeadzone = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") bool bToggleInsteadOfHold = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") EEFInputResponseCurve ControllerCurve = EEFInputResponseCurve::Linear;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") TObjectPtr<UCurveFloat> CustomCurve;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") FVector2D StickCenter = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") FVector2D StickNegativeRange = FVector2D(1, 1);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Controls") FVector2D StickPositiveRange = FVector2D(1, 1);

	bool Set(const UEFModularSettingsBase& Row, bool bSaved);
	bool IsValid() const;
};

/** Collect raw samples before applying modifiers. Finish validates all four directions. */
struct UNREALEXTENDEDFRAMEWORK_API FEFStickCalibration
{
	FVector2D Center = FVector2D::ZeroVector, Low = FVector2D::ZeroVector, High = FVector2D::ZeroVector;
	bool bRecording = false;

	bool Start(FVector2D Rest);
	bool Sample(FVector2D Raw);
	bool Finish(FEFInputPreferences& InOut, bool bCommit);
};

UCLASS()
class UNREALEXTENDEDFRAMEWORK_API UEFInputPreferencesSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;
	static void ApplySetting(const UEFModularSettingsBase& Row);
	const FEFInputPreferences& GetPreferences() const { return Preferences; }

	/** Gives the player's controller the vibration and older mouse sensitivity again. UEFLocalPlayerSettingsSubsystem calls
	 *  this a frame after a controller arrived, once it is fully set up. */
	void ApplyToController() const;

	UFUNCTION(BlueprintPure, Category = "Controls")
	FEFInputPreferences GetInputPreferences() const { return Preferences; }

	/** Per-player overrides are explicit and last until the next update of that field. */
	UFUNCTION(BlueprintCallable, Category = "Controls")
	bool SetInputPreferences(const FEFInputPreferences& NewPreferences);

	UFUNCTION(BlueprintCallable, Category = "Controls|Calibration")
	bool BeginStickCalibration(FVector2D Rest) { return Calibration.Start(Rest); }
	UFUNCTION(BlueprintPure, Category = "Controls|Calibration")
	bool IsCalibratingStick() const { return Calibration.bRecording; }
	UFUNCTION(BlueprintCallable, Category = "Controls|Calibration")
	bool AddStickSample(FVector2D Raw) { return Calibration.Sample(Raw); }
	UFUNCTION(BlueprintCallable, Category = "Controls|Calibration")
	bool EndStickCalibration(bool bCommit) { return Calibration.Finish(Preferences, bCommit); }

private:
	void Update(const UEFModularSettingsBase& Row, bool bSaved);
	void ApplyHardware(APlayerController* Controller) const;
	UPROPERTY(Transient) FEFInputPreferences Preferences;
	FEFStickCalibration Calibration;
	bool bApplyLegacyMouse = false;
	bool bApplyHaptics = false;
	bool bApplyStrength = false;
};
