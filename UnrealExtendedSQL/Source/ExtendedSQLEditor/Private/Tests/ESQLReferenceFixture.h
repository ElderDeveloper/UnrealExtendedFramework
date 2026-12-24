// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLRowRef.h"
#include "UObject/Object.h"
#include "ESQLReferenceFixture.generated.h"

/** In-memory editor automation fixture for reflected references and Details customization. */
UCLASS(Hidden, NotBlueprintable)
class UESQLReferenceFixture final : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Test", meta=(ESQLProfile="prop_fixture", ESQLTable="sample", ESQLAllowNone="true"))
	FESQLRowRef Item;
};
