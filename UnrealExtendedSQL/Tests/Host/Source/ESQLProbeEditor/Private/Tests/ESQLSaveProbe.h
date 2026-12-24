// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "GameFramework/SaveGame.h"
#include "ESQLSaveProbe.generated.h"

UCLASS()
class UESQLSaveProbe final : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY(SaveGame)
	FString Location;
};
