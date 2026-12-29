// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgDepotExample.h"

#if EXTENDED_DEBUG_ENABLED

#include "EDbgPlaytest.h"
#include "EDbgSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace EDbgDepotExample
{
	struct FDoor
	{
		bool bTemporary = false;
		bool bOpen = false;
		int32 Keys = 0;

		bool Interact(bool bFault)
		{
			if (Keys != 1) return false;
			--Keys;
			bOpen = !bFault;
			return true;
		}
	};

	bool Install(UEDbgSubsystem& Debug, bool bFaultOnSecondAttempt)
	{
		const auto Session = Debug.GetPlaytest();
		UGameInstance* Game = Debug.GetGameInstance();
		if (!Session || Session->IsConfigured() || !Game || !Game->GetWorld() || Game->GetWorld()->GetNetMode() != NM_Standalone) return false;

		auto Door = MakeShared<FDoor>();
		FEDbgTestBindings Project;
		Project.Map = TEXT("L_DepotTest");
		Project.Profile = TEXT("DepotTemporary");
		Project.Prepare = [Door](const FEDbgActionContext&)
		{
			if (Door->bTemporary) return false;
			Door->bTemporary = true;
			return true;
		};
		Project.Cleanup = [Door](const FEDbgActionContext&)
		{
			*Door = FDoor();
			return true;
		};
		Project.Actions.Add(TEXT("ResetDepot"), [Door](const FEDbgActionContext&, FEDbgAcknowledge Ack)
		{
			Door->Keys = 1;
			Door->bOpen = false;
			Ack(Door->bTemporary);
			return FEDbgDetach();
		});
		Project.Actions.Add(TEXT("Interact"), [Door, bFaultOnSecondAttempt](const FEDbgActionContext& Context, FEDbgAcknowledge Ack)
		{
			Ack(Door->Interact(bFaultOnSecondAttempt && Context.Attempt == 2));
			return FEDbgDetach();
		});
		Project.Probes.Add(TEXT("Door.Open"), FEDbgProbe{EEDbgObservationType::Boolean, [Door](int32)
		{
			return TOptional<FEDbgValue>(FEDbgValue::Boolean(Door->bOpen));
		}});
		Project.Probes.Add(TEXT("KeyCount"), FEDbgProbe{EEDbgObservationType::Int32, [Door](int32)
		{
			return TOptional<FEDbgValue>(FEDbgValue::Integer(Door->Keys));
		}});
		Project.MappingId = TEXT("DepotControls_v1");
		Project.Inputs.Add(TEXT("Interact"), [Door](const FEDbgInputSample& Sample)
		{
			if (Sample.Phase == EEDbgInputPhase::Pressed) Door->Interact(false);
		});
		if (!Session->Configure(Game, MoveTemp(Project))) return false;
		auto& Plan = Session->EditDraft();
		Plan.Id = TEXT("DepotDoor");
		Plan.Repeats = 3;
		Plan.Seed = 42;
		for (const bool bOpen : {false, true})
		{
			auto& Step = Plan.Steps.AddDefaulted_GetRef();
			Step.Action = bOpen ? TEXT("Interact") : TEXT("ResetDepot");
			Step.Expect.Add(TEXT("Door.Open"), FEDbgValue::Boolean(bOpen));
			Step.Expect.Add(TEXT("KeyCount"), FEDbgValue::Integer(bOpen ? 0 : 1));
		}
		return true;
	}
}

#endif
