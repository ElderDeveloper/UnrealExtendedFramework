// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "AssetDefinitionDefault.h"
#include "Factories/Factory.h"
#include "EAnimAssets.generated.h"

UCLASS(Abstract)
class UEAnimFactory : public UFactory
{
	GENERATED_BODY()
public:
	UEAnimFactory();
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};

UCLASS(Abstract)
class UEAnimAssetDefinition : public UAssetDefinitionDefault
{
	GENERATED_BODY()
public:
	virtual FLinearColor GetAssetColor() const override { return FLinearColor(0.04f, 0.72f, 0.52f); }
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& Args) const override;
};

UCLASS()
class UEAnimRigBindingFactory : public UEAnimFactory
{
	GENERATED_BODY()
public:
	UEAnimRigBindingFactory();
};

UCLASS()
class UEAnimRigBindingDefinition : public UEAnimAssetDefinition
{
	GENERATED_BODY()
public:
	virtual FText GetAssetDisplayName() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
};

UCLASS()
class UEAnimMotionBankFactory : public UEAnimFactory
{
	GENERATED_BODY()
public:
	UEAnimMotionBankFactory();
};

UCLASS()
class UEAnimMotionBankDefinition : public UEAnimAssetDefinition
{
	GENERATED_BODY()
public:
	virtual FText GetAssetDisplayName() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
};

UCLASS()
class UEAnimMotionProgramFactory : public UEAnimFactory
{
	GENERATED_BODY()
public:
	UEAnimMotionProgramFactory();
};

UCLASS()
class UEAnimMotionProgramDefinition : public UEAnimAssetDefinition
{
	GENERATED_BODY()
public:
	virtual FText GetAssetDisplayName() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
};

UCLASS()
class UEAnimQualityProfileFactory : public UEAnimFactory
{
	GENERATED_BODY()
public:
	UEAnimQualityProfileFactory();
};

UCLASS()
class UEAnimQualityProfileDefinition : public UEAnimAssetDefinition
{
	GENERATED_BODY()
public:
	virtual FText GetAssetDisplayName() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
};

UCLASS()
class UEAnimPartFactory : public UEAnimFactory
{
	GENERATED_BODY()
public:
	UEAnimPartFactory();
};

UCLASS()
class UEAnimPartDefinition : public UEAnimAssetDefinition
{
	GENERATED_BODY()
public:
	virtual FText GetAssetDisplayName() const override;
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
};
