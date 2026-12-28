// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGWorldFacts.h"
#include "ESGPlan.h"
#include "ESQLSubsystem.h"
#include "Engine/World.h"

namespace ESG::Facts
{
	struct FBinding
	{
		FGuid Token = FGuid::NewGuid();
		UESGWorldFacts::FReader Reader;
		bool bReading = false;
	};
	using FRegistry = TMap<FString,TSharedPtr<FBinding>>;
	// Access is confined to the game thread. A close removes the whole session before address reuse.
	static TMap<FESQLSession*, FRegistry> Registry;
	static FString Key(const FString& Name, int32 Version) { return Name + TEXT("/") + LexToString(Version); }

	static bool World(FESGContext& C, const FJsonObject& A)
	{
		const auto Name=Str(A,TEXT("name")), Target=Str(A,TEXT("target"));
		const int64 Version=Int(A,TEXT("version"));
		auto Session=C.Authority.Pin();
		if (!Id(Name) || !Id(Target) || Version < 1 || Version > MAX_int32) return C.Fail(TEXT("invalid_world_fact"));
		if (!Session) return true;
		const auto Sample=UESGWorldFacts::Read(Session.ToSharedRef(),Name,int32(Version),C.Scope,C.Issuer,Target);
		if (Sample.Known) C.Output->SetNumberField(TEXT("value"),Sample.Value);
		return true;
	}

	static bool Now(FESGContext& C, const FJsonObject&)
	{
		C.Output->SetNumberField(TEXT("value"),C.Now);
		return true;
	}
}

FGuid UESGWorldFacts::Register(TSharedRef<FESQLSession> Session, const FString& Name, int32 Version, FReader Reader)
{
	check(IsInGameThread());
	using namespace ESG::Facts;
	if (!Session->IsOpen() || !ESG::Id(Name) || Version < 1 || !Reader) return {};
	auto* Db=&Session.Get();
	if (!Registry.Contains(Db))
	{
		Session->OnClosed().AddLambda([Db](){ Registry.Remove(Db); });
		Registry.Add(Db);
	}
	auto& Map=Registry.FindChecked(Db);
	const FString Id=Key(Name,Version);
	if (Map.Num()>=256 || Map.Contains(Id)) return {};
	auto Entry=MakeShared<FBinding>();
	Entry->Reader=MoveTemp(Reader);
	Map.Add(Id,Entry);
	return Entry->Token;
}

FGuid UESGWorldFacts::Binding(TSharedRef<FESQLSession> Session, const FString& Name, int32 Version)
{
	check(IsInGameThread());
	using namespace ESG::Facts;
	const auto* Map = Registry.Find(&Session.Get());
	if (!Session->IsOpen() || !Map || !ESG::Id(Name) || Version<1) return {};
	const auto Entry = Map->FindRef(Key(Name,Version));
	return Entry ? Entry->Token : FGuid();
}

bool UESGWorldFacts::Remove(TSharedRef<FESQLSession> Session, FGuid Binding)
{
	check(IsInGameThread());
	using namespace ESG::Facts;
	if (auto* Map=Registry.Find(&Session.Get()))
		for (auto It=Map->CreateIterator(); It; ++It)
			if (It.Value()->Token==Binding) { It.RemoveCurrent(); return true; }
	return false;
}

FESGWorldSample UESGWorldFacts::Read(TSharedRef<FESQLSession> Session, const FString& Name, int32 Version,
	const FString& Scope, const FString& Issuer, const FString& Target)
{
	check(IsInGameThread());
	using namespace ESG::Facts;
	auto* Map=Registry.Find(&Session.Get());
	if (!Session->IsOpen() || !Map || !ESG::Id(Name) || !ESG::Id(Scope) || !ESG::Id(Issuer) || !ESG::Id(Target)) return {};
	const FString Id=Key(Name,Version);
	const auto Entry=Map->FindRef(Id);
	if (!Entry || Entry->bReading) return {};
	TGuardValue<bool> Guard(Entry->bReading,true);
	const auto Result=Entry->Reader(Scope,Issuer,Target);
	// A callback may unbind or replace its own source. Never return a stale observation.
	Map=Registry.Find(&Session.Get());
	if (!Map || Map->FindRef(Id)!=Entry || !Result.Known || !FMath::IsFinite(Result.Value)) return {};
	return Result;
}

FGuid UESGWorldFacts::BindGameplayFact(UObject* WorldContextObject, const FString& Profile, const FString& Name, int32 Version, UObject* Source)
{
	UWorld* World=WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World || World->GetNetMode()==NM_Client || !IsValid(Source) || Source->GetWorld()!=World ||
		!Source->GetClass()->ImplementsInterface(UESGWorldSource::StaticClass())) return {};
	auto Session=UESQLSubsystem::FindOpenSession(WorldContextObject,Profile);
	if (!Session) return {};
	return Register(Session.ToSharedRef(),Name,Version,
		[Weak=TWeakObjectPtr<UObject>(Source),Owner=TWeakObjectPtr<UWorld>(World),Name,Version]
		(const FString& Scope,const FString& Issuer,const FString& Target)
	{
		auto* Live=Weak.Get();
		if (!Live || !Owner.IsValid() || Live->GetWorld()!=Owner.Get() || Owner->GetNetMode()==NM_Client) return FESGWorldSample{};
		const auto Answer=IESGWorldSource::Execute_ReadGameplayFact(Live,Name,Version,Scope,Issuer,Target);
		return Weak.IsValid() && Owner.IsValid() && Live->GetWorld()==Owner.Get() ? Answer : FESGWorldSample{};
	});
}

bool UESGWorldFacts::UnbindGameplayFact(UObject* WorldContextObject, const FString& Profile, FGuid Binding)
{
	UWorld* World=WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
	if (!World || World->GetNetMode()==NM_Client) return false;
	auto Session=UESQLSubsystem::FindOpenSession(WorldContextObject,Profile);
	return Session && Remove(Session.ToSharedRef(),Binding);
}

void RegisterESGWorldFacts()
{
	FESGContext::Register(TEXT("rules"), TEXT("rule_world"), &ESG::Facts::World, TEXT("live name:id version:count target:id > value:number?"));
	FESGContext::Register(TEXT("rules"), TEXT("rule_now"), &ESG::Facts::Now, TEXT("live > value:int"));
}
