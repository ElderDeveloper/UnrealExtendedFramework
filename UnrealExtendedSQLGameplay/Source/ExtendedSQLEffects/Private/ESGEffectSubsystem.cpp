// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectSubsystem.h"
#include "ESGAlarm.h"
#include "ESGContext.h"
#include "Engine/GameInstance.h"

bool UESGEffectSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return ESG::IsFeatureLoaded(TEXT("effects")) && Super::ShouldCreateSubsystem(Outer);
}

void UESGEffectSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UESGAlarmSubsystem>();
	for (const auto& Binding : Bindings) WatchEffects(Binding.Profile,Binding.Scope,Binding.Issuer);
}

// One alarm serves a scope with everything that happens by itself.
bool UESGEffectSubsystem::WatchEffects(const FString& Profile, const FString& Scope, const FString& Issuer)
{
	auto* Alarms = GetGameInstance()->GetSubsystem<UESGAlarmSubsystem>();
	return Alarms && Alarms->WatchGameplayScope(Profile,Scope,Issuer);
}

void UESGEffectSubsystem::UnwatchEffects(const FString& Profile, const FString& Scope)
{
	if (auto* Alarms = GetGameInstance()->GetSubsystem<UESGAlarmSubsystem>()) Alarms->UnwatchGameplayScope(Profile,Scope);
}

bool UESGEffectSubsystem::EffectWake(const FString& Profile, const FString& Scope, int64& NextMs) const
{
	NextMs = -1;
	const auto* Alarms = GetGameInstance()->GetSubsystem<UESGAlarmSubsystem>();
	return Alarms && Alarms->NextGameplayWake(Profile,Scope,NextMs);
}
