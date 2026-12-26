// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectSubsystem.h"
#include "ESGEffectAlarm.h"
#include "ESQLSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

bool UESGEffectSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return ESG::IsFeatureLoaded(TEXT("effects")) && Super::ShouldCreateSubsystem(Outer);
}

void UESGEffectSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UESQLSubsystem>();
	Collection.InitializeDependency<UEFMessageSubsystem>();
	if (auto* Bus = GetGameInstance()->GetSubsystem<UEFMessageSubsystem>())
	{
		ReadyListener = Bus->RegisterListener<FESQLSessionEvent>(
			FGameplayTag::RequestGameplayTag(FName(TEXT("Extended.SQL.Ready"))),this,&UESGEffectSubsystem::Ready);
		ClosedListener = Bus->RegisterListener<FESQLSessionEvent>(
			FGameplayTag::RequestGameplayTag(FName(TEXT("Extended.SQL.Closed"))),this,&UESGEffectSubsystem::Closed);
	}
	for (const auto& Binding : Bindings) WatchEffects(Binding.Profile,Binding.Scope,Binding.Issuer);
}

void UESGEffectSubsystem::Deinitialize()
{
	ReadyListener.Unregister();
	ClosedListener.Unregister();
	for (const auto& Pair : Alarms) Pair.Value->Stop();
	Alarms.Reset();
	Registered.Reset();
	Super::Deinitialize();
}

bool UESGEffectSubsystem::Attach(const FString& Key, const FESGEffectBinding& Binding)
{
	if (const auto* World = GetWorld(); World && World->GetNetMode() == NM_Client) return false;
	if (auto Alarm = Alarms.FindRef(Key); Alarm && !Alarm->IsStopped()) return true;
	const auto* Owner = GetGameInstance()->GetSubsystem<UESQLSubsystem>();
	if (!Owner) return false;
	const auto Session = Owner->FindSession(Binding.Profile);
	if (!Session) return true; // Pending Extended.SQL.Ready.
	auto Alarm = FESGEffectAlarm::Start(Session.ToSharedRef(),Binding.Scope,Binding.Issuer);
	if (!Alarm) return false;
	Alarms.Add(Key,MoveTemp(Alarm));
	return true;
}

bool UESGEffectSubsystem::WatchEffects(const FString& Profile, const FString& Scope, const FString& Issuer)
{
	if (!ESG::Id(Profile) || !ESG::Id(Scope) || !ESG::Id(Issuer)) return false;
	const auto Key = Profile + TEXT("/") + Scope;
	if (const auto* Prior = Registered.Find(Key)) return Prior->Issuer == Issuer && Attach(Key,*Prior);
	FESGEffectBinding Binding;
	Binding.Profile = Profile;
	Binding.Scope = Scope;
	Binding.Issuer = Issuer;
	if (!Attach(Key,Binding)) return false;
	Registered.Add(Key,MoveTemp(Binding));
	return true;
}

void UESGEffectSubsystem::UnwatchEffects(const FString& Profile, const FString& Scope)
{
	const auto Key = Profile + TEXT("/") + Scope;
	if (auto Alarm = Alarms.FindRef(Key)) Alarm->Stop();
	Alarms.Remove(Key);
	Registered.Remove(Key);
}

bool UESGEffectSubsystem::EffectWake(const FString& Profile, const FString& Scope, int64& NextMs) const
{
	const auto Alarm = Alarms.FindRef(Profile + TEXT("/") + Scope);
	NextMs = Alarm ? Alarm->NextDue() : -1;
	return Alarm && !Alarm->IsStopped();
}

void UESGEffectSubsystem::Ready(FGameplayTag, const FESQLSessionEvent& Event)
{
	for (const auto& Pair : Registered)
		if (Pair.Value.Profile == Event.ProfileId) Attach(Pair.Key,Pair.Value);
}

void UESGEffectSubsystem::Closed(FGameplayTag, const FESQLSessionEvent& Event)
{
	for (const auto& Pair : Registered)
		if (Pair.Value.Profile == Event.ProfileId) Alarms.Remove(Pair.Key);
}
