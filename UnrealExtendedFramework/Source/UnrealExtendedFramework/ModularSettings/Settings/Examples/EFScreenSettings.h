// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UnrealExtendedFramework/ModularSettings/Settings/EFModularSettingsBase.h"
#include "EFScreenSettings.generated.h"

/**
 * HDR output, through UGameUserSettings.
 *
 * Hidden unless the project allows it (r.AllowHDR=1 in DefaultEngine.ini, which the engine reads at the start) and the
 * screen can show it. The editor's own windows are left alone.
 */
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended HDR")
class UNREALEXTENDEDFRAMEWORK_API UEFHDRSetting : public UEFModularSettingsBool
{
	GENERATED_BODY()

public:
	UEFHDRSetting();

	virtual bool IsSupportedOnThisMachine() const override;
	virtual void Apply_Implementation() override;
};

/**
 * Field of view, in degrees, of the cameras the player looks through.
 *
 * It does not set the cameras. What they show is widened or narrowed by the ratio of the player's choice to
 * CameraFieldOfView, so a camera that zooms in still does. Cameras placed in the level, and those of a sequence, keep the
 * framing they were given unless bAffectsPlacedCameras is set.
 */
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Field Of View")
class UNREALEXTENDEDFRAMEWORK_API UEFFieldOfViewSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()

public:
	UEFFieldOfViewSetting();

	/** The field of view the game's cameras normally have. Give the setting the same default, which then changes nothing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "5", ClampMax = "170"))
	float CameraFieldOfView = 90.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Settings")
	bool bAffectsPlacedCameras = false;

	virtual void Apply_Implementation() override;
};

/** Size of the interface, on top of the project's DPI scaling (Project Settings > Engine > User Interface). */
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended UI Scale")
class UNREALEXTENDEDFRAMEWORK_API UEFUIScaleSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()

public:
	UEFUIScaleSetting();

	virtual void Apply_Implementation() override;
	virtual void OnUnregistered() override;

private:
	/** Whether the interface has another size because of this setting. */
	bool bChangedScale = false;
};

/**
 * How much of the screen's safe zone the interface keeps clear: all of it at 1, nothing at 0. It moves the widgets that are
 * inside a Safe Zone.
 *
 * Hidden on a screen that reports no safe zone, as desktop monitors do. r.DebugSafeZone.TitleRatio 0.9 gives any screen one
 * for a test.
 */
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Safe Zone")
class UNREALEXTENDEDFRAMEWORK_API UEFSafeZoneSetting : public UEFModularSettingsFloat
{
	GENERATED_BODY()

public:
	UEFSafeZoneSetting();

	virtual bool IsSupportedOnThisMachine() const override;
	virtual void Apply_Implementation() override;
	virtual void OnUnregistered() override;

private:
	/** Whether the safe zone has another size because of this setting. */
	bool bChangedScale = false;
};

/** Colour correction of the whole window for a colour-blind player: the engine's, which moves the colours they confuse apart. */
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Colorblind Mode")
class UNREALEXTENDEDFRAMEWORK_API UEFColorBlindSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFColorBlindSetting();

	/** How strong the correction is. The engine knows ten steps. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Settings", meta = (ClampMin = "0", ClampMax = "1"))
	float Strength = 1.0f;

	virtual void Apply_Implementation() override;
	virtual void OnUnregistered() override;

private:
	/** Whether this setting has turned a correction on. */
	bool bCorrecting = false;
};

/**
 * The game's language.
 *
 * The options are the languages the game is translated into, each under its own name, and "System": the one the game
 * started in, which the engine picks. Hidden while there is nothing to choose. The editor keeps its own language; use its
 * Preview Game Language to see the game in another one.
 */
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Extended Language")
class UNREALEXTENDEDFRAMEWORK_API UEFLanguageSetting : public UEFModularSettingsMultiSelect
{
	GENERATED_BODY()

public:
	UEFLanguageSetting();

	virtual void OnRegistered() override { ListLanguages(); }
	virtual void RefreshValues_Implementation() override { ListLanguages(); }
	virtual bool IsSupportedOnThisMachine() const override;
	virtual void Apply_Implementation() override;

private:
	void ListLanguages();
};
