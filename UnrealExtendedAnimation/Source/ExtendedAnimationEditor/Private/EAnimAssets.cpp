// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimAssets.h"

#include "EAnimProgram.h"
#include "EAnimToolkit.h"
#include "Motion/EAnimMotion.h"
#include "Misc/AssetCategoryPath.h"

#define LOCTEXT_NAMESPACE "ExtendedAnimationAssets"

UEAnimFactory::UEAnimFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UEAnimFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
	UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UObject>(Parent, Class, Name, Flags | RF_Transactional);
}

TConstArrayView<FAssetCategoryPath> UEAnimAssetDefinition::GetAssetCategories() const
{
	static const FAssetCategoryPath Paths[] = { FAssetCategoryPath(LOCTEXT("Animation", "Animation"),
		LOCTEXT("ExtendedAnimation", "Extended Animation")) };
	return Paths;
}

EAssetCommandResult UEAnimAssetDefinition::OpenAssets(const FAssetOpenArgs& Args) const
{
	if (Args.OpenMethod != EAssetOpenMethod::Edit)
	{
		return Super::OpenAssets(Args);
	}
	for (UObject* Asset : Args.LoadObjects<UObject>())
	{
		MakeShared<FEAnimToolkit>()->Open(Args, Asset);
	}
	return EAssetCommandResult::Handled;
}

UEAnimRigBindingFactory::UEAnimRigBindingFactory()
{
	SupportedClass = UEAnimRigBinding::StaticClass();
}

TSoftClassPtr<UObject> UEAnimRigBindingDefinition::GetAssetClass() const
{
	return UEAnimRigBinding::StaticClass();
}

FText UEAnimRigBindingDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("RigBinding", "Rig Binding");
}

UEAnimMotionBankFactory::UEAnimMotionBankFactory()
{
	SupportedClass = UEAnimMotionBank::StaticClass();
}

TSoftClassPtr<UObject> UEAnimMotionBankDefinition::GetAssetClass() const
{
	return UEAnimMotionBank::StaticClass();
}

FText UEAnimMotionBankDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("MotionBank", "Motion Bank");
}

UEAnimMotionProgramFactory::UEAnimMotionProgramFactory()
{
	SupportedClass = UEAnimMotionProgram::StaticClass();
}

TSoftClassPtr<UObject> UEAnimMotionProgramDefinition::GetAssetClass() const
{
	return UEAnimMotionProgram::StaticClass();
}

FText UEAnimMotionProgramDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("MotionProgram", "Motion Program");
}

UEAnimQualityProfileFactory::UEAnimQualityProfileFactory()
{
	SupportedClass = UEAnimQualityProfile::StaticClass();
}

TSoftClassPtr<UObject> UEAnimQualityProfileDefinition::GetAssetClass() const
{
	return UEAnimQualityProfile::StaticClass();
}

FText UEAnimQualityProfileDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("QualityProfile", "Quality Profile");
}

UEAnimPartFactory::UEAnimPartFactory()
{
	SupportedClass = UEAnimPart::StaticClass();
}

TSoftClassPtr<UObject> UEAnimPartDefinition::GetAssetClass() const
{
	return UEAnimPart::StaticClass();
}

FText UEAnimPartDefinition::GetAssetDisplayName() const
{
	return LOCTEXT("Part", "Animation Part");
}

#undef LOCTEXT_NAMESPACE
