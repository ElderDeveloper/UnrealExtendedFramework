// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGContext.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace ESG::Interactions
{
	/** One server-owned endpoint. Never construct this from the submitted intent. */
	struct FEndpoint
	{
		FString Object, Part, Provider;
		int64 Generation = 0, Binding = 0, PartBinding = 0;
		TWeakObjectPtr<UPrimitiveComponent> Shape;

		/** Use the blocking result of the host's own trace and its authenticated origin. */
		bool Capture(FJsonObject& Target, const FHitResult& Hit, const FVector& Origin, double Reach, bool bRoute) const
		{
			// A reused argument buffer must lose its proof on every failure path.
			Target.SetBoolField(TEXT("verified"),false);
			if (!IsInGameThread() || !bRoute || !Shape.IsValid() || !Hit.IsValidBlockingHit() || Hit.GetComponent()!=Shape.Get() ||
				!Hit.GetActor() || Hit.GetActor()!=Shape->GetOwner() || !Hit.GetActor()->HasAuthority() ||
				!Id(Object) || !Id(Part) || !Id(Provider) || Generation<=0 || Binding<=0 || PartBinding<=0 ||
				!FMath::IsFinite(Reach) || Reach<=0 || Origin.ContainsNaN() || Hit.ImpactPoint.ContainsNaN() ||
				FVector::Distance(Origin,Hit.ImpactPoint)>Reach) return false;
			Target.SetStringField(TEXT("object"),Object);
			Target.SetStringField(TEXT("part"),Part);
			Target.SetStringField(TEXT("provider"),Provider);
			Target.SetNumberField(TEXT("generation"),Generation);
			Target.SetNumberField(TEXT("binding"),Binding);
			Target.SetNumberField(TEXT("part_binding"),PartBinding);
			for (const auto* Key : {TEXT("verified"),TEXT("sight"),TEXT("reachable"),TEXT("route")}) Target.SetBoolField(Key,true);
			return true;
		}

		/** Optional UnrealExtendedGameplay bridge. Instantiate with FEGInteractionQuery and
		 * TArray<FInstancedStruct>. The selection predicate checks the project ID and input tag. */
		template<typename TProvider, typename TQuery, typename TDefinitions, typename TPredicate>
		bool Gather(TProvider& Source, const TQuery& Query, TDefinitions& Definitions, TPredicate&& Select,
			FJsonObject& Target, const FVector& Origin, double Reach, bool bRoute) const
		{
			Target.SetBoolField(TEXT("verified"),false);
			Definitions.Reset();
			if (!IsInGameThread() || !Query.bServer || !IsValid(Query.Interactor) || !Query.Interactor->HasAuthority() ||
				!Shape.IsValid() || Query.HitComponent != Shape.Get() || Source.GetOwner()!=Shape->GetOwner() ||
				Query.Interactor->GetWorld()!=Shape->GetWorld()) return false;
			const auto Before = Source.GetDefinitionsRevision();
			Source.GatherInteractions(Query,Definitions);
			if (IsValid(Query.Interactor) && Shape.IsValid() && Source.GetOwner()==Shape->GetOwner() &&
				Definitions.ContainsByPredicate(Select) && Before==Source.GetDefinitionsRevision() &&
				Capture(Target,Query.Hit,Origin,Reach,bRoute)) return true;
			Definitions.Reset();
			return false;
		}

		/** Optional UnrealExtendedGameplay adapter. Pin the provider revision when presenting.
		 * Construct a fresh query on authority for each input and check the pinned ID and slot.
		 * Pass FEGInteractionDefinition as TDefinition. No client hit or eye position is used. */
		template<typename TDefinition, typename TProvider, typename TQuery, typename TDefinitions, typename TTag>
		bool TraceChoice(TProvider& Source, TQuery& Query, TDefinitions& Definitions, const TTag& Choice,
			const TTag& Input, int32 PinnedRevision, FJsonObject& Target, double Reach, bool bRoute) const
		{
			Target.SetBoolField(TEXT("verified"),false);
			Definitions.Reset();
			Query.Hit = FHitResult();
			Query.HitComponent = nullptr;
			if (!IsInGameThread() || !Query.bServer || !IsValid(Query.Interactor) || !Query.Interactor->HasAuthority() ||
				!IsValid(Query.System) || Query.System->GetOwner()!=Query.Interactor || !Shape.IsValid() ||
				!IsValid(&Source) || Source.GetOwner()!=Shape->GetOwner() || !Choice.IsValid() || !Input.IsValid() ||
				Source.GetDefinitionsRevision()!=PinnedRevision || !bRoute || !FMath::IsFinite(Reach) || Reach<=0) return false;
			UWorld* World = Query.Interactor->GetWorld();
			if (!World || World!=Shape->GetWorld() || World->GetNetMode()==NM_Client) return false;
			FVector Origin;
			FRotator Rotation;
			Query.System->GetViewPoint(Origin,Rotation);
			FCollisionQueryParams Params;
			Params.AddIgnoredActor(Query.Interactor);
			if (Origin.ContainsNaN() || Rotation.ContainsNaN() ||
				!World->LineTraceSingleByChannel(Query.Hit,Origin,Origin+Rotation.Vector()*Reach,Query.System->TraceChannel,Params) ||
				Query.Hit.GetComponent()!=Shape.Get() ||
				!Query.System->HasLineOfSightToPoint(Origin,Source.GetOwner(),Query.Hit.ImpactPoint)) return false;
			Query.HitComponent = Shape.Get();
			const auto Select = [&](const auto& Entry)
			{
				const auto* Def = Entry.template GetPtr<TDefinition>();
				return Def && Def->bEnabled && Def->InteractionClass && Def->Id==Choice && Def->InputTag==Input &&
					(Def->PartComponent.IsNone() || Def->PartComponent==Query.HitComponent->GetFName());
			};
			return Source.GetDefinitionsRevision()==PinnedRevision &&
				Gather(Source,Query,Definitions,Select,Target,Origin,Reach,bRoute);
		}
	};

	/** One focus per viewer and input slot. Drive from dependency notifications and one deadline timer. */
	class FFocus
	{
		uint64 Epoch = 0;
		bool bActive = false, bDirty = false, bWaiting = false;
		int64 Deadline = MAX_int64;
		TSharedPtr<FJsonObject> Current;
		TFunction<void()> Unsubscribe;
	public:
		FFocus() = default;
		FFocus(const FFocus&) = delete;
		FFocus& operator=(const FFocus&) = delete;
		~FFocus() { Drop(); }

		void Drop()
		{
			++Epoch;
			bActive = bDirty = bWaiting = false;
			Deadline = MAX_int64;
			Current.Reset();
			auto Detach = MoveTemp(Unsubscribe);
			Unsubscribe = nullptr;
			if (Detach) Detach();
		}
		void Watch(TFunction<void()> Detach)
		{
			Drop();
			Unsubscribe = MoveTemp(Detach);
			bActive = bDirty = true;
		}
		void Invalidate()
		{
			if (!bActive) return;
			++Epoch;
			bDirty = true;
			bWaiting = false;
			Current.Reset();
		}
		int64 RefreshAt() const { return Deadline; }
		const FJsonObject* Offers(int64 Now) const { return Now < Deadline ? Current.Get() : nullptr; }
		/** Zero means no work. A nonzero ticket is valid for a single callback. */
		uint64 Request(int64 Now)
		{
			if (!bActive || bWaiting || (!bDirty && Now<Deadline)) return 0;
			bWaiting = true;
			bDirty = false;
			Current.Reset();
			return ++Epoch;
		}
		/** The question itself failed. That says nothing about the offer, so ask again at this time. */
		bool Postpone(uint64 Ticket, int64 At)
		{
			if (!bActive || !bWaiting || Ticket != Epoch) return false;
			bWaiting = false;
			Deadline = At;
			return true;
		}
		/** Pass null for a denial. Always notify the provider when a reply replaces the grant. */
		template<typename TProvider>
		bool Complete(uint64 Ticket, const FJsonObject* Reply, int64 Now, TProvider& Provider)
		{
			if (!bActive || !bWaiting || Ticket != Epoch) return false;
			bWaiting = false;
			Deadline = MAX_int64;
			if (Reply)
			{
				for (const auto* Key : {TEXT("tap"),TEXT("hold")})
					if (const auto* Choice = Obj(*Reply,Key)) Deadline = FMath::Min(Deadline, Int(*Choice,TEXT("expires")));
				// Without a choice there is still a time to ask again: a verb may open by the clock or by a fact of the world.
				if (Reply->HasField(TEXT("ask_at"))) Deadline = FMath::Min(Deadline, Int(*Reply,TEXT("ask_at")));
				if (Deadline>Now) Current = Clone(*Reply);
				else bDirty = true;
			}
			Provider.NotifyDefinitionsChanged();
			return true;
		}
	};
}
