// Copyright Moon Punch Games. All Rights Reserved.

#include "Systems/Loading/Data/EFTransitionValidation.h"

#if WITH_EDITOR
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInterface.h"
#include "Misc/DataValidation.h"
#include "Systems/Loading/Data/EFLoadingTransition.h"

TArray<FText> EFTransitionValidation::Check(const UEFLoadingTransitionProfile& Profile)
{
	TArray<FText> Errors;
	auto CheckReference = [&Errors](const auto& Asset, const FString& Field)
	{
		auto* Loaded = Asset.LoadSynchronous();
		if (!IsValid(Loaded))
		{
			Errors.Add(FText::FromString(FString::Printf(TEXT("%s has a missing or invalid asset (%s)"),
				*Field, *Asset.ToSoftObjectPath().ToString())));
		}
		return Loaded;
	};
	for (int32 Index = 0; Index < Profile.RequiredAssets.Num(); ++Index)
	{
		CheckReference(Profile.RequiredAssets[Index], FString::Printf(TEXT("RequiredAssets[%d]"), Index));
	}
	for (int32 Index = 0; Index < Profile.OptionalVisuals.Num(); ++Index)
	{
		if (!Profile.OptionalVisuals[Index].IsNull())
		{
			CheckReference(Profile.OptionalVisuals[Index], FString::Printf(TEXT("OptionalVisuals[%d]"), Index));
		}
	}
	const UEFLoadingScreenSettings* Settings = GetDefault<UEFLoadingScreenSettings>();
	if (!Profile.BackgroundImage.IsNull())
	{
		CheckReference(Profile.BackgroundImage, TEXT("BackgroundImage"));
	}
	else if (!Profile.bHighContrast)
	{
		if (!Settings->BackgroundImage.IsNull())
			CheckReference(Settings->BackgroundImage, TEXT("Project Settings.BackgroundImage"));
		for (int32 Index = 0; Index < Settings->BackgroundImages.Num(); ++Index)
		{
			if (!Settings->BackgroundImages[Index].IsNull())
				CheckReference(Settings->BackgroundImages[Index], FString::Printf(TEXT("Project Settings.BackgroundImages[%d]"), Index));
		}
	}
	if (!Profile.LoadingTipFont.IsNull())
	{
		CheckReference(Profile.LoadingTipFont, TEXT("LoadingTipFont"));
	}
	else if (!Settings->LoadingTipFont.IsNull())
	{
		CheckReference(Settings->LoadingTipFont, TEXT("Project Settings.LoadingTipFont"));
	}

	if (Profile.MaterialLayers.IsEmpty() && (Profile.bHighContrast || Profile.bReduceMotion)) return Errors;
	const auto& Layers = Profile.MaterialLayers.IsEmpty() ? Settings->MaterialLayers : Profile.MaterialLayers;
	for (int32 Index = 0; Index < Layers.Num(); ++Index)
	{
		const auto& Row = Layers[Index];
		const FString Field = FString::Printf(TEXT("%sMaterialLayers[%d]"),
			Profile.MaterialLayers.IsEmpty() ? TEXT("Project Settings.") : TEXT(""), Index);
		if (Row.Material.IsNull()) continue; // An intentional empty slot preserves layer ordering.
		if (Row.Size.ContainsNaN() || Row.Size.X <= 0 || Row.Size.Y <= 0 || Row.Offset.ContainsNaN())
		{
			Errors.Add(FText::FromString(Field + TEXT(" needs finite offsets and positive dimensions.")));
		}
		if (UMaterialInterface* Material = CheckReference(Row.Material, Field))
		{
			if (!Material->IsUIMaterial())
			{
				Errors.Add(FText::FromString(Field + TEXT(" requires the User Interface material domain.")));
			}
		}
	}
	return Errors;
}

EDataValidationResult UEFLoadingTransitionProfile::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	const TArray<FText> Errors = EFTransitionValidation::Check(*this);
	for (const FText& Error : Errors) Context.AddError(Error);
	return Parent == EDataValidationResult::Invalid || !Errors.IsEmpty()
		? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
