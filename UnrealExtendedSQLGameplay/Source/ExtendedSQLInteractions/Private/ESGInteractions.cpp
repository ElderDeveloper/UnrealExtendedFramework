// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGInteractionInternal.h"
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESGOpening.h"
#include "ESGTransfer.h"

void RegisterESGInteractionContent();

void RegisterESGInteractions()
{
	using namespace ESG;
	Interactions::RegisterObjects();
	Interactions::RegisterSupports();
	Interactions::RegisterUses();
	Interactions::RegisterGroups();
	Interactions::RegisterViews();
	Interactions::RegisterTravel();
	RegisterESGInteractionContent();
	// The action of a session is a word of its verb, not an action of the project.
	FESGContext::DeclareNames(TEXT("interactions"), TEXT("definition:interaction action:word"));
	FESGContext::DeclareEvents(TEXT("interactions"), TEXT("object_used=object state_changed=object claim_released interaction_access_changed interaction_admitted interaction_group_completed ")
		TEXT("interaction_waiting interaction_turn interaction_turn_lost interaction_transferred interaction_refund_owed interaction_refund_paid interaction_stalled ")
		TEXT("definition_changed object_updated=object object_owner_changed=object support_changed=object support_lost=object support_recovered=object"));
	FESGAlarmSource Alarm;
	Alarm.Next = &Interactions::NextDue;
	Alarm.Plan = [](int32 Limit) { return FString::Printf(TEXT("{\"do\":\"interaction_recover\",\"limit\":%d}"), FMath::Clamp(Limit, 1, 32)); };
	RegisterAlarm(TEXT("interactions"), Alarm);
	Opening::Register(TEXT("interactions"), &Interactions::Open);
	Retention::Register(TEXT("interactions"), &Interactions::Prune);
}

void UnregisterESGInteractions()
{
	ESG::Content::Unregister(TEXT("interactions"));
	ESG::UnregisterAlarm(TEXT("interactions"));
	ESG::Opening::Unregister(TEXT("interactions"));
	ESG::Retention::Unregister(TEXT("interactions"));
	ESG::UnregisterPortable(TEXT("interactions"));
	FESGContext::Unregister(TEXT("interactions"));
}
